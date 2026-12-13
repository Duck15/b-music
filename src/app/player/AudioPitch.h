#pragma once

namespace AudioPitch {

    void begin(const void* owner);
    void feed(const void* owner, const float* stereo, int frames, int rate, double at);
    bool measure(double from, double to, float& note);
    double reach();
}
