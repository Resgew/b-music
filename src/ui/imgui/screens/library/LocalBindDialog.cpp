#include "ui/imgui/screens/library/LocalBindDialog.h"
#include "app/music/MusicApi.h"
#include "app/player/Player.h"
#include "app/system/Notices.h"
#include "app/system/Platform.h"
#include "app/system/Text.h"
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
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/widget/InputWidget.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace LocalBindDialog {

    namespace {
        constexpr const char* BIND_DIALOG = "local#bind";
        constexpr const char* BIND_FIND = "local#bind#find";
        constexpr const char* TECH_DIALOG = "local#tech";
        constexpr float BIND_W = 440.0f;
        constexpr float TECH_W = 460.0f;
        constexpr float COVER = 40.0f;
        constexpr float ROW = 52.0f;
        constexpr float ROW_COVER = 36.0f;
        constexpr float LIST_H = 312.0f;
        constexpr float TECH_ROW_H = 34.0f;
        constexpr float TECH_LABEL_W = 86.0f;
        constexpr float MARK = 18.0f;
        constexpr int FIND_LIMIT = 80;
        constexpr int RESULTS = 30;

        LocalIndex::IndexedFile targetEntry;
        MusicSearch::Song targetSong;
        std::vector<MusicSearch::Song> results;
        int chosenIndex = -1;
        bool searching = false;
        bool searched = false;
        std::string problem;
        float targetScroll = 0.0f;
        float shownScroll = 0.0f;
        int ticket = 0;

        struct InfoRow {
            std::string label;
            std::string value;
        };

        std::string techFilePath;
        std::vector<InfoRow> techRows;

        std::string upperAscii(std::string text) {
            for (char& c : text) {
                if (c >= 'a' && c <= 'z') {
                    c = (char) (c - ('a' - 'A'));
                }
            }
            return text;
        }

        std::string formatBytes(std::int64_t bytes) {
            if (bytes <= 0) {
                return "未知";
            }
            char text[32];
            double value = (double) bytes;
            if (value >= 1073741824.0) {
                std::snprintf(text, sizeof(text), "%.2f GB", value / 1073741824.0);
            } else if (value >= 1048576.0) {
                std::snprintf(text, sizeof(text), "%.2f MB", value / 1048576.0);
            } else {
                std::snprintf(text, sizeof(text), "%.0f KB", value / 1024.0);
            }
            return text;
        }

        std::string formatSampleRate(int hz) {
            if (hz <= 0) {
                return "未知";
            }
            char text[32];
            if (hz % 1000 == 0) {
                std::snprintf(text, sizeof(text), "%d kHz", hz / 1000);
            } else {
                std::snprintf(text, sizeof(text), "%.1f kHz", (double) hz / 1000.0);
            }
            return text;
        }

        std::string fileNameOf(const std::string& utf8Path) {
            if (utf8Path.empty()) {
                return std::string();
            }
            std::filesystem::path fsPath = Text::toPath(utf8Path);
            std::string name = Text::fromPath(fsPath.filename());
            return name.empty() ? utf8Path : name;
        }

        std::string fileStemOf(const std::string& utf8Path) {
            if (utf8Path.empty()) {
                return std::string();
            }
            std::filesystem::path fsPath = Text::toPath(utf8Path);
            return Text::fromPath(fsPath.stem());
        }

        const char* sourceKindName(LocalDatabase::SourceKind kind) {
            switch (kind) {
                case LocalDatabase::SourceKind::OfficialDb: return "网易云下载";
                case LocalDatabase::SourceKind::Ncm163Key: return "带有网易云歌曲信息的文件";
                case LocalDatabase::SourceKind::OwnDownload: return "B Music 下载";
                case LocalDatabase::SourceKind::PlainLocal: return "本地文件";
            }
            return "未知";
        }

        const char* bindSourceName(LocalDatabase::BindSource source) {
            switch (source) {
                case LocalDatabase::BindSource::OfficialDb: return "按网易云下载记录自动绑定";
                case LocalDatabase::BindSource::Ncm163Key: return "按文件里的歌曲信息自动绑定";
                case LocalDatabase::BindSource::OwnDownload: return "按下载记录自动绑定";
                case LocalDatabase::BindSource::Manual: return "手动绑定";
                case LocalDatabase::BindSource::None: return "未绑定";
            }
            return "未绑定";
        }

        float bindListHeight() {
            float overhead = Dialog::HEADER + COVER + Dialog::SPACE + Dialog::FIELD_H + Dialog::SPACE + Dialog::GAP +
                    Dialog::FOOTER;
            float maxList = std::max(120.0f, MainWindow::height() - 48.0f - overhead);
            return std::min(LIST_H, maxList);
        }

        float bindHeight() {
            return Dialog::HEADER + COVER + Dialog::SPACE + Dialog::FIELD_H + Dialog::SPACE + bindListHeight() +
                    Dialog::GAP + Dialog::FOOTER;
        }

        void search() {
            std::string query = Ui::trim(UiInput::get(BIND_FIND));
            if (query.empty() || searching) {
                return;
            }
            searching = true;
            searched = true;
            results.clear();
            chosenIndex = -1;
            targetScroll = 0.0f;
            shownScroll = 0.0f;
            problem.clear();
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
                        chosenIndex = -1;
                        targetScroll = 0.0f;
                        shownScroll = 0.0f;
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

        void drawCurrent(float x, float y, float w) {
            MusicRows::cover(targetSong.cover, x, y, COVER, 6.0f, Icon::MUSIC);
            float textX = x + COVER + 12.0f;
            float room = std::max(0.0f, x + w - textX);
            std::string title = targetSong.name.empty() ? fileNameOf(targetEntry.file.path) : targetSong.name;
            std::string shown = UiFont::fitEnd(title, UiFont::MEDIUM, UiWidgets::TEXT_BODY, room);
            UiSelection::textLine(shown, textX, y + 1.0f, 20.0f, UiTheme::textPrimary(), UiFont::MEDIUM,
                                  UiWidgets::TEXT_BODY);
            float shownW = UiFont::width(shown, UiFont::MEDIUM, UiWidgets::TEXT_BODY);
            MusicRows::truncatedTooltip(title, shown, textX, y + 1.0f, shownW, 20.0f, false);
            std::string status = targetEntry.bound()
                    ? "当前绑定的歌曲 ID " + std::to_string(targetEntry.songId())
                    : "当前未绑定";
            std::string name = fileNameOf(targetEntry.file.path);
            std::string detail = name.empty() ? status : name + "，" + status;
            UiSelection::textLine(UiFont::fitEnd(detail, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, room), textX, y + 21.0f,
                                  18.0f, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
        }

        void drawSearchField(float x, float y, float w) {
            bool focused = UiInput::isFocused(BIND_FIND);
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
            InputWidget input(BIND_FIND);
            input.area(x + 30.0f, std::max(20.0f, w - 40.0f), UiWidgets::TEXT_CONTROL, 14.0f)
                    .limit(FIND_LIMIT)
                    .hint("搜索要绑定的歌曲")
                    .bounds(x, y, w - 6.0f, Dialog::FIELD_H);
            input.paint();
            if (focused &&
                (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false))) {
                search();
            }
        }

        void drawResults(float x, float y, float w, float listH) {
            bool status = searching || !problem.empty() || results.empty();
            float content = (float) results.size() * ROW + (status ? ROW : 0.0f);
            float limit = std::max(0.0f, content - listH);
            if (NewUi::hit(x, y, w, listH) && NewUi::wheel() != 0.0f) {
                targetScroll -= NewUi::wheel() * ROW * 2.0f;
            }
            targetScroll = std::clamp(targetScroll, 0.0f, limit);
            shownScroll = std::clamp(UiRender::approach(shownScroll, targetScroll, 18.0f), 0.0f, limit);
            if (std::fabs(shownScroll - targetScroll) > 0.1f) {
                UiState::keepAnimating();
            }
            float offset = UiRender::snapLayout(shownScroll);
            UiRender::scissor(x, y, w, listH);
            bool live = NewUi::hit(x, y, w, listH);
            float cursor = y - offset;
            for (int i = 0; i < (int) results.size(); i++) {
                const MusicSearch::Song& song = results[(size_t) i];
                if (cursor + ROW >= y && cursor <= y + listH) {
                    std::string id = "local#bind#row#" + std::to_string(song.id);
                    bool on = chosenIndex == i;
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
                        UiWidgets::icon(Ui::glyph(Icon::CHECK), cx, cy, UiTheme::onAccent(), 11.0f);
                    } else {
                        UiRender::outline(cx - MARK * 0.5f, cy - MARK * 0.5f, MARK, MARK, MARK * 0.5f,
                                          UiTheme::textFaint());
                    }
                    if (hovered) {
                        UiCursor::hand();
                        if (NewUi::click(x, cursor, w, ROW)) {
                            UiSound::request(UiSound::TICK);
                            chosenIndex = on ? -1 : i;
                        }
                    }
                }
                cursor += ROW;
            }
            if (status && cursor <= y + listH) {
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

        void bindBody(float x, float y, float w, float h) {
            if (Dialog::header(BIND_DIALOG, "绑定歌曲", x, y, w)) {
                return;
            }
            float left = x + Dialog::PAD;
            float width = w - Dialog::PAD * 2.0f;
            float cy = y + Dialog::HEADER;
            drawCurrent(left, cy, width);
            cy += COVER + Dialog::SPACE;
            float searchW = Dialog::buttonWidth("搜索");
            drawSearchField(left, cy, width - searchW - Dialog::BUTTON_GAP);
            if (Dialog::button("local#bind#search", "搜索", left + width - searchW,
                               cy + (Dialog::FIELD_H - Dialog::BUTTON_H) * 0.5f, searchW, false, false, searching)) {
                search();
            }
            cy += Dialog::FIELD_H + Dialog::SPACE;
            float listH = bindListHeight();
            drawResults(left - 8.0f, cy, width + 16.0f, listH);
            cy += listH;
            Dialog::fit(cy);
            bool canConfirm = !searching && chosenIndex >= 0 && chosenIndex < (int) results.size();
            int pressed = Dialog::footer(
                    x, y, w, h,
                    {{"local#bind#cancel", "取消"}, {"local#bind#ok", "绑定", true, !canConfirm, false}});
            if (pressed == 0) {
                Dialog::close();
                return;
            }
            if (pressed == 1 && canConfirm) {
                const MusicSearch::Song& selected = results[(size_t) chosenIndex];
                bool ok = LocalIndex::bindManual(targetEntry.file.id, selected);
                if (ok) {
                    Notices::add(Notices::Kind::Done, "已绑定到 " + selected.name, 2500);
                    Dialog::close();
                } else {
                    Notices::add(Notices::Kind::Failed, "绑定失败，请重新扫描后再试", 3000);
                }
            }
        }

        float techHeight() {
            return Dialog::HEADER + (float) techRows.size() * TECH_ROW_H + Dialog::GAP + Dialog::FOOTER;
        }

        void techBody(float x, float y, float w, float h) {
            if (Dialog::header(TECH_DIALOG, "文件信息", x, y, w)) {
                return;
            }
            float left = x + Dialog::PAD;
            float width = w - Dialog::PAD * 2.0f;
            float cy = y + Dialog::HEADER;
            float cardH = (float) techRows.size() * TECH_ROW_H;
            for (size_t i = 0; i < techRows.size(); i++) {
                float ry = cy + (float) i * TECH_ROW_H;
                const InfoRow& row = techRows[i];
                UiRender::textLine(row.label, left, ry, TECH_ROW_H, UiTheme::textMuted(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_SMALL);
                float valX = left + TECH_LABEL_W;
                float valRoom = std::max(40.0f, left + width - valX);
                std::string shown = UiFont::fitEnd(row.value, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, valRoom);
                UiSelection::textLine(shown, valX, ry, TECH_ROW_H, UiTheme::textPrimary(), UiFont::MEDIUM,
                                      UiWidgets::TEXT_SMALL);
                if (shown != row.value && NewUi::hit(valX, ry, valRoom, TECH_ROW_H)) {
                    Page::tooltip(row.value, valX, ry, valRoom, TECH_ROW_H);
                }
            }
            cy += cardH;
            Dialog::fit(cy);
            float footerY = Dialog::footerTop(y, h);
            const std::string copyLabel = "复制路径";
            float copyW = Dialog::buttonWidth(copyLabel, Icon::COPY);
            if (!techFilePath.empty() &&
                Dialog::button("local#tech#copy", copyLabel, left, footerY, copyW, false, false, false, Icon::COPY)) {
                UiInput::setClipboard(techFilePath);
                Notices::add(Notices::Kind::Done, "路径已复制", 1500);
            }
            const std::string revealLabel = "定位文件";
            float revealW = Dialog::buttonWidth(revealLabel, Icon::FOLDER_OPEN);
            if (!techFilePath.empty() &&
                Dialog::button("local#tech#reveal", revealLabel, left + copyW + Dialog::BUTTON_GAP, footerY, revealW,
                               false, false, false, Icon::FOLDER_OPEN)) {
                Platform::reveal(Text::toPath(techFilePath));
            }
            if (Dialog::footer(x, y, w, h, {{"local#tech#close", "关闭", true}}) == 0) {
                Dialog::close();
            }
        }
    }

    void openBind(const LocalIndex::IndexedFile& entry, const MusicSearch::Song& song) {
        if (entry.file.id <= 0) {
            return;
        }
        targetEntry = entry;
        targetSong = song;
        results.clear();
        chosenIndex = -1;
        searching = false;
        searched = false;
        problem.clear();
        targetScroll = 0.0f;
        shownScroll = 0.0f;
        ++ticket;

        std::string query = song.name;
        if (query.empty()) {
            query = entry.file.tagTitle.empty() ? fileStemOf(entry.file.path) : entry.file.tagTitle;
        }
        std::string artist = song.artists.empty() ? entry.file.tagArtists : song.artists;
        if (!artist.empty()) {
            query += " " + artist;
        }
        UiInput::set(BIND_FIND, query);
        Dialog::open(BIND_DIALOG, BIND_W, bindHeight(), bindBody, [] {
            ++ticket;
            searching = false;
            if (UiInput::isFocused(BIND_FIND)) {
                UiInput::focused.clear();
            }
        });
        search();
    }

    void openTechInfo(const std::optional<LocalIndex::IndexedFile>& entry, const MusicSearch::Song& song) {
        techFilePath = entry && !entry->file.path.empty() ? entry->file.path : song.file;
        techRows.clear();
        techRows.push_back({"文件名", fileNameOf(techFilePath)});
        techRows.push_back({"文件路径", techFilePath.empty() ? "未知" : techFilePath});

        if (entry) {
            techRows.push_back({"文件大小", formatBytes(entry->file.fileSize)});
            std::string fmt = !entry->file.format.empty()
                    ? upperAscii(entry->file.format)
                    : (entry->file.ext.size() > 1 ? upperAscii(entry->file.ext.substr(1)) : "未知");
            if (entry->file.isNcm && fmt != "NCM") {
                fmt += " (NCM)";
            }
            techRows.push_back({"音频格式", fmt});
            int qLevel = std::clamp(entry->file.qualityLevel, 0, Player::QUALITY_COUNT - 1);
            techRows.push_back({"音质等级", Player::qualityName((Player::Quality) qLevel)});
            std::string sampleInfo = formatSampleRate(entry->file.sampleRate);
            if (entry->file.bitDepth > 0) {
                sampleInfo += " / " + std::to_string(entry->file.bitDepth) + "-bit";
            }
            techRows.push_back({"采样率 / 位深", sampleInfo});
            std::string rateInfo = entry->file.bitrateKbps > 0
                    ? std::to_string(entry->file.bitrateKbps) + " kbps"
                    : "未知";
            if (entry->file.channels > 0) {
                rateInfo += " / " + std::to_string(entry->file.channels) + " 声道";
            }
            techRows.push_back({"码率 / 声道", rateInfo});
            std::int64_t duration = entry->file.durationMs > 0 ? entry->file.durationMs : song.durationMs;
            techRows.push_back({"时长", duration > 0 ? MusicRows::clock(duration) : "未知"});
            techRows.push_back({"来源", sourceKindName(entry->file.sourceKind)});
            std::string bindText;
            if (entry->bound()) {
                bindText = "已绑定（ID " + std::to_string(entry->songId()) + "，" +
                        bindSourceName(entry->binding->bindSource) + "）";
                if (entry->locked()) {
                    bindText += "，不会自动更换";
                }
                if (entry->preferred()) {
                    bindText += "，首选文件";
                }
            } else if (entry->manuallyUnbound()) {
                bindText = "未绑定（已手动解除）";
            } else {
                bindText = "未绑定";
            }
            techRows.push_back({"绑定的歌曲", bindText});
        } else {
            techRows.push_back({"时长", song.durationMs > 0 ? MusicRows::clock(song.durationMs) : "未知"});
            techRows.push_back({"绑定的歌曲", song.id > 0 ? "ID " + std::to_string(song.id) : "未绑定"});
            techRows.push_back({"本地记录", "还没有保存"});
        }
        Dialog::open(TECH_DIALOG, TECH_W, techHeight(), techBody);
    }
}
