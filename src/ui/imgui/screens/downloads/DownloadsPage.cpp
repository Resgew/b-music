#include "ui/imgui/screens/downloads/DownloadsPage.h"
#include "ui/imgui/screens/music/SongSelection.h"
#include "app/music/Downloads.h"
#include "app/player/Player.h"
#include "ui/imgui/gl/RenderUtil.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSelection.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"

#include "imgui.h"
#include "imgui_internal.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace DownloadsPage {

    namespace {
        using Downloads::State;
        using Downloads::Task;

        constexpr float TITLE_SIZE = 24.0f;
        constexpr float TITLE_H = 36.0f;
        constexpr float TITLE_GAP = 14.0f;
        constexpr float ROW_H = 64.0f;
        constexpr float COVER = 40.0f;
        constexpr float PAD = 14.0f;
        constexpr float BUTTON = 28.0f;
        constexpr float BAR_H = 3.0f;
        constexpr float CHART_H = 132.0f;
        constexpr float CHART_GAP = 14.0f;
        constexpr float STATS_W = 200.0f;
        constexpr size_t CHART_SLOTS = Downloads::HISTORY;

        std::string amount(std::int64_t bytes) {
            char text[32];
            double value = (double) std::max<std::int64_t>(0, bytes);
            if (value >= 1073741824.0) {
                std::snprintf(text, sizeof(text), "%.2f GB", value / 1073741824.0);
            } else if (value >= 1048576.0) {
                std::snprintf(text, sizeof(text), "%.1f MB", value / 1048576.0);
            } else if (value >= 1024.0) {
                std::snprintf(text, sizeof(text), "%.0f KB", value / 1024.0);
            } else {
                std::snprintf(text, sizeof(text), "%.0f B", value);
            }
            return text;
        }

        std::string rate(double bytesPerSecond) {
            return amount((std::int64_t) std::max(0.0, bytesPerSecond)) + "/s";
        }

        std::vector<ImVec2> smooth(const std::vector<ImVec2>& knots, int steps) {
            size_t n = knots.size();
            std::vector<float> secants(n - 1);
            for (size_t i = 0; i + 1 < n; i++) {
                float dx = knots[i + 1].x - knots[i].x;
                secants[i] = dx > 0.0f ? (knots[i + 1].y - knots[i].y) / dx : 0.0f;
            }
            std::vector<float> slopes(n);
            slopes[0] = secants[0];
            slopes[n - 1] = secants[n - 2];
            for (size_t i = 1; i + 1 < n; i++) {
                slopes[i] = secants[i - 1] * secants[i] <= 0.0f ? 0.0f : (secants[i - 1] + secants[i]) * 0.5f;
            }
            for (size_t i = 0; i + 1 < n; i++) {
                if (secants[i] == 0.0f) {
                    slopes[i] = 0.0f;
                    slopes[i + 1] = 0.0f;
                    continue;
                }
                float a = slopes[i] / secants[i];
                float b = slopes[i + 1] / secants[i];
                float length = a * a + b * b;
                if (length > 9.0f) {
                    float scale = 3.0f / std::sqrt(length);
                    slopes[i] = scale * a * secants[i];
                    slopes[i + 1] = scale * b * secants[i];
                }
            }
            std::vector<ImVec2> out;
            out.reserve((n - 1) * (size_t) steps + 1);
            out.push_back(knots[0]);
            for (size_t i = 0; i + 1 < n; i++) {
                float dx = knots[i + 1].x - knots[i].x;
                for (int k = 1; k <= steps; k++) {
                    float t = (float) k / (float) steps;
                    float t2 = t * t;
                    float t3 = t2 * t;
                    float value = (2.0f * t3 - 3.0f * t2 + 1.0f) * knots[i].y + (t3 - 2.0f * t2 + t) * dx * slopes[i] +
                            (3.0f * t2 - 2.0f * t3) * knots[i + 1].y + (t3 - t2) * dx * slopes[i + 1];
                    out.emplace_back(knots[i].x + dx * t, value);
                }
            }
            return out;
        }

        ImU32 tint(uint32_t color, float alpha) {
            uint32_t level = (uint32_t) std::lround(std::clamp(alpha, 0.0f, 1.0f) * 255.0f);
            return RenderUtil::imColor(UiRender::applyAlpha((color & 0x00FFFFFFu) | level << 24));
        }

        void chart(const std::vector<float>& history, float x, float y, float w, float h, uint32_t color) {
            if (w <= 0.0f || h <= 0.0f) {
                return;
            }
            std::vector<float> values = history;
            if (values.empty()) {
                values.push_back(0.0f);
            }
            if (values.size() == 1) {
                values.insert(values.begin(), values.front());
            }
            size_t count = std::min(values.size(), CHART_SLOTS);
            size_t first = values.size() - count;
            float top = 1.0f;
            for (size_t i = first; i < values.size(); i++) {
                top = std::max(top, values[i]);
            }
            top *= 1.15f;
            float unit = UiRender::unit();
            float step = w / (float) (CHART_SLOTS - 1);
            float base = y + h;
            std::vector<ImVec2> knots;
            for (size_t i = first; i < values.size(); i++) {
                float px = std::max(x, x + w - (float) (values.size() - 1 - i) * step);
                float py = base - h * std::clamp(values[i] / top, 0.0f, 1.0f);
                knots.emplace_back(UiRender::transformX(px) * unit, UiRender::transformY(py) * unit);
            }
            std::vector<ImVec2> points = smooth(knots, 4);
            float ceiling = UiRender::transformY(y) * unit;
            float floor = UiRender::transformY(base) * unit;
            for (ImVec2& point : points) {
                point.y = std::clamp(point.y, ceiling, floor);
            }
            float start = UiRender::transformX(x) * unit;
            float fade = std::max(1.0f, (UiRender::transformX(x + w) * unit - start) * 0.5f);
            UiRender::flush();
            ImDrawList* list = UiRender::drawList();
            if (list == nullptr) {
                return;
            }
            ImVec2 uv = ImGui::GetDrawListSharedData()->TexUvWhitePixel;
            size_t n = points.size();
            list->PrimReserve((int) (n - 1) * 6, (int) n * 2);
            ImDrawIdx at = (ImDrawIdx) list->_VtxCurrentIdx;
            for (const ImVec2& point : points) {
                float shown = std::clamp((point.x - start) / fade, 0.0f, 1.0f);
                list->PrimWriteVtx(point, uv, tint(color, 0.32f * shown));
                list->PrimWriteVtx(ImVec2(point.x, floor), uv, tint(color, 0.0f));
            }
            for (size_t i = 0; i + 1 < n; i++) {
                ImDrawIdx a = (ImDrawIdx) (at + i * 2);
                list->PrimWriteIdx(a);
                list->PrimWriteIdx((ImDrawIdx) (a + 2));
                list->PrimWriteIdx((ImDrawIdx) (a + 3));
                list->PrimWriteIdx(a);
                list->PrimWriteIdx((ImDrawIdx) (a + 3));
                list->PrimWriteIdx((ImDrawIdx) (a + 1));
            }
            float half = 0.75f * UiRender::transformW(1.0f) * unit;
            float feather = 1.0f;
            list->PrimReserve((int) (n - 1) * 18, (int) n * 4);
            at = (ImDrawIdx) list->_VtxCurrentIdx;
            for (size_t i = 0; i < n; i++) {
                const ImVec2& before = points[i == 0 ? 0 : i - 1];
                const ImVec2& after = points[std::min(i + 1, n - 1)];
                float dx = after.x - before.x;
                float dy = after.y - before.y;
                float length = std::max(1e-4f, std::sqrt(dx * dx + dy * dy));
                ImVec2 normal(-dy / length, dx / length);
                const ImVec2& point = points[i];
                float shown = std::clamp((point.x - start) / fade, 0.0f, 1.0f);
                ImU32 solid = tint(color, shown);
                ImU32 clear = tint(color, 0.0f);
                float outer = half + feather;
                list->PrimWriteVtx(ImVec2(point.x + normal.x * outer, point.y + normal.y * outer), uv, clear);
                list->PrimWriteVtx(ImVec2(point.x + normal.x * half, point.y + normal.y * half), uv, solid);
                list->PrimWriteVtx(ImVec2(point.x - normal.x * half, point.y - normal.y * half), uv, solid);
                list->PrimWriteVtx(ImVec2(point.x - normal.x * outer, point.y - normal.y * outer), uv, clear);
            }
            for (size_t i = 0; i + 1 < n; i++) {
                ImDrawIdx a = (ImDrawIdx) (at + i * 4);
                ImDrawIdx b = (ImDrawIdx) (a + 4);
                for (int band = 0; band < 3; band++) {
                    list->PrimWriteIdx((ImDrawIdx) (a + band));
                    list->PrimWriteIdx((ImDrawIdx) (b + band));
                    list->PrimWriteIdx((ImDrawIdx) (b + band + 1));
                    list->PrimWriteIdx((ImDrawIdx) (a + band));
                    list->PrimWriteIdx((ImDrawIdx) (b + band + 1));
                    list->PrimWriteIdx((ImDrawIdx) (a + band + 1));
                }
            }
        }

        bool square(const std::string& id, int glyph, const std::string& hint, float x, float y, bool blocked) {
            bool hovered = !blocked && NewUi::hit(x, y, BUTTON, BUTTON);
            float hover = UiState::motion(id + "#hover", hovered ? 1.0f : 0.0f, 20.0f);
            if (hover > 0.001f) {
                UiRender::roundRect(x, y, BUTTON, BUTTON, 8.0f, UiTheme::overlay(Ui::round(20 * hover)));
            }
            UiWidgets::icon(Ui::glyph(glyph), x + BUTTON * 0.5f, y + BUTTON * 0.5f,
                            UiRender::mix(UiTheme::textMuted(), UiTheme::textPrimary(), hover), 12.0f);
            if (hovered) {
                UiCursor::hand();
                Page::tooltip(hint, x, y, BUTTON, BUTTON);
            }
            if (!blocked && NewUi::click(x, y, BUTTON, BUTTON)) {
                UiSound::request(UiSound::TICK);
                return true;
            }
            return false;
        }

        bool busy(const Task& task) {
            return task.state == State::Queued || task.state == State::Resolving || task.state == State::Running ||
                    task.state == State::Tagging;
        }

        std::vector<const Task*> ordered() {
            const std::vector<Task>& all = Downloads::tasks();
            std::vector<const Task*> active;
            std::vector<const Task*> broken;
            std::vector<const Task*> finished;
            for (const Task& task : all) {
                if (busy(task)) {
                    active.push_back(&task);
                } else if (task.state == State::Done) {
                    finished.push_back(&task);
                } else {
                    broken.push_back(&task);
                }
            }
            std::stable_sort(finished.begin(), finished.end(),
                             [](const Task* a, const Task* b) { return a->finished > b->finished; });
            active.insert(active.end(), broken.begin(), broken.end());
            active.insert(active.end(), finished.begin(), finished.end());
            return active;
        }

        void row(const Task& task, const std::vector<MusicSearch::Song>& finished, int finishedIndex, float x, float y,
                 float w, int index, int count, bool blocked) {
            std::string id = "downloads#" + std::to_string(task.id);
            float right = x + w - PAD;
            std::vector<std::pair<int, std::string>> buttons;
            if (busy(task)) {
                buttons.push_back({Icon::CLOSE, "取消"});
            } else if (task.state == State::Done) {
                buttons.push_back({Icon::CLOSE, "从列表移除"});
                buttons.push_back({Icon::FOLDER_OPEN, "在文件夹中显示"});
                buttons.push_back({Icon::PLAY, "播放"});
            } else {
                buttons.push_back({Icon::CLOSE, "从列表移除"});
                buttons.push_back({Icon::RETRY, "重试"});
            }
            bool hovered = !blocked && NewUi::hit(x, y, w, ROW_H);
            float lit = UiState::motion(id + "#row", hovered ? 1.0f : 0.0f, 20.0f);
            if (lit > 0.001f) {
                UiRender::roundRect(x, y, w, ROW_H, Page::CARD_RADIUS, UiTheme::overlay(Ui::round(14 * lit)),
                                    Page::rowCorners(index, count));
            }
            const MusicSearch::Song* playing = Player::current();
            bool active = task.state == State::Done && playing != nullptr &&
                    ((task.song.id > 0 && playing->id == task.song.id) ||
                     (!task.path.empty() && playing->file == task.path));
            if (active) {
                float flash = MusicRows::playingFlash();
                if (flash > 0.001f) {
                    UiRender::roundRect(x, y, w, ROW_H, Page::CARD_RADIUS, UiTheme::accentSoft(Ui::round(44 * flash)),
                                        Page::rowCorners(index, count));
                }
            }
            MusicRows::cover(task.song.cover, x + PAD, y + (ROW_H - COVER) * 0.5f, COVER, 8.0f, Icon::MUSIC);
            float buttonX = right;
            for (size_t i = 0; i < buttons.size(); i++) {
                buttonX -= BUTTON;
                if (square(id + "#b" + std::to_string(i), buttons[i].first, buttons[i].second, buttonX,
                           y + (ROW_H - BUTTON) * 0.5f, blocked)) {
                    if (buttons[i].first == Icon::CLOSE) {
                        if (busy(task)) {
                            Downloads::cancel(task.id);
                        } else {
                            Downloads::remove(task.id);
                        }
                    } else if (buttons[i].first == Icon::PLAY) {
                        Player::play(finished, (size_t) finishedIndex);
                    } else if (buttons[i].first == Icon::FOLDER_OPEN) {
                        Downloads::reveal(task.id);
                    } else {
                        Downloads::retry(task.id);
                    }
                }
                buttonX -= 4.0f;
            }
            float textX = x + PAD + COVER + 12.0f;
            float statusW = std::min(260.0f, std::max(140.0f, w * 0.3f));
            float statusX = buttonX - 16.0f - statusW;
            float room = std::max(40.0f, statusX - 16.0f - textX);
            std::string title = UiFont::fitEnd(task.song.name, UiFont::MEDIUM, UiWidgets::TEXT_BODY, room);
            UiSelection::textLine(title, textX, y + 12.0f, 20.0f,
                                  active ? UiTheme::accentText() : UiTheme::textPrimary(), UiFont::MEDIUM,
                                  UiWidgets::TEXT_BODY);
            float titleW = UiFont::width(title, UiFont::MEDIUM, UiWidgets::TEXT_BODY);
            if (title != task.song.name && titleW > 0.0f && !blocked && NewUi::hit(textX, y + 12.0f, titleW, 20.0f)) {
                Page::tooltip(task.song.name, textX, y + 12.0f, titleW, 20.0f);
            }
            UiSelection::textLine(UiFont::fitEnd(task.song.artists, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, room), textX,
                                  y + 33.0f, 18.0f, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            std::string status;
            std::string detail;
            uint32_t statusInk = UiTheme::textSecondary();
            switch (task.state) {
                case State::Queued: status = "等待下载"; break;
                case State::Resolving: status = "正在获取地址"; break;
                case State::Running:
                    status = task.total > 0 ? amount(task.done) + " / " + amount(task.total) : amount(task.done);
                    detail = rate(task.speed);
                    break;
                case State::Tagging: status = "正在写入歌曲信息"; break;
                case State::Done:
                    status = Player::qualityName((Player::Quality) task.quality);
                    detail = amount(task.total);
                    statusInk = UiTheme::accentText();
                    break;
                case State::Failed:
                    status = task.error.empty() ? std::string("下载失败") : task.error;
                    statusInk = UiTheme::danger();
                    break;
                case State::Cancelled: status = "已取消"; break;
            }
            bool progress = task.state == State::Running || task.state == State::Tagging;
            float lineY = progress ? y + 12.0f : y + (ROW_H - 20.0f) * 0.5f;
            std::string statusText = UiFont::fitEnd(status, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, statusW);
            UiRender::textLine(statusText, statusX, lineY, 20.0f, statusInk, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            if (!detail.empty()) {
                float detailW = UiFont::width(detail, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                float statusTextW = UiFont::width(statusText, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                if (statusTextW + 12.0f + detailW <= statusW) {
                    UiRender::textLine(detail, statusX + statusW - detailW, lineY, 20.0f, UiTheme::textMuted(),
                                       UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                }
            }
            if (progress) {
                float barY = y + 40.0f;
                UiRender::roundRect(statusX, barY, statusW, BAR_H, BAR_H * 0.5f, UiTheme::overlay(26));
                float fraction = task.state == State::Tagging ? 1.0f
                        : task.total > 0 ? std::clamp((float) task.done / (float) task.total, 0.0f, 1.0f)
                                         : 0.0f;
                float shown = UiState::motion(id + "#bar", fraction, 10.0f);
                if (shown > 0.001f) {
                    UiRender::roundRect(statusX, barY, statusW * shown, BAR_H, BAR_H * 0.5f, UiTheme::accent());
                }
            }
        }

        void stat(const std::string& label, const std::string& value, float x, float y) {
            UiRender::textLine(label, x, y, 18.0f, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            UiRender::textLine(value, x, y + 18.0f, 22.0f, UiTheme::textPrimary(), UiFont::MEDIUM, 15.0f);
        }

        void chartCard(const std::vector<const Task*>& items, float x, float y, float w) {
            Page::card(x, y, w, CHART_H);
            int downloading = 0;
            int waiting = 0;
            for (const Task* task : items) {
                if (task->state == State::Queued) {
                    waiting++;
                } else if (busy(*task)) {
                    downloading++;
                }
            }
            float statX = x + 20.0f;
            stat("下载速度", rate(Downloads::speed()), statX, y + 18.0f);
            std::string queue = std::to_string(downloading) + " 首下载中";
            if (waiting > 0) {
                queue += "  " + std::to_string(waiting) + " 首等待中";
            }
            stat("队列", queue, statX, y + 18.0f + 48.0f);
            float chartX = x + STATS_W;
            float chartW = x + w - 16.0f - chartX;
            chart(Downloads::history(), chartX, y + 16.0f, chartW, CHART_H - 32.0f, UiTheme::accent());
        }
    }

    void draw() {
        float left = Page::left();
        float right = Page::right();
        float width = right - left;
        float top = Page::top();
        float bottom = MainWindow::contentBottom() - MainWindow::contentInset();
        std::vector<const Task*> items = ordered();
        bool running = false;
        for (const Task* task : items) {
            running = running || busy(*task);
        }
        if (running || !Downloads::history().empty()) {
            UiState::keepAnimating();
        }
        UiRender::textLine("下载管理", left, top, TITLE_H, UiTheme::textPrimary(), UiFont::BOLD, TITLE_SIZE);
        const std::string open = "打开文件夹";
        float openW = Page::buttonWidth(open, Icon::FOLDER_OPEN);
        float buttonY = top + (TITLE_H - 30.0f) * 0.5f;
        if (Page::button("downloads#open", open, right - openW, buttonY, openW, false, false, Icon::FOLDER_OPEN,
                         30.0f)) {
            Downloads::openFolder();
        }
        bool broken = std::any_of(items.begin(), items.end(), [](const Task* task) {
            return task->state == State::Failed || task->state == State::Cancelled;
        });
        if (std::any_of(items.begin(), items.end(), [](const Task* task) { return task->state == State::Done; })) {
            float gap = broken ? Page::buttonWidth("清除失败的") + 10 : 0;
            SongSelection::entry("downloads", right - openW - gap - 78, buttonY, false, 30);
        }
        if (broken) {
            const std::string clear = "清除失败的";
            float clearW = Page::buttonWidth(clear);
            if (Page::button("downloads#clear", clear, right - openW - 10.0f - clearW, buttonY, clearW, false, false, 0,
                             30.0f)) {
                Downloads::clearFinished();
            }
        }
        float shown = UiState::motion("downloads#chart", running ? 1.0f : 0.0f, 10.0f);
        float reserved = (CHART_H + CHART_GAP + 12.0f) * shown;
        float chartY = bottom - 12.0f - CHART_H + (CHART_H + 12.0f) * (1.0f - shown);
        float listTop = top + TITLE_H + TITLE_GAP;
        float listBottom = bottom - std::max(12.0f, reserved);
        if (shown > 0.01f) {
            float savedAlpha = UiRender::alphaMul;
            UiRender::alphaMul = savedAlpha * shown;
            chartCard(items, left, chartY, width);
            UiRender::alphaMul = savedAlpha;
        }
        std::vector<MusicSearch::Song> finished;
        for (const Task* task : items) {
            if (task->state == State::Done) {
                finished.push_back(task->song);
                finished.back().file = task->path;
            }
        }
        if (items.empty()) {
            float h = std::max(MusicRows::ROW_H, listBottom - listTop);
            const std::string text = "还没有下载的歌曲";
            float textW = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            UiRender::textLine(text, (left + right - textW) * 0.5f, listTop + h * 0.5f - 22.0f, 22.0f,
                               UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            const std::string hint = "下载的歌曲会存到音乐文件夹里的 B Music 目录";
            float hintW = UiFont::width(hint, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            UiRender::textLine(hint, (left + right - hintW) * 0.5f, listTop + h * 0.5f, 20.0f, UiTheme::textFaint(),
                               UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            return;
        }
        float contentH = (float) items.size() * ROW_H + 8.0f;
        int playingRow = -1;
        const MusicSearch::Song* playing = Player::current();
        if (playing != nullptr) {
            for (size_t i = 0; i < items.size(); i++) {
                const Task& task = *items[i];
                if (task.state == State::Done &&
                    ((task.song.id > 0 && playing->id == task.song.id) ||
                     (!task.path.empty() && playing->file == task.path))) {
                    playingRow = (int) i;
                    break;
                }
            }
        }
        float viewH = std::max(0.0f, listBottom - listTop);
        float maxScroll = std::max(0.0f, contentH - viewH);
        bool canLocate = playingRow >= 0 && maxScroll > 1.0f;
        Page::Scroll scroll("downloads#list", listTop, listBottom, contentH, left, width);
        bool blocked = scroll.begin();
        MusicRows::Locate locate =
                MusicRows::prepareLocate("downloads#locate", right, listBottom, canLocate, false, Page::occluded());
        float y = listTop - scroll.offset;
        int count = (int) items.size();
        Page::listCard(left, y, width, ROW_H, count);
        auto start = items.size() - finished.size();
        SongSelection::List selection("downloads", finished.size(),
                                      [&](size_t i) -> const auto& { return finished[i]; },
                                      SongSelection::DOWNLOADS, SongSelection::Surface::Page, true,
                                      [&](size_t i) { return items[start + i]->id; });
        int finishedIndex = 0;
        for (int i = 0; i < count; i++) {
            float rowY = y + (float) i * ROW_H;
            const Task& task = *items[(size_t) i];
            int index = task.state == State::Done ? finishedIndex++ : -1;
            if (rowY + ROW_H < listTop || rowY > listBottom) {
                continue;
            }
            bool busy = blocked || locate.hovered;
            if (index >= 0) {
                busy = selection.input(index, left, rowY, width, ROW_H, busy);
            }
            row(task, finished, index, left, rowY, width, i, count, busy);
            if (index >= 0) {
                selection.mark(index, left + PAD + COVER / 2, rowY + ROW_H / 2, COVER);
            }
        }
        scroll.end();
        if (MusicRows::drawLocate(locate, Page::occluded())) {
            Page::scrollTo("downloads#list", MusicRows::locateTarget(0.0f, playingRow, ROW_H, viewH, maxScroll));
            MusicRows::flashPlaying();
        }
    }
}
