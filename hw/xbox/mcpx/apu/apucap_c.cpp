/*
 * libapucap C++20 Bridge Implementation for Xemu Symphony MCPX APU Capture
 * Copyright (c) 2026 Will Bonnett (Synkronicity)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#include "apucap_c.h"
#include "apucap.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>

namespace {

constexpr uint32_t kScratchSamples = 2048u;

std::atomic<bool> g_active{false};
std::atomic<uint32_t> g_in_flight{0u};
std::atomic<apucap::sample_format> g_device_fmt{apucap::sample_format::pcm16};
std::atomic<uint32_t> g_device_channels{2u};

std::mutex g_ctrl_mutex;
apucap::recorder g_rec;
apucap::capture_config g_cfg = [] {
    apucap::capture_config cfg;
    cfg.source = {48000u, 6u, apucap::sample_format::float32};
    cfg.device = {48000u, 2u, apucap::sample_format::pcm16};
    cfg.producer = "xemu-symphony";
    cfg.source_layout = "wave_6ch";
    cfg.device_layout = "stereo";
    return cfg;
}();
bool g_atexit_registered = false;
static uint32_t g_segment_index = 0u;

class InFlightGuard {
public:
    explicit InFlightGuard(std::atomic<uint32_t> &cnt) noexcept : cnt_(cnt) {
        cnt_.fetch_add(1u, std::memory_order_acq_rel);
    }
    ~InFlightGuard() noexcept {
        cnt_.fetch_sub(1u, std::memory_order_release);
    }
    InFlightGuard(const InFlightGuard &) = delete;
    InFlightGuard &operator=(const InFlightGuard &) = delete;

private:
    std::atomic<uint32_t> &cnt_;
};

void stop_session_locked() noexcept {
    g_active.store(false, std::memory_order_release);
    while (g_in_flight.load(std::memory_order_acquire) != 0u) {
        std::this_thread::yield();
    }
    g_rec.stop();
}

void start_or_reconfigure_locked(bool format_changed) {
    const char *dir = std::getenv("SYMPHONY_CAPTURE_DIR");
    if (!dir || dir[0] == '\0') {
        return;
    }

    if (g_rec.is_running()) {
        if (!format_changed) {
            return;
        }
        stop_session_locked();
    }

    if (g_segment_index == 0u) {
        g_cfg.directory = dir;
    } else {
        std::string seg_dir(dir);
        while (seg_dir.size() > 1u &&
               (seg_dir.back() == '/' || seg_dir.back() == '\\')) {
            seg_dir.pop_back();
        }
        g_cfg.directory = seg_dir + "_seg" + std::to_string(g_segment_index + 1u);
    }

    if (!g_atexit_registered) {
        std::atexit(xemu_apucap_shutdown);
        g_atexit_registered = true;
    }

    g_device_fmt.store(g_cfg.device.format, std::memory_order_release);
    g_device_channels.store(g_cfg.device.channels, std::memory_order_release);

    if (g_rec.start(g_cfg)) {
        g_segment_index++;
        g_active.store(true, std::memory_order_release);
    }
}

int16_t float_to_s16_clamped(float v) noexcept {
    if (!std::isfinite(v)) {
        return 0;
    }
    if (v >= 1.0f) {
        return 32767;
    }
    if (v <= -1.0f) {
        return -32768;
    }
    return static_cast<int16_t>(std::lrintf(v * 32767.0f));
}

} // namespace

extern "C" {

void xemu_apucap_configure_source(uint32_t rate, uint32_t channels,
                                  const char *layout) {
    const char *dir = std::getenv("SYMPHONY_CAPTURE_DIR");
    if (!dir || dir[0] == '\0') {
        return;
    }

    std::lock_guard<std::mutex> lock(g_ctrl_mutex);
    const std::string new_layout =
        (layout && layout[0] != '\0') ? layout : "wave_6ch";
    const bool changed = (g_cfg.source.sample_rate != rate) ||
                         (g_cfg.source.channels != static_cast<uint16_t>(channels)) ||
                         (g_cfg.source.format != apucap::sample_format::float32) ||
                         (g_cfg.source_layout != new_layout);

    g_cfg.source.sample_rate = rate;
    g_cfg.source.channels = static_cast<uint16_t>(channels);
    g_cfg.source.format = apucap::sample_format::float32;
    g_cfg.source_layout = new_layout;

    start_or_reconfigure_locked(changed);
}

void xemu_apucap_configure_device_fmt(uint32_t rate, uint32_t channels,
                                      uint32_t bits, const char *layout) {
    const char *dir = std::getenv("SYMPHONY_CAPTURE_DIR");
    if (!dir || dir[0] == '\0') {
        return;
    }

    std::lock_guard<std::mutex> lock(g_ctrl_mutex);
    const apucap::sample_format target_fmt =
        (bits == 32u) ? apucap::sample_format::float32
                      : apucap::sample_format::pcm16;
    const std::string new_layout =
        (layout && layout[0] != '\0') ? layout : ((channels == 6u) ? "wave_6ch" : "stereo");
    const bool changed = (g_cfg.device.sample_rate != rate) ||
                         (g_cfg.device.channels != static_cast<uint16_t>(channels)) ||
                         (g_cfg.device.format != target_fmt) ||
                         (g_cfg.device_layout != new_layout);

    g_cfg.device.sample_rate = rate;
    g_cfg.device.channels = static_cast<uint16_t>(channels);
    g_cfg.device.format = target_fmt;
    g_cfg.device_layout = new_layout;

    start_or_reconfigure_locked(changed);
}

void xemu_apucap_configure_device(uint32_t rate, uint32_t channels,
                                  const char *layout) {
    xemu_apucap_configure_device_fmt(rate, channels, 16u, layout);
}

bool xemu_apucap_active(void) {
    return g_active.load(std::memory_order_relaxed);
}

void xemu_apucap_push_source_f32(const float *interleaved, uint32_t frames) {
    if (!interleaved || frames == 0u ||
        !g_active.load(std::memory_order_acquire)) {
        return;
    }
    InFlightGuard guard(g_in_flight);
    if (!g_active.load(std::memory_order_acquire)) {
        return;
    }
    g_rec.push_source(interleaved, frames);
}

void xemu_apucap_push_device_f32(const float *interleaved, uint32_t frames) {
    if (!interleaved || frames == 0u ||
        !g_active.load(std::memory_order_acquire)) {
        return;
    }
    InFlightGuard guard(g_in_flight);
    if (!g_active.load(std::memory_order_acquire)) {
        return;
    }

    if (g_device_fmt.load(std::memory_order_acquire) == apucap::sample_format::float32) {
        g_rec.push_device(interleaved, frames);
        return;
    }

    const uint32_t ch = g_device_channels.load(std::memory_order_acquire);
    if (ch == 0u || ch > kScratchSamples) {
        return;
    }
    const uint32_t max_chunk = kScratchSamples / ch;
    int16_t tmp[kScratchSamples];

    uint32_t done = 0u;
    while (done < frames) {
        const uint32_t n = std::min(frames - done, max_chunk);
        const uint32_t total_samples = n * ch;
        const float *src = interleaved + static_cast<size_t>(done) * ch;
        for (uint32_t i = 0u; i < total_samples; i++) {
            tmp[i] = float_to_s16_clamped(src[i]);
        }
        g_rec.push_device(tmp, n);
        done += n;
    }
}

void xemu_apucap_push_device_s16(const int16_t *interleaved, uint32_t frames) {
    if (!interleaved || frames == 0u ||
        !g_active.load(std::memory_order_acquire)) {
        return;
    }
    InFlightGuard guard(g_in_flight);
    if (!g_active.load(std::memory_order_acquire)) {
        return;
    }

    if (g_device_fmt.load(std::memory_order_acquire) == apucap::sample_format::pcm16) {
        g_rec.push_device(interleaved, frames);
        return;
    }

    const uint32_t ch = g_device_channels.load(std::memory_order_acquire);
    if (ch == 0u || ch > kScratchSamples) {
        return;
    }
    const uint32_t max_chunk = kScratchSamples / ch;
    float tmp[kScratchSamples];

    uint32_t done = 0u;
    while (done < frames) {
        const uint32_t n = std::min(frames - done, max_chunk);
        const uint32_t total_samples = n * ch;
        const int16_t *src = interleaved + static_cast<size_t>(done) * ch;
        for (uint32_t i = 0u; i < total_samples; i++) {
            tmp[i] = static_cast<float>(src[i]) * (1.0f / 32768.0f);
        }
        g_rec.push_device(tmp, n);
        done += n;
    }
}

void xemu_apucap_event(const char *kind, int32_t value, int32_t detail) {
    if (!g_active.load(std::memory_order_acquire)) {
        return;
    }
    InFlightGuard guard(g_in_flight);
    if (!g_active.load(std::memory_order_acquire)) {
        return;
    }

    char k = 'C';
    if (kind && kind[0] != '\0') {
        if (std::strcmp(kind, "callback") == 0 || kind[0] == 'C' || kind[0] == 'c') {
            k = 'C';
        } else if (std::strcmp(kind, "underrun") == 0 || kind[0] == 'U' || kind[0] == 'u') {
            k = 'U';
        } else if (std::strcmp(kind, "trim") == 0 || kind[0] == 'T' || kind[0] == 't') {
            k = 'T';
        } else if (std::strcmp(kind, "source") == 0 || kind[0] == 'S' || kind[0] == 's') {
            k = 'S';
        } else {
            k = kind[0];
        }
    }

    const uint32_t ev_frames = (value > 0) ? static_cast<uint32_t>(value) : 0u;
    const uint64_t ev_pos = (detail >= 0) ? static_cast<uint64_t>(detail) : g_rec.device_frames();
    g_rec.record_event(k, ev_frames, ev_pos);
}

void xemu_apucap_shutdown(void) {
    std::lock_guard<std::mutex> lock(g_ctrl_mutex);
    stop_session_locked();
}

} // extern "C"
