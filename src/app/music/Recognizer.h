#pragma once

#include "app/music/MusicSearch.h"

#include <cstdint>
#include <string>
#include <vector>

namespace Recognizer {

    enum class Source { System, Microphone };
    enum class Phase { Idle, Listening, Found, Missed, Silent, Failed };

    struct Match {
        MusicSearch::Song song;
        std::int64_t startMs = 0;
    };

    bool systemSupported();
    Source source();
    void setSource(Source value);

    void start();
    void stop();
    void poll();

    Phase phase();
    float seconds();
    float level();
    const std::vector<Match>& matches();
    const std::string& problem();
}
