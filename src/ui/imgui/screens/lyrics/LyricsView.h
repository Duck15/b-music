#pragma once

namespace LyricsView {

    void draw(float x, float y, float w, float h, float alpha, bool blocked);
    void reset();
    bool motion();
    void setMotion(bool on);
    bool staged();
    float railRow(float right, float cy, bool blocked);
}
