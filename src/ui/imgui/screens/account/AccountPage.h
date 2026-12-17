#pragma once

namespace AccountPage {

    float badgeWidth(bool compact);
    void badge(float x, float centerY, bool compact);
    void anchor(float right, float top);
    void toggle();
    void close();
    bool isOpen();
}
