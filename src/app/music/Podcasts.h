#pragma once

#include "app/music/MusicSearch.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace Podcasts {

    struct Radio {
        std::int64_t id = 0;
        std::string name;
        std::string cover;
        std::string host;
        std::int64_t hostId = 0;
        std::string category;
        std::string description;
        std::string hint;
        int programs = 0;
        std::int64_t subscribers = 0;
        std::int64_t plays = 0;
        bool subscribed = false;
    };

    struct Program {
        std::int64_t id = 0;
        std::string name;
        std::string cover;
        std::string description;
        std::int64_t created = 0;
        std::int64_t durationMs = 0;
        std::int64_t listeners = 0;
        int serial = 0;
        MusicSearch::Song song;
        std::string radio;
        std::int64_t radioId = 0;
    };

    struct Voices {
        std::vector<Program> items;
        bool loading = false;
        bool loaded = false;
        std::string problem;
    };

    struct Section {
        std::string title;
        std::vector<Radio> radios;
    };

    struct Category {
        std::int64_t id = 0;
        std::string name;
    };

    struct Discover {
        std::vector<Section> sections;
        std::vector<Category> categories;
        bool loading = false;
        bool loaded = false;
        std::string problem;
    };

    struct Listing {
        std::vector<Radio> radios;
        int offset = 0;
        bool more = true;
        bool loading = false;
        std::string problem;
    };

    struct Detail {
        Radio radio;
        std::vector<Program> programs;
        int total = 0;
        int offset = 0;
        bool more = true;
        bool loading = false;
        bool loaded = false;
        bool listing = false;
        std::string problem;
        std::string listProblem;
    };

    const Discover& discover();
    const Voices& voices();
    void playVoice(size_t index);
    void refreshDiscover();
    const Listing& category(std::int64_t id);
    void moreCategory(std::int64_t id);
    const Listing& subscribed();
    void moreSubscribed();
    void refreshSubscribed();
    const Detail& get(std::int64_t id);
    void open(std::int64_t id);
    void morePrograms(std::int64_t id);
    void subscribe(std::int64_t id, bool on);
    void play(std::int64_t id, size_t index);
    void playProgram(std::int64_t program);
    void clear();
}
