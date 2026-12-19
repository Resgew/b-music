#include "ui/imgui/screens/lyrics/LyricsPage.h"
#include "app/music/Account.h"
#include "app/music/Library.h"
#include "app/music/Lyrics.h"
#include "app/music/SongBeats.h"
#include "app/player/AudioPulse.h"
#include "app/player/Player.h"
#include "app/system/Config.h"
#include "ui/imgui/gl/UiGL.h"
#include "ui/imgui/menu/MenuItems.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/screens/account/LoginDialog.h"
#include "ui/imgui/screens/lyrics/LyricsAppearance.h"
#include "ui/imgui/screens/lyrics/LyricsView.h"
#include "ui/imgui/screens/music/MusicMenus.h"
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/player/PlayerBar.h"
#include "ui/imgui/screens/player/QueuePanel.h"
#include "ui/imgui/screens/player/VolumePopup.h"
#include "ui/imgui/screens/shell/Covers.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/SvgIcon.h"

#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/panel/UiImages.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSelection.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

namespace LyricsPage {

    namespace {
        constexpr float OPEN_TIME = 0.5f;
        constexpr float CLOSE_TIME = 0.32f;
        constexpr float COVER_STIFFNESS = 260.0f;
        constexpr float COVER_DAMPING = 19.0f;
        constexpr float PAUSED_SCALE = 0.84f;
        constexpr float BEAT_FALL = 6.0f;
        constexpr unsigned BEATS_PER_BAR = 4;
        constexpr float BEAT_ZOOM = 0.08f;
        constexpr float BEAT_GLOW = 0.12f;
        constexpr double BEAT_WINDOW_MS = 150.0;
        constexpr float STEP = 1.0f / 240.0f;
        constexpr float MARGIN = 48.0f;
        constexpr float COVER_RADIUS = 12.0f;
        constexpr float COVER_FADE = 0.45f;
        constexpr float COVER_GROW = 0.97f;
        constexpr float ART_FADE = 0.8f;
        constexpr int FIELD_W = 64;
        constexpr int FIELD_H = 40;
        constexpr float BLOBS[3][5] = {{0.22f, 0.24f, 0.95f, 0.13f, 0.0f},
                                       {0.78f, 0.74f, 1.05f, 0.11f, 2.1f},
                                       {0.62f, 0.2f, 0.8f, 0.17f, 4.2f}};
        constexpr float SCRIM = 0.35f;
        constexpr float SHEET_RADIUS = 8.0f;
        constexpr float SHEET_SETTLE = 8.0f;
        constexpr int TOP_CORNERS = 1 | 2;
        constexpr float CLOSE_SIZE = 30.0f;
        constexpr float TITLE_SIZE = 19.0f;
        constexpr float ARTIST_SIZE = 15.0f;
        constexpr float TIME_SIZE = 12.0f;
        constexpr float COVER_GAP = 26.0f;
        constexpr float TITLE_H = 26.0f;
        constexpr float ARTIST_H = 22.0f;
        constexpr float SEEK_GAP = 18.0f;
        constexpr float TIME_H = 22.0f;
        constexpr float CONTROLS_GAP = 14.0f;
        constexpr float CONTROLS_H = 36.0f;
        constexpr float CONTROLS_HALF = 84.0f;
        constexpr float TRACK = 5.0f;
        constexpr float TRACK_HOVER = 8.0f;
        constexpr float TRACK_HIT = 18.0f;
        constexpr float DOCK_SEEK = 104.0f;
        constexpr float DOCK_ROW = 42.0f;
        constexpr float DOCK_TITLE = 16.0f;
        constexpr float DOCK_ARTIST = 13.0f;

        struct Spring {
            float value = 0.0f;
            float velocity = 0.0f;

            void step(float target, float stiffness, float damping, float dt) {
                float remaining = dt;
                while (remaining > 0.0f) {
                    float slice = std::min(remaining, STEP);
                    float force = stiffness * (target - value) - damping * velocity;
                    velocity += force * slice;
                    value += velocity * slice;
                    remaining -= slice;
                }
            }
        };

        struct Drag {
            bool active = false;
            float value = 0.0f;
        };

        bool wanted = false;
        bool heading = false;
        float sheet = 0.0f;
        float sheetFrom = 0.0f;
        float sheetPhase = 1.0f;
        Spring coverScale{1.0f, 0.0f};
        float split = 1.0f;
        float stage = 0.0f;
        float clock = 0.0f;
        float backgroundClock = 0.0f;
        std::string currentArt;
        std::string previousArt;
        float artMix = 1.0f;
        constexpr std::array<uint32_t, 4> DEFAULT_COLORS = {0xFF394652u, 0xFF48364Cu, 0xFF41534Du, 0xFF523D3Bu};
        std::array<uint32_t, 4> previousColors = DEFAULT_COLORS;
        std::array<uint32_t, 4> targetColors = DEFAULT_COLORS;
        float colorMix = 1.0f;
        float pulse = 0.0f;
        float kick = 0.0f;
        uint32_t beatSeen = 0;
        unsigned heardBeats = 0;
        std::int64_t gridSong = 0;
        std::ptrdiff_t gridBeat = -1;
        float fluidAt = 0.0f;
        uint32_t fluidTexture = 0;
        Drag seekDrag;
        std::string coverUrl;
        std::string coverPrevious;
        int coverPixels = 0;
        int coverPreviousPixels = 0;
        float coverMix = 1.0f;

        uint32_t white(float alpha) {
            int a = (int) std::lround(std::clamp(alpha, 0.0f, 1.0f) * 255.0f);
            return ((uint32_t) a << 24) | 0x00FFFFFFu;
        }

        float smoothstep(float t) {
            t = std::clamp(t, 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }

        void prefetch(int pixels) {
            const std::vector<MusicSearch::Song>& queue = Player::queue();
            if (queue.size() < 2) {
                return;
            }
            size_t at = Player::index();
            size_t count = queue.size();
            std::vector<size_t> neighbours = {(at + count - 1) % count};
            if (Player::mode() != Player::Mode::Shuffle) {
                neighbours.push_back((at + 1) % count);
            }
            for (size_t index : neighbours) {
                const std::string& url = queue[index].cover;
                if (!url.empty()) {
                    Covers::texture(url, pixels);
                    Covers::ambient(url);
                }
            }
        }

        float approach(float value, float target, float speed, float dt) {
            return target + (value - target) * std::exp(-speed * dt);
        }

        void blob(uint32_t texture, float cx, float cy, float size, float w, float h, float radius, uint32_t tint) {
            float x0 = cx - size * 0.5f;
            float y0 = cy - size * 0.5f;
            float ix0 = std::max(0.0f, x0);
            float iy0 = std::max(0.0f, y0);
            float ix1 = std::min(w, x0 + size);
            float iy1 = std::min(h, y0 + size);
            if (texture == 0 || ix1 - ix0 < 1.0f || iy1 - iy0 < 1.0f) {
                return;
            }
            int corners = 0;
            corners |= ix0 <= 0.0f && iy0 <= 0.0f ? 1 : 0;
            corners |= ix1 >= w && iy0 <= 0.0f ? 2 : 0;
            UiRender::textureRound(texture, ix0, iy0, ix1 - ix0, iy1 - iy0, radius, (ix0 - x0) / size,
                                   (iy0 - y0) / size, (ix1 - x0) / size, (iy1 - y0) / size, tint, corners);
        }

        void artwork(const std::string& url, float w, float h, float radius, float alpha, float clock, float beat) {
            Covers::Ambient art = Covers::ambient(url);
            if (art.base == 0 || alpha <= 0.003f) {
                return;
            }
            float grow = 1.0f + BEAT_ZOOM * beat;
            float zoom = (1.12f + 0.04f * std::sin(clock * 0.07f)) * grow;
            float aspect = w / std::max(1.0f, h);
            float spanU = (aspect >= 1.0f ? 1.0f : aspect) / zoom;
            float spanV = (aspect >= 1.0f ? 1.0f / aspect : 1.0f) / zoom;
            float centerU = 0.5f + 0.03f * std::sin(clock * 0.05f);
            float centerV = 0.5f + 0.03f * std::cos(clock * 0.043f);
            UiRender::textureRound(art.base, 0.0f, 0.0f, w, h, radius, centerU - spanU * 0.5f, centerV - spanV * 0.5f,
                                   centerU + spanU * 0.5f, centerV + spanV * 0.5f, white(alpha), TOP_CORNERS);
            float big = std::max(w, h);
            for (int i = 0; i < Covers::BLOB_COUNT; i++) {
                const float* motion = BLOBS[i];
                float t = clock * motion[3] + motion[4];
                float cx = w * (0.5f + (motion[0] - 0.5f + 0.09f * std::sin(t)) * grow);
                float cy = h * (0.5f + (motion[1] - 0.5f + 0.08f * std::cos(t * 0.8f)) * grow);
                float size = big * motion[2] * (1.0f + 0.08f * std::sin(t * 1.3f)) * grow;
                blob(art.blobs[i], cx, cy, size, w, h, radius, white(alpha * 0.92f));
            }
        }

        void beatGlow(const std::array<uint32_t, 4>& colors, float w, float h, float radius) {
            if (pulse <= 0.002f) {
                return;
            }
            uint32_t glow = colors[0];
            unsigned best = 0;
            for (uint32_t color : colors) {
                unsigned sum = ((color >> 16) & 255) + ((color >> 8) & 255) + (color & 255);
                if (sum >= best) {
                    best = sum;
                    glow = color;
                }
            }
            glow = UiRender::mix(glow, 0xFFFFFFFFu, 0.5f);
            UiRender::roundRect(0.0f, 0.0f, w, h, radius,
                                UiRender::color((int) ((glow >> 16) & 255), (int) ((glow >> 8) & 255),
                                                (int) (glow & 255), (int) (255.0f * BEAT_GLOW * pulse)),
                                TOP_CORNERS);
        }

        void background(const std::string& url, float w, float h, float radius, float dt) {
            auto options = LyricsAppearance::options();
            if (options.motion) backgroundClock += dt;
            bool playing = options.pulse && Player::state() == Player::State::Playing;
            AudioPulse::Frame heard = AudioPulse::read();
            bool onset = heard.beats != beatSeen;
            beatSeen = heard.beats;
            const MusicSearch::Song* song = Player::current();
            const std::vector<SongBeats::Beat>* grid =
                    options.pulse && song != nullptr && Player::neteaseAudio() ? SongBeats::grid(song->id) : nullptr;
            if (grid != nullptr) {
                double ms = Player::position() * 1000.0;
                auto after =
                        std::upper_bound(grid->begin(), grid->end(), ms,
                                         [](double value, const SongBeats::Beat& beat) { return value < beat.ms; });
                std::ptrdiff_t now = (after - grid->begin()) - 1;
                bool fresh = song->id == gridSong && now > gridBeat && now - gridBeat <= 2 && now >= 0 &&
                        ms - (*grid)[(size_t) now].ms < BEAT_WINDOW_MS;
                if (fresh && playing && (*grid)[(size_t) now].downbeat) {
                    kick = 1.0f;
                }
                gridSong = song->id;
                gridBeat = now;
            } else {
                gridSong = 0;
                gridBeat = -1;
                if (onset && playing && ++heardBeats % BEATS_PER_BAR == 0) {
                    kick = std::max(kick, heard.strength);
                }
            }
            kick = options.pulse ? approach(kick, 0.0f, BEAT_FALL, dt) : 0.0f;
            pulse = options.pulse ? approach(pulse, kick, kick > pulse ? 30.0f : 10.0f, dt) : 0.0f;
            if (options.background == LyricsAppearance::Background::Solid) {
                UiRender::roundRect(0.0f, 0.0f, w, h, radius, UiRender::mix(0xFF141418u, 0xFF323237u, pulse),
                                    TOP_CORNERS);
                return;
            }
            if (options.background == LyricsAppearance::Background::Fluid) {
                auto colors = Covers::ambient(url).colors;
                if (url.empty()) colors = DEFAULT_COLORS;
                if (colors[0] != 0 && colors != targetColors) {
                    for (size_t i = 0; i < colors.size(); ++i) {
                        previousColors[i] = UiRender::mix(previousColors[i], targetColors[i], smoothstep(colorMix));
                    }
                    targetColors = colors;
                    colorMix = 0.0f;
                }
                colorMix = std::min(1.0f, colorMix + dt / ART_FADE);
                if (!fluidTexture || clock >= fluidAt) {
                    fluidAt = clock + 1.0f / 30.0f;
                    std::array<unsigned char, FIELD_W * FIELD_H * 4> pixels{};
                    std::array<uint32_t, 4> blended{};
                    for (size_t i = 0; i < blended.size(); ++i) {
                        blended[i] = UiRender::mix(previousColors[i], targetColors[i], smoothstep(colorMix));
                    }
                    float t = backgroundClock * 0.29f;
                    for (int y = 0; y < FIELD_H; ++y) {
                        for (int x = 0; x < FIELD_W; ++x) {
                            float u = (float) x / (FIELD_W - 1);
                            float v = (float) y / (FIELD_H - 1);
                            float bend = 0.19f;
                            float s = smoothstep(u + bend * std::sin(4.7f * v + t) +
                                                 0.09f * std::sin(5.7f * (u + v) - 0.8f * t));
                            float q = smoothstep(v + bend * std::cos(5.1f * u - 0.9f * t));
                            uint32_t color = UiRender::mix(UiRender::mix(blended[0], blended[1], s),
                                                           UiRender::mix(blended[2], blended[3], s), q);
                            float exposure = 0.7f;
                            auto tone = [exposure](unsigned channel) {
                                float linear = std::pow(channel / 255.0f, 2.2f) * exposure;
                                return (unsigned char) std::lround(std::pow(1.0f - std::exp(-linear), 1.0f / 2.2f) * 255.0f);
                            };
                            auto* pixel = pixels.data() + (y * FIELD_W + x) * 4;
                            pixel[0] = tone((color >> 16) & 255);
                            pixel[1] = tone((color >> 8) & 255);
                            pixel[2] = tone(color & 255);
                            pixel[3] = 255;
                        }
                    }
                    if (!fluidTexture) {
                        fluidTexture = UiImages::upload(pixels.data(), FIELD_W, FIELD_H);
                    } else {
                        GLint previous = 0;
                        UiGL::GetIntegerv(UGL_TEXTURE_BINDING_2D, &previous);
                        UiGL::BindTexture(UGL_TEXTURE_2D, fluidTexture);
                        UiGL::TexSubImage2D(UGL_TEXTURE_2D, 0, 0, 0, FIELD_W, FIELD_H, UGL_RGBA,
                                            UGL_UNSIGNED_BYTE, pixels.data());
                        UiGL::BindTexture(UGL_TEXTURE_2D, (GLuint) previous);
                    }
                }
                UiRender::roundRect(0.0f, 0.0f, w, h, radius, 0xFF141418u, TOP_CORNERS);
                if (fluidTexture) {
                    float inset = 0.5f - 0.5f / (1.0f + BEAT_ZOOM * pulse);
                    UiRender::textureRound(fluidTexture, 0.0f, 0.0f, w, h, radius, inset, inset, 1.0f - inset,
                                           1.0f - inset, white(1), TOP_CORNERS);
                }
                std::array<uint32_t, 4> shown{};
                for (size_t i = 0; i < shown.size(); ++i) {
                    shown[i] = UiRender::mix(previousColors[i], targetColors[i], smoothstep(colorMix));
                }
                beatGlow(shown, w, h, radius);
                UiRender::roundRectGradientV(0.0f, 0.0f, w, h, radius, 0x08000000u, 0x4C000000u);
                return;
            }
            if (url != currentArt) {
                previousArt = currentArt;
                currentArt = url;
                artMix = previousArt.empty() ? 1.0f : 0.0f;
            }
            if (Covers::ambient(currentArt).base != 0) {
                artMix = std::min(1.0f, artMix + dt / ART_FADE);
            }
            UiRender::roundRect(0.0f, 0.0f, w, h, radius, 0xFF141418u, TOP_CORNERS);
            if (artMix < 1.0f) {
                artwork(previousArt, w, h, radius, 1.0f, backgroundClock, pulse);
            }
            artwork(currentArt, w, h, radius, smoothstep(artMix), backgroundClock, pulse);
            UiRender::blur(0.0f, 0.0f, w, h, radius, 32.0f, true, TOP_CORNERS);
            UiRender::roundRect(0.0f, 0.0f, w, h, radius, UiRender::color(0, 0, 0, 64), TOP_CORNERS);
            auto colors = Covers::ambient(currentArt).colors;
            beatGlow(colors[0] != 0 ? colors : DEFAULT_COLORS, w, h, radius);
            UiRender::roundRectGradientV(0.0f, 0.0f, w, h, radius, 0x08000000u, 0x4C000000u);
        }

        void seekBar(float x, float y, float w, bool blocked) {
            double duration = Player::duration();
            bool usable = duration > 0.0 && !blocked;
            float hitY = y - TRACK_HIT * 0.5f + TRACK * 0.5f;
            bool hovered = usable && NewUi::hit(x, hitY, w, TRACK_HIT);
            if (usable && NewUi::press(x, hitY, w, TRACK_HIT)) {
                seekDrag.active = true;
            }
            bool released = false;
            if (seekDrag.active) {
                seekDrag.value = std::clamp((NewUi::mouseX - x) / std::max(w, 1.0f), 0.0f, 1.0f);
                if (!NewUi::mouseDown) {
                    seekDrag.active = false;
                    released = true;
                }
            }
            double position = Player::position();
            float played = seekDrag.active || released
                    ? seekDrag.value
                    : (duration > 0.0 ? std::clamp((float) (position / duration), 0.0f, 1.0f) : 0.0f);
            float lit = UiState::motion("lyrics#seek", hovered || seekDrag.active ? 1.0f : 0.0f, 16.0f);
            float thickness = TRACK + (TRACK_HOVER - TRACK) * lit;
            float top = y + (TRACK - thickness) * 0.5f;
            float radius = thickness * 0.5f;
            UiRender::roundRect(x, top, w, thickness, radius, white(0.2f));
            float buffered = std::clamp(Player::buffered(), 0.0f, 1.0f);
            if (buffered > 0.0f) {
                UiRender::roundRect(x, top, std::max(thickness, w * buffered), thickness, radius, white(0.12f));
            }
            if (played > 0.0f) {
                UiRender::roundRect(x, top, std::max(thickness, w * played), thickness, radius,
                                    white(0.78f + 0.2f * lit));
            }
            if (hovered || seekDrag.active) {
                UiCursor::hand();
            }
            if (hovered && NewUi::rightClick) {
                NewUi::rightClick = false;
            }
            double shownTime = seekDrag.active ? seekDrag.value * duration : position;
            std::string elapsed = PlayerBar::clock(shownTime);
            std::string total = PlayerBar::clock(duration);
            float timeY = y + TRACK + 6.0f;
            UiRender::textLine(elapsed, x, timeY, 16.0f, white(0.55f), UiFont::MEDIUM, TIME_SIZE);
            float totalW = UiFont::width(total, UiFont::MEDIUM, TIME_SIZE);
            UiRender::textLine(total, x + w - totalW, timeY, 16.0f, white(0.55f), UiFont::MEDIUM, TIME_SIZE);
            if (released) {
                Player::seek(seekDrag.value * duration);
            }
        }

        void heart(const MusicSearch::Song& song, float cx, float cy, bool blocked) {
            if (song.id <= 0) {
                return;
            }
            bool liked = Library::likes(song.id);
            float x = cx - 15.0f;
            float y = cy - 15.0f;
            bool hovered = !blocked && NewUi::hit(x, y, 30.0f, 30.0f);
            float lit = UiState::motion("lyrics#like", hovered ? 1.0f : 0.0f, 18.0f);
            uint32_t ink = liked ? 0xFFFC3D49u : white(0.6f + 0.4f * lit);
            SvgIcon::draw(SvgIcon::Shape::Heart, cx, cy, 19.0f, ink, liked);
            if (hovered) {
                UiCursor::hand();
                Page::tooltip(liked ? "取消喜欢" : "喜欢", x, y, 30.0f, 30.0f);
                if (NewUi::rightClick) {
                    NewUi::rightClick = false;
                }
            }
            if (!blocked && NewUi::click(x, y, 30.0f, 30.0f)) {
                UiSound::request(UiSound::TICK);
                if (!Account::signedIn()) {
                    LoginDialog::open();
                } else {
                    Library::like(song.id, !liked, song.name);
                }
            }
        }

        void closeButton(bool blocked) {
            float x = 14.0f;
            float y = (MainWindow::TITLE_HEIGHT - CLOSE_SIZE) * 0.5f;
            SvgIcon::Cell cell = SvgIcon::cell(x, y, CLOSE_SIZE, 18.0f);
            MainWindow::claimTitle(cell.x, cell.y, cell.box, cell.box);
            bool hovered = !blocked && NewUi::hit(cell.x, cell.y, cell.box, cell.box);
            float lit = UiState::motion("lyrics#close", hovered ? 1.0f : 0.0f, 18.0f);
            if (lit > 0.01f) {
                UiRender::roundRect(cell.x, cell.y, cell.box, cell.box, 8.0f, white(0.12f * lit));
            }
            SvgIcon::draw(SvgIcon::Shape::ChevronDown, cell.cx, cell.cy, cell.icon, white(0.62f + 0.38f * lit));
            if (hovered) {
                UiCursor::hand();
                Page::tooltip("收起", cell.x, cell.y, cell.box, cell.box);
            }
            if (!blocked && NewUi::click(cell.x, cell.y, cell.box, cell.box)) {
                UiSound::request(UiSound::TICK);
                close();
            }
        }

        void artworkCard(const std::string& url, float x, float y, float size, float shown, float dt) {
            float k = UiRender::uiScale * UiRender::pixelScale();
            int pixels = std::max(1, (int) std::lround(size * k));
            if (url != coverUrl) {
                if (!coverUrl.empty() && Covers::texture(coverUrl, coverPixels) != 0) {
                    coverPrevious = coverUrl;
                    coverPreviousPixels = coverPixels;
                    coverMix = 0.0f;
                }
                coverUrl = url;
            }
            coverPixels = pixels;
            prefetch(pixels);
            uint32_t texture = url.empty() ? 0 : Covers::texture(url, pixels);
            uint32_t previous = coverPrevious.empty() ? 0 : Covers::texture(coverPrevious, coverPreviousPixels);
            if (texture != 0) {
                coverMix = std::min(1.0f, coverMix + dt / COVER_FADE);
            }
            float eased = smoothstep(coverMix);
            if (texture == 0 && previous == 0) {
                UiRender::roundRect(x, y, shown, shown, COVER_RADIUS, white(0.08f));
                SvgIcon::draw(SvgIcon::Shape::ListMusic, x + shown * 0.5f, y + shown * 0.5f, shown * 0.22f,
                              white(0.35f));
                return;
            }
            float saved = UiRender::alphaMul;
            if (previous != 0 && coverMix < 1.0f) {
                UiRender::roundTexture(previous, x, y, shown, shown, COVER_RADIUS, 0.0f, 0u, shown, shown);
            }
            if (texture != 0) {
                bool fading = previous != 0 && coverMix < 1.0f;
                float grow = fading ? COVER_GROW + (1.0f - COVER_GROW) * eased : 1.0f;
                float inner = shown * grow;
                float offset = (shown - inner) * 0.5f;
                UiRender::alphaMul = saved * (fading ? eased : 1.0f);
                UiRender::roundTexture(texture, x + offset, y + offset, inner, inner, COVER_RADIUS, 0.0f, 0u, inner,
                                       inner);
            }
            UiRender::alphaMul = saved;
            if (coverMix >= 1.0f) {
                coverPrevious.clear();
            }
        }

        void details(const MusicSearch::Song& song, float cx, float top, float size, bool blocked, float dt) {
            bool playing = Player::state() == Player::State::Playing || Player::waiting();
            if (LyricsAppearance::options().coverSpring) {
                coverScale.step(playing ? 1.0f : PAUSED_SCALE, COVER_STIFFNESS, COVER_DAMPING, dt);
            } else {
                coverScale = {1.0f, 0.0f};
            }
            float shown = size * coverScale.value;
            float coverX = cx - shown * 0.5f;
            float coverY = top + (size - shown) * 0.5f;
            UiRender::shadow(coverX, coverY + shown * 0.03f, shown, shown, COVER_RADIUS, shown * 0.09f, shown * 0.04f,
                             UiRender::color(0, 0, 0, 90));
            artworkCard(song.cover, coverX, coverY, size, shown, dt);
            if (!blocked && NewUi::rightClick && NewUi::hit(coverX, coverY, shown, shown)) {
                NewUi::rightClick = false;
                NewUi::closeMenu();
                MusicMenus::song(song, 0, NewUi::mouseX, NewUi::mouseY);
            }
            float left = cx - size * 0.5f;
            float textTop = top + size + COVER_GAP;
            float room = size - 36.0f;
            bool locked = Player::copyrightLocked(song);
            auto title = MusicRows::songTitle(song.name, locked, UiFont::STRONG, TITLE_SIZE, room);
            UiSelection::textLine(title, left, textTop, TITLE_H, white(locked ? 0.4f : 0.96f), UiFont::STRONG,
                                  TITLE_SIZE);
            heart(song, left + size - 14.0f, textTop + TITLE_H * 0.5f, blocked);
            if (MusicRows::linked(song.artistIds)) {
                if (MusicRows::artistLinks("lyrics#artists", song.artistNames, song.artistIds, left, textTop + TITLE_H,
                                           ARTIST_H, size, ARTIST_SIZE, white(0.6f), white(0.95f), blocked)) {
                    close();
                }
            } else {
                std::string artist = UiFont::fitEnd(song.artists, UiFont::MEDIUM, ARTIST_SIZE, size);
                UiSelection::textLine(artist, left, textTop + TITLE_H, ARTIST_H, white(0.6f), UiFont::MEDIUM, ARTIST_SIZE);
            }
            float seekY = textTop + TITLE_H + ARTIST_H + SEEK_GAP;
            seekBar(left, seekY, size, blocked);
            float controlsY = seekY + TRACK + TIME_H + CONTROLS_GAP + CONTROLS_H * 0.5f;
            PlayerBar::controls("lyrics", cx, controlsY, blocked, white(0.72f), white(1.0f));
            if (!blocked && NewUi::rightClick &&
                NewUi::hit(cx - CONTROLS_HALF, controlsY - CONTROLS_H * 0.5f, CONTROLS_HALF * 2.0f, CONTROLS_H)) {
                NewUi::rightClick = false;
            }
            if (Lyrics::state() == Lyrics::State::Failed) {
                const std::string text = "歌词加载失败 点此重试";
                float textW = UiFont::width(text, UiFont::MEDIUM, TIME_SIZE);
                float tx = cx - textW * 0.5f;
                float ty = controlsY + CONTROLS_H * 0.5f + 12.0f;
                bool hovered = !blocked && NewUi::hit(tx, ty, textW, 18.0f);
                UiRender::textLine(text, tx, ty, 18.0f, white(hovered ? 0.85f : 0.5f), UiFont::MEDIUM, TIME_SIZE);
                if (hovered) {
                    UiCursor::hand();
                    if (NewUi::rightClick) {
                        NewUi::rightClick = false;
                    }
                }
                if (!blocked && NewUi::click(tx, ty, textW, 18.0f)) {
                    Lyrics::retry();
                }
            }
        }

        void dock(const MusicSearch::Song& song, float w, float h, bool blocked) {
            float seekY = h - DOCK_SEEK;
            seekBar(MARGIN, seekY, w - MARGIN * 2.0f, blocked);
            float cy = h - DOCK_ROW;
            float room = std::max(120.0f, w * 0.5f - MARGIN - 150.0f);
            bool locked = Player::copyrightLocked(song);
            auto title = MusicRows::songTitle(song.name, locked, UiFont::STRONG, DOCK_TITLE, room - 40.0f);
            float titleW = UiFont::width(title, UiFont::STRONG, DOCK_TITLE);
            UiSelection::textLine(title, MARGIN, cy - 21.0f, 22.0f, white(locked ? 0.4f : 0.96f), UiFont::STRONG,
                                  DOCK_TITLE);
            heart(song, MARGIN + titleW + 22.0f, cy - 10.0f, blocked);
            if (MusicRows::linked(song.artistIds)) {
                if (MusicRows::artistLinks("lyrics#dockArtists", song.artistNames, song.artistIds, MARGIN, cy + 1.0f,
                                           20.0f, room, DOCK_ARTIST, white(0.6f), white(0.95f), blocked)) {
                    close();
                }
            } else {
                std::string artist = UiFont::fitEnd(song.artists, UiFont::MEDIUM, DOCK_ARTIST, room);
                UiSelection::textLine(artist, MARGIN, cy + 1.0f, 20.0f, white(0.6f), UiFont::MEDIUM, DOCK_ARTIST);
            }
            PlayerBar::controls("lyrics", w * 0.5f, cy, blocked, white(0.72f), white(1.0f));
            if (!blocked && NewUi::rightClick &&
                NewUi::hit(w * 0.5f - CONTROLS_HALF, cy - CONTROLS_H * 0.5f, CONTROLS_HALF * 2.0f, CONTROLS_H)) {
                NewUi::rightClick = false;
            }
            LyricsView::railRow(w - MARGIN + 6.0f, cy, blocked);
        }

        float detailsHeight(float size) {
            return size + COVER_GAP + TITLE_H + ARTIST_H + SEEK_GAP + TRACK + TIME_H + CONTROLS_GAP + CONTROLS_H;
        }

    }

    void backdrop(const std::string& url, float w, float h, float time) {
        UiRender::rect(0.0f, 0.0f, w, h, 0xFF141418u);
        artwork(url, w, h, 0.0f, 1.0f, time, 0.0f);
        UiRender::blur(0.0f, 0.0f, w, h, 0.0f, 32.0f, true);
        UiRender::rect(0.0f, 0.0f, w, h, 0x40000000u);
        UiRender::roundRectGradientV(0.0f, 0.0f, w, h, 0.0f, 0x08000000u, 0x4C000000u);
    }

    void open() {
        if (Player::current() == nullptr) {
            return;
        }
        if (!wanted) {
            LyricsView::reset();
        }
        wanted = true;
        QueuePanel::close();
        VolumePopup::close();
        PlayerBar::closeOverflow();
        NewUi::closeMenu();
        UiInput::focused.clear();
    }

    void close() {
        wanted = false;
        NewUi::closeMenu();
    }

    void shutdown() {
        if (fluidTexture) {
            GLuint texture = fluidTexture;
            UiGL::DeleteTextures(1, &texture);
            fluidTexture = 0;
        }
    }

    namespace {
        MenuItems appearanceItems() {
            using namespace LyricsAppearance;
            MenuItems items;
            auto effectItem = [](const Effect& effect) {
                return ActionMenuItem::make(effect.label, 0,
                                            [effect] { setEffect(effect, !(options().*effect.value)); })
                        ->checkedIf([effect] { return options().*effect.value; })
                        ->keepOpen();
            };
            MenuItems backgrounds;
            for (const auto& [mode, label] : {std::pair{Background::Classic, "封面模糊"},
                                              std::pair{Background::Fluid, "流体配色"},
                                              std::pair{Background::Solid, "纯色"}}) {
                backgrounds.push_back(ActionMenuItem::make(label, 0, [mode] {
                                          setBackground(mode);
                                      })->checkedIf([mode] {
                                            return options().background == mode;
                                        })->keepOpen());
            }
            backgrounds.push_back(std::make_shared<SeparatorMenuItem>());
            MenuItems lyrics;
            for (const auto& [motion, label] : {std::pair{false, "滚动歌词"}, std::pair{true, "动态歌词"}}) {
                lyrics.push_back(ActionMenuItem::make(label, 0, [motion] {
                                     LyricsView::setMotion(motion);
                                 })->checkedIf([motion] {
                                       return LyricsView::motion() == motion;
                                   })->keepOpen());
            }
            lyrics.push_back(std::make_shared<SeparatorMenuItem>());
            for (const auto& effect : effects) {
                if (effect.part == Part::Background) {
                    backgrounds.push_back(effectItem(effect));
                } else if (effect.part == Part::Lyrics) {
                    lyrics.push_back(effectItem(effect)->enabledIf([] { return !LyricsView::motion(); }));
                }
            }
            items.push_back(ActionMenuItem::make("背景", Icon::PALETTE)->nest(backgrounds));
            items.push_back(ActionMenuItem::make("歌词", Icon::LYRICS)->nest(lyrics));
            for (const auto& effect : effects) {
                if (effect.part == Part::Cover) {
                    items.push_back(effectItem(effect));
                }
            }
            return items;
        }

        void appearanceButton(bool blocked) {
            float y = (MainWindow::TITLE_HEIGHT - CLOSE_SIZE) * 0.5f;
            auto cell = SvgIcon::cell(50.0f, y, CLOSE_SIZE, 16.0f);
            MainWindow::claimTitle(cell.x, cell.y, cell.box, cell.box);
            constexpr auto owner = "lyrics#appearance";
            bool hovered = !blocked && NewUi::hit(cell.x, cell.y, cell.box, cell.box);
            float lit = UiState::motion(owner, hovered || NewUi::menuOwner == owner ? 1.0f : 0.0f, 18.0f);
            if (lit > 0.01f) {
                UiRender::roundRect(cell.x, cell.y, cell.box, cell.box, 8.0f, white(0.12f * lit));
            }
            SvgIcon::draw(SvgIcon::Shape::Settings, cell.cx, cell.cy, cell.icon, white(0.62f + 0.38f * lit));
            if (hovered) {
                UiCursor::hand();
                Page::tooltip("全屏播放器样式", cell.x, cell.y, cell.box, cell.box);
            }
            if (!blocked && NewUi::click(cell.x, cell.y, cell.box, cell.box)) {
                UiSound::request(UiSound::TICK);
                NewUi::openMenu(owner, appearanceItems, cell.x, cell.y + cell.box + 6.0f, 198.0f);
            }
        }
    }

    void toggle() {
        if (wanted) {
            close();
        } else {
            open();
        }
    }

    bool isOpen() {
        return wanted;
    }

    void update() {
        float dt = std::clamp(UiRender::deltaTime(), 0.0f, 0.05f);
        if (Player::current() == nullptr) {
            wanted = false;
        }
        if (wanted != heading) {
            heading = wanted;
            sheetFrom = sheet;
            sheetPhase = 0.0f;
        }
        if (sheetPhase < 1.0f) {
            sheetPhase = std::min(1.0f, sheetPhase + dt / (heading ? OPEN_TIME : CLOSE_TIME));
        }
        float inverse = 1.0f - sheetPhase;
        float eased = heading ? 1.0f - inverse * inverse * inverse * inverse : smoothstep(sheetPhase);
        sheet = sheetFrom + ((heading ? 1.0f : 0.0f) - sheetFrom) * eased;
        if (sheet > 0.0f && Player::current() != nullptr) {
            UiState::keepLive();
        } else if (wanted || sheet > 0.0f) {
            UiState::keepAnimating();
        }
    }

    float progress() {
        return std::clamp(sheet, 0.0f, 1.0f);
    }

    bool covering() {
        return wanted && sheetPhase >= 1.0f && sheet >= 0.999f;
    }

    void draw() {
        float shownOpen = progress();
        const MusicSearch::Song* song = Player::current();
        if (shownOpen <= 0.0f || song == nullptr) {
            return;
        }
        float dt = std::clamp(UiRender::deltaTime(), 0.0f, 0.05f);
        clock += dt;
        float w = MainWindow::width();
        float h = MainWindow::height();
        float savedOffset = UiRender::offsetY;
        float savedAlpha = UiRender::alphaMul;
        UiRender::roundRect(0.0f, 0.0f, w, h, MainWindow::cornerRadius,
                            UiRender::color(0, 0, 0, (int) std::lround(255.0f * SCRIM * shownOpen)));
        UiRender::offsetY = savedOffset + (1.0f - shownOpen) * h * UiRender::uiScale;
        float settle = std::clamp((1.0f - shownOpen) * SHEET_SETTLE, 0.0f, 1.0f);
        float sheet = std::max(SHEET_RADIUS, MainWindow::cornerRadius);
        float radius = MainWindow::cornerRadius + (sheet - MainWindow::cornerRadius) * settle;
        if (shownOpen < 0.999f) {
            UiRender::shadow(0.0f, 0.0f, w, h, radius, 36.0f, -8.0f, UiRender::color(0, 0, 0, 110));
        }
        bool blocked = !wanted || shownOpen < 0.97f;

        background(song->cover, w, h, radius, dt);

        Lyrics::State state = Lyrics::state();
        bool lyrics = state == Lyrics::State::Ready || state == Lyrics::State::Loading;
        split = approach(split, lyrics ? 1.0f : 0.0f, 6.0f, dt);
        float leftW = std::clamp(w * 0.42f, 320.0f, 600.0f);
        float columnCx = (MARGIN + leftW) * 0.5f;
        float cx = w * 0.5f + (columnCx - w * 0.5f) * split;
        float available = h - MainWindow::TITLE_HEIGHT - 40.0f;
        float size = (leftW - MARGIN) * 0.8f * (1.0f + 0.12f * (1.0f - split));
        size = std::clamp(std::min(size, available - detailsHeight(0.0f)), 140.0f, 480.0f);
        float groupH = detailsHeight(size);
        float top = std::max(MainWindow::TITLE_HEIGHT + 4.0f, (h - groupH) * 0.5f);
        stage = approach(stage, LyricsView::staged() ? 1.0f : 0.0f, 9.0f, dt);
        float eased = smoothstep(stage);
        bool transitioning = eased > 0.001f && eased < 0.999f;
        float pageAlpha = UiRender::alphaMul;
        if (eased < 0.999f) {
            UiRender::alphaMul = pageAlpha * (1.0f - eased);
            details(*song, cx, top, size, blocked || eased > 0.5f, dt);
            UiRender::alphaMul = pageAlpha;
        }
        if (eased > 0.001f) {
            UiRender::alphaMul = pageAlpha * eased;
            dock(*song, w, h, blocked || eased < 0.5f);
            UiRender::alphaMul = pageAlpha;
        }

        float viewY = MainWindow::TITLE_HEIGHT + 6.0f;
        float viewX = (leftW + 28.0f) + (MARGIN - (leftW + 28.0f)) * eased;
        float viewW = w - viewX - MARGIN;
        float viewH = h - viewY - 26.0f - (DOCK_SEEK - 10.0f) * eased;
        if (split > 0.01f) {
            LyricsView::draw(viewX, viewY, viewW, viewH, split, blocked);
        }
        closeButton(blocked);
        appearanceButton(blocked);
        if (!blocked && !transitioning && !seekDrag.active && NewUi::rightClick &&
            NewUi::hit(0.0f, MainWindow::TITLE_HEIGHT, w, h - MainWindow::TITLE_HEIGHT)) {
            NewUi::rightClick = false;
            NewUi::closeMenu();
            NewUi::openMenu("menu#lyricsPage", appearanceItems, NewUi::mouseX, NewUi::mouseY, 198.0f);
        }
        UiRender::offsetY = savedOffset;
        UiRender::alphaMul = savedAlpha;
    }
}
