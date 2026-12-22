#include "ui/imgui/screens/music/SongSelection.h"
#include "app/music/Account.h"
#include "app/music/Shelf.h"
#include "app/player/Player.h"
#include "app/system/Notices.h"
#include "ui/imgui/overlay/UiOverlays.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/music/MusicMenus.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/theme/ThemePaintSpec.h"

#include "imgui.h"

#include <algorithm>
#include <map>
#include <unordered_set>

namespace SongSelection {
    namespace {
        struct Item {
            MusicSearch::Song song;
            std::uint64_t resource = 0;
        };

        struct State {
            std::string key;
            Surface surface = Surface::Page;
            int frame = -10;
            size_t count = 0;
            size_t anchor = 0;
            std::int64_t source = 0;
            std::uint64_t revision = 0;
            bool selecting = false;
            bool selectAll = false;
            bool follow = false;
            bool loading = false;
            std::map<size_t, Item> rows;
        };

        thread_local State state;
        thread_local int request = -10;
        thread_local int selectFrame = -10;

        void enter() {
            static bool hinted = false;
            state.selecting = true;
            if (!UiInput::focused.empty()) {
                UiInput::blur();
            }
            if (!hinted) {
                hinted = true;
                Notices::add(Notices::Kind::Info, "单击勾选歌曲，Shift 连选，Ctrl+A 全选，Esc 退出", 2500);
            }
        }

        void choose(const List& list, size_t first, size_t last) {
            for (size_t i = first; i <= last; ++i) {
                auto resource = list.resource ? list.resource(i) : 0;
                state.rows.insert_or_assign(i, Item{list.get(i), resource});
            }
        }

        void run(MusicMenus::Operation op, float x, float y, float width) {
            if (state.rows.empty() || state.loading) {
                return;
            }
            auto data = std::make_shared<MusicMenus::Batch>();
            data->source = state.source;
            data->revision = state.revision;
            data->songs.reserve(state.rows.size());
            std::unordered_set<std::int64_t> seen;
            for (const auto& [index, item] : state.rows) {
                data->songs.push_back(item.song);
                if (item.song.id > 0 && seen.insert(item.song.id).second) {
                    data->ids.push_back(item.song.id);
                }
                if (state.source == QUEUE) {
                    data->slots.push_back(item.resource);
                } else if (state.source == MusicMenus::CLOUD) {
                    data->cloudIds.push_back((std::int64_t) item.resource);
                } else if (state.source == DOWNLOADS) {
                    data->tasks.push_back(item.resource);
                }
            }
            MusicMenus::batch(data, op, x, y, width);
        }
    }

    bool active(Surface surface) {
        return state.selecting && state.surface == surface && state.frame >= ImGui::GetFrameCount() - 1;
    }

    bool modified() {
        return ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeyShift;
    }

    bool loading(bool more, bool failed) {
        if (!active() || state.frame != ImGui::GetFrameCount() || !state.follow) {
            return false;
        }
        if (failed) {
            state.follow = false;
            Notices::add(Notices::Kind::Failed, "未能加载全部歌曲，仅选中已加载的歌曲", 3000);
        }
        state.loading = more && !failed;
        state.follow = state.loading;
        return state.loading;
    }

    bool escape() {
        if (NewUi::menuOwner.starts_with("songs#batch")) {
            NewUi::closeMenu();
            return true;
        }
        if (!active(state.surface) || !NewUi::menuOwner.empty() || !UiInput::focused.empty() ||
            (state.surface == Surface::Page && !UiOverlays::isEmpty())) {
            return false;
        }
        state = {};
        return true;
    }

    void entry(const std::string& id, float x, float y, bool blocked, float h) {
        if (Page::button(id + "#multi", "多选", x, y, 68.0f, false, blocked, Icon::CHECK, h)) {
            request = ImGui::GetFrameCount();
        }
    }

    void toggle(Surface surface) {
        if (active(surface)) {
            state = {};
        } else {
            request = ImGui::GetFrameCount();
        }
    }

    void queueEntry(float right, float y, float h, bool blocked) {
        bool selecting = active(Surface::Queue);
        const char* label = selecting ? "取消" : "多选";
        float size = UiWidgets::TEXT_SMALL;
        float width = UiFont::width(label, UiFont::MEDIUM, size);
        float x = right - width;
        bool hovered = !blocked && NewUi::hit(x - 6, y, width + 12, h);
        auto ink = UiTheme::textMuted();
        UiRender::textLine(label, x, y, h, hovered ? UiTheme::textPrimary() : ink, UiFont::MEDIUM, size,
                           16.0f);
        if (hovered) {
            UiCursor::hand();
            if (NewUi::click(x - 6, y, width + 12, h)) {
                UiSound::request(UiSound::TICK);
                toggle(Surface::Queue);
            }
        }
    }

    List::List(std::string name, const std::vector<MusicSearch::Song>& songs, std::int64_t source)
        : List(std::move(name), songs.size(), [&songs](size_t i) -> const auto& { return songs[i]; }, source) {}

    List::List(std::string name, size_t size, Getter getter, std::int64_t from, Surface view, bool enabled,
               Resource identity)
        : key(std::move(name)), count(size), get(std::move(getter)), source(from), surface(view),
          resource(std::move(identity)) {
        int frame = ImGui::GetFrameCount();
        if (state.frame < frame - 1) {
            state = {};
        }
        if (!count) {
            if (state.key == key) {
                state = {};
            }
            return;
        }
        if (state.key == key) {
            if (count < state.count || (source == QUEUE && state.revision != Player::queueRevision())) {
                state = {};
            } else {
                state.frame = frame;
                if (state.loading && count > state.count) {
                    choose(*this, state.count, count - 1);
                }
                state.count = count;
                if (state.selectAll) {
                    state.follow = true;
                    state.selectAll = false;
                    choose(*this, 0, count - 1);
                }
            }
        }
        bool keyboard = enabled && UiInput::focused.empty() && NewUi::menuOwner.empty() &&
                !NewUi::capturingShortcut() && (view != Surface::Page || UiOverlays::isEmpty());
        bool otherSection = key.starts_with("home#") && state.key.starts_with("home#") &&
                SongSelection::active(view) && state.key != key;
        bool all = keyboard && !otherSection && ImGui::GetIO().KeyCtrl && !ImGui::GetIO().KeyAlt &&
                ImGui::IsKeyPressed(ImGuiKey_A, false) && selectFrame != frame;
        if (request == frame || all) {
            request = -10;
            bind();
            enter();
            if (all) {
                state.follow = true;
                selectFrame = frame;
                choose(*this, 0, count - 1);
            }
        }
    }

    void List::bind() const {
        if (state.key != key) {
            state = {};
        }
        state.key = key;
        state.frame = ImGui::GetFrameCount();
        state.surface = surface;
        state.count = count;
        state.source = source;
        state.revision = source == QUEUE ? Player::queueRevision() : 0;
    }

    bool List::active() const {
        return state.key == key && SongSelection::active(surface);
    }

    bool List::input(size_t i, float x, float y, float w, float h, bool blocked) const {
        if (i >= count) {
            return blocked;
        }
        bool hover = !blocked && NewUi::hit(x, y, w, h);
        if (hover && NewUi::pendingClick && !modified() && !active()) {
            bind();
            state.anchor = i;
        }
        if (hover && (modified() || active()) && NewUi::press(x, y, w, h)) {
            bind();
            enter();
            state.follow = false;
            state.loading = false;
            if (ImGui::GetIO().KeyShift) {
                if (!ImGui::GetIO().KeyCtrl) {
                    state.rows.clear();
                }
                choose(*this, std::min(i, state.anchor), std::max(i, state.anchor));
            } else {
                state.anchor = i;
                if (!state.rows.erase(i)) {
                    choose(*this, i, i);
                }
            }
        }
        if (!active()) {
            return blocked || (hover && modified());
        }
        auto found = state.rows.find(i);
        if (found != state.rows.end()) {
            const auto& song = get(i);
            if (found->second.song.id != song.id || found->second.song.file != song.file ||
                (resource && found->second.resource != resource(i))) {
                state = {};
                return true;
            }
        }
        if (hover && NewUi::rightClick) {
            NewUi::rightClick = false;
            if (state.loading) {
                return true;
            }
            if (!state.rows.contains(i)) {
                state.rows.clear();
                choose(*this, i, i);
                state.anchor = i;
            }
            run(MusicMenus::Operation::Context, NewUi::mouseX, NewUi::mouseY, w);
        }
        float lit =
                UiState::motion("select#" + key + "#" + std::to_string(i), state.rows.contains(i) ? 1.f : 0.f, 30.f);
        if (lit > 0.001f || hover) {
            UiRender::roundRect(x, y, w, h, 8.f, UiTheme::accentSoft(Ui::round(48 * lit + (hover ? 14 : 0))));
        }
        return true;
    }

    void List::mark(size_t i, float cx, float cy, float size) const {
        if (!active() || !state.rows.contains(i)) {
            return;
        }
        if (size > 0) {
            UiRender::roundRect(cx - size / 2, cy - size / 2, size, size, 8, UiRender::color(0, 0, 0, 115));
        }
        UiRender::circle(cx, cy, 10, UiTheme::accent());
        UiWidgets::icon(Ui::glyph(Icon::CHECK), cx, cy, UiTheme::onAccent(), 11);
    }

    void toolbar(Surface surface, float x, float bottom, float width, bool blocked) {
        using Op = MusicMenus::Operation;
        bool visible = active(surface) && state.frame == ImGui::GetFrameCount();
        std::string id = "multi#" + std::to_string((int) surface);
        float shown = UiState::motionFrom(id, visible ? 1.f : 0.f, visible ? 19.f : 25.f, 0.f);
        if (shown < 0.005f || width < 180) {
            return;
        }
        blocked = blocked || !visible;
        float saved = UiRender::alphaMul;
        UiRender::alphaMul *= shown;
        float y = bottom - 56 + 8 * (1 - shown);
        UiRender::shadow(x, y, width, 48, 12, 14, 4, UiRender::color(0, 0, 0, UiTheme::isLight() ? 42 : 90));
        UiWidgets::overlayPanel(x, y, width, 48, 12, UiTheme::menu(), 0xF, ThemePaintSpec::MENU);
        size_t n = visible ? state.rows.size() : 0;
        bool all = n && n == state.count && !state.loading;
        UiRender::outline(x + 12, y + 16, 16, 16, 4, n ? UiTheme::accent() : UiTheme::textMuted());
        if (n) {
            UiRender::roundRect(x + 12, y + 16, 16, 16, 4, UiTheme::accent());
            UiWidgets::icon(Ui::glyph(all ? Icon::CHECK : Icon::MINUS), x + 20, y + 24, UiTheme::onAccent(), 11);
        }
        std::string label = width < 290 ? std::to_string(n) : "已选 " + std::to_string(n) + " 首";
        if (visible && state.loading) {
            label = "加载中 " + std::to_string(n);
        }
        UiRender::textLine(label, x + 36, y, 48, UiTheme::textPrimary(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
        if (!blocked && NewUi::click(x + 4, y + 6, width < 290 ? 52.f : 106.f, 36)) {
            if (all || state.loading) {
                state.follow = false;
                state.loading = false;
                state.rows.clear();
            } else {
                state.selectAll = true;
            }
        }
        float right = x + width - 8;
        auto button = [&](std::string name, int glyph, float w, Op op) {
            right -= w;
            bool disabled = !n || state.loading || (op == Op::Next && Player::temporary());
            if (disabled) {
                UiRender::alphaMul *= 0.45f;
            }
            if (Page::button(id + "#" + std::to_string((int) op), name, right, y + 8, w, op == Op::Play, blocked || disabled, glyph, 32)) {
                run(op, right + w, y - 4, width);
            }
            UiRender::alphaMul = saved * shown;
            right -= 6;
        };
        if (Page::button(id + "#exit", "", right - 30, y + 8, 30, false, blocked, Icon::CLOSE, 32)) {
            state = {};
        }
        right -= 36;
        button("", Icon::ELLIPSIS, 34, Op::More);
        bool online = visible && (n == 0 || std::any_of(state.rows.begin(), state.rows.end(),
                                                       [](const auto& row) { return row.second.song.id > 0; }));
        if (width >= 760 && online && state.source != MusicMenus::LOCAL && state.source != DOWNLOADS) {
            button("下载", Icon::DOWNLOAD, 82, Op::Download);
        }
        if (width >= 470 && online && Account::signedIn()) {
            button("收藏到歌单", Icon::FOLDER_PLUS, 120, Op::Collect);
        }
        if (width >= 760) {
            button("下一首播放", Icon::LIST_MUSIC, 120, Op::Next);
        }
        button(width < 290 ? "" : "播放", Icon::PLAY, width < 290 ? 34.f : 82.f, Op::Play);
        UiRender::alphaMul = saved;
    }
}
