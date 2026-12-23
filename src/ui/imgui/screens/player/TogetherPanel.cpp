#include "ui/imgui/screens/player/TogetherPanel.h"
#include "app/music/Account.h"
#include "app/music/Together.h"
#include "app/system/Notices.h"
#include "ui/imgui/overlay/UiOverlays.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/widget/InputWidget.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace TogetherPanel {

    namespace {
        constexpr float WIDTH = 320.0f;
        constexpr float PAD = 18.0f;
        constexpr float HEADER_H = 52.0f;
        constexpr float BUTTON_H = 32.0f;
        constexpr float FIELD_H = 32.0f;
        constexpr float FIELD_RADIUS = 8.0f;
        constexpr float LINE_H = 20.0f;
        constexpr float GAP = 14.0f;
        constexpr float AVATAR = 44.0f;
        constexpr float ROW_H = 48.0f;
        constexpr float ROW_AVATAR = 30.0f;
        constexpr float SMALL_BUTTON_H = 26.0f;
        constexpr int VISIBLE_ROWS = 5;
        constexpr float EDGE = 8.0f;
        constexpr double REOPEN_DELAY = 0.4;
        constexpr double DOT_PERIOD = 1.2;
        constexpr float DOT_STAGGER = 0.9f;
        constexpr float DOT_GAP = 6.5f;
        constexpr float DOT_LIFT = 2.6f;
        constexpr float DOT_RADIUS = 2.0f;
        constexpr const char* INPUT = "together#link";

        bool opened = false;
        bool registered = false;
        float anchorX = 0.0f;
        float anchorBottom = 0.0f;
        float rectX = 0.0f;
        float rectY = 0.0f;
        float rectH = 0.0f;
        float listTop = 0.0f;
        float listView = 0.0f;
        float offset = 0.0f;
        float smooth = 0.0f;
        float maxOffset = 0.0f;
        double closedAt = -10.0;
        bool focusedLast = false;

        void paint();

        class Layer final : public Overlay {
        public:
            bool isOpen() override {
                return opened;
            }

            void release() override {
                opened = false;
                closedAt = ImGui::GetTime();
            }

            void draw() override {
                paint();
            }

            bool scroll(double amount) override {
                if (!contains(NewUi::mouseX, NewUi::mouseY)) {
                    return false;
                }
                if (UiOverlays::top() == this) {
                    offset = std::clamp(offset - (float) amount * ROW_H, 0.0f, maxOffset);
                }
                return true;
            }

            bool bounded() override {
                return true;
            }

            bool contains(float x, float y) override {
                return opened && rectH > 0.0f && x >= rectX && x <= rectX + WIDTH && y >= rectY && y <= rectY + rectH;
            }
        };

        Layer layer;

        void avatar(const std::string& url, float x, float y, float size) {
            MusicRows::cover(url, x, y, size, size * 0.5f, Icon::USER);
        }

        void text(const std::string& value, float x, float y, float room, uint32_t color, int family, float size,
                  float h = LINE_H) {
            UiRender::textLine(UiFont::fitEnd(value, family, size, room), x, y, h, color, family, size);
        }

        void centred(const std::string& value, float y, uint32_t color, int family, float size) {
            float room = WIDTH - PAD * 2.0f;
            std::string fitted = UiFont::fitEnd(value, family, size, room);
            float w = UiFont::width(fitted, family, size);
            UiRender::textLine(fitted, rectX + (WIDTH - w) * 0.5f, y, LINE_H, color, family, size);
        }

        float problemHeight() {
            return Together::room().problem.empty() ? 0.0f : LINE_H + 8.0f;
        }

        float idleHeight() {
            return HEADER_H + LINE_H * 2.0f + GAP + BUTTON_H + GAP + 6.0f + LINE_H + 6.0f + FIELD_H + problemHeight() +
                    PAD;
        }

        float waitingHeight() {
            const Together::Friends& list = Together::friends();
            int rows = std::clamp((int) list.items.size(), 1, VISIBLE_ROWS);
            return HEADER_H + AVATAR + GAP + FIELD_H + GAP + LINE_H + 4.0f + rows * ROW_H + GAP + BUTTON_H + PAD;
        }

        float liveHeight() {
            return HEADER_H + AVATAR + 12.0f + LINE_H + 4.0f + LINE_H + GAP + BUTTON_H + PAD;
        }

        float measure() {
            switch (Together::room().stage) {
                case Together::Stage::Waiting: return waitingHeight();
                case Together::Stage::Live: return liveHeight();
                default: return idleHeight();
            }
        }

        void problem(float y) {
            const std::string& message = Together::room().problem;
            if (!message.empty()) {
                text(message, rectX + PAD, y, WIDTH - PAD * 2.0f, UiTheme::danger(), UiFont::MEDIUM,
                     UiWidgets::TEXT_SMALL);
            }
        }

        void idle(float y) {
            const Together::Room& room = Together::room();
            float inner = WIDTH - PAD * 2.0f;
            float x = rectX + PAD;
            text("邀请好友和你同步听歌", x, y, inner, UiTheme::textSecondary(), UiFont::MEDIUM,
                 UiWidgets::TEXT_CONTROL);
            text("播放、暂停、切歌和进度都会同步", x, y + LINE_H, inner, UiTheme::textMuted(), UiFont::MEDIUM,
                 UiWidgets::TEXT_SMALL);
            y += LINE_H * 2.0f + GAP;
            bool starting = room.stage == Together::Stage::Starting;
            bool joining = room.stage == Together::Stage::Joining;
            if (Page::button("together#create", starting ? "正在创建" : "邀请好友一起听", x, y, inner, true,
                             starting || joining, 0, BUTTON_H)) {
                Together::create();
            }
            y += BUTTON_H + GAP + 6.0f;
            text("收到了邀请链接", x, y, inner, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            y += LINE_H + 6.0f;
            std::string label = joining ? "加入中" : "加入";
            float buttonW = std::max(Page::buttonWidth("加入中"), 64.0f);
            float fieldW = inner - buttonW - 8.0f;
            bool focused = UiInput::isFocused(INPUT);
            UiRender::roundRect(x, y, fieldW, FIELD_H, FIELD_RADIUS, UiTheme::surfaceSunken());
            UiRender::outline(x, y, fieldW, FIELD_H, FIELD_RADIUS,
                              focused ? UiTheme::border(UiTheme::outline()) : UiTheme::border(UiTheme::outlineSoft()));
            InputWidget field(INPUT);
            field.area(x + 10.0f, fieldW - 20.0f, UiWidgets::TEXT_CONTROL, 14.0f)
                    .limit(512)
                    .hint("粘贴邀请链接")
                    .bounds(x, y, fieldW, FIELD_H)
                    .block(starting || joining);
            field.paint();
            std::string value = Ui::trim(UiInput::get(INPUT));
            bool ready = !value.empty() && !starting && !joining;
            float saved = UiRender::alphaMul;
            if (!ready) {
                UiRender::alphaMul = saved * 0.45f;
            }
            bool pressed =
                    Page::button("together#join", label, x + fieldW + 8.0f, y, buttonW, false, !ready, 0, FIELD_H);
            UiRender::alphaMul = saved;
            bool entered = focusedLast &&
                    (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false));
            if ((pressed || entered) && ready) {
                Together::join(value);
            }
            focusedLast = UiInput::isFocused(INPUT);
            problem(y + FIELD_H + 8.0f);
        }

        void pending(float x, float ghostX, float y) {
            const float tau = 6.28318531f;
            double time = ImGui::GetTime();
            float saved = UiRender::alphaMul;
            float cx = ghostX + AVATAR * 0.5f;
            float cy = y + AVATAR * 0.5f;
            avatar(Account::profile().avatar, x, y, AVATAR);
            UiRender::roundRect(ghostX, y, AVATAR, AVATAR, AVATAR * 0.5f, UiTheme::surfaceSunken());
            UiRender::outline(ghostX, y, AVATAR, AVATAR, AVATAR * 0.5f, UiTheme::border(UiTheme::outlineSoft()));
            for (int i = 0; i < 3; i++) {
                float phase = (float) (time / DOT_PERIOD) * tau - (float) i * DOT_STAGGER;
                float lift = std::max(0.0f, std::sin(phase));
                UiRender::alphaMul = saved * (0.35f + 0.65f * lift);
                UiRender::circle(cx + (float) (i - 1) * DOT_GAP, cy - DOT_LIFT * lift, DOT_RADIUS,
                                 UiTheme::textSecondary());
            }
            UiRender::alphaMul = saved;
            UiState::keepLive();
        }

        void friendRow(const Together::Friend& item, float y, int index) {
            float x = rectX + PAD;
            float inner = WIDTH - PAD * 2.0f;
            avatar(item.user.avatar, x, y + (ROW_H - ROW_AVATAR) * 0.5f, ROW_AVATAR);
            std::string label = item.invited ? "已邀请" : item.inviting ? "邀请中" : "邀请";
            float buttonW = std::max(Page::buttonWidth("已邀请"), 60.0f);
            float buttonX = x + inner - buttonW;
            float textX = x + ROW_AVATAR + 10.0f;
            float room = std::max(20.0f, buttonX - 10.0f - textX);
            std::string detail = item.online ? std::string("在线") : item.reason;
            if (detail.empty()) {
                text(item.user.nickname, textX, y, room, UiTheme::textPrimary(), UiFont::MEDIUM,
                     UiWidgets::TEXT_CONTROL, ROW_H);
            } else {
                text(item.user.nickname, textX, y + 5.0f, room, UiTheme::textPrimary(), UiFont::MEDIUM,
                     UiWidgets::TEXT_CONTROL);
                text(detail, textX, y + 23.0f, room, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            }
            bool done = item.invited || item.inviting;
            float saved = UiRender::alphaMul;
            if (done) {
                UiRender::alphaMul = saved * 0.5f;
            }
            if (Page::button("together#invite" + std::to_string(index), label, buttonX,
                             y + (ROW_H - SMALL_BUTTON_H) * 0.5f, buttonW, false, done, 0, SMALL_BUTTON_H)) {
                Together::invite(item.user.id);
            }
            UiRender::alphaMul = saved;
        }

        void waiting(float y) {
            float x = rectX + PAD;
            float inner = WIDTH - PAD * 2.0f;
            float ghostX = x + AVATAR - 10.0f;
            pending(x, ghostX, y);
            float textX = ghostX + AVATAR + 12.0f;
            float room = x + inner - textX;
            text("等待好友加入", textX, y + 3.0f, room, UiTheme::textPrimary(), UiFont::MEDIUM,
                 UiWidgets::TEXT_CONTROL);
            text("把链接发给好友，或者在下面邀请", textX, y + 23.0f, room, UiTheme::textMuted(), UiFont::MEDIUM,
                 UiWidgets::TEXT_SMALL);
            y += AVATAR + GAP;
            std::string link = Together::link();
            float buttonW = std::max(Page::buttonWidth("复制链接"), 72.0f);
            float fieldW = inner - buttonW - 8.0f;
            UiRender::roundRect(x, y, fieldW, FIELD_H, FIELD_RADIUS, UiTheme::surfaceSunken());
            text(link, x + 10.0f, y, fieldW - 20.0f, UiTheme::textSecondary(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL,
                 FIELD_H);
            if (Page::button("together#copy", "复制链接", x + fieldW + 8.0f, y, buttonW, false, link.empty(), 0,
                             FIELD_H)) {
                UiInput::setClipboard(link);
                Notices::add(Notices::Kind::Done, "已复制链接", 2000);
            }
            y += FIELD_H + GAP;
            text("互相关注的好友", x, y, inner, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            y += LINE_H + 4.0f;
            const Together::Friends& list = Together::friends();
            int rows = std::clamp((int) list.items.size(), 1, VISIBLE_ROWS);
            listTop = y;
            listView = rows * ROW_H;
            if (list.items.empty()) {
                std::string note = list.loading ? std::string("正在加载")
                        : !list.problem.empty() ? list.problem
                                                : std::string("还没有可以邀请的好友");
                text(note, x, y, inner, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL, ROW_H);
                maxOffset = 0.0f;
            } else {
                maxOffset = std::max(0.0f, (float) list.items.size() * ROW_H - listView);
                offset = std::clamp(offset, 0.0f, maxOffset);
                smooth = UiRender::snapLayout(UiRender::approach(smooth, offset, 18.0f));
                UiRender::scissor(rectX, listTop, WIDTH, listView);
                for (size_t i = 0; i < list.items.size(); i++) {
                    float rowY = listTop + (float) i * ROW_H - smooth;
                    if (rowY + ROW_H < listTop || rowY > listTop + listView) {
                        continue;
                    }
                    friendRow(list.items[i], rowY, (int) i);
                }
                UiRender::unscissor();
            }
            y += listView + GAP;
            if (Page::button("together#cancel", "取消邀请", x, y, inner, false, false, 0, BUTTON_H)) {
                Together::leave();
            }
        }

        void live(float y) {
            const Together::Room& room = Together::room();
            float cx = rectX + WIDTH * 0.5f;
            avatar(Account::profile().avatar, cx - AVATAR + 6.0f, y, AVATAR);
            avatar(room.partner.avatar, cx - 6.0f, y, AVATAR);
            y += AVATAR + 12.0f;
            std::string name = room.partner.nickname.empty() ? std::string("好友") : room.partner.nickname;
            centred("正在和 " + name + " 一起听", y, UiTheme::textPrimary(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            y += LINE_H + 4.0f;
            centred(room.host ? "你邀请的好友已加入" : "已加入好友的一起听", y, UiTheme::textMuted(), UiFont::MEDIUM,
                    UiWidgets::TEXT_SMALL);
            y += LINE_H + GAP;
            if (Page::button("together#end", "结束一起听", rectX + PAD, y, WIDTH - PAD * 2.0f, false, false, 0,
                             BUTTON_H)) {
                Together::leave();
            }
        }

        void paint() {
            float open = UiState::motionFrom("together#open", opened ? 1.0f : 0.0f, 16.0f, 0.0f);
            if (open < 0.002f) {
                rectH = 0.0f;
                return;
            }
            if (opened && Together::room().stage == Together::Stage::Waiting && !Together::friends().loaded &&
                !Together::friends().loading) {
                Together::loadFriends();
            }
            float eased = 1.0f - (float) std::pow(1.0f - open, 3.0);
            MainWindow::Rect panel = MainWindow::panel();
            rectH = measure();
            rectX = std::clamp(anchorX - WIDTH * 0.5f, panel.x + EDGE,
                               std::max(panel.x + EDGE, panel.x + panel.w - WIDTH - EDGE));
            rectY = anchorBottom - rectH + (1.0f - eased) * 8.0f;
            float saved = UiRender::alphaMul;
            UiRender::alphaMul = saved * open;
            UiRender::shadow(rectX, rectY, WIDTH, rectH, Page::CARD_RADIUS, 20.0f, 6.0f, UiRender::color(0, 0, 0, 80));
            Page::card(rectX, rectY, WIDTH, rectH);
            NewUi::markOverlayUnion(rectX, rectY, WIDTH, rectH);
            UiRender::textLine("一起听", rectX + PAD, rectY + 14.0f, 28.0f, UiTheme::textPrimary(), UiFont::BOLD,
                               16.0f);
            float y = rectY + HEADER_H;
            switch (Together::room().stage) {
                case Together::Stage::Waiting: waiting(y); break;
                case Together::Stage::Live: live(y); break;
                default: idle(y); break;
            }
            UiRender::alphaMul = saved;
        }
    }

    void setAnchor(float centerX, float bottom) {
        anchorX = centerX;
        anchorBottom = bottom;
    }

    void toggle() {
        if (opened) {
            close();
            return;
        }
        if (ImGui::GetTime() - closedAt < REOPEN_DELAY) {
            return;
        }
        if (!registered) {
            registered = true;
            UiOverlays::addLayerBefore(&layer, UiOverlays::sub);
        }
        UiOverlays::openOn(nullptr, &layer);
        rectH = 0.0f;
        opened = true;
        offset = 0.0f;
        smooth = 0.0f;
        if (Together::room().stage == Together::Stage::Waiting) {
            Together::loadFriends();
        }
    }

    void close() {
        if (!opened) {
            return;
        }
        UiOverlays::close(&layer);
        opened = false;
        closedAt = ImGui::GetTime();
    }

    bool isOpen() {
        return opened;
    }
}
