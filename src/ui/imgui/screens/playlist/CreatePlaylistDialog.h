#pragma once

#include <cstdint>
#include <functional>

namespace CreatePlaylistDialog {

    void open(std::function<void(std::int64_t)> created = std::function<void(std::int64_t)>());
}
