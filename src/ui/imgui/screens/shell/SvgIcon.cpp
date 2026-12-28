#include "ui/imgui/screens/shell/SvgIcon.h"

#include "ui/imgui/gl/UiGL.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiImages.h"
#include "ui/imgui/panel/UiRender.h"

#include "nanosvg.h"
#include "nanosvgrast.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <tuple>
#include <string>
#include <utility>
#include <vector>

namespace SvgIcon {

    namespace {
        constexpr float GRID = 24.0f;
        constexpr int MORPH_STEPS = 16;
        constexpr int LOCK_KEY = 2000;
        constexpr int LOCK_STEPS = 24;
        constexpr float LOCK_LIFT = 0.8f;
        constexpr float LOCK_SINK = 0.9f;
        constexpr float LOCK_SWING = 32.0f;
        constexpr int MORPH_KEY = 1000;
        constexpr int CHEVRON_KEY = 3000;
        constexpr int CHEVRON_STEPS = 16;
        constexpr int CHEVRON_FLIP_KEY = 4000;

        std::map<std::tuple<int, int, bool, int>, uint32_t> textures;
        NSVGrasterizer* rasterizer = nullptr;

        float unit() {
            return UiRender::uiScale * UiRender::pixelScale();
        }

        std::string strokeFor(int pixels, float stroke, float k) {
            char out[16];
            std::snprintf(out, sizeof(out), "%.3f", stroke * k * GRID / (float) std::max(1, pixels));
            return out;
        }

        int strokeKey(int pixels, float stroke, float k) {
            return (int) std::lround(stroke * k * GRID / (float) std::max(1, pixels) * 1000.0f);
        }

        std::string source(Shape shape, bool filled, int pixels, float stroke, float k) {
            std::string body;
            switch (shape) {
                case Shape::Heart:
                    body = R"(<path d="M2 9.5a5.5 5.5 0 0 1 9.591-3.676.56.56 0 0 0 .818 0A5.49 5.49 0 0 1 22 9.5c0 2.29-1.5 4-3 5.5l-5.492 5.313a2 2 0 0 1-3 .019L5 15c-1.5-1.5-3-3.2-3-5.5"/>)";
                    break;
                case Shape::Play:
                    body = R"(<path d="M5 5a2 2 0 0 1 3.008-1.728l11.997 6.998a2 2 0 0 1 .003 3.458l-12 7A2 2 0 0 1 5 19z"/>)";
                    break;
                case Shape::Pause:
                    body = R"(<rect x="14" y="3" width="5" height="18" rx="1"/><rect x="5" y="3" width="5" height="18" rx="1"/>)";
                    break;
                case Shape::Previous:
                    body = R"(<path d="M17.971 4.285A2 2 0 0 1 21 6v12a2 2 0 0 1-3.029 1.715l-9.997-5.998a2 2 0 0 1-.003-3.432z"/><path d="M3 20V4"/>)";
                    break;
                case Shape::Next:
                    body = R"(<path d="M21 4v16"/><path d="M6.029 4.285A2 2 0 0 0 3 6v12a2 2 0 0 0 3.029 1.715l9.997-5.998a2 2 0 0 0 .003-3.432z"/>)";
                    break;
                case Shape::Repeat:
                    body = R"(<path d="m17 2 4 4-4 4"/><path d="M3 11v-1a4 4 0 0 1 4-4h14"/><path d="m7 22-4-4 4-4"/><path d="M21 13v1a4 4 0 0 1-4 4H3"/>)";
                    break;
                case Shape::RepeatOne:
                    body = R"(<path d="m17 2 4 4-4 4"/><path d="M3 11v-1a4 4 0 0 1 4-4h14"/><path d="m7 22-4-4 4-4"/><path d="M21 13v1a4 4 0 0 1-4 4H3"/><path d="M11 10h1v4"/>)";
                    break;
                case Shape::Shuffle:
                    body = R"(<path d="m18 14 4 4-4 4"/><path d="m18 2 4 4-4 4"/><path d="M2 18h1.973a4 4 0 0 0 3.3-1.7l5.454-8.6a4 4 0 0 1 3.3-1.7H22"/><path d="M2 6h1.972a4 4 0 0 1 3.6 2.2"/><path d="M22 18h-6.041a4 4 0 0 1-3.3-1.8l-.359-.45"/>)";
                    break;
                case Shape::ListOrdered:
                    body = R"(<path d="M11 5h10"/><path d="M11 12h10"/><path d="M11 19h10"/><path d="M4 4h1v5"/><path d="M4 9h2"/><path d="M6.5 20H3.4c0-1 2.6-1.925 2.6-3.5a1.5 1.5 0 0 0-2.6-1.02"/>)";
                    break;
                case Shape::ListMusic:
                    body = R"(<path d="M16 5H3"/><path d="M11 12H3"/><path d="M11 19H3"/><path d="M21 16V5"/><circle cx="18" cy="16" r="3"/>)";
                    break;
                case Shape::Search: body = R"(<path d="m21 21-4.34-4.34"/><circle cx="11" cy="11" r="8"/>)"; break;
                case Shape::Minus: body = R"(<path d="M5 12h14"/>)"; break;
                case Shape::Square: body = R"(<rect x="5" y="5" width="14" height="14" rx="2"/>)"; break;
                case Shape::Restore:
                    body = R"(<rect x="4" y="8" width="12" height="12" rx="2"/><path d="M8 8V6a2 2 0 0 1 2-2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2h-2"/>)";
                    break;
                case Shape::Close: body = R"(<path d="M18 6 6 18"/><path d="m6 6 12 12"/>)"; break;
                case Shape::VolumeHigh:
                    body = R"(<path d="M11 4.702a.705.705 0 0 0-1.203-.498L6.413 7.587A1.4 1.4 0 0 1 5.416 8H3a1 1 0 0 0-1 1v6a1 1 0 0 0 1 1h2.416a1.4 1.4 0 0 1 .997.413l3.383 3.384A.705.705 0 0 0 11 19.298z"/><path d="M16 9a5 5 0 0 1 0 6"/><path d="M19.364 18.364a9 9 0 0 0 0-12.728"/>)";
                    break;
                case Shape::VolumeLow:
                    body = R"(<path d="M11 4.702a.705.705 0 0 0-1.203-.498L6.413 7.587A1.4 1.4 0 0 1 5.416 8H3a1 1 0 0 0-1 1v6a1 1 0 0 0 1 1h2.416a1.4 1.4 0 0 1 .997.413l3.383 3.384A.705.705 0 0 0 11 19.298z"/><path d="M16 9a5 5 0 0 1 0 6"/>)";
                    break;
                case Shape::VolumeMute:
                    body = R"(<path d="M11 4.702a.705.705 0 0 0-1.203-.498L6.413 7.587A1.4 1.4 0 0 1 5.416 8H3a1 1 0 0 0-1 1v6a1 1 0 0 0 1 1h2.416a1.4 1.4 0 0 1 .997.413l3.383 3.384A.705.705 0 0 0 11 19.298z"/><path d="m16.5 14.5 5-5"/><path d="m16.5 9.5 5 5"/>)";
                    break;
                case Shape::Equalizer:
                    body = R"(<path d="M5 3v10m0 4v4M12 3v4m0 4v10M19 3v8m0 4v6"/><circle cx="5" cy="15" r="2"/><circle cx="12" cy="9" r="2"/><circle cx="19" cy="13" r="2"/>)";
                    break;
                case Shape::Quality:
                    body = R"(<path d="M2 10v3"/><path d="M6 6v11"/><path d="M10 3v18"/><path d="M14 8v7"/><path d="M18 5v13"/><path d="M22 10v3"/>)";
                    break;
                case Shape::ChevronDown: body = R"(<path d="m6 9 6 6 6-6"/>)"; break;
                case Shape::ChevronUp: body = R"(<path d="m18 15-6-6-6 6"/>)"; break;
                case Shape::Languages:
                    body = R"(<path d="m5 8 6 6"/><path d="m4 14 6-6 2-3"/><path d="M2 5h12"/><path d="M7 2h1"/><path d="m22 22-5-10-5 10"/><path d="M14 18h6"/>)";
                    break;
                case Shape::Romanization:
                    body = R"(<path d="M12 2.2v2.6"/><path d="M5 5.4h14"/><path d="M8.2 5.4l1.1 4.8"/><path d="M15.8 5.4l-1.1 4.8"/><path d="M3 10.4h18"/><rect x="6" y="13.6" width="12" height="8.2" rx="1.6"/><path d="M6 17.7h12"/>)";
                    break;
                case Shape::Ruby:
                    body = R"(<path d="M5.5 4.8h4.5"/><path d="M14 4.8h4.5"/><path d="M12 8.2v2.2"/><path d="M4.5 10.6h15"/><path d="M16 10.6c-1.4 4.4-4.8 8-10 10"/><path d="M8 10.6c1.6 3.8 4.8 7.4 10 10"/>)";
                    break;
                case Shape::Ellipsis:
                    body = R"(<circle cx="12" cy="12" r="1"/><circle cx="19" cy="12" r="1"/><circle cx="5" cy="12" r="1"/>)";
                    break;
                case Shape::Comment:
                    body = R"(<path d="M2.992 16.342a2 2 0 0 1 .094 1.167l-1.065 3.29a1 1 0 0 0 1.236 1.168l3.413-.998a2 2 0 0 1 1.099.092 10 10 0 1 0-4.777-4.719"/>)";
                    break;
                case Shape::ChevronLeft: body = R"(<path d="m15 18-6-6 6-6"/>)"; break;
                case Shape::Settings:
                    body = R"(<path d="M9.671 4.136a2.34 2.34 0 0 1 4.659 0 2.34 2.34 0 0 0 3.319 1.915 2.34 2.34 0 0 1 2.33 4.033 2.34 2.34 0 0 0 0 3.831 2.34 2.34 0 0 1-2.33 4.033 2.34 2.34 0 0 0-3.319 1.915 2.34 2.34 0 0 1-4.659 0 2.34 2.34 0 0 0-3.32-1.915 2.34 2.34 0 0 1-2.33-4.033 2.34 2.34 0 0 0 0-3.831A2.34 2.34 0 0 1 6.35 6.051a2.34 2.34 0 0 0 3.319-1.915"/><circle cx="12" cy="12" r="3"/>)";
                    break;
                case Shape::Calendar:
                    body = R"(<path d="M7.5 2.4v3.2"/><path d="M16.5 2.4v3.2"/><rect width="19" height="16" x="2.5" y="4" rx="2.6"/><path d="M5.5 7.3h13"/>)";
                    break;
                case Shape::Lock:
                    body = R"(<rect width="18" height="11" x="3" y="11" rx="2" ry="2"/><path d="M7 11V7a5 5 0 0 1 10 0v4"/>)";
                    break;
                case Shape::LockOpen:
                    body = R"(<rect width="18" height="11" x="3" y="11" rx="2" ry="2"/><path d="M7 11V7a5 5 0 0 1 9.9-1"/>)";
                    break;
                case Shape::TextSmaller:
                    body = R"(<path d="m14 12 4 4 4-4"/><path d="M18 16V7"/><path d="m2 16 4.039-9.69a.5.5 0 0 1 .923 0L11 16"/><path d="M3.304 13h6.392"/>)";
                    break;
                case Shape::TextLarger:
                    body = R"(<path d="m14 11 4-4 4 4"/><path d="M18 16V7"/><path d="m2 16 4.039-9.69a.5.5 0 0 1 .923 0L11 16"/><path d="M3.304 13h6.392"/>)";
                    break;
                case Shape::Captions:
                    body = R"(<rect width="18" height="14" x="3" y="5" rx="2" ry="2"/><path d="M7 15h4M15 15h2M7 11h2M13 11h4"/>)";
                    break;
                case Shape::AlignLeft: body = R"(<path d="M21 5H3"/><path d="M15 12H3"/><path d="M17 19H3"/>)"; break;
                case Shape::AlignCenter: body = R"(<path d="M21 5H3"/><path d="M17 12H7"/><path d="M19 19H5"/>)"; break;
                case Shape::AlignRight: body = R"(<path d="M21 5H3"/><path d="M21 12H9"/><path d="M21 19H7"/>)"; break;
                case Shape::Rows1:
                    body = R"(<path d="M4 6h16" stroke-opacity="0.18"/><path d="M4 12h16"/><path d="M4 18h16" stroke-opacity="0.18"/>)";
                    break;
                case Shape::Rows2: body = R"(<path d="M4 9h16"/><path d="M4 15h16" stroke-opacity="0.45"/>)"; break;
                case Shape::Rows3:
                    body = R"(<path d="M4 6h16" stroke-opacity="0.45"/><path d="M4 12h16"/><path d="M4 18h16" stroke-opacity="0.45"/>)";
                    break;
                case Shape::Rows5:
                    body = R"(<path d="M4 4h16" stroke-opacity="0.25"/><path d="M4 8h16" stroke-opacity="0.5"/><path d="M4 12h16"/><path d="M4 16h16" stroke-opacity="0.5"/><path d="M4 20h16" stroke-opacity="0.25"/>)";
                    break;
                case Shape::Clapperboard:
                    body = R"(<path d="m12.296 3.464 3.02 3.956"/><path d="M20.2 6 3 11l-.9-2.4c-.3-1.1.3-2.2 1.3-2.5l13.5-4c1.1-.3 2.2.3 2.5 1.3z"/><path d="M3 11h18v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z"/><path d="m6.18 5.276 3.1 3.899"/>)";
                    break;
                case Shape::Video:
                    body = R"(<path d="m16 13 5.223 3.482a.5.5 0 0 0 .777-.416V7.87a.5.5 0 0 0-.752-.432L16 10.5"/><rect x="2" y="6" width="14" height="12" rx="2"/>)";
                    break;
                case Shape::HeartPulse:
                    body = R"(<path d="M19 14c1.49-1.46 3-3.21 3-5.5A5.5 5.5 0 0 0 16.5 3c-1.76 0-3 .5-4.5 2-1.5-1.5-2.74-2-4.5-2A5.5 5.5 0 0 0 2 8.5c0 2.3 1.5 4.05 3 5.5l7 7Z"/><path d="M3.22 12H9.5l.5-1 2 4.5 2-7 1.5 3.5h5.27"/>)";
                    break;
                case Shape::Orbit:
                    body = R"(<circle cx="12" cy="12" r="3"/><circle cx="19" cy="5" r="2"/><circle cx="5" cy="19" r="2"/><path d="M10.4 21.9a10 10 0 0 0 9.941-15.416"/><path d="M13.5 2.1a10 10 0 0 0-9.841 15.416"/>)";
                    break;
                case Shape::ThumbsDown:
                    body = R"(<path d="M17 14V2"/><path d="M9 18.12 10 14H4.17a2 2 0 0 1-1.92-2.56l2.33-8A2 2 0 0 1 6.5 2H20a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2h-2.76a2 2 0 0 0-1.79 1.11L12 22a3.13 3.13 0 0 1-3-3.88Z"/>)";
                    break;
                case Shape::AudioLines:
                    body = R"(<path d="M2 10v3"/><path d="M6 6v11"/><path d="M10 3v18"/><path d="M14 8v7"/><path d="M18 5v13"/><path d="M22 10v3"/>)";
                    break;
                case Shape::Mail:
                    body = R"(<rect width="20" height="16" x="2" y="4" rx="2"/><path d="m22 7-8.97 5.7a1.94 1.94 0 0 1-2.06 0L2 7"/>)";
                    break;
                case Shape::Crown:
                    body = R"(<path d="M11.562 3.266a.5.5 0 0 1 .876 0L15.39 8.87a1 1 0 0 0 1.516.294L21.183 5.5a.5.5 0 0 1 .798.519l-2.834 10.246a1 1 0 0 1-.956.734H5.81a1 1 0 0 1-.957-.734L2.02 6.02a.5.5 0 0 1 .798-.519l4.276 3.664a1 1 0 0 0 1.516-.294z"/><path d="M5 21h14"/>)";
                    break;
                case Shape::Sparkle:
                    body = R"(<path fill="#ffffff" stroke="none" d="M12 2.2C13.2 7.4 16.6 10.8 21.8 12C16.6 13.2 13.2 16.6 12 21.8C10.8 16.6 7.4 13.2 2.2 12C7.4 10.8 10.8 7.4 12 2.2Z"/>)";
                    break;
                case Shape::PictureInPicture:
                    body = R"(<path d="M21 9V6a2 2 0 0 0-2-2H4a2 2 0 0 0-2 2v10c0 1.1.9 2 2 2h4"/><rect width="10" height="7" x="12" y="13" rx="2"/>)";
                    break;
                case Shape::Headphones:
                    body = R"(<path d="M3 14h3a2 2 0 0 1 2 2v3a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2v-7a9 9 0 0 1 18 0v7a2 2 0 0 1-2 2h-1a2 2 0 0 1-2-2v-3a2 2 0 0 1 2-2h3"/>)";
                    break;
                case Shape::Gauge: body = R"(<path d="m12 14 4-4"/><path d="M3.34 19a10 10 0 1 1 17.32 0"/>)"; break;
                case Shape::Download:
                    body = R"(<path d="M12 15V3"/><path d="M21 15v4a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2v-4"/><path d="m7 10 5 5 5-5"/>)";
                    break;
                case Shape::Check: body = R"(<path d="M20 6 9 17l-5-5"/>)"; break;
                case Shape::Sort:
                    body = R"(<path d="M3 6h9.5"/><path d="M3 12h6.5"/><path d="M3 18h3.5"/><path d="M17.5 5v14"/><path d="m14 15.5 3.5 3.5 3.5-3.5"/>)";
                    break;
                case Shape::Refresh:
                    body = R"(<path d="M3 12a9 9 0 0 1 9-9 9.75 9.75 0 0 1 6.74 2.74L21 8"/><path d="M21 3v5h-5"/><path d="M21 12a9 9 0 0 1-9 9 9.75 9.75 0 0 1-6.74-2.74L3 16"/><path d="M8 16H3v5"/>)";
                    break;
            }
            std::string fill = filled ? "#ffffff" : "none";
            return R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill=")" +
                    fill + R"(" stroke="#ffffff" stroke-width=")" + strokeFor(pixels, stroke, k) +
                    R"(" stroke-linecap="round" stroke-linejoin="round">)" + body + "</svg>";
        }

        struct Composite {
            uint32_t id = 0;
            uint32_t textId = 0;
            int width = 0;
            int height = 0;
            int rise = 0;
        };

        constexpr size_t BADGE_LIMIT = 64;

        std::map<std::string, Composite> badges;

        NSVGimage* parse(const std::string& text) {
            std::vector<char> buffer(text.begin(), text.end());
            buffer.push_back('\0');
            return nsvgParse(buffer.data(), "px", 96.0f);
        }

        std::vector<unsigned char> render(NSVGimage* image, int pixels) {
            std::vector<unsigned char> rgba((size_t) pixels * (size_t) pixels * 4, 0);
            nsvgRasterize(rasterizer, image, 0.0f, 0.0f, (float) pixels / GRID, rgba.data(), pixels, pixels,
                          pixels * 4);
            return rgba;
        }

        bool ready() {
            if (rasterizer == nullptr) {
                rasterizer = nsvgCreateRasterizer();
            }
            return rasterizer != nullptr;
        }

        uint32_t rasterize(const std::tuple<int, int, bool, int>& key, const std::string& text, int pixels) {
            auto found = textures.find(key);
            if (found != textures.end()) {
                return found->second;
            }
            NSVGimage* image = parse(text);
            uint32_t id = 0;
            if (image != nullptr) {
                if (ready()) {
                    std::vector<unsigned char> rgba = render(image, pixels);
                    id = UiImages::upload(rgba.data(), pixels, pixels);
                }
                nsvgDelete(image);
            }
            textures[key] = id;
            return id;
        }

        uint32_t texture(Shape shape, int pixels, bool filled, float stroke) {
            std::tuple<int, int, bool, int> key{(int) shape, pixels, filled, strokeKey(pixels, stroke, unit())};
            auto found = textures.find(key);
            if (found != textures.end()) {
                return found->second;
            }
            return rasterize(key, source(shape, filled, pixels, stroke, unit()), pixels);
        }

        std::string morphSource(float t, int pixels, float k) {
            auto mix = [t](float a, float b) { return a + (b - a) * t; };
            char path[256];
            std::snprintf(path, sizeof(path), "M%.2f %.2fL%.2f %.2fM%.2f %.2fL%.2f %.2fL%.2f %.2f", mix(8.0f, 5.5f),
                          mix(5.0f, 4.5f), mix(8.0f, 5.5f), mix(19.0f, 19.5f), mix(16.0f, 5.5f), mix(5.0f, 4.5f),
                          mix(16.0f, 18.5f), 12.0f, mix(16.0f, 5.5f), mix(19.0f, 19.5f));
            return R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="#ffffff" stroke-width=")" +
                    strokeFor(pixels, STROKE, k) + R"(" stroke-linecap="round" stroke-linejoin="round"><path d=")" +
                    path + R"("/></svg>)";
        }

        std::string lockSource(float open, int pixels, float k) {
            float raise = LOCK_LIFT * open;
            float sink = LOCK_SINK * std::max(0.0f, open);
            float angle = -LOCK_SWING * open;
            char body[320];
            std::snprintf(
                    body, sizeof(body),
                    "<g transform=\"translate(0 %.3f)\"><rect width=\"18\" height=\"11\" x=\"3\" y=\"11\" rx=\"2\" "
                    "ry=\"2\"/><path transform=\"translate(0 %.3f) rotate(%.3f 7 11)\" "
                    "d=\"M7 11V7a5 5 0 0 1 10 0v4\"/></g>",
                    sink, -raise, angle);
            return R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="#ffffff" stroke-width=")" +
                    strokeFor(pixels, STROKE, k) + R"(" stroke-linecap="round" stroke-linejoin="round">)" + body +
                    "</svg>";
        }

        std::string chevronSource(float open, int pixels, float stroke, float k) {
            float angle = 90.0f * open;
            char body[160];
            std::snprintf(body, sizeof(body), "<path transform=\"rotate(%.3f 12 12)\" d=\"m9 6 6 6-6 6\"/>", angle);
            return R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="#ffffff" stroke-width=")" +
                    strokeFor(pixels, stroke, k) + R"(" stroke-linecap="round" stroke-linejoin="round">)" + body +
                    "</svg>";
        }

        std::string chevronFlipSource(float open, int pixels, float stroke) {
            float angle = 180.0f * open;
            char body[160];
            std::snprintf(body, sizeof(body), "<path transform=\"rotate(%.3f 12 12)\" d=\"m18 15-6-6-6 6\"/>", angle);
            return R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="#ffffff" stroke-width=")" +
                    strokeFor(pixels, stroke, unit()) + R"(" stroke-linecap="round" stroke-linejoin="round">)" + body +
                    "</svg>";
        }

        void releaseBadges() {
            for (auto& [name, composite] : badges) {
                for (uint32_t id : {composite.id, composite.textId}) {
                    if (id != 0 && UiGL::loaded()) {
                        GLuint texture = id;
                        UiGL::DeleteTextures(1, &texture);
                    }
                }
            }
            badges.clear();
        }

        std::string badgeName(Shape shape, int pixels, bool filled, const Badge& badge, float k) {
            auto q = [k](float value) { return (int) std::lround(value * k * 4.0f); };
            char head[192];
            std::snprintf(head, sizeof(head), "%d:%d:%d:%d:%d:%d:%d:%d:%d:%d:%d:", (int) shape, pixels, filled ? 1 : 0,
                          strokeKey(pixels, STROKE, k), badge.family, (int) std::lround(badge.size * k * 8.0f),
                          q(badge.left), q(badge.middle), q(badge.cutX), q(badge.cutY), q(badge.cutRadius));
            return std::string(head) + badge.text;
        }

        Composite compose(Shape shape, int pixels, bool filled, const Badge& badge) {
            float k = UiRender::uiScale * UiRender::pixelScale();
            std::string name = badgeName(shape, pixels, filled, badge, k);
            auto found = badges.find(name);
            if (found != badges.end()) {
                return found->second;
            }
            if (badges.size() >= BADGE_LIMIT) {
                releaseBadges();
            }
            Composite out;
            UiFont::Raster text = UiFont::raster(badge.text, badge.family, badge.size);
            NSVGimage* image = parse(source(shape, filled, pixels, STROKE, k));
            if (image == nullptr || !ready() || text.width <= 0) {
                if (image != nullptr) {
                    nsvgDelete(image);
                }
                badges[name] = out;
                return out;
            }
            std::vector<unsigned char> icon = render(image, pixels);
            nsvgDelete(image);
            int textX = (int) std::lround((float) pixels * 0.5f + badge.left * k);
            int textY = (int) std::lround((float) pixels * 0.5f + badge.middle * k - (float) text.height * 0.5f);
            out.rise = std::max(0, -textY);
            out.width = std::max(pixels, textX + text.width + 1);
            out.height = std::max(pixels, textY + text.height + 1) + out.rise;
            size_t area = (size_t) out.width * (size_t) out.height;
            float holeX = (float) pixels * 0.5f + badge.cutX * k;
            float holeY = (float) pixels * 0.5f + badge.cutY * k + (float) out.rise;
            float holeR = badge.cutRadius * k;
            std::vector<float> body(area, 0.0f);
            for (int y = 0; y < pixels; y++) {
                for (int x = 0; x < pixels; x++) {
                    float alpha = icon[((size_t) y * (size_t) pixels + (size_t) x) * 4 + 3] / 255.0f;
                    if (alpha <= 0.0f) {
                        continue;
                    }
                    int row = y + out.rise;
                    float dx = (float) x + 0.5f - holeX;
                    float dy = (float) row + 0.5f - holeY;
                    float inside = std::clamp(holeR + 0.5f - std::sqrt(dx * dx + dy * dy), 0.0f, 1.0f);
                    body[(size_t) row * (size_t) out.width + (size_t) x] = alpha * (1.0f - inside);
                }
            }
            std::vector<float> cover(area, 0.0f);
            int originY = textY + out.rise;
            for (int y = 0; y < text.height; y++) {
                for (int x = 0; x < text.width; x++) {
                    cover[(size_t) (originY + y) * (size_t) out.width + (size_t) (textX + x)] =
                            text.alpha[(size_t) y * (size_t) text.width + (size_t) x] / 255.0f;
                }
            }
            std::vector<unsigned char> rgba(area * 4, 255);
            std::vector<unsigned char> glyphs(area * 4, 255);
            for (size_t i = 0; i < area; i++) {
                float value = body[i];
                rgba[i * 4 + 3] = (unsigned char) std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f);
                glyphs[i * 4 + 3] = (unsigned char) std::lround(std::clamp(cover[i], 0.0f, 1.0f) * 255.0f);
            }
            out.id = UiImages::upload(rgba.data(), out.width, out.height);
            out.textId = UiImages::upload(glyphs.data(), out.width, out.height);
            badges[name] = out;
            return out;
        }

        void place(uint32_t id, int pixels, float cx, float cy, uint32_t color) {
            float k = UiRender::uiScale * UiRender::pixelScale();
            float shown = (float) pixels / k;
            float x = cx - shown * 0.5f;
            float y = cy - shown * 0.5f;
            if (UiRender::scaleFactor == 1.0f) {
                x = std::floor(x * k + 0.5f) / k;
                y = std::floor(y * k + 0.5f) / k;
            }
            UiRender::texture(id, x, y, shown, shown, 0.0f, 0.0f, 1.0f, 1.0f, color);
        }
    }

    Cell cell(float x, float y, float box, float icon) {
        float k = UiRender::uiScale * UiRender::pixelScale();
        if (k <= 0.0f) {
            return {x, y, box, icon, x + box * 0.5f, y + box * 0.5f};
        }
        int iconPixels = std::max(1, (int) std::lround(icon * k));
        int boxPixels = iconPixels + 2 * std::max(0, (int) std::lround((box * k - (float) iconPixels) * 0.5f));
        float left = UiRender::snapLayout(x);
        float top = UiRender::snapLayout(y);
        float side = (float) boxPixels / k;
        return {left, top, side, (float) iconPixels / k, left + side * 0.5f, top + side * 0.5f};
    }

    void draw(Shape shape, float cx, float cy, float size, uint32_t color, bool filled, float stroke) {
        float k = UiRender::uiScale * UiRender::pixelScale();
        int pixels = std::max(1, (int) std::lround(size * k));
        uint32_t id = texture(shape, pixels, filled, stroke);
        if (id != 0) {
            place(id, pixels, cx, cy, color);
        }
    }

    void draw(Shape shape, float cx, float cy, float size, uint32_t color, bool filled, const Badge& badge,
              uint32_t textColor) {
        float k = UiRender::uiScale * UiRender::pixelScale();
        int pixels = std::max(1, (int) std::lround(size * k));
        Composite composite = compose(shape, pixels, filled, badge);
        if (composite.id == 0) {
            draw(shape, cx, cy, size, color, filled);
            return;
        }
        float x = cx - (float) pixels * 0.5f / k;
        float y = cy - (float) pixels * 0.5f / k - (float) composite.rise / k;
        if (UiRender::scaleFactor == 1.0f) {
            x = std::floor(x * k + 0.5f) / k;
            y = std::floor(y * k + 0.5f) / k;
        }
        float w = (float) composite.width / k;
        float h = (float) composite.height / k;
        UiRender::texture(composite.id, x, y, w, h, 0.0f, 0.0f, 1.0f, 1.0f, color);
        if (composite.textId != 0) {
            UiRender::texture(composite.textId, x, y, w, h, 0.0f, 0.0f, 1.0f, 1.0f, textColor);
        }
    }

    void morph(float t, float cx, float cy, float size, uint32_t color) {
        float k = UiRender::uiScale * UiRender::pixelScale();
        int pixels = std::max(1, (int) std::lround(size * k));
        int step = (int) std::lround(std::clamp(t, 0.0f, 1.0f) * MORPH_STEPS);
        std::tuple<int, int, bool, int> key{MORPH_KEY + step, pixels, false, strokeKey(pixels, STROKE, unit())};
        uint32_t id = 0;
        auto found = textures.find(key);
        if (found != textures.end()) {
            id = found->second;
        } else {
            float f = (float) step / MORPH_STEPS;
            id = rasterize(key, morphSource(f, pixels, unit()), pixels);
        }
        if (id != 0) {
            place(id, pixels, cx, cy, color);
        }
    }

    void lock(float open, float cx, float cy, float size, uint32_t color) {
        float k = UiRender::uiScale * UiRender::pixelScale();
        int pixels = std::max(1, (int) std::lround(size * k));
        int step = (int) std::lround(std::clamp(open, -0.25f, 1.25f) * LOCK_STEPS);
        std::tuple<int, int, bool, int> key{LOCK_KEY + LOCK_STEPS + step, pixels, false,
                                            strokeKey(pixels, STROKE, unit())};
        uint32_t id = 0;
        auto found = textures.find(key);
        if (found != textures.end()) {
            id = found->second;
        } else {
            id = rasterize(key, lockSource((float) step / LOCK_STEPS, pixels, unit()), pixels);
        }
        if (id != 0) {
            place(id, pixels, cx, cy, color);
        }
    }

    void chevron(float open, float cx, float cy, float size, uint32_t color, float stroke) {
        float k = UiRender::uiScale * UiRender::pixelScale();
        int pixels = std::max(1, (int) std::lround(size * k));
        int step = (int) std::lround(std::clamp(open, 0.0f, 1.0f) * CHEVRON_STEPS);
        std::tuple<int, int, bool, int> key{CHEVRON_KEY + step, pixels, false, strokeKey(pixels, stroke, unit())};
        uint32_t id = 0;
        auto found = textures.find(key);
        if (found != textures.end()) {
            id = found->second;
        } else {
            id = rasterize(key, chevronSource((float) step / CHEVRON_STEPS, pixels, stroke, unit()), pixels);
        }
        if (id != 0) {
            place(id, pixels, cx, cy, color);
        }
    }

    std::vector<unsigned char> pixels(Shape shape, int size, bool filled, float stroke) {
        std::vector<unsigned char> rgba;
        if (size <= 0) {
            return rgba;
        }
        NSVGimage* image = parse(source(shape, filled, size, stroke, 1.0f));
        if (image == nullptr) {
            return rgba;
        }
        if (ready()) {
            rgba = render(image, size);
        }
        nsvgDelete(image);
        return rgba;
    }

    void chevronFlip(float open, float cx, float cy, float size, uint32_t color, float stroke) {
        float k = UiRender::uiScale * UiRender::pixelScale();
        int pixels = std::max(1, (int) std::lround(size * k));
        int step = (int) std::lround(std::clamp(open, 0.0f, 1.0f) * CHEVRON_STEPS);
        std::tuple<int, int, bool, int> key{CHEVRON_FLIP_KEY + step, pixels, false, strokeKey(pixels, stroke, unit())};
        uint32_t id = 0;
        auto found = textures.find(key);
        if (found != textures.end()) {
            id = found->second;
        } else {
            id = rasterize(key, chevronFlipSource((float) step / CHEVRON_STEPS, pixels, stroke), pixels);
        }
        if (id != 0) {
            place(id, pixels, cx, cy, color);
        }
    }

    void shutdown() {
        for (auto& [key, id] : textures) {
            if (id != 0 && UiGL::loaded()) {
                GLuint name = id;
                UiGL::DeleteTextures(1, &name);
            }
        }
        releaseBadges();
        textures.clear();
        if (rasterizer != nullptr) {
            nsvgDeleteRasterizer(rasterizer);
            rasterizer = nullptr;
        }
    }
}
