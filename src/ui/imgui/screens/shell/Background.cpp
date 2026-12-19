#include "ui/imgui/screens/shell/Background.h"
#include "app/system/Config.h"
#include "app/system/Files.h"
#include "app/system/Json.h"
#include "app/system/Notices.h"
#include "app/system/Pixels.h"
#include "app/system/Text.h"
#include "ui/imgui/gl/ShaderUtil.h"
#include "ui/imgui/gl/UiGL.h"
#include "ui/imgui/panel/UiImages.h"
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

        struct Key {
            std::string file;
            std::string theme;
            bool stretch = false;
            float sidebarBlur = 40.0f;
            float panelBlur = 12.0f;

            bool empty() const {
                return file.empty() && theme.empty();
            }

            bool operator==(const Key& other) const = default;
        };

        struct Prepared {
            Key key;
            bool ok = false;
            Pixels sidebar;
            Pixels panel;
            float aspect = 1.0f;
            ImageSample sample;
        };

        struct Fit {
            int cropW = 0;
            int cropH = 0;
            int width = 0;
            int height = 0;
        };

        std::string chosen;
        bool loaded = false;
        uint32_t sidebarTexture = 0;
        uint32_t panelTexture = 0;
        float shownAspect = 1.0f;
        bool sampled = false;
        bool working = false;
        std::optional<Key> shownKey;
        std::optional<Key> failedKey;
        std::thread worker;
        std::mutex lock;
        std::shared_ptr<Prepared> finished;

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
                    boxPass(channel, scratch, out.width, out.height, r, true);
                    boxPass(scratch, channel, out.width, out.height, r, false);
                }
                for (size_t i = 0; i < count; i++) {
                    out.rgba[i * 4 + c] = (unsigned char) std::clamp((int) std::lround(channel[i]), 0, 255);
                }
            }
            return out;
        }

        void prepare(Prepared& result, const std::optional<ThemeStore::Source>& source) {
            const Key& key = result.key;
            std::optional<std::string> bytes;
            if (!key.file.empty()) {
                bytes = Files::read(Text::toPath(key.file));
            } else if (source) {
                bytes = ThemeStore::contents(*source);
            }
            Pixels image;
            if (!bytes || !decode(*bytes, key.stretch, image)) {
                return;
            }
            flatten(image);
            result.sidebar = blurred(image, key.sidebarBlur);
            result.panel = blurred(image, key.panelBlur);
            result.aspect = (float) image.width / (float) image.height;
            result.sample = ImageSample::of(image.rgba.data(), image.width, image.height);
            result.ok = !result.sidebar.rgba.empty() && !result.panel.rgba.empty();
        }

        void start(const Key& key) {
            std::optional<ThemeStore::Source> source;
            std::string owner;
            std::string file;
            if (key.file.empty() && ThemePaintSpec::splitSource(key.theme, owner, file)) {
                source = ThemeStore::locate(owner, file);
            }
            working = true;
            if (worker.joinable()) {
                worker.join();
            }
            worker = std::thread([key, source] {
#if defined(_WIN32)
                HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
#endif
                auto result = std::make_shared<Prepared>();
                result->key = key;
                prepare(*result, source);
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
            chosen = Json::text(Config::data(), "backgroundPath");
        }

        void release() {
            if (sidebarTexture != 0 || panelTexture != 0) {
                const GLuint textures[] = {sidebarTexture, panelTexture};
                UiGL::DeleteTextures(2, textures);
            }
            sidebarTexture = 0;
            panelTexture = 0;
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
            key.file = chosen;
            if (chosen.empty()) {
                key.theme = spec.image;
                key.stretch = spec.stretch;
            }
            key.sidebarBlur = spec.sidebarBlur;
            key.panelBlur = spec.panelBlur;
            return key;
        }

        void accept(const Prepared& result) {
            if (!result.ok) {
                release();
                failedKey = result.key;
                Notices::add(Notices::Kind::Failed,
                             result.key.file.empty() ? "无法读取主题的背景图片" : "无法读取背景图片", 4000);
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
            shownAspect = result.aspect;
            shownKey = result.key;
            failedKey.reset();
            sampled = true;
            ThemeRuntime::setImageSample(result.sample);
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
        return shownKey && shownKey->stretch ? 0.0f : shownAspect;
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
        failedKey.reset();
        if (value == chosen) {
            return;
        }
        chosen = value;
        Config::data()["backgroundPath"] = chosen;
        Config::save();
    }

    bool preparing() {
        return working;
    }

    void poll() {
        load();
        std::shared_ptr<Prepared> result;
        {
            std::lock_guard<std::mutex> guard(lock);
            result.swap(finished);
        }
        Key key = currentKey();
        if (result) {
            working = false;
            if (worker.joinable()) {
                worker.join();
            }
            if (result->key == key) {
                accept(*result);
                key = currentKey();
            }
        }
        if (key.empty()) {
            failedKey.reset();
            release();
            return;
        }
        if (working || (shownKey && *shownKey == key) || (failedKey && *failedKey == key)) {
            return;
        }
        start(key);
    }

    void shutdown() {
        if (worker.joinable()) {
            worker.join();
        }
        {
            std::lock_guard<std::mutex> guard(lock);
            finished.reset();
        }
        working = false;
        sampled = false;
        release();
    }
}
