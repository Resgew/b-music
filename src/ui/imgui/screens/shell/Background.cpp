#include "ui/imgui/screens/shell/Background.h"
#include "app/system/Config.h"
#include "app/system/Files.h"
#include "app/system/Json.h"
#include "app/system/Notices.h"
#include "app/system/Pixels.h"
#include "app/system/Text.h"
#include "ui/imgui/gl/ShaderUtil.h"
#include "ui/imgui/gl/UiGL.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiImages.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/screens/shell/Appearance.h"
#include "ui/imgui/screens/theme/ImageSample.h"
#include "ui/imgui/screens/theme/ThemeRuntime.h"
#include "ui/imgui/screens/theme/ThemeStore.h"
#include "ui/imgui/theme/ThemePaintSpec.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <wincodec.h>
#include <wrl/client.h>
#endif

#include <algorithm>
#include <cmath>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

namespace Background {

    namespace {
        constexpr int BASE_W = 1640;
        constexpr int BASE_H = 1020;
        constexpr double MIN_ASPECT = 0.9;
        constexpr double MAX_ASPECT = 2.6;
        constexpr float MAX_PANEL_BLUR = 60.0f;
        constexpr float MAX_SIDEBAR_BLUR = 80.0f;
        constexpr float DEFAULT_BLUR_RATIO = 40.0f / 12.0f;

        struct SourceKey {
            std::string file;
            std::string theme;
            bool stretch = false;

            bool empty() const {
                return file.empty() && theme.empty();
            }

            bool operator==(const SourceKey& other) const = default;
        };

        struct Key {
            SourceKey source;
            float sidebarBlur = 40.0f;
            float panelBlur = 12.0f;

            bool empty() const {
                return source.empty();
            }

            bool operator==(const Key& other) const = default;
        };

        struct DecodedSource {
            SourceKey key;
            Pixels image;
            float aspect = 1.0f;
            ImageSample sample;
        };

        struct Prepared {
            Key key;
            bool ok = false;
            std::shared_ptr<const DecodedSource> decoded;
            Pixels sidebar;
            Pixels panel;
        };

        struct Fit {
            int cropW = 0;
            int cropH = 0;
            int width = 0;
            int height = 0;
        };

        std::string chosen;
        std::optional<int> userBlur;
        bool blurUnsaved = false;
        bool loaded = false;
        uint32_t sidebarTexture = 0;
        uint32_t panelTexture = 0;
        float shownAspect = 1.0f;
        bool sampled = false;
        bool working = false;
        bool decoding = false;
        std::shared_ptr<const DecodedSource> cachedSource;
        std::optional<Key> shownKey;
        std::optional<SourceKey> failedSource;
        std::thread worker;
        std::mutex lock;
        std::shared_ptr<Prepared> finished;

        int defaultBlur(const ThemePaintSpec::BackgroundSpec& spec) {
            float level = spec.panelBlur > 0.0f ? spec.panelBlur / MAX_PANEL_BLUR : spec.sidebarBlur / MAX_SIDEBAR_BLUR;
            return level > 0.0f ? std::clamp((int) std::lround(level * 100.0f), 1, 100) : 0;
        }

        void resolveBlur(const ThemePaintSpec::BackgroundSpec& spec, int percent, float& sidebarBlur,
                         float& panelBlur) {
            int base = defaultBlur(spec);
            if (base > 0 && percent <= base) {
                float scale = (float) percent / (float) base;
                panelBlur = spec.panelBlur * scale;
                sidebarBlur = spec.sidebarBlur * scale;
                return;
            }
            float t = (float) (percent - base) / (float) (100 - base);
            panelBlur = std::lerp(spec.panelBlur, MAX_PANEL_BLUR, t);
            float ratio = spec.panelBlur > 0.5f ? spec.sidebarBlur / spec.panelBlur : DEFAULT_BLUR_RATIO;
            sidebarBlur = std::min(spec.sidebarBlur + (panelBlur - spec.panelBlur) * ratio, MAX_SIDEBAR_BLUR);
        }

        void saveBlur() {
            if (!blurUnsaved) {
                return;
            }
            blurUnsaved = false;
            Config::save();
        }

        Fit fitFor(int width, int height, bool stretch) {
            Fit fit{width, height, BASE_W, BASE_H};
            if (stretch) {
                return fit;
            }
            double aspect = (double) width / height;
            if (aspect > MAX_ASPECT) {
                fit.cropW = std::max(1, (int) std::lround(height * MAX_ASPECT));
            } else if (aspect < MIN_ASPECT) {
                fit.cropH = std::max(1, (int) std::lround(width / MIN_ASPECT));
            }
            double scale = std::max((double) BASE_W / fit.cropW, (double) BASE_H / fit.cropH);
            fit.width = std::max(1, (int) std::lround(fit.cropW * scale));
            fit.height = std::max(1, (int) std::lround(fit.cropH * scale));
            return fit;
        }

#if defined(_WIN32)
        int orientationOf(IWICBitmapFrameDecode* frame) {
            Microsoft::WRL::ComPtr<IWICMetadataQueryReader> reader;
            if (FAILED(frame->GetMetadataQueryReader(&reader))) {
                return 1;
            }
            PROPVARIANT value;
            PropVariantInit(&value);
            int orientation = 1;
            if (SUCCEEDED(reader->GetMetadataByName(L"/app1/ifd/{ushort=274}", &value)) && value.vt == VT_UI2) {
                orientation = value.uiVal;
            }
            PropVariantClear(&value);
            return orientation >= 1 && orientation <= 8 ? orientation : 1;
        }

        WICBitmapTransformOptions transformOf(int orientation) {
            switch (orientation) {
                case 2: return WICBitmapTransformFlipHorizontal;
                case 3: return WICBitmapTransformRotate180;
                case 4: return WICBitmapTransformFlipVertical;
                case 5:
                    return (WICBitmapTransformOptions) (WICBitmapTransformRotate90 | WICBitmapTransformFlipHorizontal);
                case 6: return WICBitmapTransformRotate90;
                case 7:
                    return (WICBitmapTransformOptions) (WICBitmapTransformRotate270 | WICBitmapTransformFlipHorizontal);
                case 8: return WICBitmapTransformRotate270;
                default: return WICBitmapTransformRotate0;
            }
        }

        bool decodeSystem(const std::string& bytes, bool stretch, Pixels& out) {
            using Microsoft::WRL::ComPtr;
            ComPtr<IWICImagingFactory> factory;
            ComPtr<IWICStream> stream;
            ComPtr<IWICBitmapDecoder> decoder;
            ComPtr<IWICBitmapFrameDecode> frame;
            UINT sourceW = 0;
            UINT sourceH = 0;
            if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                        IID_PPV_ARGS(&factory))) ||
                FAILED(factory->CreateStream(&stream)) ||
                FAILED(stream->InitializeFromMemory((BYTE*) bytes.data(), (DWORD) bytes.size())) ||
                FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand,
                                                        &decoder)) ||
                FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&sourceW, &sourceH)) || sourceW == 0 ||
                sourceH == 0) {
                return false;
            }
            int orientation = orientationOf(frame.Get());
            bool turned = orientation >= 5;
            Fit fit = turned ? fitFor((int) sourceH, (int) sourceW, stretch)
                             : fitFor((int) sourceW, (int) sourceH, stretch);
            int cropW = turned ? fit.cropH : fit.cropW;
            int cropH = turned ? fit.cropW : fit.cropH;
            int scaledW = turned ? fit.height : fit.width;
            int scaledH = turned ? fit.width : fit.height;
            WICRect area = {((int) sourceW - cropW) / 2, ((int) sourceH - cropH) / 2, cropW, cropH};
            ComPtr<IWICBitmapClipper> clipper;
            ComPtr<IWICBitmapScaler> scaler;
            ComPtr<IWICFormatConverter> converter;
            ComPtr<IWICBitmap> bitmap;
            ComPtr<IWICBitmapFlipRotator> rotator;
            if (FAILED(factory->CreateBitmapClipper(&clipper)) || FAILED(clipper->Initialize(frame.Get(), &area)) ||
                FAILED(factory->CreateBitmapScaler(&scaler)) ||
                FAILED(scaler->Initialize(clipper.Get(), (UINT) scaledW, (UINT) scaledH,
                                          WICBitmapInterpolationModeFant)) ||
                FAILED(factory->CreateFormatConverter(&converter)) ||
                FAILED(converter->Initialize(scaler.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone,
                                             nullptr, 0.0, WICBitmapPaletteTypeCustom)) ||
                FAILED(factory->CreateBitmapFromSource(converter.Get(), WICBitmapCacheOnLoad, &bitmap)) ||
                FAILED(factory->CreateBitmapFlipRotator(&rotator)) ||
                FAILED(rotator->Initialize(bitmap.Get(), transformOf(orientation)))) {
                return false;
            }
            out.width = fit.width;
            out.height = fit.height;
            out.rgba.resize((size_t) fit.width * fit.height * 4);
            return SUCCEEDED(
                    rotator->CopyPixels(nullptr, (UINT) fit.width * 4, (UINT) out.rgba.size(), out.rgba.data()));
        }
#endif

        bool decode(const std::string& bytes, bool stretch, Pixels& out) {
#if defined(_WIN32)
            if (decodeSystem(bytes, stretch, out)) {
                return true;
            }
#endif
            std::shared_ptr<const Pixels> pixels = Pixels::decode(bytes.data(), bytes.size());
            if (!pixels || pixels->width <= 0 || pixels->height <= 0) {
                return false;
            }
            Fit fit = fitFor(pixels->width, pixels->height, stretch);
            out = Pixels::resized(*pixels, (pixels->width - fit.cropW) / 2, (pixels->height - fit.cropH) / 2, fit.cropW,
                                  fit.cropH, fit.width, fit.height);
            return !out.rgba.empty();
        }

        void flatten(Pixels& image) {
            for (size_t i = 0; i + 3 < image.rgba.size(); i += 4) {
                int alpha = image.rgba[i + 3];
                if (alpha == 255) {
                    continue;
                }
                for (size_t c = 0; c < 3; c++) {
                    image.rgba[i + c] = (unsigned char) (image.rgba[i + c] * alpha / 255);
                }
                image.rgba[i + 3] = 255;
            }
        }

        std::vector<int> boxes(float sigma) {
            constexpr int PASSES = 3;
            double ideal = std::sqrt(12.0 * sigma * sigma / PASSES + 1.0);
            int lower = (int) std::floor(ideal);
            if (lower % 2 == 0) {
                lower--;
            }
            double split = (12.0 * sigma * sigma - PASSES * lower * lower - 4.0 * PASSES * lower - 3.0 * PASSES) /
                    (-4.0 * lower - 4.0);
            int lowerCount = (int) std::lround(split);
            std::vector<int> out;
            for (int i = 0; i < PASSES; i++) {
                out.push_back(i < lowerCount ? lower : lower + 2);
            }
            return out;
        }

        void boxPass(const std::vector<float>& in, std::vector<float>& out, int width, int height, int r, bool rows) {
            int lines = rows ? height : width;
            int length = rows ? width : height;
            size_t stride = rows ? 1 : (size_t) width;
            float scale = 1.0f / (float) (2 * r + 1);
            for (int line = 0; line < lines; line++) {
                size_t start = rows ? (size_t) line * width : (size_t) line;
                auto at = [&](int i) { return in[start + (size_t) std::clamp(i, 0, length - 1) * stride]; };
                float sum = 0.0f;
                for (int i = -r; i <= r; i++) {
                    sum += at(i);
                }
                for (int i = 0; i < length; i++) {
                    out[start + (size_t) i * stride] = sum * scale;
                    sum += at(i + r + 1) - at(i - r);
                }
            }
        }

        Pixels blurred(const Pixels& image, float sigma) {
            int shrink = sigma >= 16.0f ? 4 : sigma >= 6.0f ? 2 : 1;
            Pixels out = shrink == 1
                    ? image
                    : Pixels::resized(image, 0, 0, image.width, image.height, std::max(1, image.width / shrink),
                                      std::max(1, image.height / shrink));
            if (sigma < 0.5f) {
                return out;
            }
            size_t count = (size_t) out.width * out.height;
            std::vector<float> channel(count);
            std::vector<float> scratch(count);
            std::vector<int> sizes = boxes(sigma / (float) shrink);
            for (size_t c = 0; c < 3; c++) {
                for (size_t i = 0; i < count; i++) {
                    channel[i] = out.rgba[i * 4 + c];
                }
                for (int size : sizes) {
                    int r = (size - 1) / 2;
                    if (r <= 0) {
                        continue;
                    }
                    boxPass(channel, scratch, out.width, out.height, r, true);
                    boxPass(scratch, channel, out.width, out.height, r, false);
                }
                for (size_t i = 0; i < count; i++) {
                    out.rgba[i * 4 + c] = (unsigned char) std::clamp((int) std::lround(channel[i]), 0, 255);
                }
            }
            return out;
        }

        void prepare(Prepared& result, const std::optional<ThemeStore::Source>& source,
                     std::shared_ptr<const DecodedSource> cached) {
            const Key& key = result.key;
            if (!cached) {
                std::optional<std::string> bytes;
                if (!key.source.file.empty()) {
                    bytes = Files::read(Text::toPath(key.source.file));
                } else if (source) {
                    bytes = ThemeStore::contents(*source);
                }
                Pixels image;
                if (!bytes || !decode(*bytes, key.source.stretch, image)) {
                    return;
                }
                flatten(image);
                auto decoded = std::make_shared<DecodedSource>();
                decoded->key = key.source;
                decoded->aspect = (float) image.width / (float) image.height;
                decoded->sample = ImageSample::of(image.rgba.data(), image.width, image.height);
                decoded->image = std::move(image);
                cached = std::move(decoded);
            }
            result.decoded = cached;
            result.sidebar = blurred(cached->image, key.sidebarBlur);
            result.panel = blurred(cached->image, key.panelBlur);
            result.ok = !result.sidebar.rgba.empty() && !result.panel.rgba.empty();
        }

        void start(const Key& key) {
            std::shared_ptr<const DecodedSource> cached;
            if (cachedSource && cachedSource->key == key.source) {
                cached = cachedSource;
            }
            std::optional<ThemeStore::Source> source;
            if (!cached) {
                std::string owner;
                std::string file;
                if (key.source.file.empty() && ThemePaintSpec::splitSource(key.source.theme, owner, file)) {
                    source = ThemeStore::locate(owner, file);
                }
            }
            working = true;
            decoding = !cached;
            if (worker.joinable()) {
                worker.join();
            }
            worker = std::thread([key, source, cached] {
#if defined(_WIN32)
                HRESULT com = cached ? E_FAIL : CoInitializeEx(nullptr, COINIT_MULTITHREADED);
#endif
                auto result = std::make_shared<Prepared>();
                result->key = key;
                prepare(*result, source, cached);
#if defined(_WIN32)
                if (SUCCEEDED(com)) {
                    CoUninitialize();
                }
#endif
                std::lock_guard<std::mutex> guard(lock);
                finished = result;
            });
        }

        void load() {
            if (loaded) {
                return;
            }
            loaded = true;
            const nlohmann::json& doc = Config::data();
            chosen = Json::text(doc, "backgroundPath");
            if (doc.is_object()) {
                auto it = doc.find("backgroundBlur");
                if (it != doc.end() && it->is_number()) {
                    userBlur = std::clamp((int) std::lround(it->get<double>()), 0, 100);
                }
            }
        }

        void release() {
            if (sidebarTexture != 0 || panelTexture != 0) {
                const GLuint textures[] = {sidebarTexture, panelTexture};
                UiGL::DeleteTextures(2, textures);
            }
            sidebarTexture = 0;
            panelTexture = 0;
            cachedSource.reset();
            shownKey.reset();
            if (sampled) {
                sampled = false;
                ThemeRuntime::setImageSample({});
            }
        }

        Key currentKey() {
            Key key;
            if (!Appearance::backgroundImage()) {
                return key;
            }
            const ThemePaintSpec::BackgroundSpec& spec = ThemePaintSpec::current().background;
            key.source.file = chosen;
            if (chosen.empty()) {
                key.source.theme = spec.image;
                key.source.stretch = spec.stretch;
            }
            if (userBlur) {
                resolveBlur(spec, *userBlur, key.sidebarBlur, key.panelBlur);
            } else {
                key.sidebarBlur = spec.sidebarBlur;
                key.panelBlur = spec.panelBlur;
            }
            return key;
        }

        void accept(const Prepared& result) {
            if (!result.ok || !result.decoded) {
                release();
                failedSource = result.key.source;
                Notices::add(Notices::Kind::Failed,
                             result.key.source.file.empty() ? "无法读取主题的背景图片" : "无法读取背景图片", 4000);
                return;
            }
            uint32_t nextSidebar =
                    UiImages::upload(result.sidebar.rgba.data(), result.sidebar.width, result.sidebar.height);
            uint32_t nextPanel = UiImages::upload(result.panel.rgba.data(), result.panel.width, result.panel.height);
            if (sidebarTexture != 0 || panelTexture != 0) {
                const GLuint textures[] = {sidebarTexture, panelTexture};
                UiGL::DeleteTextures(2, textures);
            }
            sidebarTexture = nextSidebar;
            panelTexture = nextPanel;
            cachedSource = result.decoded;
            shownAspect = result.decoded->aspect;
            shownKey = result.key;
            failedSource.reset();
            sampled = true;
            ThemeRuntime::setImageSample(result.decoded->sample);
        }
    }

    bool ready() {
        return sidebarTexture != 0 && panelTexture != 0 && !ShaderUtil::paintBroken();
    }

    uint32_t sidebar() {
        return sidebarTexture;
    }

    uint32_t panel() {
        return panelTexture;
    }

    float aspect() {
        return shownKey && shownKey->source.stretch ? 0.0f : shownAspect;
    }

    bool themeImage() {
        load();
        return chosen.empty() && !ThemePaintSpec::current().background.image.empty();
    }

    bool available() {
        load();
        return !chosen.empty() || themeImage();
    }

    std::string path() {
        load();
        return chosen;
    }

    void setPath(const std::string& value) {
        load();
        failedSource.reset();
        if (value == chosen) {
            return;
        }
        chosen = value;
        Config::data()["backgroundPath"] = chosen;
        Config::save();
    }

    int blur() {
        load();
        if (userBlur) {
            return *userBlur;
        }
        return defaultBlur(ThemePaintSpec::current().background);
    }

    bool customBlur() {
        load();
        return userBlur.has_value();
    }

    void setBlur(int percent) {
        load();
        percent = std::clamp(percent, 0, 100);
        const ThemePaintSpec::BackgroundSpec& spec = ThemePaintSpec::current().background;
        if (percent == defaultBlur(spec)) {
            if (!userBlur) {
                return;
            }
            userBlur.reset();
            Config::data().erase("backgroundBlur");
        } else {
            if (userBlur == percent) {
                return;
            }
            userBlur = percent;
            Config::data()["backgroundBlur"] = percent;
        }
        blurUnsaved = true;
    }

    void resetBlur() {
        load();
        bool hadKey = Config::data().is_object() && Config::data().contains("backgroundBlur");
        if (!userBlur && !hadKey) {
            return;
        }
        userBlur.reset();
        if (hadKey) {
            Config::data().erase("backgroundBlur");
        }
        blurUnsaved = false;
        Config::save();
    }

    bool preparing() {
        return working && decoding;
    }

    void poll() {
        load();
        if (!NewUi::mouseDown) {
            saveBlur();
        }
        std::shared_ptr<Prepared> result;
        {
            std::lock_guard<std::mutex> guard(lock);
            result.swap(finished);
        }
        Key key = currentKey();
        if (result) {
            working = false;
            decoding = false;
            if (worker.joinable()) {
                worker.join();
            }
            if (result->key == key || (result->ok && result->key.source == key.source)) {
                accept(*result);
                key = currentKey();
            }
        }
        if (key.empty()) {
            failedSource.reset();
            release();
            return;
        }
        if (working) {
            UiState::keepAnimating();
            return;
        }
        if ((shownKey && *shownKey == key) || (failedSource && *failedSource == key.source)) {
            return;
        }
        start(key);
        UiState::keepAnimating();
    }

    void shutdown() {
        saveBlur();
        if (worker.joinable()) {
            worker.join();
        }
        {
            std::lock_guard<std::mutex> guard(lock);
            finished.reset();
        }
        working = false;
        decoding = false;
        sampled = false;
        release();
    }
}
