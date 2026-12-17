#pragma once

#include <string>

namespace QrCode {
    void draw(const std::string& text, float x, float y, float box);
    void release();
}
