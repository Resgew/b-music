#include "ui/imgui/screens/lyrics/FluidBackground.h"
#include "ui/imgui/gl/ShaderUtil.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/screens/shell/Covers.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace FluidBackground {

    namespace {
        constexpr const char* SOURCE = R"GLSL(
uniform vec4 u_params[4];

vec2 rand2(vec2 p) {
    vec3 q = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
    q += dot(q, q.yzx + 33.33);
    return fract((q.xx + q.yz) * q.zy);
}

float strand(vec2 p) {
    vec2 i = floor(p);
    vec2 f = p - i;
    f = f * f * (3.0 - 2.0 * f);
    float top = mod(i.y, 256.0);
    float bottom = mod(i.y + 1.0, 256.0);
    float a = rand2(vec2(i.x, top)).x;
    float b = rand2(vec2(i.x + 1.0, top)).x;
    float c = rand2(vec2(i.x, bottom)).x;
    float d = rand2(vec2(i.x + 1.0, bottom)).x;
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y) - 0.5;
}

vec2 fold(vec2 p, float t, float amount) {
    p += amount * 0.34 * vec2(sin(1.7 * p.y + 0.31 * t + 0.6), cos(1.5 * p.x - 0.26 * t + 1.9));
    p += amount * 0.21 * vec2(sin(3.1 * p.y - 0.37 * t + 2.4), cos(2.8 * p.x + 0.33 * t + 0.3));
    p += amount * 0.11 * vec2(sin(5.9 * p.y + 0.46 * t + 4.1), cos(5.3 * p.x - 0.43 * t + 5.2));
    return p;
}

vec3 mesh(vec2 q, float t) {
    const vec2 home[6] = vec2[6](vec2(-1.25, -0.62), vec2(0.05, -0.78), vec2(1.28, -0.5),
                                 vec2(-1.1, 0.7), vec2(0.15, 0.6), vec2(1.2, 0.74));
    vec3 sum = vec3(0.0);
    float total = 0.0;
    for (int i = 0; i < 6; i++) {
        float k = float(i);
        vec2 at = home[i] + 0.3 * vec2(sin(0.21 * t + k * 2.1), cos(0.18 * t + k * 1.7));
        vec2 d = q - at;
        float w = exp(-3.6 * dot(d, d));
        vec3 c = u_tokens[i].rgb;
        sum += c * c * w;
        total += w;
    }
    return sum / max(total, 1e-5);
}

float glint(vec2 at, float t) {
    vec2 r = rand2(floor(at) + 71.0);
    return smoothstep(0.986, 0.998, r.y) * pow(0.5 + 0.5 * sin(60.0 * r.x + 7.0 * t), 4.0);
}

vec4 effect(vec2 uv, vec2 pos) {
    float voice = u_params[1].y;
    float rise = u_params[1].z;
    float sheen = u_params[3].x;
    float swell = u_params[3].y;
    float t = u_params[0].x;
    float hit = u_params[0].y;
    float gather = u_params[0].z;
    float size = u_params[0].w;
    float slip = u_params[1].x;
    float phase = u_params[2].x;
    float travel = u_params[2].w;
    vec2 p = (uv - 0.5) * 2.0;
    p.x *= u_size.x / max(u_size.y, 1.0);
    p *= 1.0 - 0.05 * hit + 0.02 * gather;

    vec2 drift = vec2(1.0, 0.35) + 0.8 * vec2(sin(1.3 * p.y + 0.2 * t), cos(1.1 * p.x - 0.17 * t));
    float later = fract(phase + 0.5);
    float blend = abs(phase * 2.0 - 1.0);
    vec2 one = rand2(floor((pos - drift * travel * (phase - 0.5)) / size));
    vec2 two = rand2(floor((pos - drift * travel * (later - 0.5)) / size) + 37.0);
    vec2 grain = (mix(one, two, blend) - 0.5) / sqrt(blend * blend + (1.0 - blend) * (1.0 - blend));

    float scatter = 0.06 + 0.035 * hit;
    vec2 loose = p + grain * scatter;
    vec2 q = fold(loose, t, 1.0 + 0.22 * hit + 0.16 * rise);
    q += vec2(0.824, 0.567) * rise * (0.24 + 0.09 * sin(1.6 * q.x - 2.3 * q.y + 0.2 * t));
    float bend = 2.2 * q.y + 1.1 * sin(1.9 * q.y - 0.2 * t);
    float layers = sin(3.1 * (3.2 * q.x + bend) + 1.3 * sin(1.3 * q.x - 2.1 * q.y));
    layers /= sqrt(0.3 + layers * layers);
    q += vec2(0.567, -0.824) * layers * slip * 0.2;
    vec3 color = mesh(q, t);

    float across = 3.2 * q.x + 2.2 * q.y + 1.1 * sin(1.9 * q.y - 0.2 * t);
    float along = 2.2 * q.x - 3.2 * q.y;
    float dune = sin(across);
    float layer = strand(vec2(across * 6.5, along * 0.55 - u_params[2].y));
    layer += 0.5 * strand(vec2(across * 15.0 + 9.0, along * 0.9 - u_params[2].z));
    float light = 0.36 * smoothstep(0.3, 1.0, dune) - 0.32 * smoothstep(0.2, 1.0, -dune);
    light += layer * (0.26 + 0.2 * hit);
    light += 0.24 * hit - 0.08 * gather + 0.3 * layers * slip + 0.15 * swell;
    light += voice * (0.2 * smoothstep(-0.2, 1.0, dune) - 0.04) + 0.12 * rise;
    light += 0.3 * grain.x;
    color *= max(0.05, 1.0 + light);
    float gray = dot(color, vec3(0.2126, 0.7152, 0.0722));
    color = max(vec3(0.0), mix(vec3(gray), color, 1.12 + 0.1 * hit + 0.18 * swell + 0.08 * voice));
    if (sheen > 0.001) {
        float spark = glint((pos - drift * travel * (phase - 0.5)) / (size * 1.7), t) * (1.0 - blend);
        spark += glint((pos - drift * travel * (later - 0.5)) / (size * 1.7) + 19.0, t) * blend;
        color += spark * sheen * (color * 5.0 + 0.12) * (0.55 + 0.45 * smoothstep(-0.4, 0.8, dune));
    }
    return vec4(sqrt(min(color, vec3(1.0))), 1.0);
}
)GLSL";

        constexpr CoverPalette::Colors PLAIN = {0xFF3B4A5Au, 0xFF6A5670u, 0xFF4C6560u,
                                                0xFF8A7F86u, 0xFF2B3038u, 0xFF75605Au};
        constexpr float COLOR_FADE = 0.8f;
        constexpr double FLOW_TURN = 628.318530717958648;
        constexpr double FLOW_LOOP = 256.0;
        constexpr double GRAIN_RATE = 0.4;
        constexpr double SLOW_LAYER = 0.5;
        constexpr double FAST_LAYER = 0.9;
        constexpr float GRAIN_PIXELS = 0.9f;
        constexpr float GRAIN_MIN = 1.25f;
        constexpr float GRAIN_MAX = 2.4f;
        constexpr float VIDEO_GRAIN_PIXELS = 1.34f;
        constexpr float VIDEO_GRAIN_MIN = 1.6f;
        constexpr float VIDEO_GRAIN_MAX = 2.7f;
        constexpr float GRAIN_TRAVEL = 44.0f;
        constexpr float RUSH = 5.0f;
        constexpr float ATTACK = 38.0f;
        constexpr float RELEASE = 12.0f;
        constexpr float LEAD_IN = 14.0f;
        constexpr float LEAD_OUT = 32.0f;
        constexpr float SWING_DAMPING = 0.38f;
        constexpr float SWING_PEAK = 0.62f;
        constexpr float SWING_PULL = 0.16f;
        constexpr float STEP = 1.0f / 240.0f;
        constexpr float NOTE_SPAN = 8.0f;
        constexpr float RISE_RATE = 6.5f;
        constexpr float REST_RATE = 2.5f;
        constexpr float CENTRE_SPEED = 0.12f;
        constexpr float VOICE_RISE = 4.0f;
        constexpr float VOICE_FALL = 1.6f;
        constexpr float SHEEN_RISE = 45.0f;
        constexpr float SHEEN_FALL = 6.0f;
        constexpr float SWELL_SPEED = 2.0f;
        constexpr float SWELL_FLOW = 0.7f;
        constexpr float BUDGET_MS = 4.0f;
        constexpr int OVER_FRAMES = 30;

        int seenSamples = 0;
        int overBudget = 0;
        bool halfRes = false;

        float ease(float t) {
            t = std::clamp(t, 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }

        float follow(float value, float goal, float speed, float dt) {
            return goal + (value - goal) * std::exp(-speed * dt);
        }

        CoverPalette::Colors blended(const Scene& scene) {
            CoverPalette::Colors out{};
            for (size_t i = 0; i < out.size(); i++) {
                out[i] = UiRender::mix(scene.previous[i], scene.target[i], ease(scene.colorMix));
            }
            return out;
        }

        void recolor(Scene& scene, const std::string& url, float dt) {
            CoverPalette::Colors wanted = url.empty() ? PLAIN : Covers::ambient(url).palette;
            if (!scene.started) {
                scene.started = true;
                scene.target = wanted[0] != 0 ? wanted : PLAIN;
                scene.previous = scene.target;
            }
            if (wanted[0] != 0 && wanted != scene.target) {
                scene.previous = blended(scene);
                scene.target = wanted;
                scene.colorMix = 0.0f;
            }
            scene.colorMix = std::min(1.0f, scene.colorMix + dt / COLOR_FADE);
        }

        void sing(Scene& scene, float dt, const Cue& cue) {
            bool singing = cue.singing > 0.0f;
            if (singing && cue.note > 0.0f) {
                if (scene.centre <= 0.0f) {
                    scene.centre = cue.note;
                }
                scene.centre = follow(scene.centre, cue.note, CENTRE_SPEED, dt);
                scene.lift = std::tanh((cue.note - scene.centre) / NOTE_SPAN);
            }
            float goal = singing ? scene.lift : 0.0f;
            float rate = singing ? RISE_RATE : REST_RATE;
            for (float rest = dt; rest > 0.0f; rest -= STEP) {
                float slice = std::min(rest, STEP);
                scene.riseSpeed += (rate * rate * (goal - scene.rise) - 2.0f * rate * scene.riseSpeed) * slice;
                scene.rise += scene.riseSpeed * slice;
            }
            scene.voice = follow(scene.voice, cue.singing, cue.singing > scene.voice ? VOICE_RISE : VOICE_FALL, dt);
            scene.sheen = follow(scene.sheen, cue.treble, cue.treble > scene.sheen ? SHEEN_RISE : SHEEN_FALL, dt);
            scene.swell = follow(scene.swell, cue.swell, SWELL_SPEED, dt);
        }

        void advance(Scene& scene, float dt, bool flowing, const Beat& beat) {
            if (beat.hit) {
                float strength = std::clamp(beat.strength, 0.0f, 1.0f);
                scene.kick = std::max(scene.kick, strength);
                scene.fall = std::clamp(beat.bar * 0.2f, 0.2f, 0.45f);
                scene.swingRate = std::clamp(22.0f / std::max(0.1f, beat.bar), 9.0f, 15.0f);
                scene.swingSpeed += scene.side * strength * scene.swingRate / SWING_PEAK;
                scene.side = -scene.side;
            }
            scene.kick *= std::exp(-dt / scene.fall);
            scene.hit = follow(scene.hit, scene.kick, scene.kick > scene.hit ? ATTACK : RELEASE, dt);
            float lead = std::clamp(beat.bar * 0.2f, 0.15f, 0.36f);
            float pull = beat.ahead >= 0.0f ? ease(1.0f - beat.ahead / lead) : 0.0f;
            scene.gather = follow(scene.gather, pull, pull > scene.gather ? LEAD_IN : LEAD_OUT, dt);
            for (float rest = dt; rest > 0.0f; rest -= STEP) {
                float slice = std::min(rest, STEP);
                float pullBack = scene.swingRate * scene.swingRate * scene.swing;
                float drag = 2.0f * SWING_DAMPING * scene.swingRate * scene.swingSpeed;
                scene.swingSpeed -= (pullBack + drag) * slice;
                scene.swing += scene.swingSpeed * slice;
            }
            if (flowing) {
                scene.flow += (double) dt * (double) (1.0f + SWELL_FLOW * scene.swell + RUSH * scene.hit);
            }
        }

        void watchCost(const ShaderUtil::CustomInfo& info) {
            if (halfRes || info.samples == seenSamples) {
                return;
            }
            seenSamples = info.samples;
            overBudget = info.gpuMs > BUDGET_MS ? overBudget + 1 : 0;
            halfRes = overBudget >= OVER_FRAMES;
        }
    }

    void draw(Scene& scene, const std::string& url, float w, float h, float radius, int corners, float dt,
              bool flowing, const Cue& cue) {
        static const int live = ShaderUtil::customSlot("builtin#fluid", SOURCE);
        static const int video = ShaderUtil::customSlot("builtin#fluid#video", SOURCE);
        int slot = scene.video ? video : live;
        recolor(scene, url, dt);
        sing(scene, dt, cue);
        advance(scene, dt, flowing, cue.beat);
        CoverPalette::Colors colors = blended(scene);
        UiRender::roundRect(0.0f, 0.0f, w, h, radius, colors[4], corners);
        const ShaderUtil::CustomInfo& info = ShaderUtil::customInfo(slot);
        if (info.failed) {
            UiRender::roundRectGradientV(0.0f, 0.0f, w, h, radius, colors[1], colors[4]);
            return;
        }
        if (!scene.video) {
            watchCost(info);
        }
        ShaderUtil::Custom paint;
        paint.slot = slot;
        paint.halfRes = halfRes && !scene.video;
        paint.opacity = std::clamp(UiRender::alphaMul, 0.0f, 1.0f);
        std::copy(colors.begin(), colors.end(), paint.tokens);
        float pixels = (float) std::max(1, UiRender::guiScale());
        paint.params[0] = (float) std::fmod(scene.flow, FLOW_TURN);
        paint.params[1] = scene.hit;
        paint.params[2] = scene.gather;
        float dense = UiRender::uiScale * pixels;
        float grain = scene.video ? std::clamp(VIDEO_GRAIN_PIXELS * dense, VIDEO_GRAIN_MIN, VIDEO_GRAIN_MAX)
                                  : std::clamp(GRAIN_PIXELS * dense, GRAIN_MIN, GRAIN_MAX);
        paint.params[3] = grain / pixels;
        paint.params[4] = std::clamp(scene.swing - scene.side * SWING_PULL * scene.gather, -1.3f, 1.3f);
        paint.params[5] = scene.voice;
        paint.params[6] = scene.rise;
        paint.params[8] = (float) std::fmod(scene.flow * GRAIN_RATE, 1.0);
        paint.params[9] = (float) std::fmod(scene.flow * SLOW_LAYER, FLOW_LOOP);
        paint.params[10] = (float) std::fmod(scene.flow * FAST_LAYER, FLOW_LOOP);
        paint.params[11] = GRAIN_TRAVEL * UiRender::uiScale;
        paint.params[12] = scene.sheen;
        paint.params[13] = scene.swell;
        ShaderUtil::Shape shape =
                ShaderUtil::roundShape(UiRender::transformX(0.0f), UiRender::transformY(0.0f), UiRender::transformW(w),
                                       UiRender::transformW(h), UiRender::transformW(radius), corners);
        ShaderUtil::custom(shape, nullptr, paint);
    }
}
