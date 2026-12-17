#include "ui/imgui/screens/playlist/CreatePlaylistDialog.h"
#include "app/music/Library.h"
#include "app/music/Playlists.h"
#include "app/system/Notices.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/shell/Dialog.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/value/Bind.h"
#include "ui/imgui/widget/TextFieldWidget.h"
#include "ui/imgui/widget/ToggleWidget.h"

#include <memory>
#include <string>
#include <utility>

namespace CreatePlaylistDialog {

    namespace {
        constexpr const char* DIALOG = "playlist#create";
        constexpr const char* NAME = "playlist#create#name";
        constexpr const char* SECRET = "playlist#create#secret";
        constexpr float WIDTH = 360.0f;
        constexpr float ROW_GAP = 4.0f;

        std::string name;
        bool secret = false;
        bool saving = false;
        std::string problem;
        std::function<void(std::int64_t)> after;
        int serial = 0;

        float heightOf() {
            return Dialog::HEADER + Dialog::FIELD_H + ROW_GAP + Dialog::ROW_H + Dialog::GAP + Dialog::FOOTER;
        }

        std::string current() {
            return NewUi::textEditing == NAME ? UiInput::get(NewUi::INPUT_TEXT) : name;
        }

        std::shared_ptr<TextBinding> field() {
            auto binding = std::make_shared<TextBinding>(
                    NAME, [] { return name; },
                    [](const std::string& text) {
                        if (name != text) {
                            problem.clear();
                        }
                        name = text;
                    },
                    std::string("歌单名称"));
            binding->limit = Playlists::NAME_LIMIT;
            return binding;
        }

        void fail(const std::string& text) {
            problem = text;
        }

        void submit() {
            std::string title = Ui::trim(current());
            if (saving) {
                return;
            }
            if (title.empty()) {
                fail("请输入歌单名称");
                return;
            }
            saving = true;
            problem.clear();
            int ticket = ++serial;
            Library::create(title, secret, [ticket](std::int64_t id, const std::string& error) {
                if (ticket != serial) {
                    return;
                }
                saving = false;
                if (id <= 0) {
                    if (Dialog::isOpen(DIALOG)) {
                        fail(error);
                    } else {
                        Notices::add(Notices::Kind::Failed, error, 3000);
                    }
                    return;
                }
                std::function<void(std::int64_t)> done = std::move(after);
                after = nullptr;
                if (Dialog::isOpen(DIALOG)) {
                    Dialog::close();
                }
                Notices::add(Notices::Kind::Done, "已创建歌单", 2000);
                if (done) {
                    done(id);
                } else {
                    MainWindow::showPlaylist(id);
                }
            });
        }

        void body(float x, float y, float w, float h) {
            if (Dialog::header(DIALOG, "新建歌单", x, y, w)) {
                return;
            }
            float left = x + Dialog::PAD;
            float width = w - Dialog::PAD * 2.0f;
            float cy = y + Dialog::HEADER;
            TextFieldWidget input(field());
            input.box(left, cy, width, Dialog::FIELD_H)
                    .radius(Dialog::FIELD_RADIUS)
                    .bounds(left, cy, width, Dialog::FIELD_H)
                    .block(saving);
            input.paint();
            cy += Dialog::FIELD_H + ROW_GAP;
            UiRender::textY("设为隐私歌单", left, cy, Dialog::ROW_H, UiTheme::textSecondary(), UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);
            auto flag = std::make_shared<FlagBinding>(SECRET, [] { return secret; }, [](bool on) { secret = on; });
            ToggleWidget toggle(SECRET, flag, true);
            toggle.bounds(left + width - 30.0f, cy + (Dialog::ROW_H - 18.0f) * 0.5f, 30.0f, 18.0f)
                    .hitArea(left, cy, width, Dialog::ROW_H)
                    .block(saving);
            toggle.paint();
            cy += Dialog::ROW_H;
            if (!problem.empty()) {
                Dialog::note(problem, left, cy, width, true);
                cy += Dialog::NOTE_H;
            }
            Dialog::fit(cy);
            bool ready = !Ui::trim(current()).empty();
            int pressed = Dialog::footer(
                    x, y, w, h,
                    {{"playlist#create#cancel", "取消"}, {"playlist#create#ok", "创建", true, !ready, saving}});
            if (pressed == 0) {
                Dialog::close();
                return;
            }
            if (pressed == 1) {
                submit();
            }
        }
    }

    void open(std::function<void(std::int64_t)> created) {
        name.clear();
        secret = false;
        saving = false;
        problem.clear();
        after = std::move(created);
        ++serial;
        Dialog::open(DIALOG, WIDTH, heightOf(), body, [] {
            after = nullptr;
            ++serial;
            saving = false;
        });
    }
}
