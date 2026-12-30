#include "ui/imgui/screens/settings/EffectBanners.h"
#include "app/player/EmotionPresets.h"
#include "app/player/Player.h"
#include "app/player/SoundEffects.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/shell/Covers.h"
#include "ui/imgui/screens/shell/Dialog.h"
#include "ui/imgui/screens/shell/Page.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <string>
#include <vector>

namespace EffectBanners {

    namespace {
        using SoundEffects::Preference;
        enum Banner { Mood, Master, Count };

        constexpr float RADIUS = 8.0f;
        constexpr float PAD = 16.0f;
        constexpr float TITLE_SIZE = 15.0f;
        constexpr float PILL_W = 76.0f;
        constexpr float PILL_H = 26.0f;
        constexpr float PILL_GAP = 8.0f;
        constexpr float DOT = 5.0f;
        constexpr float DOT_STEP = 14.0f;
        constexpr float COVER = 76.0f;
        constexpr float ART_W = 160.0f;
        constexpr float CARD_H = 62.0f;
        constexpr float CARD_GAP = 10.0f;
        constexpr float PI = 3.14159265f;
        constexpr int STRANDS = 30;
        constexpr int POINTS = 49;
        constexpr uint32_t WHITE = 0xFFFFFFFF;

        struct Art {
            const char* dark;
            const char* light;
        };

        constexpr const char* ART_HOST = "https://p6.music.126.net/obj/wonDlsKUwrLClGjCm8Kx/";
        constexpr Art MOOD_ART[] = {
                {"82314551199/c384/8eda/9d81/5bc6fbd6fef68f8114fb92ca618ec34b.png",
                 "82313888548/568b/c82f/096a/2324893ef107bbca9ae34d4005b95e2a.png"},
                {"82314551198/bd31/3c59/fa24/2ea5fab3aa3f8ba015f2f596abd544e0.png",
                 "82313890866/b5ce/03d6/b5ab/26a2758a73a286d21187d4e656909026.png"},
                {"82314547498/3ffc/83c3/df15/14cc4d9bafe70db95a58b429c557b942.png",
                 "82313886707/9414/33e8/1f7b/5fdd98df21026ab27ec2d135dd3dcee4.png"},
                {"82314550148/a995/6252/62e0/ee3e65c8b92f70b2d9967e0b615da6c1.png",
                 "82313889962/008f/c20a/3e8b/6db1a05ea2b7482643994e668b5e7d76.png"},
                {"82314547497/418a/66c8/5e3b/404547e1d75a9d25ea4b04d372015a34.png",
                 "82313889471/f60e/3e63/3706/55da43f3ab180f9b54277473bd38083e.png"},
                {"82314551979/d602/d6f1/1860/f677be5be0350ee0a20bc3ed624b6e62.png",
                 "82313886712/0317/ad2d/1768/78371e38d212824c14c37bdb3d170caf.png"},
                {"82314550149/45a3/05a9/068b/9dbcd3aaa471269a6ce3a2018a13cf67.png",
                 "82313890867/0ca5/370c/58e4/d5950096a6215868f0906b159b32bfb5.png"},
                {"82314548244/ec86/e39f/a17f/88861b1040c99e46a25b0f0fcd5d0cf8.png",
                 "82313886700/e502/813a/b24d/6b270d3cde24ed29885297ddfda6621b.png"},
                {"82314551197/a09b/4c9d/b8b4/adb7d71656003cc70191d3d5a5fa6d98.png",
                 "82313887644/8e91/22e7/2604/86f52040bd2926c1cc152e0ad8789bbf.png"},
                {"82314547501/9986/e76c/2910/a09e60b825f4771c5372cfe96dc94683.png",
                 "82313886709/8b0b/d57f/dbc7/a6e417f83cc73cf35631cc236b86d2be.png"},
                {"82314551978/aed8/c24e/42b2/b6ca8a0df4b48b61b2dc1e02ee0864e9.png",
                 "82313886705/6769/ce05/0d4b/0975de954eae4688cb288a3cc5cccc45.png"},
                {"82314549207/7f0d/219c/22a1/79528fdd1acbc8e83a344e24687a79b6.png",
                 "82313886716/baf0/b654/2fb4/473781fd8df9e727b918c655ab719bb1.png"},
                {"82314550150/64c7/ea5f/9c7b/467d1c7d37802426feaea8d1285c31d5.png",
                 "82313890877/d76b/9756/d52b/dec7f5ebef596155a2e27f8a3f4b4d47.png"},
                {"82314550151/67b5/9b37/f74e/4657988ab066804520ce0315c97f18ed.png",
                 "82313889468/0035/b52f/e5b7/d0e8b12ba809a4e14dccbf2adc4a4657.png"},
                {"82314551200/00dc/95fd/5cd6/d5a3646dc4f5ca03d2af2ebedf5df542.png",
                 "82313889968/65ba/1f28/d7a5/339e3d8ae9bb3e3077f5e9f53f2599b1.png"},
                {"82314551977/d13b/b39b/e205/d05f2ee122b1214121dda83b42b9388b.png",
                 "82313887641/eeb5/c7a0/be0a/ce05a5e86119421548161f85bab14205.png"},
                {"82314551981/006e/512a/3ea1/170ad3c0fe854e15dd1f343a1bf8bee1.png",
                 "82313887650/0a88/f239/0b85/eaaf03578c2e78510107e1454faf9491.png"}};
        constexpr const char* MOOD_LOGO = "82303284528/f8e3/5430/c8fe/732b73df4ad852a8d05c8e283f03ebd7.png";
        constexpr Art MASTER_LOGO = {"78163586871/f9f4/cb98/cac7/3d7627ec81c27193c7c41cc0ed9d18bb.png",
                                     "78163586414/a388/67cf/ba8f/98c5b2f87bc00c7a81e77a96d7af69ae.png"};

        struct Option {
            Preference value;
            int glyph;
            const char* title;
            const char* note;
        };

        constexpr Option OPTIONS[] = {
                {Preference::Bass, Icon::VOLUME, "低频增强", "深沉有力，营造沉浸感"},
                {Preference::Treble, Icon::AUDIO_LINES, "高频增强", "透亮不刺耳，提升穿透力"},
                {Preference::Vocal, Icon::MIC, "人声增强", "人声清晰，增强细节"},
                {Preference::Vibe, Icon::ORBIT, "提升氛围感", "柔化边界，烘托情绪"},
                {Preference::Live, Icon::MONITOR_SPEAKER, "提升现场感", "立体定位，如临舞台"}};

        int page = Mood;
        bool moodVisible = false;
        bool editorOpen = false;
        std::vector<Preference> draft;

        uint32_t faded(uint32_t color, float alpha) {
            float own = (float) (color >> 24) / 255.0f;
            return (color & 0x00FFFFFFu) | ((uint32_t) std::lround(std::clamp(own * alpha, 0.0f, 1.0f) * 255.0f) << 24);
        }

        bool active(std::int64_t id) {
            return SoundEffects::selected() == id && (SoundEffects::enabled() || SoundEffects::busy());
        }

        int physical(float size) {
            return std::max(1, (int) std::lround(size * UiRender::uiScale * UiRender::pixelScale()));
        }

        bool artwork(const std::string& name, float x, float y, float w, float h, float radius, uint32_t tint) {
            int width = physical(w);
            int height = physical(h);
            uint32_t texture = Covers::original(ART_HOST + name, width, height);
            if (texture == 0) return false;
            float pixel = UiRender::pixelScale();
            float unit = std::max(0.001f, UiRender::transformW(1.0f));
            float left = UiRender::transformX(x);
            float top = UiRender::transformY(y);
            x += (std::round(left * pixel) / pixel - left) / unit;
            y += (std::round(top * pixel) / pixel - top) / unit;
            float k = UiRender::uiScale * pixel;
            UiRender::textureRound(texture, x, y, (float) width / k, (float) height / k, radius, 0.0f, 0.0f, 1.0f, 1.0f,
                                   tint, 0xF);
            return true;
        }

        bool pill(const std::string& id, const std::string& text, float x, float y, uint32_t fill, uint32_t ink,
                  bool outlined, bool inside) {
            bool hovered = inside && NewUi::hit(x, y, PILL_W, PILL_H);
            float lit = UiState::motion(id, hovered ? 1.0f : 0.0f, 20.0f);
            if (outlined) {
                UiRender::roundRect(x, y, PILL_W, PILL_H, PILL_H * 0.5f, faded(ink, 0.12f * lit));
                UiRender::outline(x, y, PILL_W, PILL_H, PILL_H * 0.5f, faded(ink, 0.4f + 0.3f * lit));
            } else {
                UiRender::roundRect(x, y, PILL_W, PILL_H, PILL_H * 0.5f, faded(fill, 1.0f - 0.14f * lit));
            }
            float textW = UiFont::width(text, UiFont::BOLD, UiWidgets::TEXT_PILL);
            UiRender::textY(text, x + (PILL_W - textW) * 0.5f, y, PILL_H, ink, UiFont::BOLD, UiWidgets::TEXT_PILL);
            if (hovered) UiCursor::hand();
            return hovered && NewUi::click(x, y, PILL_W, PILL_H);
        }

        void heading(const char* title, const char* logo, float logoW, float logoH, uint32_t tint,
                     const std::string& brief, float x, float y, float room, uint32_t ink, bool light) {
            UiRender::textY(title, x, y + 15.0f, 22.0f, ink, UiFont::BOLD, TITLE_SIZE);
            float cursor = x + UiFont::width(title, UiFont::BOLD, TITLE_SIZE) + 6.0f;
            artwork(logo, cursor, y + 26.0f - logoH * 0.5f, logoW, logoH, 0.0f, tint);
            MusicRows::vipMark(cursor + logoW + 5.0f, y + 26.0f, light);
            std::string line = UiFont::fitEnd(brief, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, room);
            UiRender::textY(line, x, y + 39.0f, 20.0f, faded(ink, 0.8f), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
        }

        void toggle(std::int64_t id) {
            if (active(id)) {
                SoundEffects::setEnabled(false);
            } else {
                SoundEffects::choose(id);
            }
        }

        void mood(float x, float y, float w, bool inside) {
            bool light = UiTheme::isLight();
            bool live = active(SoundEffects::EMOTION);
            const auto& tuning = SoundEffects::tuning();
            int emotion = live ? std::max(0, tuning.emotion) : -1;
            const Art& art = MOOD_ART[std::clamp(emotion + 1, 0, (int) std::size(MOOD_ART) - 1)];
            bool pale = light && !live;
            UiRender::roundRect(x, y, w, HEIGHT, RADIUS, pale ? 0xFFCFCBFA : 0xFF5B2C8F);
            artwork(light ? art.light : art.dark, x, y, w, HEIGHT, RADIUS, WHITE);
            uint32_t ink = pale ? 0xFF2F2A5E : WHITE;
            std::string brief = "按照歌曲情绪智能调音，读懂每首歌背后的情感温度";
            if (live && tuning.emotion > 0) {
                brief = "这首歌的情绪是" + tuning.style + "，已按它调音";
            } else if (live && tuning.song > 0 && tuning.emotion < 0) {
                brief = "这首歌没有情绪数据，暂不调音";
            }
            heading(SoundEffects::EMOTION_NAME, MOOD_LOGO, 49.0f, 20.0f, ink, brief, x + PAD, y,
                    w - PAD * 2.0f - ART_W, ink, pale);
            if (pill("eq#mood", live ? "取消" : "立即使用", x + PAD, y + 72.0f, WHITE, 0xFF3A2468, false, inside)) {
                toggle(SoundEffects::EMOTION);
            }
        }

        void strand(float cx, float cy, float radius, float t, float time, uint32_t color, float width) {
            ImVec2 points[POINTS];
            float unit = UiRender::unit();
            for (int i = 0; i < POINTS; ++i) {
                float u = -std::cos(PI * (float) i / (float) (POINTS - 1));
                float limit = std::sqrt(std::max(0.0f, 1.0f - u * u));
                float wave = 0.26f * std::sin(u * 2.6f + time * 0.8f) + 0.09f * std::sin(u * 5.1f - time * 1.1f);
                float lift = std::pow(t, 1.15f) * (0.62f + 0.22f * std::sin(u * 2.1f - time * 0.6f + t * 1.4f));
                float v = -0.08f - wave - lift;
                v *= std::pow(1.0f + v * v * v * v, -0.25f);
                points[i] = ImVec2(UiRender::transformX(cx + u * 0.95f * radius) * unit,
                                   UiRender::transformY(cy + v * limit * 0.95f * radius) * unit);
            }
            uint32_t shown = UiRender::applyAlpha(color);
            ImU32 packed = IM_COL32((shown >> 16) & 0xFF, (shown >> 8) & 0xFF, shown & 0xFF, shown >> 24);
            UiRender::drawList()->AddPolyline(points, POINTS, packed, ImDrawFlags_None,
                                              UiRender::transformW(width) * unit);
        }

        void sphere(float cx, float cy, float radius, bool light) {
            uint32_t ink = light ? WHITE : 0xFFFFECD6;
            float time = (float) std::fmod(ImGui::GetTime(), 20.0 * 3.141592653589793);
            UiRender::circle(cx, cy, radius, faded(ink, 0.05f));
            auto ring = [&](float r, float alpha, float thickness) {
                UiRender::ring(cx - r, cy - r, r * 2.0f, r * 2.0f, r, faded(ink, alpha), thickness);
            };
            for (int i = 0; i < 10; ++i) {
                float fall = 1.0f - (float) i / 10.0f;
                ring(radius - (float) i * 1.5f, (light ? 0.34f : 0.22f) * fall * fall, 1.5f);
            }
            for (int i = 0; i < 5; ++i) {
                ring(radius + 1.5f + (float) i * 1.5f, 0.07f * (1.0f - (float) i / 5.0f), 1.5f);
            }
            ring(radius, 0.55f, 1.1f);
            UiRender::flush();
            for (int k = 1; k < STRANDS; ++k) {
                float t = (float) k / (float) (STRANDS - 1);
                strand(cx, cy, radius, t, time, faded(ink, 0.12f + 0.34f * (1.0f - t) * (1.0f - t)), 0.8f);
            }
            constexpr float GLOW[][2] = {{7.0f, 0.06f}, {4.5f, 0.12f}, {2.6f, 0.3f}, {1.3f, 0.95f}};
            for (const auto& [width, alpha] : GLOW) {
                strand(cx, cy, radius, 0.0f, time, faded(ink, alpha), width);
            }
            UiState::keepAnimating();
        }

        void songCover(float x, float y, const std::string& style) {
            const MusicSearch::Song* song = Player::current();
            if (song == nullptr || song->cover.empty()) return;
            uint32_t texture = Covers::texture(song->cover, physical(COVER));
            if (texture == 0) return;
            UiRender::textureRound(texture, x, y, COVER, COVER, 6.0f, 0.0f, 0.0f, 1.0f, 1.0f, WHITE, 0xF);
            if (style.empty()) return;
            constexpr float STRIP = 22.0f;
            UiRender::roundRect(x, y + COVER - STRIP, COVER, STRIP, 6.0f, 0x8C000000, 0xC);
            Page::centredText(UiFont::fitEnd(style, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, COVER - 8.0f),
                              x + COVER * 0.5f, y + COVER - STRIP, STRIP, 0xFFFFF8E1, UiWidgets::TEXT_SMALL);
        }

        void openEditor() {
            draft = SoundEffects::preferences();
            editorOpen = true;
        }

        void master(float x, float y, float w, bool inside) {
            bool light = UiTheme::isLight();
            bool live = active(SoundEffects::MASTER);
            const auto& tuning = SoundEffects::tuning();
            uint32_t ink = light ? 0xFF573000 : 0xFFE4CC9F;
            UiRender::roundRectGradientV(x, y, w, HEIGHT, RADIUS, light ? 0xFFF6E9B6 : 0xFF1C0F06,
                                         light ? 0xFFE3BE69 : 0xFF2C1A07);
            float cx = x + w - 96.0f;
            UiRender::scissor(x, y, w, HEIGHT);
            sphere(cx, y + HEIGHT * 0.5f + 42.0f, 88.0f, light);
            UiRender::unscissor();
            if (live) songCover(cx - COVER * 0.5f, y + (HEIGHT - COVER) * 0.5f, tuning.style);
            std::string brief = "AI大模型分析歌曲内容，为每一首歌定制专属音效";
            if (live && !tuning.brief.empty()) {
                brief = tuning.brief.starts_with("调音") ? tuning.brief : "这首歌" + tuning.brief;
            }
            heading(SoundEffects::MASTER_NAME, light ? MASTER_LOGO.light : MASTER_LOGO.dark, 62.0f, 23.0f, WHITE, brief,
                    x + PAD, y, w - PAD * 2.0f - ART_W, ink, light);
            float pillY = y + 72.0f;
            uint32_t fill = light ? 0xFFFFFAE8 : ink;
            if (pill("eq#master", live ? "取消" : "立即使用", x + PAD, pillY, fill, light ? 0xFF64460C : 0xFF131319,
                     false, inside)) {
                toggle(SoundEffects::MASTER);
            } else if (pill("eq#wishes", "偏好设置", x + PAD + PILL_W + PILL_GAP, pillY, fill, ink, true, inside)) {
                openEditor();
            } else if (inside && NewUi::hit(x, y, w, HEIGHT)) {
                UiCursor::hand();
                if (NewUi::click(x, y, w, HEIGHT)) openEditor();
            }
        }

        void dots(float x, float y, float w, bool inside) {
            bool pale = UiTheme::isLight();
            float left = x + w - PAD - DOT_STEP * (float) Count;
            float top = y + HEIGHT - 20.0f;
            for (int i = 0; i < Count; ++i) {
                float cellX = left + (float) i * DOT_STEP;
                bool hovered = inside && NewUi::hit(cellX, top, DOT_STEP, DOT_STEP);
                float target = i == page ? 1.0f : hovered ? 0.7f : 0.4f;
                float lit = UiState::motion("eq#dot" + std::to_string(i), target, 18.0f);
                UiRender::circle(cellX + DOT_STEP * 0.5f, top + DOT_STEP * 0.5f, DOT * 0.5f,
                                 faded(pale && page == Master ? 0xFF573000 : WHITE, lit));
                if (!hovered) continue;
                UiCursor::hand();
                if (NewUi::click(cellX, top, DOT_STEP, DOT_STEP)) page = i;
            }
        }
    }

    void reset() {
        editorOpen = false;
        moodVisible = EmotionPresets::installed();
        page = !moodVisible || SoundEffects::selected() == SoundEffects::MASTER ? Master : Mood;
        UiState::put("eq#banner", (float) page);
    }

    void draw(float x, float y, float w, bool inside) {
        inside = inside && NewUi::hit(x, y, w, HEIGHT);
        float shown = UiState::motionFrom("eq#banner", (float) page, 14.0f, (float) page);
        bool still = std::abs(shown - (float) page) < 0.02f;
        float dotsX = x + w - PAD - DOT_STEP * (float) Count;
        bool overDots = moodVisible && inside && NewUi::hit(dotsX, y + HEIGHT - 20.0f, DOT_STEP * (float) Count, DOT_STEP);
        bool usable = inside && still && !overDots;
        UiRender::scissor(x, y, w, HEIGHT);
        for (int i = moodVisible ? Mood : Master; i < Count; ++i) {
            float at = x + ((float) i - shown) * (w + 12.0f);
            if (at >= x + w || at + w <= x) continue;
            if (i == Mood) {
                mood(at, y, w, usable && page == i);
            } else {
                master(at, y, w, usable && page == i);
            }
        }
        if (moodVisible) dots(x, y, w, inside);
        UiRender::unscissor();
    }

    bool editing() {
        return editorOpen;
    }

    void closeEditor() {
        editorOpen = false;
    }

    void editor(float x, float y, float w, float h) {
        if (Page::iconButton("eq#wishesBack", Icon::CHEVRON_LEFT, "返回", x + 12.0f, y + 13.0f)) {
            editorOpen = false;
            return;
        }
        UiRender::textY("偏好设置", x + 46.0f, y + 13.0f, 28.0f, UiTheme::textPrimary(), UiFont::BOLD, TITLE_SIZE);
        float left = x + Dialog::PAD;
        float width = w - Dialog::PAD * 2.0f;
        float top = y + Dialog::HEADER;
        Dialog::note("可以选多个，保存后每首歌都会按你的偏好调整", left, top, width, false);
        top += Dialog::NOTE_H + 12.0f;
        float cardW = (width - CARD_GAP) * 0.5f;
        uint32_t mark = NewUi::overlayGlass ? UiTheme::textPrimary() : UiTheme::accent();
        for (int i = 0; i < (int) std::size(OPTIONS); ++i) {
            const Option& option = OPTIONS[i];
            float cx = left + (float) (i % 2) * (cardW + CARD_GAP);
            float cy = top + (float) (i / 2) * (CARD_H + CARD_GAP);
            auto found = std::find(draft.begin(), draft.end(), option.value);
            bool chosen = found != draft.end();
            bool hovered = NewUi::hit(cx, cy, cardW, CARD_H);
            std::string id = "eq#wish" + std::to_string(i);
            float lit = UiState::motion(id, hovered ? 1.0f : 0.0f, 20.0f);
            float pick = UiState::motion(id + "#pick", chosen ? 1.0f : 0.0f, 18.0f);
            UiRender::roundRect(cx, cy, cardW, CARD_H, RADIUS,
                                UiRender::mix(UiTheme::hover(), UiTheme::hoverStrong(), lit));
            if (pick > 0.01f) UiRender::outline(cx, cy, cardW, CARD_H, RADIUS, faded(mark, pick));
            UiWidgets::icon(Ui::glyph(option.glyph), cx + 26.0f, cy + CARD_H * 0.5f,
                            UiRender::mix(UiTheme::textSecondary(), mark, pick), 18.0f);
            UiRender::textY(option.title, cx + 48.0f, cy + 11.0f, 20.0f, UiTheme::textPrimary(), UiFont::BOLD,
                            UiWidgets::TEXT_CONTROL);
            UiRender::textY(option.note, cx + 48.0f, cy + 31.0f, 18.0f, UiTheme::textMuted(), UiFont::MEDIUM,
                            UiWidgets::TEXT_SMALL);
            if (pick > 0.01f) {
                UiRender::checkMark(cx + cardW - 18.0f, cy + CARD_H * 0.5f, 12.0f, 2.0f, faded(mark, pick));
            }
            if (!hovered) continue;
            UiCursor::hand();
            if (!NewUi::click(cx, cy, cardW, CARD_H)) continue;
            if (chosen) {
                draft.erase(found);
            } else {
                draft.push_back(option.value);
            }
        }
        if (Dialog::footer(x, y, w, h, {{"eq#wishesSave", "保存设置", true}}) == 0) {
            SoundEffects::setPreferences(draft);
            editorOpen = false;
        }
    }
}
