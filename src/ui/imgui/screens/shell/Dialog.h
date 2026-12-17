#pragma once

#include <functional>
#include <initializer_list>
#include <string>

namespace Dialog {

    using Body = std::function<void(float x, float y, float w, float h)>;

    constexpr float PAD = 20.0f;
    constexpr float HEADER = 52.0f;
    constexpr float BUTTON_H = 30.0f;
    constexpr float BUTTON_GAP = 8.0f;
    constexpr float FOOTER = BUTTON_H + PAD;
    constexpr float GAP = 16.0f;
    constexpr float FIELD_H = 34.0f;
    constexpr float FIELD_RADIUS = 8.0f;
    constexpr float ROW_H = 36.0f;
    constexpr float LABEL_H = 24.0f;
    constexpr float NOTE_H = 20.0f;
    constexpr float SPACE = 12.0f;

    struct Action {
        std::string id;
        std::string text;
        bool primary = false;
        bool blocked = false;
        bool busy = false;
    };

    bool header(const std::string& id, const std::string& title, float x, float y, float w);
    float buttonWidth(const std::string& text, int glyph = 0);
    bool button(const std::string& id, const std::string& text, float x, float y, float w, bool primary, bool blocked,
                bool busy = false, int glyph = 0);
    int footer(float x, float y, float w, float h, std::initializer_list<Action> actions);
    float footerTop(float y, float h);
    void note(const std::string& text, float x, float y, float w, bool problem);
    void label(const std::string& text, float x, float y);
    void fit(float bottom, bool footer = true);

    void open(const std::string& id, float width, float height, Body body,
              std::function<void()> closed = std::function<void()>());
    void close();
    void resize(const std::string& id, float width, float height);
    bool isOpen(const std::string& id);
    bool active();
    void closeAbove();
}
