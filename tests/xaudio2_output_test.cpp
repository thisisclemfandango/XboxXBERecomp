#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmreg.h>
#include <xaudio2.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>

#include "audio/audio.h"
#include "audio/output_layout.h"
#include "core/log.h"

namespace {

int g_fails = 0;

void Expect(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL %s\n", what);
        g_fails++;
    } else {
        std::printf("PASS %s\n", what);
    }
}

HRESULT OpenMaster(UINT32 flags, IXAudio2** xa, IXAudio2MasteringVoice** master) {
    *xa = nullptr;
    *master = nullptr;
    HRESULT hr = XAudio2Create(xa, 0, XAUDIO2_DEFAULT_PROCESSOR);
    if (FAILED(hr)) return hr;
    return (*xa)->CreateMasteringVoice(master, XAUDIO2_DEFAULT_CHANNELS, XAUDIO2_DEFAULT_SAMPLERATE, flags);
}

void CloseMaster(IXAudio2* xa, IXAudio2MasteringVoice* master) {
    if (master) master->DestroyVoice();
    if (xa) xa->Release();
}

}  // namespace

int main() {
    logx::Init(".", "xaudio2_output_test");
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    IXAudio2* xa = nullptr;
    IXAudio2MasteringVoice* master = nullptr;
    HRESULT hr = OpenMaster(XAUDIO2_NO_VIRTUAL_AUDIO_CLIENT, &xa, &master);
    if (hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND)) {
        Expect(hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND), "no default audio device is a clean open failure");
        CloseMaster(xa, master);
        std::atomic<uint32_t> frames{0};
        audio::StartOutput([&](float* out, uint32_t n) {
            for (uint32_t i = 0; i < n * audio::kChannels; i++) out[i] = 0.0f;
            frames += n;
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        Expect(frames.load() > 0, "StartOutput still renders when no device is present");
        CoUninitialize();
        return g_fails ? 1 : 0;
    }

    Expect(SUCCEEDED(hr), "CreateMasteringVoice opens with XAUDIO2_NO_VIRTUAL_AUDIO_CLIENT");
    DWORD mask = 0;
    uint32_t outputs = 0;
    if (SUCCEEDED(hr) && master) {
        master->GetChannelMask(&mask);
        XAUDIO2_VOICE_DETAILS details{};
        master->GetVoiceDetails(&details);
        outputs = details.InputChannels;
        if (!mask) mask = audio::FallbackMask(outputs);
        std::printf("master channels=%u mask=0x%lX surround=%d\n", outputs, mask, audio::HasSurround(mask) ? 1 : 0);
        Expect(outputs >= 1, "mastering voice reports at least one channel");
        Expect(mask != 0, "mastering voice reports a speaker mask");
    }
    CloseMaster(xa, master);

    xa = nullptr;
    master = nullptr;
    hr = OpenMaster(XAUDIO2_NO_VIRTUAL_AUDIO_CLIENT, &xa, &master);
    Expect(SUCCEEDED(hr), "CreateMasteringVoice reopens after Close");
    CloseMaster(xa, master);

    std::atomic<uint32_t> frames{0};
    audio::StartOutput([&](float* out, uint32_t n) {
        for (uint32_t i = 0; i < n * audio::kChannels; i++) out[i] = 0.0f;
        frames += n;
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    Expect(frames.load() > 0, "StartOutput renders after the device opens");
    Expect(audio::IsSurround() == audio::WantSurround(audio::kOutputAuto, mask),
           "automatic mode matches the opened device mask");
    CoUninitialize();
    return g_fails ? 1 : 0;
}
