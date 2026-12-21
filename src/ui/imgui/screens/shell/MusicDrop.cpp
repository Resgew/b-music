#include "ui/imgui/screens/shell/MusicDrop.h"

#include "app/music/LocalMusic.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/screens/player/MiniPlayer.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/theme/ThemeStyle.h"

#include "imgui.h"

#include <cmath>
#include <optional>

#if defined(_WIN32)
#include "app/system/TaskThreads.h"

#include <ole2.h>
#include <wrl/implements.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <memory>
#include <semaphore>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>
#endif

namespace MusicDrop {

    namespace {
        using LocalMusic::DropStatus;

        struct Hint {
            const char* label;
            uint32_t color;
        };

        Hint shown{};
        float visibility = 0.0f;
        bool enabled = true;

#if defined(_WIN32)
        using namespace Microsoft::WRL;

        struct Preview {
            std::vector<std::filesystem::path> files;
            DropStatus status = DropStatus::Unknown;
            std::atomic_bool cancelled = false;
            std::binary_semaphore finished{0};
            bool checking = false;
            bool candidate = false;

            bool ready() {
                if (checking && finished.try_acquire()) {
                    checking = false;
                }
                return !checking;
            }
        };

        HWND host = nullptr;
        bool initialized = false;
        bool registered = false;
        std::shared_ptr<Preview> preview;
        TaskThreads probes;

        std::vector<std::filesystem::path> paths(HDROP drop) {
            std::vector<std::filesystem::path> files;
            UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
            for (UINT i = 0; i < count; ++i) {
                UINT length = DragQueryFileW(drop, i, nullptr, 0);
                std::wstring path((size_t) length + 1, L'\0');
                if (length && DragQueryFileW(drop, i, path.data(), length + 1) == length) {
                    path.resize(length);
                    files.emplace_back(std::move(path));
                }
            }
            return files;
        }

        void clear() {
            if (preview) {
                preview->cancelled = true;
                preview.reset();
            }
        }

        bool offers(IDataObject* data, const wchar_t* name) {
            auto id = (CLIPFORMAT) RegisterClipboardFormatW(name);
            FORMATETC format{id, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
            return id && data->QueryGetData(&format) == S_OK;
        }

        DropStatus classify(const Preview& batch) {
            bool unknown = batch.files.empty();
            // Probe likely music first without changing the order passed to the player.
            for (bool audio : {true, false}) {
                for (const auto& path : batch.files) {
                    if (batch.cancelled) {
                        return DropStatus::Unknown;
                    }
                    if (LocalMusic::hasAudioExtension(path) != audio) {
                        continue;
                    }
                    auto status = LocalMusic::checkDrop(path);
                    if (status == DropStatus::Playable) {
                        return status;
                    }
                    unknown |= status == DropStatus::Unknown;
                }
                if (unknown) {
                    return DropStatus::Unknown;
                }
            }
            return DropStatus::Unplayable;
        }

        void inspect(IDataObject* data) {
            FORMATETC format{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
            STGMEDIUM medium{};
            if (FAILED(data->GetData(&format, &medium))) {
                if (data->QueryGetData(&format) == S_OK ||
                    ((offers(data, L"FileGroupDescriptorW") || offers(data, L"FileGroupDescriptor")) &&
                     !offers(data, L"UniformResourceLocatorW") && !offers(data, L"UniformResourceLocator"))) {
                    preview = std::make_shared<Preview>();
                }
                return;
            }
            std::unique_ptr<STGMEDIUM, decltype(&ReleaseStgMedium)> guard(&medium, ReleaseStgMedium);
            preview = std::make_shared<Preview>();
            if (medium.tymed != TYMED_HGLOBAL || !medium.hGlobal) {
                return;
            }
            preview->files = paths(reinterpret_cast<HDROP>(medium.hGlobal));
            preview->candidate =
                    std::any_of(preview->files.begin(), preview->files.end(), LocalMusic::hasAudioExtension);
            probes.start([batch = preview] {
                try {
                    batch->status = classify(*batch);
                } catch (...) {
                    batch->status = DropStatus::Unknown;
                }
                batch->finished.release();
            });
            // Give quick drops their effect on DragEnter. Slow files finish asynchronously.
            preview->checking = !preview->finished.try_acquire_for(std::chrono::milliseconds(8));
        }

        class Target final : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IDropTarget> {
        public:
            HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* data, DWORD keys, POINTL point, DWORD* effect) override {
                clear();
                if (data && enabled && !MiniPlayer::active()) {
                    try {
                        inspect(data);
                    } catch (...) {
                        clear();
                        *effect = DROPEFFECT_NONE;
                        return E_FAIL;
                    }
                }
                return DragOver(keys, point, effect);
            }

            HRESULT STDMETHODCALLTYPE DragOver(DWORD, POINTL, DWORD* effect) override {
                // A stationary drag may not get another DragOver before release.
                bool accept = active() && !LocalMusic::dropRestriction() &&
                        (preview->ready() ? preview->status == DropStatus::Playable : preview->candidate);
                *effect &= accept ? DROPEFFECT_COPY : DROPEFFECT_NONE;
                return S_OK;
            }

            HRESULT STDMETHODCALLTYPE DragLeave() override {
                clear();
                return S_OK;
            }

            HRESULT STDMETHODCALLTYPE Drop(IDataObject*, DWORD keys, POINTL point, DWORD* effect) override {
                DragOver(keys, point, effect);
                auto batch = std::move(preview);
                if (batch) {
                    batch->cancelled = true;
                }
                if (*effect == DROPEFFECT_COPY) {
                    try {
                        // The probe can still be reading these paths on a fast drop.
                        if (batch->checking) {
                            LocalMusic::dropFiles(batch->files);
                        } else {
                            LocalMusic::dropFiles(std::move(batch->files));
                        }
                    } catch (...) {
                        *effect = DROPEFFECT_NONE;
                        return E_FAIL;
                    }
                }
                return S_OK;
            }
        };
#else
        bool hovering = false;

        void clear() {
            hovering = false;
        }
#endif

        std::optional<Hint> hint() {
            if (!active()) {
                return {};
            }
            if (const char* reason = LocalMusic::dropRestriction()) {
                return Hint{reason, UiTheme::warning()};
            }
#if defined(_WIN32)
            if (!preview->ready()) {
                return {};
            }
            switch (preview->status) {
                case DropStatus::Unknown: return Hint{"未知文件", UiTheme::warning()};
                case DropStatus::Unplayable: return Hint{"不可播放", UiTheme::danger()};
                case DropStatus::Playable: break;
            }
#endif
            return Hint{"拖入音乐文件", UiTheme::accent()};
        }
    }

    void setEnabled(bool on) {
        enabled = on;
        if (!on) {
            clear();
            visibility = 0.0f;
        }
#if defined(_WIN32)
        if (host && !registered) {
            DragAcceptFiles(host, on);
        }
#endif
    }

#if defined(_WIN32)
    void attach(HWND hwnd) {
        host = hwnd;
        initialized = SUCCEEDED(OleInitialize(nullptr));
        if (initialized) {
            auto target = Make<Target>();
            registered = target && SUCCEEDED(RegisterDragDrop(host, target.Get()));
        }
        setEnabled(true);
    }

    void detach() {
        if (!host) {
            return;
        }
        setEnabled(false);
        if (registered) {
            RevokeDragDrop(host);
            registered = false;
        }
        if (initialized) {
            OleUninitialize();
            initialized = false;
        }
        probes.joinAll();
        host = nullptr;
    }

    void dropFiles(HDROP drop) {
        std::unique_ptr<std::remove_pointer_t<HDROP>, decltype(&DragFinish)> guard(drop, DragFinish);
        if (enabled && !MiniPlayer::active()) {
            LocalMusic::dropFiles(paths(drop));
        }
    }

    bool active() {
        return enabled && preview && !MiniPlayer::active();
    }
#else
    void onDragOver(bool inside, int, int) {
        hovering = inside && enabled && !MiniPlayer::active();
    }

    bool active() {
        return hovering && enabled && !MiniPlayer::active();
    }
#endif

    void draw(float radius) {
        auto current = hint();
        if (!current && visibility == 0.0f) {
            return;
        }
        if (current) {
            shown = *current;
        }
        bool visible = current.has_value();
        bool animate = ThemeStyle::animations();
        if (animate) {
            float step = UiRender::deltaTime() / (visible ? 0.20f : 0.16f);
            visibility = UiRender::saturate(visibility + (visible ? step : -step));
        } else {
            visibility = visible ? 1.0f : 0.0f;
        }
        if (visibility == 0.0f) {
            return;
        }
        if (!visible) {
            UiState::keepLive();
        }
        float savedAlpha = UiRender::alphaMul;
        UiRender::alphaMul *= visibility * visibility * (3.0f - 2.0f * visibility);
        float w = MainWindow::width();
        float h = MainWindow::height();
        float phase = animate ? (float) std::fmod(ImGui::GetTime() * 1.5, 1.0) : 0.0f;
        UiRender::dashedWindow(w, h, radius, UiTheme::modalScrim(), shown.color, phase);

        constexpr float SIZE = 20.0f;
        constexpr float HEIGHT = 60.0f;
        float text = UiFont::width(shown.label, UiFont::BOLD, SIZE);
        float width = text + 60.0f;
        float x = (w - width) * 0.5f;
        float y = (h - HEIGHT) * 0.5f;
        UiRender::shadow(x, y, width, HEIGHT, 14.0f, 24.0f, 6.0f, UiTheme::shadow());
        UiRender::roundRect(x, y, width, HEIGHT, 14.0f, UiTheme::surfaceRaised());
        UiRender::outline(x, y, width, HEIGHT, 14.0f, UiTheme::outlineSoft());
        UiRender::textLine(shown.label, x + 30.0f, y, HEIGHT, UiTheme::textPrimary(), UiFont::BOLD, SIZE);
        UiRender::alphaMul = savedAlpha;
    }
}
