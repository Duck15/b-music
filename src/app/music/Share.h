#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace Share {

    enum class Kind { Song, Playlist, Album };

    struct Contact {
        std::int64_t id = 0;
        std::string nickname;
        std::string avatar;
        bool recent = false;
    };

    struct Contacts {
        std::vector<Contact> items;
        int offset = 0;
        bool more = true;
        bool loading = false;
        bool loaded = false;
        std::string problem;
    };

    constexpr int NOTE_LIMIT = 200;

    const Contacts& contacts();
    void moreContacts();
    void refreshContacts();
    void send(Kind kind, std::int64_t id, const std::vector<std::int64_t>& users, const std::string& note,
              std::function<void(bool, const std::string&)> done);
    void clear();
}
