#pragma once

#include "app/music/Messages.h"

namespace NoticeFeed {

    void draw(Messages::Box box, float x, float y, float w, float bottom);
    void open(const Messages::Notice& notice);
}
