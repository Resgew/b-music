#include "app/music/Events.h"
#include "app/music/Account.h"
#include "app/music/Comments.h"
#include "app/music/MusicApi.h"
#include "app/system/Notices.h"

#include <algorithm>
#include <string>
#include <utility>

namespace Events {

    namespace {
        constexpr int PAGE = 20;

        Feed state;
        int generation = 0;

        std::string actionOf(int type) {
            switch (type) {
                case 18: return "分享单曲";
                case 19: return "分享专辑";
                case 13: return "分享歌单";
                case 17:
                case 28: return "分享节目";
                case 21:
                case 39:
                case 41: return "分享视频";
                case 22: return "转发";
                default: return std::string();
            }
        }

        std::string fileOf(const std::string& url) {
            size_t slash = url.find_last_of('/');
            std::string name = slash == std::string::npos ? url : url.substr(slash + 1);
            size_t query = name.find('?');
            return query == std::string::npos ? name : name.substr(0, query);
        }

        Item convert(const b_music_base_ncm::EventItem& event) {
            Item item;
            item.id = event.id;
            item.type = event.type;
            item.time = event.time;
            item.userId = event.user.user_id;
            item.nickname = event.user.nickname;
            item.avatar = event.user.avatar_url;
            item.action = actionOf(event.type);
            item.message = Comments::emoticons(event.message);
            item.location = event.ip_location;
            item.thread = event.thread_id;
            item.likes = event.liked_count;
            item.comments = event.comment_count;
            item.shares = event.share_count;
            item.liked = event.liked;
            for (const b_music_base_ncm::EventPicture& picture : event.pictures) {
                item.pictures.push_back({picture.url, picture.square, picture.width, picture.height});
            }
            item.resource = event.resource_type;
            item.resourceId = event.resource_id;
            if (event.has_song) {
                item.song = MusicSearch::songFrom(event.song);
                item.song.sourceType = "event";
                item.resourceName = item.song.name;
                item.resourceCover = item.song.cover;
                item.resourceDetail = item.song.artists;
            } else {
                item.resourceName = event.resource_name;
                item.resourceCover = event.resource_cover;
                item.resourceDetail = event.resource_detail;
            }
            if (!item.resourceCover.empty()) {
                std::string cover = fileOf(item.resourceCover);
                item.pictures.erase(
                        std::remove_if(item.pictures.begin(), item.pictures.end(),
                                       [&cover](const Picture& picture) { return fileOf(picture.url) == cover; }),
                        item.pictures.end());
            }
            item.forwardUser = event.forward_user;
            item.forwardMessage = Comments::emoticons(event.forward_message);
            if (item.id > 0) {
                Comments::bind(Comments::Kind::Event, item.id, item.thread);
            }
            return item;
        }

        Item* locate(std::int64_t id) {
            auto found = std::find_if(state.items.begin(), state.items.end(),
                                      [id](const Item& item) { return item.id == id; });
            return found == state.items.end() ? nullptr : &*found;
        }

        void apply(std::int64_t id, bool on) {
            Item* item = locate(id);
            if (item != nullptr && item->liked != on) {
                item->liked = on;
                item->likes = std::max(0, item->likes + (on ? 1 : -1));
            }
        }
    }

    const Feed& feed() {
        if (state.items.empty() && state.more && !state.loading && state.problem.empty() && Account::signedIn()) {
            more();
        }
        return state;
    }

    void more() {
        if (state.loading || !state.more || !MusicApi::ready() || !Account::signedIn()) {
            return;
        }
        state.loading = true;
        state.problem.clear();
        std::int64_t cursor = state.lastTime;
        int serial = generation;
        MusicApi::request<b_music_base_ncm::EventListResult>(
                [cursor](MusicApi::Client& client) { return client.get_events(PAGE, cursor); },
                [cursor, serial](MusicApi::Result<b_music_base_ncm::EventListResult> result) {
                    if (serial != generation || state.lastTime != cursor) {
                        return;
                    }
                    state.loading = false;
                    if (!result || result->code != 200) {
                        state.problem =
                                !result ? MusicApi::describe(result.error()) : std::string("动态加载失败，请稍后重试");
                        return;
                    }
                    for (const b_music_base_ncm::EventItem& event : result->events) {
                        if (locate(event.id) == nullptr) {
                            state.items.push_back(convert(event));
                        }
                    }
                    state.lastTime = result->last_time;
                    state.more = result->more && !result->events.empty() && result->last_time > 0;
                });
    }

    void refresh() {
        ++generation;
        bool posting = state.posting;
        state = Feed();
        state.posting = posting;
    }

    const Item* find(std::int64_t id) {
        return locate(id);
    }

    void like(std::int64_t id, bool on) {
        Item* item = locate(id);
        if (item == nullptr || item->thread.empty()) {
            return;
        }
        std::string thread = item->thread;
        apply(id, on);
        int serial = generation;
        MusicApi::request<bool>([thread, on](MusicApi::Client& client) { return client.like_resource(thread, on); },
                                [id, on, serial](MusicApi::Result<bool> result) {
                                    if (result && *result) {
                                        return;
                                    }
                                    if (serial == generation) {
                                        apply(id, !on);
                                    }
                                    Notices::add(Notices::Kind::Failed, "操作失败，请稍后重试", 3000);
                                });
    }

    std::string link(const Item& item) {
        return "https://music.163.com/#/event?id=" + std::to_string(item.id) + "&uid=" + std::to_string(item.userId);
    }

    void publish(const std::string& message, std::int64_t song, std::function<void(bool)> done) {
        share(song > 0 ? "song" : "noresource", song, message, std::move(done));
    }

    void share(const std::string& type, std::int64_t id, const std::string& message, std::function<void(bool)> done) {
        if (state.posting || !MusicApi::ready()) {
            return;
        }
        state.posting = true;
        MusicApi::request<bool>(
                [type, id, message](MusicApi::Client& client) { return client.share_resource(type, id, message); },
                [done = std::move(done)](MusicApi::Result<bool> result) {
                    state.posting = false;
                    bool ok = result && *result;
                    if (ok) {
                        Notices::add(Notices::Kind::Done, "动态已发布", 2000);
                        refresh();
                    } else {
                        Notices::add(Notices::Kind::Failed,
                                     !result ? MusicApi::describe(result.error()) : std::string("发布失败，请稍后重试"),
                                     3000);
                    }
                    if (done) {
                        done(ok);
                    }
                });
    }

    void clear() {
        refresh();
        state.posting = false;
    }
}
