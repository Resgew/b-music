#include "ui/imgui/screens/shell/LaunchActions.h"
#include "app/music/Links.h"
#include "app/music/LocalMusic.h"
#include "app/music/MusicApi.h"
#include "app/music/MusicSearch.h"
#include "app/music/Playlists.h"
#include "app/player/Player.h"
#include "app/system/LaunchArgs.h"
#include "app/system/Notices.h"
#include "ui/imgui/screens/shell/MainWindow.h"

#include <memory>
#include <string>
#include <vector>

namespace LaunchActions {

    namespace {
        void playAlbum(std::int64_t id) {
            MusicApi::request<b_music_base_ncm::AlbumDetailResult>(
                    [id](MusicApi::Client& client) { return client.get_album_detail(id); },
                    [id](MusicApi::Result<b_music_base_ncm::AlbumDetailResult> result) {
                        if (!result || !result->is_success) {
                            return;
                        }
                        std::vector<MusicSearch::Song> songs;
                        for (const b_music_base_ncm::MusicDetail& detail : result->songs) {
                            MusicSearch::Song song = MusicSearch::songFrom(detail);
                            if (song.cover.empty()) {
                                song.cover = result->pic_url;
                            }
                            song.sourceId = id;
                            song.sourceType = "album";
                            songs.push_back(std::move(song));
                        }
                        if (!songs.empty()) {
                            Player::playAll(songs);
                        }
                    });
        }
    }

    void apply() {
        const LaunchArgs::Options& options = LaunchArgs::current();

        if (!options.files.empty()) {
            LocalMusic::dropFiles(options.files);
        }

        bool autoPlay = options.autoPlay && options.files.empty();
        if (options.links.empty()) {
            if (autoPlay) {
                Player::resume();
            }
            return;
        }

        auto claimed = std::make_shared<bool>(!autoPlay);
        auto openTarget = [claimed](Links::Target target) {
            bool play = false;
            if (!*claimed && (target.kind == Links::Kind::Song || target.kind == Links::Kind::Playlist ||
                              target.kind == Links::Kind::Album)) {
                *claimed = true;
                play = true;
            }
            switch (target.kind) {
                case Links::Kind::Song: {
                    std::int64_t id = target.id;
                    MusicApi::request<b_music_base_ncm::MusicDetail>(
                            [id](MusicApi::Client& client) { return client.get_song_detail(id); },
                            [play](MusicApi::Result<b_music_base_ncm::MusicDetail> result) {
                                if (result && result->song_id > 0) {
                                    MusicSearch::Song song = MusicSearch::songFrom(*result);
                                    MainWindow::showSong(song);
                                    if (play) {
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
                    if (play) {
                        Playlists::tracks(target.id, Player::playAll);
                    }
                    break;
                case Links::Kind::Album:
                    MainWindow::showAlbum(target.id);
                    if (play) {
                        playAlbum(target.id);
                    }
                    break;
                case Links::Kind::Artist: MainWindow::showArtist(target.id); break;
                case Links::Kind::User: MainWindow::showUser(target.id); break;
                case Links::Kind::Mv: MainWindow::showMv(target.id); break;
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
}
