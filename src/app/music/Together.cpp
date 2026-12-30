#include "app/music/Together.h"
#include "app/music/Account.h"
#include "app/music/MusicApi.h"
#include "app/music/MusicSearch.h"
#include "app/music/SongRights.h"
#include "app/player/Player.h"
#include "app/system/Notices.h"

#include <core/im/nim_chatroom.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>

namespace Together {

    namespace {
        namespace ncm = b_music_base_ncm;

        constexpr long long WAIT_STATUS_MS = 3000;
        constexpr long long LIVE_STATUS_MS = 10000;
        constexpr long long PULL_MS = 2500;
        constexpr long long HEARTBEAT_MS = 20000;
        constexpr long long WAIT_LIMIT_MS = 10LL * 60 * 1000;
        constexpr long long CHAT_RETRY_MS = 30000;
        constexpr long long QUIET_MS = 1500;
        constexpr long long SWITCH_QUIET_MS = 4000;
        constexpr long long LIST_QUIET_MS = 3000;
        constexpr long long PENDING_LIMIT_MS = 15000;
        constexpr double SEEK_TOLERANCE = 2.0;
        constexpr double DRIFT_LIMIT = 3.0;
        constexpr double MAX_LATE = 10.0;
        constexpr double ENDING_WINDOW = 20.0;
        constexpr long long FOLLOW_DELAY_MS = 1500;
        constexpr size_t LIST_LIMIT = 1000;
        constexpr size_t DETAIL_CHUNK = 500;
        constexpr const char* SHARE_BASE = "https://st.music.163.com/listen-together/share/?songId=";

        constexpr int PLAY_COMMAND = 20000;
        constexpr int PLAYLIST = 20001;
        constexpr int USER_JOIN = 20002;
        constexpr int ROOM_END = 20003;
        constexpr int HEARTBEAT = 20008;

        struct Mailbox {
            std::mutex mutex;
            std::vector<ncm::ListenTogetherMessage> items;
        };

        struct Snapshot {
            bool valid = false;
            std::int64_t song = 0;
            bool playing = false;
            double position = 0.0;
            long long at = 0;
            std::vector<std::int64_t> queue;
            std::string mode;
            double duration = 0.0;
            bool waiting = false;
            std::uint64_t seeks = 0;
        };

        struct Pending {
            bool active = false;
            std::int64_t song = 0;
            double seconds = 0.0;
            bool playing = true;
            long long since = 0;
        };

        struct Invite {
            std::string room;
            std::int64_t inviter = 0;
        };

        Room state;
        Friends friendState;
        int generation = 0;
        int friendSerial = 0;
        std::int64_t creator = 0;
        std::string chatroomId;
        std::unique_ptr<ncm::NimChatroom> chatroom;
        std::shared_ptr<Mailbox> mailbox;
        bool chatStarting = false;
        long long chatRetryAt = 0;

        long long startedAt = 0;
        long long statusAt = 0;
        long long pullAt = 0;
        long long heartbeatAt = 0;
        bool statusBusy = false;
        bool pullBusy = false;
        bool pullAgain = false;
        bool heartbeatBusy = false;
        bool joinBusy = false;
        int joinSerial = 0;
        long long lastPullDone = 0;
        int heartbeatMisses = 0;
        int partnerMisses = 0;

        std::int64_t clientSeq = 0;
        std::int64_t lastServerSeq = 0;
        std::int64_t listVersion = 0;
        std::vector<ncm::ListenTogetherVersion> versions;
        long long quietUntil = 0;
        std::int64_t lockedNotice = 0;
        long long listQuietUntil = 0;
        Snapshot seen;
        Pending pending;
        std::vector<std::int64_t> adopted;

        long long now() {
            using namespace std::chrono;
            return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
        }

        std::int64_t self() {
            return Account::profile().userId;
        }

        void pullList(bool force);

        std::string listMode(Player::Mode mode) {
            switch (mode) {
                case Player::Mode::Shuffle: return "RANDOM";
                case Player::Mode::Single: return "SINGLE_LOOP";
                default: return "ORDER_LOOP";
            }
        }

        void applyMode(const std::string& name) {
            if (name.empty() || listMode(Player::mode()) == name) {
                return;
            }
            if (name == "RANDOM") {
                Player::setMode(Player::Mode::Shuffle);
            } else if (name == "SINGLE_LOOP") {
                Player::setMode(Player::Mode::Single);
            } else {
                Player::setMode(Player::Mode::Loop);
            }
        }

        std::vector<std::int64_t> queueIds() {
            std::vector<std::int64_t> ids;
            for (const MusicSearch::Song& song : Player::queue()) {
                if (song.id > 0) {
                    ids.push_back(song.id);
                    if (ids.size() >= LIST_LIMIT) {
                        break;
                    }
                }
            }
            return ids;
        }

        Snapshot capture() {
            Snapshot snapshot;
            snapshot.valid = true;
            const MusicSearch::Song* song = Player::current();
            snapshot.song = song != nullptr && song->id > 0 ? song->id : 0;
            Player::State status = Player::state();
            snapshot.playing = status == Player::State::Playing || status == Player::State::Loading;
            snapshot.position = Player::position();
            snapshot.at = now();
            snapshot.queue = queueIds();
            snapshot.mode = listMode(Player::mode());
            snapshot.duration = Player::duration();
            snapshot.waiting = Player::waiting();
            snapshot.seeks = Player::seeks();
            return snapshot;
        }

        Member memberOf(const ncm::ListenTogetherUser& user) {
            Member member;
            member.id = user.user_id;
            member.nickname = user.nickname;
            member.avatar = user.avatar_url;
            return member;
        }

        Member partnerOf(const ncm::ListenTogetherRoomInfo& info) {
            std::int64_t me = self();
            for (const ncm::ListenTogetherUser& user : info.users) {
                if (user.user_id > 0 && user.user_id != me) {
                    return memberOf(user);
                }
            }
            return {};
        }

        void stopChat() {
            if (chatroom) {
                chatroom->stop();
                chatroom.reset();
            }
            mailbox.reset();
            chatStarting = false;
        }

        void resetSync() {
            clientSeq = 0;
            lastServerSeq = 0;
            listVersion = 0;
            versions.clear();
            quietUntil = 0;
            lockedNotice = 0;
            listQuietUntil = 0;
            seen = Snapshot{};
            pending = Pending{};
            adopted.clear();
            statusAt = 0;
            pullAt = 0;
            heartbeatAt = 0;
            statusBusy = false;
            pullBusy = false;
            pullAgain = false;
            heartbeatBusy = false;
            lastPullDone = 0;
            heartbeatMisses = 0;
            partnerMisses = 0;
            chatRetryAt = 0;
        }

        void forgetInvites() {
            for (Friend& item : friendState.items) {
                item.inviting = false;
                item.invited = false;
            }
        }

        void finish(const std::string& message, bool endRoom) {
            std::string room = state.id;
            Stage was = state.stage;
            stopChat();
            ++generation;
            state = Room{};
            state.problem = message;
            resetSync();
            forgetInvites();
            creator = 0;
            chatroomId.clear();
            if (endRoom && !room.empty() && MusicApi::ready()) {
                MusicApi::request<bool>(
                        [room](MusicApi::Client& client) { return client.listen_together_end_room(room); },
                        [](MusicApi::Result<bool>) {});
            }
            if (!message.empty() && (was == Stage::Waiting || was == Stage::Live)) {
                Notices::add(Notices::Kind::Info, message, 3000);
            }
        }

        void lost(const ncm::Error& error) {
            if (error.status == 488) {
                finish("一起听已结束", false);
            }
        }

        void startChat() {
            if (chatStarting || chatroomId.empty() || !MusicApi::ready()) {
                return;
            }
            chatStarting = true;
            int serial = generation;
            std::string nickname = Account::profile().nickname;
            using ChatStartInfo = std::pair<ncm::ImCredentials, ncm::HttpConfig>;
            MusicApi::request<ChatStartInfo>(
                    [](MusicApi::Client& client) -> MusicApi::Result<ChatStartInfo> {
                        auto creds = client.get_im_credentials();
                        if (!creds) {
                            return creds.error();
                        }
                        return ChatStartInfo{std::move(*creds), client.http().config()};
                    },
                    [serial, nickname](MusicApi::Result<ChatStartInfo> result) {
                        if (serial != generation) {
                            return;
                        }
                        chatStarting = false;
                        chatRetryAt = now() + CHAT_RETRY_MS;
                        if (!result || result->first.code != 200 || result->first.account.empty() ||
                            result->first.token.empty()) {
                            return;
                        }
                        auto box = std::make_shared<Mailbox>();
                        mailbox = box;
                        chatroom = std::make_unique<ncm::NimChatroom>();
                        ncm::NimCredentials credentials{result->first.app_key, result->first.account,
                                                        result->first.token};
                        chatroom->start(
                                std::move(credentials), chatroomId, nickname,
                                [box](ncm::NimChatroomMessage message) {
                                    ncm::ListenTogetherMessage parsed;
                                    if (!ncm::CloudMusicClient::parse_listen_together_message(message.attach, parsed)) {
                                        return;
                                    }
                                    std::lock_guard lock(box->mutex);
                                    box->items.push_back(std::move(parsed));
                                },
                                std::move(result->second));
                    });
        }

        void pushList(const std::string& type) {
            if (state.id.empty()) {
                return;
            }
            std::vector<std::int64_t> ids = queueIds();
            if (ids.empty()) {
                return;
            }
            std::int64_t me = self();
            bool found = false;
            for (ncm::ListenTogetherVersion& version : versions) {
                if (version.user_id == me) {
                    version.version = std::max(version.version, listVersion) + 1;
                    listVersion = version.version;
                    found = true;
                }
            }
            if (!found) {
                listVersion += 1;
                versions.push_back({me, listVersion});
            }
            ncm::ListenTogetherPlaylistChange change;
            change.command_type = type;
            change.play_mode = listMode(Player::mode());
            change.versions = versions;
            change.display_list = ids;
            change.random_list = ids;
            listQuietUntil = now() + LIST_QUIET_MS;
            std::string room = state.id;
            int serial = generation;
            MusicApi::request<bool>(
                    [room, change](MusicApi::Client& client) {
                        return client.listen_together_report_playlist(room, change);
                    },
                    [serial](MusicApi::Result<bool> result) {
                        if (serial == generation && !result) {
                            lost(result.error());
                        }
                    });
        }

        void pushCommand(const std::string& type, std::int64_t former, std::int64_t target, double seconds,
                         bool playing) {
            if (state.id.empty() || target <= 0) {
                return;
            }
            ncm::ListenTogetherCommand command;
            command.command_type = type;
            command.play_status = playing ? "PLAY" : "PAUSE";
            command.progress_ms = std::max<std::int64_t>(0, (std::int64_t) std::llround(seconds * 1000.0));
            command.former_song_id = former > 0 ? former : target;
            command.target_song_id = target;
            command.client_seq = ++clientSeq;
            std::string room = state.id;
            int serial = generation;
            MusicApi::request<bool>(
                    [room, command](MusicApi::Client& client) {
                        return client.listen_together_report_command(room, command);
                    },
                    [serial](MusicApi::Result<bool> result) {
                        if (serial == generation && !result) {
                            lost(result.error());
                        }
                    });
        }

        void pushCurrent(const std::string& type) {
            Snapshot current = capture();
            if (current.song > 0) {
                pushCommand(type, current.song, current.song, current.position, current.playing);
            }
        }

        void shareState() {
            pushList("REPLACE");
            pushCurrent("PROGRESS");
            seen = capture();
        }

        void applyCommand(const ncm::ListenTogetherCommand& command, bool force, bool refetch, long long issuedAt) {
            bool fresh = command.server_seq <= 0 || command.server_seq > lastServerSeq;
            if (!force && !fresh) {
                return;
            }
            std::int64_t target = command.target_song_id;
            if ((command.user_id != 0 && command.user_id == self()) || target <= 0) {
                lastServerSeq = std::max(lastServerSeq, command.server_seq);
                return;
            }
            const std::vector<MusicSearch::Song>& queue = Player::queue();
            size_t index = queue.size();
            for (size_t i = 0; i < queue.size(); i++) {
                if (queue[i].id == target) {
                    index = i;
                    break;
                }
            }
            if (index == queue.size()) {
                if (refetch) {
                    pullList(true);
                }
                return;
            }
            lastServerSeq = std::max(lastServerSeq, command.server_seq);
            if (SongRights::pending(queue[index])) {
                SongRights::whenReady(queue[index], [serial = generation, seq = lastServerSeq, command, issuedAt] {
                    if (serial == generation && seq == lastServerSeq) {
                        applyCommand(command, true, false, issuedAt);
                    }
                });
                return;
            }
            if (Player::copyrightLocked(queue[index])) {
                if (lockedNotice != queue[index].id) {
                    lockedNotice = queue[index].id;
                    Notices::add(Notices::Kind::Failed, "无版权", 3000);
                }
                Player::pause();
                syncLocalPause();
                quietUntil = now() + QUIET_MS;
                return;
            }
            lockedNotice = 0;
            bool playing = command.play_status != "PAUSE";
            double late = playing ? std::clamp((double) (now() - issuedAt) / 1000.0, 0.0, MAX_LATE) : 0.0;
            double seconds = (double) command.progress_ms / 1000.0 + late;
            const MusicSearch::Song* song = Player::current();
            if (song == nullptr || song->id != target) {
                Player::jump(index);
                if (!Player::current() || Player::current()->id != target) {
                    return;
                }
                if (seconds > 0.5) {
                    Player::seek(seconds);
                }
                pending = Pending{true, target, seconds, playing, now()};
                quietUntil = now() + SWITCH_QUIET_MS;
                return;
            }
            if (std::fabs(Player::position() - seconds) > SEEK_TOLERANCE) {
                Player::seek(seconds);
            }
            Player::State status = Player::state();
            if (playing && status == Player::State::Paused) {
                Player::resume();
            } else if (!playing && (status == Player::State::Playing || status == Player::State::Loading)) {
                Player::pause();
            }
            quietUntil = now() + QUIET_MS;
        }

        void adoptList(const ncm::ListenTogetherPlaylist& list, bool force, long long issuedAt) {
            std::vector<std::int64_t> ids = list.display_list;
            adopted = ids;
            ncm::ListenTogetherCommand command = list.command;
            bool hasCommand = list.has_command;
            std::string mode = list.play_mode;
            int serial = generation;
            pullBusy = true;
            MusicApi::request<std::vector<ncm::MusicDetail>>(
                    [ids](MusicApi::Client& client) -> MusicApi::Result<std::vector<ncm::MusicDetail>> {
                        std::vector<ncm::MusicDetail> all;
                        for (size_t i = 0; i < ids.size(); i += DETAIL_CHUNK) {
                            size_t count = std::min(DETAIL_CHUNK, ids.size() - i);
                            auto part = client.get_songs_detail(std::span<const std::int64_t>(ids.data() + i, count));
                            if (!part) {
                                return part.error();
                            }
                            all.insert(all.end(), part->begin(), part->end());
                        }
                        return all;
                    },
                    [serial, ids, command, hasCommand, mode, force,
                     issuedAt](MusicApi::Result<std::vector<ncm::MusicDetail>> result) {
                        if (serial != generation) {
                            return;
                        }
                        pullBusy = false;
                        if (!result) {
                            return;
                        }
                        std::unordered_map<std::int64_t, const ncm::MusicDetail*> byId;
                        for (const ncm::MusicDetail& detail : *result) {
                            byId[detail.song_id] = &detail;
                        }
                        std::vector<MusicSearch::Song> songs;
                        for (std::int64_t id : ids) {
                            auto found = byId.find(id);
                            if (found != byId.end()) {
                                songs.push_back(MusicSearch::songFrom(*found->second));
                            }
                        }
                        if (songs.empty()) {
                            return;
                        }
                        const MusicSearch::Song* current = Player::current();
                        std::int64_t target = hasCommand && command.target_song_id > 0 ? command.target_song_id
                                : current != nullptr                                   ? current->id
                                                                                       : 0;
                        size_t index = 0;
                        for (size_t i = 0; i < songs.size(); i++) {
                            if (songs[i].id == target) {
                                index = i;
                                break;
                            }
                        }
                        bool playing =
                                hasCommand ? command.play_status != "PAUSE" : Player::state() == Player::State::Playing;
                        applyMode(mode);
                        Player::replaceQueue(songs, index, playing);
                        quietUntil = now() + SWITCH_QUIET_MS;
                        if (hasCommand) {
                            applyCommand(command, force, false, issuedAt);
                        }
                        seen = capture();
                    });
        }

        void absorbList(const ncm::ListenTogetherPlaylist& list, bool force, long long issuedAt) {
            std::int64_t me = self();
            std::int64_t mine = 0;
            for (const ncm::ListenTogetherVersion& version : list.versions) {
                if (version.user_id == me) {
                    mine = version.version;
                }
            }
            if (!list.versions.empty()) {
                std::int64_t own = std::max(listVersion, mine);
                versions = list.versions;
                bool found = false;
                for (ncm::ListenTogetherVersion& version : versions) {
                    if (version.user_id == me) {
                        version.version = own;
                        found = true;
                    }
                }
                if (!found && own > 0) {
                    versions.push_back({me, own});
                }
            }
            bool stale = mine < listVersion || now() < listQuietUntil;
            bool differs = list.has_list && !list.display_list.empty() && list.display_list != queueIds() &&
                    (force || list.display_list != adopted);
            if (differs && (force || !stale)) {
                adoptList(list, force, issuedAt);
                return;
            }
            if (list.has_list && !stale && !list.play_mode.empty() && list.play_mode != listMode(Player::mode())) {
                applyMode(list.play_mode);
                quietUntil = now() + QUIET_MS;
            }
            if (list.has_command) {
                applyCommand(list.command, force, false, issuedAt);
            }
        }

        void pullList(bool force) {
            if (state.id.empty()) {
                return;
            }
            if (pullBusy) {
                pullAgain = true;
                return;
            }
            pullBusy = true;
            pullAgain = false;
            pullAt = now();
            std::string room = state.id;
            int serial = generation;
            MusicApi::request<ncm::ListenTogetherPlaylist>(
                    [room](MusicApi::Client& client) { return client.listen_together_playlist(room); },
                    [serial, force](MusicApi::Result<ncm::ListenTogetherPlaylist> result) {
                        if (serial != generation) {
                            return;
                        }
                        pullBusy = false;
                        if (!result) {
                            lost(result.error());
                            return;
                        }
                        if (result->code == 488) {
                            finish("一起听已结束", false);
                            return;
                        }
                        if (result->code != 200) {
                            return;
                        }
                        long long done = now();
                        long long issued = force || lastPullDone == 0 ? done : done - (done - lastPullDone) / 2;
                        lastPullDone = done;
                        absorbList(*result, force, issued);
                        if (pullAgain && !pullBusy) {
                            pullList(false);
                        }
                    });
        }

        void joined(const Member& partner) {
            state.partner = partner;
            state.stage = Stage::Live;
            partnerMisses = 0;
            std::string name = partner.nickname.empty() ? std::string("好友") : partner.nickname;
            Notices::add(Notices::Kind::Info, name + " 加入了一起听", 3000);
            shareState();
            pullAt = now();
        }

        void checkStatus() {
            statusBusy = true;
            statusAt = now();
            int serial = generation;
            std::string room = state.id;
            MusicApi::request<ncm::ListenTogetherStatus>(
                    [](MusicApi::Client& client) { return client.listen_together_status(); },
                    [serial, room](MusicApi::Result<ncm::ListenTogetherStatus> result) {
                        if (serial != generation) {
                            return;
                        }
                        statusBusy = false;
                        if (!result || result->code != 200) {
                            return;
                        }
                        if (!result->in_room || result->room.room_id != room) {
                            finish(state.stage == Stage::Live ? "一起听已结束" : "邀请已失效", false);
                            return;
                        }
                        Member other = partnerOf(result->room);
                        if (state.stage == Stage::Waiting && other.id > 0) {
                            joined(other);
                            return;
                        }
                        if (state.stage == Stage::Live) {
                            if (other.id == 0) {
                                if (++partnerMisses >= 2) {
                                    finish("对方已离开，一起听已结束", true);
                                }
                                return;
                            }
                            partnerMisses = 0;
                            if (state.partner.id != other.id || state.partner.avatar.empty()) {
                                state.partner = other;
                            }
                        }
                    });
        }

        void heartbeat() {
            heartbeatAt = now();
            const MusicSearch::Song* song = Player::current();
            if (song == nullptr || song->id <= 0 || state.id.empty()) {
                return;
            }
            heartbeatBusy = true;
            std::string room = state.id;
            std::int64_t id = song->id;
            bool playing = Player::state() == Player::State::Playing || Player::state() == Player::State::Loading;
            auto progress = (std::int64_t) std::llround(Player::position() * 1000.0);
            int serial = generation;
            MusicApi::request<bool>(
                    [room, id, playing, progress](MusicApi::Client& client) {
                        return client.listen_together_heartbeat(room, id, playing ? "PLAY" : "PAUSE", progress);
                    },
                    [serial](MusicApi::Result<bool> result) {
                        if (serial != generation) {
                            return;
                        }
                        heartbeatBusy = false;
                        if (!result) {
                            lost(result.error());
                            return;
                        }
                        if (*result) {
                            heartbeatMisses = 0;
                        } else if (++heartbeatMisses >= 2) {
                            finish("一起听已结束", false);
                        }
                    });
        }

        void handle(const ncm::ListenTogetherMessage& message) {
            switch (message.type) {
                case PLAY_COMMAND: applyCommand(message.command, false, true, now()); break;
                case PLAYLIST: pullList(false); break;
                case USER_JOIN:
                    if (state.stage == Stage::Waiting && message.user.user_id != self()) {
                        joined(memberOf(message.user));
                    }
                    break;
                case ROOM_END: finish("对方结束了一起听", true); break;
                case HEARTBEAT:
                    if (std::find(message.ignore_users.begin(), message.ignore_users.end(), self()) ==
                        message.ignore_users.end()) {
                        pushCurrent("PROGRESS");
                    }
                    break;
                default: break;
            }
        }

        void settlePending() {
            if (!pending.active) {
                return;
            }
            long long elapsed = now() - pending.since;
            const MusicSearch::Song* song = Player::current();
            Player::State status = Player::state();
            if (song != nullptr && song->id == pending.song &&
                (status == Player::State::Playing || status == Player::State::Paused)) {
                double expected = pending.seconds + (pending.playing ? (double) elapsed / 1000.0 : 0.0);
                if (pending.seconds > 0.5 && std::fabs(Player::position() - expected) > DRIFT_LIMIT) {
                    Player::seek(expected);
                }
                if (!pending.playing && status == Player::State::Playing) {
                    Player::pause();
                } else if (pending.playing && status == Player::State::Paused) {
                    Player::resume();
                }
                pending.active = false;
                quietUntil = now() + QUIET_MS;
                return;
            }
            if (elapsed > PENDING_LIMIT_MS) {
                pending.active = false;
            }
        }

        bool ended(const Snapshot& before) {
            return before.playing && before.duration > 0.0 && before.position >= before.duration - ENDING_WINDOW;
        }

        void watchLocal() {
            Snapshot current = capture();
            if (!seen.valid || current.at < quietUntil || pending.active) {
                seen = current;
                return;
            }
            if (current.queue != seen.queue && !current.queue.empty()) {
                pushList("REPLACE");
            } else if (current.mode != seen.mode) {
                pushList("PLAYMODE_CHANGE");
            }
            if (current.song != seen.song) {
                if (current.song > 0 && (state.host || !ended(seen))) {
                    pushCommand("GOTO", seen.song, current.song, 0.0, current.playing);
                } else if (current.song > 0) {
                    pullAt = std::min(pullAt, now() - PULL_MS + FOLLOW_DELAY_MS);
                }
            } else if (current.song > 0) {
                if (current.seeks != seen.seeks) {
                    pushCommand("PROGRESS", current.song, current.song, Player::seekedTo(), current.playing);
                } else if (current.playing != seen.playing) {
                    pushCommand(current.playing ? "PLAY" : "PAUSE", current.song, current.song, current.position,
                                current.playing);
                } else if (!current.waiting && !seen.waiting) {
                    double expected = seen.position + (seen.playing ? (double) (current.at - seen.at) / 1000.0 : 0.0);
                    if (std::fabs(current.position - expected) > DRIFT_LIMIT) {
                        pushCommand("PROGRESS", current.song, current.song, current.position, current.playing);
                    }
                }
            }
            seen = current;
        }

        void begin(const ncm::ListenTogetherRoomInfo& info, bool host) {
            stopChat();
            resetSync();
            state.id = info.room_id;
            state.host = host;
            state.problem.clear();
            state.partner = partnerOf(info);
            state.stage = state.partner.id > 0 ? Stage::Live : Stage::Waiting;
            creator = info.creator_id;
            chatroomId = info.chat_room_id;
            startedAt = now();
            for (const ncm::ListenTogetherUser& user : info.users) {
                versions.push_back({user.user_id, 0});
            }
            startChat();
        }

        std::string decode(const std::string& text) {
            std::string out;
            for (size_t i = 0; i < text.size(); i++) {
                if (text[i] == '%' && i + 2 < text.size() && std::isxdigit((unsigned char) text[i + 1]) &&
                    std::isxdigit((unsigned char) text[i + 2])) {
                    out.push_back((char) std::stoi(text.substr(i + 1, 2), nullptr, 16));
                    i += 2;
                } else {
                    out.push_back(text[i]);
                }
            }
            return out;
        }

        std::string param(const std::string& text, const std::string& name) {
            size_t at = 0;
            while ((at = text.find(name + "=", at)) != std::string::npos) {
                bool bounded = at == 0 || text[at - 1] == '?' || text[at - 1] == '&' || text[at - 1] == ';';
                size_t from = at + name.size() + 1;
                if (!bounded) {
                    at = from;
                    continue;
                }
                size_t to = from;
                while (to < text.size()) {
                    unsigned char c = (unsigned char) text[to];
                    if (c == '&' || c == '#' || c == '"' || c == '\'' || c <= ' ' || c >= 0x80) {
                        break;
                    }
                    to++;
                }
                return decode(text.substr(from, to - from));
            }
            return {};
        }

        bool parseOnce(const std::string& text, Invite& invite) {
            std::string room = param(text, "roomId");
            std::string inviter = param(text, "inviterId");
            if (room.empty() || inviter.empty()) {
                return false;
            }
            std::int64_t id = 0;
            for (char c : inviter) {
                if (c < '0' || c > '9') {
                    return false;
                }
                id = id * 10 + (c - '0');
            }
            if (id <= 0) {
                return false;
            }
            invite.room = room;
            invite.inviter = id;
            return true;
        }

        bool parseInvite(const std::string& text, Invite& invite) {
            std::string current = text;
            for (int round = 0; round < 3; round++) {
                if (parseOnce(current, invite)) {
                    return true;
                }
                std::string next = decode(current);
                if (next == current) {
                    break;
                }
                current = std::move(next);
            }
            return false;
        }

        std::string firstUrl(const std::string& text) {
            size_t at = text.find("http");
            if (at == std::string::npos) {
                size_t shortAt = text.find("163cn.tv/");
                if (shortAt == std::string::npos) {
                    return {};
                }
                at = shortAt;
            }
            size_t to = at;
            while (to < text.size()) {
                unsigned char c = (unsigned char) text[to];
                if (c <= ' ' || c >= 0x80 || c == '"' || c == '\'' || c == ')' || c == '(') {
                    break;
                }
                to++;
            }
            std::string url = text.substr(at, to - at);
            if (url.rfind("http", 0) != 0) {
                url = "https://" + url;
            }
            return url;
        }
    }

    const Room& room() {
        return state;
    }

    bool active() {
        return state.stage != Stage::Idle;
    }

    void syncLocalPause() {
        if (active()) {
            seen = capture();
            pending = Pending{Player::state() == Player::State::Loading, seen.song, seen.position, false, now()};
        }
    }

    std::string link() {
        if (state.id.empty()) {
            return {};
        }
        const MusicSearch::Song* song = Player::current();
        std::int64_t songId = song != nullptr && song->id > 0 ? song->id : 0;
        std::int64_t inviter = creator > 0 ? creator : self();
        return std::string(SHARE_BASE) + std::to_string(songId) + "&roomId=" + state.id +
                "&inviterId=" + std::to_string(inviter);
    }

    void create() {
        if (state.stage != Stage::Idle || !Account::signedIn() || !MusicApi::ready()) {
            return;
        }
        Player::returnFromTemporary();
        state = Room{};
        state.stage = Stage::Starting;
        int serial = ++generation;
        MusicApi::request<ncm::ListenTogetherRoom>(
                [](MusicApi::Client& client) { return client.listen_together_create_room(); },
                [serial](MusicApi::Result<ncm::ListenTogetherRoom> result) {
                    if (serial != generation) {
                        return;
                    }
                    if (!result || result->code != 200 || !result->has_room || result->room.room_id.empty()) {
                        state = Room{};
                        state.problem = !result            ? MusicApi::describe(result.error())
                                : !result->message.empty() ? result->message
                                                           : std::string("创建失败，请稍后重试");
                        return;
                    }
                    bool host = result->room.creator_id == 0 || result->room.creator_id == self();
                    begin(result->room, host);
                    if (host) {
                        shareState();
                    } else {
                        pullList(true);
                    }
                });
    }

    void join(const std::string& text) {
        if (!Account::signedIn() || !MusicApi::ready() || joinBusy || state.stage == Stage::Starting) {
            return;
        }
        Player::returnFromTemporary();
        joinBusy = true;
        std::string previous = state.id;
        if (state.stage == Stage::Idle) {
            state = Room{};
            state.stage = Stage::Joining;
        } else {
            state.problem.clear();
        }
        int serial = ++joinSerial;
        std::int64_t me = self();
        std::string input = text;
        MusicApi::request<ncm::ListenTogetherRoom>(
                [input, previous, me](MusicApi::Client& client) -> MusicApi::Result<ncm::ListenTogetherRoom> {
                    ncm::ListenTogetherRoom failed;
                    failed.code = -2;
                    Invite invite;
                    if (!parseInvite(input, invite)) {
                        std::string url = firstUrl(input);
                        for (int hop = 0; hop < 4 && !url.empty() && !parseInvite(url, invite); hop++) {
                            auto next = client.resolve_redirect(url);
                            if (!next || next->empty()) {
                                break;
                            }
                            url = *next;
                        }
                        if (invite.room.empty()) {
                            failed.message = "没有识别到一起听邀请链接";
                            return failed;
                        }
                    }
                    if (invite.inviter == me) {
                        failed.message = "这是你自己发出的邀请";
                        return failed;
                    }
                    if (invite.room == previous) {
                        failed.code = -3;
                        failed.message = "你已经在这个一起听里了";
                        return failed;
                    }
                    auto check = client.listen_together_check(invite.room);
                    if (check && check->code == 200 && !check->joinable) {
                        failed.message = check->message.empty() ? std::string("邀请已失效") : check->message;
                        return failed;
                    }
                    if (!previous.empty()) {
                        (void) client.listen_together_end_room(previous);
                    }
                    return client.listen_together_accept(invite.room, invite.inviter);
                },
                [serial](MusicApi::Result<ncm::ListenTogetherRoom> result) {
                    if (serial != joinSerial) {
                        return;
                    }
                    joinBusy = false;
                    if (!result || result->code != 200 || !result->has_room || result->room.room_id.empty()) {
                        std::string message = !result      ? MusicApi::describe(result.error())
                                : !result->message.empty() ? result->message
                                                           : std::string("加入失败，请稍后重试");
                        if (state.stage == Stage::Idle || state.stage == Stage::Joining) {
                            state = Room{};
                            state.problem = message;
                        } else {
                            Notices::add(result && result->code == -3 ? Notices::Kind::Info : Notices::Kind::Failed,
                                         message, 3000);
                        }
                        return;
                    }
                    ++generation;
                    begin(result->room, false);
                    state.stage = Stage::Live;
                    if (state.partner.id == 0) {
                        state.partner.id = result->room.creator_id;
                    }
                    pullList(true);
                });
    }

    bool recognizes(const std::string& text) {
        Invite invite;
        return parseInvite(text, invite) ||
                (text.find("163cn.tv/") != std::string::npos && text.find("一起听") != std::string::npos);
    }

    void leave() {
        if (state.stage == Stage::Idle) {
            return;
        }
        finish(std::string(), true);
    }

    const Friends& friends() {
        return friendState;
    }

    void loadFriends() {
        if (friendState.loading || !MusicApi::ready() || !Account::signedIn()) {
            return;
        }
        friendState.loading = true;
        friendState.problem.clear();
        int serial = ++friendSerial;
        MusicApi::request<std::vector<ncm::ListenTogetherFriend>>(
                [](MusicApi::Client& client) { return client.listen_together_friends(); },
                [serial](MusicApi::Result<std::vector<ncm::ListenTogetherFriend>> result) {
                    if (serial != friendSerial) {
                        return;
                    }
                    friendState.loading = false;
                    if (!result) {
                        friendState.problem = MusicApi::describe(result.error());
                        return;
                    }
                    std::vector<Friend> items;
                    for (const ncm::ListenTogetherFriend& entry : *result) {
                        Friend item;
                        item.user = memberOf(entry.user);
                        item.online = entry.online;
                        item.reason = entry.reason;
                        for (const Friend& old : friendState.items) {
                            if (old.user.id == item.user.id) {
                                item.invited = old.invited;
                                item.inviting = old.inviting;
                            }
                        }
                        items.push_back(std::move(item));
                    }
                    friendState.items = std::move(items);
                    friendState.loaded = true;
                });
    }

    void invite(std::int64_t user) {
        if (state.id.empty() || state.stage != Stage::Waiting) {
            return;
        }
        auto found = std::find_if(friendState.items.begin(), friendState.items.end(),
                                  [user](const Friend& item) { return item.user.id == user; });
        if (found == friendState.items.end() || found->inviting || found->invited) {
            return;
        }
        found->inviting = true;
        std::string room = state.id;
        int serial = generation;
        MusicApi::request<bool>(
                [room, user](MusicApi::Client& client) { return client.listen_together_invite(room, user); },
                [serial, user](MusicApi::Result<bool> result) {
                    auto item = std::find_if(friendState.items.begin(), friendState.items.end(),
                                             [user](const Friend& entry) { return entry.user.id == user; });
                    if (item == friendState.items.end()) {
                        return;
                    }
                    item->inviting = false;
                    bool sent = result && *result;
                    item->invited = sent && serial == generation;
                    if (!sent) {
                        Notices::add(Notices::Kind::Failed, "邀请没有发出去，请稍后重试", 3000);
                    }
                });
    }

    void tick() {
        if (state.stage != Stage::Waiting && state.stage != Stage::Live) {
            return;
        }
        if (!Account::signedIn()) {
            clear();
            return;
        }
        if (mailbox) {
            std::vector<ncm::ListenTogetherMessage> items;
            {
                std::lock_guard lock(mailbox->mutex);
                items.swap(mailbox->items);
            }
            int serial = generation;
            for (const ncm::ListenTogetherMessage& message : items) {
                handle(message);
                if (serial != generation) {
                    return;
                }
            }
        }
        long long time = now();
        if (chatroom) {
            ncm::NimChatroomState chat = chatroom->state();
            state.linked = chat == ncm::NimChatroomState::Connected;
            if (chat == ncm::NimChatroomState::Failed && time >= chatRetryAt) {
                stopChat();
                startChat();
            }
        } else {
            state.linked = false;
            if (!chatStarting && time >= chatRetryAt) {
                startChat();
            }
        }
        if (state.stage == Stage::Waiting && time - startedAt > WAIT_LIMIT_MS && !joinBusy) {
            finish("没有好友加入，一起听已结束", true);
            return;
        }
        if (joinBusy) {
            return;
        }
        long long statusEvery = state.stage == Stage::Waiting ? WAIT_STATUS_MS : LIVE_STATUS_MS;
        if (!statusBusy && time - statusAt >= statusEvery) {
            checkStatus();
        }
        if (state.stage == Stage::Live && !pullBusy && time - pullAt >= PULL_MS) {
            pullList(false);
        }
        if (!heartbeatBusy && time - heartbeatAt >= HEARTBEAT_MS) {
            heartbeat();
        }
        settlePending();
        watchLocal();
    }

    void shutdown() {
        std::string id = state.id;
        stopChat();
        ++generation;
        state = Room{};
        if (!id.empty() && MusicApi::ready()) {
            (void) MusicApi::client().listen_together_end_room(id);
        }
    }

    void clear() {
        stopChat();
        ++generation;
        ++friendSerial;
        ++joinSerial;
        joinBusy = false;
        state = Room{};
        friendState = Friends{};
        resetSync();
        creator = 0;
        chatroomId.clear();
    }
}
