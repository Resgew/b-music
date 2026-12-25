#include "ui/imgui/screens/search/RecognizeDialog.h"
#include "ui/imgui/screens/music/SongSelection.h"
#include "app/music/MusicSearch.h"
#include "app/music/Recognizer.h"
#include "app/player/Player.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/shell/Covers.h"
#include "ui/imgui/screens/shell/Dialog.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/Segments.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace RecognizeDialog {

    namespace {
        const char* const DIALOG = "recognize";
        constexpr float WIDTH = 360.0f;
        constexpr float STAGE_H = 160.0f;
        constexpr float DISC = 36.0f;
        constexpr float DISC_Y = 62.0f;
        constexpr float WAVE = 26.0f;
        constexpr float STATUS_H = 20.0f;
        constexpr float ROW_H = 56.0f;
        constexpr float THUMB = 40.0f;
        constexpr float THUMB_RADIUS = 6.0f;
        constexpr float TEXT_X = THUMB + 12.0f;

        bool listening() {
            return Recognizer::phase() == Recognizer::Phase::Listening;
        }

        bool showingResults() {
            return Recognizer::phase() == Recognizer::Phase::Found && !Recognizer::matches().empty();
        }

        std::string idleHint() {
            return Recognizer::source() == Recognizer::Source::System ? "识别电脑上正在播放的歌曲"
                                                                      : "识别周围正在播放的歌曲";
        }

        void statusLines(std::string& title, std::string& note) {
            switch (Recognizer::phase()) {
                case Recognizer::Phase::Listening:
                    title = "正在识别";
                    note = "已录制 " + std::to_string((int) Recognizer::seconds()) + " 秒";
                    break;
                case Recognizer::Phase::Missed:
                    title = "没有找到匹配的歌曲";
                    note = idleHint();
                    break;
                case Recognizer::Phase::Silent:
                    title = "没有检测到声音";
                    note = Recognizer::source() == Recognizer::Source::System ? "请确认电脑正在播放声音"
                                                                              : "请确认麦克风可以正常使用";
                    break;
                case Recognizer::Phase::Failed:
                    title = "识别失败";
                    note = Recognizer::problem();
                    break;
                default:
                    title = "听歌识曲";
                    note = idleHint();
                    break;
            }
        }

        void stage(float x, float top, float w) {
            float cx = x + w * 0.5f;
            float cy = top + DISC_Y;
            bool active = listening();
            float on = UiState::motion("recognize#active", active ? 1.0f : 0.0f, 10.0f);
            float level = UiState::motion("recognize#level", std::min(1.0f, Recognizer::level() * 6.0f), 12.0f);
            if (active) {
                UiState::keepAnimating();
                double time = ImGui::GetTime();
                for (int k = 0; k < 2; k++) {
                    float t = (float) std::fmod(time * 0.55 + k * 0.5, 1.0);
                    float radius = DISC + 6.0f + t * (22.0f + level * 14.0f);
                    int alpha = Ui::round(70.0f * (1.0f - t) * on);
                    if (alpha > 0) {
                        UiRender::ring(cx - radius, cy - radius, radius * 2.0f, radius * 2.0f, radius,
                                       UiTheme::accentSoft(alpha), 1.5f);
                    }
                }
            }
            uint32_t idleFill = UiTheme::overlay(14);
            UiRender::circle(cx, cy, DISC, UiRender::mix(idleFill, UiTheme::accentSoft(40), on));
            uint32_t ink = UiRender::mix(UiTheme::textSecondary(), UiTheme::accent(), on);
            UiWidgets::icon(Ui::glyph(Icon::AUDIO_LINES), cx, cy, ink, WAVE);

            std::string title;
            std::string note;
            statusLines(title, note);
            float textTop = cy + DISC + 20.0f;
            Page::centredText(title, cx, textTop, STATUS_H, UiTheme::textPrimary(), UiWidgets::TEXT_CONTROL);
            if (!note.empty()) {
                std::string fitted =
                        UiFont::fitEnd(note, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, w - Dialog::PAD * 2.0f);
                Page::centredText(fitted, cx, textTop + STATUS_H + 2.0f, STATUS_H, UiTheme::textMuted(),
                                  UiWidgets::TEXT_SMALL);
            }
        }

        void thumb(const std::string& url, float x, float y) {
            float k = UiRender::uiScale * UiRender::pixelScale();
            int pixels = std::max(1, (int) std::lround(THUMB * k));
            uint32_t texture = Covers::texture(url, pixels);
            if (UiRender::scaleFactor == 1.0f) {
                x = UiRender::snapLayout(x);
                y = UiRender::snapLayout(y);
            }
            if (texture == 0) {
                UiRender::roundRect(x, y, THUMB, THUMB, THUMB_RADIUS, UiTheme::surfaceRaised());
                UiWidgets::icon(Ui::glyph(Icon::MUSIC), x + THUMB * 0.5f, y + THUMB * 0.5f, UiTheme::textFaint(),
                                12.0f);
                return;
            }
            float shown = (float) pixels / k;
            UiRender::roundTexture(texture, x, y, shown, shown, THUMB_RADIUS, 0.0f, 0u, shown, shown);
        }

        bool songRow(const MusicSearch::Song& song, float x, float y, float w, bool blocked) {
            bool rowBlocked = blocked;
            auto [missing, locked] = MusicRows::copyrightHint(&song);
            if (locked && !blocked && NewUi::hit(x, y, w, ROW_H)) {
                Page::tooltip("无版权", x, y, w, ROW_H);
            }
            blocked = blocked || locked;
            bool hovered = !blocked && NewUi::hit(x, y, w, ROW_H);
            float lit = UiState::motion("recognize#row#" + std::to_string(song.id), hovered ? 1.0f : 0.0f, 20.0f);
            if (lit > 0.001f) {
                UiRender::roundRect(x, y, w, ROW_H, 8.0f, UiTheme::overlay(Ui::round(12 * lit)));
            }
            thumb(song.cover, x + 8.0f, y + (ROW_H - THUMB) * 0.5f);
            float left = x + 8.0f + TEXT_X;
            float room = w - (left - x) - 12.0f;
            auto title = MusicRows::songTitle(song.name, missing, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, room);
            UiRender::textLine(title, left, y + 9.0f, 18.0f, locked ? UiTheme::textFaint() : UiTheme::textPrimary(),
                               UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            float titleW = UiFont::width(title, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            if (!rowBlocked && !song.name.empty() && titleW > 0.0f &&
                title != MusicRows::songTitle(song.name, missing) && NewUi::hit(left, y + 9.0f, titleW, 18.0f)) {
                Page::tooltip(locked ? MusicRows::songTitle(song.name, true) : song.name, left, y + 9.0f, titleW, 18.0f);
            }
            float cursor = left;
            float end = left + room;
            if (!song.artists.empty()) {
                std::string lead = UiFont::fitEnd(song.artists, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, room);
                UiRender::textLine(lead, cursor, y + 29.0f, 16.0f,
                                   UiRender::mix(UiTheme::textMuted(), UiTheme::textSecondary(), 0.35f), UiFont::MEDIUM,
                                   UiWidgets::TEXT_SMALL);
                cursor += UiFont::width(lead + " ", UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            }
            if (!song.album.empty() && song.album != song.name && cursor + 12.0f < end) {
                UiRender::textLine(UiFont::fitEnd(song.album, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, end - cursor),
                                   cursor, y + 29.0f, 16.0f, UiTheme::textMuted(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_SMALL);
            }
            if (!blocked && NewUi::click(x, y, w, ROW_H)) {
                UiSound::request(UiSound::TICK);
                return true;
            }
            return false;
        }

        float contentHeight() {
            float h = Dialog::HEADER;
            if (Recognizer::systemSupported()) {
                h += Segments::HEIGHT + Dialog::SPACE;
            }
            if (showingResults()) {
                h += (float) Recognizer::matches().size() * ROW_H;
                if (SongSelection::active(SongSelection::Surface::Recognition)) {
                    h += SongSelection::SPACE;
                }
            } else {
                h += STAGE_H;
            }
            return h + Dialog::GAP + Dialog::FOOTER;
        }

        void body(float x, float y, float w, float h) {
            if (Dialog::header(DIALOG, "听歌识曲", x, y, w)) {
                return;
            }
            UiRender::scissor(x, y, w, h);
            float left = x + Dialog::PAD;
            float width = w - Dialog::PAD * 2.0f;
            float cy = y + Dialog::HEADER;
            if (Recognizer::systemSupported()) {
                int current = Recognizer::source() == Recognizer::Source::System ? 0 : 1;
                std::vector<Segments::Item> items = {{0, "系统声音", Icon::MONITOR_SPEAKER, 0, std::string()},
                                                     {1, "麦克风", Icon::MIC, 0, std::string()}};
                int next = Segments::draw("recognize#source", current, items, left, cy, false);
                if (next != current) {
                    Recognizer::setSource(next == 0 ? Recognizer::Source::System : Recognizer::Source::Microphone);
                    if (listening()) {
                        Recognizer::start();
                    }
                }
                cy += Segments::HEIGHT + Dialog::SPACE;
            }
            if (showingResults()) {
                const std::vector<Recognizer::Match>& found = Recognizer::matches();
                SongSelection::entry("recognize", x + w - 118, y + 12, false);
                SongSelection::List selection("recognize", found.size(),
                                              [&](size_t i) -> const auto& { return found[i].song; }, 0,
                                              SongSelection::Surface::Recognition);
                for (size_t i = 0; i < found.size(); i++) {
                    bool busy = selection.input(i, left - 8, cy, width + 16, ROW_H, false);
                    if (songRow(found[i].song, left - 8.0f, cy, width + 16.0f, busy)) {
                        Player::playNow(found[i].song);
                        Dialog::close();
                        UiRender::unscissor();
                        return;
                    }
                    selection.mark(i, left + THUMB / 2, cy + ROW_H / 2, THUMB);
                    cy += ROW_H;
                }
                if (selection.active()) {
                    cy += SongSelection::SPACE;
                    SongSelection::toolbar(selection.surface, left, cy, width, false);
                }
            } else {
                stage(x, cy, w);
                cy += STAGE_H;
            }
            UiRender::unscissor();
            Dialog::fit(cy);

            bool active = listening();
            std::string action =
                    active ? "停止" : (Recognizer::phase() == Recognizer::Phase::Idle ? "开始识别" : "重新识别");
            if (Dialog::footer(x, y, w, h, {{"recognize#action", action, !active}}) == 0) {
                if (active) {
                    Recognizer::stop();
                } else {
                    Recognizer::start();
                }
            }
        }
    }

    void open() {
        if (Dialog::isOpen(DIALOG)) {
            return;
        }
        Dialog::open(DIALOG, WIDTH, contentHeight(), body, [] { Recognizer::stop(); });
        Recognizer::start();
    }
}
