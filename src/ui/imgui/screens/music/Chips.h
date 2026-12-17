#pragma once

#include <string>
#include <vector>

namespace Chips {

    constexpr float HEIGHT = 28.0f;
    constexpr float GAP = 8.0f;

    struct Chip {
        std::string label;
        int glyph = 0;
    };

    float width(const Chip& chip);
    bool draw(const std::string& id, const Chip& chip, float x, float y, bool selected, bool blocked);
    float flowHeight(const std::vector<Chip>& chips, float width);
    int flow(const std::string& id, const std::vector<Chip>& chips, int selected, float left, float right, float y,
             float top, float bottom, bool blocked);
}
