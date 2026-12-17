#include "app/music/Featured.h"
#include "app/music/MusicApi.h"

#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace Featured {

    namespace {
        constexpr int PAGE = 30;
        constexpr const char* FAILED = "加载失败，请稍后重试";

        std::unordered_map<std::string, Plaza> plazas;
        std::unordered_map<std::string, Albums> albumLists;
        Charts chartState;

        std::string keyOf(const std::string& category, bool quality) {
            return (quality ? "q|" : "c|") + category;
        }

        Chart chartFrom(const b_music_base_ncm::ToplistItem& item) {
            Chart chart;
            chart.id = item.id;
            chart.name = item.name;
            chart.cover = item.cover_img_url;
            chart.update = item.update_frequency;
            chart.plays = item.play_count;
            for (const b_music_base_ncm::ToplistTrackDigest& track : item.tracks) {
                chart.preview.push_back({track.first, track.second});
            }
            return chart;
        }
    }

    const Plaza& plaza(const std::string& category, bool quality) {
        Plaza& state = plazas[keyOf(category, quality)];
        if (state.playlists.empty() && state.more && !state.loading && state.problem.empty()) {
            morePlaza(category, quality);
        }
        return state;
    }

    void morePlaza(const std::string& category, bool quality) {
        std::string key = keyOf(category, quality);
        Plaza& state = plazas[key];
        if (state.loading || !state.more || !MusicApi::ready()) {
            return;
        }
        state.loading = true;
        state.problem.clear();
        int offset = state.offset;
        std::int64_t before = state.before;
        MusicApi::request<b_music_base_ncm::PlaylistListResult>(
                [category, quality, offset, before](MusicApi::Client& client) {
                    return quality ? client.get_highquality_playlists(category, PAGE, before)
                                   : client.get_top_playlists(category, "hot", PAGE, offset);
                },
                [key](MusicApi::Result<b_music_base_ncm::PlaylistListResult> result) {
                    Plaza& state = plazas[key];
                    state.loading = false;
                    if (!result || result->code != 200) {
                        state.problem = !result ? MusicApi::describe(result.error()) : std::string(FAILED);
                        return;
                    }
                    std::unordered_set<std::int64_t> seen;
                    for (const MusicSearch::Playlist& playlist : state.playlists) {
                        seen.insert(playlist.id);
                    }
                    for (const b_music_base_ncm::PlaylistSummary& summary : result->playlists) {
                        if (summary.id > 0 && seen.insert(summary.id).second) {
                            state.playlists.push_back(MusicSearch::playlistFrom(summary));
                        }
                    }
                    state.offset += PAGE;
                    state.before = result->last_time;
                    state.more = result->more && !result->playlists.empty();
                });
    }

    const Charts& charts() {
        if (!chartState.loaded && !chartState.loading && chartState.problem.empty()) {
            refreshCharts();
        }
        return chartState;
    }

    void refreshCharts() {
        if (chartState.loading || !MusicApi::ready()) {
            return;
        }
        chartState.loading = true;
        chartState.problem.clear();
        MusicApi::request<b_music_base_ncm::ToplistResult>(
                [](MusicApi::Client& client) { return client.get_toplists(); },
                [](MusicApi::Result<b_music_base_ncm::ToplistResult> result) {
                    chartState.loading = false;
                    if (!result || result->code != 200) {
                        chartState.problem = !result ? MusicApi::describe(result.error()) : std::string(FAILED);
                        return;
                    }
                    chartState.official.clear();
                    chartState.others.clear();
                    for (const b_music_base_ncm::ToplistItem& item : result->list) {
                        if (item.id <= 0) {
                            continue;
                        }
                        if (item.tracks.empty()) {
                            chartState.others.push_back(chartFrom(item));
                        } else {
                            chartState.official.push_back(chartFrom(item));
                        }
                    }
                    chartState.loaded = true;
                });
    }

    const Albums& albums(const std::string& area) {
        Albums& state = albumLists[area];
        if (state.albums.empty() && state.more && !state.loading && state.problem.empty()) {
            moreAlbums(area);
        }
        return state;
    }

    void moreAlbums(const std::string& area) {
        Albums& state = albumLists[area];
        if (state.loading || !state.more || !MusicApi::ready()) {
            return;
        }
        state.loading = true;
        state.problem.clear();
        int offset = state.offset;
        MusicApi::request<b_music_base_ncm::AlbumListResult>(
                [area, offset](MusicApi::Client& client) { return client.get_new_albums(area, PAGE, offset); },
                [area](MusicApi::Result<b_music_base_ncm::AlbumListResult> result) {
                    Albums& state = albumLists[area];
                    state.loading = false;
                    if (!result || result->code != 200) {
                        state.problem = !result ? MusicApi::describe(result.error()) : std::string(FAILED);
                        return;
                    }
                    std::unordered_set<std::int64_t> seen;
                    for (const MusicSearch::Album& album : state.albums) {
                        seen.insert(album.id);
                    }
                    for (const b_music_base_ncm::AlbumBrief& brief : result->albums) {
                        if (brief.id > 0 && seen.insert(brief.id).second) {
                            state.albums.push_back(MusicSearch::albumFrom(brief));
                        }
                    }
                    state.offset += PAGE;
                    state.more = result->has_more && !result->albums.empty();
                });
    }
}
