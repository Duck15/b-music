#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace Library {

    struct Playlist {
        std::int64_t id = 0;
        std::string name;
        std::string cover;
    };

    const std::vector<Playlist>& created();
    const std::vector<Playlist>& subscribed();
    std::int64_t liked();
    bool likes(std::int64_t song);
    std::int64_t sample();
    void like(std::int64_t song, bool on, const std::string& name = std::string());
    bool owns(std::int64_t playlist);
    bool subscribes(std::int64_t playlist);
    void subscribe(const Playlist& playlist, bool on);
    void refresh();
    void clear();
}
