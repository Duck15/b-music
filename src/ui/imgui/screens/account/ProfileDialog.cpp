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
#include "ui/imgui/panel/UiState.h"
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
        constexpr float WIDTH = 440.0f;
        constexpr float PAD = Dialog::PAD;
        constexpr float FIELD = 30.0f;
        constexpr float ROW = 42.0f;
        constexpr float LABEL_W = 52.0f;
        constexpr float AVATAR = 56.0f;
        constexpr float AVATAR_ROW = 72.0f;
        constexpr float NOTE = 20.0f;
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
            widget.bounds(x, y, w, FIELD).block(blocked);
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

        float cropLayout(float x, float y, float w, float h, bool draw) {
            float left = x + PAD;
            float width = w - PAD * 2.0f;
            float cy = y + Dialog::HEADER - 8.0f;
            if (draw) {
                AvatarCrop::draw(left, cy, width, false);
            }
            cy += AvatarCrop::height() + 20.0f;
            if (draw) {
                float buttonY = y + h - Dialog::FOOTER;
                float confirmW = Dialog::buttonWidth("确定");
                float cancelW = Dialog::buttonWidth("取消");
                if (Page::button("profile#crop#cancel", "取消", left + width - confirmW - 8.0f - cancelW, buttonY,
                                 cancelW, false, false, 0, Dialog::BUTTON_H)) {
                    AvatarCrop::close();
                    return cy + Dialog::FOOTER;
                }
                if (Page::button("profile#crop#ok", "确定", left + width - confirmW, buttonY, confirmW, true,
                                 !AvatarCrop::ready() || Profile::uploading(), 0, Dialog::BUTTON_H)) {
                    AvatarCrop::Selection picked = AvatarCrop::selection();
                    AvatarCrop::close();
                    Profile::uploadAvatar(picked.image, picked.x, picked.y, picked.side, uploaded);
                }
            }
            return cy + Dialog::FOOTER;
        }

        void avatarRow(float left, float y, bool blocked) {
            const Account::Profile& profile = Account::profile();
            float avatarY = y + (AVATAR_ROW - AVATAR) * 0.5f;
            MusicRows::cover(profile.avatar, left, avatarY, AVATAR, AVATAR * 0.5f, Icon::USER);
            bool uploading = Profile::uploading();
            if (uploading) {
                UiRender::circle(left + AVATAR * 0.5f, avatarY + AVATAR * 0.5f, AVATAR * 0.5f,
                                 (UiTheme::surface() & 0x00FFFFFFu) | 0xB0000000u);
                Page::spinner(left + AVATAR * 0.5f, avatarY + AVATAR * 0.5f, 9.0f, UiTheme::accent());
            }
            std::string text = uploading ? "正在上传" : "更换头像";
            float w = Page::buttonWidth(text, Icon::IMAGE);
            if (Page::button("profile#avatar", text, left + AVATAR + 16.0f, y + (AVATAR_ROW - FIELD) * 0.5f, w, false,
                             blocked || uploading, Icon::IMAGE, FIELD)) {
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

        float layout(float x, float y, float w, float h, bool draw) {
            if (AvatarCrop::active()) {
                return cropLayout(x, y, w, h, draw);
            }
            bool saving = Profile::saving();
            bool blocked = !seeded || saving;
            float left = x + PAD;
            float width = w - PAD * 2.0f;
            float controlX = left + LABEL_W;
            float controlW = width - LABEL_W;
            float cy = y + Dialog::HEADER - 8.0f;
            if (draw) {
                avatarRow(left, cy, blocked);
            }
            cy += AVATAR_ROW + 4.0f;
            float fieldY = (ROW - FIELD) * 0.5f;
            if (draw) {
                label("昵称", left, cy, ROW);
                TextFieldWidget widget(field(NICKNAME, &draft.nickname, 30));
                widget.box(controlX, cy + fieldY, controlW, FIELD)
                        .radius(7.0f)
                        .bounds(controlX, cy + fieldY, controlW, FIELD)
                        .block(blocked);
                widget.paint();
            }
            cy += ROW;
            if (draw) {
                label("介绍", left, cy, ROW);
                TextFieldWidget widget(field(SIGNATURE, &draft.signature, 300));
                widget.box(controlX, cy + fieldY, controlW, FIELD)
                        .radius(7.0f)
                        .bounds(controlX, cy + fieldY, controlW, FIELD)
                        .block(blocked);
                widget.paint();
            }
            cy += ROW;
            if (draw) {
                label("性别", left, cy, ROW);
                std::vector<Segments::Item> items = {{0, "保密", 0, 0, std::string()},
                                                     {1, "男", 0, 0, std::string()},
                                                     {2, "女", 0, 0, std::string()}};
                int next = Segments::draw("profile#gender", draft.gender, items, controlX,
                                          cy + (ROW - Segments::HEIGHT) * 0.5f, blocked);
                if (next != draft.gender) {
                    draft.gender = next;
                    problem.clear();
                }
            }
            cy += ROW;
            if (draw) {
                label("生日", left, cy, ROW);
                birthdayRow(controlX, cy + fieldY, controlW, blocked);
            }
            cy += ROW;
            if (draw) {
                label("地区", left, cy, ROW);
                regionRow(controlX, cy + fieldY, controlW, blocked);
            }
            cy += ROW;
            if (!problem.empty()) {
                if (draw) {
                    std::string text = UiFont::fitEnd(problem, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, width);
                    UiRender::textY(text, left, cy + 4.0f, NOTE, UiTheme::danger(), UiFont::MEDIUM,
                                    UiWidgets::TEXT_SMALL);
                }
                cy += NOTE + 4.0f;
            }
            cy += 16.0f;
            if (draw) {
                float buttonY = y + h - Dialog::FOOTER;
                std::string confirm = saving ? "正在保存" : "保存";
                float saveW = Dialog::buttonWidth(confirm);
                float cancelW = Dialog::buttonWidth("取消");
                if (Page::button("profile#cancel", "取消", left + width - saveW - 8.0f - cancelW, buttonY, cancelW,
                                 false, saving, 0, Dialog::BUTTON_H)) {
                    Dialog::close();
                    return cy + Dialog::FOOTER;
                }
                if (Page::button("profile#save", confirm, left + width - saveW, buttonY, saveW, true, blocked, 0,
                                 Dialog::BUTTON_H)) {
                    save();
                }
                if (!seeded) {
                    const Users::Detail& detail = Users::get(Account::profile().userId);
                    float midY = y + Dialog::HEADER + AVATAR_ROW + ROW * 2.5f;
                    if (!detail.problem.empty()) {
                        Page::centredText(detail.problem, x + w * 0.5f, midY - 10.0f, NOTE, UiTheme::danger(),
                                          UiWidgets::TEXT_SMALL);
                    }
                }
            }
            return cy + Dialog::FOOTER;
        }

        float heightOf() {
            return layout(0.0f, 0.0f, WIDTH, 0.0f, false);
        }

        void body(float x, float y, float w, float h) {
            if (!Account::signedIn()) {
                Dialog::close();
                return;
            }
            seed();
            Dialog::resize(DIALOG, WIDTH, UiState::motion("profile#height", heightOf(), 18.0f));
            if (Dialog::header(DIALOG, AvatarCrop::active() ? "裁剪头像" : "个人信息设置", x, y, w)) {
                return;
            }
            UiRender::scissor(x, y, w, h);
            layout(x, y, w, h, true);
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
        UiState::remove("profile#height");
        Dialog::open(DIALOG, WIDTH, heightOf(), body, [] {
            NewUi::cancelTextEdit();
            AvatarCrop::close();
            problem.clear();
        });
    }
}
