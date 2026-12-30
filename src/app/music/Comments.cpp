#include "app/music/Comments.h"
#include "app/music/Account.h"
#include "app/music/MusicApi.h"
#include "app/system/Notices.h"

#include <algorithm>
#include <chrono>
#include <map>
#include <unordered_map>
#include <utility>

namespace Comments {

    namespace {
        constexpr int PAGE = 20;
        constexpr int FLOOR_PAGE = 20;

        using Key = std::pair<int, std::int64_t>;

        std::map<Key, Thread> threads;
        std::map<Key, std::string> bound;

        struct Count {
            int total = -1;
            bool loading = false;
        };

        std::map<Key, Count> counts;

        std::string labelOf(int total) {
            if (total < 0) {
                return std::string();
            }
            if (total < 1000) {
                return std::to_string(total);
            }
            if (total < 10000) {
                return "999+";
            }
            return std::to_string(total / 10000) + "w+";
        }
        int generation = 0;

        const std::vector<std::pair<std::string, std::string>>& emoticonList() {
            static const std::vector<std::pair<std::string, std::string>> list = {
                    {"大笑", "\U0001F603"}, {"可爱", "\U0001F60A"}, {"憨笑", "\U0001F606"}, {"色", "\U0001F60D"},
                    {"亲亲", "\U0001F619"}, {"惊恐", "\U0001F631"}, {"流泪", "\U0001F622"}, {"亲", "\U0001F61A"},
                    {"呆", "\U0001F633"},   {"哀伤", "\U0001F614"}, {"呲牙", "\U0001F601"}, {"吐舌", "\U0001F61D"},
                    {"撇嘴", "\U0001F612"}, {"怒", "\U0001F621"},   {"奸笑", "\U0001F60F"}, {"汗", "\U0001F613"},
                    {"痛苦", "\U0001F616"}, {"惶恐", "\U0001F630"}, {"生病", "\U0001F628"}, {"口罩", "\U0001F637"},
                    {"大哭", "\U0001F62D"}, {"晕", "\U0001F635"},   {"发怒", "\U0001F47F"}, {"开心", "\U0001F604"},
                    {"鬼脸", "\U0001F61C"}, {"皱眉", "\U0001F61E"}, {"流感", "\U0001F622"}, {"爱心", "\U0001F497"},
                    {"心碎", "\U0001F494"}, {"钟情", "\U0001F498"}, {"星星", "\U0001F31F"}, {"生气", "\U0001F4A2"},
                    {"便便", "\U0001F4A9"}, {"强", "\U0001F44D"},   {"弱", "\U0001F44E"},   {"拜", "\U0001F64F"},
                    {"牵手", "\U0001F46B"}, {"跳舞", "\U0001F483"}, {"禁止", "\U0001F645"}, {"这边", "\U0001F481"},
                    {"爱意", "\U0001F48F"}, {"示爱", "\U0001F491"}, {"嘴唇", "\U0001F444"}, {"狗", "\U0001F436"},
                    {"猫", "\U0001F431"},   {"猪", "\U0001F437"},   {"兔子", "\U0001F430"}, {"小鸡", "\U0001F424"},
                    {"公鸡", "\U0001F414"}, {"幽灵", "\U0001F47B"}, {"圣诞", "\U0001F385"}, {"外星", "\U0001F47D"},
                    {"钻石", "\U0001F48E"}, {"礼物", "\U0001F381"}, {"男孩", "\U0001F466"}, {"女孩", "\U0001F467"},
                    {"蛋糕", "\U0001F382"}, {"18", "\U0001F51E"},   {"圈", "\U0001F534"},   {"叉", "\U0001F6AB"}};
            return list;
        }

        const std::unordered_map<std::string, std::string>& emoticonTable() {
            static const std::unordered_map<std::string, std::string> table(emoticonList().begin(),
                                                                            emoticonList().end());
            return table;
        }

        std::string replace(const std::string& text) {
            const auto& table = emoticonTable();
            std::string out;
            size_t start = 0;
            while (start < text.size()) {
                size_t open = text.find('[', start);
                if (open == std::string::npos) {
                    break;
                }
                size_t close = text.find(']', open + 1);
                if (close == std::string::npos) {
                    break;
                }
                auto found = table.find(text.substr(open + 1, close - open - 1));
                if (found == table.end()) {
                    out.append(text, start, open + 1 - start);
                    start = open + 1;
                    continue;
                }
                out.append(text, start, open - start);
                out += found->second;
                start = close + 1;
            }
            out.append(text, start, std::string::npos);
            return out;
        }

        b_music_base_ncm::CommentResourceType resource(Kind kind) {
            switch (kind) {
                case Kind::Playlist: return b_music_base_ncm::CommentResourceType::Playlist;
                case Kind::Album: return b_music_base_ncm::CommentResourceType::Album;
                case Kind::Event: return b_music_base_ncm::CommentResourceType::Event;
                case Kind::Mv: return b_music_base_ncm::CommentResourceType::Mv;
                default: return b_music_base_ncm::CommentResourceType::Song;
            }
        }

        b_music_base_ncm::CommentSortType sortTypeOf(Kind kind, Sort sort) {
            switch (sort) {
                case Sort::Hot: return b_music_base_ncm::CommentSortType::Popular;
                case Sort::Latest: return b_music_base_ncm::CommentSortType::Latest;
                case Sort::Recommended:
                default:
                    return kind == Kind::Song ? b_music_base_ncm::CommentSortType::Recommended
                                              : b_music_base_ncm::CommentSortType::Default;
            }
        }

        std::string threadOf(Kind kind, std::int64_t id) {
            auto found = bound.find({(int) kind, id});
            return found == bound.end() ? std::string() : found->second;
        }

        Thread* find(Kind kind, std::int64_t id) {
            auto found = threads.find({(int) kind, id});
            return found == threads.end() ? nullptr : &found->second;
        }

        Floor* findFloor(Kind kind, std::int64_t id, std::int64_t parent) {
            Thread* thread = find(kind, id);
            if (thread == nullptr) {
                return nullptr;
            }
            auto found = thread->floors.find(parent);
            return found == thread->floors.end() ? nullptr : &found->second;
        }

        std::string threadFor(Kind kind, std::int64_t id, std::int64_t comment) {
            std::string fallback = threadOf(kind, id);
            Thread* thread = find(kind, id);
            if (thread == nullptr || comment <= 0) {
                return fallback;
            }
            for (const Comment& item : thread->items) {
                if (item.id == comment) {
                    return item.thread.empty() ? fallback : item.thread;
                }
            }
            for (const auto& [parent, floor] : thread->floors) {
                for (const Comment& item : floor.items) {
                    if (item.id == comment) {
                        return item.thread.empty() ? threadFor(kind, id, parent) : item.thread;
                    }
                }
            }
            return fallback;
        }

        Comment convert(const b_music_base_ncm::CommentItem& item, std::int64_t parent) {
            Comment comment;
            comment.id = item.comment_id;
            comment.userId = item.user.user_id;
            comment.nickname = item.user.nickname;
            comment.avatar = item.user.avatar_url;
            comment.content = replace(item.content);
            comment.when = item.time_str;
            comment.time = item.time;
            comment.location = item.ip_location;
            comment.likes = item.liked_count;
            comment.liked = item.liked;
            comment.replies = item.reply_count;
            comment.thread = item.thread_id;
            bool nested = item.be_replied_comment_id > 0 && item.be_replied_comment_id != parent &&
                    item.be_replied_comment_id != item.parent_comment_id;
            if (parent > 0 && nested) {
                comment.replyTo = item.be_replied_user.nickname;
                comment.target = item.be_replied_comment_id;
            }
            return comment;
        }

        bool contains(const std::vector<Comment>& items, std::int64_t id) {
            return std::any_of(items.begin(), items.end(), [id](const Comment& item) { return item.id == id; });
        }

        void apply(Kind kind, std::int64_t id, std::int64_t target, bool state) {
            Thread* thread = find(kind, id);
            if (thread == nullptr) {
                return;
            }
            auto update = [target, state](std::vector<Comment>& items) {
                for (Comment& item : items) {
                    if (item.id == target && item.liked != state) {
                        item.liked = state;
                        item.likes = std::max<std::int64_t>(0, item.likes + (state ? 1 : -1));
                    }
                }
            };
            update(thread->items);
            for (auto& [parent, floor] : thread->floors) {
                update(floor.items);
            }
        }

        std::int64_t now() {
            return std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::system_clock::now().time_since_epoch())
                    .count();
        }
    }

    std::string emoticons(const std::string& text) {
        return replace(text);
    }

    const std::vector<std::pair<std::string, std::string>>& emoticonCodes() {
        return emoticonList();
    }

    const Thread& thread(Kind kind, std::int64_t id) {
        static const Thread empty;
        if (id <= 0) {
            return empty;
        }
        auto [found, inserted] = threads.try_emplace({(int) kind, id});
        if (inserted) {
            more(kind, id);
        }
        return found->second;
    }

    void more(Kind kind, std::int64_t id) {
        Thread* thread = find(kind, id);
        if (thread == nullptr || thread->loading || !thread->more || !MusicApi::ready()) {
            return;
        }
        std::string cursor;
        const bool timeCursor =
                thread->sort == Sort::Latest || (thread->sort == Sort::Recommended && kind != Kind::Song);
        if (thread->page == 0) {
            cursor = "0";
        } else if (!thread->cursor.empty() && thread->cursor != "0") {
            cursor = thread->cursor;
        } else if (timeCursor) {
            if (!thread->items.empty() && thread->items.back().time > 0) {
                cursor = std::to_string(thread->items.back().time);
            } else {
                thread->more = false;
                return;
            }
        } else if (thread->sort == Sort::Hot) {
            cursor = "normalHot#" + std::to_string(thread->page * PAGE);
        } else {
            cursor = std::to_string(thread->page * PAGE);
        }
        thread->loading = true;
        thread->problem.clear();
        int page = thread->page + 1;
        int revision = thread->revision;
        Sort sort = thread->sort;
        int serial = generation;
        std::string bind = threadOf(kind, id);
        MusicApi::request<b_music_base_ncm::CommentListResult>(
                [kind, id, page, sort, cursor, bind](MusicApi::Client& client) {
                    return client.get_comments(resource(kind), id, page, PAGE, sortTypeOf(kind, sort), cursor, bind);
                },
                [kind, id, serial, revision, page, sort](MusicApi::Result<b_music_base_ncm::CommentListResult> result) {
                    Thread* thread = serial == generation ? find(kind, id) : nullptr;
                    if (thread == nullptr || thread->revision != revision || thread->page != page - 1) {
                        return;
                    }
                    thread->loading = false;
                    if (!result || result->code != 200) {
                        thread->problem =
                                !result ? MusicApi::describe(result.error()) : std::string("评论加载失败，请稍后重试");
                        return;
                    }
                    for (const b_music_base_ncm::CommentItem& item : result->comments) {
                        if (!contains(thread->items, item.comment_id)) {
                            thread->items.push_back(convert(item, 0));
                        }
                    }
                    thread->total = std::max({thread->total, result->total_count, (int) thread->items.size()});
                    thread->page = page;
                    const bool useTime =
                            sort == Sort::Latest || (sort == Sort::Recommended && kind != Kind::Song);
                    if (!result->cursor.empty() && result->cursor != "0") {
                        thread->cursor = result->cursor;
                    } else if (useTime && !result->comments.empty() && result->comments.back().time > 0) {
                        thread->cursor = std::to_string(result->comments.back().time);
                    } else {
                        thread->cursor = result->cursor;
                    }
                    thread->more = result->has_more && !result->comments.empty();
                });
    }

    void setSort(Kind kind, std::int64_t id, Sort sort) {
        if (id <= 0) {
            return;
        }
        auto [found, inserted] = threads.try_emplace({(int) kind, id});
        Thread& target = found->second;
        if (!inserted && target.sort == sort) {
            return;
        }
        target.sort = sort;
        target.items.clear();
        target.floors.clear();
        target.page = 0;
        target.cursor.clear();
        target.more = true;
        target.loading = false;
        target.problem.clear();
        ++target.revision;
        more(kind, id);
    }

    void toggleFloor(Kind kind, std::int64_t id, std::int64_t parent) {
        Thread* thread = find(kind, id);
        if (thread == nullptr) {
            return;
        }
        auto [found, inserted] = thread->floors.try_emplace(parent);
        found->second.open = !found->second.open;
        if (found->second.open && found->second.items.empty()) {
            moreFloor(kind, id, parent);
        }
    }

    void moreFloor(Kind kind, std::int64_t id, std::int64_t parent) {
        Floor* floor = findFloor(kind, id, parent);
        if (floor == nullptr || floor->loading || !floor->more || !MusicApi::ready()) {
            return;
        }
        floor->loading = true;
        floor->problem.clear();
        std::int64_t cursor = floor->cursor;
        int serial = generation;
        int revision = find(kind, id) != nullptr ? find(kind, id)->revision : 0;
        MusicApi::request<b_music_base_ncm::FloorCommentResult>(
                [kind, id, parent, cursor, thread = threadFor(kind, id, parent)](MusicApi::Client& client) {
                    return client.get_floor_comments(resource(kind), id, parent, FLOOR_PAGE, cursor, thread);
                },
                [kind, id, parent, cursor, serial,
                 revision](MusicApi::Result<b_music_base_ncm::FloorCommentResult> result) {
                    Thread* host = serial == generation ? find(kind, id) : nullptr;
                    Floor* floor = (host != nullptr && host->revision == revision) ? findFloor(kind, id, parent)
                                                                                   : nullptr;
                    if (floor == nullptr || floor->cursor != cursor) {
                        return;
                    }
                    floor->loading = false;
                    if (!result || result->code != 200) {
                        floor->problem =
                                !result ? MusicApi::describe(result.error()) : std::string("回复加载失败，请稍后重试");
                        return;
                    }
                    for (const b_music_base_ncm::CommentItem& item : result->comments) {
                        if (!contains(floor->items, item.comment_id)) {
                            floor->items.push_back(convert(item, parent));
                        }
                    }
                    floor->total = std::max(result->total_count > 0 ? result->total_count : floor->total,
                                            (int) floor->items.size());
                    floor->cursor = result->next_time;
                    floor->more = result->has_more && !result->comments.empty() && result->next_time > 0;
                });
    }

    void like(Kind kind, std::int64_t id, std::int64_t comment, bool on) {
        apply(kind, id, comment, on);
        int serial = generation;
        MusicApi::request<bool>(
                [kind, id, comment, on, thread = threadFor(kind, id, comment)](MusicApi::Client& client) {
                    return client.like_comment(resource(kind), id, comment, on, thread);
                },
                [kind, id, comment, on, serial](MusicApi::Result<bool> result) {
                    if (result && *result) {
                        return;
                    }
                    if (serial == generation) {
                        apply(kind, id, comment, !on);
                    }
                    Notices::add(Notices::Kind::Failed, "操作失败，请稍后重试", 3000);
                });
    }

    void remove(Kind kind, std::int64_t id, std::int64_t comment, std::int64_t parent) {
        if (comment <= 0 || !MusicApi::ready()) {
            return;
        }
        int serial = generation;
        MusicApi::request<bool>(
                [kind, id, comment, thread = threadFor(kind, id, comment)](MusicApi::Client& client) {
                    return client.delete_comment(resource(kind), id, comment, thread);
                },
                [kind, id, comment, parent, serial](MusicApi::Result<bool> result) {
                    if (!result || !*result) {
                        Notices::add(Notices::Kind::Failed,
                                     !result ? MusicApi::describe(result.error()) : std::string("删除失败，请稍后重试"),
                                     3000);
                        return;
                    }
                    Notices::add(Notices::Kind::Done, "已删除评论", 2000);
                    Thread* thread = serial == generation ? find(kind, id) : nullptr;
                    if (thread == nullptr) {
                        return;
                    }
                    auto gone = [comment](const Comment& item) { return item.id == comment; };
                    size_t before = thread->items.size();
                    thread->items.erase(std::remove_if(thread->items.begin(), thread->items.end(), gone),
                                        thread->items.end());
                    bool removed = thread->items.size() != before;
                    thread->floors.erase(comment);
                    for (auto& [key, floor] : thread->floors) {
                        size_t count = floor.items.size();
                        floor.items.erase(std::remove_if(floor.items.begin(), floor.items.end(), gone),
                                          floor.items.end());
                        if (floor.items.size() != count) {
                            floor.total = std::max(0, floor.total - 1);
                        }
                    }
                    if (parent > 0) {
                        for (Comment& item : thread->items) {
                            if (item.id == parent) {
                                item.replies = std::max(0, item.replies - 1);
                            }
                        }
                    }
                    if (removed) {
                        thread->total = std::max(0, thread->total - 1);
                    }
                });
    }

    void post(Kind kind, std::int64_t id, const std::string& content, std::int64_t replyTo, std::int64_t parent,
              std::function<void(bool)> done) {
        Thread* thread = find(kind, id);
        if (thread == nullptr || thread->posting || content.empty() || !MusicApi::ready()) {
            return;
        }
        thread->posting = true;
        int serial = generation;
        MusicApi::request<b_music_base_ncm::CommentItem>(
                [kind, id, content, replyTo,
                 thread = threadFor(kind, id, parent > 0 ? parent : replyTo)](MusicApi::Client& client) {
                    return client.add_comment(resource(kind), id, content, replyTo, thread);
                },
                [kind, id, content, replyTo, parent, serial,
                 done = std::move(done)](MusicApi::Result<b_music_base_ncm::CommentItem> result) {
                    Thread* thread = serial == generation ? find(kind, id) : nullptr;
                    if (thread != nullptr) {
                        thread->posting = false;
                    }
                    if (!result) {
                        Notices::add(Notices::Kind::Failed, MusicApi::describe(result.error()), 3000);
                        if (done) {
                            done(false);
                        }
                        return;
                    }
                    if (thread != nullptr) {
                        Comment comment = convert(*result, parent);
                        const Account::Profile& self = Account::profile();
                        if (comment.id == 0) {
                            comment.id = -now();
                        }
                        if (comment.nickname.empty()) {
                            comment.userId = self.userId;
                            comment.nickname = self.nickname;
                            comment.avatar = self.avatar;
                        }
                        if (comment.content.empty()) {
                            comment.content = replace(content);
                        }
                        if (comment.time <= 0) {
                            comment.time = now();
                        }
                        if (parent <= 0) {
                            comment.replies = 0;
                            thread->items.insert(thread->items.begin(), std::move(comment));
                            thread->total++;
                        } else {
                            if (replyTo != parent) {
                                comment.target = replyTo;
                            }
                            if (replyTo != parent && comment.replyTo.empty()) {
                                for (const Comment& item : thread->floors[parent].items) {
                                    if (item.id == replyTo) {
                                        comment.replyTo = item.nickname;
                                    }
                                }
                            }
                            for (Comment& item : thread->items) {
                                if (item.id == parent) {
                                    item.replies++;
                                }
                            }
                            Floor& floor = thread->floors[parent];
                            floor.open = true;
                            floor.items.insert(floor.items.begin(), std::move(comment));
                            floor.total++;
                            if (floor.cursor < 0 && !floor.loading) {
                                moreFloor(kind, id, parent);
                            }
                        }
                    }
                    Notices::add(Notices::Kind::Done, replyTo > 0 ? "回复已发布" : "评论已发布", 2000);
                    if (done) {
                        done(true);
                    }
                });
    }

    std::string countLabel(Kind kind, std::int64_t id) {
        if (id <= 0) {
            return std::string();
        }
        Thread* thread = find(kind, id);
        if (thread != nullptr && thread->page > 0) {
            return labelOf(thread->total);
        }
        auto [found, inserted] = counts.try_emplace({(int) kind, id});
        if (inserted && MusicApi::ready()) {
            found->second.loading = true;
            int serial = generation;
            std::string bind = threadOf(kind, id);
            MusicApi::request<b_music_base_ncm::CommentListResult>(
                    [kind, id, bind](MusicApi::Client& client) {
                        return client.get_comments(resource(kind), id, 1, 1, sortTypeOf(kind, Sort::Recommended), "0",
                                                   bind);
                    },
                    [kind, id, serial](MusicApi::Result<b_music_base_ncm::CommentListResult> result) {
                        if (serial != generation) {
                            return;
                        }
                        auto found = counts.find({(int) kind, id});
                        if (found == counts.end()) {
                            return;
                        }
                        found->second.loading = false;
                        if (result && result->code == 200) {
                            found->second.total = result->total_count;
                        }
                    });
        } else if (inserted) {
            counts.erase(found);
            return std::string();
        }
        return labelOf(found->second.total);
    }

    void bind(Kind kind, std::int64_t id, const std::string& thread) {
        if (!thread.empty()) {
            bound[{(int) kind, id}] = thread;
        }
    }

    void reset(Kind kind, std::int64_t id) {
        threads.erase({(int) kind, id});
    }

    void clear() {
        ++generation;
        threads.clear();
        counts.clear();
    }
}
