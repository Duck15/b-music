#pragma once

#include <cstdint>

namespace UserPage {

    enum class Section { Playlists, Follows, Fans };

    void open(std::int64_t id);
    void show(std::int64_t id, Section section);
    void draw(std::int64_t id);
}
