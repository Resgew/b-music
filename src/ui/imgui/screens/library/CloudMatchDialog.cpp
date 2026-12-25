#include "ui/imgui/screens/library/CloudMatchDialog.h"
#include "app/music/MusicApi.h"
#include "app/music/MusicSearch.h"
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
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/shell/Dialog.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/widget/InputWidget.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace CloudMatchDialog {

    namespace {
        constexpr const char* DIALOG = "cloud#match";
        constexpr const char* FIND = "cloud#match#find";
        constexpr float WIDTH = 440.0f;
        constexpr float COVER = 40.0f;
        constexpr float ROW = 52.0f;
        constexpr float ROW_COVER = 36.0f;
        constexpr float LIST_H = 312.0f;
        constexpr float MARK = 18.0f;
        constexpr int FIND_LIMIT = 80;
        constexpr int RESULTS = 30;

        Shelf::Stored stored;
        std::vector<MusicSearch::Song> results;
        std::int64_t chosen = 0;
        bool searching = false;
        bool saving = false;
        bool searched = false;
        std::string problem;
        std::string lastQuery;
        float target = 0.0f;
        float shown = 0.0f;
        int ticket = 0;

        float heightOf() {
            return Dialog::HEADER + COVER + Dialog::SPACE + Dialog::FIELD_H + Dialog::SPACE + LIST_H + Dialog::GAP +
                    Dialog::FOOTER;
        }

        void search() {
            std::string query = Ui::trim(UiInput::get(FIND));
            if (query.empty() || searching) {
                return;
            }
            searching = true;
            searched = true;
            problem.clear();
            lastQuery = query;
            int serial = ++ticket;
            MusicApi::request<b_music_base_ncm::MusicSearchResult>(
                    [query](MusicApi::Client& client) {
                        return client.cloud_search(query, b_music_base_ncm::SearchType::Song, RESULTS, 0);
                    },
                    [serial](MusicApi::Result<b_music_base_ncm::MusicSearchResult> result) {
                        if (serial != ticket) {
                            return;
                        }
                        searching = false;
                        results.clear();
                        chosen = 0;
                        target = 0.0f;
                        shown = 0.0f;
                        if (!result) {
                            problem = MusicApi::describe(result.error());
                            return;
                        }
                        for (const b_music_base_ncm::MusicDetail& detail : result->songs) {
                            if (detail.song_id > 0) {
                                results.push_back(MusicSearch::songFrom(detail));
                            }
                        }
                    });
        }

        void current(float x, float y, float w) {
            MusicRows::cover(stored.song.cover, x, y, COVER, 6.0f, Icon::CLOUD);
            float textX = x + COVER + 12.0f;
            float room = std::max(0.0f, x + w - textX);
            std::string name = UiFont::fitEnd(stored.song.name, UiFont::MEDIUM, UiWidgets::TEXT_BODY, room);
            UiSelection::textLine(name, textX, y + 1.0f, 20.0f, UiTheme::textPrimary(), UiFont::MEDIUM,
                               UiWidgets::TEXT_BODY);
            float nameW = UiFont::width(name, UiFont::MEDIUM, UiWidgets::TEXT_BODY);
            MusicRows::truncatedTooltip(stored.song.name, name, textX, y + 1.0f, nameW, 20.0f, saving);
            std::string file = stored.fileName.empty() ? stored.song.artists : stored.fileName;
            UiSelection::textLine(UiFont::fitEnd(file, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, room), textX, y + 21.0f,
                               18.0f, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
        }

        void field(float x, float y, float w) {
            bool focused = UiInput::isFocused(FIND);
            bool hovered = NewUi::hit(x, y, w, Dialog::FIELD_H);
            UiRender::roundRect(x, y, w, Dialog::FIELD_H, Dialog::FIELD_RADIUS, UiTheme::surfaceRaised());
            if (focused) {
                UiRender::outline(x, y, w, Dialog::FIELD_H, Dialog::FIELD_RADIUS, UiTheme::accent());
            } else if (hovered) {
                UiRender::outline(x, y, w, Dialog::FIELD_H, Dialog::FIELD_RADIUS,
                                  UiTheme::border(UiTheme::outlineSoft()));
            }
            UiWidgets::icon(Ui::glyph(Icon::SEARCH), x + 16.0f, y + Dialog::FIELD_H * 0.5f, UiTheme::textMuted(),
                            12.0f);
            InputWidget input(FIND);
            input.area(x + 30.0f, std::max(20.0f, w - 40.0f), UiWidgets::TEXT_CONTROL, 14.0f)
                    .limit(FIND_LIMIT)
                    .hint("搜索要匹配的歌曲")
                    .bounds(x, y, w - 6.0f, Dialog::FIELD_H);
            input.block(saving);
            input.paint();
            if (focused && ImGui::IsKeyPressed(ImGuiKey_Enter, false)) {
                search();
            }
        }

        void list(float x, float y, float w) {
            bool status = searching || !problem.empty() || results.empty();
            float content = (float) results.size() * ROW + (status ? ROW : 0.0f);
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
            bool live = !saving && NewUi::hit(x, y, w, LIST_H);
            float cursor = y - offset;
            for (const MusicSearch::Song& song : results) {
                if (cursor + ROW >= y && cursor <= y + LIST_H) {
                    std::string id = "cloud#match#row#" + std::to_string(song.id);
                    bool on = chosen == song.id;
                    bool hovered = live && NewUi::hit(x, cursor, w, ROW);
                    float lit = UiState::motion(id, on ? 1.0f : (hovered ? 0.6f : 0.0f), 20.0f);
                    if (lit > 0.01f) {
                        UiRender::roundRect(x, cursor + 1.0f, w, ROW - 2.0f, 8.0f,
                                            UiTheme::overlay(Ui::round(16 * lit)));
                    }
                    MusicRows::cover(song.cover, x + 8.0f, cursor + (ROW - ROW_COVER) * 0.5f, ROW_COVER, 6.0f,
                                     Icon::MUSIC);
                    float textX = x + 8.0f + ROW_COVER + 12.0f;
                    std::string time = MusicRows::clock(song.durationMs);
                    float timeW = UiFont::width(time, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                    float room = std::max(0.0f, x + w - 44.0f - timeW - textX);
                    std::string title = UiFont::fitEnd(song.name, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, room);
                    UiRender::textLine(title, textX, cursor + 8.0f, 20.0f, UiTheme::textPrimary(), UiFont::MEDIUM,
                                       UiWidgets::TEXT_CONTROL);
                    float titleW = UiFont::width(title, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                    MusicRows::truncatedTooltip(song.name, title, textX, cursor + 8.0f, titleW, 20.0f, !hovered);
                    std::string detail = song.album.empty() ? song.artists : song.artists + " - " + song.album;
                    UiRender::textLine(UiFont::fitEnd(detail, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, room), textX,
                                       cursor + 27.0f, 18.0f, UiTheme::textMuted(), UiFont::MEDIUM,
                                       UiWidgets::TEXT_SMALL);
                    UiRender::textLine(time, x + w - 36.0f - timeW, cursor, ROW, UiTheme::textFaint(), UiFont::MEDIUM,
                                       UiWidgets::TEXT_SMALL);
                    float cx = x + w - 18.0f;
                    float cy = cursor + ROW * 0.5f;
                    if (on) {
                        UiRender::roundRect(cx - MARK * 0.5f, cy - MARK * 0.5f, MARK, MARK, MARK * 0.5f,
                                            UiTheme::accent());
                        UiWidgets::icon(Ui::glyph(Icon::CHECK), cx, cy, 0xFFFFFFFFu, 11.0f);
                    } else {
                        UiRender::outline(cx - MARK * 0.5f, cy - MARK * 0.5f, MARK, MARK, MARK * 0.5f,
                                          UiTheme::textFaint());
                    }
                    if (hovered) {
                        UiCursor::hand();
                        if (NewUi::click(x, cursor, w, ROW)) {
                            UiSound::request(UiSound::TICK);
                            chosen = on ? 0 : song.id;
                        }
                    }
                }
                cursor += ROW;
            }
            if (status && cursor <= y + LIST_H) {
                std::string text = !problem.empty() ? problem
                        : searching                 ? std::string("正在搜索")
                        : searched                  ? std::string("没有找到相关歌曲")
                                                    : std::string("输入歌名或歌手后按回车搜索");
                float tw = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                UiRender::textLine(text, x + (w - tw) * 0.5f, cursor, ROW, UiTheme::textMuted(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_CONTROL);
            }
            UiRender::unscissor();
        }

        void body(float x, float y, float w, float h) {
            if (Dialog::header(DIALOG, "匹配纠错", x, y, w)) {
                return;
            }
            float left = x + Dialog::PAD;
            float width = w - Dialog::PAD * 2.0f;
            float cy = y + Dialog::HEADER;
            current(left, cy, width);
            cy += COVER + Dialog::SPACE;
            float searchW = Dialog::buttonWidth("搜索");
            field(left, cy, width - searchW - Dialog::BUTTON_GAP);
            if (Dialog::button("cloud#match#search", "搜索", left + width - searchW,
                               cy + (Dialog::FIELD_H - Dialog::BUTTON_H) * 0.5f, searchW, false, saving, searching)) {
                search();
            }
            cy += Dialog::FIELD_H + Dialog::SPACE;
            list(left - 8.0f, cy, width + 16.0f);
            cy += LIST_H;
            Dialog::fit(cy);
            int pressed = Dialog::footer(
                    x, y, w, h,
                    {{"cloud#match#cancel", "取消"}, {"cloud#match#ok", "确认匹配", true, chosen <= 0, saving}});
            if (pressed == 0) {
                Dialog::close();
                return;
            }
            if (pressed == 1) {
                saving = true;
                int serial = ++ticket;
                Shelf::match(stored.cloudId, chosen, [serial](bool ok) {
                    if (serial != ticket) {
                        return;
                    }
                    saving = false;
                    if (ok && Dialog::isOpen(DIALOG)) {
                        Dialog::close();
                    }
                });
            }
        }
    }

    void open(const Shelf::Stored& item) {
        if (item.cloudId <= 0) {
            return;
        }
        stored = item;
        results.clear();
        chosen = 0;
        searching = false;
        saving = false;
        searched = false;
        problem.clear();
        target = 0.0f;
        shown = 0.0f;
        ++ticket;
        std::string query = item.song.name;
        if (!item.song.artists.empty()) {
            query += " " + item.song.artists;
        }
        UiInput::set(FIND, query);
        Dialog::open(DIALOG, WIDTH, heightOf(), body, [] {
            ++ticket;
            searching = false;
            saving = false;
            if (UiInput::isFocused(FIND)) {
                UiInput::focused.clear();
            }
        });
        search();
    }
}
