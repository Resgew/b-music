#include "ui/imgui/screens/music/MusicMenus.h"
#include "ui/imgui/screens/music/SongSelection.h"
#include "ui/imgui/screens/playlist/CreatePlaylistDialog.h"
#include "ui/imgui/screens/messages/ShareDialog.h"
#include "ui/imgui/screens/library/CloudMatchDialog.h"
#include "ui/imgui/screens/library/LocalBindDialog.h"
#include "app/music/Account.h"
#include "app/music/Comments.h"
#include "app/music/Downloads.h"
#include "app/music/Library.h"
#include "app/music/LocalIndex.h"
#include "app/music/Playlists.h"
#include "app/music/Shelf.h"
#include "app/player/Player.h"
#include "app/system/Notices.h"
#include "app/system/Platform.h"
#include "app/system/Text.h"
#include "ui/imgui/menu/MenuItems.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/screens/follow/FollowPage.h"
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/shell/Appearance.h"
#include "ui/imgui/screens/shell/MainWindow.h"

#include <algorithm>
#include <filesystem>
#include <memory>

namespace MusicMenus {

    namespace {
        constexpr float WIDTH = 190.0f;
        constexpr float MENU_COVER = 20.0f;
        constexpr float MENU_COVER_RADIUS = 4.0f;

        std::shared_ptr<MenuItem> separator() {
            return std::make_shared<SeparatorMenuItem>();
        }

        void tidy(MenuItems& items) {
            MenuItems out;
            for (const auto& item : items) {
                bool gap = item->itemSeparator();
                if (gap && (out.empty() || out.back()->itemSeparator())) {
                    continue;
                }
                out.push_back(item);
            }
            while (!out.empty() && out.back()->itemSeparator()) {
                out.pop_back();
            }
            items = std::move(out);
        }

        void copyLink(const std::string& link) {
            UiInput::setClipboard(link);
            Notices::add(Notices::Kind::Done, "链接已复制", 1500);
        }

        std::string localPath(const MusicSearch::Song& song) {
            if (!song.file.empty()) {
                return song.file;
            }
            if (song.id <= 0) {
                return std::string();
            }
            std::string path = LocalIndex::bestPath(song.id);
            if (!path.empty()) {
                return path;
            }
            return Downloads::pathOf(song.id);
        }

        std::string shareLink(Share::Kind kind, std::int64_t id) {
            const char* prefix = kind == Share::Kind::Album ? "https://music.163.com/album?id="
                    : kind == Share::Kind::Playlist         ? "https://music.163.com/playlist?id="
                                                            : "https://music.163.com/song?id=";
            return prefix + std::to_string(id);
        }

        MenuItems shareItems(Share::Kind kind, std::int64_t id, const std::string& name, const std::string& detail,
                             const std::string& cover, std::function<void()> toEvent) {
            if (Appearance::hideCommunity()) {
                return {};
            }
            MenuItems items;
            if (toEvent) {
                items.push_back(ActionMenuItem::make("分享到动态", Icon::USERS, toEvent));
            }
            ShareDialog::Subject subject{kind, id, name, detail, cover};
            items.push_back(
                    ActionMenuItem::make("发送给好友", Icon::MESSAGE, [subject] { ShareDialog::open(subject); }));
            return items;
        }

        using Ids = std::shared_ptr<const std::vector<std::int64_t>>;

        MenuItems collectItems(Ids songs) {
            MenuItems items;
            items.push_back(ActionMenuItem::make("新建歌单", Icon::PLUS, [songs] {
                CreatePlaylistDialog::open([songs](std::int64_t id) { Playlists::addTracks(id, *songs); });
            }));
            items.push_back(separator());
            for (const Library::Playlist& playlist : Library::created()) {
                std::int64_t target = playlist.id;
                bool liked = target == Library::liked();
                items.push_back(coverItem(liked ? std::string("我喜欢的音乐") : playlist.name, playlist.cover,
                                          liked ? Icon::HEART : Icon::LIST_MUSIC, [target, songs] {
                                              if (target == Library::liked()) {
                                                  if (songs->size() == 1) {
                                                      Library::like(songs->front(), true);
                                                  } else {
                                                      Library::likeMany(*songs, true);
                                                  }
                                              } else {
                                                  Playlists::addTracks(target, *songs);
                                              }
                                          }));
            }
            return items;
        }

        void openCollect(std::int64_t song, float x, float y, bool above) {
            if (song <= 0) {
                return;
            }
            auto ids = std::make_shared<const std::vector<std::int64_t>>(std::vector<std::int64_t>{song});
            if (above) {
                NewUi::openMenuAbove("song#collect", collectItems(ids), x, y, WIDTH);
            } else {
                NewUi::openMenu("song#collect", collectItems(ids), x, y, WIDTH);
            }
        }
    }

    void collect(std::int64_t song, float x, float y) {
        openCollect(song, x, y, false);
    }

    void collectAbove(std::int64_t song, float right, float bottom) {
        openCollect(song, right, bottom, true);
    }

    void batch(std::shared_ptr<const Batch> data, Operation action, float x, float y, float width) {
        using Op = Operation;
        auto ids = std::shared_ptr<const std::vector<std::int64_t>>(data, &data->ids);
        bool collect = !ids->empty() && Account::signedIn();
        bool download = !ids->empty() && data->source != LOCAL && data->source != SongSelection::DOWNLOADS;
        auto play = [data] { Player::playAll(data->songs); };
        auto next = [data] { Player::playNext(data->songs); };
        auto save = [data] {
            std::vector<MusicSearch::Song> songs;
            for (const auto& song : data->songs) {
                if (song.id > 0 && song.file.empty()) {
                    songs.push_back(song);
                }
            }
            if (!songs.empty()) {
                Downloads::add(songs);
            } else {
                Notices::add(Notices::Kind::Info, "所选歌曲已有本地文件", 2000);
            }
        };
        const std::string owner = "songs#batch";
        switch (action) {
            case Op::Play: return play();
            case Op::Next: return next();
            case Op::Download: return save();
            case Op::Collect:
                if (collect) {
                    NewUi::openMenuAbove(owner + "#collect", collectItems(ids), x, y, WIDTH);
                }
                return;
            default: break;
        }
        bool context = action == Op::Context;
        MenuItems items;
        if (context) {
            items.push_back(ActionMenuItem::make("播放选中的 " + std::to_string(data->songs.size()) + " 首",
                                                 Icon::PLAY, play));
        }
        if ((context || width < 760) && !Player::temporary()) {
            items.push_back(ActionMenuItem::make("下一首播放", Icon::LIST_MUSIC, next));
        }
        if (data->source != SongSelection::QUEUE && !Player::temporary()) {
            items.push_back(ActionMenuItem::make("加入播放队列", Icon::LIST_ORDERED,
                                                 [data] { Player::appendQueue(data->songs); }));
        }
        if (collect) {
            if (context || width < 470) {
                items.push_back(ActionMenuItem::make("收藏到歌单", Icon::FOLDER_PLUS)->nest(collectItems(ids)));
            }
            if (data->source != Library::liked() && Library::liked() > 0) {
                items.push_back(ActionMenuItem::make("添加到我喜欢的音乐", Icon::HEART,
                                                     [ids] { Library::likeMany(*ids, true); }));
            }
        }
        if (download && (context || width < 760)) {
            items.push_back(ActionMenuItem::make("下载", Icon::DOWNLOAD, save));
        }
        items.push_back(ActionMenuItem::make("复制歌曲信息", Icon::COPY, [data] {
            std::string text;
            for (const auto& song : data->songs) {
                if (!text.empty()) {
                    text += "\n";
                }
                text += song.name + " - " + song.artists;
            }
            UiInput::setClipboard(text);
            Notices::add(Notices::Kind::Done, "已复制歌曲信息", 1500);
        }));
        auto remove = [&](const std::string& label, std::function<void()> run) {
            items.push_back(separator());
            items.push_back(ActionMenuItem::make(label + "（" + std::to_string(data->songs.size()) + " 首）",
                                                 Icon::TRASH, std::move(run))->dangerous()->confirmFirst());
        };
        auto source = data->source;
        if (source == SongSelection::QUEUE) {
            remove("从播放队列移除", [data] {
                if (Player::queueRevision() == data->revision) {
                    Player::removeQueueItems(data->slots);
                    Notices::add(Notices::Kind::Done, "已从播放队列移除 " + std::to_string(data->slots.size()) + " 首", 2000);
                } else {
                    Notices::add(Notices::Kind::Info, "播放队列已变化，请重新选择", 2000);
                }
            });
        } else if (source == CLOUD && !data->cloudIds.empty()) {
            remove("从网盘删除", [data] { Shelf::removeMany(data->cloudIds); });
        } else if (source == SongSelection::DOWNLOADS) {
            remove("移除下载记录", [data] {
                Downloads::removeRecords(data->tasks);
            });
        } else if (source > 0 && !ids->empty() && source == Library::liked()) {
            remove("取消喜欢", [ids] { Library::likeMany(*ids, false); });
        } else if (source > 0 && !ids->empty() && Library::owns(source)) {
            remove("从歌单移除", [source, ids] { Playlists::removeTracks(source, *ids); });
        }
        if (context) {
            NewUi::openMenu(owner, items, x, y, WIDTH);
        } else {
            NewUi::openMenuAbove(owner, items, x, y, WIDTH);
        }
    }

    void song(const MusicSearch::Song& song, std::int64_t playlist, float x, float y) {
        MusicSearch::Song target = song;
        if (playlist > 0 && target.sourceId <= 0 && target.sourceType.empty()) {
            target.sourceId = playlist;
            target.sourceType = "list";
        }
        NewUi::openMenu(
                "menu#song",
                [target, playlist] {
                    MenuItems items;
                    auto available = [target] { return !Player::copyrightLocked(target); };
                    items.push_back(ActionMenuItem::make("播放", Icon::PLAY, [target] {
                                        Player::playNow(target);
                                    })->enabledIf(available));
                    items.push_back(ActionMenuItem::make("下一首播放", Icon::LIST_MUSIC, [target] {
                                        Player::playNext({target});
                                    })->enabledIf([available] { return !Player::temporary() && available(); }));
                    if (target.id > 0) {
                        items.push_back(ActionMenuItem::make("歌曲详情", Icon::INFO,
                                                             [target] { MainWindow::showSong(target, true); }));
                        std::string count = Comments::countLabel(Comments::Kind::Song, target.id);
                        items.push_back(ActionMenuItem::make(
                                count.empty() ? std::string("查看评论") : "查看评论(" + count + ")", Icon::COMMENTS,
                                [target] { MainWindow::showSong(target); }));
                    }
                    items.push_back(separator());
                    MenuItems copy;
                    for (const auto& [label, text] : {std::pair{"歌曲名", target.name},
                                                     std::pair{"歌手", target.artists},
                                                     std::pair{"专辑名", target.album}}) {
                        if (!text.empty()) {
                            copy.push_back(ActionMenuItem::make(label, Icon::COPY, [text] {
                                UiInput::setClipboard(text);
                                Notices::add(Notices::Kind::Done, "已复制", 1500);
                            }));
                        }
                    }
                    if (!copy.empty()) {
                        items.push_back(ActionMenuItem::make("复制音乐信息", Icon::COPY)->nest(copy));
                    }
                    if (target.id > 0) {
                        if (Account::signedIn() && !Library::created().empty()) {
                            auto ids = std::make_shared<std::vector<std::int64_t>>(1, target.id);
                            items.push_back(ActionMenuItem::make("收藏", Icon::FOLDER_PLUS)->nest(collectItems(ids)));
                        }
                        if (!Appearance::hideCommunity()) {
                            items.push_back(ActionMenuItem::make("分享", Icon::SHARE)
                                                    ->nest(shareItems(Share::Kind::Song, target.id, target.name,
                                                                      target.artists, target.cover,
                                                                      [target] { FollowPage::shareSong(target); })));
                        }
                        items.push_back(ActionMenuItem::make("复制链接", Icon::COPY, [target] {
                            copyLink("https://music.163.com/song?id=" + std::to_string(target.id));
                        }));
                    }
                    if (playlist == LOCAL && !target.file.empty()) {
                        std::optional<LocalIndex::IndexedFile> indexed = LocalIndex::findByPath(target.file);
                        items.push_back(separator());
                        if (indexed && indexed->file.id > 0) {
                            std::int64_t fileId = indexed->file.id;
                            items.push_back(ActionMenuItem::make(indexed->bound() ? "重新绑定歌曲" : "绑定歌曲", Icon::LINK,
                                                                 [entry = *indexed, target] {
                                                                     LocalBindDialog::openBind(entry, target);
                                                                 }));
                            if (indexed->bound()) {
                                items.push_back(ActionMenuItem::make("解除绑定", Icon::CLOSE, [fileId] {
                                    if (LocalIndex::unbind(fileId)) {
                                        Notices::add(Notices::Kind::Done, "已解除绑定", 2000);
                                    } else {
                                        Notices::add(Notices::Kind::Failed, "解除绑定失败", 2500);
                                    }
                                }));
                                std::vector<LocalIndex::IndexedFile> siblings =
                                        LocalIndex::findBySongId(indexed->songId());
                                int availableCount = 0;
                                for (const LocalIndex::IndexedFile& sib : siblings) {
                                    if (sib.file.available) {
                                        availableCount++;
                                    }
                                }
                                if (availableCount > 1) {
                                    if (indexed->preferred()) {
                                        items.push_back(ActionMenuItem::make("已是首选文件", Icon::CHECK, [] {})
                                                                ->enabledIf([] { return false; }));
                                    } else {
                                        items.push_back(ActionMenuItem::make("设为这首歌的首选文件", Icon::STAR, [fileId] {
                                            if (LocalIndex::setPreferred(fileId)) {
                                                Notices::add(Notices::Kind::Done, "已设为首选文件", 2000);
                                            } else {
                                                Notices::add(Notices::Kind::Failed, "没能设为首选文件", 2500);
                                            }
                                        }));
                                    }
                                }
                            }
                        }
                        std::string filePath = target.file;
                        items.push_back(ActionMenuItem::make("定位文件", Icon::FOLDER_OPEN, [filePath] {
                            Platform::reveal(Text::toPath(filePath));
                        }));
                        items.push_back(ActionMenuItem::make("文件信息", Icon::INFO, [indexed, target] {
                            LocalBindDialog::openTechInfo(indexed, target);
                        }));
                    } else {
                        std::string path = localPath(target);
                        if (!path.empty()) {
                            items.push_back(ActionMenuItem::make("打开文件所在目录", Icon::FOLDER_OPEN, [path] {
                                Platform::reveal(Text::toPath(path));
                            }));
                        } else if (target.id > 0) {
                            items.push_back(ActionMenuItem::make("下载", Icon::DOWNLOAD, [target] {
                                                Downloads::add(target);
                                            })->enabledIf(available));
                        }
                    }
                    if (playlist == CLOUD) {
                        const Shelf::Cloud& cloud = Shelf::cloud();
                        auto stored = std::find_if(
                                cloud.items.begin(), cloud.items.end(),
                                [&target](const Shelf::Stored& item) { return item.song.id == target.id; });
                        if (stored != cloud.items.end()) {
                            Shelf::Stored entry = *stored;
                            items.push_back(separator());
                            items.push_back(ActionMenuItem::make("匹配纠错", Icon::LINK,
                                                                 [entry] { CloudMatchDialog::open(entry); }));
                            std::int64_t cloudId = entry.cloudId;
                            items.push_back(ActionMenuItem::make("从网盘删除", Icon::TRASH,
                                                                 [cloudId] { Shelf::remove(cloudId); })
                                                    ->dangerous()
                                                    ->confirmFirst());
                        }
                    }
                    if (playlist > 0 && target.id > 0 && Library::owns(playlist)) {
                        items.push_back(separator());
                        items.push_back(ActionMenuItem::make("从歌单中删除", Icon::TRASH,
                                                             [target, playlist] {
                                                                 if (playlist == Library::liked()) {
                                                                     Library::like(target.id, false, target.name);
                                                                 } else {
                                                                     Playlists::removeTracks(playlist, {target.id});
                                                                 }
                                                             })
                                                ->dangerous()
                                                ->confirmFirst());
                    }
                    tidy(items);
                    return items;
                },
                x, y, WIDTH);
    }

    void shareSong(const MusicSearch::Song& song, float x, float y) {
        if (song.id <= 0) {
            return;
        }
        if (Appearance::hideCommunity()) {
            copyLink(shareLink(Share::Kind::Song, song.id));
            return;
        }
        MusicSearch::Song target = song;
        NewUi::openMenu(
                "menu#share",
                [target] {
                    MenuItems items = shareItems(Share::Kind::Song, target.id, target.name, target.artists,
                                                 target.cover, [target] { FollowPage::shareSong(target); });
                    std::string link = shareLink(Share::Kind::Song, target.id);
                    items.push_back(ActionMenuItem::make("复制链接", Icon::COPY, [link] { copyLink(link); }));
                    return items;
                },
                x, y, WIDTH);
    }

    void share(Share::Kind kind, std::int64_t id, const std::string& name, const std::string& detail,
               const std::string& cover, float x, float y) {
        if (id <= 0) {
            return;
        }
        if (Appearance::hideCommunity()) {
            copyLink(shareLink(kind, id));
            return;
        }
        NewUi::openMenu(
                "menu#share",
                [kind, id, name, detail, cover] {
                    std::function<void()> toEvent;
                    if (kind == Share::Kind::Playlist) {
                        toEvent = [id, name, detail] { FollowPage::sharePlaylist(id, name, detail); };
                    }
                    MenuItems items = shareItems(kind, id, name, detail, cover, toEvent);
                    std::string link = shareLink(kind, id);
                    items.push_back(ActionMenuItem::make("复制链接", Icon::COPY, [link] { copyLink(link); }));
                    return items;
                },
                x, y, WIDTH);
    }

    void playlist(std::int64_t id, const std::string& name, const std::string& creator, float x, float y) {
        if (id <= 0) {
            return;
        }
        NewUi::openMenu(
                "menu#playlist",
                [id, name, creator] {
                    MenuItems items;
                    items.push_back(
                            ActionMenuItem::make("查看歌单", Icon::LIST_MUSIC, [id] { MainWindow::showPlaylist(id); }));
                    items.push_back(
                            ActionMenuItem::make("播放", Icon::PLAY, [id] { Playlists::tracks(id, Player::playAll); }));
                    items.push_back(ActionMenuItem::make("下一首播放", Icon::LIST_ORDERED, [id] {
                                        Playlists::tracks(id, Player::playNext);
                                    })->enabledIf([] { return !Player::temporary(); }));
                    items.push_back(separator());
                    if (Account::signedIn() && !Appearance::hideCommunity()) {
                        items.push_back(ActionMenuItem::make("分享", Icon::SHARE)
                                                ->nest(shareItems(Share::Kind::Playlist, id, name, creator,
                                                                  std::string(), [id, name, creator] {
                                                                      FollowPage::sharePlaylist(id, name, creator);
                                                                  })));
                    }
                    items.push_back(ActionMenuItem::make("复制链接", Icon::COPY, [id] {
                        copyLink("https://music.163.com/playlist?id=" + std::to_string(id));
                    }));
                    items.push_back(ActionMenuItem::make("下载全部", Icon::DOWNLOAD, [id] {
                        Playlists::tracks(id,
                                          [](const std::vector<MusicSearch::Song>& songs) { Downloads::add(songs); });
                    }));
                    if (Library::owns(id) && id != Library::liked()) {
                        items.push_back(separator());
                        items.push_back(ActionMenuItem::make("删除歌单", Icon::TRASH, [id] { Playlists::remove(id); })
                                                ->dangerous()
                                                ->confirmFirst());
                    } else if (Library::subscribes(id)) {
                        items.push_back(separator());
                        items.push_back(ActionMenuItem::make(
                                                "取消收藏", Icon::BOOKMARK,
                                                [id, name] { Library::subscribe({id, name, std::string()}, false); })
                                                ->dangerous()
                                                ->confirmFirst());
                    }
                    tidy(items);
                    return items;
                },
                x, y, WIDTH);
    }

    std::shared_ptr<ActionMenuItem> coverItem(const std::string& text, const std::string& cover, int fallback,
                                              std::function<void()> action) {
        auto item = ActionMenuItem::make(text, fallback, std::move(action));
        item->paintIcon([cover, fallback](float cx, float cy) {
            MusicRows::cover(cover, cx - MENU_COVER * 0.5f, cy - MENU_COVER * 0.5f, MENU_COVER, MENU_COVER_RADIUS,
                             fallback);
        });
        return item;
    }

    std::function<void(float x, float y)> playlistOpener(std::int64_t id, const std::string& name,
                                                         const std::string& creator) {
        return [id, name, creator](float x, float y) { playlist(id, name, creator, x, y); };
    }
}
