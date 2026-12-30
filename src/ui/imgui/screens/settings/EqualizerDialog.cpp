#include "ui/imgui/screens/settings/EqualizerDialog.h"
#include "app/player/AudioOutput.h"
#include "app/player/EqPresets.h"
#include "app/player/SoundEffects.h"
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
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/settings/EffectBanners.h"
#include "ui/imgui/screens/shell/Covers.h"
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
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace EqualizerDialog {
    namespace {
        using EqPresets::library;
        constexpr auto NAME = "eq#name";
        constexpr float WIDTH = 560.0f;
        constexpr float HEIGHT = 460.0f;
        constexpr float MIN_HEIGHT = 284.0f;
        constexpr float PLOT_H = 260.0f;
        constexpr float PLOT_Y = 108.0f;
        constexpr float CONTROLS_Y = 74.0f;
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
        constexpr float HEADER_H = 52.0f;
        constexpr float TOGGLE_W = 29.0f;
        constexpr float TOGGLE_H = 18.0f;
        constexpr float SECTION_H = 20.0f;
        constexpr float SECTION_PAD = 14.0f;
        constexpr float SECTION_GAP = 10.0f;
        constexpr float CARD_GAP = 10.0f;
        constexpr float CARD_H = 108.0f;
        constexpr float ROW_H = 56.0f;
        constexpr float CARD_RADIUS = 8.0f;
        constexpr float CARD_PAD = 14.0f;
        constexpr float MARK_W = 10.0f;
        constexpr float MARK_GAP = 5.0f;
        constexpr float WHEEL_STEP = 64.0f;
        constexpr float IMAGE_TRIM = 0.02f;
        constexpr int COLUMNS = 4;
        constexpr float RETRY_W = 64.0f;
        constexpr const char* BUSY = "正在加载";
        enum Tab { Effects, Bands };
        int tab = Effects;
        float scrollTarget = 0.0f;
        float scrollShown = 0.0f;
        float scrollMax = 0.0f;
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

            float areaX = 0, areaY = 0, areaW = 0, areaH = 0;

            bool isOpen() override { return opened; }
            bool scroll(double amount) override {
                if (!opened || !NewUi::rawHit(areaX, areaY, areaW, areaH)) {
                    return false;
                }
                if (tab == Effects && !EffectBanners::editing() && UiOverlays::top() == this) {
                    scrollTarget = std::clamp(scrollTarget - (float) amount * WHEEL_STEP, 0.0f, scrollMax);
                }
                return true;
            }
            void draw() override;
            void release() override {
                if (!opened) return;
                opened = false;
                if (NewUi::textEditing == NAME) NewUi::cancelTextEdit();
                if (dragging >= 0) persist();
                dragging = -1;
            }
        } layer;

        struct Tone {
            uint32_t dark;
            uint32_t light;
        };

        constexpr Tone TONES[] = {{0xFF302E5F, 0xFFDDDBFF}, {0xFF1E325E, 0xFFD6E1FF}, {0xFF143E5E, 0xFFCDECFF},
                                  {0xFF0F4659, 0xFFC9F0F8}, {0xFF37342A, 0xFFEAE0C6}};
        constexpr uint32_t WHITE = 0xFFFFFFFF;
        constexpr uint32_t DARK_INK = 0xFF20263A;

        uint32_t faded(uint32_t color, float alpha) {
            return (color & 0x00FFFFFFu) | ((uint32_t) std::lround(alpha * 255.0f) << 24);
        }

        float tabs(float x, float y) {
            static const std::vector<Segments::Item> items{{Effects, "音效", Icon::AUDIO_LINES},
                                                           {Bands, "均衡器", Icon::SLIDERS}};
            int next = Segments::draw("eq#tab", tab, items, x, y, false);
            if (next != tab) {
                tab = next;
                if (NewUi::textEditing == NAME) NewUi::cancelTextEdit();
                if (dragging >= 0) persist();
                dragging = -1;
                deleting = false;
            }
            return x + Segments::width(items);
        }

        void header(float x, float y, float w) {
            float tabsEnd = tabs(x + Dialog::PAD, y + 27.0f - Segments::HEIGHT * 0.5f);
            bool effects = tab == Effects;
            if (effects && (!SoundEffects::available() || SoundEffects::selected() == 0)) return;
            bool on = effects ? SoundEffects::enabled() || SoundEffects::busy() : library().current.enabled;
            auto power = effects ? std::make_shared<FlagBinding>("eq#effectPower",
                                           [] { return SoundEffects::enabled() || SoundEffects::busy(); },
                                           [](bool value) { SoundEffects::setEnabled(value); })
                                 : std::make_shared<FlagBinding>("eq#power", [] { return library().current.enabled; },
                                           [](bool value) {
                                               library().current.enabled = value;
                                               apply();
                                           });
            float toggleX = x + w - 52.0f - TOGGLE_W;
            float cy = y + 27.0f;
            ToggleWidget toggle(effects ? "eq#effectPower" : "eq#power", power, false);
            toggle.bounds(toggleX, cy - TOGGLE_H * 0.5f, TOGGLE_W, TOGGLE_H);
            toggle.paint();
            if (!on) return;
            std::string text = !effects             ? "正在使用：" +
                            (library().selected.empty() ? std::string("手动调节") : library().selected)
                    : SoundEffects::busy()          ? std::string(BUSY)
                                                    : "正在使用：" + SoundEffects::selectedName();
            float right = toggleX - 10.0f;
            text = UiFont::fitEnd(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, std::max(40.0f, right - tabsEnd - 16.0f));
            UiRender::textY(text, right - UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL), cy - 10.0f,
                            20.0f, UiTheme::textSecondary(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
        }

        void effectCard(const SoundEffects::Item& item, float x, float y, float w, float h, int tone, bool hovered) {
            bool live = item.id == SoundEffects::selected() && (SoundEffects::enabled() || SoundEffects::busy());
            std::string id = "eq#effect" + std::to_string(item.id);
            float lit = UiState::motion(id, hovered ? 1.0f : 0.0f, 20.0f);
            float pick = UiState::motion(id + "#pick", live ? 1.0f : 0.0f, 18.0f);
            bool light = UiTheme::palette().light;
            bool wide = item.featured && w > h * 1.5f;
            const Tone& colors = TONES[tone % (int) std::size(TONES)];
            bool painted = false;
            const std::string& url = light && !item.light_image.empty() ? item.light_image : item.dark_image;
            if (!url.empty()) {
                float k = UiRender::uiScale * UiRender::pixelScale();
                uint32_t texture = Covers::texture(url, std::max(1, (int) std::lround(w * k)),
                                                   std::max(1, (int) std::lround(h * k)));
                painted = texture != 0;
                if (painted) {
                    UiRender::textureRound(texture, x, y, w, h, CARD_RADIUS, IMAGE_TRIM, IMAGE_TRIM,
                                           1.0f - IMAGE_TRIM, 1.0f - IMAGE_TRIM, WHITE, 0xF);
                }
            }
            if (!painted) UiRender::roundRect(x, y, w, h, CARD_RADIUS, light ? colors.light : colors.dark);
            if (lit > 0.01f) UiRender::roundRect(x, y, w, h, CARD_RADIUS, faded(WHITE, (light ? 0.28f : 0.08f) * lit));
            uint32_t ink = light && !wide ? DARK_INK : WHITE;
            uint32_t soft = faded(ink, 0.62f);
            float room = w - (item.featured && !wide ? 12.0f : CARD_PAD * 2.0f);
            float checkY = item.featured ? y + 16.0f : y + h * 0.5f;
            if (!item.featured) room -= 26.0f;
            float markW = item.vip_type > 0 ? MARK_GAP + MARK_W : 0.0f;
            std::string name = UiFont::fitEnd(item.name, UiFont::BOLD, UiWidgets::TEXT_CONTROL, room - markW);
            std::string brief = UiFont::fitEnd(item.brief, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, room);
            float nameW = UiFont::width(name, UiFont::BOLD, UiWidgets::TEXT_CONTROL);
            float briefW = UiFont::width(brief, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            bool centred = item.featured && !wide;
            float nameX = centred ? x + (w - nameW - markW) * 0.5f : x + CARD_PAD;
            float briefX = centred ? x + (w - briefW) * 0.5f : x + CARD_PAD;
            float textY = item.featured ? y + h - 46.0f : y + 9.0f;
            UiRender::textY(name, nameX, textY, 20.0f, ink, UiFont::BOLD, UiWidgets::TEXT_CONTROL);
            UiRender::textY(brief, briefX, textY + 19.0f, 18.0f, soft, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            if (markW > 0.0f) MusicRows::vipMark(nameX + nameW + MARK_GAP, textY + 10.0f, light && !wide);
            if (pick > 0.01f) {
                float saved = UiRender::alphaMul;
                UiRender::alphaMul = saved * pick;
                UiRender::checkMark(x + w - 17.0f, checkY, 12.0f, 2.0f, ink);
                UiRender::alphaMul = saved;
            }
            if (hovered) {
                UiCursor::hand();
                if (!item.description.empty()) Page::tooltip(item.description, x, y, w, h);
            }
        }

        void effectMessage(const std::string& text, float left, float right, float top, float bottom, bool retry) {
            float cx = (left + right) * 0.5f;
            float cy = (top + bottom) * 0.5f;
            float y = cy - (retry ? TEXT_H + 10.0f + Dialog::BUTTON_H : TEXT_H) * 0.5f;
            Page::centredText(text, cx, y, TEXT_H, UiTheme::textMuted(), UiWidgets::TEXT_CONTROL);
            if (retry && Dialog::button("eq#retry", "重试", cx - RETRY_W * 0.5f, y + TEXT_H + 10.0f, RETRY_W, false,
                                        false)) {
                SoundEffects::load();
            }
        }

        void effectsPage(float left, float right, float top, float bottom) {
            scrollMax = 0.0f;
            if (!SoundEffects::available()) {
                effectMessage("登录后可以使用音效", left, right, top, bottom, false);
                return;
            }
            const auto& list = SoundEffects::list();
            if (list.items.empty()) {
                if (!list.loading && list.problem.empty()) SoundEffects::load();
                bool failed = !list.loading && !list.problem.empty();
                effectMessage(failed ? list.problem : std::string(BUSY), left, right, top, bottom, failed);
                return;
            }
            struct Place {
                const SoundEffects::Item* item;
                float x, y, w, h;
            };
            struct Title {
                const char* text;
                float y;
            };
            std::vector<Place> places;
            std::vector<Title> titles;
            float width = right - left;
            titles.push_back({"SVIP 尊享音效", SECTION_PAD});
            float bannerY = SECTION_PAD + SECTION_H + SECTION_GAP;
            float cursor = bannerY + EffectBanners::HEIGHT + SECTION_PAD;
            float cellW = (width - CARD_GAP * (float) (COLUMNS - 1)) / (float) COLUMNS;
            float halfW = (width - CARD_GAP) * 0.5f;
            for (bool featured : {true, false}) {
                float titleY = cursor;
                float rowY = cursor + SECTION_H + SECTION_GAP;
                float height = featured ? CARD_H : ROW_H;
                int columns = featured ? COLUMNS : 2;
                float unit = featured ? cellW : halfW;
                int column = 0;
                bool any = false;
                for (const auto& item : list.items) {
                    if (item.featured != featured) continue;
                    int span = featured && !any ? 2 : 1;
                    if (column + span > columns) {
                        column = 0;
                        rowY += height + CARD_GAP;
                    }
                    places.push_back({&item, left + (float) column * (unit + CARD_GAP), rowY,
                                      unit * (float) span + CARD_GAP * (float) (span - 1), height});
                    column += span;
                    any = true;
                }
                if (any) {
                    titles.push_back({featured ? "官方精选音效" : "更多音效", titleY});
                    cursor = rowY + height + SECTION_PAD;
                }
            }
            float view = bottom - top;
            scrollMax = std::max(0.0f, cursor - view);
            scrollTarget = std::clamp(scrollTarget, 0.0f, scrollMax);
            scrollShown = std::clamp(UiRender::approach(scrollShown, scrollTarget, 18.0f), 0.0f, scrollMax);
            float shift = top - UiRender::snapLayout(scrollShown);
            bool inside = NewUi::hit(left, top, width, view);
            std::int64_t pressed = 0;
            UiRender::scissor(left - 2.0f, top, width + 4.0f, view);
            for (const auto& title : titles) {
                UiRender::textLine(title.text, left, shift + title.y, SECTION_H, UiTheme::textMuted(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_CONTROL);
            }
            if (float y = shift + bannerY; y + EffectBanners::HEIGHT > top) EffectBanners::draw(left, y, width, inside);
            for (size_t i = 0; i < places.size(); ++i) {
                const auto& place = places[i];
                float y = shift + place.y;
                if (y + place.h < top || y > bottom) continue;
                bool hovered = inside && NewUi::hit(place.x, y, place.w, place.h);
                effectCard(*place.item, place.x, y, place.w, place.h, (int) i, hovered);
                if (hovered && NewUi::click(place.x, y, place.w, place.h)) pressed = place.item->id;
            }
            UiRender::unscissor();
            if (scrollMax > 0.5f) {
                float dragged = NewUi::listScrollbar("eq#effects", right + 8.0f, top + 4.0f, view - 12.0f, view,
                                                     scrollMax, scrollShown, scrollTarget);
                if (dragged != scrollTarget) {
                    scrollTarget = dragged;
                    scrollShown = dragged;
                }
            }
            if (pressed != 0) SoundEffects::choose(pressed);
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
            bool editing = tab == Effects && EffectBanners::editing();
            if (!editing) header(x, y, w);
            if (Page::iconButton("eq#close", Icon::CLOSE, "关闭", x + w - 42.0f, y + 13.0f)) {
                UiOverlays::close(&layer);
                return;
            }
            if (editing) {
                EffectBanners::editor(x, y, w, h);
                return;
            }
            float left = x + Dialog::PAD;
            float right = x + w - Dialog::PAD;
            if (tab == Effects) {
                effectsPage(left, right, y + HEADER_H + 1.0f, y + h - 6.0f);
                return;
            }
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
                if (UiOverlays::top() != this) UiOverlays::closeAbove(this);
                else if (tab == Effects && EffectBanners::editing()) EffectBanners::closeEditor();
                else UiOverlays::close(this);
                if (!opened) return;
            }
            float open = UiState::motionFrom("eq#open", 1.0f, 12.0f, 0.0f);
            float w = std::min(WIDTH, NewUi::limitX() - 12.f);
            float h = std::clamp(bottom - 6.f, MIN_HEIGHT, HEIGHT);
            float x = std::clamp(right - w, 6.f, std::max(6.f, NewUi::limitX() - w - 6.f));
            float y = std::clamp(bottom - h, 6.f, std::max(6.f, NewUi::limitY() - h - 6.f));
            areaX = x;
            areaY = y;
            areaW = w;
            areaH = h;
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
        EffectBanners::reset();
        name = library().saved.contains(library().selected) ? library().selected : "";
        deleting = false;
        dragging = -1;
    }
}
