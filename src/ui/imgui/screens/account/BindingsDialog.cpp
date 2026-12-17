#include "ui/imgui/screens/account/BindingsDialog.h"
#include "app/music/Account.h"
#include "app/music/Profile.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/account/QrCode.h"
#include "ui/imgui/screens/shell/Dialog.h"
#include "ui/imgui/screens/shell/Page.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace BindingsDialog {

    namespace {
        const char* const DIALOG = "bindings";
        const char* const SETTINGS_LINK = "orpheus://settings/bindaccount";
        constexpr float WIDTH = 400.0f;
        constexpr float PAD = Dialog::PAD;
        constexpr float ROW = 40.0f;
        constexpr float NOTE = 20.0f;
        constexpr float QR_BOX = 112.0f;

        struct Kind {
            int type;
            const char* name;
        };

        constexpr Kind KINDS[] = {{1, "手机号"}, {0, "网易邮箱"}, {10, "微信"}, {5, "QQ"}, {2, "新浪微博"}};
        constexpr int KIND_COUNT = (int) (sizeof(KINDS) / sizeof(KINDS[0]));

        const Profile::Binding* bindingOf(int type) {
            for (const Profile::Binding& item : Profile::bindings()) {
                if (item.type == type) {
                    return &item;
                }
            }
            return nullptr;
        }

        float layout(float x, float y, float w, bool draw) {
            float left = x + PAD;
            float width = w - PAD * 2.0f;
            float cy = y + Dialog::HEADER - 6.0f;
            bool loaded = Profile::bindingsLoaded();
            const std::string& problem = Profile::bindingsProblem();
            for (int i = 0; i < KIND_COUNT; i++) {
                if (draw) {
                    UiRender::textY(KINDS[i].name, left, cy, ROW, UiTheme::textPrimary(), UiFont::MEDIUM,
                                    UiWidgets::TEXT_CONTROL);
                    std::string state;
                    uint32_t tint = UiTheme::textMuted();
                    if (loaded) {
                        const Profile::Binding* item = bindingOf(KINDS[i].type);
                        if (item == nullptr) {
                            state = "未绑定";
                        } else {
                            state = item->display.empty() ? std::string("已绑定") : item->display;
                            if (item->type == 1 && !item->hasPassword) {
                                state += "，未设置密码";
                            }
                            tint = UiTheme::textSecondary();
                        }
                    } else if (!problem.empty()) {
                        state = "-";
                    }
                    if (!state.empty()) {
                        float room = width - 96.0f;
                        std::string text = UiFont::fitEnd(state, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, room);
                        float textW = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                        UiRender::textY(text, left + width - textW, cy, ROW, tint, UiFont::MEDIUM,
                                        UiWidgets::TEXT_CONTROL);
                    } else {
                        Page::spinner(left + width - 8.0f, cy + ROW * 0.5f, 6.0f, UiTheme::textMuted());
                    }
                    if (i + 1 < KIND_COUNT) {
                        UiRender::hLine(left, left + width, cy + ROW, UiTheme::divider());
                    }
                }
                cy += ROW;
            }
            if (!problem.empty()) {
                if (draw) {
                    std::string text = UiFont::fitEnd(problem, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, width);
                    UiRender::textY(text, left, cy + 4.0f, NOTE, UiTheme::danger(), UiFont::MEDIUM,
                                    UiWidgets::TEXT_SMALL);
                }
                cy += NOTE + 4.0f;
            }
            cy += 18.0f;
            if (draw) {
                Page::centredText("绑定、解绑和修改密码请用网易云音乐 App 扫码设置", x + w * 0.5f, cy, NOTE,
                                  UiTheme::textSecondary(), UiWidgets::TEXT_SMALL);
            }
            cy += NOTE + 12.0f;
            if (draw) {
                float qrX = UiRender::snapLayout(x + (w - QR_BOX) * 0.5f);
                QrCode::draw(SETTINGS_LINK, qrX, UiRender::snapLayout(cy), QR_BOX);
            }
            cy += QR_BOX;
            return cy + PAD;
        }

        float heightOf() {
            return layout(0.0f, 0.0f, WIDTH, false);
        }

        void body(float x, float y, float w, float h) {
            if (!Account::signedIn()) {
                Dialog::close();
                return;
            }
            Dialog::resize(DIALOG, WIDTH, UiState::motion("bindings#height", heightOf(), 18.0f));
            if (Dialog::header(DIALOG, "绑定社交账号", x, y, w)) {
                return;
            }
            UiRender::scissor(x, y, w, h);
            layout(x, y, w, true);
            UiRender::unscissor();
        }
    }

    void open() {
        if (!Account::signedIn()) {
            return;
        }
        Profile::reloadBindings();
        UiState::remove("bindings#height");
        Dialog::open(DIALOG, WIDTH, heightOf(), body, [] { QrCode::release(); });
    }
}
