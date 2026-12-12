#include "ui/imgui/screens/song/SongPage.h"
#include "app/music/Account.h"
#include "app/music/Comments.h"
#include "app/music/Downloads.h"
#include "app/music/Library.h"
#include "app/music/MusicSearch.h"
#include "app/player/Player.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/account/LoginDialog.h"
#include "ui/imgui/screens/comments/CommentSection.h"
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"

#include <algorithm>
#include <string>
#include <unordered_map>

namespace SongPage {

    namespace {
        constexpr float COVER = 172.0f;
        constexpr float COVER_RADIUS = 12.0f;
        constexpr float TEXT_GAP = 28.0f;
        constexpr float TITLE_SIZE = 22.0f;
        constexpr float TITLE_H = 32.0f;
        constexpr float ARTIST_Y = 42.0f;
        constexpr float LINE_H = 24.0f;
        constexpr float BUTTON_H = 30.0f;
        constexpr float BUTTON_GAP = 10.0f;
        constexpr float SECTION_GAP = 30.0f;
        constexpr float SECTION_H = 28.0f;
        constexpr float SECTION_SIZE = 16.0f;
        constexpr float LIST_GAP = 6.0f;
        constexpr float LOAD_AHEAD = 600.0f;

        std::unordered_map<std::int64_t, MusicSearch::Song> songs;

        void header(const MusicSearch::Song& song, float left, float right, float y, bool blocked) {
            MusicRows::cover(song.cover, left, y, COVER, COVER_RADIUS, Icon::MUSIC);
            float x = left + COVER + TEXT_GAP;
            float room = std::max(0.0f, right - x);
            UiRender::textLine(UiFont::fitEnd(song.name, UiFont::BOLD, TITLE_SIZE, room), x, y, TITLE_H,
                               UiTheme::textPrimary(), UiFont::BOLD, TITLE_SIZE);
            float lineY = y + ARTIST_Y;
            if (!song.translation.empty()) {
                UiRender::textLine(UiFont::fitEnd(song.translation, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, room), x,
                                   lineY, LINE_H, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                lineY += LINE_H;
            }
            if (!song.artists.empty()) {
                if (MusicRows::linked(song.artistIds)) {
                    MusicRows::artistLinks("song#artists", song.artistNames, song.artistIds, x, lineY, LINE_H, room,
                                           UiWidgets::TEXT_CONTROL, UiTheme::textSecondary(), UiTheme::textPrimary(),
                                           blocked);
                } else {
                    UiRender::textLine(UiFont::fitEnd(song.artists, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, room), x,
                                       lineY, LINE_H, UiTheme::textSecondary(), UiFont::MEDIUM,
                                       UiWidgets::TEXT_CONTROL);
                }
                lineY += LINE_H;
            }
            if (!song.album.empty() && song.album != song.name) {
                if (song.albumId > 0) {
                    if (MusicRows::textLink("song#album", song.album, x, lineY, LINE_H, room, UiWidgets::TEXT_CONTROL,
                                            UiTheme::textMuted(), UiTheme::textPrimary(), blocked)) {
                        MainWindow::showAlbum(song.albumId);
                    }
                } else {
                    UiRender::textLine(UiFont::fitEnd(song.album, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, room), x,
                                       lineY, LINE_H, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                }
            }
            float actionsY = y + COVER - BUTTON_H;
            const MusicSearch::Song* current = Player::current();
            bool isCurrent = current != nullptr && current->id == song.id;
            bool playing = isCurrent && Player::state() == Player::State::Playing;
            std::string play = playing ? "暂停" : "播放";
            int playGlyph = playing ? Icon::PAUSE : Icon::PLAY;
            float playW = std::max(Page::buttonWidth("播放", Icon::PLAY), Page::buttonWidth("暂停", Icon::PAUSE));
            if (Page::button("song#play", play, x, actionsY, playW, true, blocked, playGlyph, BUTTON_H)) {
                if (isCurrent) {
                    Player::toggle();
                } else {
                    Player::play({song}, 0);
                }
            }
            bool liked = Library::likes(song.id);
            std::string like = liked ? "已喜欢" : "喜欢";
            float likeW = Page::buttonWidth("已喜欢", Icon::HEART);
            if (Page::button("song#like", like, x + playW + BUTTON_GAP, actionsY, likeW, false, blocked, Icon::HEART,
                             BUTTON_H)) {
                if (!Account::signedIn()) {
                    LoginDialog::open();
                } else {
                    Library::like(song.id, !liked, song.name);
                }
            }
            float extraX = x + playW + BUTTON_GAP + likeW + BUTTON_GAP;
            bool saved = Downloads::downloaded(song.id);
            std::string download = saved ? "已下载" : Downloads::pending(song.id) ? "下载中" : "下载";
            float downloadW = Page::buttonWidth("已下载", Icon::DOWNLOAD);
            if (Page::button("song#download", download, extraX, actionsY, downloadW, false, blocked,
                             saved ? Icon::CHECK : Icon::DOWNLOAD, BUTTON_H)) {
                Downloads::add(song);
            }
            extraX += downloadW + BUTTON_GAP;
            if (song.mvId > 0) {
                const std::string mv = "MV";
                float mvW = Page::buttonWidth(mv, Icon::VIDEO);
                if (Page::button("song#mv", mv, extraX, actionsY, mvW, false, blocked, Icon::VIDEO, BUTTON_H)) {
                    MainWindow::showMv(song.mvId);
                }
            }
        }

        void section(const Comments::Thread& thread, float left, float y) {
            const std::string title = "评论";
            UiRender::textLine(title, left, y, SECTION_H, UiTheme::textPrimary(), UiFont::BOLD, SECTION_SIZE);
            std::string count = thread.total > 0 ? MusicRows::amount(thread.total) : std::string();
            if (!count.empty()) {
                float countX = left + UiFont::width(title, UiFont::BOLD, SECTION_SIZE) + 8.0f;
                UiRender::textLine(count, countX, y, SECTION_H, UiTheme::textMuted(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_CONTROL);
            }
        }
    }

    void open(const MusicSearch::Song& song) {
        if (song.id <= 0) {
            return;
        }
        songs[song.id] = song;
        Comments::reset(Comments::Kind::Song, song.id);
    }

    void draw(std::int64_t id) {
        auto found = songs.find(id);
        if (found == songs.end()) {
            return;
        }
        const MusicSearch::Song& song = found->second;
        float left = Page::left();
        float right = Page::right();
        float width = right - left;
        float top = Page::top();
        float bottom = MainWindow::contentBottom();
        float sectionOffset = COVER + SECTION_GAP;
        float bodyOffset = sectionOffset + SECTION_H + LIST_GAP;
        float bodyH = CommentSection::height(Comments::Kind::Song, id, width);
        float contentH = bodyOffset + bodyH + MainWindow::contentInset();
        Page::Scroll scroll("song#" + std::to_string(id), top, bottom, contentH, left, width);
        bool blocked = scroll.begin();
        float y = top - scroll.offset;
        if (y + COVER > top) {
            header(song, left, right, y, blocked);
        }
        float sectionY = y + sectionOffset;
        if (sectionY + SECTION_H > top && sectionY < bottom) {
            section(Comments::thread(Comments::Kind::Song, id), left, sectionY);
        }
        CommentSection::draw(Comments::Kind::Song, id, left, right, y + bodyOffset, top, bottom, blocked);
        scroll.end();
        if (scroll.offset + (bottom - top) > contentH - LOAD_AHEAD) {
            CommentSection::loadMore(Comments::Kind::Song, id);
        }
    }
}
