#pragma once

#include "app/system/Pixels.h"

#include <filesystem>
#include <memory>

namespace AvatarCrop {

    struct Selection {
        std::shared_ptr<const Pixels> image;
        int x = 0;
        int y = 0;
        int side = 0;
    };

    void open(const std::filesystem::path& path);
    bool active();
    bool ready();
    float height();
    void draw(float x, float y, float w, bool blocked);
    Selection selection();
    void close();
}
