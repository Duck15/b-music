#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace Messages {

    struct Content {
        int type = 0;
        std::string text;
        std::string title;
        std::string kind;
        std::int64_t resource = 0;
        std::string name;
        std::string detail;
        std::string cover;
        std::string link;
        std::string web;
    };

    struct Conversation {
        std::int64_t user = 0;
        std::string nickname;
        std::string avatar;
        std::int64_t time = 0;
        std::string preview;
        int unread = 0;
    };

    struct Message {
        std::int64_t id = 0;
        std::int64_t time = 0;
        bool mine = false;
        Content content;
    };

    struct Inbox {
        std::vector<Conversation> items;
        int offset = 0;
        bool more = true;
        bool loading = false;
        bool loaded = false;
        std::string problem;
    };

    struct Thread {
        std::int64_t user = 0;
        std::string nickname;
        std::string avatar;
        std::vector<Message> messages;
        bool more = true;
        bool loading = false;
        bool loaded = false;
        bool sending = false;
        int revision = 0;
        std::string problem;
    };

    enum class Box { Comments, Mentions, Notices };
    constexpr int BOX_COUNT = 3;

    enum class Target { None, Song, Playlist, Album, Mv, Event, Program, Radio, User };

    struct Notice {
        std::string key;
        std::int64_t time = 0;
        std::int64_t user = 0;
        std::string nickname;
        std::string avatar;
        std::string action;
        std::string text;
        std::string quote;
        std::string subject;
        std::string cover;
        Target target = Target::None;
        std::int64_t resource = 0;
    };

    struct Feed {
        std::vector<Notice> items;
        bool more = true;
        bool loading = false;
        bool loaded = false;
        std::string problem;
    };

    struct Counts {
        int messages = 0;
        int comments = 0;
        int mentions = 0;
        int notices = 0;
    };

    constexpr int MAX_LENGTH = 500;

    const Inbox& inbox();
    void refreshInbox();
    void moreInbox();
    const Thread& thread(std::int64_t user);
    void open(std::int64_t user, const std::string& nickname, const std::string& avatar);
    void older(std::int64_t user);
    void send(std::int64_t user, const std::string& text, std::function<void(bool)> done);
    std::string preview(const Content& content);
    int unread();
    const Counts& counts();
    const Feed& feed(Box box);
    void refreshFeed(Box box);
    void moreFeed(Box box);
    void tick(bool viewing, std::int64_t user);
    void clear();
}
