/*
 * Windows Spatial Audio 6-Channel Static Bed Backend for Xemu Symphony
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

#include "spatial_win.h"
#include "apucap_c.h"

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <objbase.h>
#include <mmreg.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <spatialaudioclient.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#ifndef WAVE_FORMAT_IEEE_FLOAT
#define WAVE_FORMAT_IEEE_FLOAT 0x0003
#endif
#ifndef WAVE_FORMAT_EXTENSIBLE
#define WAVE_FORMAT_EXTENSIBLE 0xFFFE
#endif
#ifndef AUDCLNT_E_DEVICE_INVALIDATED
#define AUDCLNT_E_DEVICE_INVALIDATED static_cast<HRESULT>(0x88890004L)
#endif
#ifndef AUDCLNT_E_RESOURCES_INVALIDATED
#define AUDCLNT_E_RESOURCES_INVALIDATED static_cast<HRESULT>(0x88890026L)
#endif
#ifndef SPTLAUDCLNT_E_DESTROYED
#define SPTLAUDCLNT_E_DESTROYED static_cast<HRESULT>(0x88890100L)
#endif
#ifndef SPTLAUDCLNT_E_RESOURCES_INVALIDATED
#define SPTLAUDCLNT_E_RESOURCES_INVALIDATED static_cast<HRESULT>(0x88890103L)
#endif

namespace {

constexpr uint32_t kRingCapacityFrames = 8192u;
constexpr uint32_t kRingMask = kRingCapacityFrames - 1u;
constexpr uint32_t kChannels = 6u;

/* Explicit COM GUIDs — avoids MSVC-only __uuidof() and missing libuuid symbols */
static constexpr GUID kIID_IUnknown = {
    0x00000000u, 0x0000u, 0x0000u,
    {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}
};
static constexpr GUID kCLSID_MMDeviceEnumerator = {
    0xbcde0395u, 0xe52fu, 0x467cu,
    {0x8e, 0x3d, 0xc4, 0x57, 0x92, 0x91, 0x69, 0x2e}
};
static constexpr GUID kIID_IMMDeviceEnumerator = {
    0xa95664d2u, 0x9614u, 0x4f35u,
    {0xa7, 0x46, 0xde, 0x8d, 0xb6, 0x36, 0x17, 0xe6}
};
static constexpr GUID kIID_IMMNotificationClient = {
    0x7991eec9u, 0x7e89u, 0x4d85u,
    {0x83, 0x90, 0x6c, 0x70, 0x3c, 0xec, 0x60, 0xc0}
};
static constexpr GUID kIID_ISpatialAudioClient = {
    0xbbf8e066u, 0xaaaau, 0x49beu,
    {0x9a, 0x4d, 0xfd, 0x2a, 0x85, 0x8e, 0xa2, 0x7f}
};
static constexpr GUID kIID_ISpatialAudioObjectRenderStream = {
    0xbab5f473u, 0xb423u, 0x477bu,
    {0x85, 0xf5, 0xb5, 0xa3, 0x32, 0xa0, 0x41, 0x53}
};
static constexpr GUID kSubTypeIeeeFloat = {
    0x00000003u, 0x0000u, 0x0010u,
    {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}
};

/* Xemu WAVE 5.1 channel mapping: [0]=FL, [1]=FR, [2]=FC, [3]=LFE, [4]=RL, [5]=RR */
static constexpr std::array<AudioObjectType, 6> kBedTypes{
    AudioObjectType_FrontLeft,
    AudioObjectType_FrontRight,
    AudioObjectType_FrontCenter,
    AudioObjectType_LowFrequency,
    AudioObjectType_BackLeft,
    AudioObjectType_BackRight,
};

struct SpatialRing6Ch {
    std::array<float, static_cast<size_t>(kRingCapacityFrames) * kChannels> data{};
    alignas(64) std::atomic<uint64_t> write_pos{0};
    alignas(64) std::atomic<uint64_t> read_pos{0};

    void reset() noexcept {
        write_pos.store(0, std::memory_order_relaxed);
        read_pos.store(0, std::memory_order_relaxed);
    }

    uint32_t queued_frames() const noexcept {
        const uint64_t w = write_pos.load(std::memory_order_acquire);
        const uint64_t r = read_pos.load(std::memory_order_acquire);
        return (w >= r) ? static_cast<uint32_t>(w - r) : 0u;
    }

    void push(const float *wave_6ch, uint32_t frames, float volume) noexcept {
        const uint64_t w = write_pos.load(std::memory_order_relaxed);
        const uint64_t r = read_pos.load(std::memory_order_acquire);
        const uint64_t avail = kRingCapacityFrames - (w - r);
        const uint32_t to_write =
            static_cast<uint32_t>(std::min<uint64_t>(frames, avail));
        if (to_write == 0u) {
            return;
        }
        const float gain = std::isfinite(volume)
                               ? std::clamp(volume, 0.0f, 1.0f)
                               : 1.0f;
        for (uint32_t f = 0u; f < to_write; f++) {
            const uint32_t dst_idx = static_cast<uint32_t>((w + f) & kRingMask);
            float *dst = &data[static_cast<size_t>(dst_idx) * kChannels];
            const float *src = &wave_6ch[static_cast<size_t>(f) * kChannels];
            for (uint32_t c = 0u; c < kChannels; c++) {
                float v = src[c] * gain;
                if (!std::isfinite(v)) {
                    v = 0.0f;
                }
                dst[c] = std::clamp(v, -1.0f, 1.0f);
            }
        }
        write_pos.store(w + to_write, std::memory_order_release);
    }

    uint32_t pop(float *out_6ch, uint32_t frames) noexcept {
        const uint64_t r = read_pos.load(std::memory_order_relaxed);
        const uint64_t w = write_pos.load(std::memory_order_acquire);
        const uint32_t to_read =
            static_cast<uint32_t>(std::min<uint64_t>(frames, w - r));
        for (uint32_t f = 0u; f < to_read; f++) {
            const uint32_t src_idx = static_cast<uint32_t>((r + f) & kRingMask);
            const float *src = &data[static_cast<size_t>(src_idx) * kChannels];
            float *dst = &out_6ch[static_cast<size_t>(f) * kChannels];
            std::memcpy(dst, src, kChannels * sizeof(float));
        }
        read_pos.store(r + to_read, std::memory_order_release);
        return to_read;
    }

    bool pop_one(float out_frame[6]) noexcept {
        return pop(out_frame, 1u) == 1u;
    }
};

class AvrtProAudioGuard {
public:
    AvrtProAudioGuard() noexcept {
        dll_ = LoadLibraryW(L"avrt.dll");
        if (!dll_) {
            return;
        }
        using PfnSet = HANDLE(WINAPI *)(LPCWSTR, LPDWORD);
        using PfnRevert = BOOL(WINAPI *)(HANDLE);
        const auto addr_set = reinterpret_cast<std::uintptr_t>(
            GetProcAddress(dll_, "AvSetMmThreadCharacteristicsW"));
        const auto addr_rev = reinterpret_cast<std::uintptr_t>(
            GetProcAddress(dll_, "AvRevertMmThreadCharacteristics"));
        const auto p_set = reinterpret_cast<PfnSet>(addr_set);
        p_revert_ = reinterpret_cast<PfnRevert>(addr_rev);
        if (p_set) {
            DWORD task_idx = 0;
            task_ = p_set(L"Pro Audio", &task_idx);
        }
    }

    ~AvrtProAudioGuard() noexcept {
        if (task_ && p_revert_) {
            p_revert_(task_);
        }
        if (dll_) {
            FreeLibrary(dll_);
        }
    }

    AvrtProAudioGuard(const AvrtProAudioGuard &) = delete;
    AvrtProAudioGuard &operator=(const AvrtProAudioGuard &) = delete;

private:
    HMODULE dll_{nullptr};
    HANDLE task_{nullptr};
    BOOL(WINAPI *p_revert_)(HANDLE){nullptr};
};

class DeviceNotifyClient final : public IMMNotificationClient {
public:
    DeviceNotifyClient(std::atomic<bool> *invalidated, HANDLE stop_event) noexcept
        : invalidated_(invalidated), stop_event_(stop_event) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid,
                                             void **ppvObject) override {
        if (!ppvObject) {
            return E_POINTER;
        }
        if (std::memcmp(&riid, &kIID_IUnknown, sizeof(GUID)) == 0 ||
            std::memcmp(&riid, &kIID_IMMNotificationClient, sizeof(GUID)) == 0) {
            *ppvObject = static_cast<IMMNotificationClient *>(this);
            AddRef();
            return S_OK;
        }
        *ppvObject = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override {
        return ref_.fetch_add(1u, std::memory_order_relaxed) + 1u;
    }

    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG n = ref_.fetch_sub(1u, std::memory_order_acq_rel) - 1u;
        if (n == 0u) {
            delete this;
        }
        return n;
    }

    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR pwstrDeviceId,
                                                   DWORD dwNewState) override {
        (void)pwstrDeviceId;
        (void)dwNewState;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR pwstrDeviceId) override {
        (void)pwstrDeviceId;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR pwstrDeviceId) override {
        (void)pwstrDeviceId;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(
        EDataFlow flow, ERole role, LPCWSTR pwstrDefaultDeviceId) override {
        (void)pwstrDefaultDeviceId;
        if (flow == eRender && role == eConsole) {
            if (invalidated_) {
                invalidated_->store(true, std::memory_order_release);
            }
            if (stop_event_) {
                SetEvent(stop_event_);
            }
        }
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(
        LPCWSTR pwstrDeviceId, const PROPERTYKEY key) override {
        (void)pwstrDeviceId;
        (void)key;
        return S_OK;
    }

private:
    std::atomic<ULONG> ref_{1u};
    std::atomic<bool> *invalidated_{nullptr};
    HANDLE stop_event_{nullptr};
};

bool is_mono_f32_format(const WAVEFORMATEX *wfx) noexcept {
    if (!wfx || wfx->nChannels != 1 || wfx->wBitsPerSample != 32) {
        return false;
    }
    if (wfx->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) {
        return true;
    }
    if (wfx->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
        wfx->cbSize >= sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX)) {
        const auto *ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE *>(wfx);
        return std::memcmp(&ext->SubFormat, &kSubTypeIeeeFloat, sizeof(GUID)) == 0;
    }
    return false;
}

bool is_invalidation_hr(HRESULT hr) noexcept {
    return hr == AUDCLNT_E_DEVICE_INVALIDATED ||
           hr == AUDCLNT_E_RESOURCES_INVALIDATED ||
           hr == SPTLAUDCLNT_E_RESOURCES_INVALIDATED ||
           hr == SPTLAUDCLNT_E_DESTROYED;
}

struct SpatialSession {
    SpatialRing6Ch ring;
    uint32_t preferred_rate{48000u};
    std::atomic<uint32_t> stream_rate{48000u};
    std::atomic<uint32_t> period_frames{480u};
    std::atomic<bool> invalidated{false};
    std::atomic<bool> init_ok{false};
    std::atomic<bool> stop_requested{false};
    HANDLE stop_event{nullptr};
    HANDLE ready_event{nullptr};
    HANDLE buffer_event{nullptr};
    std::thread worker;

    ~SpatialSession() {
        stop_requested.store(true, std::memory_order_release);
        if (stop_event) {
            SetEvent(stop_event);
        }
        if (worker.joinable()) {
            if (worker.get_id() == std::this_thread::get_id()) {
                worker.detach();
            } else {
                worker.join();
            }
        }
        if (stop_event) {
            CloseHandle(stop_event);
        }
        if (ready_event) {
            CloseHandle(ready_event);
        }
        if (buffer_event) {
            CloseHandle(buffer_event);
        }
    }
};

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

std::mutex g_ctrl_mutex;
std::shared_ptr<SpatialSession> g_session;
std::atomic<SpatialSession *> g_live_session{nullptr};
std::atomic<uint32_t> g_in_flight{0u};
std::atomic<bool> g_active{false};
std::atomic<int> g_status{XEMU_SPATIAL_OFF};
std::atomic<bool> g_invalidated{false};
std::atomic<uint32_t> g_sample_rate{48000u};
std::atomic<uint32_t> g_period_frames{480u};

void worker_main(std::shared_ptr<SpatialSession> sess) {
    AvrtProAudioGuard pro_audio;

    const HRESULT co_hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool co_inited = SUCCEEDED(co_hr);

    IMMDeviceEnumerator *enumerator = nullptr;
    DeviceNotifyClient *notify = nullptr;
    bool notify_registered = false;
    IMMDevice *device = nullptr;
    ISpatialAudioClient *spatial = nullptr;
    IAudioFormatEnumerator *fmt_enum = nullptr;
    ISpatialAudioObjectRenderStream *stream = nullptr;
    std::array<ISpatialAudioObject *, 6> objects{};
    bool started = false;

    const auto fail_cleanup = [&]() {
        for (auto &obj : objects) {
            if (obj) {
                obj->Release();
                obj = nullptr;
            }
        }
        if (stream) {
            if (started) {
                stream->Stop();
            }
            stream->Release();
            stream = nullptr;
        }
        if (fmt_enum) {
            fmt_enum->Release();
            fmt_enum = nullptr;
        }
        if (spatial) {
            spatial->Release();
            spatial = nullptr;
        }
        if (device) {
            device->Release();
            device = nullptr;
        }
        if (enumerator) {
            if (notify && notify_registered) {
                enumerator->UnregisterEndpointNotificationCallback(notify);
                notify_registered = false;
            }
            enumerator->Release();
            enumerator = nullptr;
        }
        if (notify) {
            notify->Release();
            notify = nullptr;
        }
        if (co_inited) {
            CoUninitialize();
        }
    };

    HRESULT hr = CoCreateInstance(kCLSID_MMDeviceEnumerator, nullptr, CLSCTX_ALL,
                                  kIID_IMMDeviceEnumerator,
                                  reinterpret_cast<void **>(&enumerator));
    if (FAILED(hr) || !enumerator) {
        if (sess->ready_event) SetEvent(sess->ready_event);
        fail_cleanup();
        return;
    }

    notify = new DeviceNotifyClient(&sess->invalidated, sess->stop_event);
    if (SUCCEEDED(enumerator->RegisterEndpointNotificationCallback(notify))) {
        notify_registered = true;
    }

    hr = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device);
    if (FAILED(hr) || !device) {
        if (sess->ready_event) SetEvent(sess->ready_event);
        fail_cleanup();
        return;
    }

    hr = device->Activate(kIID_ISpatialAudioClient, CLSCTX_INPROC_SERVER,
                          nullptr, reinterpret_cast<void **>(&spatial));
    if (FAILED(hr) || !spatial) {
        if (sess->ready_event) SetEvent(sess->ready_event);
        fail_cleanup();
        return;
    }

    hr = spatial->IsSpatialAudioStreamAvailable(kIID_ISpatialAudioObjectRenderStream, nullptr);
    if (hr != S_OK) {
        if (sess->ready_event) SetEvent(sess->ready_event);
        fail_cleanup();
        return;
    }

    UINT32 max_dyn = 0;
    hr = spatial->GetMaxDynamicObjectCount(&max_dyn);
    if (FAILED(hr) || max_dyn == 0) {
        if (sess->ready_event) SetEvent(sess->ready_event);
        fail_cleanup();
        return;
    }

    hr = spatial->GetSupportedAudioObjectFormatEnumerator(&fmt_enum);
    if (FAILED(hr) || !fmt_enum) {
        if (sess->ready_event) SetEvent(sess->ready_event);
        fail_cleanup();
        return;
    }

    UINT32 fmt_count = 0;
    hr = fmt_enum->GetCount(&fmt_count);
    if (FAILED(hr) || fmt_count == 0) {
        if (sess->ready_event) SetEvent(sess->ready_event);
        fail_cleanup();
        return;
    }

    WAVEFORMATEXTENSIBLE selected_ext;
    std::memset(&selected_ext, 0, sizeof(selected_ext));
    bool found_fmt = false;

    for (UINT32 i = 0; i < fmt_count; i++) {
        WAVEFORMATEX *wfx = nullptr;
        if (FAILED(fmt_enum->GetFormat(i, &wfx)) || !wfx) {
            continue;
        }
        if (!is_mono_f32_format(wfx)) {
            continue;
        }
        const size_t copy_bytes = sizeof(WAVEFORMATEX) + wfx->cbSize;
        if (copy_bytes > sizeof(WAVEFORMATEXTENSIBLE)) {
            continue;
        }
        if (!found_fmt || wfx->nSamplesPerSec == sess->preferred_rate) {
            std::memset(&selected_ext, 0, sizeof(selected_ext));
            std::memcpy(&selected_ext, wfx, copy_bytes);
            found_fmt = true;
            if (wfx->nSamplesPerSec == sess->preferred_rate) {
                break;
            }
        }
    }
    fmt_enum->Release();
    fmt_enum = nullptr;

    if (!found_fmt) {
        if (sess->ready_event) SetEvent(sess->ready_event);
        fail_cleanup();
        return;
    }

    SpatialAudioObjectRenderStreamActivationParams activation;
    std::memset(&activation, 0, sizeof(activation));
    activation.ObjectFormat = &selected_ext.Format;
    activation.StaticObjectTypeMask = static_cast<AudioObjectType>(
        AudioObjectType_FrontLeft | AudioObjectType_FrontRight |
        AudioObjectType_FrontCenter | AudioObjectType_LowFrequency |
        AudioObjectType_BackLeft | AudioObjectType_BackRight);
    /* Expansion hook: reserve MinDynamicObjectCount / MaxDynamicObjectCount = 0 for future dynamic height objects */
    activation.MinDynamicObjectCount = 0;
    activation.MaxDynamicObjectCount = 0;
    activation.Category = AudioCategory_GameEffects;
    activation.EventHandle = sess->buffer_event;
    activation.NotifyObject = nullptr;

    /* PROPVARIANT points directly to stack activation params; never call PropVariantClear(&pv) */
    PROPVARIANT pv;
    std::memset(&pv, 0, sizeof(pv));
    pv.vt = VT_BLOB;
    pv.blob.cbSize = sizeof(activation);
    pv.blob.pBlobData = reinterpret_cast<BYTE *>(&activation);

    hr = spatial->ActivateSpatialAudioStream(
        &pv, kIID_ISpatialAudioObjectRenderStream,
        reinterpret_cast<void **>(&stream));
    if (FAILED(hr) || !stream) {
        if (sess->ready_event) SetEvent(sess->ready_event);
        fail_cleanup();
        return;
    }

    UINT32 max_frame_count = 0;
    if (FAILED(spatial->GetMaxFrameCount(&selected_ext.Format, &max_frame_count)) ||
        max_frame_count == 0) {
        max_frame_count = 480u;
    }

    const uint32_t stream_rate = selected_ext.Format.nSamplesPerSec;
    sess->stream_rate.store(stream_rate, std::memory_order_release);
    sess->period_frames.store(max_frame_count, std::memory_order_release);

    hr = stream->Start();
    if (FAILED(hr)) {
        if (sess->ready_event) SetEvent(sess->ready_event);
        fail_cleanup();
        return;
    }
    started = true;
    sess->init_ok.store(true, std::memory_order_release);
    if (sess->ready_event) {
        SetEvent(sess->ready_event);
    }

    std::vector<float> scratch(static_cast<size_t>(max_frame_count) * kChannels, 0.0f);
    std::array<float, kChannels> rs_cur{};
    std::array<float, kChannels> rs_next{};
    int rs_primed = 0;
    double rs_frac = 0.0;
    const double rs_step = (stream_rate > 0u)
                               ? (48000.0 / static_cast<double>(stream_rate))
                               : 1.0;
    bool playback_started = false;
    HANDLE waits[2] = {sess->stop_event, sess->buffer_event};

    for (;;) {
        const DWORD wr = WaitForMultipleObjects(2, waits, FALSE, 100);
        if (wr == WAIT_OBJECT_0 ||
            sess->stop_requested.load(std::memory_order_acquire) ||
            sess->invalidated.load(std::memory_order_acquire)) {
            break;
        }
        if (wr != WAIT_OBJECT_0 + 1 && wr != WAIT_TIMEOUT) {
            break;
        }

        UINT32 avail_dyn = 0;
        UINT32 frame_count = 0;
        hr = stream->BeginUpdatingAudioObjects(&avail_dyn, &frame_count);
        if (FAILED(hr)) {
            if (is_invalidation_hr(hr)) {
                sess->invalidated.store(true, std::memory_order_release);
            }
            break;
        }

        if (frame_count > 0) {
            const size_t need = static_cast<size_t>(frame_count) * kChannels;
            if (scratch.size() < need) {
                scratch.resize(need, 0.0f);
            }

            if (stream_rate == 48000u) {
                const uint32_t got = sess->ring.pop(scratch.data(), frame_count);
                if (got > 0u) {
                    playback_started = true;
                }
                if (got < frame_count) {
                    std::memset(&scratch[static_cast<size_t>(got) * kChannels], 0,
                                static_cast<size_t>(frame_count - got) * kChannels * sizeof(float));
                    if (playback_started && xemu_apucap_active()) {
                        xemu_apucap_event("underrun", static_cast<int32_t>(frame_count), -1);
                    }
                }
            } else {
                bool starved = false;
                for (UINT32 f = 0; f < frame_count; f++) {
                    while (rs_primed < 2) {
                        std::array<float, kChannels> tmp{};
                        if (!sess->ring.pop_one(tmp.data())) {
                            starved = true;
                            break;
                        }
                        playback_started = true;
                        if (rs_primed == 0) {
                            rs_cur = tmp;
                            rs_primed = 1;
                        } else {
                            rs_next = tmp;
                            rs_primed = 2;
                        }
                    }

                    if (rs_primed == 0) {
                        std::memset(&scratch[static_cast<size_t>(f) * kChannels], 0,
                                    kChannels * sizeof(float));
                    } else if (rs_primed == 1) {
                        std::memcpy(&scratch[static_cast<size_t>(f) * kChannels],
                                    rs_cur.data(), kChannels * sizeof(float));
                    } else {
                        const float alpha = static_cast<float>(rs_frac);
                        float *dst = &scratch[static_cast<size_t>(f) * kChannels];
                        for (uint32_t c = 0; c < kChannels; c++) {
                            dst[c] = rs_cur[c] + alpha * (rs_next[c] - rs_cur[c]);
                        }
                        rs_frac += rs_step;
                        while (rs_frac >= 1.0) {
                            rs_cur = rs_next;
                            std::array<float, kChannels> tmp{};
                            if (sess->ring.pop_one(tmp.data())) {
                                rs_next = tmp;
                                rs_frac -= 1.0;
                            } else {
                                rs_primed = 1;
                                rs_frac = 0.0;
                                starved = true;
                                break;
                            }
                        }
                    }
                }
                if (starved && playback_started && xemu_apucap_active()) {
                    xemu_apucap_event("underrun", static_cast<int32_t>(frame_count), -1);
                }
            }

            bool fatal_err = false;
            for (size_t c = 0; c < kChannels; c++) {
                if (!objects[c]) {
                    hr = stream->ActivateSpatialAudioObject(kBedTypes[c], &objects[c]);
                    if (FAILED(hr)) {
                        if (is_invalidation_hr(hr)) {
                            sess->invalidated.store(true, std::memory_order_release);
                            fatal_err = true;
                        }
                        objects[c] = nullptr;
                        continue;
                    }
                }
                BYTE *bytes = nullptr;
                UINT32 byte_len = 0;
                hr = objects[c]->GetBuffer(&bytes, &byte_len);
                if (FAILED(hr)) {
                    if (is_invalidation_hr(hr)) {
                        sess->invalidated.store(true, std::memory_order_release);
                        fatal_err = true;
                    }
                    objects[c]->Release();
                    objects[c] = nullptr;
                    continue;
                }
                if (bytes && byte_len > 0) {
                    const uint32_t max_out = byte_len / static_cast<UINT32>(sizeof(float));
                    const uint32_t out_frames = std::min<uint32_t>(frame_count, max_out);
                    auto *dst = reinterpret_cast<float *>(bytes);
                    for (uint32_t f = 0; f < out_frames; f++) {
                        dst[f] = scratch[static_cast<size_t>(f) * kChannels + c];
                    }
                    const size_t written_bytes = static_cast<size_t>(out_frames) * sizeof(float);
                    if (written_bytes < byte_len) {
                        std::memset(bytes + written_bytes, 0, byte_len - written_bytes);
                    }
                }
            }

            if (xemu_apucap_active()) {
                xemu_apucap_push_device_f32(scratch.data(), frame_count);
                xemu_apucap_event("callback", static_cast<int32_t>(frame_count), -1);
            }

            hr = stream->EndUpdatingAudioObjects();
            if (FAILED(hr) || fatal_err) {
                if (is_invalidation_hr(hr)) {
                    sess->invalidated.store(true, std::memory_order_release);
                }
                break;
            }
        } else {
            hr = stream->EndUpdatingAudioObjects();
            if (FAILED(hr)) {
                if (is_invalidation_hr(hr)) {
                    sess->invalidated.store(true, std::memory_order_release);
                }
                break;
            }
        }
    }

    if (sess->invalidated.load(std::memory_order_acquire)) {
        g_invalidated.store(true, std::memory_order_release);
    }
    fail_cleanup();
}

void close_locked() {
    std::shared_ptr<SpatialSession> sess = std::move(g_session);
    g_active.store(false, std::memory_order_release);
    g_live_session.store(nullptr, std::memory_order_release);
    while (g_in_flight.load(std::memory_order_acquire) != 0u) {
        std::this_thread::yield();
    }
    g_status.store(XEMU_SPATIAL_OFF, std::memory_order_release);
    g_invalidated.store(false, std::memory_order_release);
    if (sess) {
        sess->stop_requested.store(true, std::memory_order_release);
        if (sess->stop_event) {
            SetEvent(sess->stop_event);
        }
        if (sess->worker.joinable() &&
            sess->worker.get_id() != std::this_thread::get_id()) {
            sess->worker.join();
        }
    }
}

} // namespace

extern "C" {

bool xemu_spatial_open(uint32_t preferred_rate) {
    std::lock_guard<std::mutex> lock(g_ctrl_mutex);

    if (g_active.load(std::memory_order_acquire) && g_session &&
        !g_invalidated.load(std::memory_order_acquire) &&
        !g_session->invalidated.load(std::memory_order_acquire)) {
        return true;
    }

    close_locked();

    auto sess = std::make_shared<SpatialSession>();
    sess->preferred_rate = (preferred_rate != 0u) ? preferred_rate : 48000u;
    sess->stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    sess->ready_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    sess->buffer_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!sess->stop_event || !sess->ready_event || !sess->buffer_event) {
        g_status.store(XEMU_SPATIAL_UNAVAILABLE, std::memory_order_release);
        return false;
    }

    sess->worker = std::thread(worker_main, sess);

    const DWORD wr = WaitForSingleObject(sess->ready_event, 5000);
    if (wr != WAIT_OBJECT_0 || !sess->init_ok.load(std::memory_order_acquire)) {
        SetEvent(sess->stop_event);
        if (wr == WAIT_TIMEOUT && sess->worker.joinable()) {
            /* Driver stalled inside COM initialization; detach rather than hanging UI/APU teardown */
            sess->worker.detach();
        }
        g_status.store(XEMU_SPATIAL_UNAVAILABLE, std::memory_order_release);
        return false;
    }

    g_sample_rate.store(sess->stream_rate.load(std::memory_order_acquire),
                        std::memory_order_release);
    g_period_frames.store(sess->period_frames.load(std::memory_order_acquire),
                          std::memory_order_release);
    g_invalidated.store(false, std::memory_order_release);
    g_session = sess;
    g_live_session.store(sess.get(), std::memory_order_release);
    g_status.store(XEMU_SPATIAL_ACTIVE, std::memory_order_release);
    g_active.store(true, std::memory_order_release);
    return true;
}

void xemu_spatial_close(void) {
    std::lock_guard<std::mutex> lock(g_ctrl_mutex);
    close_locked();
}

bool xemu_spatial_is_active(void) {
    return g_active.load(std::memory_order_relaxed);
}

bool xemu_spatial_is_invalidated(void) {
    if (g_invalidated.load(std::memory_order_acquire)) {
        return true;
    }
    SpatialSession *s = g_live_session.load(std::memory_order_acquire);
    return s && s->invalidated.load(std::memory_order_acquire);
}

int xemu_spatial_status(void) {
    return g_status.load(std::memory_order_relaxed);
}

uint32_t xemu_spatial_sample_rate(void) {
    return g_sample_rate.load(std::memory_order_relaxed);
}

uint32_t xemu_spatial_period_frames(void) {
    return g_period_frames.load(std::memory_order_relaxed);
}

void xemu_spatial_push_6ch_f32(const float *wave_6ch, uint32_t frames,
                               float volume) {
    if (!wave_6ch || frames == 0u ||
        !g_active.load(std::memory_order_acquire)) {
        return;
    }
    InFlightGuard guard(g_in_flight);
    if (!g_active.load(std::memory_order_acquire)) {
        return;
    }
    SpatialSession *s = g_live_session.load(std::memory_order_acquire);
    if (s) {
        s->ring.push(wave_6ch, frames, volume);
    }
}

int xemu_spatial_queued_bytes_s16_equiv(void) {
    if (!g_active.load(std::memory_order_acquire)) {
        return -1;
    }
    InFlightGuard guard(g_in_flight);
    if (!g_active.load(std::memory_order_acquire)) {
        return -1;
    }
    SpatialSession *s = g_live_session.load(std::memory_order_acquire);
    if (!s) {
        return -1;
    }
    const uint32_t queued = s->ring.queued_frames();
    return static_cast<int>(queued * kChannels * sizeof(int16_t));
}

} // extern "C"

#else /* !_WIN32 */

extern "C" {

bool xemu_spatial_open(uint32_t preferred_rate) {
    (void)preferred_rate;
    return false;
}

void xemu_spatial_close(void) {
}

bool xemu_spatial_is_active(void) {
    return false;
}

bool xemu_spatial_is_invalidated(void) {
    return false;
}

int xemu_spatial_status(void) {
    return XEMU_SPATIAL_OFF;
}

uint32_t xemu_spatial_sample_rate(void) {
    return 48000u;
}

uint32_t xemu_spatial_period_frames(void) {
    return 480u;
}

void xemu_spatial_push_6ch_f32(const float *wave_6ch, uint32_t frames,
                               float volume) {
    (void)wave_6ch;
    (void)frames;
    (void)volume;
}

int xemu_spatial_queued_bytes_s16_equiv(void) {
    return -1;
}

} // extern "C"

#endif /* _WIN32 */
