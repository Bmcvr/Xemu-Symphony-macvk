// libapucap — Lock-free audio capture ring & Symphony-DAQ bundle writer
// Copyright (c) 2026 Will Bonnett (Synkronicity)
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

namespace apucap {

enum class sample_format : uint16_t {
    pcm16   = 1, // WAVE_FORMAT_PCM, 16-bit signed
    float32 = 3, // WAVE_FORMAT_IEEE_FLOAT, 32-bit float
};

struct stream_format {
    uint32_t sample_rate{48000};
    uint16_t channels{2};
    sample_format format{sample_format::float32};

    [[nodiscard]] constexpr uint16_t bits_per_sample() const noexcept {
        return format == sample_format::pcm16 ? 16 : 32;
    }
    [[nodiscard]] constexpr uint32_t frame_bytes() const noexcept {
        return static_cast<uint32_t>(channels) * (bits_per_sample() / 8u);
    }
};

struct capture_config {
    std::string directory;
    stream_format source{48000, 6, sample_format::float32};
    stream_format device{48000, 6, sample_format::pcm16};
    size_t source_ring_bytes{32u << 20};
    size_t device_ring_bytes{32u << 20};
    size_t event_ring_capacity{1u << 17};
    bool log_source_position_header{true};

    // Optional metadata written to bundle.json (ignored if producer is empty)
    std::string producer{};
    std::string build_id{};
    std::string source_layout{}; // e.g. "ac3_6ch", "wave_6ch", "stereo"
    std::string device_layout{};
    std::string notes{};
};

// Lock-free single-producer / single-consumer byte ring.
// Audio callback only performs memcpy + release store; writer thread drains to disk.
class spsc_ring {
public:
    explicit spsc_ring(size_t bytes) : data_(bytes) {}

    void push(const void *src, size_t n) noexcept {
        if (n == 0 || data_.empty()) return;
        const uint64_t h = head_.load(std::memory_order_relaxed);
        const uint64_t t = tail_.load(std::memory_order_acquire);
        if (h + n - t > data_.size()) {
            dropped_.fetch_add(n, std::memory_order_relaxed);
            return;
        }
        const size_t at = static_cast<size_t>(h % data_.size());
        const size_t first = std::min(n, data_.size() - at);
        std::memcpy(data_.data() + at, src, first);
        if (n > first) {
            std::memcpy(data_.data(), static_cast<const uint8_t *>(src) + first, n - first);
        }
        head_.store(h + n, std::memory_order_release);
    }

    size_t drain_to(std::FILE *f) noexcept {
        const uint64_t t = tail_.load(std::memory_order_relaxed);
        const uint64_t h = head_.load(std::memory_order_acquire);
        if (h == t) return 0;
        const size_t at = static_cast<size_t>(t % data_.size());
        const size_t n = static_cast<size_t>(h - t);
        const size_t first = std::min(n, data_.size() - at);
        size_t written = std::fwrite(data_.data() + at, 1, first, f);
        if (n > first) {
            written += std::fwrite(data_.data(), 1, n - first, f);
        }
        tail_.store(h, std::memory_order_release);
        return written;
    }

    void reset() noexcept {
        head_.store(0, std::memory_order_relaxed);
        tail_.store(0, std::memory_order_relaxed);
        dropped_.store(0, std::memory_order_relaxed);
    }

    void reset(size_t bytes) {
        data_.assign(bytes, 0);
        reset();
    }

    [[nodiscard]] uint64_t dropped_bytes() const noexcept {
        return dropped_.load(std::memory_order_relaxed);
    }

    [[nodiscard]] const uint8_t *raw_data() const noexcept { return data_.data(); }
    [[nodiscard]] size_t capacity() const noexcept { return data_.size(); }
    [[nodiscard]] uint64_t head_acquire() const noexcept { return head_.load(std::memory_order_acquire); }
    [[nodiscard]] uint64_t tail_relaxed() const noexcept { return tail_.load(std::memory_order_relaxed); }
    void advance_tail(uint64_t new_tail) noexcept { tail_.store(new_tail, std::memory_order_release); }

private:
    std::vector<uint8_t> data_;
    alignas(64) std::atomic<uint64_t> head_{0};
    alignas(64) std::atomic<uint64_t> tail_{0};
    std::atomic<uint64_t> dropped_{0};
};

struct capture_event {
    uint64_t ns;
    char kind;       // 'C'=callback, 'U'=underrun, 'T'=latency-cap skip, 'S'=source pos
    uint32_t frames;
    uint64_t position;
};

class recorder {
public:
    recorder() = default;
    ~recorder() { stop(); }

    recorder(const recorder &) = delete;
    recorder &operator=(const recorder &) = delete;

    static uint64_t now_ns() noexcept {
        return static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count());
    }

    bool start(const capture_config &cfg) {
        if (running_.load(std::memory_order_acquire)) return true;

        std::error_code ec;
        std::filesystem::create_directories(cfg.directory, ec);

        cfg_ = cfg;
        source_ring_.reset(cfg.source_ring_bytes);
        device_ring_.reset(cfg.device_ring_bytes);
        event_ring_.reset(cfg.event_ring_capacity * sizeof(capture_event));
        source_bytes_ = 0;
        device_bytes_ = 0;
        device_frames_ = 0;
        source_frames_ = 0;

        const std::filesystem::path dir(cfg.directory);
        source_file_ = std::fopen((dir / "source.wav").string().c_str(), "wb");
        device_file_ = std::fopen((dir / "device.wav").string().c_str(), "wb");
        events_file_ = std::fopen((dir / "events.csv").string().c_str(), "w");

        if (!source_file_ || !device_file_ || !events_file_) {
            close_files();
            std::fprintf(stderr, "[apucap] cannot create capture files in %s\n", cfg.directory.c_str());
            return false;
        }

        write_wav_header(source_file_, cfg_.source, 0);
        write_wav_header(device_file_, cfg_.device, 0);

        std::fprintf(events_file_,
            "# steady_ns,kind,frames,position  C=callback (position=device frame), "
            "U=underrun, T=latency-cap skip (frames dropped), device %u Hz, source %u Hz\n",
            cfg_.device.sample_rate, cfg_.source.sample_rate);
        if (cfg_.log_source_position_header) {
            std::fprintf(events_file_,
                "# S=source position after each callback (frames=ring read position, position=source.wav frame)\n");
        }

        if (!cfg_.producer.empty()) {
            write_bundle_json(dir / "bundle.json");
        }

        running_.store(true, std::memory_order_release);
        writer_ = std::thread([this] {
            while (running_.load(std::memory_order_acquire)) {
                flush();
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
            flush();
        });

        std::fprintf(stderr, "[apucap] recording to %s (device %u Hz %uch, source %u Hz %uch)\n",
                     cfg_.directory.c_str(),
                     cfg_.device.sample_rate, cfg_.device.channels,
                     cfg_.source.sample_rate, cfg_.source.channels);
        return true;
    }

    void stop() {
        if (!running_.exchange(false, std::memory_order_acq_rel)) return;
        if (writer_.joinable()) writer_.join();

        const auto clamp_u32 = [](uint64_t n) -> uint32_t {
            return n > 0xffffffffull ? 0xffffffffu : static_cast<uint32_t>(n);
        };
        if (source_file_) write_wav_header(source_file_, cfg_.source, clamp_u32(source_bytes_));
        if (device_file_) write_wav_header(device_file_, cfg_.device, clamp_u32(device_bytes_));
        close_files();

        const double dev_s = cfg_.device.frame_bytes() && cfg_.device.sample_rate
            ? static_cast<double>(device_bytes_) / (static_cast<double>(cfg_.device.frame_bytes()) * cfg_.device.sample_rate)
            : 0.0;
        const double src_s = cfg_.source.frame_bytes() && cfg_.source.sample_rate
            ? static_cast<double>(source_bytes_) / (static_cast<double>(cfg_.source.frame_bytes()) * cfg_.source.sample_rate)
            : 0.0;
        const uint64_t dropped = device_ring_.dropped_bytes() + source_ring_.dropped_bytes() + event_ring_.dropped_bytes();

        std::fprintf(stderr, "[apucap] closed: device %.1f s, source %.1f s, dropped %llu bytes\n",
                     dev_s, src_s, static_cast<unsigned long long>(dropped));
    }

    // Audio-thread hot path methods (lock-free, zero heap allocation).
    void push_source(const void *data, uint32_t frames) noexcept {
        source_ring_.push(data, static_cast<size_t>(frames) * cfg_.source.frame_bytes());
        source_frames_ += frames;
    }

    void push_device(const void *data, uint32_t frames) noexcept {
        device_ring_.push(data, static_cast<size_t>(frames) * cfg_.device.frame_bytes());
        device_frames_ += frames;
    }

    void record_event(char kind, uint32_t frames, uint64_t position) noexcept {
        const capture_event e{now_ns(), kind, frames, position};
        event_ring_.push(&e, sizeof(e));
    }

    [[nodiscard]] bool is_running() const noexcept { return running_.load(std::memory_order_acquire); }
    [[nodiscard]] uint64_t device_frames() const noexcept { return device_frames_; }
    [[nodiscard]] uint64_t source_frames() const noexcept { return source_frames_; }

private:
    static void write_wav_header(std::FILE *f, const stream_format &fmt, uint32_t data_bytes) noexcept {
        const uint16_t bits = fmt.bits_per_sample();
        const uint16_t tag = static_cast<uint16_t>(fmt.format);
        const uint16_t block = static_cast<uint16_t>(fmt.frame_bytes());
        const uint32_t byte_rate = fmt.sample_rate * block;
        const uint32_t riff = (data_bytes <= 0xffffffffu - 36u) ? (36u + data_bytes) : 0xffffffffu;
        const uint32_t fmt_size = 16;

        std::fseek(f, 0, SEEK_SET);
        std::fwrite("RIFF", 1, 4, f);
        std::fwrite(&riff, 4, 1, f);
        std::fwrite("WAVEfmt ", 1, 8, f);
        std::fwrite(&fmt_size, 4, 1, f);
        std::fwrite(&tag, 2, 1, f);
        std::fwrite(&fmt.channels, 2, 1, f);
        std::fwrite(&fmt.sample_rate, 4, 1, f);
        std::fwrite(&byte_rate, 4, 1, f);
        std::fwrite(&block, 2, 1, f);
        std::fwrite(&bits, 2, 1, f);
        std::fwrite("data", 1, 4, f);
        std::fwrite(&data_bytes, 4, 1, f);
    }

    static std::string json_escape(const std::string &s) {
        std::string out;
        out.reserve(s.size() + 8);
        for (char c : s) {
            if (c == '"' || c == '\\') { out.push_back('\\'); out.push_back(c); }
            else if (c == '\n') out += "\\n";
            else out.push_back(c);
        }
        return out;
    }

    void write_bundle_json(const std::filesystem::path &path) const {
        if (std::FILE *f = std::fopen(path.string().c_str(), "w")) {
            std::fprintf(f,
                "{\n"
                "  \"schema\": \"symphony-daq/1\",\n"
                "  \"producer\": \"%s\",\n"
                "  \"build_id\": \"%s\",\n"
                "  \"source\": { \"rate\": %u, \"channels\": %u, \"bits\": %u, \"layout\": \"%s\" },\n"
                "  \"device\": { \"rate\": %u, \"channels\": %u, \"bits\": %u, \"layout\": \"%s\" },\n"
                "  \"notes\": \"%s\"\n"
                "}\n",
                json_escape(cfg_.producer).c_str(),
                json_escape(cfg_.build_id).c_str(),
                cfg_.source.sample_rate, cfg_.source.channels, cfg_.source.bits_per_sample(),
                json_escape(cfg_.source_layout).c_str(),
                cfg_.device.sample_rate, cfg_.device.channels, cfg_.device.bits_per_sample(),
                json_escape(cfg_.device_layout).c_str(),
                json_escape(cfg_.notes).c_str());
            std::fclose(f);
        }
    }

    void flush() noexcept {
        if (device_file_) device_bytes_ += device_ring_.drain_to(device_file_);
        if (source_file_) source_bytes_ += source_ring_.drain_to(source_file_);
        if (events_file_) {
            const uint64_t t = event_ring_.tail_relaxed();
            const uint64_t h = event_ring_.head_acquire();
            const size_t cap = event_ring_.capacity();
            const uint8_t *raw = event_ring_.raw_data();
            for (uint64_t at = t; at + sizeof(capture_event) <= h; at += sizeof(capture_event)) {
                capture_event e{};
                const size_t off = static_cast<size_t>(at % cap);
                const size_t first = std::min(sizeof(e), cap - off);
                std::memcpy(&e, raw + off, first);
                if (first < sizeof(e)) {
                    std::memcpy(reinterpret_cast<uint8_t *>(&e) + first, raw, sizeof(e) - first);
                }
                std::fprintf(events_file_, "%llu,%c,%u,%llu\n",
                             static_cast<unsigned long long>(e.ns), e.kind,
                             e.frames, static_cast<unsigned long long>(e.position));
            }
            event_ring_.advance_tail(h);
        }
    }

    void close_files() noexcept {
        if (source_file_) { std::fclose(source_file_); source_file_ = nullptr; }
        if (device_file_) { std::fclose(device_file_); device_file_ = nullptr; }
        if (events_file_) { std::fclose(events_file_); events_file_ = nullptr; }
    }

    capture_config cfg_{};
    spsc_ring source_ring_{0};
    spsc_ring device_ring_{0};
    spsc_ring event_ring_{0};
    std::FILE *source_file_{nullptr};
    std::FILE *device_file_{nullptr};
    std::FILE *events_file_{nullptr};
    uint64_t source_bytes_{0};
    uint64_t device_bytes_{0};
    uint64_t device_frames_{0};
    uint64_t source_frames_{0};
    std::atomic<bool> running_{false};
    std::thread writer_;
};

} // namespace apucap