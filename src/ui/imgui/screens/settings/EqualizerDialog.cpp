#include "ui/imgui/screens/settings/EqualizerDialog.h"
#include "app/player/AudioOutput.h"
#include "app/player/EqPresets.h"
#include "app/system/Notices.h"
#include "ui/imgui/overlay/UiOverlays.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/shell/Dialog.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/Segments.h"
#include "ui/imgui/value/Bind.h"
#include "ui/imgui/widget/SelectWidget.h"
#include "ui/imgui/widget/TextFieldWidget.h"
#include "ui/imgui/widget/ToggleWidget.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <functional>
#include <vector>

namespace EqualizerDialog {
    namespace {
        using EqPresets::library;
        constexpr auto NAME = "eq#name";
        constexpr float WIDTH = 460.0f;
        constexpr float HEIGHT = 324.0f;
        constexpr float MIN_HEIGHT = 284.0f;
        constexpr float PLOT_H = 130.0f;
        constexpr float PLOT_Y = 102.0f;
        constexpr float CONTROLS_Y = 66.0f;
        constexpr float CONTROLS_GAP = 12.0f;
        constexpr float SELECT_H = 23.0f;
        constexpr float ACTION_W = 84.0f;
        constexpr float RESET_W = 64.0f;
        constexpr float AXIS_W = 26.0f;
        constexpr float PREAMP_W = 32.0f;
        constexpr float PREAMP_GAP = 10.0f;
        constexpr float TEXT_H = 20.0f;
        constexpr float TRACK_W = 4.0f;
        constexpr float BUBBLE_H = 21.0f;
        constexpr float BUBBLE_GAP = 7.0f;
        constexpr float RANGE = 12.0f;
        std::string name;
        int dragging = -1;
        bool deleting = false;

        void persist() {
            if (!EqPresets::save()) Notices::add(Notices::Kind::Failed, "均衡器设置保存失败", 3000);
        }

        void apply(bool save = true) {
            deleting = false;
            AudioOutput::setEqualizer(library().current);
            if (save) persist();
        }

        void choose(const std::string& value) {
            if (!library().select(value)) return;
            name = library().saved.contains(value) ? value : "";
            if (NewUi::textEditing == NAME) UiInput::set(NewUi::INPUT_TEXT, name);
            apply();
        }

        std::string frequencyLabel(double hz) {
            return hz >= 1000 ? std::format("{:g}k", hz / 1000) : std::format("{:g}", hz);
        }

        std::string gainLabel(float db) {
            return db == 0.0f ? std::string("0") : std::format("{:+g}", db);
        }

        void bubble(const std::string& text, float cx, float y, float left, float right, float alpha) {
            float textW = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_PILL);
            float w = textW + 16.0f;
            float x = std::clamp(cx - w * 0.5f, left, std::max(left, right - w));
            float saved = UiRender::alphaMul;
            UiRender::alphaMul = saved * alpha;
            UiRender::shadow(x, y, w, BUBBLE_H, 6.0f, 7.0f, 2.0f, UiTheme::shadow());
            UiRender::roundRect(x, y, w, BUBBLE_H, 6.0f, UiTheme::outline());
            UiRender::textY(text, x + 8.0f, y, BUBBLE_H, UiTheme::textPrimary(), UiFont::MEDIUM, UiWidgets::TEXT_PILL);
            UiRender::alphaMul = saved;
        }

        void column(int index, float cx, float hitW, float top, float plotH, const std::string& label, bool labelled,
                    std::vector<std::function<void()>>& bubbles, float left, float right) {
            auto& lib = library();
            auto& s = lib.current;
            float& db = index ? s.gain[index - 1] : s.preamp;
            float mid = top + plotH * 0.5f;
            float unit = plotH * 0.5f / RANGE;
            if (dragging < 0 && NewUi::press(cx - hitW * 0.5f, top - 8.0f, hitW, plotH + 16.0f)) dragging = index;
            bool active = dragging == index;
            if (active) {
                float value = std::round(std::clamp((mid - NewUi::mouseY) / unit, -RANGE, RANGE) * 2.0f) / 2.0f;
                if (db != value) {
                    db = value;
                    s.enabled = true;
                    lib.selected.clear();
                    apply(false);
                }
                if (!NewUi::mouseDown) {
                    dragging = -1;
                    persist();
                }
            }
            std::string id = "eq#gain" + std::to_string(s.bands) + "#" + std::to_string(index);
            bool hovered = dragging < 0 && NewUi::hit(cx - hitW * 0.5f, top - 8.0f, hitW, plotH + 16.0f);
            if (hovered || active) UiCursor::hand();
            float shown = UiState::motionFrom(id, db, active ? 30.0f : 14.0f, db);
            float lit = UiState::motion(id + "#lit", hovered || active ? 1.0f : 0.0f, 20.0f);
            float pos = mid - shown * unit;
            float filled = top + plotH - pos;
            UiRender::roundRect(cx - TRACK_W * 0.5f, top, TRACK_W, plotH, TRACK_W * 0.5f,
                                UiRender::mix(UiTheme::outline(), UiTheme::outlineSoft(), lit));
            if (filled > 0.1f) {
                filled = std::max(TRACK_W, filled);
                UiRender::roundRect(cx - TRACK_W * 0.5f, top + plotH - filled, TRACK_W, filled, TRACK_W * 0.5f,
                                    !s.enabled            ? UiTheme::textFaint()
                                    : NewUi::overlayGlass ? UiTheme::textPrimary()
                                                          : UiTheme::accent());
            }
            if (labelled) {
                Page::centredText(label, cx, top + plotH + 8.0f, TEXT_H, UiTheme::textMuted(), UiWidgets::TEXT_SMALL);
            }
            if (lit > 0.01f) {
                float y = pos - BUBBLE_H - BUBBLE_GAP;
                std::string text = label + "  " + gainLabel(db);
                bubbles.push_back([=] { bubble(text, cx, y, left, right, lit); });
            }
        }

        void plot(float left, float right, float top, float plotH) {
            int bands = library().current.bands;
            float preampX = left + AXIS_W;
            float bandsX = preampX + PREAMP_W + PREAMP_GAP;
            for (int i = -1; i <= 1; ++i) {
                float line = std::round(top + (float) (i + 1) * plotH * 0.5f);
                UiRender::textY(gainLabel(-RANGE * (float) i), left, line - TEXT_H * 0.5f, TEXT_H,
                                UiTheme::textFaint(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            }
            float zero = std::round(top + plotH * 0.5f);
            UiRender::hLine(preampX, preampX + PREAMP_W, zero, UiTheme::outlineSoft());
            UiRender::hLine(bandsX, right, zero, UiTheme::outlineSoft());
            std::vector<std::function<void()>> bubbles;
            column(0, preampX + PREAMP_W * 0.5f, PREAMP_W, top, plotH, "整体", true, bubbles, left, right);
            float step = (right - bandsX) / (float) bands;
            for (int i = 0; i < bands; ++i) {
                column(i + 1, bandsX + ((float) i + 0.5f) * step, step, top, plotH,
                       frequencyLabel(Equalizer::frequency(bands, i)), bands <= 10 || i % 2 == 0, bubbles, left,
                       right);
            }
            for (const auto& draw : bubbles) draw();
        }

        struct EqLayer final : Overlay {
            bool opened = false;
            float right = 0, bottom = 0;

            bool isOpen() override { return opened; }
            void draw() override;
            void release() override {
                if (!opened) return;
                opened = false;
                if (NewUi::textEditing == NAME) NewUi::cancelTextEdit();
                if (dragging >= 0) persist();
                dragging = -1;
            }
        } layer;

        void header(float x, float y) {
            const std::string title = "均衡器";
            float left = x + Dialog::PAD;
            UiRender::textLine(title, left, y + 15.0f, 24.0f, UiTheme::textPrimary(), UiFont::BOLD, 15.0f);
            auto power = std::make_shared<FlagBinding>("eq#power", [] { return library().current.enabled; },
                    [](bool on) {
                        library().current.enabled = on;
                        apply();
                    });
            ToggleWidget toggle("eq#power", power, false);
            toggle.bounds(left + UiFont::width(title, UiFont::BOLD, 15.0f) + 12.0f, y + 18.0f, 29.0f, 18.0f);
            toggle.paint();
        }

        void controls(float left, float right, float cy) {
            auto& lib = library();
            auto& s = lib.current;
            auto choice = std::make_shared<ModeBinding>("eq#preset", [] {
                return library().selected.empty() ? std::string("手动调节") : library().selected;
            }, choose, [] { return library().names(); });
            static const std::vector<Segments::Item> modes{{5, "5 段"}, {10, "10 段"}, {15, "15 段"}, {20, "20 段"}};
            float modesX = right - Segments::width(modes);
            SelectWidget select("eq#choose", choice);
            select.bounds(left, cy - SELECT_H * 0.5f, modesX - CONTROLS_GAP - left, SELECT_H);
            select.paint();
            int bands = Segments::draw("eq#bands", s.bands, modes, modesX, cy - Segments::HEIGHT * 0.5f, false);
            if (bands == s.bands) return;
            if (lib.builtin(lib.selected)) {
                bool enabled = s.enabled;
                s.bands = bands;
                lib.select(lib.selected);
                s.enabled = enabled;
            } else {
                Equalizer::resize(s, bands);
                lib.selected.clear();
            }
            apply();
        }

        void presets(float left, float right, float top) {
            auto& lib = library();
            auto binding = std::make_shared<TextBinding>(NAME, [] { return name; },
                    [](const std::string& text) { name = text; }, "预设名称");
            binding->limit = 24;
            float fieldW = right - left - RESET_W - 2.0f * ACTION_W - 3.0f * Dialog::BUTTON_GAP;
            TextFieldWidget field(binding);
            field.box(left, top, fieldW, Dialog::BUTTON_H).radius(Dialog::FIELD_RADIUS)
                    .bounds(left, top, fieldW, Dialog::BUTTON_H);
            field.paint();
            std::string key = NewUi::textEditing == NAME ? UiInput::get(NewUi::INPUT_TEXT) : name;
            key.erase(0, key.find_first_not_of(" \t\r\n"));
            key.erase(key.find_last_not_of(" \t\r\n") + 1);
            bool reserved = lib.builtin(key) || key == "手动调节";
            bool exists = lib.saved.contains(key);
            if (key != lib.selected) deleting = false;
            float cursor = left + fieldW + Dialog::BUTTON_GAP;
            if (Dialog::button("eq#save", exists ? "覆盖预设" : "保存预设", cursor, top, ACTION_W, false,
                               key.empty() || reserved)) {
                lib.saved[key] = lib.current;
                lib.selected = key;
                deleting = false;
                persist();
            }
            cursor += ACTION_W + Dialog::BUTTON_GAP;
            if (exists && key == lib.selected) {
                if (Dialog::button("eq#delete", deleting ? "确认删除" : "删除预设", cursor, top, ACTION_W, false,
                                   false)) {
                    if (deleting) {
                        lib.saved.erase(lib.selected);
                        lib.selected.clear();
                        name.clear();
                        if (NewUi::textEditing == NAME) UiInput::set(NewUi::INPUT_TEXT, name);
                        persist();
                    }
                    deleting = !deleting;
                }
            } else if (reserved) {
                Dialog::note("名称已被占用", cursor + 4.0f, top + (Dialog::BUTTON_H - Dialog::NOTE_H) * 0.5f,
                             right - RESET_W - Dialog::BUTTON_GAP - cursor - 4.0f, true);
            }
            if (Dialog::button("eq#reset", "重置", right - RESET_W, top, RESET_W, false, false)) choose("平直");
        }

        void body(float x, float y, float w, float h) {
            header(x, y);
            if (Page::iconButton("eq#close", Icon::CLOSE, "关闭", x + w - 42.0f, y + 13.0f)) {
                UiOverlays::close(&layer);
                return;
            }
            float left = x + Dialog::PAD;
            float right = x + w - Dialog::PAD;
            controls(left, right, y + CONTROLS_Y);
            plot(left, right, y + PLOT_Y, PLOT_H - (HEIGHT - h));
            presets(left, right, Dialog::footerTop(y, h));
        }

        void EqLayer::draw() {
            if (!opened) return;
            if (UiOverlays::top() != this && NewUi::pendingClick && !NewUi::clickConsumed &&
                !UiOverlays::blocks(NewUi::mouseX, NewUi::mouseY)) {
                UiOverlays::closeAbove(this);
                NewUi::clickConsumed = true;
            }
            if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
                if (UiOverlays::top() == this) UiOverlays::close(this);
                else UiOverlays::closeAbove(this);
                if (!opened) return;
            }
            float open = UiState::motionFrom("eq#open", 1.0f, 12.0f, 0.0f);
            float w = std::min(WIDTH, NewUi::limitX() - 12.f);
            float h = std::clamp(bottom - 6.f, MIN_HEIGHT, HEIGHT);
            float x = std::clamp(right - w, 6.f, std::max(6.f, NewUi::limitX() - w - 6.f));
            float y = std::clamp(bottom - h, 6.f, std::max(6.f, NewUi::limitY() - h - 6.f));
            NewUi::markOverlayUnion(x, y, w, h);
            NewUi::markAbove(x, y, w, h);
            NewUi::paintMenu(open, x + w, y + h, [&] {
                UiWidgets::GlassScope glass(NewUi::overlayGlass);
                if (NewUi::overlayGlass) {
                    UiWidgets::glassPanel(x, y, w, h, 14.0f);
                } else {
                    UiWidgets::menuPanel(x, y, w, h);
                }
                body(x, y, w, h);
            });
        }
    }

    bool isOpen() { return layer.opened; }

    void open(float right, float bottom) {
        UiOverlays::addLayerBefore(&layer, UiOverlays::sub);
        UiOverlays::openOn(nullptr, &layer);
        layer.right = right;
        layer.bottom = bottom;
        layer.opened = true;
        UiState::put("eq#open", 0.f);
        name = library().saved.contains(library().selected) ? library().selected : "";
        deleting = false;
        dragging = -1;
    }
}
