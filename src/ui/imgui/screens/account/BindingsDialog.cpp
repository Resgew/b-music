#include "ui/imgui/screens/account/BindingsDialog.h"
#include "app/music/Account.h"
#include "app/music/Profile.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/account/QrCode.h"
#include "ui/imgui/screens/shell/Appearance.h"
#include "ui/imgui/screens/shell/Dialog.h"
#include "ui/imgui/screens/shell/Page.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace BindingsDialog {

    namespace {
        const char* const DIALOG = "bindings";
        const char* const SETTINGS_LINK = "orpheus://settings/bindaccount";
        constexpr float WIDTH = 360.0f;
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

        float heightOf() {
            return Dialog::HEADER + Dialog::ROW_H * KIND_COUNT + Dialog::SPACE + Dialog::NOTE_H + Dialog::SPACE +
                    QR_BOX + Dialog::PAD;
        }

        void body(float x, float y, float w, float h) {
            if (!Account::signedIn() || Appearance::hideCommunity()) {
                Dialog::close();
                return;
            }
            if (Dialog::header(DIALOG, "绑定社交账号", x, y, w)) {
                return;
            }
            float left = x + Dialog::PAD;
            float width = w - Dialog::PAD * 2.0f;
            float cy = y + Dialog::HEADER;
            bool loaded = Profile::bindingsLoaded();
            const std::string& problem = Profile::bindingsProblem();
            UiRender::scissor(x, y, w, h);
            for (int i = 0; i < KIND_COUNT; i++) {
                UiRender::textY(KINDS[i].name, left, cy, Dialog::ROW_H, UiTheme::textSecondary(), UiFont::MEDIUM,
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
                        tint = UiTheme::textPrimary();
                    }
                } else if (!problem.empty()) {
                    state = "-";
                }
                if (!state.empty()) {
                    float nameW = UiFont::width(KINDS[i].name, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                    float room = width - nameW - Dialog::GAP;
                    std::string text = UiFont::fitEnd(state, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, room);
                    float textW = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                    UiRender::textY(text, left + width - textW, cy, Dialog::ROW_H, tint, UiFont::MEDIUM,
                                    UiWidgets::TEXT_CONTROL);
                } else {
                    Page::spinner(left + width - 8.0f, cy + Dialog::ROW_H * 0.5f, 6.0f, UiTheme::textMuted());
                }
                if (i + 1 < KIND_COUNT) {
                    UiRender::hLine(left, left + width, cy + Dialog::ROW_H, UiTheme::divider());
                }
                cy += Dialog::ROW_H;
            }
            if (!problem.empty()) {
                Dialog::note(problem, left, cy, width, true);
                cy += Dialog::NOTE_H;
            }
            cy += Dialog::SPACE;
            Page::centredText("绑定、解绑和修改密码请用网易云音乐 App 扫码设置", x + w * 0.5f, cy, Dialog::NOTE_H,
                              UiTheme::textSecondary(), UiWidgets::TEXT_SMALL);
            cy += Dialog::NOTE_H + Dialog::SPACE;
            float qrX = UiRender::snapLayout(x + (w - QR_BOX) * 0.5f);
            QrCode::draw(SETTINGS_LINK, qrX, UiRender::snapLayout(cy), QR_BOX);
            cy += QR_BOX;
            UiRender::unscissor();
            Dialog::fit(cy, false);
        }
    }

    void open() {
        if (!Account::signedIn() || Appearance::hideCommunity()) {
            return;
        }
        Profile::reloadBindings();
        Dialog::open(DIALOG, WIDTH, heightOf(), body, [] { QrCode::release(); });
    }
}
