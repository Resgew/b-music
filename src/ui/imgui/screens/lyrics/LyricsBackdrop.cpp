#include "ui/imgui/screens/lyrics/LyricsBackdrop.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/screens/lyrics/LyricsFeed.h"
#include "ui/imgui/screens/shell/Covers.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>

namespace LyricsBackdrop {

    namespace {
        constexpr float BEAT_FALL = 6.0f;
        constexpr unsigned BEATS_PER_BAR = 4;
        constexpr float BEAT_ZOOM = 0.08f;
        constexpr float BEAT_GLOW = 0.12f;
        constexpr double BEAT_WINDOW_MS = 150.0;
        constexpr float ART_FADE = 0.8f;
        constexpr double PITCH_REACH = 0.17;
        constexpr double TUNE_REACH = 0.3;
        constexpr int WORD_LEAD_MS = 60;
        constexpr int WORD_TAIL_MS = 140;
        constexpr int LINE_MS = 4000;
        constexpr float LINE_VOICE = 0.85f;
        constexpr float TUNE_VOICE = 0.7f;
        constexpr float TUNE_LEVEL = 0.2f;
        constexpr float LOUD_SPEED = 2.5f;
        constexpr float LOUD_FADE = 0.012f;
        constexpr float LOUD_FLOOR = 0.003f;
        constexpr float LOUD_START = 0.16f;
        constexpr float LOUD_SPAN = 3.0f;
        constexpr float BLOBS[3][5] = {{0.22f, 0.24f, 0.95f, 0.13f, 0.0f},
                                       {0.78f, 0.74f, 1.05f, 0.11f, 2.1f},
                                       {0.62f, 0.2f, 0.8f, 0.17f, 4.2f}};
        constexpr std::array<uint32_t, 4> DEFAULT_COLORS = {0xFF394652u, 0xFF48364Cu, 0xFF41534Du, 0xFF523D3Bu};

        uint32_t white(float alpha) {
            int a = (int) std::lround(std::clamp(alpha, 0.0f, 1.0f) * 255.0f);
            return ((uint32_t) a << 24) | 0x00FFFFFFu;
        }

        float smoothstep(float t) {
            t = std::clamp(t, 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }

        float approach(float value, float target, float speed, float dt) {
            return target + (value - target) * std::exp(-speed * dt);
        }

        void blob(uint32_t texture, float cx, float cy, float size, float w, float h, float radius, int sides,
                  uint32_t tint) {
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
                                   (iy0 - y0) / size, (ix1 - x0) / size, (iy1 - y0) / size, tint, corners & sides);
        }

        void artwork(const std::string& url, float w, float h, float radius, int corners, float alpha, float clock,
                     float beat) {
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
                                   centerU + spanU * 0.5f, centerV + spanV * 0.5f, white(alpha), corners);
            float big = std::max(w, h);
            for (int i = 0; i < Covers::BLOB_COUNT; i++) {
                const float* motion = BLOBS[i];
                float t = clock * motion[3] + motion[4];
                float cx = w * (0.5f + (motion[0] - 0.5f + 0.09f * std::sin(t)) * grow);
                float cy = h * (0.5f + (motion[1] - 0.5f + 0.08f * std::cos(t * 0.8f)) * grow);
                float size = big * motion[2] * (1.0f + 0.08f * std::sin(t * 1.3f)) * grow;
                blob(art.blobs[i], cx, cy, size, w, h, radius, corners, white(alpha * 0.92f));
            }
        }

        void glow(const std::array<uint32_t, 4>& colors, float w, float h, float radius, int corners, float pulse) {
            if (pulse <= 0.002f) {
                return;
            }
            uint32_t light = colors[0];
            unsigned best = 0;
            for (uint32_t color : colors) {
                unsigned sum = ((color >> 16) & 255) + ((color >> 8) & 255) + (color & 255);
                if (sum >= best) {
                    best = sum;
                    light = color;
                }
            }
            light = UiRender::mix(light, 0xFFFFFFFFu, 0.5f);
            UiRender::roundRect(0.0f, 0.0f, w, h, radius,
                                UiRender::color((int) ((light >> 16) & 255), (int) ((light >> 8) & 255),
                                                (int) (light & 255), (int) (255.0f * BEAT_GLOW * pulse)),
                                corners);
        }

        FluidBackground::Beat follow(Scene& scene, const Source& source, const LyricsAppearance::Options& options) {
            bool playing = options.pulse && source.playing;
            const AudioPulse::Frame& heard = source.heard;
            bool onset = heard.beats != scene.beatSeen;
            scene.beatSeen = heard.beats;
            FluidBackground::Beat cue;
            float loud = 0.65f + 0.35f * std::clamp(heard.level, 0.0f, 1.0f);
            if (options.pulse && source.beats != nullptr && !source.beats->empty()) {
                const std::vector<SongBeats::Beat>& grid = *source.beats;
                double ms = source.position * 1000.0;
                auto after = std::upper_bound(grid.begin(), grid.end(), ms, [](double value, const SongBeats::Beat& beat) {
                    return value < beat.ms;
                });
                std::ptrdiff_t now = (after - grid.begin()) - 1;
                bool fresh = source.song == scene.gridSong && now > scene.gridBeat && now - scene.gridBeat <= 2 &&
                        now >= 0 && ms - grid[(size_t) now].ms < BEAT_WINDOW_MS;
                if (fresh && playing && grid[(size_t) now].downbeat) {
                    scene.kick = 1.0f;
                    cue.hit = true;
                    cue.strength = loud;
                }
                auto next = std::find_if(after, grid.end(), [](const SongBeats::Beat& beat) { return beat.downbeat; });
                auto last = std::find_if(std::make_reverse_iterator(after), grid.rend(),
                                         [](const SongBeats::Beat& beat) { return beat.downbeat; });
                if (playing && next != grid.end()) {
                    double rate = std::max(0.1, source.speed) * 1000.0;
                    cue.ahead = (float) ((next->ms - ms) / rate);
                    if (last != grid.rend()) {
                        scene.barSeconds = (float) ((next->ms - last->ms) / rate);
                    }
                }
                scene.gridSong = source.song;
                scene.gridBeat = now;
            } else {
                scene.gridSong = 0;
                scene.gridBeat = -1;
                if (onset && playing && ++scene.heardBeats % BEATS_PER_BAR == 0) {
                    scene.kick = std::max(scene.kick, heard.strength);
                    cue.hit = true;
                    cue.strength = heard.strength * loud;
                }
                if (heard.tempo > 0.0f) {
                    scene.barSeconds = 60.0f * (float) BEATS_PER_BAR / heard.tempo;
                }
            }
            cue.bar = scene.barSeconds;
            return cue;
        }
    }

    namespace {
        float sung(const Lyrics::Line& line, int ms) {
            if (line.credit || line.interlude || ms < line.start - WORD_LEAD_MS) {
                return 0.0f;
            }
            if (line.words.empty()) {
                int span = line.duration > 0 ? std::min(line.duration, LINE_MS * 2) : LINE_MS;
                return !line.text.empty() && ms < line.start + span ? LINE_VOICE : 0.0f;
            }
            bool active = std::any_of(line.words.begin(), line.words.end(), [ms](const Lyrics::Word& word) {
                return ms >= word.start - WORD_LEAD_MS && ms < word.start + word.duration + WORD_TAIL_MS;
            });
            return active ? 1.0f : 0.0f;
        }

        void listen(FluidBackground::Cue& cue, const Source& source) {
            const std::vector<Lyrics::Line>& lines = LyricsFeed::lines();
            bool known = LyricsFeed::song() == source.song && LyricsFeed::synced() && lines.size() > 1;
            if (known) {
                int ms = (int) (source.position * 1000.0);
                auto after = std::upper_bound(
                        lines.begin(), lines.end(), ms + WORD_LEAD_MS,
                        [](int value, const Lyrics::Line& line) { return value < line.start; });
                for (int back = 0; back < 3 && after != lines.begin(); back++) {
                    --after;
                    cue.singing = std::max(cue.singing, sung(*after, ms));
                }
            } else if (source.heard.level > TUNE_LEVEL) {
                cue.singing = TUNE_VOICE;
            }
            double reach = known ? PITCH_REACH : TUNE_REACH;
            float note = 0.0f;
            if (cue.singing > 0.0f && LyricsFeed::pitch(source.position - reach, source.position + reach, note)) {
                cue.note = note;
            }
        }

        float loudnessSwell(Scene& scene, const Source& source) {
            float loud = source.heard.loudness;
            if (source.song != scene.loudSong) {
                scene.loudSong = source.song;
                scene.loudness = loud;
                scene.loudest = LOUD_START;
            }
            scene.loudness = approach(scene.loudness, loud, LOUD_SPEED, source.delta);
            scene.loudest = std::max({scene.loudness, scene.loudest * std::exp(-LOUD_FADE * source.delta), LOUD_FLOOR});
            float below = 20.0f * std::log10(std::max(scene.loudness, 1e-5f) / scene.loudest);
            return std::clamp(1.0f + below / LOUD_SPAN, -1.0f, 1.0f);
        }
    }

    void draw(Scene& scene, const Source& source, const LyricsAppearance::Options& options, float w, float h,
              float radius, int corners) {
        float dt = source.delta;
        if (options.motion) {
            scene.clock += dt;
        }
        FluidBackground::Cue cue;
        cue.beat = follow(scene, source, options);
        scene.kick = options.pulse ? approach(scene.kick, 0.0f, BEAT_FALL, dt) : 0.0f;
        scene.pulse =
                options.pulse ? approach(scene.pulse, scene.kick, scene.kick > scene.pulse ? 30.0f : 10.0f, dt) : 0.0f;
        if (options.background == LyricsAppearance::Background::Solid) {
            UiRender::roundRect(0.0f, 0.0f, w, h, radius, UiRender::mix(0xFF141418u, 0xFF323237u, scene.pulse),
                                corners);
            return;
        }
        if (options.background == LyricsAppearance::Background::Fluid) {
            if (options.voice && source.playing) {
                listen(cue, source);
            }
            if (options.glint && source.playing) {
                cue.treble = std::pow(std::clamp(source.heard.bands[AudioPulse::BANDS - 1], 0.0f, 1.0f), 1.5f);
            }
            if (options.swell && source.playing) {
                cue.swell = loudnessSwell(scene, source);
            }
            FluidBackground::draw(scene.fluid, source.cover, w, h, radius, corners, dt, options.motion, cue);
            UiRender::roundRectGradientV(0.0f, 0.0f, w, h, radius, 0x08000000u, 0x4C000000u);
            return;
        }
        if (source.cover != scene.art) {
            scene.previousArt = scene.art;
            scene.art = source.cover;
            scene.artMix = scene.previousArt.empty() ? 1.0f : 0.0f;
        }
        Covers::Ambient art = Covers::ambient(scene.art);
        if (art.base != 0) {
            scene.artMix = std::min(1.0f, scene.artMix + dt / ART_FADE);
        }
        UiRender::roundRect(0.0f, 0.0f, w, h, radius, 0xFF141418u, corners);
        if (scene.artMix < 1.0f) {
            artwork(scene.previousArt, w, h, radius, corners, 1.0f, scene.clock, scene.pulse);
        }
        artwork(scene.art, w, h, radius, corners, smoothstep(scene.artMix), scene.clock, scene.pulse);
        UiRender::blur(0.0f, 0.0f, w, h, radius, 32.0f, true, corners);
        UiRender::roundRect(0.0f, 0.0f, w, h, radius, UiRender::color(0, 0, 0, 64), corners);
        glow(art.colors[0] != 0 ? art.colors : DEFAULT_COLORS, w, h, radius, corners, scene.pulse);
        UiRender::roundRectGradientV(0.0f, 0.0f, w, h, radius, 0x08000000u, 0x4C000000u);
    }
}
