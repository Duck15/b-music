#include "app/music/SongInfo.h"
#include "app/music/MusicApi.h"

#include <algorithm>
#include <unordered_map>
#include <utility>

namespace SongInfo {

    namespace {
        constexpr int SIMILAR_SONGS = 20;
        constexpr int SIMILAR_PLAYLISTS = 12;
        constexpr const char* BASIC_BLOCK = "SONG_PLAY_ABOUT_SONG_BASIC";

        std::unordered_map<std::int64_t, Info> infos;
        int generation = 0;

        void finish(std::int64_t song, int serial, const std::string& problem) {
            if (serial != generation) {
                return;
            }
            Info& info = infos[song];
            if (!problem.empty() && info.problem.empty()) {
                info.problem = problem;
            }
            info.pending = std::max(0, info.pending - 1);
            if (info.pending == 0) {
                info.loaded = true;
                if (!info.facts.empty() || !info.similar.empty() || !info.playlists.empty()) {
                    info.problem.clear();
                }
            }
        }

        void load(std::int64_t song) {
            if (!MusicApi::ready()) {
                return;
            }
            Info& info = infos[song];
            info = Info();
            info.pending = 3;
            int serial = generation;
            MusicApi::request<b_music_base_ncm::SongWikiSummary>(
                    [song](MusicApi::Client& client) { return client.get_song_wiki_summary(song); },
                    [song, serial](MusicApi::Result<b_music_base_ncm::SongWikiSummary> result) {
                        if (serial == generation && result) {
                            Info& info = infos[song];
                            for (const b_music_base_ncm::SongWikiBlock& block : result->blocks) {
                                if (block.code != BASIC_BLOCK) {
                                    continue;
                                }
                                for (const b_music_base_ncm::SongWikiEntry& entry : block.entries) {
                                    info.facts.push_back({entry.title, entry.values});
                                }
                            }
                        }
                        finish(song, serial, result ? std::string() : MusicApi::describe(result.error()));
                    });
            MusicApi::request<std::vector<b_music_base_ncm::MusicDetail>>(
                    [song](MusicApi::Client& client) { return client.get_similar_songs(song, SIMILAR_SONGS, 0); },
                    [song, serial](MusicApi::Result<std::vector<b_music_base_ncm::MusicDetail>> result) {
                        if (serial == generation && result) {
                            Info& info = infos[song];
                            for (const b_music_base_ncm::MusicDetail& detail : *result) {
                                if (detail.song_id > 0 && detail.song_id != song) {
                                    info.similar.push_back(MusicSearch::songFrom(detail));
                                }
                            }
                        }
                        finish(song, serial, result ? std::string() : MusicApi::describe(result.error()));
                    });
            MusicApi::request<std::vector<b_music_base_ncm::PlaylistSummary>>(
                    [song](MusicApi::Client& client) {
                        return client.get_similar_playlists(song, SIMILAR_PLAYLISTS, 0);
                    },
                    [song, serial](MusicApi::Result<std::vector<b_music_base_ncm::PlaylistSummary>> result) {
                        if (serial == generation && result) {
                            Info& info = infos[song];
                            for (const b_music_base_ncm::PlaylistSummary& summary : *result) {
                                if (summary.id > 0) {
                                    info.playlists.push_back(MusicSearch::playlistFrom(summary));
                                }
                            }
                        }
                        finish(song, serial, result ? std::string() : MusicApi::describe(result.error()));
                    });
        }
    }

    const Info& info(std::int64_t song) {
        auto found = infos.find(song);
        if (found == infos.end()) {
            load(song);
            found = infos.find(song);
            if (found == infos.end()) {
                static const Info empty;
                return empty;
            }
        }
        return found->second;
    }

    void reload(std::int64_t song) {
        ++generation;
        infos.erase(song);
        load(song);
    }
}
