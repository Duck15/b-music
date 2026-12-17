#pragma once

#include <cstdint>

namespace MessagesPage {

    void open(std::int64_t user);
    void draw();
    std::int64_t active();
}
