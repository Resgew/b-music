#pragma once

#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace b_music_base_ncm {

enum class EncryptionMode : std::uint8_t {
  Weapi = 0,
  Eapi = 1,
  Xeapi = 2,
  Plain = 3,
};

enum class UserAgentType : std::uint8_t {
  Pc = 0,
  Mobile = 1,
  Client = 2,
};

enum class PhoneLoginType : int {
  Password = 1,
  Captcha = 2,
};

enum class SearchType : int {
  Song = 1,
  Album = 10,
  Artist = 100,
  Playlist = 1000,
  User = 1002,
  Mv = 1004,
  Lyric = 1006,
  DjRadio = 1009,
  Video = 1014,
  Voice = 2000,
};

enum class AudioLevel : std::uint8_t {
  Standard = 0,
  Higher = 1,
  Exhigh = 2,
  Lossless = 3,
  Hires = 4,
  Jyeffect = 5,
  Sky = 6,
  Jymaster = 7,
  Vivid = 8,
};

enum class CommentResourceType : std::uint8_t {
  Song = 0,
  Mv = 1,
  Playlist = 2,
  Album = 3,
  DjProgram = 4,
  Video = 5,
  Event = 6,
  DjRadio = 7,
};

enum class CommentSortType : int {
  Recommended = 1,
  Popular = 2,
  Latest = 3,
  Default = 99,
};

std::string_view audio_level_to_string(AudioLevel level) noexcept;
AudioLevel audio_level_from_bitrate(std::int64_t bitrate) noexcept;
AudioLevel audio_level_from_string(std::string_view level) noexcept;

struct UserInfo {
  std::int64_t user_id = -114514;
  bool is_self = false;
  std::string nickname;
  std::string avatar_url;
  std::string signature;
  int gender = 0;
  std::int64_t birthday = 0;
  int province = 0;
  int city = 0;
  int vip_type = 0;
  bool followed = false;
};

struct UserListPage {
  std::vector<UserInfo> users;
  std::int64_t last_time = 0;
  bool more = false;
};

struct UserProfileUpdate {
  std::string nickname;
  std::string signature;
  int gender = 0;
  std::int64_t birthday = 0;
  int province = 0;
  int city = 0;
};

struct NicknameCheckResult {
  int code = -1;
  bool duplicated = false;
  std::string nickname;
  std::vector<std::string> candidate_nicknames;
};

struct LoginProfile {
  bool is_login = false;
  UserInfo user_info{};

  [[nodiscard]] std::int64_t user_id() const noexcept {
    return user_info.user_id;
  }
  [[nodiscard]] const std::string &nickname() const noexcept {
    return user_info.nickname;
  }
  [[nodiscard]] const std::string &avatar_url() const noexcept {
    return user_info.avatar_url;
  }
  [[nodiscard]] const std::string &signature() const noexcept {
    return user_info.signature;
  }
  [[nodiscard]] int vip_type() const noexcept { return user_info.vip_type; }
};

struct LoginResult {
  int code = -1;
  std::string message;
  bool is_success = false;
  LoginProfile profile{};
  std::string raw_json;
};

struct SendSmsResult {
  int code = -1;
  std::string message;
  bool is_success = false;
};

struct CheckSmsCodeResult {
  bool is_success = false;
  int code = -1;
  std::string message;
};

struct QrCodeLoginStatus {
  int code = -1;
  std::string message;
  std::string nickname;
  std::string avatar_url;
};

struct MusicDetail {
  bool is_success = false;
  int code = -1;
  std::string message;
  std::int64_t song_id = -1;
  std::string name;
  std::string pic_url;
  bool is_cloud_disk_song = false;
  std::vector<std::string> singers;
  std::vector<std::int64_t> singer_ids;
  std::vector<std::string> aliases;
  std::vector<std::string> translations;
  double heat = 0.0;
  int song_type = 0;
  std::string album;
  std::int64_t album_id = 0;
  std::int64_t mv_id = 0;
  std::int64_t duration = 0;
  bool need_vip = false;
  bool no_copyright = false;
  bool copyright_known = false;
  int fee = 0;
  int sp = 0;
  std::string play_level;

  [[nodiscard]] std::string format_alias() const {
    return aliases.empty() ? std::string{} : "(" + aliases.front() + ")";
  }
};

struct PlaylistSummary {
  std::string name;
  std::int64_t id = 0;
  std::string description;
  std::vector<std::string> tags;
  std::string cover_img_url;
  UserInfo creator{};
  std::int64_t play_count = 0;
  int track_count = 0;
  bool subscribed = false;
  int special_type = 0;
};

struct UserPlaylistsResult {
  bool is_success = false;
  int code = -1;
  std::string message;
  bool more = false;
  std::vector<PlaylistSummary> playlists;
};

struct PlaylistDetail {
  bool is_success = false;
  int code = -1;
  std::string message;
  std::string name;
  std::int64_t id = -1;
  std::string description;
  std::vector<std::string> tags;
  std::string cover_img_url;
  UserInfo creator{};
  std::int64_t play_count = 0;
  std::int64_t create_time = 0;
  int track_count = 0;
  int comment_count = 0;
  int privacy = 0;
  std::int64_t subscribed_count = 0;
  std::vector<MusicDetail> tracks;
  std::vector<std::int64_t> track_ids;
};

struct PlaylistSubscribersResult {
  bool is_success = false;
  int code = -1;
  std::string message;
  int total = 0;
  bool more = false;
  std::vector<UserInfo> subscribers;
};

struct AudioMatch {
  MusicDetail song{};
  std::int64_t start_time_ms = 0;
};

struct PlayUrlInfo {
  std::int64_t id = 0;
  std::string url;
  std::int64_t br = 0;
  std::int64_t size = 0;
  std::string md5;
  int code = -1;
  std::string type;
  std::string encode_type;
  std::string level;
  bool free_trial = false;
  std::string source = "ncm";
};

struct MusicSearchResult {
  int code = -1;
  bool has_more = false;
  int song_count = 0;
  std::vector<MusicDetail> songs;
  std::string raw_json;
};

struct LyricResult {
  int code = -1;
  std::string original;
  std::string translation;
  std::string dynamic_translation;
  std::string roma;
  std::string dynamic_roma;
  std::string dynamic;
  int approx_lines = 0;
  std::string lyric_user;
  std::string trans_user;
};

struct LyricRubyTag {
  int time = 0;
  int duration = 0;
  std::string text;
};

struct DynamicLyricWord {
  int time = 0;
  int duration = 0;
  int flag = 0;
  std::string word;
  bool is_cjk = false;
  bool ends_with_space = false;
  bool trailing = false;
  std::string roman_word;
  bool obscene = false;
  int empty_beat = 0;
  std::vector<LyricRubyTag> ruby;
};

struct LyricPureLine {
  int time = 0;
  std::string lyric;
  std::string original_lyric;
  std::string translated_lyric;
  std::string roman_lyric;
  std::string raw_lyric;
  bool unsynced = false;
};

struct LyricLine {
  int time = 0;
  int duration = 0;
  std::string original_lyric;
  std::string translated_lyric;
  std::string roman_lyric;
  std::string raw_lyric;
  int dynamic_lyric_time = 0;
  std::vector<DynamicLyricWord> dynamic_lyric;
  bool unsynced = false;
  bool interlude = false;
  float alpha = 0.25f;
  bool duet = false;
  std::string background_lyric;
  std::vector<DynamicLyricWord> background_dynamic_lyric;
  std::string background_translated_lyric;
  int background_time = 0;
  int background_duration = 0;
  std::string background_roman_lyric;
};

struct DailySigninResult {
  int code = -1;
  std::string message;
  int point = -1;
};

struct SignLottery {
  int sign_day = 0;
  std::int64_t lottery_id = 0;
  int status = 0;
  int grant_type = 0;
};

struct SignCalendar {
  int code = -1;
  std::string sign_str;
  std::int64_t now = 0;
};

struct MusicSignDay {
  std::string label;
  bool signed_in = false;
  bool today = false;
};

struct MusicSignStatus {
  int code = -1;
  std::string title;
  std::string subtitle;
  std::string button;
  std::vector<MusicSignDay> days;
};

struct MusicSignRecord {
  std::int64_t song_id = 0;
  std::string song_name;
  std::string artist_name;
  std::string cover_url;
  std::string wish_words;
};

struct UserLevelResult {
  int code = -1;
  int level = 0;
  double progress = 0.0;
  int now_play_count = 0;
  int next_play_count = 0;
  int now_login_count = 0;
  int next_login_count = 0;
  bool full = false;
  std::string info;
};

struct DokiPlaylistResult {
  bool is_success = false;
  int code = -1;
  std::string message;
  std::vector<MusicDetail> musics;
};

struct PersonalizedPlaylist {
  std::int64_t id = 0;
  int type = 0;
  std::string name;
  std::string pic_url;
  std::int64_t play_count = 0;
  int track_count = 0;
  std::string alg;
};

struct PersonalizedPlaylistResult {
  int code = -1;
  std::vector<PersonalizedPlaylist> playlists;
};

enum class QualityAccess : std::uint8_t { Unknown, Allowed, Denied };

struct AccountQualityRights {
  using Levels = std::array<QualityAccess,
                            static_cast<std::size_t>(AudioLevel::Vivid) + 1>;
  Levels levels{};
  std::int64_t expires_in_ms = 0;
  bool complete = false;
};

struct VipPackageInfo {
  int vip_code = 0;
  int vip_level = 0;
  std::optional<std::int64_t> expire_time;
  bool is_sign = false;
};

struct VipInfoResult {
  int code = -1;
  std::int64_t user_id = 0;
  int red_vip_level = 0;
  int red_vip_annual_count = 0;
  std::int64_t now = 0;
  VipPackageInfo music_package{};
  VipPackageInfo associator{};
  VipPackageInfo redplus{};
  VipPackageInfo album_vip{};
  std::string raw_json;
};

struct AlbumBrief {
  std::int64_t id = 0;
  std::string name;
  std::string pic_url;
  std::int64_t publish_time = 0;
  int size = 0;
  std::vector<std::string> artists;
};

struct AlbumDetailResult {
  bool is_success = false;
  int code = -1;
  std::int64_t album_id = 0;
  std::string name;
  std::string pic_url;
  std::string description;
  std::int64_t publish_time = 0;
  std::vector<std::string> artists;
  std::vector<std::int64_t> artist_ids;
  std::string company;
  std::string sub_type;
  int size = 0;
  int comment_count = 0;
  std::vector<MusicDetail> songs;
};

struct EventPicture {
  std::string url;
  std::string square;
  int width = 0;
  int height = 0;
};

struct EventItem {
  std::int64_t id = 0;
  int type = 0;
  std::int64_t time = 0;
  UserInfo user{};
  std::string message;
  std::string thread_id;
  std::string ip_location;
  int liked_count = 0;
  int comment_count = 0;
  int share_count = 0;
  bool liked = false;
  std::vector<EventPicture> pictures;
  bool has_song = false;
  MusicDetail song{};
  std::string resource_type;
  std::int64_t resource_id = 0;
  std::string resource_name;
  std::string resource_cover;
  std::string resource_detail;
  std::string forward_user;
  std::string forward_message;
};

struct EventListResult {
  int code = -1;
  bool more = false;
  std::int64_t last_time = -1;
  std::vector<EventItem> events;
};

struct HomeBlock {
  std::string code;
  std::string title;
  std::vector<PersonalizedPlaylist> playlists;
  std::vector<MusicDetail> songs;
};

struct HomePageResult {
  int code = -1;
  std::vector<HomeBlock> blocks;
};

struct AlbumDynamicResult {
  int code = -1;
  bool subscribed = false;
  std::int64_t sub_count = 0;
  int comment_count = 0;
  int share_count = 0;
};

struct AlbumListResult {
  int code = -1;
  int total = 0;
  bool has_more = false;
  std::vector<AlbumBrief> albums;
};

struct ArtistBrief {
  std::int64_t id = 0;
  std::string name;
  std::string pic_url;
  std::string avatar_url;
  std::vector<std::string> aliases;
  int album_size = 0;
  int music_size = 0;
  int mv_size = 0;
  bool followed = false;
};

struct ArtistDetailResult {
  int code = -1;
  ArtistBrief artist{};
  std::string brief_desc;
  std::string identify_desc;
  std::string cover_url;
  std::int64_t user_id = 0;
  int video_count = 0;
};

struct ArtistSongsResult {
  bool is_success = false;
  int code = -1;
  bool more = false;
  int total = 0;
  std::vector<MusicDetail> songs;
};

struct ArtistAlbumsResult {
  int code = -1;
  bool has_more = false;
  ArtistBrief artist{};
  std::vector<AlbumBrief> albums;
};

struct AudioQualitySpec {
  std::int64_t br = 0;
  std::int64_t size = 0;
  int sample_rate = 0;
  double volume_delta = 0.0;
};

struct SongQualityDetail {
  int code = -1;
  std::int64_t song_id = 0;
  std::optional<AudioQualitySpec> low;
  std::optional<AudioQualitySpec> medium;
  std::optional<AudioQualitySpec> high;
  std::optional<AudioQualitySpec> lossless;
  std::optional<AudioQualitySpec> hires;
  std::optional<AudioQualitySpec> jyeffect;
  std::optional<AudioQualitySpec> sky;
  std::optional<AudioQualitySpec> jymaster;
  std::optional<AudioQualitySpec> vivid;
};

struct SongChorus {
  std::int64_t song_id = 0;
  std::int64_t start_time_ms = 0;
  std::int64_t end_time_ms = 0;
};

struct FeatureSpan {
  double start = std::numeric_limits<double>::quiet_NaN();
  double end = std::numeric_limits<double>::quiet_NaN();
};

struct FeatureParagraph {
  double start = std::numeric_limits<double>::quiet_NaN();
  double end = std::numeric_limits<double>::quiet_NaN();
  std::string label;
  double confidence = 0.0;
};

struct FeatureBeat {
  double beats_per_bar = std::numeric_limits<double>::quiet_NaN();
  double beat_first = std::numeric_limits<double>::quiet_NaN();
  double confidence = std::numeric_limits<double>::quiet_NaN();
  std::optional<std::string> downbeats;
};

struct SoundEffectInfo {
  std::int64_t id = 0;
  std::string name;
  std::string brief;
  std::string description;
  std::string dark_image;
  std::string light_image;
  std::string link;
  std::string md5;
  bool featured = false;
  int vip_type = 0;
  bool can_use = false;
};

struct MasterSoundMaterial {
  std::string base;
  std::string options;
};

struct SoundEffectPermit {
  int vip_type = 0;
  int use_type = 0;
  bool can_use = false;
};

struct SongFeature {
  std::int64_t song_id = 0;
  double length_ms = std::numeric_limits<double>::quiet_NaN();
  std::optional<std::string> mode;
  std::optional<std::string> genre;
  std::vector<std::int64_t> genre_ids;
  double bpm = std::numeric_limits<double>::quiet_NaN();
  double rep_bpm = std::numeric_limits<double>::quiet_NaN();
  int version = 0;
  std::vector<FeatureParagraph> paragraphs;
  std::optional<FeatureSpan> voice_time;
  std::optional<FeatureSpan> drum_time;
  std::optional<FeatureSpan> bass_time;
  std::optional<FeatureSpan> accompaniment_time;
  std::optional<FeatureSpan> silence_time;
  std::vector<double> start_accompaniment_energy;
  std::vector<double> end_accompaniment_energy;
  std::vector<double> start_spectrum;
  std::vector<double> end_spectrum;
  std::optional<FeatureBeat> beat;
};

struct SongWikiEntry {
  std::string kind;
  std::string title;
  std::vector<std::string> values;
};
struct SongWikiBlock {
  std::string code;
  std::string title;
  std::vector<std::string> descriptions;
  std::vector<SongWikiEntry> entries;
};

struct SongWikiSummary {
  int code = -1;
  std::vector<SongWikiBlock> blocks;
  std::string raw_json;
};

struct SongRedCount {
  int code = -1;
  std::int64_t count = 0;
  std::string count_desc;
};

struct ToplistTrackDigest {
  std::string first;
  std::string second;
};

struct ToplistItem {
  std::int64_t id = 0;
  std::string name;
  std::string update_frequency;
  std::string cover_img_url;
  std::string description;
  std::int64_t play_count = 0;
  int track_count = 0;
  std::vector<ToplistTrackDigest> tracks;
};

struct ToplistResult {
  int code = -1;
  std::vector<ToplistItem> list;
};

struct PlaylistCategory {
  std::string name;
  int category = 0;
  bool hot = false;
};

struct PlaylistCatalogueResult {
  int code = -1;
  std::string all_name;
  std::vector<std::string> category_groups;
  std::vector<PlaylistCategory> categories;
};

struct PlaylistListResult {
  int code = -1;
  int total = 0;
  bool more = false;
  std::int64_t last_time = 0;
  std::vector<PlaylistSummary> playlists;
};

struct MvBrief {
  std::int64_t id = 0;
  std::string name;
  std::string artist_name;
  std::int64_t artist_id = 0;
  std::string cover_url;
  std::int64_t play_count = 0;
  std::int64_t duration_ms = 0;
  std::string publish_time;
};

struct MvListResult {
  int code = -1;
  int count = 0;
  bool has_more = false;
  std::vector<MvBrief> mvs;
};

struct MvDetailResult {
  int code = -1;
  MvBrief info{};
  std::string desc;
  int sub_count = 0;
  int share_count = 0;
  int comment_count = 0;
  bool subscribed = false;
  std::vector<int> available_resolutions;
};

struct MvPlayUrl {
  int code = -1;
  std::int64_t id = 0;
  std::string mlog_id;
  std::string url;
  int resolution = 0;
  std::int64_t size = 0;
};

struct MlogItem {
  std::string id;
  std::string text;
  std::string cover_url;
  std::int64_t duration_ms = 0;
  int liked_count = 0;
  UserInfo creator{};
};

struct DjRadioInfo {
  std::int64_t id = 0;
  std::string name;
  std::string pic_url;
  std::string desc;
  std::string category;
  int program_count = 0;
  std::int64_t sub_count = 0;
  UserInfo dj{};
  bool subed = false;
  std::int64_t play_count = 0;
  std::string rcmd_text;
};

struct DjProgramInfo {
  std::int64_t id = 0;
  std::string name;
  std::string description;
  std::string cover_url;
  std::int64_t create_time = 0;
  std::int64_t duration_ms = 0;
  std::int64_t listener_count = 0;
  std::int64_t main_song_id = 0;
  MusicDetail main_song{};
  DjRadioInfo radio{};
  int serial_num = 0;
};

struct DjProgramListResult {
  int code = -1;
  int count = 0;
  bool more = false;
  std::vector<DjProgramInfo> programs;
};

struct DjRadioListResult {
  int code = -1;
  int count = 0;
  bool more = false;
  std::vector<DjRadioInfo> radios;
};

struct DjCategory {
  std::int64_t id = 0;
  std::string name;
  std::string pic_url;
};

struct PodcastBlock {
  std::string code;
  std::string title;
  std::vector<DjRadioInfo> radios;
};

struct TypedSearchResult {
  int code = -1;
  SearchType type = SearchType::Song;
  int total_count = 0;
  bool has_more = false;
  std::vector<MusicDetail> songs;
  std::vector<AlbumBrief> albums;
  std::vector<ArtistBrief> artists;
  std::vector<PlaylistSummary> playlists;
  std::vector<UserInfo> users;
  std::vector<MvBrief> mvs;
  std::vector<DjRadioInfo> dj_radios;
  std::string raw_json;
};

struct HotSearchItem {
  std::string search_word;
  std::int64_t score = 0;
  std::string content;
  std::string icon_url;
  int icon_type = 0;
};

struct DefaultSearchKeyword {
  int code = -1;
  std::string show_keyword;
  std::string real_keyword;
  int search_type = 1;
};

struct SearchMultimatchResult {
  int code = -1;
  std::vector<ArtistBrief> artists;
  std::vector<AlbumBrief> albums;
  std::vector<PlaylistSummary> playlists;
  std::vector<MusicDetail> songs;
};

struct CommentItem {
  std::int64_t comment_id = 0;
  std::int64_t parent_comment_id = 0;
  std::string content;
  std::int64_t time = 0;
  std::string time_str;
  std::int64_t liked_count = 0;
  int reply_count = 0;
  bool liked = false;
  std::string ip_location;
  UserInfo user{};
  std::int64_t be_replied_comment_id = 0;
  UserInfo be_replied_user{};
  std::string thread_id;
};

struct CommentListResult {
  int code = -1;
  int total_count = 0;
  bool has_more = false;
  std::string cursor;
  std::vector<CommentItem> comments;
};

struct FloorCommentResult {
  int code = -1;
  int total_count = 0;
  bool has_more = false;
  std::int64_t next_time = -1;
  CommentItem owner_comment{};
  std::vector<CommentItem> best_comments;
  std::vector<CommentItem> comments;
};

struct CloudDiskSong {
  std::int64_t song_id = 0;
  std::string song_name;
  std::string file_name;
  std::string artist;
  std::string album;
  std::int64_t file_size = 0;
  std::int64_t bitrate = 0;
  std::int64_t add_time = 0;
  MusicDetail simple_song{};
};

struct CloudDiskListResult {
  int code = -1;
  int count = 0;
  bool has_more = false;
  std::int64_t size = 0;
  std::int64_t max_size = 0;
  std::vector<CloudDiskSong> songs;
};

struct CloudUploadResult {
  int code = -1;
  bool is_success = false;
  std::string song_id;
  MusicDetail song{};
  std::string raw_json;
};

struct UserBinding {
  int type = 0;
  std::string display;
  bool has_password = false;
  bool expired = false;
};

struct RegionCity {
  int id = 0;
  std::string name;
};

struct RegionProvince {
  int id = 0;
  std::string name;
  std::vector<RegionCity> cities;
};

struct RegionTable {
  std::string version;
  std::vector<RegionProvince> provinces;
};

struct UserDetailResult {
  int code = -1;
  int level = 0;
  std::int64_t listen_songs = 0;
  int follow_count = 0;
  int fan_count = 0;
  int playlist_count = 0;
  std::int64_t create_time = 0;
  int create_days = 0;
  std::string background_url;
  std::int64_t artist_id = 0;
  UserInfo profile{};
};

struct PlayRecordItem {
  int play_count = 0;
  int score = 0;
  MusicDetail song{};
};

struct RecentSongItem {
  std::int64_t play_time = 0;
  std::string resource_id;
  MusicDetail song{};
};

struct ListenTogetherUser {
  std::int64_t user_id = 0;
  std::string nickname;
  std::string avatar_url;
};

struct ListenTogetherRoomInfo {
  std::string room_id;
  std::string chat_room_id;
  std::int64_t creator_id = 0;
  std::string room_type;
  std::vector<ListenTogetherUser> users;
};

struct ListenTogetherStatus {
  int code = -1;
  bool in_room = false;
  std::string status;
  ListenTogetherRoomInfo room;
};

struct ListenTogetherRoom {
  int code = -1;
  std::string type;
  std::string message;
  bool has_room = false;
  ListenTogetherRoomInfo room;
};

struct ListenTogetherCheck {
  int code = -1;
  bool joinable = false;
  std::string status;
  std::string message;
};

struct ListenTogetherCommand {
  std::string command_type;
  std::string play_status;
  std::int64_t progress_ms = 0;
  std::int64_t former_song_id = 0;
  std::int64_t target_song_id = 0;
  std::int64_t client_seq = 0;
  std::int64_t server_seq = 0;
  std::int64_t user_id = 0;
};

struct ListenTogetherVersion {
  std::int64_t user_id = 0;
  std::int64_t version = 0;
};

struct ListenTogetherPlaylistChange {
  std::string command_type = "REPLACE";
  std::string play_mode = "ORDER_LOOP";
  std::vector<ListenTogetherVersion> versions;
  std::int64_t anchor_song_id = 0;
  int anchor_position = -1;
  std::vector<std::int64_t> random_list;
  std::vector<std::int64_t> display_list;
};

struct ListenTogetherPlaylist {
  int code = -1;
  bool has_command = false;
  ListenTogetherCommand command;
  bool has_list = false;
  std::string play_mode;
  std::vector<std::int64_t> display_list;
  std::vector<ListenTogetherVersion> versions;
};

struct ListenTogetherFriend {
  ListenTogetherUser user;
  bool online = false;
  std::string reason;
};

struct ListenTogetherMessage {
  int type = 0;
  std::string room_id;
  ListenTogetherCommand command;
  ListenTogetherUser user;
  std::vector<std::int64_t> ignore_users;
};

struct ImCredentials {
  int code = -1;
  std::string app_key;
  std::string account;
  std::string token;
};

struct PrivateMsgContent {
  int type = 0;
  std::string text;
  std::string title;
  std::string resource_type;
  std::int64_t resource_id = 0;
  std::string resource_name;
  std::string resource_detail;
  std::string resource_cover;
  std::string native_url;
  std::string web_url;
};

struct PrivateMsgConversation {
  UserInfo from_user{};
  std::int64_t last_msg_time = 0;
  std::string last_msg;
  int new_msg_count = 0;
  PrivateMsgContent last{};
};

struct PrivateMsgListResult {
  int code = -1;
  bool more = false;
  int unread_count = 0;
  std::vector<PrivateMsgConversation> conversations;
};

struct PrivateMsgItem {
  std::int64_t id = 0;
  std::int64_t time = 0;
  UserInfo from_user{};
  UserInfo to_user{};
  std::string msg_json;
  std::string text;
  PrivateMsgContent content{};
};

struct PrivateMsgHistoryResult {
  int code = -1;
  bool more = false;
  bool is_artist = false;
  bool is_subed = false;
  std::vector<PrivateMsgItem> messages;
};

struct MsgCommentItem {
  std::int64_t comment_id = 0;
  std::int64_t parent_comment_id = 0;
  std::string combine_id;
  std::string thread_id;
  std::string content;
  std::string be_replied_content;
  std::string resource_json;
  std::int64_t time = 0;
  int resource_type = 0;
  bool liked = false;
  UserInfo user{};
  UserInfo be_replied_user{};
  std::int64_t resource_id = 0;
  std::string resource_name;
  std::string resource_cover;
};

struct MsgCommentListResult {
  int code = -1;
  std::int64_t total = 0;
  bool more = false;
  std::vector<MsgCommentItem> comments;
};

struct MsgForwardItem {
  std::int64_t id = 0;
  std::int64_t time = 0;
  std::int64_t user_id = 0;
  int type = 0;
  bool resource_exist = true;
  std::string json_payload;
  std::string comment_content;
  std::string thread_id;
  std::string resource_name;
  UserInfo from_user{};
  std::int64_t resource_id = 0;
  std::string resource_cover;
  std::string resource_detail;
  int resource_type = 0;
};

struct MsgForwardListResult {
  int code = -1;
  int new_count = 0;
  std::int64_t last_time = 0;
  bool more = false;
  std::vector<MsgForwardItem> forwards;
};

struct MsgNoticeItem {
  std::int64_t id = 0;
  std::int64_t user_id = 0;
  std::int64_t time = 0;
  int type = 0;
  bool queued = false;
  std::string push_msg;
  std::string notice_json;
  int kind = 0;
  UserInfo actor{};
  std::string action;
  std::string target_name;
  std::string target_cover;
  std::int64_t target_id = 0;
  std::string thread_id;
};

struct MsgNoticeListResult {
  int code = -1;
  bool more = false;
  std::int64_t last_time = 0;
  std::vector<MsgNoticeItem> notices;
};

struct MsgUnreadCountResult {
  int code = -1;
  int msg = 0;
  int comment = 0;
  int total_comment = 0;
  int forward = 0;
  int notice = 0;
  int follow = 0;
  int event = 0;
  std::string push_msg;
  std::string raw_json;
};

}
