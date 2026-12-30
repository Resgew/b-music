#include "ui/imgui/screens/settings/EqualizerDialog.h"
#include "app/player/AudioOutput.h"
#include "app/player/EqPresets.h"
#include "app/system/Notices.h"
#include "ui/imgui/overlay/UiOverlays.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/NewUi.h"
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

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace EqualizerDialog {
    namespace {
        using EqPresets::library;
        constexpr auto NAME = "eq#name";
        constexpr float HEIGHT = 450.f;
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

        void center(const std::string& text, float x, float y, bool highlight) {
            float left = x - UiFont::width(text, UiFont::MEDIUM, 12) * 0.5f;
            UiRender::textY(text, left, y, 20, highlight ? UiTheme::accentText() : UiTheme::textSecondary(),
                            UiFont::MEDIUM, 12);
        }

        void sliders(float x, float y, float width, float half) {
            auto& lib = library();
            auto& s = lib.current;
            float step = (width - 58) / s.bands;
            for (int i = -2; i <= 2; ++i) {
                float line = y + i * half / 2;
                UiRender::line(x, line, x + width, line, i ? UiTheme::outlineSoft() : UiTheme::outline(), 1);
            }
            for (int i = 0; i <= s.bands; ++i) {
                float cx = i ? x + 58 + (i - 0.5f) * step : x + 24;
                float hit = i ? step : 48;
                float& db = i ? s.gain[i - 1] : s.preamp;
                if (dragging < 0 && NewUi::press(cx - hit / 2, y - half - 8, hit, 2 * half + 16)) dragging = i;
                if (dragging == i) {
                    float value = std::round(std::clamp((y - NewUi::mouseY) * 12 / half, -12.f, 12.f) * 2) / 2;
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
                float pos = y - db * half / 12;
                auto color = s.enabled ? UiTheme::accent() : UiTheme::textMuted();
                UiRender::line(cx, y - half, cx, y + half, UiTheme::outline(), 3);
                UiRender::line(cx, y, cx, pos, color, 3);
                UiRender::circle(cx, pos, dragging == i ? 8.f : 6.f, color);
                UiRender::circle(cx, pos, 3, UiTheme::surface());
                center(std::format("{:g}", db == 0 ? 0.f : db), cx, y - half - 31, db != 0 && s.enabled);
                double hz = i ? Equalizer::frequency(s.bands, i - 1) : 0;
                center(!i ? "整体" : hz >= 1000 ? std::format("{:g}k", hz / 1000) : std::format("{:g}", hz),
                       cx, y + half + 10, dragging == i);
            }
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

        void body(float x, float y, float w, float h) {
            UiRender::textLine("均衡器 (EQ)", x + Dialog::PAD, y + 15, 24, UiTheme::textPrimary(), UiFont::BOLD, 15);
            if (Page::iconButton("eq#close", Icon::CLOSE, "关闭", x + w - 42, y + 13)) {
                UiOverlays::close(&layer);
                return;
            }
            auto& lib = library();
            auto& s = lib.current;
            float left = x + Dialog::PAD, width = w - 2 * Dialog::PAD, top = y + Dialog::HEADER;
            static const std::vector<Segments::Item> modes{{5, "5 段"}, {10, "10 段"}, {15, "15 段"}, {20, "20 段"}};
            int bands = Segments::draw("eq#bands", s.bands, modes, left, top + 3, false);
            if (bands != s.bands) {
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
            auto choice = std::make_shared<ModeBinding>("eq#preset", [] {
                return library().selected.empty() ? std::string("手动调节") : library().selected;
            }, choose, [] { return library().names(); });
            SelectWidget select("eq#choose", choice);
            select.bounds(left + width - 318, top, 214, Dialog::FIELD_H);
            select.paint();
            if (Dialog::button("eq#power", s.enabled ? "已开启" : "已关闭", left + width - 92, top + 2, 92,
                               s.enabled, false)) {
                s.enabled = !s.enabled;
                apply();
            }
            float compact = HEIGHT - h;
            sliders(left, top + 160 - compact * 0.5f, width, 80 - compact * 0.5f);
            top -= compact;
            auto binding = std::make_shared<TextBinding>(NAME, [] { return name; },
                    [](const std::string& text) { name = text; }, "输入自定义预设名称");
            binding->limit = 24;
            TextFieldWidget field(binding);
            field.box(left, top + 290, width - 232, Dialog::FIELD_H).radius(Dialog::FIELD_RADIUS)
                    .bounds(left, top + 290, width - 232, Dialog::FIELD_H);
            field.paint();
            std::string key = NewUi::textEditing == NAME ? UiInput::get(NewUi::INPUT_TEXT) : name;
            key.erase(0, key.find_first_not_of(" \t\r\n"));
            key.erase(key.find_last_not_of(" \t\r\n") + 1);
            bool reserved = lib.builtin(key) || key == "手动调节";
            bool exists = lib.saved.contains(key);
            if (key != lib.selected) deleting = false;
            if (Dialog::button("eq#save", exists ? "覆盖预设" : "保存预设", left + width - 220, top + 292, 104,
                               true, key.empty() || reserved)) {
                lib.saved[key] = s;
                lib.selected = key;
                deleting = false;
                persist();
            }
            if (Dialog::button("eq#delete", deleting ? "确认删除" : "删除预设", left + width - 104, top + 292,
                               104, false, !exists || key != lib.selected)) {
                if (deleting) {
                    lib.saved.erase(lib.selected);
                    lib.selected.clear();
                    name.clear();
                    persist();
                }
                deleting = !deleting;
            }
            Dialog::note(reserved ? "该名称已保留，请换一个名称" : "拖动滑块会自动开启均衡器",
                         left, Dialog::footerTop(y, h) + 5, width - 210, reserved);
            int action = Dialog::footer(x, y, w, h, {{"eq#reset", "重置"}, {"eq#done", "完成", true}});
            if (action == 0) choose("平直");
            if (action == 1) UiOverlays::close(&layer);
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
            float w = std::min(800.f, NewUi::limitX() - 12.f);
            float h = std::clamp(bottom - 6.f, 410.f, HEIGHT);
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
