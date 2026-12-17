#pragma once

#include "MenuItem.h"
#include "../widget/Widget.h"

#include <memory>

class ContextMenu final : public Widget {
public:
    MenuItems items;
    int openChild;
    std::unique_ptr<ContextMenu> child;
    float minWidth;
    bool drawn;
    float scrollTarget;
    float scrollShown;

    explicit ContextMenu(const std::string& id);

    ContextMenu& fill(const MenuItems& next);
    void closeChild();
    void resetScroll();
    float contentHeight();
    float menuWidth();
    float menuHeight();
    float maxScroll();
    bool scroll(float mx, float my, double amount);
    bool covers(float mx, float my);
    void paint() override;
    void paintRows(float rowsX, float rowsY, float rowsW);
    void paintChild(float rowsX, float rowsY, float rowsW);
};
