#include "app/player/AudioOutput.h"
#include "app/player/AudioPulse.h"
#include "app/player/MediaSession.h"

#include <miniaudio.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <vector>

namespace AudioOutput {

    namespace {
        constexpr float FADE_SECONDS = 0.015f;
        constexpr float MUSIC_FADE_SECONDS = 0.9f;
        constexpr float TAIL_SECONDS = 0.45f;
        constexpr float AUDIBLE = 0.001f;
        constexpr float SILENCE = 1e-7f;
        constexpr float BALANCE_TARGET = 0.15f;
        constexpr float BALANCE_MIN = 0.2f;
        constexpr float BALANCE_MAX = 2.0f;
        constexpr float BALANCE_CEILING = 0.98f;
        constexpr float BALANCE_WINDOW = 3.0f;
        constexpr float BALANCE_RISE = 2.0f;
        constexpr float BALANCE_DROP = 0.4f;
        constexpr float BALANCE_REST = 0.15f;
        constexpr float PEAK_RELEASE = 3.0f;
        constexpr std::chrono::seconds DEVICE_IDLE{2};
        constexpr std::chrono::seconds REVIVE_GAP{2};

        struct DeviceEntry {
            std::string name;
            ma_device_id id;
        };

        ma_context context;
        bool contextReady = false;
        ma_device audioDevice;
        bool ready = false;
        bool opened = false;
        int pinnedRate = 0;
        std::mutex sourceLock;
        std::shared_ptr<MediaSession> source;
        std::atomic<float> volume{1.0f};
        std::atomic<bool> fade{false};
        std::atomic<bool> balance{false};
        std::string preferredDevice;
        std::vector<DeviceEntry> deviceEntries;
        bool deviceCacheValid = false;
        std::chrono::steady_clock::time_point deviceAskedAt;
        std::chrono::steady_clock::time_point revivedAt;

        float gain = 0.0f;
        float balanceGain = 1.0f;
        float balancePower = 0.0f;
        float balancePeak = 0.0f;
        bool balancePrimed = false;
        bool balanceWasOn = false;
        std::vector<float> tail;
        size_t tailFrames = 0;
        size_t tailAt = 0;

        void render(ma_device* target, void* output, const void* input, ma_uint32 frameCount);

        bool ensureContext() {
            if (contextReady) {
                return true;
            }
            ma_context_config config = ma_context_config_init();
            if (ma_context_init(nullptr, 0, &config, &context) != MA_SUCCESS) {
                return false;
            }
            contextReady = true;
            return true;
        }

        void refreshDevices() {
            deviceEntries.clear();
            deviceCacheValid = true;
            if (!ensureContext()) {
                return;
            }
            ma_device_info* playback = nullptr;
            ma_uint32 count = 0;
            if (ma_context_get_devices(&context, &playback, &count, nullptr, nullptr) != MA_SUCCESS) {
                return;
            }
            for (ma_uint32 i = 0; i < count; i++) {
                if (playback[i].name[0] == '\0') {
                    continue;
                }
                bool duplicate = false;
                for (const DeviceEntry& entry : deviceEntries) {
                    if (entry.name == playback[i].name) {
                        duplicate = true;
                        break;
                    }
                }
                if (!duplicate) {
                    deviceEntries.push_back({playback[i].name, playback[i].id});
                }
            }
        }

        const ma_device_id* findDevice(const std::string& name) {
            if (name.empty()) {
                return nullptr;
            }
            for (const DeviceEntry& entry : deviceEntries) {
                if (entry.name == name) {
                    return &entry.id;
                }
            }
            refreshDevices();
            for (const DeviceEntry& entry : deviceEntries) {
                if (entry.name == name) {
                    return &entry.id;
                }
            }
            return nullptr;
        }

        bool startDevice() {
            ma_device_config config = ma_device_config_init(ma_device_type_playback);
            config.playback.format = ma_format_f32;
            config.playback.channels = 2;
            config.sampleRate = (ma_uint32) pinnedRate;
            config.dataCallback = render;
            const ma_device_id* selected = findDevice(preferredDevice);
            config.playback.pDeviceID = selected;
            ma_result result = MA_ERROR;
            if (ensureContext()) {
                result = ma_device_init(&context, &config, &audioDevice);
                if (result != MA_SUCCESS && selected != nullptr) {
                    config.playback.pDeviceID = nullptr;
                    result = ma_device_init(&context, &config, &audioDevice);
                }
            }
            if (result != MA_SUCCESS) {
                config.playback.pDeviceID = nullptr;
                result = ma_device_init(nullptr, &config, &audioDevice);
            }
            if (result != MA_SUCCESS) {
                return false;
            }
            if (ma_device_start(&audioDevice) != MA_SUCCESS) {
                ma_device_uninit(&audioDevice);
                return false;
            }
            ready = true;
            pinnedRate = (int) audioDevice.sampleRate;
            return true;
        }

        void resetLevels() {
            gain = 0.0f;
            balanceGain = 1.0f;
            balancePower = 0.0f;
            balancePeak = 0.0f;
            balancePrimed = false;
        }

        void restart() {
            {
                std::lock_guard<std::mutex> guard(sourceLock);
                resetLevels();
                tailFrames = 0;
                tailAt = 0;
            }
            if (ready) {
                ma_device_uninit(&audioDevice);
                ready = false;
            }
            deviceCacheValid = false;
            revivedAt = std::chrono::steady_clock::now();
            startDevice();
        }

        void keepTail(MediaSession* session) {
            tailFrames = 0;
            tailAt = 0;
            if (!ready || session == nullptr || !fade.load() || gain <= AUDIBLE) {
                return;
            }
            int frames = (int) (TAIL_SECONDS * (float) audioDevice.sampleRate);
            if (frames <= 0) {
                return;
            }
            tail.resize((size_t) frames * 2);
            int got = session->pull(tail.data(), frames);
            if (got <= 0) {
                return;
            }
            float scale = gain * balanceGain;
            for (int i = 0; i < got; i++) {
                float fall = scale * (1.0f - (float) (i + 1) / (float) got);
                tail[(size_t) i * 2] *= fall;
                tail[(size_t) i * 2 + 1] *= fall;
            }
            tailFrames = (size_t) got;
        }

        void updateBalance(const float* samples, int frames, float rate) {
            double sum = 0.0;
            float top = 0.0f;
            for (int i = 0; i < frames; i++) {
                float left = samples[i * 2];
                float right = samples[i * 2 + 1];
                sum += (double) left * left + (double) right * right;
                top = std::max(top, std::max(std::fabs(left), std::fabs(right)));
            }
            balancePeak = std::max(top, balancePeak * std::exp(-(float) frames / (rate * PEAK_RELEASE)));
            float power = (float) (sum / (2.0 * frames));
            if (power <= SILENCE) {
                return;
            }
            bool first = !balancePrimed;
            if (first) {
                balancePrimed = true;
                balancePower = power;
            } else {
                float window = 1.0f - std::exp(-(float) frames / (rate * BALANCE_WINDOW));
                balancePower += (power - balancePower) * window;
            }
            float rms = std::sqrt(std::max(balancePower, SILENCE));
            float wanted = std::clamp(BALANCE_TARGET / rms, BALANCE_MIN, BALANCE_MAX);
            if (first) {
                balanceGain = std::min(wanted, 1.0f);
                return;
            }
            float seconds = wanted < balanceGain ? BALANCE_DROP : BALANCE_RISE;
            float smooth = 1.0f - std::exp(-(float) frames / (rate * seconds));
            balanceGain += (wanted - balanceGain) * smooth;
        }

        void render(ma_device* target, void* output, const void*, ma_uint32 frameCount) {
            float* samples = (float*) output;
            std::memset(samples, 0, (size_t) frameCount * 2 * sizeof(float));
            std::lock_guard<std::mutex> guard(sourceLock);
            MediaSession* session = source.get();
            float wanted = session != nullptr && !session->paused() ? 1.0f : 0.0f;
            int pulled = 0;
            if (session != nullptr && (wanted > 0.0f || gain > 0.0001f)) {
                pulled = session->pull(samples, (int) frameCount);
            }
            AudioPulse::feed(samples, (int) frameCount, (int) target->sampleRate);
            float rate = target->sampleRate > 0 ? (float) target->sampleRate : 48000.0f;
            float fadeSeconds = fade.load() ? MUSIC_FADE_SECONDS : FADE_SECONDS;
            float fadeStep = 1.0f / (fadeSeconds * rate);
            float level = volume.load();
            bool useBalance = balance.load();
            if (useBalance != balanceWasOn) {
                balanceWasOn = useBalance;
                balancePower = 0.0f;
                balancePeak = 0.0f;
                balancePrimed = false;
            }
            float balanceFrom = balanceGain;
            float balanceTo = balanceFrom;
            if (useBalance) {
                if (pulled > 0) {
                    updateBalance(samples, pulled, rate);
                }
                float ceiling = balancePeak > SILENCE ? BALANCE_CEILING / balancePeak : BALANCE_MAX;
                balanceFrom = std::min(balanceFrom, ceiling);
                balanceTo = std::min(balanceGain, ceiling);
            } else if (balanceFrom != 1.0f) {
                float smooth = 1.0f - std::exp(-(float) frameCount / (rate * BALANCE_REST));
                balanceTo = balanceFrom + (1.0f - balanceFrom) * smooth;
            }
            float balanceStep = (balanceTo - balanceFrom) / (float) std::max<ma_uint32>(frameCount, 1);
            for (ma_uint32 i = 0; i < frameCount; i++) {
                gain += std::clamp(wanted - gain, -fadeStep, fadeStep);
                float scale = gain * level;
                scale *= balanceFrom + balanceStep * (float) (i + 1);
                samples[i * 2] *= scale;
                samples[i * 2 + 1] *= scale;
            }
            balanceGain = balanceTo;
            size_t rest = std::min<size_t>(tailFrames - tailAt, frameCount);
            for (size_t i = 0; i < rest; i++) {
                samples[i * 2] += tail[(tailAt + i) * 2] * level;
                samples[i * 2 + 1] += tail[(tailAt + i) * 2 + 1] * level;
            }
            tailAt += rest;
        }
    }

    bool open() {
        if (ready) {
            return true;
        }
        if (!startDevice()) {
            return false;
        }
        opened = true;
        return true;
    }

    void close() {
        opened = false;
        if (ready) {
            ma_device_uninit(&audioDevice);
            ready = false;
        }
        if (contextReady) {
            ma_context_uninit(&context);
            contextReady = false;
        }
        deviceEntries.clear();
        deviceCacheValid = false;
        pinnedRate = 0;
        AudioPulse::clear();
        std::lock_guard<std::mutex> guard(sourceLock);
        source.reset();
        tailFrames = 0;
        tailAt = 0;
    }

    void revive() {
        if (!opened) {
            return;
        }
        if (ready && ma_device_get_state(&audioDevice) != ma_device_state_stopped) {
            return;
        }
        if (std::chrono::steady_clock::now() - revivedAt < REVIVE_GAP) {
            return;
        }
        restart();
    }

    int sampleRate() {
        return ready ? (int) audioDevice.sampleRate : 0;
    }

    void attach(std::shared_ptr<MediaSession> session) {
        std::shared_ptr<MediaSession> previous;
        {
            std::lock_guard<std::mutex> guard(sourceLock);
            if (source == session) {
                return;
            }
            if (source) {
                keepTail(source.get());
            }
            previous = std::move(source);
            source = std::move(session);
            resetLevels();
        }
    }

    void detach(const MediaSession* session) {
        std::shared_ptr<MediaSession> previous;
        {
            std::lock_guard<std::mutex> guard(sourceLock);
            if (source.get() != session) {
                return;
            }
            keepTail(source.get());
            previous = std::move(source);
            resetLevels();
        }
    }

    void setVolume(float value) {
        volume = std::clamp(value, 0.0f, 1.0f);
    }

    void setFade(bool enabled) {
        fade = enabled;
    }

    void setBalance(bool enabled) {
        balance = enabled;
    }

    std::vector<std::string> devices() {
        std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
        bool returned = now - deviceAskedAt > DEVICE_IDLE;
        deviceAskedAt = now;
        if (!deviceCacheValid || returned) {
            refreshDevices();
        }
        std::vector<std::string> names;
        names.reserve(deviceEntries.size());
        for (const DeviceEntry& entry : deviceEntries) {
            names.push_back(entry.name);
        }
        return names;
    }

    void setDevice(const std::string& name) {
        if (name == preferredDevice) {
            return;
        }
        preferredDevice = name;
        deviceCacheValid = false;
        if (opened) {
            restart();
        }
    }
}
