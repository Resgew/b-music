#include "app/music/MusicSearch.h"
#include "app/music/MusicApi.h"

#include <nlohmann/json.hpp>

#include <chrono>
#include <initializer_list>
#include <functional>
#include <utility>

namespace MusicSearch {

    namespace {
        using Clock = std::chrono::steady_clock;
        using b_music_base_ncm::SearchType;
        using b_music_base_ncm::TypedSearchResult;

        constexpr auto DELAY = std::chrono::milliseconds(300);
        constexpr int SONG_LIMIT = 10;
        constexpr int OTHER_LIMIT = 4;

        std::string pending;
        std::string started;
        Clock::time_point deadline;
        int serial = 0;
        int outstanding = 0;
        Results shown;
        std::string failure;
        constexpr auto HOT_REFRESH = std::chrono::minutes(10);
        constexpr auto RETRY = std::chrono::seconds(30);
        constexpr int SUGGEST_LIMIT = 6;
        std::vector<HotWord> hot;
        bool hotLoading = false;
        Clock::time_point hotAt;
        std::string hintShown;
        std::string hintReal;
        bool hintLoading = false;
        Clock::time_point hintAt;

        std::string joined(const std::vector<std::string>& names) {
            std::string out;
            for (const std::string& name : names) {
                if (name.empty()) {
                    continue;
                }
                if (!out.empty()) {
                    out += " / ";
                }
                out += name;
            }
            return out;
        }

        Song songOf(const b_music_base_ncm::MusicDetail& song, std::uint64_t session) {
            Song out;
            out.id = song.song_id;
            out.name = song.name;
            out.artists = joined(song.singers);
            out.artistNames = song.singers;
            out.artistIds = song.singer_ids;
            out.artistIds.resize(out.artistNames.size(), 0);
            out.translation = song.translations.empty() ? std::string() : song.translations.front();
            out.album = song.album;
            out.albumId = song.album_id;
            out.mvId = song.mv_id;
            out.cover = song.pic_url;
            out.durationMs = song.duration;
            out.vip = song.need_vip || song.fee == 1;
            out.copyright = copyrightOf(song);
            out.copyrightSession = session;
            return out;
        }

        Artist artistOf(const b_music_base_ncm::ArtistBrief& artist) {
            Artist out;
            out.id = artist.id;
            out.name = artist.name;
            out.avatar = artist.pic_url.empty() ? artist.avatar_url : artist.pic_url;
            out.alias = joined(artist.aliases);
            out.songs = artist.music_size;
            out.albums = artist.album_size;
            return out;
        }

        Album albumOf(const b_music_base_ncm::AlbumBrief& album) {
            Album out;
            out.id = album.id;
            out.name = album.name;
            out.artists = joined(album.artists);
            out.cover = album.pic_url;
            out.tracks = album.size;
            out.published = album.publish_time;
            return out;
        }

        Playlist playlistOf(const b_music_base_ncm::PlaylistSummary& playlist) {
            Playlist out;
            out.id = playlist.id;
            out.name = playlist.name;
            out.cover = playlist.cover_img_url;
            out.creator = playlist.creator.nickname;
            out.creatorId = playlist.creator.user_id;
            out.tracks = playlist.track_count;
            out.plays = playlist.play_count;
            return out;
        }

        void fill(SearchType type, const TypedSearchResult& found, std::uint64_t session) {
            switch (type) {
                case SearchType::Song:
                    shown.songs.clear();
                    for (const b_music_base_ncm::MusicDetail& song : found.songs) {
                        Song track = songOf(song, session);
                        track.sourceType = "search";
                        shown.songs.push_back(std::move(track));
                    }
                    break;
                case SearchType::Artist:
                    shown.artists.clear();
                    for (const b_music_base_ncm::ArtistBrief& artist : found.artists) {
                        shown.artists.push_back(artistOf(artist));
                    }
                    break;
                case SearchType::Album:
                    shown.albums.clear();
                    for (const b_music_base_ncm::AlbumBrief& album : found.albums) {
                        shown.albums.push_back(albumOf(album));
                    }
                    break;
                case SearchType::Playlist:
                    shown.playlists.clear();
                    for (const b_music_base_ncm::PlaylistSummary& playlist : found.playlists) {
                        shown.playlists.push_back(playlistOf(playlist));
                    }
                    break;
                default: break;
            }
        }

        void fetch(const std::string& text, SearchType type, int limit, int ticket) {
            MusicApi::request<TypedSearchResult>(
                    [text, type, limit](MusicApi::Client& client) { return client.search_typed(text, type, limit); },
                    [type, ticket, session = MusicApi::sessionId()](MusicApi::Result<TypedSearchResult> result) {
                        if (ticket != serial) {
                            return;
                        }
                        outstanding--;
                        if (!result) {
                            if (failure.empty()) {
                                failure = MusicApi::describe(result.error());
                            }
                            return;
                        }
                        fill(type, *result, session);
                    });
        }

        void start(const std::string& text) {
            started = text;
            int ticket = ++serial;
            outstanding = 4;
            failure.clear();
            fetch(text, SearchType::Song, SONG_LIMIT, ticket);
            fetch(text, SearchType::Artist, OTHER_LIMIT, ticket);
            fetch(text, SearchType::Album, OTHER_LIMIT, ticket);
            fetch(text, SearchType::Playlist, OTHER_LIMIT, ticket);
            MusicApi::request<std::vector<std::string>>(
                    [text](MusicApi::Client& client) { return client.get_search_suggest(text, "mobile"); },
                    [ticket, text](MusicApi::Result<std::vector<std::string>> result) {
                        if (ticket != serial || !result) {
                            return;
                        }
                        shown.suggestions.clear();
                        for (const std::string& word : *result) {
                            if (!word.empty() && word != text && shown.suggestions.size() < SUGGEST_LIMIT) {
                                shown.suggestions.push_back(word);
                            }
                        }
                    });
        }
    }

    void query(const std::string& text) {
        if (text == pending) {
            return;
        }
        pending = text;
        if (text.empty()) {
            clear();
            return;
        }
        deadline = Clock::now() + DELAY;
    }

    void submit(const std::string& text) {
        pending = text;
        if (text.empty()) {
            clear();
            return;
        }
        if (text != started || (outstanding == 0 && !failure.empty())) {
            start(text);
        }
    }

    void clear() {
        ++serial;
        pending.clear();
        started.clear();
        outstanding = 0;
        shown = {};
        failure.clear();
    }

    void poll() {
        if (pending.empty() || pending == started || Clock::now() < deadline || !MusicApi::ready()) {
            return;
        }
        start(pending);
    }

    bool searching() {
        return outstanding > 0 || (!pending.empty() && pending != started);
    }

    const Results& results() {
        return shown;
    }

    const std::string& problem() {
        return failure;
    }

    const std::vector<HotWord>& hotWords() {
        bool due = Clock::now() - hotAt > (hot.empty() ? RETRY : HOT_REFRESH) || hotAt == Clock::time_point();
        if (due && !hotLoading && MusicApi::ready()) {
            hotLoading = true;
            hotAt = Clock::now();
            MusicApi::request<std::vector<b_music_base_ncm::HotSearchItem>>(
                    [](MusicApi::Client& client) { return client.get_hot_search_list(); },
                    [](MusicApi::Result<std::vector<b_music_base_ncm::HotSearchItem>> result) {
                        hotLoading = false;
                        hotAt = Clock::now();
                        if (!result || result->empty()) {
                            return;
                        }
                        hot.clear();
                        for (const b_music_base_ncm::HotSearchItem& item : *result) {
                            if (!item.search_word.empty()) {
                                hot.push_back({item.search_word, item.content, item.icon_type != 0});
                            }
                        }
                    });
        }
        return hot;
    }

    const std::string& hintWord() {
        bool due = Clock::now() - hintAt > (hintReal.empty() ? RETRY : HOT_REFRESH) || hintAt == Clock::time_point();
        if (due && !hintLoading && MusicApi::ready()) {
            hintLoading = true;
            hintAt = Clock::now();
            MusicApi::request<b_music_base_ncm::DefaultSearchKeyword>(
                    [](MusicApi::Client& client) { return client.get_default_search_keyword(); },
                    [](MusicApi::Result<b_music_base_ncm::DefaultSearchKeyword> result) {
                        hintLoading = false;
                        hintAt = Clock::now();
                        if (!result || result->code != 200 || result->real_keyword.empty()) {
                            return;
                        }
                        hintReal = result->real_keyword;
                        hintShown = result->show_keyword.empty() ? result->real_keyword : result->show_keyword;
                    });
        }
        return hintShown;
    }

    const std::string& hintQuery() {
        return hintReal;
    }

    namespace {
        constexpr int PAGE_SIZE = 30;

        std::string detailText;
        int detailSerial = 0;
        Listing listings[KIND_COUNT];
        BestMatch bestMatch;

        SearchType typeOf(Kind kind) {
            switch (kind) {
                case Kind::Songs: return SearchType::Song;
                case Kind::Playlists: return SearchType::Playlist;
                case Kind::Podcasts: return SearchType::DjRadio;
                case Kind::Albums: return SearchType::Album;
                case Kind::Artists: return SearchType::Artist;
                case Kind::Mvs: return SearchType::Mv;
                case Kind::Users: return SearchType::User;
                case Kind::Lyrics: return SearchType::Lyric;
                case Kind::Voices: return SearchType::Voice;
            }
            return SearchType::Song;
        }

        std::string text(const nlohmann::json& node, std::initializer_list<const char*> path) {
            const nlohmann::json* at = &node;
            for (const char* key : path) {
                if (!at->is_object()) {
                    return {};
                }
                auto found = at->find(key);
                if (found == at->end()) {
                    return {};
                }
                at = &*found;
            }
            return at->is_string() ? at->get<std::string>() : std::string();
        }

        std::int64_t number(const nlohmann::json& node, std::initializer_list<const char*> path) {
            const nlohmann::json* at = &node;
            for (const char* key : path) {
                if (!at->is_object()) {
                    return 0;
                }
                auto found = at->find(key);
                if (found == at->end()) {
                    return 0;
                }
                at = &*found;
            }
            return at->is_number() ? at->get<std::int64_t>() : 0;
        }

        std::string first(std::initializer_list<std::string> values) {
            for (const std::string& value : values) {
                if (!value.empty()) {
                    return value;
                }
            }
            return {};
        }

        std::string plainLine(const std::string& line) {
            std::string out;
            bool tag = false;
            for (char c : line) {
                if (c == '<') {
                    tag = true;
                } else if (c == '>' && tag) {
                    tag = false;
                } else if (!tag) {
                    out += c;
                }
            }
            while (!out.empty() && (out.back() == '\r' || out.back() == ' ')) {
                out.pop_back();
            }
            size_t lead = out.find_first_not_of(' ');
            return lead == std::string::npos ? std::string() : out.substr(lead);
        }

        std::vector<std::string> lyricLines(const nlohmann::json& song) {
            std::vector<std::string> lines;
            auto lyrics = song.find("lyrics");
            if (lyrics == song.end()) {
                return lines;
            }
            std::string block;
            if (lyrics->is_object()) {
                block = text(*lyrics, {"txt"});
            } else if (lyrics->is_array()) {
                for (const nlohmann::json& line : *lyrics) {
                    if (line.is_string()) {
                        block += line.get<std::string>() + "\n";
                    }
                }
            } else if (lyrics->is_string()) {
                block = lyrics->get<std::string>();
            }
            std::vector<std::string> raw;
            size_t start = 0;
            while (start <= block.size()) {
                size_t end = block.find('\n', start);
                raw.push_back(block.substr(start, end == std::string::npos ? std::string::npos : end - start));
                if (end == std::string::npos) {
                    break;
                }
                start = end + 1;
            }
            size_t hit = 0;
            for (size_t i = 0; i < raw.size(); i++) {
                if (raw[i].find("<b>") != std::string::npos) {
                    hit = i;
                    break;
                }
            }
            for (size_t i = hit; i < raw.size() && lines.size() < 2; i++) {
                std::string line = plainLine(raw[i]);
                if (!line.empty()) {
                    lines.push_back(line);
                }
            }
            return lines;
        }

        void lyricsOf(const std::string& raw, Listing& out, const TypedSearchResult& found, std::uint64_t session) {
            nlohmann::json doc = nlohmann::json::parse(raw, nullptr, false);
            const nlohmann::json* songs = nullptr;
            if (doc.is_object() && doc.contains("result") && doc["result"].is_object() &&
                doc["result"].contains("songs") && doc["result"]["songs"].is_array()) {
                songs = &doc["result"]["songs"];
            }
            for (size_t i = 0; i < found.songs.size(); i++) {
                Song song = songOf(found.songs[i], session);
                song.sourceType = "search";
                if (songs != nullptr && i < songs->size() && (*songs)[i].is_object()) {
                    song.lyric = lyricLines((*songs)[i]);
                }
                out.songs.push_back(std::move(song));
            }
        }

        size_t voicesOf(const std::string& raw, Listing& out) {
            nlohmann::json doc = nlohmann::json::parse(raw, nullptr, false);
            if (!doc.is_object() || !doc.contains("result") || !doc["result"].is_object()) {
                return 0;
            }
            const nlohmann::json& result = doc["result"];
            const nlohmann::json* list = nullptr;
            for (const char* key : {"resources", "voices", "voiceList", "programs"}) {
                auto found = result.find(key);
                if (found != result.end() && found->is_array()) {
                    list = &*found;
                    break;
                }
            }
            if (list == nullptr) {
                return 0;
            }
            for (const nlohmann::json& item : *list) {
                if (!item.is_object()) {
                    continue;
                }
                Voice voice;
                voice.id = number(item, {"id"});
                if (voice.id == 0) {
                    voice.id = number(item, {"resourceId"});
                }
                voice.name = first({text(item, {"name"}), text(item, {"baseInfo", "name"}),
                                    text(item, {"resourceName"}), text(item, {"title"})});
                voice.cover = first({text(item, {"coverUrl"}), text(item, {"baseInfo", "coverUrl"}),
                                     text(item, {"picUrl"}), text(item, {"baseInfo", "picUrl"})});
                voice.host = first({text(item, {"dj", "nickname"}), text(item, {"baseInfo", "dj", "nickname"}),
                                    text(item, {"baseInfo", "djName"}), text(item, {"nickname"})});
                voice.durationMs = number(item, {"duration"});
                if (voice.durationMs == 0) {
                    voice.durationMs = number(item, {"baseInfo", "duration"});
                }
                if (!voice.name.empty()) {
                    out.voices.push_back(std::move(voice));
                }
            }
            return list->size();
        }

        void append(Kind kind, Listing& into, Listing& page) {
            into.songs.insert(into.songs.end(), page.songs.begin(), page.songs.end());
            into.playlists.insert(into.playlists.end(), page.playlists.begin(), page.playlists.end());
            into.podcasts.insert(into.podcasts.end(), page.podcasts.begin(), page.podcasts.end());
            into.albums.insert(into.albums.end(), page.albums.begin(), page.albums.end());
            into.artists.insert(into.artists.end(), page.artists.begin(), page.artists.end());
            into.mvs.insert(into.mvs.end(), page.mvs.begin(), page.mvs.end());
            into.users.insert(into.users.end(), page.users.begin(), page.users.end());
            into.voices.insert(into.voices.end(), page.voices.begin(), page.voices.end());
            (void) kind;
        }

        void fetchPage(Kind kind) {
            Listing& state = listings[(int) kind];
            if (state.loading || !state.more || detailText.empty() || !MusicApi::ready()) {
                return;
            }
            state.loading = true;
            state.started = true;
            state.problem.clear();
            int ticket = detailSerial;
            int offset = state.offset;
            std::string words = detailText;
            MusicApi::post(
                    [kind, ticket, offset, words, session = MusicApi::sessionId()](
                            MusicApi::Client& client, std::stop_token) -> AsyncTasks::Continuation {
                        auto found = client.search_typed(words, typeOf(kind), PAGE_SIZE, offset);
                        if (!found) {
                            std::string message = MusicApi::describe(found.error());
                            return [kind, ticket, message] {
                                if (ticket != detailSerial) {
                                    return;
                                }
                                Listing& state = listings[(int) kind];
                                state.loading = false;
                                state.problem = message;
                            };
                        }
                        Listing page;
                        size_t received = 0;
                        switch (kind) {
                            case Kind::Songs:
                                for (const auto& song : found->songs) {
                                    Song track = songOf(song, session);
                                    track.sourceType = "search";
                                    page.songs.push_back(std::move(track));
                                }
                                received = found->songs.size();
                                break;
                            case Kind::Lyrics:
                                lyricsOf(found->raw_json, page, *found, session);
                                received = found->songs.size();
                                break;
                            case Kind::Playlists:
                                for (const auto& playlist : found->playlists) {
                                    page.playlists.push_back(playlistOf(playlist));
                                }
                                received = found->playlists.size();
                                break;
                            case Kind::Albums:
                                for (const auto& album : found->albums) {
                                    page.albums.push_back(albumOf(album));
                                }
                                received = found->albums.size();
                                break;
                            case Kind::Artists:
                                for (const auto& artist : found->artists) {
                                    page.artists.push_back(artistOf(artist));
                                }
                                received = found->artists.size();
                                break;
                            case Kind::Mvs:
                                for (const auto& mv : found->mvs) {
                                    page.mvs.push_back({mv.id, mv.name, mv.artist_name, mv.artist_id, mv.cover_url,
                                                        mv.play_count, mv.duration_ms, mv.publish_time});
                                }
                                received = found->mvs.size();
                                break;
                            case Kind::Users:
                                for (const auto& user : found->users) {
                                    page.users.push_back(
                                            {user.user_id, user.nickname, user.avatar_url, user.signature});
                                }
                                received = found->users.size();
                                break;
                            case Kind::Podcasts:
                                for (const auto& radio : found->dj_radios) {
                                    page.podcasts.push_back({radio.id, radio.name, radio.pic_url, radio.dj.nickname,
                                                             radio.desc, radio.program_count, radio.sub_count});
                                }
                                received = found->dj_radios.size();
                                break;
                            case Kind::Voices: received = voicesOf(found->raw_json, page); break;
                        }
                        bool more = found->has_more && received > 0;
                        return [kind, ticket, page = std::move(page), received, more]() mutable {
                            if (ticket != detailSerial) {
                                return;
                            }
                            Listing& state = listings[(int) kind];
                            state.loading = false;
                            state.offset += (int) received;
                            state.more = more;
                            append(kind, state, page);
                        };
                    },
                    [kind, ticket](const std::string&) -> AsyncTasks::Continuation {
                        return [kind, ticket] {
                            if (ticket != detailSerial) {
                                return;
                            }
                            Listing& state = listings[(int) kind];
                            state.loading = false;
                            state.problem = "请求失败，请稍后重试";
                        };
                    });
        }

        void fetchBest() {
            bestMatch = {};
            if (detailText.empty() || !MusicApi::ready()) {
                return;
            }
            bestMatch.loading = true;
            int ticket = detailSerial;
            std::string words = detailText;
            MusicApi::request<b_music_base_ncm::SearchMultimatchResult>(
                    [words](MusicApi::Client& client) { return client.get_search_multimatch(words); },
                    [ticket](MusicApi::Result<b_music_base_ncm::SearchMultimatchResult> result) {
                        if (ticket != detailSerial) {
                            return;
                        }
                        bestMatch.loading = false;
                        if (!result) {
                            return;
                        }
                        for (const auto& artist : result->artists) {
                            bestMatch.artists.push_back(artistOf(artist));
                        }
                        for (const auto& album : result->albums) {
                            bestMatch.albums.push_back(albumOf(album));
                        }
                        for (const auto& playlist : result->playlists) {
                            bestMatch.playlists.push_back(playlistOf(playlist));
                        }
                    });
        }
    }

    void begin(const std::string& words) {
        if (words == detailText) {
            return;
        }
        detailText = words;
        ++detailSerial;
        for (Listing& state : listings) {
            state = {};
        }
        fetchBest();
    }

    const std::string& current() {
        return detailText;
    }

    const Listing& listing(Kind kind) {
        return listings[(int) kind];
    }

    size_t count(Kind kind) {
        const Listing& state = listings[(int) kind];
        switch (kind) {
            case Kind::Songs:
            case Kind::Lyrics: return state.songs.size();
            case Kind::Playlists: return state.playlists.size();
            case Kind::Podcasts: return state.podcasts.size();
            case Kind::Albums: return state.albums.size();
            case Kind::Artists: return state.artists.size();
            case Kind::Mvs: return state.mvs.size();
            case Kind::Users: return state.users.size();
            case Kind::Voices: return state.voices.size();
        }
        return 0;
    }

    void load(Kind kind) {
        if (!listings[(int) kind].started) {
            fetchPage(kind);
        }
    }

    void more(Kind kind) {
        const Listing& state = listings[(int) kind];
        if (state.started && state.problem.empty()) {
            fetchPage(kind);
        }
    }

    void retry(Kind kind) {
        listings[(int) kind].problem.clear();
        fetchPage(kind);
    }

    const BestMatch& best() {
        return bestMatch;
    }

    Copyright copyrightOf(const b_music_base_ncm::MusicDetail& detail) {
        if (detail.is_cloud_disk_song) {
            return Copyright::Exempt;
        }
        if (detail.no_copyright) {
            return Copyright::Missing;
        }
        return detail.copyright_known ? Copyright::Available : Copyright::Unknown;
    }

    Song songFrom(const b_music_base_ncm::MusicDetail& detail) {
        return songOf(detail, MusicApi::sessionId());
    }

    Artist artistFrom(const b_music_base_ncm::ArtistBrief& artist) {
        return artistOf(artist);
    }

    Album albumFrom(const b_music_base_ncm::AlbumBrief& album) {
        return albumOf(album);
    }

    Playlist playlistFrom(const b_music_base_ncm::PlaylistSummary& playlist) {
        return playlistOf(playlist);
    }
}
