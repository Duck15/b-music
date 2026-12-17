#pragma once

#include "app/music/MusicSearch.h"

#include <cstdint>
#include <string>
#include <vector>

namespace Featured {

    struct Plaza {
        std::vector<MusicSearch::Playlist> playlists;
        int offset = 0;
        std::int64_t before = 0;
        bool more = true;
        bool loading = false;
        std::string problem;
    };

    struct Preview {
        std::string name;
        std::string artist;
    };

    struct Chart {
        std::int64_t id = 0;
        std::string name;
        std::string cover;
        std::string update;
        std::int64_t plays = 0;
        std::vector<Preview> preview;
    };

    struct Charts {
        std::vector<Chart> official;
        std::vector<Chart> others;
        bool loading = false;
        bool loaded = false;
        std::string problem;
    };

    struct Albums {
        std::vector<MusicSearch::Album> albums;
        int offset = 0;
        bool more = true;
        bool loading = false;
        std::string problem;
    };

    const Plaza& plaza(const std::string& category, bool quality);
    void morePlaza(const std::string& category, bool quality);
    const Charts& charts();
    void refreshCharts();
    const Albums& albums(const std::string& area);
    void moreAlbums(const std::string& area);
}
