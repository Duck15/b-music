#include "ui/imgui/screens/music/Chips.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"

namespace Chips {

    namespace {
        constexpr float PAD = 14.0f;
        constexpr float GLYPH_W = 16.0f;
        constexpr float GLYPH_SIZE = 11.0f;
    }

    float width(const Chip& chip) {
        return UiFont::width(chip.label, UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + PAD * 2.0f +
                (chip.glyph != 0 ? GLYPH_W : 0.0f);
    }

    bool draw(const std::string& id, const Chip& chip, float x, float y, bool selected, bool blocked) {
        float w = width(chip);
        bool hovered = !blocked && NewUi::hit(x, y, w, HEIGHT);
        float lit = UiState::motion(id + "#hover", hovered ? 1.0f : 0.0f, 20.0f);
        UiRender::roundRect(x, y, w, HEIGHT, HEIGHT * 0.5f,
                            selected ? UiTheme::accentSoft(60) : UiTheme::surfaceRaised());
        if (lit > 0.001f) {
            UiRender::roundRect(x, y, w, HEIGHT, HEIGHT * 0.5f, UiTheme::overlay(Ui::round(14 * lit)));
        }
        uint32_t ink = selected ? UiTheme::accentText() : UiTheme::textSecondary();
        UiRender::textLine(chip.label, x + PAD, y, HEIGHT, ink, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
        if (chip.glyph != 0) {
            UiWidgets::icon(Ui::glyph(chip.glyph), x + w - PAD - GLYPH_W * 0.5f + 4.0f, y + HEIGHT * 0.5f, ink,
                            GLYPH_SIZE);
        }
        if (hovered) {
            UiCursor::hand();
        }
        if (!blocked && NewUi::click(x, y, w, HEIGHT)) {
            UiSound::request(UiSound::TICK);
            return true;
        }
        return false;
    }

    float flowHeight(const std::vector<Chip>& chips, float width) {
        if (chips.empty()) {
            return 0.0f;
        }
        float x = 0.0f;
        int rows = 1;
        for (const Chip& chip : chips) {
            float w = Chips::width(chip);
            if (x > 0.0f && x + w > width) {
                rows++;
                x = 0.0f;
            }
            x += w + GAP;
        }
        return (float) rows * HEIGHT + (float) (rows - 1) * GAP;
    }

    int flow(const std::string& id, const std::vector<Chip>& chips, int selected, float left, float right, float y,
             float top, float bottom, bool blocked) {
        float x = left;
        int clicked = -1;
        for (size_t i = 0; i < chips.size(); i++) {
            float w = width(chips[i]);
            if (x > left && x + w > right) {
                x = left;
                y += HEIGHT + GAP;
            }
            if (y + HEIGHT > top && y < bottom &&
                draw(id + "#" + std::to_string(i), chips[i], x, y, (int) i == selected, blocked)) {
                clicked = (int) i;
            }
            x += w + GAP;
        }
        return clicked;
    }
}
