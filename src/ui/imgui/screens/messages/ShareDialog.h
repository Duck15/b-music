#pragma once

#include "app/music/Share.h"

#include <cstdint>
#include <string>

namespace ShareDialog {

    struct Subject {
        Share::Kind kind = Share::Kind::Song;
        std::int64_t id = 0;
        std::string name;
        std::string detail;
        std::string cover;
    };

    void open(const Subject& subject);
}
