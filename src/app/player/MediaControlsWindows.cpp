#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif

#include "app/player/MediaControlsBackend.h"

#include <windows.h>
#include <unknwn.h>
#include <shcore.h>
#include <shlwapi.h>

#include <SystemMediaTransportControlsInterop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Storage.Streams.h>

#include <algorithm>
#include <chrono>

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
        try {
            auto interop =
                    winrt::get_activation_factory<SystemMediaTransportControls, ISystemMediaTransportControlsInterop>();
            SystemMediaTransportControls made{nullptr};
            winrt::check_hresult(interop->GetForWindow((HWND) window, winrt::guid_of<SystemMediaTransportControls>(),
                                                       winrt::put_abi(made)));
            made.IsEnabled(true);
            made.IsPlayEnabled(true);
            made.IsPauseEnabled(true);
            made.IsStopEnabled(true);
            made.IsNextEnabled(true);
            made.IsPreviousEnabled(true);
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
            controls = nullptr;
            return false;
        }
    }

    void track(const Track& track) {
        if (!controls) {
            return;
        }
        try {
            auto updater = controls.DisplayUpdater();
            updater.ClearAll();
            if (track.id == 0 && track.title.empty()) {
                updater.Update();
                return;
            }
            updater.Type(MediaPlaybackType::Music);
            auto music = updater.MusicProperties();
            music.Title(winrt::to_hstring(track.title));
            music.Artist(winrt::to_hstring(track.artist));
            music.AlbumTitle(winrt::to_hstring(track.album));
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

    void close() {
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
    }
}
