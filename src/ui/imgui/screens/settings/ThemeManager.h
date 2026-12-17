#pragma once

#include <string>

namespace ThemeManager {

    void draw(float left, float width, bool covered);
    int settingCount(const std::string& type);
    void settingRows(const std::string& type, float left, float width, float y, bool blocked);
}
