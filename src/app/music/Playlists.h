#pragma once

#include "app/music/MusicSearch.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace Playlists {

    struct Detail {
        std::int64_t id = 0;
        std::string name;
        std::string cover;
        std::string description;
        std::vector<std::string> tags;
        bool secret = false;
        std::string creator;
        std::string creatorAvatar;
        std::int64_t creatorId = 0;
        std::int64_t plays = 0;
        std::int64_t created = 0;
        int trackCount = 0;
        int commentCount = 0;
        std::int64_t subscribedCount = 0;
        std::vector<std::int64_t> trackIds;
        std::vector<MusicSearch::Song> tracks;
        size_t resolved = 0;
        bool loading = false;
        bool loaded = false;
        bool fetching = false;
        std::string problem;

        bool more() const {
            return loaded && resolved < trackIds.size();
        }
    };

    using Subscriber = MusicSearch::User;

    struct Subscribers {
        std::vector<Subscriber> items;
        int offset = 0;
        bool more = true;
        bool loading = false;
        std::string problem;
    };

    const Detail& get(std::int64_t id);
    void open(std::int64_t id);
    void more(std::int64_t id);
    const Subscribers& subscribers(std::int64_t id);
    void moreSubscribers(std::int64_t id);

    struct Tag {
        std::string name;
        int group = 0;
        bool hot = false;
    };

    struct Catalogue {
        std::vector<std::string> groups;
        std::vector<Tag> tags;
        bool loading = false;
        bool loaded = false;
        std::string problem;
    };

    constexpr int NAME_LIMIT = 40;
    constexpr int DESCRIPTION_LIMIT = 1000;
    constexpr size_t TAG_LIMIT = 3;

    const Catalogue& catalogue();
    void update(std::int64_t id, const std::string& name, const std::string& description,
                const std::vector<std::string>& tags, std::function<void(bool)> done);
    void publish(std::int64_t id);
    void changeCover(std::int64_t id, const std::filesystem::path& image);
    bool saving(std::int64_t id);
    void tracks(std::int64_t id, std::function<void(const std::vector<MusicSearch::Song>&)> done);
    void addTracks(std::int64_t id, const std::vector<std::int64_t>& songs);
    void removeTracks(std::int64_t id, const std::vector<std::int64_t>& songs);
    void moveTrack(std::int64_t id, size_t from, size_t to);
    void remove(std::int64_t id);
    void clear();
}
