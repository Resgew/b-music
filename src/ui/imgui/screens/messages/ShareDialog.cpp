#include "ui/imgui/screens/messages/ShareDialog.h"
#include "app/music/Account.h"
#include "app/system/Notices.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSelection.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/account/LoginDialog.h"
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/shell/Dialog.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/widget/InputWidget.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_set>
#include <vector>

namespace ShareDialog {

    namespace {
        constexpr const char* DIALOG = "share";
        constexpr const char* FIND = "share#find";
        constexpr const char* NOTE = "share#note";
        constexpr float WIDTH = 400.0f;
        constexpr float SUBJECT_COVER = 40.0f;
        constexpr float ROW = 44.0f;
        constexpr float AVATAR = 30.0f;
        constexpr float LIST_H = 264.0f;
        constexpr float MARK = 18.0f;
        constexpr float NOTE_GAP = 4.0f;
        constexpr int FIND_LIMIT = 40;
        constexpr size_t MOST = 20;

        Subject subject;
        std::vector<std::int64_t> picked;
        bool sending = false;
        std::string problem;
        float target = 0.0f;
        float shown = 0.0f;
        int ticket = 0;

        float heightOf() {
            return Dialog::HEADER + SUBJECT_COVER + Dialog::SPACE + Dialog::FIELD_H + Dialog::SPACE + LIST_H +
                    Dialog::SPACE + Dialog::FIELD_H + Dialog::GAP + Dialog::FOOTER;
        }

        bool chosen(std::int64_t user) {
            return std::find(picked.begin(), picked.end(), user) != picked.end();
        }

        void toggle(std::int64_t user) {
            auto found = std::find(picked.begin(), picked.end(), user);
            if (found != picked.end()) {
                picked.erase(found);
            } else if (picked.size() < MOST) {
                picked.push_back(user);
            } else {
                Notices::add(Notices::Kind::Info, "一次最多发送给 20 位好友", 2000);
            }
            problem.clear();
        }

        std::string lower(const std::string& text) {
            std::string out = text;
            std::transform(out.begin(), out.end(), out.begin(),
                           [](char c) { return c >= 'A' && c <= 'Z' ? (char) (c - 'A' + 'a') : c; });
            return out;
        }

        void field(const char* id, const std::string& hint, int limit, int glyph, float x, float y, float w) {
            bool focused = UiInput::isFocused(id);
            bool hovered = NewUi::hit(x, y, w, Dialog::FIELD_H);
            UiRender::roundRect(x, y, w, Dialog::FIELD_H, Dialog::FIELD_RADIUS, UiTheme::surfaceRaised());
            if (focused) {
                UiRender::outline(x, y, w, Dialog::FIELD_H, Dialog::FIELD_RADIUS, UiTheme::accent());
            } else if (hovered) {
                UiRender::outline(x, y, w, Dialog::FIELD_H, Dialog::FIELD_RADIUS,
                                  UiTheme::border(UiTheme::outlineSoft()));
            }
            float textX = x + 12.0f;
            if (glyph != 0) {
                UiWidgets::icon(Ui::glyph(glyph), x + 16.0f, y + Dialog::FIELD_H * 0.5f, UiTheme::textMuted(), 12.0f);
                textX = x + 30.0f;
            }
            InputWidget input(id);
            input.area(textX, std::max(20.0f, x + w - 10.0f - textX), UiWidgets::TEXT_CONTROL, 14.0f)
                    .limit(limit)
                    .hint(hint)
                    .bounds(x, y, w - 6.0f, Dialog::FIELD_H);
            input.block(sending);
            input.paint();
        }

        void subjectRow(float x, float y, float w) {
            int glyph = subject.kind == Share::Kind::Playlist ? Icon::LIST_MUSIC
                    : subject.kind == Share::Kind::Album      ? Icon::ALBUM
                                                              : Icon::MUSIC;
            MusicRows::cover(subject.cover, x, y, SUBJECT_COVER, 6.0f, glyph);
            float textX = x + SUBJECT_COVER + 12.0f;
            float room = std::max(0.0f, x + w - textX);
            const char* kind = subject.kind == Share::Kind::Playlist ? "歌单"
                    : subject.kind == Share::Kind::Album             ? "专辑"
                                                                     : "单曲";
            std::string title = UiFont::fitEnd(subject.name, UiFont::MEDIUM, UiWidgets::TEXT_BODY, room);
            bool twoLines = !subject.detail.empty();
            float titleY = twoLines ? y + 1.0f : y + (SUBJECT_COVER - 20.0f) * 0.5f;
            UiSelection::textLine(title, textX, titleY, 20.0f, UiTheme::textPrimary(), UiFont::MEDIUM,
                               UiWidgets::TEXT_BODY);
            if (twoLines) {
                std::string detail = UiFont::fitEnd(std::string(kind) + "  " + subject.detail, UiFont::MEDIUM,
                                                    UiWidgets::TEXT_SMALL, room);
                UiSelection::textLine(detail, textX, y + 21.0f, 18.0f, UiTheme::textMuted(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_SMALL);
            }
        }

        void mark(bool on, float cx, float cy) {
            if (on) {
                UiRender::roundRect(cx - MARK * 0.5f, cy - MARK * 0.5f, MARK, MARK, MARK * 0.5f, UiTheme::accent());
                UiWidgets::icon(Ui::glyph(Icon::CHECK), cx, cy, 0xFFFFFFFFu, 11.0f);
            } else {
                UiRender::outline(cx - MARK * 0.5f, cy - MARK * 0.5f, MARK, MARK, MARK * 0.5f, UiTheme::textFaint());
            }
        }

        void list(float x, float y, float w) {
            const Share::Contacts& contacts = Share::contacts();
            std::string query = lower(Ui::trim(UiInput::get(FIND)));
            std::vector<const Share::Contact*> rows;
            for (const Share::Contact& contact : contacts.items) {
                if (query.empty() || lower(contact.nickname).find(query) != std::string::npos) {
                    rows.push_back(&contact);
                }
            }
            bool status = contacts.loading || !contacts.problem.empty() || rows.empty();
            float content = (float) rows.size() * ROW + (status ? ROW : 0.0f);
            float limit = std::max(0.0f, content - LIST_H);
            if (NewUi::hit(x, y, w, LIST_H) && NewUi::wheel() != 0.0f) {
                target -= NewUi::wheel() * ROW * 2.0f;
            }
            target = std::clamp(target, 0.0f, limit);
            shown = std::clamp(UiRender::approach(shown, target, 18.0f), 0.0f, limit);
            if (std::fabs(shown - target) > 0.1f) {
                UiState::keepAnimating();
            }
            float offset = UiRender::snapLayout(shown);
            UiRender::scissor(x, y, w, LIST_H);
            bool live = !sending && NewUi::hit(x, y, w, LIST_H);
            float cursor = y - offset;
            for (const Share::Contact* contact : rows) {
                if (cursor + ROW >= y && cursor <= y + LIST_H) {
                    std::string id = "share#row#" + std::to_string(contact->id);
                    bool on = chosen(contact->id);
                    bool hovered = live && NewUi::hit(x, cursor, w, ROW);
                    float lit = UiState::motion(id, hovered ? 1.0f : 0.0f, 20.0f);
                    if (lit > 0.01f) {
                        UiRender::roundRect(x, cursor + 1.0f, w, ROW - 2.0f, 8.0f,
                                            UiTheme::overlay(Ui::round(14 * lit)));
                    }
                    MusicRows::cover(contact->avatar, x + 8.0f, cursor + (ROW - AVATAR) * 0.5f, AVATAR, AVATAR * 0.5f,
                                     Icon::USER);
                    float nameX = x + 8.0f + AVATAR + 10.0f;
                    float room = std::max(0.0f, x + w - 40.0f - nameX);
                    std::string name = UiFont::fitEnd(contact->nickname, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, room);
                    UiRender::textLine(name, nameX, cursor, ROW, UiTheme::textPrimary(), UiFont::MEDIUM,
                                       UiWidgets::TEXT_CONTROL);
                    if (contact->recent) {
                        float nameW = UiFont::width(name, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                        UiRender::textLine("最近联系", nameX + nameW + 8.0f, cursor, ROW, UiTheme::textFaint(),
                                           UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                    }
                    mark(on, x + w - 20.0f, cursor + ROW * 0.5f);
                    if (hovered) {
                        UiCursor::hand();
                        if (NewUi::click(x, cursor, w, ROW)) {
                            UiSound::request(UiSound::TICK);
                            toggle(contact->id);
                        }
                    }
                }
                cursor += ROW;
            }
            if (status && cursor <= y + LIST_H) {
                std::string text = !contacts.problem.empty() ? contacts.problem
                        : contacts.loading                   ? std::string("正在加载")
                        : query.empty()                      ? std::string("还没有关注的人")
                                                             : std::string("没有找到相关好友");
                float tw = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                UiRender::textLine(text, x + (w - tw) * 0.5f, cursor, ROW, UiTheme::textMuted(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_CONTROL);
                if (!contacts.problem.empty() && live && NewUi::click(x, cursor, w, ROW)) {
                    Share::refreshContacts();
                }
            }
            UiRender::unscissor();
            if (contacts.more && !contacts.loading && contacts.problem.empty() && offset + LIST_H > content - ROW * 4) {
                Share::moreContacts();
            }
        }

        void submit() {
            if (sending || picked.empty()) {
                return;
            }
            sending = true;
            problem.clear();
            int serial = ++ticket;
            Share::send(subject.kind, subject.id, picked, Ui::trim(UiInput::get(NOTE)),
                        [serial](bool ok, const std::string& error) {
                            if (serial != ticket) {
                                return;
                            }
                            sending = false;
                            if (!ok) {
                                if (Dialog::isOpen(DIALOG)) {
                                    problem = error;
                                } else {
                                    Notices::add(Notices::Kind::Failed, error, 3000);
                                }
                                return;
                            }
                            Notices::add(Notices::Kind::Done, "已发送", 2000);
                            if (Dialog::isOpen(DIALOG)) {
                                Dialog::close();
                            }
                        });
        }

        void body(float x, float y, float w, float h) {
            if (Dialog::header(DIALOG, "发送给好友", x, y, w)) {
                return;
            }
            float left = x + Dialog::PAD;
            float width = w - Dialog::PAD * 2.0f;
            float cy = y + Dialog::HEADER;
            subjectRow(left, cy, width);
            cy += SUBJECT_COVER + Dialog::SPACE;
            field(FIND, "搜索好友", FIND_LIMIT, Icon::SEARCH, left, cy, width);
            cy += Dialog::FIELD_H + Dialog::SPACE;
            list(left - 8.0f, cy, width + 16.0f);
            cy += LIST_H + Dialog::SPACE;
            field(NOTE, "说点什么", Share::NOTE_LIMIT, 0, left, cy, width);
            cy += Dialog::FIELD_H;
            if (!problem.empty()) {
                cy += NOTE_GAP;
                Dialog::note(problem, left, cy, width, true);
                cy += Dialog::NOTE_H;
            }
            Dialog::fit(cy);
            std::string info =
                    picked.empty() ? std::string("选择要发送的好友") : "已选 " + std::to_string(picked.size()) + " 人";
            float infoRoom = std::max(0.0f,
                                      width - Dialog::buttonWidth("取消") - Dialog::BUTTON_GAP -
                                              Dialog::buttonWidth("发送") - Dialog::SPACE);
            UiRender::textY(UiFont::fitEnd(info, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, infoRoom), left,
                            Dialog::footerTop(y, h), Dialog::BUTTON_H, UiTheme::textMuted(), UiFont::MEDIUM,
                            UiWidgets::TEXT_SMALL);
            int pressed = Dialog::footer(
                    x, y, w, h, {{"share#cancel", "取消"}, {"share#send", "发送", true, picked.empty(), sending}});
            if (pressed == 0) {
                Dialog::close();
                return;
            }
            if (pressed == 1) {
                submit();
            }
        }
    }

    void open(const Subject& item) {
        if (item.id <= 0) {
            return;
        }
        if (!Account::signedIn()) {
            LoginDialog::open();
            return;
        }
        subject = item;
        picked.clear();
        sending = false;
        problem.clear();
        target = 0.0f;
        shown = 0.0f;
        ++ticket;
        UiInput::set(FIND, "");
        UiInput::set(NOTE, "");
        Dialog::open(DIALOG, WIDTH, heightOf(), body, [] {
            ++ticket;
            sending = false;
            if (UiInput::isFocused(FIND) || UiInput::isFocused(NOTE)) {
                UiInput::focused.clear();
            }
        });
    }
}
