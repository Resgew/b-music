#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace b_music_base_ncm {
    struct MusicDetail;
    struct ArtistBrief;
    struct AlbumBrief;
    struct PlaylistSummary;
}

namespace MusicSearch {

    enum class Copyright { Unknown, Available, Missing, Exempt };

    struct Song {
        std::int64_t id = 0;
        std::string name;
        std::string artists;
        std::vector<std::int64_t> artistIds;
        std::vector<std::string> artistNames;
        std::string translation;
        std::string album;
        std::int64_t albumId = 0;
        std::int64_t mvId = 0;
        std::string cover;
        std::int64_t durationMs = 0;
        bool vip = false;
        std::vector<std::string> lyric;
        std::string file;
        std::int64_t sourceId = 0;
        std::string sourceType;
        Copyright copyright = Copyright::Unknown;
        std::uint64_t copyrightSession = 0;
    };

    Copyright copyrightOf(const b_music_base_ncm::MusicDetail& detail);
    Song songFrom(const b_music_base_ncm::MusicDetail& detail);

    struct Artist {
        std::int64_t id = 0;
        std::string name;
        std::string avatar;
        std::string alias;
        int songs = 0;
        int albums = 0;
    };

    struct Album {
        std::int64_t id = 0;
        std::string name;
        std::string artists;
        std::string cover;
        int tracks = 0;
        std::int64_t published = 0;
    };

    struct Playlist {
        std::int64_t id = 0;
        std::string name;
        std::string cover;
        std::string creator;
        std::int64_t creatorId = 0;
        int tracks = 0;
        std::int64_t plays = 0;
    };

    struct Mv {
        std::int64_t id = 0;
        std::string name;
        std::string artist;
        std::int64_t artistId = 0;
        std::string cover;
        std::int64_t plays = 0;
        std::int64_t durationMs = 0;
        std::string published;
    };

    struct User {
        std::int64_t id = 0;
        std::string nickname;
        std::string avatar;
        std::string signature;
    };

    Artist artistFrom(const b_music_base_ncm::ArtistBrief& artist);
    Album albumFrom(const b_music_base_ncm::AlbumBrief& album);
    Playlist playlistFrom(const b_music_base_ncm::PlaylistSummary& playlist);

    struct Podcast {
        std::int64_t id = 0;
        std::string name;
        std::string cover;
        std::string host;
        std::string description;
        int programs = 0;
        std::int64_t subscribers = 0;
    };

    struct Voice {
        std::int64_t id = 0;
        std::string name;
        std::string cover;
        std::string host;
        std::int64_t durationMs = 0;
    };

    struct Results {
        std::vector<Song> songs;
        std::vector<Artist> artists;
        std::vector<Album> albums;
        std::vector<Playlist> playlists;
        std::vector<std::string> suggestions;
    };

    struct HotWord {
        std::string word;
        std::string note;
        bool marked = false;
    };

    void query(const std::string& text);
    void submit(const std::string& text);
    void clear();
    void poll();
    bool searching();
    const Results& results();
    const std::string& problem();
    const std::vector<HotWord>& hotWords();
    const std::string& hintWord();
    const std::string& hintQuery();

    enum class Kind { Songs, Playlists, Podcasts, Albums, Artists, Mvs, Users, Lyrics, Voices };
    constexpr int KIND_COUNT = 9;

    struct Listing {
        std::vector<Song> songs;
        std::vector<Playlist> playlists;
        std::vector<Podcast> podcasts;
        std::vector<Album> albums;
        std::vector<Artist> artists;
        std::vector<Mv> mvs;
        std::vector<User> users;
        std::vector<Voice> voices;
        int offset = 0;
        bool more = true;
        bool loading = false;
        bool started = false;
        std::string problem;
    };

    struct BestMatch {
        std::vector<Artist> artists;
        std::vector<Album> albums;
        std::vector<Playlist> playlists;
        bool loading = false;
    };

    void begin(const std::string& text);
    const std::string& current();
    const Listing& listing(Kind kind);
    size_t count(Kind kind);
    void load(Kind kind);
    void more(Kind kind);
    void retry(Kind kind);
    const BestMatch& best();
}
