#pragma once

#include <cstdint>

namespace AudioPulse {

    constexpr int BANDS = 5;

    struct Frame {
        float level = 0.0f;
        float bands[BANDS] = {};
        float strength = 0.0f;
        std::uint32_t beats = 0;
        float tempo = 0.0f;
    };

    void feed(const float* stereo, int frames, int rate);
    void clear();
    Frame read();
}
