#pragma once

#include <core/base/error.hpp>
#include <core/base/types.hpp>
#include <core/cookie/cookie.hpp>
#include <core/favorite/favorite.hpp>
#include <core/network/http.hpp>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace b_music_base_ncm {

struct ClientConfig {
  HttpConfig http{};
  EncryptionMode default_crypto = EncryptionMode::Xeapi;
  bool encrypted_response = true;
};

class CloudMusicClient {
public:
  explicit CloudMusicClient(ClientConfig config = {});
  ~CloudMusicClient() = default;

  CloudMusicClient(const CloudMusicClient &) = delete;
  CloudMusicClient &operator=(const CloudMusicClient &) = delete;

  [[nodiscard]] HttpClient &http() noexcept { return http_; }
  [[nodiscard]] const HttpClient &http() const noexcept { return http_; }

  [[nodiscard]] CookieJar &cookies() noexcept { return *cookie_jar_; }
  [[nodiscard]] const CookieJar &cookies() const noexcept {
    return *cookie_jar_;
  }

  [[nodiscard]] FavoriteSongsManager &favorites() noexcept {
    return favorites_;
  }
  [[nodiscard]] const FavoriteSongsManager &favorites() const noexcept {
    return favorites_;
  }

  [[nodiscard]] EncryptionMode default_crypto() const noexcept {
    return default_crypto_.load(std::memory_order_relaxed);
  }
  void set_default_crypto(EncryptionMode mode) noexcept {
    default_crypto_.store(mode, std::memory_order_relaxed);
  }

  [[nodiscard]] bool encrypted_response() const noexcept {
    return encrypted_response_.load(std::memory_order_relaxed);
  }
  void set_encrypted_response(bool enabled) noexcept {
    encrypted_response_.store(enabled, std::memory_order_relaxed);
  }

  Result<std::string> login_anonymous(std::string_view device_id = {});

  Result<ImportedSessionInfo>
  import_local_client_session(const std::filesystem::path &ncm_data_dir = {});
  void set_session_token(std::string_view music_u, std::string_view csrf = {});
  Result<void> import_session_string(std::string_view session_or_cookie_str);
  [[nodiscard]] std::string export_session_json() const;

  Result<LoginResult> login_with_phone(PhoneLoginType type,
                                       std::string_view phone,
                                       std::string_view password_or_captcha,
                                       int country_code = 86);

  Result<LoginResult> login_with_email(std::string_view email,
                                       std::string_view password);

  Result<SendSmsResult> send_sms(std::string_view phone, int country_code = 86);

  Result<CheckSmsCodeResult> check_sms_code(std::string_view phone, int code,
                                            int country_code = 86);

  Result<LoginProfile> get_login_status();
  Result<bool> refresh_login_token();
  Result<bool> logout();

  Result<VipInfoResult> get_vip_info();
  Result<AccountQualityRights> get_account_quality_rights();
  Result<std::string> get_sso_login_token();

  Result<std::string> create_qrcode_key();
  [[nodiscard]] static std::string create_qrcode_link(std::string_view key);
  Result<QrCodeLoginStatus> check_qrcode_status(std::string_view key);

  Result<UserPlaylistsResult>
  get_user_playlists(std::int64_t uid, int limit = 30, int offset = 0);

  Result<PlaylistDetail> get_playlist_detail(std::int64_t id,
                                             int recent_collectors = 8);
  Result<PlaylistSubscribersResult>
  get_playlist_subscribers(std::int64_t id, int limit = 20, int offset = 0);

  Result<PlaylistSummary> create_playlist(std::string_view name,
                                          bool privacy = false,
                                          std::string_view type = "NORMAL");
  Result<bool> delete_playlists(std::span<const std::int64_t> playlist_ids);
  Result<bool> subscribe_playlist(std::int64_t playlist_id,
                                  bool subscribe = true);
  Result<bool> update_playlist(std::int64_t playlist_id, std::string_view name,
                               std::string_view desc,
                               std::span<const std::string> tags = {});
  Result<bool> make_playlist_public(std::int64_t playlist_id);
  Result<std::string>
  update_playlist_cover(std::int64_t playlist_id,
                        const std::filesystem::path &image_file, int img_size,
                        int img_x = 0, int img_y = 0);
  Result<bool>
  update_playlist_order(std::span<const std::int64_t> playlist_ids);
  Result<bool>
  update_playlist_track_order(std::int64_t playlist_id,
                              std::span<const std::int64_t> track_ids);

  Result<bool>
  manipulate_playlist_tracks(std::int64_t playlist_id,
                             std::span<const std::int64_t> track_ids,
                             bool add = true);

  Result<PlaylistCatalogueResult> get_playlist_categories();
  Result<PlaylistListResult> get_top_playlists(std::string_view cat = "全部",
                                               std::string_view order = "hot",
                                               int limit = 30, int offset = 0);
  Result<PlaylistListResult>
  get_highquality_playlists(std::string_view cat = "全部", int limit = 30,
                            std::int64_t last_time = 0);

  Result<MusicDetail> get_song_detail(std::int64_t id);
  Result<std::vector<MusicDetail>>
  get_songs_detail(std::span<const std::int64_t> ids);

  Result<SongQualityDetail> get_song_quality_detail(std::int64_t song_id);
  Result<std::vector<SongChorus>>
  get_songs_chorus(std::span<const std::int64_t> ids);
  Result<SongChorus> get_song_chorus(std::int64_t song_id);
  Result<std::vector<SongFeature>>
  get_song_features(std::span<const std::int64_t> ids);
  Result<std::vector<SoundEffectInfo>> get_sound_effects();
  Result<SoundEffectPermit> check_sound_effect(std::int64_t effect_id);
  Result<bool> register_sound_effect_use(std::int64_t effect_id);
  Result<std::vector<std::uint8_t>>
  download_sound_effect(const SoundEffectInfo &effect);
  Result<std::string> get_smart_sound_key(std::int64_t song_id);
  Result<SoundEffectInfo> get_master_sound_effect(std::int64_t song_id);
  Result<MasterSoundMaterial> get_master_sound_material();
  Result<std::string> get_emotion_features(std::int64_t song_id);
  Result<SongWikiSummary> get_song_wiki_summary(std::int64_t song_id);
  Result<SongRedCount> get_song_red_count(std::int64_t song_id);

  Result<PlayUrlInfo> get_song_play_url(std::int64_t id,
                                        AudioLevel level = AudioLevel::Standard,
                                        std::string_view encode_type = "flac");
  Result<std::vector<PlayUrlInfo>>
  get_songs_play_url(std::span<const std::int64_t> ids,
                     AudioLevel level = AudioLevel::Standard,
                     std::string_view encode_type = "flac");
  Result<PlayUrlInfo> get_song_play_url_by_br(std::int64_t id,
                                              std::int64_t bit_rate = 320000);
  Result<PlayUrlInfo>
  get_song_download_url(std::int64_t id,
                        AudioLevel level = AudioLevel::Lossless,
                        std::string_view encode_type = "flac");

  Result<PlayUrlInfo>
  resolve_playable_url(const MusicDetail &song,
                       AudioLevel level = AudioLevel::Exhigh,
                       bool allow_unblock_fallback = true);

  Result<std::vector<MusicDetail>>
  get_personal_fm(const std::string &mode = "",
                  const std::string &sub_mode = "");
  Result<bool> fm_trash(std::int64_t song_id, int time_sec = 0);

  Result<ToplistResult> get_toplists();
  Result<std::vector<MusicDetail>>
  get_similar_songs(std::int64_t song_id, int limit = 50, int offset = 0);
  Result<std::vector<PlaylistSummary>>
  get_similar_playlists(std::int64_t song_id, int limit = 50, int offset = 0);
  Result<std::vector<ArtistBrief>> get_similar_artists(std::int64_t artist_id);

  Result<bool> like_song(std::int64_t id, bool like = true,
                         std::int64_t user_id = 0);
  Result<std::vector<std::int64_t>>
  get_like_list(std::int64_t uid, std::int64_t liked_playlist_id = 0);

  Result<LyricResult> get_lyric(std::int64_t id);
  Result<std::vector<LyricLine>> get_parsed_lyric(std::int64_t id);

  Result<MusicSearchResult> search(std::string_view keywords,
                                   SearchType type = SearchType::Song,
                                   int limit = 30, int offset = 0);
  Result<MusicSearchResult> cloud_search(std::string_view keywords,
                                         SearchType type = SearchType::Song,
                                         int limit = 30, int offset = 0);
  Result<TypedSearchResult> search_typed(std::string_view keywords,
                                         SearchType type = SearchType::Song,
                                         int limit = 30, int offset = 0);

  Result<std::vector<std::string>>
  get_search_suggest(std::string_view keywords, std::string_view type = "pc");
  Result<std::vector<HotSearchItem>> get_hot_search_list();
  Result<DefaultSearchKeyword> get_default_search_keyword();
  Result<SearchMultimatchResult>
  get_search_multimatch(std::string_view keywords);

  Result<DailySigninResult> daily_signin(int type = 1);
  Result<std::vector<SignLottery>> get_sign_lotteries();
  Result<SignCalendar> get_sign_calendar();
  Result<bool> yunbei_sign();
  Result<bool> claim_sign_lottery(std::int64_t lottery_id);
  Result<MusicSignStatus> get_music_sign_status(int scene = 0);
  Result<bool> music_sign();
  Result<MusicSignRecord> record_music_sign(std::int64_t sign_day_time);
  Result<UserLevelResult> get_user_level();

  Result<PersonalizedPlaylistResult> get_personalized_playlists(int limit = 9);
  Result<std::vector<MusicDetail>> get_daily_recommend_songs();

  Result<DokiPlaylistResult> get_doki_playlist(std::int64_t playlist_id,
                                               std::int64_t start_song_id);
  Result<DokiPlaylistResult> get_doki_playlist(const PlaylistDetail &playlist,
                                               std::int64_t start_song_id);
  Result<std::vector<MusicDetail>>
  get_intelligence_songs(std::int64_t playlist_id, std::int64_t song_id);

  Result<AlbumDetailResult> get_album_detail(std::int64_t album_id);
  Result<AlbumDynamicResult> get_album_dynamic(std::int64_t album_id);
  Result<AlbumListResult> get_new_albums(std::string_view area = "ALL",
                                         int limit = 30, int offset = 0);
  Result<bool> subscribe_album(std::int64_t album_id, bool subscribe = true);
  Result<AlbumListResult> get_subscribed_albums(int limit = 30, int offset = 0);

  Result<ArtistDetailResult> get_artist_detail(std::int64_t artist_id);
  Result<ArtistSongsResult> get_artist_top_songs(std::int64_t artist_id);
  Result<ArtistSongsResult> get_artist_songs(std::int64_t artist_id,
                                             std::string_view order = "hot",
                                             int limit = 50, int offset = 0);
  Result<ArtistAlbumsResult> get_artist_albums(std::int64_t artist_id,
                                               int limit = 30, int offset = 0);
  Result<std::vector<MvBrief>> get_artist_mvs(std::int64_t artist_id,
                                              int limit = 30, int offset = 0);
  Result<bool> get_artist_followed(std::int64_t artist_id);
  Result<bool> subscribe_artist(std::int64_t artist_id, bool subscribe = true);
  Result<std::vector<ArtistBrief>> get_subscribed_artists(int limit = 30,
                                                          int offset = 0);

  [[nodiscard]] static std::string
  make_comment_thread_id(CommentResourceType type, std::int64_t resource_id);
  Result<CommentListResult>
  get_comments(CommentResourceType type, std::int64_t resource_id,
               int page_no = 1, int page_size = 20,
               CommentSortType sort_type = CommentSortType::Recommended,
               std::string_view cursor = "0", std::string_view thread_id = {});
  Result<FloorCommentResult>
  get_floor_comments(CommentResourceType type, std::int64_t resource_id,
                     std::int64_t parent_comment_id, int limit = 20,
                     std::int64_t time = -1, std::string_view thread_id = {});
  Result<bool> like_comment(CommentResourceType type, std::int64_t resource_id,
                            std::int64_t comment_id, bool like = true,
                            std::string_view thread_id = {});
  Result<CommentItem> add_comment(CommentResourceType type,
                                  std::int64_t resource_id,
                                  std::string_view content,
                                  std::int64_t reply_comment_id = 0,
                                  std::string_view thread_id = {});
  Result<bool> delete_comment(CommentResourceType type,
                              std::int64_t resource_id, std::int64_t comment_id,
                              std::string_view thread_id = {});

  Result<CloudDiskListResult> get_cloud_disk_songs(int limit = 50,
                                                   int offset = 0);
  Result<bool> delete_cloud_disk_songs(std::span<const std::int64_t> song_ids);
  Result<bool> match_cloud_disk_song(std::int64_t uid,
                                     std::int64_t cloud_song_id,
                                     std::int64_t target_song_id);
  Result<CloudUploadResult> upload_cloud_disk_song(
      const std::filesystem::path &audio_file, std::string_view song_name = {},
      std::string_view artist = {}, std::string_view album = {});

  Result<std::vector<DjRadioInfo>> get_hot_dj_radios(int limit = 30,
                                                     int offset = 0);
  Result<DjRadioInfo> get_dj_radio_detail(std::int64_t radio_id);
  Result<DjProgramListResult> get_dj_programs(std::int64_t radio_id,
                                              int limit = 30, int offset = 0,
                                              bool asc = false);
  Result<DjProgramInfo> get_dj_program_detail(std::int64_t program_id);
  Result<bool> subscribe_dj_radio(std::int64_t radio_id, bool subscribe = true);
  Result<std::vector<DjProgramInfo>> get_recommended_voices(int limit = 6);
  Result<DjRadioListResult> get_subscribed_dj_radios(int limit = 30,
                                                     int offset = 0);
  Result<std::vector<DjCategory>> get_dj_categories();
  Result<DjRadioListResult> get_dj_category_radios(std::int64_t category_id,
                                                   int limit = 30,
                                                   int offset = 0);
  Result<std::vector<PodcastBlock>> get_podcast_home();

  Result<MvDetailResult> get_mv_detail(std::int64_t mv_id);
  Result<std::vector<MvBrief>> get_similar_mvs(std::int64_t mv_id);
  Result<bool> subscribe_mv(std::int64_t mv_id, bool subscribe = true);
  Result<MvListResult> get_subscribed_mvs(int limit = 30, int offset = 0);
  Result<MvPlayUrl> get_mv_play_url(std::int64_t mv_id, int resolution = 1080);
  Result<std::vector<MlogItem>> get_song_mlogs(std::int64_t song_id,
                                               int limit = 10);
  Result<MvPlayUrl> get_mlog_play_url(std::string_view mlog_id,
                                      int resolution = 1080);

  Result<UserDetailResult> get_user_detail(std::int64_t uid);
  Result<std::vector<UserBinding>> get_user_bindings(std::int64_t uid);
  Result<RegionTable> get_region_codes();
  Result<NicknameCheckResult>
  check_nickname_available(std::string_view nickname);
  Result<bool> update_user_profile(const UserProfileUpdate &profile);
  Result<bool> update_user_profile(std::string_view nickname,
                                   std::string_view signature, int gender,
                                   std::int64_t birthday, int province,
                                   int city);
  Result<std::string>
  update_user_avatar(const std::filesystem::path &image_file,
                     int img_size = 300, int img_x = 0, int img_y = 0);
  Result<std::vector<UserInfo>>
  get_user_follows(std::int64_t uid, int limit = 30, int offset = 0);
  Result<UserListPage> get_user_followers(std::int64_t uid, int limit = 30,
                                          std::int64_t time = 0);
  Result<bool> follow_user(std::int64_t uid, bool follow = true);
  Result<std::vector<PlayRecordItem>>
  get_user_play_record(std::int64_t uid, bool week_only = true);
  Result<std::vector<RecentSongItem>> get_recent_played_songs(int limit = 100);

  Result<ListenTogetherStatus> listen_together_status();
  Result<ListenTogetherRoom> listen_together_create_room();
  Result<ListenTogetherRoom> listen_together_accept(std::string_view room_id,
                                                    std::int64_t inviter_id);
  Result<ListenTogetherCheck> listen_together_check(std::string_view room_id);
  Result<bool> listen_together_heartbeat(std::string_view room_id,
                                         std::int64_t song_id,
                                         std::string_view play_status,
                                         std::int64_t progress_ms);
  Result<bool> listen_together_end_room(std::string_view room_id);
  Result<bool>
  listen_together_report_command(std::string_view room_id,
                                 const ListenTogetherCommand &command);
  Result<bool>
  listen_together_report_playlist(std::string_view room_id,
                                  const ListenTogetherPlaylistChange &change);
  Result<ListenTogetherPlaylist>
  listen_together_playlist(std::string_view room_id);
  Result<std::vector<ListenTogetherFriend>> listen_together_friends();
  Result<bool> listen_together_invite(std::string_view room_id,
                                      std::int64_t user_id);
  Result<ImCredentials> get_im_credentials();
  Result<std::string> resolve_redirect(std::string_view url);
  static bool parse_listen_together_message(std::string_view attach,
                                            ListenTogetherMessage &out);

  Result<std::vector<AudioMatch>>
  audio_fingerprint_match(std::string_view session_id, int duration_sec,
                          std::string_view encoded_fp, int times = 1);
  Result<std::vector<AudioMatch>>
  recognize_audio(std::span<const float> samples,
                  std::string_view session_id = {}, int times = 1);

  Result<PrivateMsgListResult> get_private_messages(int limit = 30,
                                                    int offset = 0);
  Result<PrivateMsgHistoryResult>
  get_private_message_history(std::int64_t uid, int limit = 30,
                              std::int64_t before_time = 0);
  Result<bool> send_private_text(std::span<const std::int64_t> user_ids,
                                 std::string_view msg);
  Result<bool> send_private_song(std::span<const std::int64_t> user_ids,
                                 std::int64_t song_id,
                                 std::string_view msg = {});
  Result<bool> send_private_playlist(std::span<const std::int64_t> user_ids,
                                     std::int64_t playlist_id,
                                     std::string_view msg = {});
  Result<bool> send_private_album(std::span<const std::int64_t> user_ids,
                                  std::int64_t album_id,
                                  std::string_view msg = {});
  Result<MsgCommentListResult> get_msg_comments(std::int64_t uid,
                                                int limit = 30,
                                                std::int64_t before_time = -1);
  Result<MsgForwardListResult> get_msg_forwards(int limit = 30, int offset = 0);
  Result<MsgNoticeListResult> get_msg_notices(int limit = 30,
                                              std::int64_t last_time = -1);
  Result<MsgUnreadCountResult> get_msg_unread_count();
  Result<std::string> get_notifications(int limit = 30,
                                        std::int64_t last_time = -1);

  Result<std::string> homepage(bool refresh = false);
  Result<HomePageResult> get_homepage_blocks(bool refresh = false);
  Result<PlaylistDetail> get_private_radar_playlist();
  Result<EventListResult> get_events(int limit = 20,
                                     std::int64_t last_time = -1);
  Result<bool> like_resource(std::string_view thread_id, bool like = true);
  Result<bool> share_resource(std::string_view type, std::int64_t id,
                              std::string_view message);
  Result<std::string> batch(std::string_view batch_json);
  Result<bool> post_client_log(std::string_view logs_json);
  Result<bool> notify_music_play_start(std::int64_t id,
                                       std::int64_t source_id = 0);
  Result<bool> notify_music_play_done(std::int64_t id, int played_sec,
                                      std::string_view end = "playend",
                                      bool local = false,
                                      std::int64_t source_id = 0,
                                      std::string_view source_type = "list");

  Result<crypto::XeapiPublicKey>
  refresh_xeapi_public_key(std::string_view online_api_path = {});
  Result<HttpResponse> request_raw(const ApiRequestOptions &options);

private:
  ApiRequestOptions make_endpoint_options(std::string_view api_path,
                                          std::string json_data,
                                          EncryptionMode preferred_mode,
                                          bool need_anti_cheat = false) const;

  std::shared_ptr<CookieJar> cookie_jar_;
  HttpClient http_;
  FavoriteSongsManager favorites_;
  std::atomic<EncryptionMode> default_crypto_{EncryptionMode::Xeapi};
  std::atomic<bool> encrypted_response_{true};
  std::atomic<std::int64_t> cached_user_id_{0};
};

}
