#pragma once

#include "common.h"
#include "pak_reader.h"

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mmsystem.h>
#include <shlwapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

class MusicPlayer {
public:
    MusicPlayer() = default;
    ~MusicPlayer() { Stop(false); }

    MusicPlayer(const MusicPlayer&) = delete;
    MusicPlayer& operator=(const MusicPlayer&) = delete;

    // loads external music.* next to exe first, otherwise reads from embedded assets.pak
    bool Start(const std::wstring& exeDir, const PakArchive& pak, float initialVolume, bool startAudible) {
        if (running_.load()) return true;

        std::vector<uint8_t> audioBytes;
        std::wstring mimeType;
        std::wstring originName;

        struct Candidate {
            const char* name;
            const wchar_t* wname;
            const wchar_t* mime;
        };
        static const Candidate kCandidates[] = {
            {"music.mp3",  L"music.mp3",  L"audio/mpeg"},
            {"music.wav",  L"music.wav",  L"audio/wav"},
            {"music.m4a",  L"music.m4a",  L"audio/mp4"},
            {"music.aac",  L"music.aac",  L"audio/aac"},
            {"music.flac", L"music.flac", L"audio/flac"},
        };

        for (const auto& c : kCandidates) {
            fs::path extPath = fs::path(exeDir) / c.wname;
            if (fs::exists(extPath)) {
                std::ifstream in(extPath, std::ios::binary);
                if (in) {
                    audioBytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
                    if (!audioBytes.empty()) {
                        mimeType = c.mime;
                        originName = c.wname;
                        break;
                    }
                }
            }
        }

        if (audioBytes.empty()) {
            for (const auto& c : kCandidates) {
                std::string pakMime;
                if (pak.Read(std::string("assets.local/") + c.name, audioBytes, pakMime) && !audioBytes.empty()) {
                    mimeType = c.mime;
                    originName = c.wname;
                    break;
                }
            }
        }

        if (audioBytes.empty()) {
            hasTrack_.store(false);
            return false;
        }

        hasTrack_.store(true);
        userVolume_.store(std::clamp(initialVolume, 0.0f, 1.0f));
        targetGain_.store(startAudible ? std::clamp(initialVolume, 0.0f, 1.0f) : 0.0f);
        fadeMs_.store(500.0f);
        stopFlag_.store(false);
        running_.store(true);

        worker_ = std::thread(&MusicPlayer::AudioThreadProc, this, std::move(audioBytes), mimeType, originName);
        return true;
    }

    bool HasTrack() const { return hasTrack_.load(); }

    void SetUserVolume(float vol, bool audible) {
        vol = std::clamp(vol, 0.0f, 1.0f);
        userVolume_.store(vol);
        fadeMs_.store(80.0f);
        targetGain_.store(audible ? vol : 0.0f);
    }

    void SetAudible(bool audible, float fadeDurationMs = 350.0f) {
        fadeMs_.store((std::max)(30.0f, fadeDurationMs));
        targetGain_.store(audible ? userVolume_.load() : 0.0f);
    }

    void Stop(bool fadeOut) {
        if (!running_.load()) return;

        if (fadeOut && targetGain_.load() > 0.001f) {
            fadeMs_.store(170.0f);
            targetGain_.store(0.0f);
            for (int i = 0; i < 22; ++i) {
                if (currentGain_.load() <= 0.002f) break;
                Sleep(10);
            }
        }

        stopFlag_.store(true);
        if (wakeEvent_) SetEvent(wakeEvent_);
        if (worker_.joinable()) worker_.join();
        running_.store(false);
    }

private:
    void AudioThreadProc(std::vector<uint8_t> audioBytes, std::wstring mimeType, std::wstring originName) {
        HRESULT comHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        bool comInit = SUCCEEDED(comHr);

        bool mfInit = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE));
        if (!mfInit) {
            if (comInit) CoUninitialize();
            running_.store(false);
            return;
        }

        Microsoft::WRL::ComPtr<IStream> memStream;
        memStream.Attach(SHCreateMemStream(audioBytes.data(), static_cast<UINT>(audioBytes.size())));

        Microsoft::WRL::ComPtr<IMFByteStream> byteStream;
        Microsoft::WRL::ComPtr<IMFSourceReader> reader;
        UINT32 sampleRate = 44100;
        UINT32 channels = 2;

        bool readerOk = false;
        if (memStream && SUCCEEDED(MFCreateMFByteStreamOnStream(memStream.Get(), &byteStream))) {
            Microsoft::WRL::ComPtr<IMFAttributes> bsAttrs;
            if (SUCCEEDED(byteStream.As(&bsAttrs))) {
                bsAttrs->SetString(MF_BYTESTREAM_CONTENT_TYPE, mimeType.c_str());
                bsAttrs->SetString(MF_BYTESTREAM_ORIGIN_NAME, originName.c_str());
            }

            if (SUCCEEDED(MFCreateSourceReaderFromByteStream(byteStream.Get(), nullptr, &reader))) {
                reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
                reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), TRUE);

                Microsoft::WRL::ComPtr<IMFMediaType> partialType;
                if (SUCCEEDED(MFCreateMediaType(&partialType))) {
                    partialType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
                    partialType->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
                    partialType->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);

                    if (SUCCEEDED(reader->SetCurrentMediaType(
                            static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr, partialType.Get()))) {
                        Microsoft::WRL::ComPtr<IMFMediaType> outType;
                        if (SUCCEEDED(reader->GetCurrentMediaType(
                                static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), &outType))) {
                            outType->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &sampleRate);
                            outType->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels);
                            if (sampleRate < 8000 || sampleRate > 192000) sampleRate = 44100;
                            if (channels < 1 || channels > 2) channels = 2;
                            readerOk = true;
                        }
                    }
                }
            }
        }

        if (readerOk) {
            HANDLE ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            wakeEvent_ = ev;

            WAVEFORMATEX wfx{};
            wfx.wFormatTag = WAVE_FORMAT_PCM;
            wfx.nChannels = static_cast<WORD>(channels);
            wfx.nSamplesPerSec = sampleRate;
            wfx.wBitsPerSample = 16;
            wfx.nBlockAlign = static_cast<WORD>(channels * 2);
            wfx.nAvgBytesPerSec = sampleRate * wfx.nBlockAlign;

            HWAVEOUT hWaveOut = nullptr;
            if (ev && waveOutOpen(&hWaveOut, WAVE_MAPPER, &wfx, reinterpret_cast<DWORD_PTR>(ev), 0, CALLBACK_EVENT) == MMSYSERR_NOERROR) {
                // 4 buffers x ~40ms each keeps latency low for instant fading and uses <64KB RAM
                constexpr int kNumBufs = 4;
                const size_t framesPerBuf = (std::max)(static_cast<size_t>(512), static_cast<size_t>(sampleRate / 25));
                const size_t samplesPerBuf = framesPerBuf * channels;

                std::vector<int16_t> pcmBufs[kNumBufs];
                WAVEHDR hdrs[kNumBufs]{};
                for (int i = 0; i < kNumBufs; ++i) {
                    pcmBufs[i].assign(samplesPerBuf, 0);
                    hdrs[i].lpData = reinterpret_cast<LPSTR>(pcmBufs[i].data());
                    hdrs[i].dwBufferLength = static_cast<DWORD>(samplesPerBuf * sizeof(int16_t));
                    waveOutPrepareHeader(hWaveOut, &hdrs[i], sizeof(WAVEHDR));
                    hdrs[i].dwFlags |= WHDR_DONE;
                }

                std::vector<int16_t> decodeQueue;
                size_t decodeReadPos = 0;
                float gain = 0.0f;

                auto refillDecodeQueue = [&](size_t neededSamples) -> bool {
                    int loopGuard = 0;
                    while ((decodeQueue.size() - decodeReadPos) < neededSamples && !stopFlag_.load()) {
                        // compact queue when read cursor gets large
                        if (decodeReadPos > 32768) {
                            decodeQueue.erase(decodeQueue.begin(), decodeQueue.begin() + static_cast<ptrdiff_t>(decodeReadPos));
                            decodeReadPos = 0;
                        }

                        DWORD streamIdx = 0;
                        DWORD flags = 0;
                        LONGLONG ts = 0;
                        Microsoft::WRL::ComPtr<IMFSample> sample;
                        HRESULT hr = reader->ReadSample(
                            static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM),
                            0, &streamIdx, &flags, &ts, &sample);

                        if (FAILED(hr)) return false;

                        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
                            if (++loopGuard > 3) return false;
                            PROPVARIANT pos0;
                            PropVariantInit(&pos0);
                            pos0.vt = VT_I8;
                            pos0.hVal.QuadPart = 0;
                            reader->SetCurrentPosition(GUID_NULL, pos0);
                            PropVariantClear(&pos0);
                            continue;
                        }

                        if (!sample) continue;
                        loopGuard = 0;

                        Microsoft::WRL::ComPtr<IMFMediaBuffer> buf;
                        if (FAILED(sample->ConvertToContiguousBuffer(&buf)) || !buf) continue;

                        BYTE* dataPtr = nullptr;
                        DWORD maxLen = 0, curLen = 0;
                        if (SUCCEEDED(buf->Lock(&dataPtr, &maxLen, &curLen)) && dataPtr && curLen >= 2) {
                            size_t count = curLen / sizeof(int16_t);
                            size_t prevSize = decodeQueue.size();
                            decodeQueue.resize(prevSize + count);
                            std::memcpy(decodeQueue.data() + prevSize, dataPtr, count * sizeof(int16_t));
                            buf->Unlock();
                        }
                    }
                    return (decodeQueue.size() - decodeReadPos) >= neededSamples;
                };

                while (!stopFlag_.load()) {
                    bool queuedAny = false;
                    for (int i = 0; i < kNumBufs && !stopFlag_.load(); ++i) {
                        if (!(hdrs[i].dwFlags & WHDR_DONE)) continue;

                        float target = targetGain_.load();
                        float fadeMs = fadeMs_.load();
                        float maxStep = 1.0f / (std::max)(1.0f, (sampleRate * fadeMs) / 1000.0f);

                        // while fully silent (tabbed out or in-game), skip decoding so CPU stays near 0%
                        if (gain <= 0.0002f && target <= 0.0002f) {
                            gain = 0.0f;
                            currentGain_.store(0.0f);
                            std::memset(pcmBufs[i].data(), 0, samplesPerBuf * sizeof(int16_t));
                        } else {
                            if (!refillDecodeQueue(samplesPerBuf)) {
                                std::memset(pcmBufs[i].data(), 0, samplesPerBuf * sizeof(int16_t));
                            } else {
                                const int16_t* src = decodeQueue.data() + decodeReadPos;
                                int16_t* dst = pcmBufs[i].data();

                                // perceptual taper (x^1.6) makes low slider values feel smooth and subtle
                                for (size_t f = 0; f < framesPerBuf; ++f) {
                                    float diff = target - gain;
                                    if (std::fabs(diff) <= maxStep) gain = target;
                                    else gain += (diff > 0.0f ? maxStep : -maxStep);

                                    float amp = std::pow(std::clamp(gain, 0.0f, 1.0f), 1.6f);
                                    for (UINT32 ch = 0; ch < channels; ++ch) {
                                        size_t idx = f * channels + ch;
                                        float scaled = static_cast<float>(src[idx]) * amp;
                                        int32_t clamped = static_cast<int32_t>(std::clamp(scaled, -32767.0f, 32767.0f));
                                        dst[idx] = static_cast<int16_t>(clamped);
                                    }
                                }
                                decodeReadPos += samplesPerBuf;
                                currentGain_.store(gain);
                            }
                        }

                        waveOutWrite(hWaveOut, &hdrs[i], sizeof(WAVEHDR));
                        queuedAny = true;
                    }

                    if (!queuedAny) {
                        WaitForSingleObject(ev, 50);
                    }
                }

                waveOutReset(hWaveOut);
                for (int i = 0; i < kNumBufs; ++i) {
                    waveOutUnprepareHeader(hWaveOut, &hdrs[i], sizeof(WAVEHDR));
                }
                waveOutClose(hWaveOut);
            }

            wakeEvent_ = nullptr;
            if (ev) CloseHandle(ev);
        }

        reader.Reset();
        byteStream.Reset();
        memStream.Reset();
        MFShutdown();
        if (comInit) CoUninitialize();
        running_.store(false);
    }

    std::atomic<bool> hasTrack_{false};
    std::atomic<bool> running_{false};
    std::atomic<bool> stopFlag_{false};
    std::atomic<float> userVolume_{0.18f};
    std::atomic<float> targetGain_{0.0f};
    std::atomic<float> currentGain_{0.0f};
    std::atomic<float> fadeMs_{450.0f};
    HANDLE wakeEvent_ = nullptr;
    std::thread worker_;
};
