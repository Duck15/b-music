#include "app/player/AudioPitch.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <utility>
#include <vector>

namespace AudioPitch {

    namespace {
        constexpr int SIZE = 2048;
        constexpr int HOP = 512;
        constexpr int HALF = SIZE / 2;
        constexpr float PI = 3.14159265358979f;
        constexpr float TARGET_RATE = 22050.0f;
        constexpr float LOWEST = 110.0f;
        constexpr int PER_OCTAVE = 60;
        constexpr int CANDIDATES = PER_OCTAVE * 3 + 1;
        constexpr int HARMONICS = 8;
        constexpr float HARMONIC_DECAY = 0.85f;
        constexpr float UNDERTONES[] = {0.5f, 1.5f, 2.5f};
        constexpr int PARTIALS = HARMONICS + 3;
        constexpr float UNDERTONE_WEIGHT = 0.5f;
        constexpr float CUT = 300.0f;
        constexpr double SLOTS = 50.0;
        constexpr size_t SLOT_LIMIT = 50 * 60 * 180;
        constexpr size_t SLOT_ROOM = 3000;
        constexpr double JUMP = 0.05;
        constexpr size_t ENOUGH = 12;

        struct Tap {
            int bin = 0;
            float blend = 0.0f;
            float gain = 0.0f;
        };
    }

    struct Core {
        std::mutex lock;
        const void* tracked = nullptr;
        std::vector<float> notes;
        std::vector<float> weights;
        double reached = 0.0;

        int sourceRate = 0;
        int factor = 1;
        float analysisRate = TARGET_RATE;
        float window[SIZE];
        float buffer[SIZE];
        float real[SIZE];
        float imag[SIZE];
        float level[HALF + 2];
        float ramp[HALF + 1];
        int order[SIZE];
        float turnReal[HALF];
        float turnImag[HALF];
        bool prepared = false;
        std::vector<Tap> taps;
        int filled = 0;
        float carry = 0.0f;
        int carried = 0;
        double clock = 0.0;
        double head = 0.0;

        void prepare() {
            if (prepared) {
                return;
            }
            prepared = true;
            int bits = 0;
            while ((1 << bits) < SIZE) {
                bits++;
            }
            for (int i = 0; i < SIZE; i++) {
                int flipped = 0;
                for (int b = 0; b < bits; b++) {
                    flipped |= ((i >> b) & 1) << (bits - 1 - b);
                }
                order[i] = flipped;
                window[i] = 0.5f - 0.5f * std::cos(2.0f * PI * (float) i / (float) (SIZE - 1));
            }
            for (int i = 0; i < HALF; i++) {
                turnReal[i] = std::cos(2.0f * PI * (float) i / (float) SIZE);
                turnImag[i] = -std::sin(2.0f * PI * (float) i / (float) SIZE);
            }
        }

        void configure(int rate) {
            prepare();
            sourceRate = rate;
            factor = std::max(1, (int) std::lround((float) rate / TARGET_RATE));
            analysisRate = (float) rate / (float) factor;
            for (int i = 0; i <= HALF; i++) {
                float frequency = (float) i * analysisRate / (float) SIZE;
                ramp[i] = std::clamp((frequency - CUT * 0.8f) / (CUT * 0.4f), 0.0f, 1.0f);
            }
            taps.assign((size_t) CANDIDATES * PARTIALS, Tap());
            for (int c = 0; c < CANDIDATES; c++) {
                float base = LOWEST * std::pow(2.0f, (float) c / (float) PER_OCTAVE);
                for (int p = 0; p < PARTIALS; p++) {
                    bool harmonic = p < HARMONICS;
                    float multiple = harmonic ? (float) (p + 1) : UNDERTONES[p - HARMONICS];
                    float at = base * multiple * (float) SIZE / analysisRate;
                    if (at >= (float) (HALF - 1)) {
                        continue;
                    }
                    Tap& tap = taps[(size_t) c * PARTIALS + (size_t) p];
                    tap.bin = (int) at;
                    tap.blend = at - (float) tap.bin;
                    tap.gain = harmonic ? std::pow(HARMONIC_DECAY, (float) p) : -UNDERTONE_WEIGHT;
                }
            }
            filled = 0;
            carry = 0.0f;
            carried = 0;
        }

        void transform() {
            for (int i = 0; i < SIZE; i++) {
                real[order[i]] = buffer[i] * window[i];
                imag[i] = 0.0f;
            }
            for (int span = 2; span <= SIZE; span <<= 1) {
                int half = span >> 1;
                int stride = SIZE / span;
                for (int start = 0; start < SIZE; start += span) {
                    for (int k = 0; k < half; k++) {
                        float wr = turnReal[k * stride];
                        float wi = turnImag[k * stride];
                        int a = start + k;
                        int b = a + half;
                        float tr = real[b] * wr - imag[b] * wi;
                        float ti = real[b] * wi + imag[b] * wr;
                        real[b] = real[a] - tr;
                        imag[b] = imag[a] - ti;
                        real[a] += tr;
                        imag[a] += ti;
                    }
                }
            }
        }

        void analyse() {
            transform();
            for (int i = 0; i <= HALF; i++) {
                level[i] = std::sqrt(real[i] * real[i] + imag[i] * imag[i]) * ramp[i];
            }
            level[HALF + 1] = 0.0f;
            int best = 0;
            float peak = 0.0f;
            for (int c = 0; c < CANDIDATES; c++) {
                const Tap* row = &taps[(size_t) c * PARTIALS];
                float sum = 0.0f;
                for (int p = 0; p < PARTIALS; p++) {
                    const Tap& tap = row[p];
                    sum += tap.gain * (level[tap.bin] * (1.0f - tap.blend) + level[tap.bin + 1] * tap.blend);
                }
                if (sum > peak) {
                    peak = sum;
                    best = c;
                }
            }
            double centre = head + (double) HALF / (double) analysisRate;
            if (centre < 0.0) {
                return;
            }
            size_t slot = (size_t) (centre * SLOTS);
            if (slot >= SLOT_LIMIT) {
                return;
            }
            if (slot >= notes.size()) {
                notes.resize(slot + SLOT_ROOM, 0.0f);
                weights.resize(slot + SLOT_ROOM, 0.0f);
            }
            float frequency = LOWEST * std::pow(2.0f, (float) best / (float) PER_OCTAVE);
            notes[slot] = 69.0f + 12.0f * std::log2(frequency / 440.0f);
            weights[slot] = peak * peak;
            reached = std::max(reached, centre);
        }

        void begin(const void* owner) {
            std::lock_guard<std::mutex> guard(lock);
            tracked = owner;
            notes.clear();
            weights.clear();
            reached = 0.0;
            filled = 0;
            carry = 0.0f;
            carried = 0;
            clock = 0.0;
            head = 0.0;
        }

        void feed(const void* owner, const float* stereo, int frames, int rate, double at) {
            if (frames <= 0 || rate <= 0) {
                return;
            }
            std::lock_guard<std::mutex> guard(lock);
            if (owner != tracked) {
                return;
            }
            if (rate != sourceRate) {
                configure(rate);
                head = clock;
            }
            if (at >= 0.0 && std::fabs(at - clock) > JUMP) {
                filled = 0;
                carry = 0.0f;
                carried = 0;
                clock = at;
                head = at;
            }
            for (int i = 0; i < frames; i++) {
                carry += (stereo[i * 2] + stereo[i * 2 + 1]) * 0.5f;
                if (++carried < factor) {
                    continue;
                }
                buffer[filled++] = carry / (float) factor;
                carry = 0.0f;
                carried = 0;
                if (filled == SIZE) {
                    analyse();
                    std::memmove(buffer, buffer + HOP, (size_t) (SIZE - HOP) * sizeof(float));
                    filled = SIZE - HOP;
                    head += (double) HOP / (double) analysisRate;
                }
            }
            clock += (double) frames / (double) rate;
        }

        bool measure(double from, double to, float& note) {
            std::lock_guard<std::mutex> guard(lock);
            if (to <= from || notes.empty()) {
                return false;
            }
            size_t first = (size_t) (std::max(0.0, from) * SLOTS);
            size_t last = std::min(notes.size(), (size_t) (std::max(0.0, to) * SLOTS) + 1);
            std::vector<std::pair<float, float>> heard;
            float total = 0.0f;
            for (size_t i = first; i < last; i++) {
                if (weights[i] > 0.0f) {
                    heard.emplace_back(notes[i], weights[i]);
                    total += weights[i];
                }
            }
            if (heard.size() < ENOUGH || total <= 0.0f) {
                return false;
            }
            std::sort(heard.begin(), heard.end());
            float seen = 0.0f;
            for (const std::pair<float, float>& entry : heard) {
                seen += entry.second;
                if (seen >= total * 0.5f) {
                    note = entry.first;
                    return true;
                }
            }
            note = heard.back().first;
            return true;
        }

        double reach() {
            std::lock_guard<std::mutex> guard(lock);
            return reached;
        }
    };

    Tracker::Tracker() : core(std::make_unique<Core>()) {
    }

    Tracker::~Tracker() = default;

    void Tracker::feed(const float* stereo, int frames, int rate, double at) {
        core->feed(nullptr, stereo, frames, rate, at);
    }

    bool Tracker::measure(double from, double to, float& note) const {
        return core->measure(from, to, note);
    }

    double Tracker::reach() const {
        return core->reach();
    }

    namespace {
        Core live;
    }

    void begin(const void* owner) {
        live.begin(owner);
    }

    void feed(const void* owner, const float* stereo, int frames, int rate, double at) {
        live.feed(owner, stereo, frames, rate, at);
    }

    bool measure(double from, double to, float& note) {
        return live.measure(from, to, note);
    }

    double reach() {
        return live.reach();
    }
}
