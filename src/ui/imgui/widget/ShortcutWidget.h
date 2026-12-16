#pragma once

#include "Widget.h"
#include "../value/Values.h"

#include <memory>

class ShortcutWidget final : public Widget {
public:
    std::shared_ptr<ShortcutValue> value;
    bool conflicted = false;

    ShortcutWidget(const std::string& id, std::shared_ptr<ShortcutValue> value);
    ShortcutWidget& conflict(bool on);
    bool recording() const;
    void paint() override;
};
