#pragma once

namespace LyricsExport {

    bool supported();
    bool available();
    bool running();
    void open();
    void frame(bool light);
    void shutdown();
}
