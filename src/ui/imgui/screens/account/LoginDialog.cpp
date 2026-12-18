#include "ui/imgui/screens/account/LoginDialog.h"
#include "ui/imgui/panel/Icon.h"
#include "app/music/Account.h"
#include "app/music/Login.h"
#include "app/music/MusicApi.h"
#include "ui/imgui/menu/MenuItems.h"
#include "ui/imgui/screens/account/QrCode.h"
#include "ui/imgui/screens/shell/Dialog.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/Segments.h"

#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiImages.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/value/Bind.h"
#include "ui/imgui/widget/TextFieldWidget.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace LoginDialog {

    namespace {
        const char* const DIALOG = "login";
        const char* const PHONE = "login#phone";
        const char* const PASSWORD = "login#password";
        const char* const CAPTCHA = "login#captcha";
        const char* const EMAIL = "login#email";
        const char* const EMAIL_PASSWORD = "login#emailPassword";
        constexpr float WIDTH = 360.0f;
        constexpr float LINK_GAP = 6.0f;
        constexpr float QR_BOX = 112.0f;
        constexpr float SIDE_GAP = 32.0f;
        constexpr float NAME_GAP = 6.0f;
        constexpr float NAME_H = 22.0f;
        constexpr float SMS_W = 104.0f;
        constexpr float AVATAR = 36.0f;

        enum Mode { MODE_QR, MODE_PHONE, MODE_EMAIL, MODE_COUNT };

        const char* const MODE_LABELS[MODE_COUNT] = {"扫码登录", "手机号登录", "邮箱登录"};

        Mode mode = MODE_QR;
        bool captchaMode = false;
        std::string phone;
        std::string password;
        std::string captcha;
        std::string email;
        std::string emailPassword;
        std::string focusNext;
        bool submitRequested = false;
        std::uint64_t openedSession = 0;
        bool openedSignedIn = false;

        std::string live(const char* owner, const std::string& stored) {
            return NewUi::textEditing == owner ? UiInput::get(NewUi::INPUT_TEXT) : stored;
        }

        std::shared_ptr<TextBinding> field(const char* owner, std::string* target, const char* next, int limit,
                                           bool masked) {
            auto binding = std::make_shared<TextBinding>(
                    owner, [target] { return *target; },
                    [target, next](const std::string& text) {
                        if (*target != text) {
                            Login::clearProblem();
                        }
                        *target = text;
                        if (!ImGui::IsKeyPressed(ImGuiKey_Enter) && !ImGui::IsKeyPressed(ImGuiKey_KeypadEnter)) {
                            return;
                        }
                        if (next != nullptr) {
                            focusNext = next;
                        } else {
                            submitRequested = true;
                        }
                    },
                    std::string());
            binding->limit = limit;
            binding->masked = masked;
            return binding;
        }

        std::shared_ptr<TextBinding> bindingOf(const std::string& owner) {
            if (owner == PASSWORD) {
                return field(PASSWORD, &password, nullptr, 128, true);
            }
            if (owner == CAPTCHA) {
                return field(CAPTCHA, &captcha, nullptr, 8, false);
            }
            if (owner == EMAIL) {
                return field(EMAIL, &email, EMAIL_PASSWORD, 256, false);
            }
            if (owner == EMAIL_PASSWORD) {
                return field(EMAIL_PASSWORD, &emailPassword, nullptr, 128, true);
            }
            return field(PHONE, &phone, captchaMode ? CAPTCHA : PASSWORD, 20, false);
        }

        void submit() {
            if (Login::busy()) {
                return;
            }
            if (mode == MODE_EMAIL) {
                std::string account = Ui::trim(live(EMAIL, email));
                std::string secret = live(EMAIL_PASSWORD, emailPassword);
                if (account.empty()) {
                    Login::report("请输入邮箱");
                    focusNext = EMAIL;
                } else if (secret.empty()) {
                    Login::report("请输入密码");
                    focusNext = EMAIL_PASSWORD;
                } else {
                    Login::withEmail(account, secret);
                }
                return;
            }
            std::string number = Ui::trim(live(PHONE, phone));
            if (number.empty()) {
                Login::report("请输入手机号");
                focusNext = PHONE;
                return;
            }
            if (captchaMode) {
                std::string code = Ui::trim(live(CAPTCHA, captcha));
                if (code.empty()) {
                    Login::report("请输入验证码");
                    focusNext = CAPTCHA;
                } else {
                    Login::withCaptcha(number, code);
                }
                return;
            }
            std::string secret = live(PASSWORD, password);
            if (secret.empty()) {
                Login::report("请输入密码");
                focusNext = PASSWORD;
            } else {
                Login::withPassword(number, secret);
            }
        }

        void switchMode(Mode next) {
            if (next == mode) {
                return;
            }
            NewUi::cancelTextEdit();
            if (mode == MODE_QR) {
                Login::stopQr();
            }
            mode = next;
            Login::clearProblem();
            if (mode == MODE_QR) {
                Login::startQr();
            } else {
                focusNext = mode == MODE_PHONE ? PHONE : EMAIL;
            }
        }

        bool textLink(const std::string& text, float x, float y, bool blocked) {
            float w = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            bool over = !blocked && NewUi::hit(x, y, w, Dialog::NOTE_H);
            uint32_t color = over ? UiTheme::textSecondary() : UiTheme::textMuted();
            UiRender::textY(text, x, y, Dialog::NOTE_H, color, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            UiRender::hLine(x, x + w, y + Dialog::NOTE_H * 0.5f + 6.0f, color);
            if (over) {
                UiCursor::hand();
            }
            return !blocked && NewUi::click(x, y, w, Dialog::NOTE_H);
        }

        void segments(float cx, float y, bool blocked) {
            std::vector<Segments::Item> items;
            for (int i = 0; i < MODE_COUNT; i++) {
                items.push_back({i, MODE_LABELS[i], 0, 0, std::string()});
            }
            float x = std::round(cx - Segments::width(items) * 0.5f);
            int next = Segments::draw("login", (int) mode, items, x, y, blocked);
            if (next != (int) mode) {
                switchMode((Mode) next);
            }
        }

        void avatar(const std::string& url, float cx, float cy, float size) {
            uint32_t texture = 0;
            std::string source = url.empty() ? url : url + "?imageView&thumbnail=120y120&type=jpg";
            if (!source.empty()) {
                UiImages::resolve(source);
                texture = UiImages::textureOf(source);
            }
            if (texture != 0) {
                UiRender::roundTexture(texture, cx - size * 0.5f, cy - size * 0.5f, size, size, size * 0.5f, 0.0f, 0u,
                                       (float) UiImages::widthOf(source), (float) UiImages::heightOf(source));
                return;
            }
            UiRender::circle(cx, cy, size * 0.5f, UiTheme::accentSoft(255));
            UiWidgets::icon(Ui::glyph(Icon::USER), cx, cy, UiTheme::accentText(), size * 0.4f);
        }

        std::string qrText(Login::QrStage stage) {
            switch (stage) {
                case Login::QrStage::Loading: return "正在加载二维码";
                case Login::QrStage::Waiting: return "打开网易云音乐 App 扫码登录";
                case Login::QrStage::Scanned: return "已扫码，请在手机上确认登录";
                case Login::QrStage::Expired: return "二维码已失效，点击刷新";
                case Login::QrStage::Failed: return "二维码加载失败，点击重试";
                default: return std::string();
            }
        }

        std::string qrHint(Login::QrStage stage, bool local) {
            if (stage == Login::QrStage::Waiting) {
                return local ? "使用网易云音乐 App 扫码登录，或点击头像登录" : "使用网易云音乐 App 扫码登录";
            }
            return qrText(stage);
        }

        void qrCode(const Login::QrState& qr, float x, float y) {
            float cx = x + QR_BOX * 0.5f;
            float cy = y + QR_BOX * 0.5f;
            if (!qr.link.empty()) {
                QrCode::draw(qr.link, x, y, QR_BOX);
            } else {
                UiRender::roundRect(x, y, QR_BOX, QR_BOX, 8.0f, UiTheme::surfaceRaised());
            }
            if (qr.stage == Login::QrStage::Loading) {
                Page::spinner(cx, cy, 10.0f, UiTheme::accent());
            }
            bool retry = qr.stage == Login::QrStage::Expired || qr.stage == Login::QrStage::Failed;
            if (qr.stage != Login::QrStage::Scanned && !retry) {
                return;
            }
            UiRender::roundRect(x, y, QR_BOX, QR_BOX, 8.0f, (UiTheme::surface() & 0x00FFFFFFu) | 0xEB000000u);
            if (!retry) {
                avatar(qr.avatar, cx, cy - 12.0f, AVATAR);
                std::string name = UiFont::fitEnd(qr.nickname, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, QR_BOX - 24.0f);
                Page::centredText(name, cx, cy + AVATAR * 0.5f - 4.0f, NAME_H, UiTheme::textPrimary(),
                                  UiWidgets::TEXT_CONTROL);
                return;
            }
            bool hovered = NewUi::hit(x, y, QR_BOX, QR_BOX);
            float lit = UiState::motion("login#qr#retry", hovered ? 1.0f : 0.0f, 18.0f);
            UiRender::circle(cx, cy, 22.0f, UiRender::mix(UiTheme::surfaceRaised(), UiTheme::accent(), lit));
            UiWidgets::icon(Ui::glyph(Icon::REFRESH), cx, cy,
                            UiRender::mix(UiTheme::textPrimary(), UiTheme::onAccent(), lit), 14.0f);
            if (hovered) {
                UiCursor::hand();
            }
            if (NewUi::click(x, y, QR_BOX, QR_BOX)) {
                UiSound::request(UiSound::TICK);
                Login::startQr();
            }
        }

        void localCard(const Login::LocalAccount& local, float x, float y, bool interactive) {
            bool working = Login::busy();
            float cardH = QR_BOX + NAME_GAP + NAME_H;
            bool hovered = interactive && !working && NewUi::hit(x, y, QR_BOX, cardH);
            float lit = UiState::motion("login#local#hover", hovered ? 1.0f : 0.0f, 18.0f);
            std::string source =
                    local.avatar.empty() ? std::string() : local.avatar + "?imageView&thumbnail=280y280&type=jpg";
            uint32_t texture = 0;
            if (!source.empty()) {
                UiImages::resolve(source);
                texture = UiImages::textureOf(source);
            }
            if (texture != 0) {
                UiRender::roundTexture(texture, x, y, QR_BOX, QR_BOX, 8.0f, 0.0f, 0u, (float) UiImages::widthOf(source),
                                       (float) UiImages::heightOf(source));
            } else {
                UiRender::roundRect(x, y, QR_BOX, QR_BOX, 8.0f, UiTheme::surfaceRaised());
                UiRender::outline(x, y, QR_BOX, QR_BOX, 8.0f, UiTheme::border(UiTheme::outlineSoft()));
                UiWidgets::icon(Ui::glyph(Icon::USER), x + QR_BOX * 0.5f, y + QR_BOX * 0.5f, UiTheme::textMuted(),
                                28.0f);
            }
            if (lit > 0.001f && !working) {
                UiRender::roundRect(x, y, QR_BOX, QR_BOX, 8.0f, UiRender::color(0, 0, 0, Ui::round(120 * lit)));
                UiWidgets::icon(Ui::glyph(Icon::LOG_IN), x + QR_BOX * 0.5f, y + QR_BOX * 0.5f,
                                UiRender::color(255, 255, 255, Ui::round(255 * lit)), 20.0f);
            }
            if (working) {
                UiRender::roundRect(x, y, QR_BOX, QR_BOX, 8.0f, (UiTheme::surface() & 0x00FFFFFFu) | 0xB0000000u);
                Page::spinner(x + QR_BOX * 0.5f, y + QR_BOX * 0.5f, 10.0f, UiTheme::accent());
            }
            std::string name = UiFont::fitEnd(local.nickname, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, QR_BOX);
            Page::centredText(name, x + QR_BOX * 0.5f, y + QR_BOX + NAME_GAP, NAME_H, UiTheme::textPrimary(),
                              UiWidgets::TEXT_CONTROL);
            if (hovered) {
                UiCursor::hand();
            }
            if (interactive && !working && NewUi::click(x, y, QR_BOX, cardH)) {
                UiSound::request(UiSound::TICK);
                Login::importClient();
            }
        }

        float qrBody(float cx, float cy) {
            const Login::QrState& qr = Login::qr();
            const Login::LocalAccount& local = Login::localAccount();
            Page::centredText(qrHint(qr.stage, local.found), cx, cy, Dialog::NOTE_H, UiTheme::textSecondary(),
                              UiWidgets::TEXT_CONTROL);
            cy += Dialog::NOTE_H + Dialog::SPACE;
            float split = UiState::motion("login#local", local.found ? 1.0f : 0.0f, 14.0f);
            float pairW = QR_BOX * 2.0f + SIDE_GAP;
            float rowY = UiRender::snapLayout(cy);
            float qrX = UiRender::snapLayout(UiRender::lerp(cx - QR_BOX * 0.5f, cx - pairW * 0.5f, split));
            qrCode(qr, qrX, rowY);
            if (split > 0.01f) {
                float savedAlpha = UiRender::alphaMul;
                UiRender::alphaMul = savedAlpha * split;
                localCard(local, UiRender::snapLayout(cx + pairW * 0.5f - QR_BOX), rowY, split > 0.99f);
                UiRender::alphaMul = savedAlpha;
            }
            return cy + QR_BOX + NAME_GAP + NAME_H;
        }

        void fieldBox(const std::shared_ptr<TextBinding>& value, float x, float y, float w, bool blocked) {
            TextFieldWidget widget(value);
            widget.box(x, y, w, Dialog::FIELD_H)
                    .radius(Dialog::FIELD_RADIUS)
                    .bounds(x, y, w, Dialog::FIELD_H)
                    .block(blocked);
            widget.paint();
        }

        float formBody(float left, float width, float cy, bool working) {
            if (mode == MODE_EMAIL) {
                Dialog::label("邮箱", left, cy);
                cy += Dialog::LABEL_H;
                fieldBox(bindingOf(EMAIL), left, cy, width, working);
                cy += Dialog::FIELD_H + Dialog::SPACE;
                Dialog::label("密码", left, cy);
                cy += Dialog::LABEL_H;
                fieldBox(bindingOf(EMAIL_PASSWORD), left, cy, width, working);
                return cy + Dialog::FIELD_H;
            }
            Dialog::label("手机号", left, cy);
            cy += Dialog::LABEL_H;
            fieldBox(bindingOf(PHONE), left, cy, width, working);
            cy += Dialog::FIELD_H + Dialog::SPACE;
            Dialog::label(captchaMode ? "验证码" : "密码", left, cy);
            cy += Dialog::LABEL_H;
            if (captchaMode) {
                fieldBox(bindingOf(CAPTCHA), left, cy, width - SMS_W - Dialog::BUTTON_GAP, working);
                int wait = Login::smsCooldown();
                std::string text = wait > 0 ? std::to_string(wait) + " 秒后重发" : std::string("获取验证码");
                float buttonY = cy + (Dialog::FIELD_H - Dialog::BUTTON_H) * 0.5f;
                if (Dialog::button("login#sms", text, left + width - SMS_W, buttonY, SMS_W, false, working || wait > 0,
                                   Login::sending())) {
                    std::string number = Ui::trim(live(PHONE, phone));
                    if (number.empty()) {
                        Login::report("请输入手机号");
                        focusNext = PHONE;
                    } else {
                        Login::sendSms(number);
                        focusNext = CAPTCHA;
                    }
                }
            } else {
                fieldBox(bindingOf(PASSWORD), left, cy, width, working);
            }
            cy += Dialog::FIELD_H + LINK_GAP;
            if (textLink(captchaMode ? "使用密码登录" : "使用验证码登录", left, cy, working)) {
                UiSound::request(UiSound::TICK);
                NewUi::cancelTextEdit();
                captchaMode = !captchaMode;
                Login::clearProblem();
                focusNext = captchaMode ? CAPTCHA : PASSWORD;
            }
            return cy + Dialog::NOTE_H;
        }

        int layout(float x, float y, float w, float h) {
            bool working = Login::busy();
            float left = x + Dialog::PAD;
            float width = w - Dialog::PAD * 2.0f;
            float cx = x + w * 0.5f;
            float cy = y + Dialog::HEADER;
            segments(cx, cy, working);
            cy += Segments::HEIGHT + Dialog::SPACE;
            if (mode == MODE_QR) {
                cy = qrBody(cx, cy);
            } else {
                cy = formBody(left, width, cy, working);
            }
            bool others = false;
            for (const auto& account : Account::savedProfiles()) {
                others = others || account.userId != Account::profile().userId;
            }
            if (others) {
                cy += Dialog::SPACE;
                if (textLink("切换已保存账号", left, cy, working)) {
                    NewUi::openMenu(
                            "menu#savedAccounts",
                            [] {
                                MenuItems items;
                                for (const auto& account : Account::savedProfiles()) {
                                    if (account.userId == Account::profile().userId) continue;
                                    items.push_back(ActionMenuItem::make(account.nickname.empty()
                                                                                 ? std::to_string(account.userId)
                                                                                 : account.nickname,
                                                                         Icon::USER, [id = account.userId] {
                                                                             if (Account::select(id)) Dialog::close();
                                                                         }));
                                }
                                return items;
                            },
                            left, cy + Dialog::NOTE_H, width);
                }
                cy += Dialog::NOTE_H;
            }
            if (!focusNext.empty() && NewUi::textEditing.empty()) {
                std::string next = focusNext;
                focusNext.clear();
                if (mode != MODE_QR) {
                    NewUi::beginTextEdit(bindingOf(next));
                }
            }
            const std::string& problem = Login::problem();
            if (!problem.empty() && !(mode == MODE_QR && Login::qr().stage == Login::QrStage::Failed)) {
                cy += Dialog::SPACE;
                if (mode == MODE_QR) {
                    std::string text = UiFont::fitEnd(problem, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, width);
                    Page::centredText(text, cx, cy, Dialog::NOTE_H, UiTheme::danger(), UiWidgets::TEXT_SMALL);
                } else {
                    Dialog::note(problem, left, cy, width, true);
                }
                cy += Dialog::NOTE_H;
            }
            if (mode == MODE_QR) {
                Dialog::fit(cy, false);
                return -1;
            }
            Dialog::fit(cy);
            return Dialog::footer(x, y, w, h,
                                  {{"login#cancel", "取消"}, {"login#submit", "登录", true, false, working}});
        }

        float heightOf() {
            return Dialog::HEADER + Segments::HEIGHT + Dialog::SPACE + Dialog::NOTE_H + Dialog::SPACE + QR_BOX +
                    NAME_GAP + NAME_H + Dialog::PAD;
        }

        void body(float x, float y, float w, float h) {
            if (Account::signedIn() && (!openedSignedIn || MusicApi::sessionId() != openedSession)) {
                Dialog::close();
                return;
            }
            if (submitRequested) {
                submitRequested = false;
                submit();
            }
            if (Dialog::header(DIALOG, "登录网易云音乐", x, y, w)) {
                return;
            }
            UiRender::scissor(x, y, w, h);
            int pressed = layout(x, y, w, h);
            UiRender::unscissor();
            if (pressed == 0) {
                Dialog::close();
                return;
            }
            if (pressed == 1) {
                submit();
            }
        }
    }

    void open() {
        submitRequested = false;
        openedSession = MusicApi::sessionId();
        openedSignedIn = Account::signedIn();
        Dialog::open(DIALOG, WIDTH, heightOf(), body, [] {
            Login::stopQr();
            Login::clearProblem();
            QrCode::release();
        });
        Login::clearProblem();
        UiState::remove("login#local");
        Login::findLocalAccount();
        if (mode == MODE_QR) {
            Login::startQr();
        } else {
            focusNext = mode == MODE_PHONE ? PHONE : EMAIL;
        }
    }
}
