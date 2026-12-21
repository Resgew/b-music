#include "ui/imgui/screens/shell/LaunchActions.h"
#include "app/music/Links.h"
#include "app/music/LocalTags.h"
#include "app/music/MusicApi.h"
#include "app/music/MusicSearch.h"
#include "app/player/Player.h"
#include "app/system/LaunchArgs.h"
#include "app/system/Notices.h"
#include "app/system/Text.h"
#include "ui/imgui/screens/shell/MainWindow.h"

#include <memory>
#include <string>
#include <vector>

namespace LaunchActions {

    void apply() {
        const LaunchArgs::Options& options = LaunchArgs::current();

        if (!options.files.empty()) {
            std::vector<MusicSearch::Song> songs;
            songs.reserve(options.files.size());
            for (const std::filesystem::path& path : options.files) {
                MusicSearch::Song song = LocalTags::read(path);
                song.file = Text::fromPath(path);
                if (song.name.empty()) {
                    song.name = Text::fromPath(path.stem());
                }
                if (song.name.empty()) {
                    song.name = Text::fromPath(path.filename());
                }
                songs.push_back(std::move(song));
            }
            if (!songs.empty()) {
                Player::playAll(songs);
            }
        }

        bool hasKnownSongLink = false;
        bool hasSongOrShortLink = false;
        for (const std::string& link : options.links) {
            Links::Target target = Links::parse(link);
            if (target.kind == Links::Kind::Song) {
                hasKnownSongLink = true;
                hasSongOrShortLink = true;
            } else if (target.kind == Links::Kind::None && Links::shortened(link)) {
                hasSongOrShortLink = true;
            }
        }

        if (!options.links.empty()) {
            bool autoPlaySong = options.autoPlay && options.files.empty();
            auto playedSong = std::make_shared<bool>(false);
            auto openTarget = [autoPlaySong, playedSong, hasKnownSongLink](Links::Target target) {
                switch (target.kind) {
                    case Links::Kind::Song: {
                        std::int64_t id = target.id;
                        MusicApi::request<b_music_base_ncm::MusicDetail>(
                                [id](MusicApi::Client& client) { return client.get_song_detail(id); },
                                [autoPlaySong, playedSong](MusicApi::Result<b_music_base_ncm::MusicDetail> result) {
                                    if (result && result->song_id > 0) {
                                        MusicSearch::Song song = MusicSearch::songFrom(*result);
                                        MainWindow::showSong(song);
                                        if (autoPlaySong && !*playedSong) {
                                            *playedSong = true;
                                            Player::playNow(song);
                                        }
                                    } else {
                                        Notices::add(Notices::Kind::Failed, "没找到这首歌", 2000);
                                    }
                                });
                        break;
                    }
                    case Links::Kind::Playlist:
                        MainWindow::showPlaylist(target.id);
                        if (autoPlaySong && !*playedSong && !hasKnownSongLink) {
                            *playedSong = true;
                            Player::resume();
                        }
                        break;
                    case Links::Kind::Album:
                        MainWindow::showAlbum(target.id);
                        if (autoPlaySong && !*playedSong && !hasKnownSongLink) {
                            *playedSong = true;
                            Player::resume();
                        }
                        break;
                    case Links::Kind::Artist:
                        MainWindow::showArtist(target.id);
                        if (autoPlaySong && !*playedSong && !hasKnownSongLink) {
                            *playedSong = true;
                            Player::resume();
                        }
                        break;
                    case Links::Kind::User:
                        MainWindow::showUser(target.id);
                        if (autoPlaySong && !*playedSong && !hasKnownSongLink) {
                            *playedSong = true;
                            Player::resume();
                        }
                        break;
                    case Links::Kind::Mv:
                        MainWindow::showMv(target.id);
                        if (autoPlaySong && !*playedSong && !hasKnownSongLink) {
                            *playedSong = true;
                            Player::resume();
                        }
                        break;
                    default: Notices::add(Notices::Kind::Failed, "没能识别这个链接", 2000); break;
                }
            };

            for (const std::string& link : options.links) {
                Links::Target target = Links::parse(link);
                if (target.kind != Links::Kind::None) {
                    openTarget(target);
                } else {
                    Links::resolve(link, openTarget);
                }
            }
        }

        if (options.autoPlay && options.files.empty() && !hasSongOrShortLink) {
            Player::resume();
        }
    }
}
