#include "ColorPickerWidget.h"
#include "ui/imgui/panel/Icon.h"
#include "InputWidget.h"
#include "../menu/ContextMenu.h"
#include "../panel/NewUi.h"
#include "../panel/UiCommon.h"
#include "../panel/UiCursor.h"
#include "../panel/UiFont.h"
#include "../panel/UiRender.h"
#include "../panel/UiState.h"
#include "../panel/UiTheme.h"
#include "../panel/UiWidgets.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <unordered_map>

namespace {
    struct PickerHsb {
        uint32_t rgb = 0;
        float h = 0.0f;
        float s = 0.0f;
        float v = 0.0f;
    };

    std::unordered_map<std::string, PickerHsb> pickerHsbCache;
}

ColorPickerWidget::ColorPickerWidget(std::shared_ptr<ColorValue> color, bool square, bool accepts)
    : Widget(color->owner),
      color(std::move(color)),
      square(square),
      accepts(accepts) {}

bool ColorPickerWidget::modeMenuShown() const {
    return id == NewUi::pickerModeOwner || UiState::getOrDefault("pickerMode#open" + id, 0.0f) > 0.002f;
}

bool ColorPickerWidget::dragging(const char* part, float areaX, float areaY, float areaW, float areaH, float menuX,
                                 float menuY, float menuW, float menuH, bool extraHit) const {
    std::string key = id + "#" + part;
    if (NewUi::draggingPicker == key) {
        if (!accepts || !NewUi::mouseDown) {
            NewUi::draggingPicker.clear();
            return false;
        }
        return true;
    }
    if (!NewUi::draggingPicker.empty()) {
        return false;
    }
    bool hitArea = NewUi::hit(areaX, areaY, areaW, areaH) || extraHit;
    bool blockedByMenu = NewUi::insideRect(modeMenuShown(), menuX, menuY, menuW, menuH);
    if (accepts && NewUi::pendingClick && !NewUi::clickConsumed && hitArea && !blockedByMenu) {
        NewUi::clickConsumed = true;
        NewUi::draggingPicker = key;
        if (id == NewUi::pickerModeOwner) {
            NewUi::pickerModeOwner.clear();
            NewUi::pickerModeMenu.closeChild();
        }
        return true;
    }
    return false;
}

void ColorPickerWidget::wheel(float areaX, float areaY, float areaW, float areaH, const std::string& channel) {
    if (accepts && !modeMenuShown() && NewUi::hit(areaX, areaY, areaW, areaH)) {
        NewUi::hoveredColor = color;
        NewUi::hoveredColorChannel = channel;
    }
}

void ColorPickerWidget::paint() {
    NewUi::pickerModeMenu.fill(NewUi::pickerModes());
    float menuW = NewUi::pickerModeMenu.menuWidth();
    float menuH = NewUi::pickerModeMenu.menuHeight();
    float menuX = x + 13;
    float menuY = y + h - 13 - 24 - menuH - 6;
    bool menuShown = modeMenuShown();
    uint32_t argb = color->get();
    uint32_t rgb = argb & 0xFFFFFFu;
    int alpha = color->opaque ? 0xFF : (argb >> 24) & 0xFF;
    float hsb[3];
    Ui::rgbToHsb((argb >> 16) & 0xFF, (argb >> 8) & 0xFF, argb & 0xFF, hsb);
    auto cached = pickerHsbCache.find(id);
    if (cached != pickerHsbCache.end() && cached->second.rgb == rgb) {
        if (hsb[1] <= 0.0f) {
            hsb[0] = cached->second.h;
        } else if (hsb[0] == 0.0f && cached->second.h > 0.999f) {
            hsb[0] = cached->second.h;
        }
        if (hsb[2] <= 0.0f) {
            hsb[1] = cached->second.s;
        }
    } else {
        if (cached != pickerHsbCache.end() && hsb[1] <= 0.0f) {
            hsb[0] = cached->second.h;
        }
        if (cached != pickerHsbCache.end() && hsb[2] <= 0.0f) {
            hsb[1] = cached->second.s;
        }
        pickerHsbCache[id] = {rgb, hsb[0], hsb[1], hsb[2]};
    }

    float fieldX = x + 13;
    float fieldY = y + 13;
    float fieldW = w - 26;
    float barH = 9;
    if (color->hueOnly) {
        if (dragging("hue", fieldX - 5.0f, fieldY - 4.0f, fieldW + 10.0f, barH + 8.0f, 0.0f, 0.0f, 0.0f, 0.0f)) {
            float hue = UiRender::saturate((NewUi::mouseX - fieldX) / fieldW);
            float sat = std::max(0.35f, hsb[1]);
            float bri = std::max(0.35f, hsb[2]);
            uint32_t nextRgb = Ui::hsbToRgb(hue, sat, bri) & 0xFFFFFFu;
            uint32_t nextArgb = ((uint32_t) alpha << 24) | nextRgb;
            if (nextArgb != argb) {
                color->set(nextArgb);
                argb = nextArgb;
                rgb = nextRgb;
            }
            hsb[0] = hue;
            hsb[1] = sat;
            hsb[2] = bri;
            pickerHsbCache[id] = {rgb, hsb[0], hsb[1], hsb[2]};
            NewUi::clickConsumed = true;
        }
        UiRender::hueField(fieldX, fieldY, fieldW, barH, barH * 0.5f);
        wheel(fieldX - 5.0f, fieldY - 4.0f, fieldW + 10.0f, barH + 8.0f, "hue");
        NewUi::pickerHandle(fieldX + fieldW * hsb[0], fieldY + barH * 0.5f,
                            0xFF000000u | (Ui::hsbToRgb(hsb[0], 1.0f, 1.0f) & 0xFFFFFFu));
        return;
    }
    float fieldH = square ? fieldW : 176;
    float hueY = fieldY + fieldH + 12;
    float alphaY = hueY + barH + 12;
    float footY = (color->opaque ? hueY : alphaY) + barH + 14;

    float cursorX = fieldX + fieldW * hsb[1];
    float cursorY = fieldY + fieldH * (1.0f - hsb[2]);
    bool cursorHit = NewUi::draggingPicker.empty() && NewUi::hit(cursorX - 7.0f, cursorY - 7.0f, 14.0f, 14.0f);
    if (dragging("sv", fieldX, fieldY, fieldW, fieldH, menuX, menuY, menuW, menuH, cursorHit)) {
        float sat = UiRender::saturate((NewUi::mouseX - fieldX) / fieldW);
        float bri = 1.0f - UiRender::saturate((NewUi::mouseY - fieldY) / fieldH);
        uint32_t nextRgb = Ui::hsbToRgb(hsb[0], sat, bri) & 0xFFFFFFu;
        uint32_t nextArgb = ((uint32_t) alpha << 24) | nextRgb;
        if (nextArgb != argb) {
            color->set(nextArgb);
            argb = nextArgb;
            rgb = nextRgb;
        }
        hsb[1] = sat;
        hsb[2] = bri;
        pickerHsbCache[id] = {rgb, hsb[0], hsb[1], hsb[2]};
        NewUi::clickConsumed = true;
    }
    if (dragging("hue", fieldX - 5.0f, hueY - 4.0f, fieldW + 10.0f, barH + 8.0f, menuX, menuY, menuW, menuH)) {
        float hue = UiRender::saturate((NewUi::mouseX - fieldX) / fieldW);
        uint32_t nextRgb = Ui::hsbToRgb(hue, hsb[1], hsb[2]) & 0xFFFFFFu;
        uint32_t nextArgb = ((uint32_t) alpha << 24) | nextRgb;
        if (nextArgb != argb) {
            color->set(nextArgb);
            argb = nextArgb;
            rgb = nextRgb;
        }
        hsb[0] = hue;
        pickerHsbCache[id] = {rgb, hsb[0], hsb[1], hsb[2]};
        NewUi::clickConsumed = true;
    }
    if (!color->opaque &&
        dragging("alpha", fieldX - 5.0f, alphaY - 4.0f, fieldW + 10.0f, barH + 8.0f, menuX, menuY, menuW, menuH)) {
        int picked = Ui::round(UiRender::saturate((NewUi::mouseX - fieldX) / fieldW) * 255);
        uint32_t nextArgb = ((uint32_t) picked << 24) | rgb;
        if (nextArgb != argb) {
            color->set(nextArgb);
            argb = nextArgb;
        }
        alpha = picked;
        NewUi::clickConsumed = true;
    }

    UiRender::svField(fieldX, fieldY, fieldW, fieldH, 7.0f, hsb[0]);
    UiRender::outline(fieldX, fieldY, fieldW, fieldH, 7.0f, UiTheme::border(UiTheme::outlineSoft()));
    wheel(fieldX, fieldY, fieldW, fieldH, "bri");
    NewUi::pickerCursor(fieldX + fieldW * hsb[1], fieldY + fieldH * (1.0f - hsb[2]), argb);

    UiRender::hueField(fieldX, hueY, fieldW, barH, barH * 0.5f);
    wheel(fieldX - 5.0f, hueY - 4.0f, fieldW + 10.0f, barH + 8.0f, "hue");
    NewUi::pickerHandle(fieldX + fieldW * hsb[0], hueY + barH * 0.5f,
                        0xFF000000u | (Ui::hsbToRgb(hsb[0], 1.0f, 1.0f) & 0xFFFFFFu));

    if (!color->opaque) {
        UiRender::alphaField(fieldX, alphaY, fieldW, barH, barH * 0.5f, hsb[0], hsb[1], hsb[2]);
        wheel(fieldX - 5.0f, alphaY - 4.0f, fieldW + 10.0f, barH + 8.0f, "alpha");
        NewUi::pickerHandle(fieldX + fieldW * (alpha / 255.0f), alphaY + barH * 0.5f, argb | 0xFF000000u);
    }
    UiRender::textY(Ui::glyph(Icon::CHEVRON_DOWN), fieldX + 2, footY, 24, UiTheme::textMuted(), UiFont::ICON,
                    UiWidgets::TEXT_SMALL);
    UiRender::textY(NewUi::pickerModeName(), fieldX + 16, footY, 24, UiTheme::textSecondary(), UiFont::MEDIUM,
                    UiWidgets::TEXT_CONTROL);
    if (NewUi::swatchMenuOwner.empty() && NewUi::click(fieldX, footY, 54, 24)) {
        NewUi::pickerModeOwner = id == NewUi::pickerModeOwner ? std::string() : id;
        NewUi::pickerModeMenu.closeChild();
    }

    if (NewUi::pickerMode == 0) {
        paintHex(argb, fieldX + 52, footY, fieldW - 52 - 26, menuShown);
    } else {
        paintChannels(argb, alpha, hsb, fieldX, footY, fieldW, menuShown);
    }

    float gridX = fieldX + fieldW - 22;
    bool gridHover = NewUi::hit(gridX, footY, 22, 24);
    bool justCopied = id == NewUi::colorCopiedOwner && Ui::millis() - NewUi::colorCopiedAt < 1500;
    if (justCopied) {
        UiWidgets::check(gridX + 10, footY + 12, gridHover ? UiTheme::textPrimary() : UiTheme::textMuted(), 11.0f);
    } else {
        UiRender::textY(Ui::glyph(Icon::COPY), gridX + 4, footY, 24,
                        gridHover ? UiTheme::textPrimary() : UiTheme::textMuted(), UiFont::ICON,
                        UiWidgets::TEXT_CONTROL);
    }
    if (gridHover) {
        NewUi::tooltipText = "复制颜色";
        NewUi::tooltipX = gridX - 46;
        NewUi::tooltipY = footY + 26;
    }
    if (accepts && !menuShown && NewUi::click(gridX, footY, 22, 24)) {
        NewUi::colorClipboard = argb;
        NewUi::colorClipboardSet = true;
        NewUi::colorCopiedOwner = id;
        NewUi::colorCopiedAt = Ui::millis();
    }

    NewUi::pickerModeLayer(id, fieldX, footY);
}

void ColorPickerWidget::paintHex(uint32_t argb, float boxX, float footY, float boxW, bool menuShown) {
    bool hexEditing = id == NewUi::colorEditing && NewUi::colorEditingCell == 0;
    UiRender::roundRect(boxX, footY, boxW, 24, 7.0f, UiTheme::surfaceRaised());
    if (hexEditing) {
        UiRender::outline(boxX, footY, boxW, 24, 7.0f, UiTheme::accent());
    }
    UiWidgets::checkerBoard(boxX + 7, footY + 6, 12, 12, 3.0f, 4.0f);
    UiRender::roundRect(boxX + 7, footY + 6, 12, 12, 3.0f, argb);
    float hexRoom = boxW - 25 - 8;
    if (hexEditing) {
        InputWidget(NewUi::INPUT_COLOR)
                .area(boxX + 25, hexRoom, UiWidgets::TEXT_CONTROL, 14)
                .limit(color->opaque ? 6 : 8)
                .center()
                .bounds(boxX, footY, boxW, 24)
                .block(!accepts || menuShown)
                .paint();
        return;
    }
    char formatted[10];
    if (color->opaque) {
        std::snprintf(formatted, sizeof(formatted), "#%06X", argb & 0xFFFFFFu);
    } else {
        std::snprintf(formatted, sizeof(formatted), "#%08X", argb);
    }
    std::string hexText(formatted);
    float hexW = UiFont::width(hexText, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
    UiRender::textClipped(hexText, boxX + 25 + std::max(0.0f, (hexRoom - hexW) * 0.5f), footY, 24, hexRoom,
                          UiTheme::textPrimary(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, UiTheme::surfaceRaised());
    if (accepts && !menuShown && NewUi::hit(boxX, footY, boxW, 24)) {
        UiCursor::text();
    }
    if (accepts && !menuShown && NewUi::click(boxX, footY, boxW, 24)) {
        NewUi::beginColorEdit(color, 0, hexText.substr(1));
    }
}

void ColorPickerWidget::paintChannels(uint32_t argb, int alpha, const float* hsb, float fieldX, float footY,
                                      float fieldW, bool menuShown) {
    int r = (argb >> 16) & 0xFF;
    int g = (argb >> 8) & 0xFF;
    int b = argb & 0xFF;
    int parts[4];
    if (NewUi::pickerMode == 1) {
        parts[0] = r;
        parts[1] = g;
        parts[2] = b;
        parts[3] = alpha;
    } else {
        parts[0] = Ui::round(hsb[0] * 360);
        parts[1] = Ui::round(hsb[1] * 100);
        parts[2] = Ui::round(hsb[2] * 100);
        parts[3] = alpha;
    }
    int cells = color->opaque ? 3 : 4;
    float cellW = (fieldW - 52 - 26) / (float) cells - 3;
    for (int i = 0; i < cells; i++) {
        float cx = fieldX + 52 + i * (cellW + 3);
        bool cellEditing = id == NewUi::colorEditing && NewUi::colorEditingCell == i + 1;
        if (!cellEditing) {
            wheel(cx, footY, cellW, 24,
                  i == 3                           ? "alpha"
                          : NewUi::pickerMode == 1 ? (i == 0           ? "red"
                                                              : i == 1 ? "green"
                                                                       : "blue")
                                                   : (i == 0           ? "hue"
                                                              : i == 1 ? "sat"
                                                                       : "bri"));
        }
        UiRender::roundRect(cx, footY, cellW, 24, 7.0f, UiTheme::surfaceRaised());
        if (cellEditing) {
            UiRender::outline(cx, footY, cellW, 24, 7.0f, UiTheme::accent());
        }
        if (cellEditing) {
            InputWidget(NewUi::INPUT_COLOR)
                    .area(cx + 3, cellW - 6, UiWidgets::TEXT_CONTROL, 14)
                    .limit(3)
                    .center()
                    .bounds(cx, footY, cellW, 24)
                    .block(!accepts || menuShown)
                    .paint();
            continue;
        }
        std::string text = std::to_string(parts[i]);
        float tw = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
        UiRender::textY(text, cx + (cellW - tw) * 0.5f, footY, 24, UiTheme::textPrimary(), UiFont::MEDIUM,
                        UiWidgets::TEXT_CONTROL);
        if (accepts && !menuShown && NewUi::hit(cx, footY, cellW, 24)) {
            UiCursor::text();
        }
        if (accepts && !menuShown && NewUi::click(cx, footY, cellW, 24)) {
            NewUi::beginColorEdit(color, i + 1, std::to_string(parts[i]));
        }
    }
}
