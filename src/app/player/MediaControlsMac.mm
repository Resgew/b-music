#include "app/player/MediaControlsBackend.h"

#import <AppKit/AppKit.h>
#import <Foundation/Foundation.h>
#import <MediaPlayer/MediaPlayer.h>

#include <algorithm>
#include <cmath>

@interface BMusicDockProgress : NSView {
@public
    double fraction;
    BOOL paused;
}
@end

@implementation BMusicDockProgress
- (void)drawRect:(NSRect)dirty {
    (void) dirty;
    NSRect bounds = self.bounds;
    [[NSApp applicationIconImage] drawInRect:bounds];
    NSRect bar = NSMakeRect(bounds.size.width * 0.15, bounds.size.height * 0.08,
                            bounds.size.width * 0.70, bounds.size.height * 0.07);
    [[NSColor colorWithWhite:0 alpha:0.65] setFill];
    [[NSBezierPath bezierPathWithRoundedRect:bar xRadius:bar.size.height / 2 yRadius:bar.size.height / 2] fill];
    bar.size.width *= fraction;
    if (bar.size.width > 0) {
        [(paused ? [NSColor systemOrangeColor] : [NSColor whiteColor]) setFill];
        [[NSBezierPath bezierPathWithRoundedRect:bar xRadius:bar.size.height / 2 yRadius:bar.size.height / 2] fill];
    }
}
@end

namespace MediaControls::Backend {

    namespace {
        NSMutableDictionary* info = nil;
        std::uint64_t artSerial = 0;
        bool opened = false;
        BMusicDockProgress* dockProgress = nil;

        NSString* text(const std::string& value) {
            NSString* made = [NSString stringWithUTF8String:value.c_str()];
            return made != nil ? made : @"";
        }

        void publish() {
            [MPNowPlayingInfoCenter defaultCenter].nowPlayingInfo = info.count > 0 ? info : nil;
        }

        MPNowPlayingPlaybackState playback(Status status) {
            switch (status) {
                case Status::Playing:
                case Status::Changing: return MPNowPlayingPlaybackStatePlaying;
                case Status::Paused: return MPNowPlayingPlaybackStatePaused;
                default: return MPNowPlayingPlaybackStateStopped;
            }
        }

        void listen(MPRemoteCommand* command, Command action) {
            command.enabled = YES;
            [command addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent*) {
                post(action);
                return MPRemoteCommandHandlerStatusSuccess;
            }];
        }

        void fetch(const std::string& url, std::uint64_t serial) {
            NSURL* address = [NSURL URLWithString:text(url)];
            if (address == nil) {
                return;
            }
            NSURLSessionDataTask* task = [[NSURLSession sharedSession]
                      dataTaskWithURL:address
                    completionHandler:^(NSData* data, NSURLResponse*, NSError* error) {
                        if (data == nil || error != nil) {
                            return;
                        }
                        NSImage* image = [[NSImage alloc] initWithData:data];
                        if (image == nil) {
                            return;
                        }
                        dispatch_async(dispatch_get_main_queue(), ^{
                            if (opened && serial == artSerial && info.count > 0) {
                                MPMediaItemArtwork* artwork = [[MPMediaItemArtwork alloc]
                                        initWithBoundsSize:image.size
                                            requestHandler:^NSImage*(CGSize) {
                                                return image;
                                            }];
                                info[MPMediaItemPropertyArtwork] = artwork;
                                [artwork release];
                                publish();
                            }
                            [image release];
                        });
                    }];
            [task resume];
        }
    }

    bool open(void*) {
        @autoreleasepool {
            MPRemoteCommandCenter* center = [MPRemoteCommandCenter sharedCommandCenter];
            listen(center.playCommand, Command::Play);
            listen(center.pauseCommand, Command::Pause);
            listen(center.togglePlayPauseCommand, Command::Toggle);
            listen(center.stopCommand, Command::Stop);
            listen(center.nextTrackCommand, Command::Next);
            listen(center.previousTrackCommand, Command::Previous);
            center.changePlaybackPositionCommand.enabled = YES;
            [center.changePlaybackPositionCommand addTargetWithHandler:^MPRemoteCommandHandlerStatus(
                                                          MPRemoteCommandEvent* event) {
                MPChangePlaybackPositionCommandEvent* change = (MPChangePlaybackPositionCommandEvent*) event;
                post(Command::Seek, change.positionTime);
                return MPRemoteCommandHandlerStatusSuccess;
            }];
            info = [[NSMutableDictionary alloc] init];
            opened = true;
        }
        return true;
    }

    void track(const Track& track) {
        if (!opened) {
            return;
        }
        @autoreleasepool {
            artSerial++;
            [info removeAllObjects];
            if (track.id == 0 && track.title.empty()) {
                publish();
                [MPNowPlayingInfoCenter defaultCenter].playbackState = MPNowPlayingPlaybackStateStopped;
                return;
            }
            info[MPMediaItemPropertyTitle] = text(track.title);
            info[MPMediaItemPropertyArtist] = text(track.artist);
            info[MPMediaItemPropertyAlbumTitle] = text(track.album);
            info[MPMediaItemPropertyPlaybackDuration] = @(track.duration);
            info[MPNowPlayingInfoPropertyMediaType] = @(MPNowPlayingInfoMediaTypeAudio);
            publish();
            if (!track.cover.empty()) {
                fetch(track.cover, artSerial);
            }
        }
    }

    void timeline(const Timeline& timeline, bool) {
        if (!opened) {
            return;
        }
        @autoreleasepool {
            if (info.count > 0) {
                info[MPNowPlayingInfoPropertyElapsedPlaybackTime] = @(timeline.position);
                if (timeline.duration > 0.0) {
                    info[MPMediaItemPropertyPlaybackDuration] = @(timeline.duration);
                }
                info[MPNowPlayingInfoPropertyPlaybackRate] = @(timeline.status == Status::Playing ? timeline.rate : 0.0);
                info[MPNowPlayingInfoPropertyDefaultPlaybackRate] = @1.0;
                publish();
            }
            [MPNowPlayingInfoCenter defaultCenter].playbackState = playback(timeline.status);
        }
    }

    void pump() {
    }

    void progress(const Timeline& timeline) {
        @autoreleasepool {
            NSDockTile* tile = [NSApp dockTile];
            bool visible = timeline.status != Status::Stopped && std::isfinite(timeline.duration) && timeline.duration > 0;
            if (!visible) {
                if (dockProgress) {
                    tile.contentView = nil;
                    [tile display];
                    [dockProgress release];
                    dockProgress = nil;
                }
                return;
            }
            if (!dockProgress) {
                dockProgress = [[BMusicDockProgress alloc] initWithFrame:NSMakeRect(0, 0, tile.size.width, tile.size.height)];
                [dockProgress setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];
                tile.contentView = dockProgress;
            }
            dockProgress->fraction = std::isfinite(timeline.position)
                    ? std::clamp(timeline.position / timeline.duration, 0.0, 1.0) : 0.0;
            dockProgress->paused = timeline.status == Status::Paused;
            [tile display];
        }
    }

    void close() {
        if (!opened) {
            return;
        }
        @autoreleasepool {
            progress({});
            MPRemoteCommandCenter* center = [MPRemoteCommandCenter sharedCommandCenter];
            for (MPRemoteCommand* command in @[ center.playCommand, center.pauseCommand, center.togglePlayPauseCommand,
                                                center.stopCommand, center.nextTrackCommand,
                                                center.previousTrackCommand, center.changePlaybackPositionCommand ]) {
                [command removeTarget:nil];
            }
            [MPNowPlayingInfoCenter defaultCenter].nowPlayingInfo = nil;
            [MPNowPlayingInfoCenter defaultCenter].playbackState = MPNowPlayingPlaybackStateStopped;
            [info release];
            info = nil;
            opened = false;
            artSerial++;
        }
    }
}
