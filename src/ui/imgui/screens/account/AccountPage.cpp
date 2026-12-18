#include "ui/imgui/screens/account/AccountPage.h"
#include "app/music/Account.h"
#include "app/music/Checkin.h"
#include "app/music/Users.h"
#include "ui/imgui/overlay/UiOverlays.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/account/BindingsDialog.h"
#include "ui/imgui/screens/account/LoginDialog.h"
#include "ui/imgui/screens/account/ProfileDialog.h"
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/user/UserPage.h"
#include "ui/imgui/theme/ThemeStyle.h"
#include "ui/imgui/value/Bind.h"
#include "ui/imgui/widget/ToggleWidget.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <memory>
#include <string>
#include <vector>

namespace AccountPage {

    namespace {
        constexpr float WIDTH = 300.0f;
        constexpr float HEADER_H = 76.0f;
        constexpr float AVATAR = 48.0f;
        constexpr float STATS_H = 50.0f;
        constexpr float SIGN_H = 46.0f;
        constexpr float ROW_H = 32.0f;
        constexpr float SEPARATOR_H = 9.0f;
        constexpr float ACCOUNT_H = 40.0f;
        constexpr float ACCOUNT_AVATAR = 22.0f;
        constexpr float BADGE_PAD = 5.0f;
        constexpr float SIGN_BUTTON_W = 56.0f;
        constexpr float SIGN_BUTTON_H = 24.0f;
        constexpr int MAX_LEVEL = 10;
        constexpr const char* MEMBER_PATH = "/member";
        constexpr const char* MUSIC_SIGN = "黑胶乐签";

        bool opened = false;
        bool armed = false;
        bool switching = false;
        float offset = 0.0f;
        float maxOffset = 0.0f;
        float anchorRight = 0.0f;
        float anchorTop = 0.0f;
        float rectX = 0.0f;
        float rectY = 0.0f;
        float rectW = 0.0f;
        float rectH = 0.0f;

        void paint();

        class Layer final : public Overlay {
        public:
            bool isOpen() override {
                return opened;
            }

            void release() override {
                opened = false;
                armed = false;
                switching = false;
                offset = 0.0f;
            }

            void draw() override {
                paint();
            }

            bool scroll(double amount) override {
                offset = std::clamp(offset - (float) amount * ROW_H, 0.0f, maxOffset);
                return true;
            }

            bool bounded() override {
                return true;
            }

            bool contains(float x, float y) override {
                return x >= rectX && x <= rectX + rectW && y >= rectY && y <= rectY + rectH;
            }
        };

        Layer layer;
        bool registered = false;

        struct Badge {
            std::string text;
            bool active = false;
        };

        Badge badgeOf(bool compact) {
            const Account::Profile& profile = Account::profile();
            std::string level = profile.vipLevel > 0 ? std::to_string(profile.vipLevel) : std::string();
            switch (profile.membership) {
                case Account::Membership::Svip: return {"SVIP" + level, true};
                case Account::Membership::Vip: return {"VIP" + level, true};
                case Account::Membership::Free:
                case Account::Membership::Package:
                    if (!compact && !level.empty()) {
                        return {"VIP" + level, false};
                    }
                    return {};
                default: return {};
            }
        }

        float badgeSize(bool compact) {
            return compact ? UiWidgets::TEXT_CAPTION : UiWidgets::TEXT_SMALL;
        }

        std::string dateOf(std::int64_t ms) {
            std::time_t seconds = (std::time_t) (ms / 1000);
            std::tm local{};
#if defined(_WIN32)
            if (localtime_s(&local, &seconds) != 0) {
                return std::string();
            }
#else
            if (localtime_r(&seconds, &local) == nullptr) {
                return std::string();
            }
#endif
            char out[16];
            std::snprintf(out, sizeof(out), "%04d-%02d-%02d", local.tm_year + 1900, local.tm_mon + 1, local.tm_mday);
            return out;
        }

        void separator(float x, float y) {
            UiRender::hLine(x + 10.0f, x + WIDTH - 10.0f, y + SEPARATOR_H * 0.5f, UiTheme::divider());
        }

        float textStart(float x) {
            return ThemeStyle::icons() ? x + 38.0f : x + 14.0f;
        }

        void rowLabel(const std::string& text, int glyph, float x, float y, float h, uint32_t tint, uint32_t iconTint) {
            if (ThemeStyle::icons()) {
                UiWidgets::iconBeside(Ui::glyph(glyph), x + 22.0f, text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, y, h,
                                      iconTint, 11.0f);
            }
            UiRender::textY(text, textStart(x), y, h, tint, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
        }

        bool hoverRow(const std::string& id, float x, float y, float h, bool blocked) {
            bool hovered = !blocked && NewUi::hit(x, y, WIDTH, h);
            UiWidgets::menuRowHover(id, x, y, WIDTH, h, hovered);
            return hovered;
        }

        bool action(const std::string& id, const std::string& text, int glyph, bool danger, float x, float y,
                    bool blocked) {
            hoverRow(id, x, y, ROW_H, blocked);
            rowLabel(text, glyph, x, y, ROW_H, danger ? UiTheme::danger() : UiTheme::textPrimary(),
                     danger ? UiTheme::dangerSoft() : UiTheme::textMuted());
            if (!blocked && NewUi::click(x, y, WIDTH, ROW_H)) {
                UiSound::request(danger ? UiSound::RELEASE : UiSound::forLabel(text));
                return true;
            }
            return false;
        }

        std::string levelNote(const Checkin::Status& sign, bool full) {
            if (full) {
                return "已满级";
            }
            return "听歌 " + std::to_string(sign.nowPlay) + "/" + std::to_string(sign.nextPlay) + "，登录 " +
                    std::to_string(sign.nowLogin) + "/" + std::to_string(sign.nextLogin) + " 天";
        }

        void header(const Account::Profile& profile, const Users::Detail& detail, float x, float y, bool blocked) {
            bool hovered = hoverRow("account#header", x, y, HEADER_H, blocked);
            float avatarX = x + 16.0f;
            float avatarY = y + (HEADER_H - AVATAR) * 0.5f;
            MusicRows::cover(profile.avatar, avatarX, avatarY, AVATAR, AVATAR * 0.5f, Icon::USER);
            float textX = avatarX + AVATAR + 12.0f;
            float chevronX = x + WIDTH - 22.0f;
            float right = chevronX - 14.0f;
            std::string name = UiFont::fitEnd(profile.nickname, UiFont::BOLD, UiWidgets::TEXT_TITLE, right - textX);
            UiRender::textLine(name, textX, y + 15.0f, 22.0f, UiTheme::textPrimary(), UiFont::BOLD,
                               UiWidgets::TEXT_TITLE);

            const Checkin::Status& sign = Checkin::status();
            int level = sign.levelLoaded ? sign.level : detail.level;
            float lineCenter = y + 52.0f;
            float cursor = textX;
            if (level > 0) {
                cursor += Page::tag("Lv." + std::to_string(level), cursor, lineCenter - Page::ROW_H * 0.5f,
                                    UiTheme::surfaceRaised(), UiTheme::textSecondary()) +
                        8.0f;
            }
            float barW = right - cursor;
            if (sign.levelLoaded && barW > 24.0f) {
                bool full = sign.levelFull || sign.level >= MAX_LEVEL;
                float shown = UiState::motion("account#levelBar", full ? 1.0f : sign.progress, 10.0f);
                UiRender::roundRect(cursor, lineCenter - 2.0f, barW, 4.0f, 2.0f, UiTheme::surfaceRaised());
                if (shown > 0.001f) {
                    UiRender::roundRect(cursor, lineCenter - 2.0f, std::max(4.0f, barW * std::clamp(shown, 0.0f, 1.0f)),
                                        4.0f, 2.0f, UiTheme::accent());
                }
                if (!blocked && NewUi::hit(textX, lineCenter - 10.0f, right - textX, 20.0f)) {
                    Page::tooltip(levelNote(sign, full), textX, lineCenter - 10.0f, right - textX, 20.0f);
                }
            }
            UiWidgets::icon(Ui::glyph(Icon::CHEVRON_RIGHT), chevronX, y + HEADER_H * 0.5f,
                            hovered ? UiTheme::textSecondary() : UiTheme::textMuted(), 11.0f);
            if (!blocked && NewUi::click(x, y, WIDTH, HEADER_H)) {
                UiSound::request(UiSound::TICK);
                std::int64_t id = profile.userId;
                close();
                MainWindow::showUser(id);
            }
        }

        void stats(const Users::Detail& detail, float x, float y, bool blocked) {
            struct Stat {
                const char* label;
                std::int64_t value;
            };
            const Stat items[] = {{"关注", detail.follows}, {"粉丝", detail.fans}, {"听歌", detail.listened}};
            float column = (WIDTH - 24.0f) / 3.0f;
            int clicked = -1;
            for (int i = 0; i < 3; i++) {
                float left = x + 12.0f + column * (float) i;
                float center = left + column * 0.5f;
                bool hovered = !blocked && NewUi::hit(left, y, column, STATS_H);
                UiWidgets::menuRowHover("account#stat" + std::to_string(i), left - 6.0f, y, column + 12.0f, STATS_H,
                                        hovered);
                std::string number = !detail.loaded ? std::string("-")
                        : items[i].value > 0        ? MusicRows::amount(items[i].value)
                                                    : std::string("0");
                float numberW = UiFont::width(number, UiFont::BOLD, UiWidgets::TEXT_TITLE);
                UiRender::textY(number, center - numberW * 0.5f, y + 5.0f, 22.0f, UiTheme::textPrimary(), UiFont::BOLD,
                                UiWidgets::TEXT_TITLE);
                float labelW = UiFont::width(items[i].label, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                UiRender::textY(items[i].label, center - labelW * 0.5f, y + 27.0f, 16.0f, UiTheme::textMuted(),
                                UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                if (!blocked && NewUi::click(left, y, column, STATS_H)) {
                    clicked = i;
                }
            }
            if (clicked < 0) {
                return;
            }
            UiSound::request(UiSound::TICK);
            std::int64_t id = Account::profile().userId;
            close();
            if (clicked == 2) {
                MainWindow::showRecord(id);
            } else {
                UserPage::show(id, clicked == 0 ? UserPage::Section::Follows : UserPage::Section::Fans);
            }
        }

        struct SignRow {
            std::string id;
            int glyph = 0;
            std::string title;
            std::string note;
            bool ready = false;
            bool done = false;
            bool busy = false;
            std::string doneText;
            std::string actionText;
        };

        bool signRow(const SignRow& row, float x, float y, bool blocked) {
            if (ThemeStyle::icons()) {
                UiWidgets::iconBeside(Ui::glyph(row.glyph), x + 22.0f, row.title, UiFont::MEDIUM,
                                      UiWidgets::TEXT_CONTROL, y + 5.0f, 20.0f, UiTheme::textMuted(), 11.0f);
            }
            float textX = textStart(x);
            float right = x + WIDTH - 14.0f;
            float buttonX = right - SIGN_BUTTON_W;
            UiRender::textY(row.title, textX, y + 5.0f, 20.0f, UiTheme::textPrimary(), UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);
            std::string note =
                    UiFont::fitEnd(row.note, UiFont::MEDIUM, UiWidgets::TEXT_CAPTION, buttonX - 10.0f - textX);
            UiRender::textY(note, textX, y + 24.0f, 16.0f, UiTheme::textMuted(), UiFont::MEDIUM,
                            UiWidgets::TEXT_CAPTION);
            if (!row.ready) {
                return false;
            }
            if (row.done) {
                float doneW = UiFont::width(row.doneText, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                UiRender::textY(row.doneText, right - doneW, y, SIGN_H, UiTheme::textMuted(), UiFont::MEDIUM,
                                UiWidgets::TEXT_SMALL);
                return false;
            }
            float buttonY = y + (SIGN_H - SIGN_BUTTON_H) * 0.5f;
            bool clicked = Page::button(row.id, row.busy ? std::string() : row.actionText, buttonX, buttonY,
                                        SIGN_BUTTON_W, true, blocked || row.busy, 0, SIGN_BUTTON_H);
            if (row.busy) {
                Page::spinner(buttonX + SIGN_BUTTON_W * 0.5f, buttonY + SIGN_BUTTON_H * 0.5f, 6.0f,
                              UiTheme::onAccent());
            }
            return clicked;
        }

        std::string afterPrefix(const std::string& text, const std::string& prefix) {
            if (text.rfind(prefix, 0) != 0) {
                return text;
            }
            std::string rest = text.substr(prefix.size());
            size_t start = rest.find_first_not_of(' ');
            return start == std::string::npos ? std::string() : rest.substr(start);
        }

        float signRows(float x, float y, bool blocked) {
            const Checkin::Status& sign = Checkin::status();
            std::string waiting = sign.fetched ? "暂时无法获取" : "正在获取";

            SignRow yunbei;
            yunbei.id = "account#sign";
            yunbei.glyph = Icon::COINS;
            yunbei.title = "云贝签到";
            yunbei.ready = sign.loaded;
            yunbei.done = sign.signedToday;
            yunbei.busy = Checkin::signing();
            yunbei.doneText = "已签到";
            yunbei.actionText = "签到";
            int next = 0;
            for (const Checkin::Milestone& item : sign.milestones) {
                if (item.day > sign.streak) {
                    next = item.day;
                    break;
                }
            }
            if (!sign.loaded) {
                yunbei.note = waiting;
            } else if (next > 0 && sign.streak > 0) {
                yunbei.note = "已连签 " + std::to_string(sign.streak) + " 天，再签 " +
                        std::to_string(next - sign.streak) + " 天可领奖励";
            } else if (next > 0) {
                yunbei.note = "连签 " + std::to_string(next) + " 天可领奖励";
            } else {
                yunbei.note = "已连签 " + std::to_string(sign.streak) + " 天";
            }
            if (signRow(yunbei, x, y, blocked)) {
                Checkin::sign();
            }
            y += SIGN_H;

            SignRow music;
            music.id = "account#musicSign";
            music.glyph = Icon::ALBUM;
            music.title = MUSIC_SIGN;
            music.ready = sign.musicLoaded;
            music.done = sign.musicSignedToday;
            music.busy = Checkin::musicSigning();
            music.doneText = "已打卡";
            music.actionText = "打卡";
            music.note = sign.musicLoaded ? afterPrefix(sign.musicText, MUSIC_SIGN) : waiting;
            if (music.note.empty()) {
                music.note = "每天打卡领成长值";
            }
            if (signRow(music, x, y, blocked)) {
                Checkin::musicSign();
            }
            y += SIGN_H;

            hoverRow("account#autoSign", x, y, ROW_H, blocked);
            rowLabel("自动签到", Icon::CALENDAR_SYNC, x, y, ROW_H, UiTheme::textPrimary(), UiTheme::textMuted());
            auto flag = std::make_shared<FlagBinding>(
                    "account#autoSign", [] { return Checkin::autoEnabled(); }, [](bool on) { Checkin::setAuto(on); });
            ToggleWidget widget("account#autoSign", flag, true);
            widget.bounds(x + WIDTH - 16.0f - 30.0f, y + (ROW_H - 18.0f) * 0.5f, 30.0f, 18.0f)
                    .hitArea(x, y, WIDTH, ROW_H)
                    .block(blocked);
            widget.paint();
            return y + ROW_H;
        }

        void membership(const Account::Profile& profile, float x, float y, bool blocked) {
            bool hovered = hoverRow("account#member", x, y, ROW_H, blocked);
            if (ThemeStyle::icons()) {
                UiWidgets::icon(Ui::glyph(Icon::CROWN), x + 22.0f, y + ROW_H * 0.5f, UiTheme::textMuted(), 11.0f);
            }
            float cursor = textStart(x);
            if (badgeWidth(false) > 0.0f) {
                badge(cursor, y + ROW_H * 0.5f, false);
                cursor += badgeWidth(false) + 8.0f;
            }
            std::string status;
            switch (profile.membership) {
                case Account::Membership::Svip:
                case Account::Membership::Vip: break;
                case Account::Membership::Package: status = "音乐包"; break;
                case Account::Membership::Free: status = "未开通会员"; break;
                default: status = "正在获取"; break;
            }
            if (profile.membershipExpire > 0) {
                std::string date = dateOf(profile.membershipExpire);
                if (!date.empty()) {
                    status += status.empty() ? date + " 到期" : " " + date + " 到期";
                }
            }
            float chevronX = x + WIDTH - 22.0f;
            const std::string manage = "会员中心";
            float manageW = UiFont::width(manage, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            float manageX = chevronX - 10.0f - manageW;
            uint32_t ink = hovered ? UiTheme::textSecondary() : UiTheme::textMuted();
            UiRender::textY(manage, manageX, y, ROW_H, ink, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            UiWidgets::icon(Ui::glyph(Icon::CHEVRON_RIGHT), chevronX, y + ROW_H * 0.5f, ink, 11.0f);
            if (!status.empty()) {
                std::string text =
                        UiFont::fitEnd(status, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, manageX - 10.0f - cursor);
                UiRender::textY(text, cursor, y, ROW_H, UiTheme::textSecondary(), UiFont::MEDIUM,
                                UiWidgets::TEXT_SMALL);
            }
            if (!blocked && NewUi::click(x, y, WIDTH, ROW_H)) {
                UiSound::request(UiSound::TICK);
                close();
                Account::openWeb(MEMBER_PATH);
            }
        }

        float heightOf() {
            if (switching) {
                return 8.0f + ROW_H * 2.0f + SEPARATOR_H * 2.0f + ACCOUNT_H * (float) Account::savedProfiles().size();
            }
            return 4.0f + HEADER_H + STATS_H + SEPARATOR_H + SIGN_H * 2.0f + ROW_H + SEPARATOR_H + ROW_H + SEPARATOR_H +
                    ROW_H * 4.0f + SEPARATOR_H + ROW_H + 4.0f;
        }

        void accountList(float x, float y, bool blocked) {
            if (action("account#switchBack", "返回账号", Icon::CHEVRON_LEFT, false, x, y, blocked)) {
                switching = false;
                offset = 0.0f;
                return;
            }
            y += ROW_H;
            separator(x, y);
            y += SEPARATOR_H;
            const std::string mark = "当前";
            float markW = UiFont::width(mark, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            float avatarX = x + 22.0f - ACCOUNT_AVATAR * 0.5f;
            float nameX = ThemeStyle::icons() ? textStart(x) : avatarX + ACCOUNT_AVATAR + 10.0f;
            for (const auto& saved : Account::savedProfiles()) {
                std::string id = "account#saved#" + std::to_string(saved.userId);
                bool current = saved.userId == Account::profile().userId;
                hoverRow(id, x, y, ACCOUNT_H, blocked || current);
                MusicRows::cover(saved.avatar, avatarX, y + (ACCOUNT_H - ACCOUNT_AVATAR) * 0.5f, ACCOUNT_AVATAR,
                                 ACCOUNT_AVATAR * 0.5f, Icon::USER);
                std::string name = saved.nickname.empty() ? std::to_string(saved.userId) : saved.nickname;
                float room = x + WIDTH - 16.0f - (current ? markW + 12.0f : 0.0f) - nameX;
                name = UiFont::fitEnd(name, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, room);
                UiRender::textY(name, nameX, y, ACCOUNT_H, UiTheme::textPrimary(), UiFont::MEDIUM,
                                UiWidgets::TEXT_CONTROL);
                if (current) {
                    UiRender::textY(mark, x + WIDTH - 16.0f - markW, y, ACCOUNT_H, UiTheme::textMuted(), UiFont::MEDIUM,
                                    UiWidgets::TEXT_SMALL);
                } else if (!blocked && NewUi::click(x, y, WIDTH, ACCOUNT_H)) {
                    UiSound::request(UiSound::TICK);
                    if (Account::select(saved.userId)) {
                        close();
                    }
                    return;
                }
                y += ACCOUNT_H;
            }
            separator(x, y);
            y += SEPARATOR_H;
            if (action("account#add", "登录其他账号", Icon::LOG_IN, false, x, y, blocked)) {
                close();
                LoginDialog::open();
            }
        }

        void scrollbar(float x, float y, float height) {
            if (maxOffset > 0.5f) {
                offset = NewUi::listScrollbar("account#scroll", x + WIDTH - 8.0f, y + 4.0f,
                                              std::max(1.0f, height - 8.0f), height, maxOffset, offset, offset);
            }
        }

        void paint() {
            float open = UiState::motionFrom("account#open", opened ? 1.0f : 0.0f, 12.0f, 0.0f);
            if (opened && !Account::signedIn()) {
                close();
            }
            const Account::Profile& profile = Account::profile();
            if (open < 0.002f || profile.userId <= 0) {
                return;
            }
            if (opened) {
                Account::refreshMembership();
                Checkin::refresh(false);
            }
            const Users::Detail& detail = Users::get(profile.userId);
            float contentHeight = heightOf();
            float limit = MainWindow::width();
            float px = UiRender::clamp(anchorRight - WIDTH, 6.0f, std::max(6.0f, limit - WIDTH - 6.0f));
            float py = anchorTop + 6.0f;
            float height = std::min(contentHeight, std::max(0.0f, MainWindow::height() - py - 6.0f));
            maxOffset = std::max(0.0f, contentHeight - height);
            offset = std::clamp(offset, 0.0f, maxOffset);
            rectX = px;
            rectY = py;
            rectW = WIDTH;
            rectH = height;

            float eased = 1.0f - (float) std::pow(1.0f - open, 3.0);
            float savedAlpha = UiRender::alphaMul;
            float savedScale = UiRender::scaleFactor;
            float savedPivotX = UiRender::pivotX;
            float savedPivotY = UiRender::pivotY;
            UiRender::alphaMul = savedAlpha * open;
            UiRender::scaleFactor = savedScale * UiRender::lerp(0.965f, 1.0f, eased);
            UiRender::pivotX = (px + WIDTH) * UiRender::uiScale;
            UiRender::pivotY = py * UiRender::uiScale;

            UiWidgets::menuPanel(px, py, WIDTH, height);
            NewUi::markOverlayUnion(px, py, WIDTH, height);
            NewUi::markAbove(px, py, WIDTH, height);
            bool blocked = !opened || !NewUi::hit(px, py, WIDTH, height) ||
                    (maxOffset > 0.5f && NewUi::mouseX >= px + WIDTH - 14.0f);
            UiRender::scissor(px, py, WIDTH, height);
            float y = py + 4.0f - offset;
            if (switching) {
                accountList(px, y, blocked);
                UiRender::unscissor();
                scrollbar(px, py, height);
                UiRender::alphaMul = savedAlpha;
                UiRender::scaleFactor = savedScale;
                UiRender::pivotX = savedPivotX;
                UiRender::pivotY = savedPivotY;
                return;
            }
            header(profile, detail, px, y, blocked);
            y += HEADER_H;
            stats(detail, px, y, blocked);
            y += STATS_H;
            separator(px, y);
            y += SEPARATOR_H;
            y = signRows(px, y, blocked);
            separator(px, y);
            y += SEPARATOR_H;
            membership(profile, px, y, blocked);
            y += ROW_H;
            separator(px, y);
            y += SEPARATOR_H;
            if (action("account#profile", "个人信息设置", Icon::USER_PEN, false, px, y, blocked)) {
                close();
                ProfileDialog::open();
            }
            y += ROW_H;
            if (action("account#bindings", "绑定社交账号", Icon::LINK, false, px, y, blocked)) {
                close();
                BindingsDialog::open();
            }
            y += ROW_H;
            if (action("account#record", "听歌排行", Icon::LIST_ORDERED, false, px, y, blocked)) {
                std::int64_t id = profile.userId;
                close();
                MainWindow::showRecord(id);
            }
            y += ROW_H;
            if (action("account#switch", "切换账号", Icon::USER, false, px, y, blocked)) {
                switching = true;
                offset = 0.0f;
            }
            y += ROW_H;
            separator(px, y);
            y += SEPARATOR_H;
            bool outHover = !blocked && NewUi::hit(px, y, WIDTH, ROW_H);
            if (!outHover) {
                armed = false;
            }
            if (action("account#signOut", armed ? "确认退出登录" : "退出登录", armed ? Icon::WARNING : Icon::LOG_OUT,
                       true, px, y, blocked)) {
                if (!armed) {
                    armed = true;
                } else {
                    close();
                    Account::signOut();
                }
            }

            UiRender::unscissor();
            scrollbar(px, py, height);
            UiRender::alphaMul = savedAlpha;
            UiRender::scaleFactor = savedScale;
            UiRender::pivotX = savedPivotX;
            UiRender::pivotY = savedPivotY;
        }
    }

    float badgeWidth(bool compact) {
        Badge item = badgeOf(compact);
        if (item.text.empty()) {
            return 0.0f;
        }
        return UiFont::width(item.text, UiFont::BOLD, badgeSize(compact)) + BADGE_PAD * 2.0f;
    }

    void badge(float x, float centerY, bool compact) {
        Badge item = badgeOf(compact);
        if (item.text.empty()) {
            return;
        }
        float w = badgeWidth(compact);
        float h = compact ? 15.0f : 18.0f;
        float y = centerY - h * 0.5f;
        uint32_t fill = item.active ? UiRender::color(240, 206, 150) : UiTheme::surfaceRaised();
        uint32_t ink = item.active ? UiRender::color(96, 62, 22) : UiTheme::textMuted();
        UiRender::roundRect(x, y, w, h, compact ? 5.0f : 6.0f, fill);
        UiRender::textY(item.text, x + BADGE_PAD, y, h, ink, UiFont::BOLD, badgeSize(compact));
    }

    void anchor(float right, float top) {
        anchorRight = right;
        anchorTop = top;
    }

    void toggle() {
        if (opened) {
            close();
            return;
        }
        if (!Account::signedIn()) {
            return;
        }
        if (!registered) {
            registered = true;
            UiOverlays::addLayerBefore(&layer, UiOverlays::sub);
        }
        NewUi::closeAllOverlays();
        UiOverlays::openOn(nullptr, &layer);
        UiState::remove("account#open");
        armed = false;
        opened = true;
        Account::refreshMembership();
        Checkin::refresh(false);
    }

    void close() {
        if (!opened) {
            return;
        }
        UiOverlays::close(&layer);
        opened = false;
        armed = false;
    }

    bool isOpen() {
        return opened;
    }
}
