#pragma once

#include <memory>

namespace AudioPitch {

    struct Core;

    class Tracker {
    public:
        Tracker();
        ~Tracker();
        Tracker(const Tracker&) = delete;
        Tracker& operator=(const Tracker&) = delete;

        void feed(const float* stereo, int frames, int rate, double at);
        bool measure(double from, double to, float& note) const;
        double reach() const;

    private:
        std::unique_ptr<Core> core;
    };

    void begin(const void* owner);
    void feed(const void* owner, const float* stereo, int frames, int rate, double at);
    bool measure(double from, double to, float& note);
    double reach();
}
