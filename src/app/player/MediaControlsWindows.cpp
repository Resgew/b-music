#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif

#include "app/player/MediaControlsBackend.h"

#include <windows.h>
#include <unknwn.h>
#include <shcore.h>
#include <shlwapi.h>
#include <shobjidl.h>

#include <SystemMediaTransportControlsInterop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Storage.Streams.h>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace MediaControls::Backend {

    namespace {
        using winrt::Windows::Foundation::TimeSpan;
        using winrt::Windows::Media::MediaPlaybackStatus;
        using winrt::Windows::Media::MediaPlaybackType;
        using winrt::Windows::Media::PlaybackPositionChangeRequestedEventArgs;
        using winrt::Windows::Media::PlaybackRateChangeRequestedEventArgs;
        using winrt::Windows::Media::SystemMediaTransportControls;
        using winrt::Windows::Media::SystemMediaTransportControlsButton;
        using winrt::Windows::Media::SystemMediaTransportControlsButtonPressedEventArgs;
        using winrt::Windows::Media::SystemMediaTransportControlsTimelineProperties;
        using winrt::Windows::Storage::Streams::RandomAccessStreamReference;

        SystemMediaTransportControls controls{nullptr};
        winrt::event_token buttonToken{};
        winrt::event_token seekToken{};
        winrt::event_token rateToken{};
        HWND taskbarWindow = nullptr;
        ITaskbarList3* taskbar = nullptr;
        bool apartment = false;

        TimeSpan span(double seconds) {
            return std::chrono::duration_cast<TimeSpan>(std::chrono::duration<double>(std::max(0.0, seconds)));
        }

        MediaPlaybackStatus playback(Status status) {
            switch (status) {
                case Status::Playing: return MediaPlaybackStatus::Playing;
                case Status::Paused: return MediaPlaybackStatus::Paused;
                case Status::Changing: return MediaPlaybackStatus::Changing;
                default: return MediaPlaybackStatus::Stopped;
            }
        }

        void pressed(const SystemMediaTransportControls&,
                     const SystemMediaTransportControlsButtonPressedEventArgs& args) {
            switch (args.Button()) {
                case SystemMediaTransportControlsButton::Play: post(Command::Play); break;
                case SystemMediaTransportControlsButton::Pause: post(Command::Pause); break;
                case SystemMediaTransportControlsButton::Stop: post(Command::Stop); break;
                case SystemMediaTransportControlsButton::Next: post(Command::Next); break;
                case SystemMediaTransportControlsButton::Previous: post(Command::Previous); break;
                default: break;
            }
        }
    }

    bool open(void* window) {
        if (window == nullptr) {
            return false;
        }
        apartment = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
        try {
            taskbarWindow = (HWND) window;
            if (SUCCEEDED(CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER,
                                           IID_PPV_ARGS(&taskbar))) && FAILED(taskbar->HrInit())) {
                taskbar->Release();
                taskbar = nullptr;
            }
            auto interop =
                    winrt::get_activation_factory<SystemMediaTransportControls, ISystemMediaTransportControlsInterop>();
            SystemMediaTransportControls made{nullptr};
            winrt::check_hresult(interop->GetForWindow((HWND) window, winrt::guid_of<SystemMediaTransportControls>(),
                                                       winrt::put_abi(made)));
            made.IsEnabled(true);
            made.PlaybackStatus(MediaPlaybackStatus::Closed);
            buttonToken = made.ButtonPressed(&pressed);
            seekToken = made.PlaybackPositionChangeRequested(
                    [](const SystemMediaTransportControls&, const PlaybackPositionChangeRequestedEventArgs& args) {
                        post(Command::Seek, std::chrono::duration<double>(args.RequestedPlaybackPosition()).count());
                    });
            rateToken = made.PlaybackRateChangeRequested(
                    [](const SystemMediaTransportControls&, const PlaybackRateChangeRequestedEventArgs& args) {
                        post(Command::Rate, args.RequestedPlaybackRate());
                    });
            controls = made;
            return true;
        } catch (...) {
            if (taskbar) {
                taskbar->Release();
                taskbar = nullptr;
            }
            controls = nullptr;
            if (apartment) {
                CoUninitialize();
                apartment = false;
            }
            return false;
        }
    }

    void track(const Track& track) {
        if (!controls) {
            return;
        }
        try {
            bool loaded = track.id != 0 || !track.title.empty();
            controls.IsPlayEnabled(loaded);
            controls.IsPauseEnabled(loaded);
            controls.IsStopEnabled(loaded);
            controls.IsNextEnabled(loaded && !track.video);
            controls.IsPreviousEnabled(loaded && !track.video);
            auto updater = controls.DisplayUpdater();
            updater.ClearAll();
            if (!loaded) {
                updater.Update();
                return;
            }
            if (track.video) {
                updater.Type(MediaPlaybackType::Video);
                auto video = updater.VideoProperties();
                video.Title(winrt::to_hstring(track.title));
                video.Subtitle(winrt::to_hstring(track.artist));
            } else {
                updater.Type(MediaPlaybackType::Music);
                auto music = updater.MusicProperties();
                music.Title(winrt::to_hstring(track.title));
                music.Artist(winrt::to_hstring(track.artist));
                music.AlbumTitle(winrt::to_hstring(track.album));
            }
            if (track.cover) {
                const auto& bytes = track.cover->bytes;
                winrt::com_ptr<IStream> stream;
                stream.attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(bytes.data()), (UINT) bytes.size()));
                winrt::Windows::Storage::Streams::IRandomAccessStream random{nullptr};
                if (stream && SUCCEEDED(CreateRandomAccessStreamOverStream(stream.get(), BSOS_DEFAULT,
                                                                           winrt::guid_of<decltype(random)>(),
                                                                           winrt::put_abi(random)))) {
                    updater.Thumbnail(RandomAccessStreamReference::CreateFromStream(random));
                }
            }
            updater.Update();
        } catch (...) {
        }
    }

    void timeline(const Timeline& timeline, bool) {
        if (!controls) {
            return;
        }
        try {
            controls.PlaybackStatus(playback(timeline.status));
            SystemMediaTransportControlsTimelineProperties properties;
            properties.StartTime(TimeSpan{0});
            properties.MinSeekTime(TimeSpan{0});
            properties.EndTime(span(timeline.duration));
            properties.MaxSeekTime(span(timeline.duration));
            properties.Position(span(std::min(timeline.position, std::max(timeline.duration, 0.0))));
            controls.UpdateTimelineProperties(properties);
            controls.PlaybackRate(timeline.rate);
        } catch (...) {
        }
    }

    void pump() {}

    void progress(const Timeline& timeline) {
        if (!taskbar || !taskbarWindow) return;
        TBPFLAG state = TBPF_NOPROGRESS;
        if (timeline.status == Status::Changing ||
            (timeline.status == Status::Playing && !(timeline.duration > 0.0))) {
            state = TBPF_INDETERMINATE;
        } else if (timeline.status != Status::Stopped && std::isfinite(timeline.duration) && timeline.duration > 0.0) {
            state = timeline.status == Status::Paused ? TBPF_PAUSED : TBPF_NORMAL;
            double position = std::isfinite(timeline.position) ? timeline.position : 0.0;
            taskbar->SetProgressValue(taskbarWindow, (ULONGLONG) (std::clamp(position / timeline.duration, 0.0, 1.0) * 1000), 1000);
        }
        taskbar->SetProgressState(taskbarWindow, state);
    }

    void close() {
        if (taskbar) {
            taskbar->SetProgressState(taskbarWindow, TBPF_NOPROGRESS);
            taskbar->Release();
            taskbar = nullptr;
            taskbarWindow = nullptr;
        }
        if (!controls) {
            return;
        }
        try {
            controls.ButtonPressed(buttonToken);
            controls.PlaybackPositionChangeRequested(seekToken);
            controls.PlaybackRateChangeRequested(rateToken);
            controls.DisplayUpdater().ClearAll();
            controls.DisplayUpdater().Update();
            controls.PlaybackStatus(MediaPlaybackStatus::Closed);
            controls.IsEnabled(false);
        } catch (...) {
        }
        controls = nullptr;
        if (apartment) {
            CoUninitialize();
            apartment = false;
        }
    }
}
