#pragma once

#include <core/base/types.hpp>

#include <string>
#include <string_view>
#include <vector>

namespace TtmlLyrics {

    struct Document {
        std::vector<b_music_base_ncm::LyricLine> lines;
        std::string contributor;
    };

    Document parse(std::string_view xml);
}
