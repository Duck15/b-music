#pragma once

#include <string>

namespace LyricFonts {

    struct Choice {
        std::string name;
        std::string style;
        std::string file;
        int face = 0;
        int weight = 0;
    };

    void sync();
    Choice current(int slot);
    void set(int slot, const Choice& choice);
    std::string label(int slot);
}
