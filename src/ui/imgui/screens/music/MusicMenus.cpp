#include "ui/imgui/screens/music/MusicMenus.h"
#include "app/music/Account.h"
#include "app/music/Comments.h"
#include "app/music/Downloads.h"
#include "app/music/Library.h"
#include "app/music/Playlists.h"
#include "app/player/Player.h"
#include "app/system/Notices.h"
#include "app/system/Platform.h"
#include "ui/imgui/menu/MenuItems.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/screens/follow/FollowPage.h"
#include "ui/imgui/screens/shell/MainWindow.h"

#include <filesystem>
#include <memory>

namespace MusicMenus {

    namespace {
        constexpr float WIDTH = 190.0f;

        std::shared_ptr<MenuItem> separator() {
            return std::make_shared<SeparatorMenuItem>();
        }

        void tidy(MenuItems& items) {
            MenuItems out;
            for (const auto& item : items) {
                bool gap = item->itemSeparator();
                if (gap && (out.empty() || out.back()->itemSeparator())) {
                    continue;
                }
                out.push_back(item);
            }
            while (!out.empty() && out.back()->itemSeparator()) {
                out.pop_back();
            }
            items = std::move(out);
        }

        void copyLink(const std::string& link) {
            UiInput::setClipboard(link);
            Notices::add(Notices::Kind::Done, "链接已复制", 1500);
        }

        std::string localPath(const MusicSearch::Song& song) {
            if (!song.file.empty()) {
                return song.file;
            }
            return song.id > 0 ? Downloads::pathOf(song.id) : std::string();
        }

        MenuItems collectItems(std::int64_t song) {
            MenuItems items;
            for (const Library::Playlist& playlist : Library::created()) {
                std::int64_t target = playlist.id;
                bool liked = target == Library::liked();
                items.push_back(ActionMenuItem::make(liked ? std::string("我喜欢的音乐") : playlist.name,
                                                     liked ? Icon::HEART : Icon::LIST_MUSIC, [target, song] {
                                                         if (target == Library::liked()) {
                                                             Library::like(song, true);
                                                         } else {
                                                             Playlists::addTracks(target, {song});
                                                         }
                                                     }));
            }
            return items;
        }
    }

    void song(const MusicSearch::Song& song, std::int64_t playlist, float x, float y) {
        MusicSearch::Song target = song;
        NewUi::openMenu(
                "menu#song",
                [target, playlist] {
                    MenuItems items;
                    items.push_back(ActionMenuItem::make("播放", Icon::PLAY, [target] { Player::playNow(target); }));
                    items.push_back(ActionMenuItem::make("下一首播放", Icon::LIST_MUSIC, [target] {
                        Player::playNext({target});
                        Notices::add(Notices::Kind::Done, "已添加到下一首播放", 1500);
                    }));
                    if (target.id > 0) {
                        std::string count = Comments::countLabel(Comments::Kind::Song, target.id);
                        items.push_back(ActionMenuItem::make(
                                count.empty() ? std::string("查看评论") : "查看评论(" + count + ")", Icon::COMMENTS,
                                [target] { MainWindow::showSong(target); }));
                    }
                    items.push_back(separator());
                    if (target.id > 0) {
                        if (Account::signedIn() && !Library::created().empty()) {
                            items.push_back(
                                    ActionMenuItem::make("收藏", Icon::FOLDER_PLUS)->nest(collectItems(target.id)));
                        }
                        items.push_back(
                                ActionMenuItem::make("分享", Icon::SHARE, [target] { FollowPage::shareSong(target); }));
                        items.push_back(ActionMenuItem::make("复制链接", Icon::COPY, [target] {
                            copyLink("https://music.163.com/song?id=" + std::to_string(target.id));
                        }));
                    }
                    std::string path = localPath(target);
                    if (!path.empty()) {
                        items.push_back(ActionMenuItem::make("打开文件所在目录", Icon::FOLDER_OPEN, [path] {
                            Platform::reveal(std::filesystem::path(std::u8string(path.begin(), path.end())));
                        }));
                    } else if (target.id > 0) {
                        items.push_back(
                                ActionMenuItem::make("下载", Icon::DOWNLOAD, [target] { Downloads::add(target); }));
                    }
                    if (playlist > 0 && target.id > 0 && Library::owns(playlist)) {
                        items.push_back(separator());
                        items.push_back(ActionMenuItem::make("从歌单中删除", Icon::TRASH,
                                                             [target, playlist] {
                                                                 if (playlist == Library::liked()) {
                                                                     Library::like(target.id, false, target.name);
                                                                 } else {
                                                                     Playlists::removeTracks(playlist, {target.id});
                                                                 }
                                                             })
                                                ->dangerous()
                                                ->confirmFirst());
                    }
                    tidy(items);
                    return items;
                },
                x, y, WIDTH);
    }

    void playlist(std::int64_t id, const std::string& name, const std::string& creator, float x, float y) {
        if (id <= 0) {
            return;
        }
        NewUi::openMenu(
                "menu#playlist",
                [id, name, creator] {
                    MenuItems items;
                    items.push_back(
                            ActionMenuItem::make("查看歌单", Icon::LIST_MUSIC, [id] { MainWindow::showPlaylist(id); }));
                    items.push_back(ActionMenuItem::make("播放", Icon::PLAY, [id] {
                        Playlists::tracks(id,
                                          [](const std::vector<MusicSearch::Song>& songs) { Player::play(songs, 0); });
                    }));
                    items.push_back(ActionMenuItem::make("下一首播放", Icon::LIST_ORDERED, [id] {
                        Playlists::tracks(id, [](const std::vector<MusicSearch::Song>& songs) {
                            Player::playNext(songs);
                            Notices::add(Notices::Kind::Done, "已添加到下一首播放", 1500);
                        });
                    }));
                    items.push_back(separator());
                    if (Account::signedIn()) {
                        items.push_back(ActionMenuItem::make("分享", Icon::SHARE, [id, name, creator] {
                            FollowPage::sharePlaylist(id, name, creator);
                        }));
                    }
                    items.push_back(ActionMenuItem::make("复制链接", Icon::COPY, [id] {
                        copyLink("https://music.163.com/playlist?id=" + std::to_string(id));
                    }));
                    items.push_back(ActionMenuItem::make("下载全部", Icon::DOWNLOAD, [id] {
                        Playlists::tracks(id,
                                          [](const std::vector<MusicSearch::Song>& songs) { Downloads::add(songs); });
                    }));
                    if (Library::owns(id) && id != Library::liked()) {
                        items.push_back(separator());
                        items.push_back(ActionMenuItem::make("删除歌单", Icon::TRASH, [id] { Playlists::remove(id); })
                                                ->dangerous()
                                                ->confirmFirst());
                    } else if (Library::subscribes(id)) {
                        items.push_back(separator());
                        items.push_back(ActionMenuItem::make(
                                                "取消收藏", Icon::BOOKMARK,
                                                [id, name] { Library::subscribe({id, name, std::string()}, false); })
                                                ->dangerous()
                                                ->confirmFirst());
                    }
                    tidy(items);
                    return items;
                },
                x, y, WIDTH);
    }

    std::function<void(float x, float y)> playlistOpener(std::int64_t id, const std::string& name,
                                                         const std::string& creator) {
        return [id, name, creator](float x, float y) { playlist(id, name, creator, x, y); };
    }
}
