#include "ui/imgui/screens/account/ProfileDialog.h"
#include "ui/imgui/screens/account/AvatarCrop.h"
#include "app/music/Account.h"
#include "app/music/Profile.h"
#include "app/music/Users.h"
#include "app/system/Notices.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/shell/Dialog.h"
#include "ui/imgui/screens/shell/FileDialog.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/Segments.h"
#include "ui/imgui/value/Bind.h"
#include "ui/imgui/widget/SelectWidget.h"
#include "ui/imgui/widget/TextFieldWidget.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace ProfileDialog {

    namespace {
        const char* const DIALOG = "profile";
        const char* const NICKNAME = "profile#nickname";
        const char* const SIGNATURE = "profile#signature";
        constexpr float WIDTH = 420.0f;
        constexpr float LABEL_W = 52.0f;
        constexpr float AVATAR = 56.0f;
        constexpr float AVATAR_GAP = 16.0f;
        constexpr float GAP = 8.0f;
        constexpr int FIRST_YEAR = 1920;
        constexpr std::int64_t DAY_MS = 86400000;
        constexpr std::int64_t CHINA_OFFSET_MS = 8LL * 3600000;

        struct Draft {
            std::string nickname;
            std::string signature;
            int gender = 0;
            int year = 0;
            int month = 0;
            int day = 0;
            std::int64_t birthday = 0;
            int province = 0;
            int city = 0;
            bool regionTouched = false;
        };

        Draft draft;
        bool seeded = false;
        std::string problem;

        std::int64_t daysFromCivil(int y, int m, int d) {
            y -= m <= 2 ? 1 : 0;
            int era = (y >= 0 ? y : y - 399) / 400;
            int yoe = y - era * 400;
            int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
            int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
            return (std::int64_t) era * 146097 + doe - 719468;
        }

        void civilFromDays(std::int64_t z, int& y, int& m, int& d) {
            z += 719468;
            std::int64_t era = (z >= 0 ? z : z - 146096) / 146097;
            int doe = (int) (z - era * 146097);
            int yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
            int doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
            int mp = (5 * doy + 2) / 153;
            d = doy - (153 * mp + 2) / 5 + 1;
            m = mp < 10 ? mp + 3 : mp - 9;
            y = (int) (yoe + era * 400) + (m <= 2 ? 1 : 0);
        }

        int thisYear() {
            std::time_t now = std::time(nullptr);
            std::tm local{};
#if defined(_WIN32)
            if (localtime_s(&local, &now) != 0) {
                return 2026;
            }
#else
            if (localtime_r(&now, &local) == nullptr) {
                return 2026;
            }
#endif
            return local.tm_year + 1900;
        }

        int daysIn(int year, int month) {
            static const int lengths[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
            if (month < 1 || month > 12) {
                return 31;
            }
            bool leap = year > 0 && ((year % 4 == 0 && year % 100 != 0) || year % 400 == 0);
            return month == 2 && leap ? 29 : lengths[month - 1];
        }

        void seed() {
            if (seeded) {
                return;
            }
            const Account::Profile& profile = Account::profile();
            const Users::Detail& detail = Users::get(profile.userId);
            if (!detail.loaded || detail.loading) {
                return;
            }
            seeded = true;
            draft = Draft();
            draft.nickname = detail.nickname.empty() ? profile.nickname : detail.nickname;
            draft.signature = detail.signature;
            draft.gender = std::clamp(detail.gender, 0, 2);
            draft.birthday = detail.birthday;
            draft.province = detail.province;
            draft.city = detail.city;
            if (detail.birthday != 0) {
                int y = 0;
                int m = 0;
                int d = 0;
                std::int64_t shifted = detail.birthday + CHINA_OFFSET_MS;
                std::int64_t days = shifted >= 0 ? shifted / DAY_MS : -((-shifted + DAY_MS - 1) / DAY_MS);
                civilFromDays(days, y, m, d);
                if (y >= FIRST_YEAR && y <= thisYear()) {
                    draft.year = y;
                    draft.month = m;
                    draft.day = d;
                }
            }
        }

        std::string live(const char* owner, const std::string& stored) {
            return NewUi::textEditing == owner ? UiInput::get(NewUi::INPUT_TEXT) : stored;
        }

        std::shared_ptr<TextBinding> field(const char* owner, std::string* target, int limit) {
            auto binding = std::make_shared<TextBinding>(
                    owner, [target] { return *target; },
                    [target](const std::string& text) {
                        if (*target != text) {
                            problem.clear();
                        }
                        *target = text;
                    },
                    std::string());
            binding->limit = limit;
            return binding;
        }

        const Profile::Province* provinceOf(int province, int city) {
            const std::vector<Profile::Province>& regions = Profile::regions();
            for (const Profile::Province& item : regions) {
                if (item.id == province) {
                    return &item;
                }
            }
            for (const Profile::Province& item : regions) {
                for (const Profile::City& place : item.cities) {
                    if (place.id == city) {
                        return &item;
                    }
                }
            }
            return nullptr;
        }

        void label(const std::string& text, float x, float y, float h) {
            UiRender::textY(text, x, y, h, UiTheme::textSecondary(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
        }

        void select(const std::string& id, const std::shared_ptr<Choice>& choice, float x, float y, float w,
                    bool blocked) {
            SelectWidget widget(id, choice);
            widget.bounds(x, y, w, Page::FIELD_H).block(blocked);
            widget.paint();
        }

        void uploaded(const std::string& failed) {
            if (failed.empty()) {
                Notices::add(Notices::Kind::Done, "头像已更新", 2000);
            } else {
                Notices::add(Notices::Kind::Failed, "头像上传失败：" + failed, 3000);
            }
        }

        void pickAvatar() {
            FileDialog::openFiles("选择头像", {{"图片", {"jpg", "jpeg", "png"}}}, false,
                                  [](const std::vector<std::filesystem::path>& files) {
                                      if (files.empty() || !Dialog::isOpen(DIALOG)) {
                                          return;
                                      }
                                      NewUi::commitTextEdit();
                                      AvatarCrop::open(files.front());
                                  });
        }

        void cropBody(float x, float y, float w, float h) {
            float cy = y + Dialog::HEADER;
            AvatarCrop::draw(x + Dialog::PAD, cy, w - Dialog::PAD * 2.0f, false);
            Dialog::fit(cy + AvatarCrop::height());
            bool ready = AvatarCrop::ready() && !Profile::uploading();
            int pressed = Dialog::footer(x, y, w, h,
                                         {{"profile#crop#cancel", "取消"}, {"profile#crop#ok", "确定", true, !ready}});
            if (pressed == 0) {
                AvatarCrop::close();
                return;
            }
            if (pressed == 1) {
                AvatarCrop::Selection picked = AvatarCrop::selection();
                AvatarCrop::close();
                Profile::uploadAvatar(picked.image, picked.x, picked.y, picked.side, uploaded);
            }
        }

        void avatarRow(float left, float y, bool blocked) {
            const Account::Profile& profile = Account::profile();
            MusicRows::cover(profile.avatar, left, y, AVATAR, AVATAR * 0.5f, Icon::USER);
            bool uploading = Profile::uploading();
            if (uploading) {
                UiRender::circle(left + AVATAR * 0.5f, y + AVATAR * 0.5f, AVATAR * 0.5f,
                                 (UiTheme::surface() & 0x00FFFFFFu) | 0xB0000000u);
                Page::spinner(left + AVATAR * 0.5f, y + AVATAR * 0.5f, 9.0f, UiTheme::accent());
            }
            float w = Dialog::buttonWidth("更换头像", Icon::IMAGE);
            if (Dialog::button("profile#avatar", "更换头像", left + AVATAR + AVATAR_GAP,
                               y + (AVATAR - Dialog::BUTTON_H) * 0.5f, w, false, blocked, uploading, Icon::IMAGE)) {
                pickAvatar();
            }
        }

        void birthdayRow(float x, float y, float w, bool blocked) {
            int last = thisYear();
            std::vector<std::pair<int, std::string>> years;
            for (int year = last; year >= FIRST_YEAR; year--) {
                years.push_back({year, std::to_string(year) + " 年"});
            }
            std::vector<std::pair<int, std::string>> months;
            for (int month = 1; month <= 12; month++) {
                months.push_back({month, std::to_string(month) + " 月"});
            }
            std::vector<std::pair<int, std::string>> days;
            int count = daysIn(draft.year, draft.month);
            for (int day = 1; day <= count; day++) {
                days.push_back({day, std::to_string(day) + " 日"});
            }
            auto clampDay = [] { draft.day = std::min(draft.day, daysIn(draft.year, draft.month)); };
            float yearW = std::round((w - GAP * 2.0f) * 0.4f);
            float partW = std::round((w - GAP * 2.0f - yearW) * 0.5f);
            select("profile#year",
                   ModeBinding::mapped<int>(
                           "profile#year", [] { return draft.year; },
                           [clampDay](int value) {
                               draft.year = value;
                               clampDay();
                           },
                           years, "年"),
                   x, y, yearW, blocked);
            select("profile#month",
                   ModeBinding::mapped<int>(
                           "profile#month", [] { return draft.month; },
                           [clampDay](int value) {
                               draft.month = value;
                               clampDay();
                           },
                           months, "月"),
                   x + yearW + GAP, y, partW, blocked);
            select("profile#day",
                   ModeBinding::mapped<int>(
                           "profile#day", [] { return draft.day; }, [](int value) { draft.day = value; }, days, "日"),
                   x + yearW + GAP + partW + GAP, y, w - yearW - partW - GAP * 2.0f, blocked);
        }

        void regionRow(float x, float y, float w, bool blocked) {
            const std::vector<Profile::Province>& regions = Profile::regions();
            const Profile::Province* chosen = provinceOf(draft.province, draft.city);
            std::vector<std::pair<int, std::string>> provinces;
            for (const Profile::Province& item : regions) {
                provinces.push_back({item.id, item.name});
            }
            std::vector<std::pair<int, std::string>> cities;
            if (chosen != nullptr) {
                for (const Profile::City& place : chosen->cities) {
                    cities.push_back({place.id, place.name});
                }
            }
            int shown = chosen != nullptr ? chosen->id : 0;
            std::string empty = Profile::regionsLoading() ? "正在加载" : "省份";
            float half = std::round((w - GAP) * 0.5f);
            select("profile#province",
                   ModeBinding::mapped<int>(
                           "profile#province", [shown] { return shown; },
                           [](int value) {
                               const Profile::Province* next = provinceOf(value, 0);
                               draft.province = value;
                               draft.city = next != nullptr && !next->cities.empty() ? next->cities.front().id : 0;
                               draft.regionTouched = true;
                           },
                           provinces, empty),
                   x, y, half, blocked || regions.empty());
            select("profile#city",
                   ModeBinding::mapped<int>(
                           "profile#city", [] { return draft.city; },
                           [shown](int value) {
                               draft.province = shown;
                               draft.city = value;
                               draft.regionTouched = true;
                           },
                           cities, "城市"),
                   x + half + GAP, y, w - half - GAP, blocked || cities.empty());
        }

        void save() {
            if (!seeded || Profile::saving()) {
                return;
            }
            b_music_base_ncm::UserProfileUpdate update;
            update.nickname = Ui::trim(live(NICKNAME, draft.nickname));
            update.signature = live(SIGNATURE, draft.signature);
            if (update.nickname.empty()) {
                problem = "昵称不能为空";
                return;
            }
            update.gender = draft.gender;
            update.birthday = draft.birthday;
            if (draft.year > 0 && draft.month > 0 && draft.day > 0) {
                update.birthday = daysFromCivil(draft.year, draft.month, draft.day) * DAY_MS - CHINA_OFFSET_MS;
            }
            update.province = draft.province;
            update.city = draft.city;
            if (draft.regionTouched) {
                const Profile::Province* chosen = provinceOf(draft.province, draft.city);
                if (chosen != nullptr) {
                    update.province = chosen->id;
                }
            }
            NewUi::cancelTextEdit();
            draft.nickname = update.nickname;
            draft.signature = update.signature;
            problem.clear();
            Profile::save(update, [](const std::string& failed) {
                if (!failed.empty()) {
                    problem = failed;
                    return;
                }
                Notices::add(Notices::Kind::Done, "个人信息已保存", 2000);
                if (Dialog::isOpen(DIALOG)) {
                    Dialog::close();
                }
            });
        }

        void formBody(float x, float y, float w, float h) {
            bool saving = Profile::saving();
            bool blocked = !seeded || saving;
            float left = x + Dialog::PAD;
            float width = w - Dialog::PAD * 2.0f;
            float controlX = left + LABEL_W;
            float controlW = width - LABEL_W;
            float cy = y + Dialog::HEADER;
            avatarRow(left, cy, blocked);
            cy += AVATAR + Dialog::SPACE;
            label("昵称", left, cy, Dialog::FIELD_H);
            TextFieldWidget nickname(field(NICKNAME, &draft.nickname, 30));
            nickname.box(controlX, cy, controlW, Dialog::FIELD_H)
                    .radius(Dialog::FIELD_RADIUS)
                    .bounds(controlX, cy, controlW, Dialog::FIELD_H)
                    .block(blocked);
            nickname.paint();
            cy += Dialog::FIELD_H + GAP;
            label("介绍", left, cy, Dialog::FIELD_H);
            TextFieldWidget signature(field(SIGNATURE, &draft.signature, 300));
            signature.box(controlX, cy, controlW, Dialog::FIELD_H)
                    .radius(Dialog::FIELD_RADIUS)
                    .bounds(controlX, cy, controlW, Dialog::FIELD_H)
                    .block(blocked);
            signature.paint();
            cy += Dialog::FIELD_H + GAP;
            label("性别", left, cy, Dialog::ROW_H);
            std::vector<Segments::Item> items = {
                    {0, "保密", 0, 0, std::string()}, {1, "男", 0, 0, std::string()}, {2, "女", 0, 0, std::string()}};
            int next = Segments::draw("profile#gender", draft.gender, items, controlX,
                                      cy + (Dialog::ROW_H - Segments::HEIGHT) * 0.5f, blocked);
            if (next != draft.gender) {
                draft.gender = next;
                problem.clear();
            }
            cy += Dialog::ROW_H;
            float selectY = (Dialog::ROW_H - Page::FIELD_H) * 0.5f;
            label("生日", left, cy, Dialog::ROW_H);
            birthdayRow(controlX, cy + selectY, controlW, blocked);
            cy += Dialog::ROW_H;
            label("地区", left, cy, Dialog::ROW_H);
            regionRow(controlX, cy + selectY, controlW, blocked);
            cy += Dialog::ROW_H;
            std::string shown = problem;
            if (shown.empty() && !seeded) {
                shown = Users::get(Account::profile().userId).problem;
            }
            if (!shown.empty()) {
                Dialog::note(shown, left, cy, width, true);
                cy += Dialog::NOTE_H;
            }
            Dialog::fit(cy);
            int pressed = Dialog::footer(
                    x, y, w, h,
                    {{"profile#cancel", "取消", false, saving}, {"profile#save", "保存", true, !seeded, saving}});
            if (pressed == 0) {
                Dialog::close();
                return;
            }
            if (pressed == 1) {
                save();
            }
        }

        float heightOf() {
            return Dialog::HEADER + AVATAR + Dialog::SPACE + (Dialog::FIELD_H + GAP) * 2.0f + Dialog::ROW_H * 3.0f +
                    Dialog::GAP + Dialog::FOOTER;
        }

        void body(float x, float y, float w, float h) {
            if (!Account::signedIn()) {
                Dialog::close();
                return;
            }
            seed();
            if (Dialog::header(DIALOG, AvatarCrop::active() ? "裁剪头像" : "个人信息设置", x, y, w)) {
                return;
            }
            UiRender::scissor(x, y, w, h);
            if (AvatarCrop::active()) {
                cropBody(x, y, w, h);
            } else {
                formBody(x, y, w, h);
            }
            UiRender::unscissor();
        }
    }

    void open() {
        if (!Account::signedIn()) {
            return;
        }
        seeded = false;
        problem.clear();
        draft = Draft();
        Users::open(Account::profile().userId);
        Profile::regions();
        AvatarCrop::close();
        Dialog::open(DIALOG, WIDTH, heightOf(), body, [] {
            NewUi::cancelTextEdit();
            AvatarCrop::close();
            problem.clear();
        });
    }
}
