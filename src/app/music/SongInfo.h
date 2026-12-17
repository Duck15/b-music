#pragma once

#include "app/music/MusicSearch.h"

#include <cstdint>
#include <string>
#include <vector>

namespace SongInfo {

    struct Fact {
        std::string title;
        std::vector<std::string> values;
    };

    struct Info {
        std::vector<Fact> facts;
        std::vector<MusicSearch::Song> similar;
        std::vector<MusicSearch::Playlist> playlists;
        int pending = 0;
        bool loaded = false;
        std::string problem;
    };

    const Info& info(std::int64_t song);
    void reload(std::int64_t song);
}
