#include "json_helpers.hpp"

#include <core/client/client.hpp>
#include <core/crypto/crypto.hpp>
#include <core/lyric/lyric.hpp>
#include <core/unblock/unblock.hpp>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace b_music_base_ncm {

namespace {

using namespace detail;

VipPackageInfo parse_vip_package(const nlohmann::json &parent,
                                 const char *key) {
  VipPackageInfo pkg{};
  if (!parent.contains(key)) {
    return pkg;
  }
  const auto &v = parent[key];
  if (v.is_null()) {
    pkg.expire_time = 0;
    return pkg;
  }
  pkg.vip_code = j_int(v, "vipCode", 0);
  pkg.vip_level = j_int(v, "vipLevel", 0);
  const auto expiry = j_i64(v, "expireTime", -1);
  if (expiry >= 0) {
    pkg.expire_time = expiry;
  }
  pkg.is_sign = j_bool(v, "isSign", false);
  return pkg;
}

#if defined(__APPLE__)
constexpr std::pair<int, AudioLevel> quality_resources[] = {
    {44, AudioLevel::Jyeffect},
    {43, AudioLevel::Sky},
    {42, AudioLevel::Jymaster},
    {45, AudioLevel::Vivid}};
#else
constexpr std::pair<int, AudioLevel> quality_resources[] = {
    {33, AudioLevel::Jyeffect},
    {32, AudioLevel::Sky},
    {31, AudioLevel::Jymaster},
    {41, AudioLevel::Vivid}};
#endif

Result<AccountQualityRights> parse_quality_rights(const nlohmann::json &doc) {
  const auto data = doc.find("data");
  if (j_int(doc, "code", -1) != 200 || data == doc.end() || !data->is_array()) {
    return make_error(Errc::ApiError, "Invalid quality rights response",
                      "get_account_quality_rights");
  }

  using namespace std::chrono;
  const std::int64_t now =
      duration_cast<milliseconds>(system_clock::now().time_since_epoch())
          .count();
  AccountQualityRights out{};
  out.complete = true;
  for (const auto &[type, level] : quality_resources) {
    const auto match = std::find_if(
        data->begin(), data->end(), [type = type](const nlohmann::json &item) {
          return j_int(item, "resourceType", -1) == type &&
                 j_i64(item, "resourceId", -1) == 0;
        });
    if (match == data->end() || !match->contains("canUse")) {
      out.complete = false;
      continue;
    }
    const auto expiry = j_i64(*match, "expireTime", 0);
    const auto left = j_i64(*match, "leftTime", 0);
    if (expiry > 0 && expiry <= now) {
      out.complete = false;
      continue;
    }
    for (auto remaining : {expiry > now ? expiry - now : 0, left}) {
      if (remaining > 0 &&
          (!out.expires_in_ms || remaining < out.expires_in_ms)) {
        out.expires_in_ms = remaining;
      }
    }
    const bool usable = j_bool(*match, "canUse");
    if (usable && j_int(*match, "userSrc", -1) == 0 &&
        (j_int(*match, "trialStatus", 0) != 2 || (left <= 0 && expiry <= 0))) {
      continue;
    }
    out.levels[static_cast<std::size_t>(level)] =
        usable ? QualityAccess::Allowed : QualityAccess::Denied;
  }
  return out;
}

std::string replace_all_str(std::string s, std::string_view from,
                            std::string_view to) {
  if (from.empty()) {
    return s;
  }
  std::size_t pos = 0;
  while ((pos = s.find(from, pos)) != std::string::npos) {
    s.replace(pos, from.size(), to);
    pos += to.size();
  }
  return s;
}

}

CloudMusicClient::CloudMusicClient(ClientConfig config)
    : cookie_jar_(std::make_shared<CookieJar>()),
      http_(std::move(config.http), cookie_jar_),
      default_crypto_(config.default_crypto),
      encrypted_response_(config.encrypted_response) {}

ApiRequestOptions CloudMusicClient::make_endpoint_options(
    std::string_view api_path, std::string json_data,
    EncryptionMode preferred_mode, bool need_anti_cheat) const {
  ApiRequestOptions opts{};
  opts.method = HttpMethod::Post;
  opts.api_path = std::string(api_path);
  opts.json_data = std::move(json_data);
  opts.need_anti_cheat_token = need_anti_cheat;
  opts.encrypted_response = encrypted_response();

  std::string_view subpath = api_path;
  if (subpath.starts_with("/api/")) {
    subpath.remove_prefix(5);
  } else if (subpath.starts_with("/")) {
    subpath.remove_prefix(1);
  }

  const EncryptionMode current_default = default_crypto();
  EncryptionMode mode = preferred_mode;
  if (current_default == EncryptionMode::Weapi) {
    mode = EncryptionMode::Weapi;
  } else if (current_default == EncryptionMode::Plain) {
    mode = EncryptionMode::Plain;
  } else if (current_default == EncryptionMode::Eapi &&
             mode == EncryptionMode::Xeapi) {
    mode = EncryptionMode::Eapi;
  }

  opts.crypto = mode;
  if (mode == EncryptionMode::Weapi) {
    opts.url = "https://music.163.com/weapi/" + std::string(subpath);
    opts.ua = UserAgentType::Pc;
  } else if (mode == EncryptionMode::Xeapi) {
    opts.url =
        "https://interfacepc.music.163.com/xeapi/" + std::string(subpath);
    opts.ua = UserAgentType::Client;
  } else if (mode == EncryptionMode::Eapi) {
    opts.url = "https://interface.music.163.com/eapi/" + std::string(subpath);
    opts.ua = UserAgentType::Client;
  } else {
    opts.url = "https://music.163.com/api/" + std::string(subpath);
    opts.ua = UserAgentType::Pc;
  }
  return opts;
}

Result<std::string>
CloudMusicClient::login_anonymous(std::string_view device_id) {
  std::string resolved_dev(device_id);
  if (resolved_dev.empty()) {
    const auto cfg = http_.config();
    if (!cfg.device_id.empty()) {
      resolved_dev = cfg.device_id;
    } else if (cookie_jar_) {
      if (const auto cookie_dev = cookie_jar_->cookie_value("deviceId");
          cookie_dev.has_value() && !cookie_dev->empty()) {
        resolved_dev = *cookie_dev;
      }
    }
    if (resolved_dev.empty()) {
      resolved_dev = local_device_info().device_id;
    }
  }

  nlohmann::json data;
  data["username"] = crypto::anonymous_username(resolved_dev);

  ApiRequestOptions opts = make_endpoint_options(
      "/api/register/anonimous", data.dump(), EncryptionMode::Eapi, false);
  if (opts.crypto == EncryptionMode::Eapi) {
    opts.url = "https://music.163.com/eapi/register/anonimous";
    opts.encrypted_response = false;
  }
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "login_anonymous"));
  const int code = j_int(doc, "code", -1);
  if (code != 200) {
    return make_error(Errc::ApiError,
                      j_str(doc, "message", "Anonymous login failed"),
                      resp.body, code);
  }
  if (cookie_jar_) {
    if (const auto any_ma = cookie_jar_->cookie_value("MUSIC_A");
        any_ma.has_value() && !any_ma->empty()) {
      if (const auto root_ma = cookie_jar_->cookie_value("MUSIC_A", "/");
          !root_ma.has_value() || root_ma->empty()) {
        cookie_jar_->set_cookie("MUSIC_A", *any_ma, "/", ".music.163.com",
                                false);
      }
    }
  }
  return resp.body;
}

Result<ImportedSessionInfo> CloudMusicClient::import_local_client_session(
    const std::filesystem::path &ncm_data_dir) {
  BMN_TRY_ASSIGN(auto info,
                 cookie_jar_->import_netease_client_cookies(ncm_data_dir));

  const std::filesystem::path base_dir =
      ncm_data_dir.empty() ? CookieJar::default_netease_data_dir()
                           : ncm_data_dir;
  if (!base_dir.empty()) {
    (void)http_.load_local_xeapi_public_key(base_dir / "Aegis" / "pubkey");
  }
  cached_user_id_.store(info.user_id > 0 ? info.user_id : 0,
                        std::memory_order_relaxed);
  http_.clear_xeapi_session();
  return info;
}

void CloudMusicClient::set_session_token(std::string_view music_u,
                                         std::string_view csrf) {
  cookie_jar_->set_login_session(music_u, csrf);
  cached_user_id_.store(0, std::memory_order_relaxed);
  http_.clear_xeapi_session();
}

Result<void> CloudMusicClient::import_session_string(
    std::string_view session_or_cookie_str) {
  std::size_t start = 0;
  while (start < session_or_cookie_str.size() &&
         std::isspace(
             static_cast<unsigned char>(session_or_cookie_str[start])) != 0) {
    ++start;
  }
  std::size_t end = session_or_cookie_str.size();
  while (end > start && std::isspace(static_cast<unsigned char>(
                            session_or_cookie_str[end - 1])) != 0) {
    --end;
  }
  const std::string_view trimmed =
      session_or_cookie_str.substr(start, end - start);
  if (trimmed.empty()) {
    return make_error(Errc::InvalidArgument, "Session string is empty");
  }

  if (trimmed.front() == '{' || trimmed.front() == '[') {
    BMN_TRY(cookie_jar_->import_session_json(trimmed));
    cached_user_id_.store(0, std::memory_order_relaxed);
    http_.clear_xeapi_session();
    return Result<void>::ok();
  }

  if (trimmed.find('=') != std::string_view::npos) {
    std::string_view body = trimmed;
    if (body.size() >= 7 &&
        (body.starts_with("Cookie:") || body.starts_with("cookie:"))) {
      body.remove_prefix(7);
    }
    cookie_jar_->add_cookies(body);
    if (const auto mu = cookie_jar_->cookie_value("MUSIC_U");
        mu.has_value() && !mu->empty()) {
      cookie_jar_->remove_cookie("MUSIC_A");
    }
    cached_user_id_.store(0, std::memory_order_relaxed);
    http_.clear_xeapi_session();
    return Result<void>::ok();
  }

  cookie_jar_->set_login_session(trimmed);
  cached_user_id_.store(0, std::memory_order_relaxed);
  http_.clear_xeapi_session();
  return Result<void>::ok();
}

std::string CloudMusicClient::export_session_json() const {
  return cookie_jar_->export_session_json();
}

Result<LoginResult>
CloudMusicClient::login_with_phone(PhoneLoginType type, std::string_view phone,
                                   std::string_view password_or_captcha,
                                   int country_code) {
  nlohmann::json data;
  data["phone"] = std::string(phone);
  data["countrycode"] = country_code;
  if (type == PhoneLoginType::Password) {
    data["password"] = crypto::md5_hex(password_or_captcha, false);
  } else {
    data["captcha"] = std::string(password_or_captcha);
  }
  data["rememberLogin"] = true;

  const auto opts = make_endpoint_options("/api/w/login/cellphone", data.dump(),
                                          default_crypto_, true);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "login_with_phone"));

  LoginResult out{};
  out.code = j_int(doc, "code", -1);
  out.message = j_str(doc, "message");
  out.raw_json = resp.body;
  if (out.code == 200 && doc.contains("profile") &&
      doc["profile"].is_object()) {
    out.is_success = true;
    out.profile.is_login = true;
    out.profile.user_info = parse_user_info(doc["profile"]);
    out.profile.user_info.is_self = true;
    if (out.profile.user_id() > 0) {
      cached_user_id_.store(out.profile.user_id(), std::memory_order_relaxed);
    }
  }
  return out;
}

Result<LoginResult>
CloudMusicClient::login_with_email(std::string_view email,
                                   std::string_view password) {
  nlohmann::json data;
  data["username"] = std::string(email);
  data["password"] = crypto::md5_hex(password, false);
  data["rememberLogin"] = true;

  const auto opts =
      make_endpoint_options("/api/login", data.dump(), default_crypto_, true);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "login_with_email"));

  LoginResult out{};
  out.code = j_int(doc, "code", -1);
  out.message = j_str(doc, "message");
  out.raw_json = resp.body;
  if (out.code == 200 && doc.contains("profile") &&
      doc["profile"].is_object()) {
    out.is_success = true;
    out.profile.is_login = true;
    out.profile.user_info = parse_user_info(doc["profile"]);
    out.profile.user_info.is_self = true;
    if (out.profile.user_id() > 0) {
      cached_user_id_.store(out.profile.user_id(), std::memory_order_relaxed);
    }
  }
  return out;
}

Result<SendSmsResult> CloudMusicClient::send_sms(std::string_view phone,
                                                 int country_code) {
  nlohmann::json data;
  data["ctcode"] = country_code;
  data["cellphone"] = std::string(phone);

  const auto opts = make_endpoint_options("/api/sms/captcha/sent", data.dump(),
                                          default_crypto_, true);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "send_sms"));

  SendSmsResult out{};
  out.code = j_int(doc, "code", -1);
  out.message = j_str(doc, "message");
  out.is_success = (out.code == 200 && j_bool(doc, "data", false));
  return out;
}

Result<CheckSmsCodeResult>
CloudMusicClient::check_sms_code(std::string_view phone, int code,
                                 int country_code) {
  nlohmann::json data;
  data["ctcode"] = country_code;
  data["cellphone"] = std::string(phone);
  data["captcha"] = code;

  const auto opts = make_endpoint_options("/api/sms/captcha/verify",
                                          data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "check_sms_code"));

  CheckSmsCodeResult out{};
  out.code = j_int(doc, "code", -1);
  out.message = j_str(doc, "message");
  out.is_success = (out.code == 200 && j_bool(doc, "data", false));
  return out;
}

Result<LoginProfile> CloudMusicClient::get_login_status() {
  const auto opts = make_endpoint_options("/api/w/nuser/account/get", "{}",
                                          default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "get_login_status"));

  LoginProfile profile{};
  if (doc.contains("profile") && doc["profile"].is_object()) {
    profile.is_login = true;
    profile.user_info = parse_user_info(doc["profile"]);
    profile.user_info.is_self = true;
    if (profile.user_id() > 0) {
      cached_user_id_.store(profile.user_id(), std::memory_order_relaxed);
    }
  } else {
    cached_user_id_.store(0, std::memory_order_relaxed);
  }
  return profile;
}

Result<bool> CloudMusicClient::refresh_login_token() {
  const auto opts = make_endpoint_options("/api/login/token/refresh", "{}",
                                          default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "refresh_login_token"));
  return j_int(doc, "code", -1) == 200;
}

Result<bool> CloudMusicClient::logout() {
  const auto opts =
      make_endpoint_options("/api/logout", "{}", default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  cookie_jar_->remove_cookie("MUSIC_U");
  cookie_jar_->remove_cookie("__csrf");
  cookie_jar_->remove_cookie("MUSIC_A");
  cached_user_id_.store(0, std::memory_order_relaxed);
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "logout"));
  return j_int(doc, "code", -1) == 200;
}

Result<VipInfoResult> CloudMusicClient::get_vip_info() {
  const auto opts =
      make_endpoint_options("/api/music-vip-membership/client/vip/info", "{}",
                            default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "get_vip_info"));

  VipInfoResult out{};
  out.code = j_int(doc, "code", -1);
  out.raw_json = resp.body;
  if (doc.contains("data") && doc["data"].is_object()) {
    const auto &d = doc["data"];
    out.user_id = j_i64(d, "userId", 0);
    if (out.user_id > 0) {
      cached_user_id_.store(out.user_id, std::memory_order_relaxed);
    }
    out.red_vip_level = j_int(d, "redVipLevel", 0);
    out.red_vip_annual_count = j_int(d, "redVipAnnualCount", 0);
    out.now = j_i64(d, "now", 0);
    out.music_package = parse_vip_package(d, "musicPackage");
    out.associator = parse_vip_package(d, "associator");
    out.redplus = parse_vip_package(d, "redplus");
    out.album_vip = parse_vip_package(d, "albumVip");
  }
  return out;
}

Result<AccountQualityRights> CloudMusicClient::get_account_quality_rights() {
  std::string types, ids;
  for (const auto &resource : quality_resources) {
    if (!types.empty()) {
      types += ',';
      ids += ',';
    }
    types += std::to_string(resource.first);
    ids += '0';
  }
  nlohmann::json data;
  data["resourceTypeList"] = types;
  data["resourceIdList"] = ids;
  const auto opts = make_endpoint_options("/api/vipauth/app/auth/query",
                                          data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  if (resp.status_code != 200) {
    return make_error(Errc::HttpStatusError, "Quality rights request failed",
                      "get_account_quality_rights", resp.status_code);
  }
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_account_quality_rights"));
  return parse_quality_rights(doc);
}

Result<std::string> CloudMusicClient::get_sso_login_token() {
  const auto opts = make_endpoint_options("/api/sso/login/token", "{}",
                                          default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_sso_login_token"));

  const std::string token = j_str(doc, "token");
  if (token.empty()) {
    return make_error(Errc::ApiError,
                      j_str(doc, "message", "Missing token in response"), "",
                      j_int(doc, "code", -1));
  }
  return token;
}

Result<std::string> CloudMusicClient::create_qrcode_key() {
  nlohmann::json data;
  data["type"] = 3;
  const auto opts = make_endpoint_options("/api/login/qrcode/unikey",
                                          data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "create_qrcode_key"));

  const std::string key = j_str(doc, "unikey");
  if (key.empty()) {
    return make_error(Errc::ApiError,
                      j_str(doc, "message", "Missing unikey in response"),
                      resp.body, j_int(doc, "code", -1));
  }
  return key;
}

std::string CloudMusicClient::create_qrcode_link(std::string_view key) {
  return "https://music.163.com/login?codekey=" + std::string(key);
}

Result<QrCodeLoginStatus>
CloudMusicClient::check_qrcode_status(std::string_view key) {
  nlohmann::json data;
  data["key"] = std::string(key);
  data["type"] = 3;

  const auto opts = make_endpoint_options("/api/login/qrcode/client/login",
                                          data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "check_qrcode_status"));

  QrCodeLoginStatus st{};
  st.code = j_int(doc, "code", -1);
  st.message = j_str(doc, "message");
  st.nickname = j_str(doc, "nickname");
  st.avatar_url = j_str(doc, "avatarUrl");
  return st;
}

Result<UserPlaylistsResult>
CloudMusicClient::get_user_playlists(std::int64_t uid, int limit, int offset) {
  nlohmann::json data;
  data["uid"] = uid;
  data["limit"] = limit;
  data["offset"] = offset;
  data["includeVideo"] = true;

  const auto opts = make_endpoint_options("/api/user/playlist", data.dump(),
                                          default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_user_playlists"));

  UserPlaylistsResult out{};
  out.code = j_int(doc, "code", -1);
  out.message = j_str(doc, "message");
  if (out.code != 200 || !doc.contains("playlist") ||
      !doc["playlist"].is_array()) {
    out.is_success = false;
    return out;
  }

  out.is_success = true;
  out.more = j_bool(doc, "more", false);
  for (const auto &item : doc["playlist"]) {
    if (item.is_object()) {
      out.playlists.push_back(parse_playlist_summary(item));
    }
  }
  return out;
}

Result<PlaylistSubscribersResult>
CloudMusicClient::get_playlist_subscribers(std::int64_t id, int limit,
                                           int offset) {
  nlohmann::json data;
  data["id"] = id;
  data["limit"] = limit;
  data["offset"] = offset;

  const auto opts = make_endpoint_options("/api/playlist/subscribers",
                                          data.dump(), default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_playlist_subscribers"));

  PlaylistSubscribersResult out{};
  out.code = j_int(doc, "code", -1);
  out.message = j_str(doc, "message");
  if (out.code != 200 || !doc.contains("subscribers") ||
      !doc["subscribers"].is_array()) {
    out.is_success = false;
    return out;
  }

  out.is_success = true;
  out.total = j_int(doc, "total", 0);
  out.more = j_bool(doc, "more", false);
  for (const auto &item : doc["subscribers"]) {
    if (item.is_object()) {
      out.subscribers.push_back(parse_user_info(item));
    }
  }
  return out;
}

Result<PlaylistDetail>
CloudMusicClient::get_playlist_detail(std::int64_t id, int recent_collectors) {
  nlohmann::json data;
  data["id"] = id;
  data["n"] = 100000;
  data["s"] = recent_collectors;

  const auto opts = make_endpoint_options("/api/v6/playlist/detail",
                                          data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_playlist_detail"));

  PlaylistDetail out{};
  out.code = j_int(doc, "code", -1);
  out.message = j_str(doc, "message");
  if (out.code != 200 || !doc.contains("playlist") ||
      !doc["playlist"].is_object()) {
    out.is_success = false;
    return out;
  }

  const auto &pl = doc["playlist"];
  out.is_success = true;
  out.name = j_str(pl, "name");
  out.id = j_i64(pl, "id", id);
  out.description = j_str(pl, "description");
  out.tags = j_str_array(pl, "tags");
  out.cover_img_url = j_str(pl, "coverImgUrl");
  out.play_count = j_i64(pl, "playCount", 0);
  out.create_time = j_i64(pl, "createTime", 0);
  out.track_count = j_int(pl, "trackCount", 0);
  out.comment_count = j_int(pl, "commentCount", 0);
  out.subscribed_count = j_i64(pl, "subscribedCount", 0);
  out.privacy = j_int(pl, "privacy", 0);
  if (pl.contains("creator") && pl["creator"].is_object()) {
    out.creator = parse_user_info(pl["creator"]);
  }

  if (pl.contains("trackIds") && pl["trackIds"].is_array()) {
    for (const auto &tid : pl["trackIds"]) {
      if (tid.is_object()) {
        const std::int64_t v = j_i64(tid, "id", 0);
        if (v > 0) {
          out.track_ids.push_back(v);
        }
      }
    }
  }

  if (pl.contains("tracks") && pl["tracks"].is_array()) {
    out.tracks = parse_music_details(pl["tracks"], doc);
  }
  return out;
}

Result<bool> CloudMusicClient::manipulate_playlist_tracks(
    std::int64_t playlist_id, std::span<const std::int64_t> track_ids,
    bool add) {
  nlohmann::json tracks_arr = nlohmann::json::array();
  for (std::int64_t tid : track_ids) {
    tracks_arr.push_back(tid);
  }
  nlohmann::json data;
  data["op"] = add ? "add" : "del";
  data["pid"] = playlist_id;
  data["trackIds"] = tracks_arr.dump();

  const auto opts = make_endpoint_options("/api/v1/playlist/manipulate/tracks",
                                          data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "manipulate_playlist_tracks"));
  return j_int(doc, "code", -1) == 200;
}

Result<std::vector<MusicDetail>>
CloudMusicClient::get_songs_detail(std::span<const std::int64_t> ids) {
  if (ids.empty()) {
    return std::vector<MusicDetail>{};
  }
  nlohmann::json c_arr = nlohmann::json::array();
  for (std::int64_t id : ids) {
    nlohmann::json item;
    item["id"] = id;
    c_arr.push_back(std::move(item));
  }
  nlohmann::json data;
  data["c"] = c_arr.dump();

  const auto opts = make_endpoint_options("/api/v3/song/detail", data.dump(),
                                          default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "get_songs_detail"));

  const int code = j_int(doc, "code", -1);
  if (code != 200 || !doc.contains("songs") || !doc["songs"].is_array()) {
    return make_error(Errc::ApiError,
                      j_str(doc, "message", "Song detail error"), resp.body,
                      code);
  }

  return parse_music_details(doc["songs"], doc);
}

Result<MusicDetail> CloudMusicClient::get_song_detail(std::int64_t id) {
  const std::int64_t single[1] = {id};
  BMN_TRY_ASSIGN(auto list, get_songs_detail(single));
  if (list.empty()) {
    return make_error(Errc::NotFound, "Song not found", std::to_string(id));
  }
  return std::move(list.front());
}

Result<SongQualityDetail>
CloudMusicClient::get_song_quality_detail(std::int64_t song_id) {
  nlohmann::json data;
  data["songId"] = song_id;
  data["immerseType"] = "c51";

  const auto opts = make_endpoint_options("/api/song/music/detail/get",
                                          data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_song_quality_detail"));

  SongQualityDetail out{};
  out.code = j_int(doc, "code", -1);
  out.song_id = song_id;
  if (doc.contains("data") && doc["data"].is_object()) {
    const auto &d = doc["data"];
    out.song_id = j_i64(d, "songId", song_id);
    out.low = parse_quality_spec(d, "l");
    out.medium = parse_quality_spec(d, "m");
    out.high = parse_quality_spec(d, "h");
    out.lossless = parse_quality_spec(d, "sq");
    out.hires = parse_quality_spec(d, "hr");
    out.jyeffect = parse_quality_spec(d, "je");
    out.sky = parse_quality_spec(d, "sk");
    out.jymaster = parse_quality_spec(d, "jm");
    out.vivid = parse_quality_spec(d, "vi");
  }
  return out;
}

Result<std::vector<SongChorus>>
CloudMusicClient::get_songs_chorus(std::span<const std::int64_t> ids) {
  if (ids.empty()) {
    return std::vector<SongChorus>{};
  }
  nlohmann::json arr = nlohmann::json::array();
  for (std::int64_t id : ids) {
    arr.push_back(id);
  }
  nlohmann::json data;
  data["ids"] = arr.dump();

  const auto opts = make_endpoint_options("/api/song/chorus", data.dump(),
                                          default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "get_songs_chorus"));

  std::vector<SongChorus> out;
  const nlohmann::json *list = nullptr;
  if (doc.contains("chorus") && doc["chorus"].is_array()) {
    list = &doc["chorus"];
  } else if (doc.contains("data") && doc["data"].is_array()) {
    list = &doc["data"];
  }
  if (list != nullptr) {
    for (const auto &item : *list) {
      if (!item.is_object()) {
        continue;
      }
      SongChorus sc{};
      sc.song_id = j_i64(item, "id", 0);
      sc.start_time_ms = j_i64(item, "startTime", 0);
      sc.end_time_ms = j_i64(item, "endTime", 0);
      out.push_back(sc);
    }
  }
  return out;
}

Result<std::vector<SongFeature>>
CloudMusicClient::get_song_features(std::span<const std::int64_t> ids) {
  if (ids.empty()) {
    return std::vector<SongFeature>{};
  }
  nlohmann::json arr = nlohmann::json::array();
  for (std::int64_t id : ids) {
    nlohmann::json one;
    one["id"] = id;
    arr.push_back(one);
  }
  nlohmann::json data;
  data["c"] = arr.dump();

  const auto opts = make_endpoint_options("/api/song/feature/detail",
                                          data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_song_features"));
  const int code = j_int(doc, "code", -1);
  if (code != 200) {
    return make_error(Errc::ApiError,
                      j_str(doc, "message", "Song feature request failed"),
                      resp.body, code);
  }
  std::vector<SongFeature> out;
  if (doc.contains("data") && doc["data"].is_array()) {
    for (const auto &item : doc["data"]) {
      if (item.is_object()) {
        out.push_back(parse_song_feature(item));
      }
    }
  }
  return out;
}

Result<SongChorus> CloudMusicClient::get_song_chorus(std::int64_t song_id) {
  const std::int64_t single[1] = {song_id};
  BMN_TRY_ASSIGN(auto list, get_songs_chorus(single));
  if (list.empty()) {
    return make_error(Errc::NotFound, "No chorus found for song",
                      std::to_string(song_id));
  }
  return list.front();
}

Result<SongWikiSummary>
CloudMusicClient::get_song_wiki_summary(std::int64_t song_id) {
  nlohmann::json data;
  data["songId"] = song_id;

  const auto opts = make_endpoint_options("/api/song/play/about/block/page",
                                          data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_song_wiki_summary"));

  SongWikiSummary out{};
  out.code = j_int(doc, "code", -1);
  out.raw_json = resp.body;
  if (doc.contains("data") && doc["data"].is_object() &&
      doc["data"].contains("blocks") && doc["data"]["blocks"].is_array()) {
    for (const auto &blk : doc["data"]["blocks"]) {
      if (!blk.is_object()) {
        continue;
      }
      SongWikiBlock b{};
      b.code = j_str(blk, "code");
      if (blk.contains("uiElement") && blk["uiElement"].is_object()) {
        const auto &ui = blk["uiElement"];
        if (ui.contains("mainTitle") && ui["mainTitle"].is_object()) {
          b.title = j_str(ui["mainTitle"], "title");
        }
        if (ui.contains("textLinks") && ui["textLinks"].is_array()) {
          for (const auto &tl : ui["textLinks"]) {
            const std::string t = j_str(tl, "text");
            if (!t.empty()) {
              b.descriptions.push_back(t);
            }
          }
        }
      }
      if (blk.contains("creatives") && blk["creatives"].is_array()) {
        for (const auto &cr : blk["creatives"]) {
          if (!cr.is_object()) {
            continue;
          }
          SongWikiEntry entry{};
          entry.kind = j_str(cr, "creativeType");
          auto add = [&entry](const std::string &value) {
            if (!value.empty() &&
                std::find(entry.values.begin(), entry.values.end(), value) ==
                    entry.values.end()) {
              entry.values.push_back(value);
            }
          };
          if (cr.contains("uiElement") && cr["uiElement"].is_object()) {
            const auto &cu = cr["uiElement"];
            if (cu.contains("mainTitle") && cu["mainTitle"].is_object()) {
              entry.title = j_str(cu["mainTitle"], "title");
            }
            if (cu.contains("textLinks") && cu["textLinks"].is_array()) {
              for (const auto &tl : cu["textLinks"]) {
                add(j_str(tl, "text"));
              }
            }
          }
          if (cr.contains("resources") && cr["resources"].is_array()) {
            for (const auto &rs : cr["resources"]) {
              if (!rs.is_object() || !rs.contains("uiElement") ||
                  !rs["uiElement"].is_object()) {
                continue;
              }
              const auto &ru = rs["uiElement"];
              std::string value;
              if (ru.contains("mainTitle") && ru["mainTitle"].is_object()) {
                value = j_str(ru["mainTitle"], "title");
              }
              if (ru.contains("subTitles") && ru["subTitles"].is_array()) {
                for (const auto &st : ru["subTitles"]) {
                  const std::string sub = j_str(st, "title");
                  if (!sub.empty()) {
                    value += value.empty() ? sub : " " + sub;
                  }
                }
              }
              if (value.empty() && ru.contains("images") &&
                  ru["images"].is_array()) {
                for (const auto &im : ru["images"]) {
                  value = j_str(im, "title");
                  if (!value.empty()) {
                    break;
                  }
                }
              }
              add(value);
            }
          }
          if (!entry.title.empty() && !entry.values.empty()) {
            b.entries.push_back(std::move(entry));
          }
        }
      }
      out.blocks.push_back(std::move(b));
    }
  }
  return out;
}

Result<SongRedCount>
CloudMusicClient::get_song_red_count(std::int64_t song_id) {
  nlohmann::json data;
  data["songId"] = song_id;

  const auto opts = make_endpoint_options("/api/song/red/count", data.dump(),
                                          default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_song_red_count"));

  SongRedCount out{};
  out.code = j_int(doc, "code", -1);
  if (doc.contains("data") && doc["data"].is_object()) {
    out.count = j_i64(doc["data"], "count", 0);
    out.count_desc = j_str(doc["data"], "countDesc");
  }
  return out;
}

Result<std::vector<PlayUrlInfo>>
CloudMusicClient::get_songs_play_url(std::span<const std::int64_t> ids,
                                     AudioLevel level,
                                     std::string_view encode_type) {
  if (ids.empty()) {
    return std::vector<PlayUrlInfo>{};
  }
  nlohmann::json id_arr = nlohmann::json::array();
  for (std::int64_t id : ids) {
    id_arr.push_back(id);
  }

  nlohmann::json data;
  data["ids"] = id_arr.dump();
  data["level"] = std::string(audio_level_to_string(level));
  data["encodeType"] = std::string(encode_type);
  data["immerseType"] = level == AudioLevel::Sky ? "ste" : "c51";
  data["trialMode"] = -1;

  const auto opts = make_endpoint_options("/api/song/enhance/player/url/v1",
                                          data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_songs_play_url"));

  const int code = j_int(doc, "code", -1);
  if (code != 200 || !doc.contains("data") || !doc["data"].is_array()) {
    return make_error(Errc::ApiError,
                      j_str(doc, "message", "Failed to fetch song play URLs"),
                      resp.body, code);
  }

  std::vector<PlayUrlInfo> out;
  out.reserve(doc["data"].size());
  for (const auto &item : doc["data"]) {
    out.push_back(parse_play_url_item(item));
  }
  return out;
}

Result<PlayUrlInfo>
CloudMusicClient::get_song_play_url(std::int64_t id, AudioLevel level,
                                    std::string_view encode_type) {
  const std::int64_t single[1] = {id};
  BMN_TRY_ASSIGN(auto list, get_songs_play_url(single, level, encode_type));
  if (list.empty()) {
    return make_error(Errc::NotFound, "Play URL entry missing",
                      std::to_string(id));
  }
  return std::move(list.front());
}

Result<PlayUrlInfo>
CloudMusicClient::get_song_play_url_by_br(std::int64_t id,
                                          std::int64_t bit_rate) {
  nlohmann::json data;
  data["ids"] = "[" + std::to_string(id) + "]";
  data["br"] = bit_rate;

  const auto opts = make_endpoint_options("/api/song/enhance/player/url",
                                          data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_song_play_url_by_br"));

  const int code = j_int(doc, "code", -1);
  if (code != 200 || !doc.contains("data") || !doc["data"].is_array() ||
      doc["data"].empty()) {
    return make_error(Errc::ApiError, "Failed to fetch song play URL by br",
                      resp.body, code);
  }
  return parse_play_url_item(doc["data"][0]);
}

Result<PlayUrlInfo>
CloudMusicClient::get_song_download_url(std::int64_t id, AudioLevel level,
                                        std::string_view encode_type) {
  nlohmann::json data;
  data["id"] = id;
  data["level"] = std::string(audio_level_to_string(level));
  data["encodeType"] = std::string(encode_type);
  data["immerseType"] = level == AudioLevel::Sky ? "ste" : "c51";

  const auto opts = make_endpoint_options("/api/song/enhance/download/url/v1",
                                          data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_song_download_url"));

  if (j_int(doc, "code", -1) != 200 || !doc.contains("data") ||
      !doc["data"].is_object()) {
    return make_error(Errc::ApiError, "Failed to fetch song download URL",
                      resp.body, j_int(doc, "code", -1));
  }
  return parse_play_url_item(doc["data"]);
}

Result<PlayUrlInfo> CloudMusicClient::resolve_playable_url(
    const MusicDetail &song, AudioLevel level, bool allow_unblock_fallback) {
  auto official = get_song_play_url(song.song_id, level);
  if (official && !official->url.empty() && !official->free_trial) {
    return official;
  }
  if (!allow_unblock_fallback) {
    if (official) {
      return official;
    }
    return official.error();
  }
  auto unblocked =
      unblock::unblock_play_url(http_, song, audio_level_to_string(level));
  if (unblocked && !unblocked->url.empty()) {
    return unblocked;
  }
  if (official && !official->url.empty()) {
    return official;
  }
  return unblocked;
}

Result<std::vector<MusicDetail>>
CloudMusicClient::get_personal_fm(const std::string &mode,
                                  const std::string &sub_mode) {
  nlohmann::json data = nlohmann::json::object();
  data["imageFm"] = 1;
  if (!mode.empty()) {
    data["mode"] = mode;
    if (!sub_mode.empty()) {
      data["subMode"] = sub_mode;
    }
  }
  const auto opts = make_endpoint_options("/api/v1/radio/get", data.dump(),
                                          default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "get_personal_fm"));

  const int code = j_int(doc, "code", -1);
  if (code != 200 || !doc.contains("data") || !doc["data"].is_array()) {
    return make_error(Errc::ApiError,
                      j_str(doc, "message", "Personal FM error"), resp.body,
                      code);
  }
  std::vector<MusicDetail> songs;
  for (const auto &item : doc["data"]) {
    songs.push_back(parse_music_detail(item));
  }
  return songs;
}

Result<bool> CloudMusicClient::fm_trash(std::int64_t song_id, int time_sec) {
  nlohmann::json data;
  data["songId"] = song_id;
  data["alg"] = "RT";
  data["time"] = time_sec > 0 ? time_sec : 25;

  const auto opts = make_endpoint_options("/api/radio/trash/add", data.dump(),
                                          default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "fm_trash"));
  return j_int(doc, "code", -1) == 200;
}

Result<ToplistResult> CloudMusicClient::get_toplists() {
  const auto opts = make_endpoint_options("/api/toplist/detail/v2", "{}",
                                          default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "get_toplists"));

  ToplistResult out{};
  out.code = j_int(doc, "code", -1);
  auto parse_item = [](const nlohmann::json &el,
                       bool include_tracks) -> ToplistItem {
    ToplistItem item{};
    item.id = j_i64(el, "id", 0);
    item.name = j_str(el, "name");
    item.update_frequency = j_str(el, "updateFrequency");
    item.cover_img_url = j_str(el, "coverImgUrl", j_str(el, "coverUrl"));
    item.description = j_str(el, "description");
    item.play_count = j_i64(el, "playCount", 0);
    item.track_count = j_int(el, "trackCount", 0);
    if (include_tracks && el.contains("tracks") && el["tracks"].is_array()) {
      for (const auto &tr : el["tracks"]) {
        if (tr.is_object()) {
          item.tracks.push_back({j_str(tr, "first"), j_str(tr, "second")});
        }
      }
    }
    return item;
  };

  if (doc.contains("data") && doc["data"].is_array()) {
    std::unordered_set<std::int64_t> seen;
    for (int pass = 0; pass < 2; ++pass) {
      for (const auto &cat : doc["data"]) {
        if (!cat.is_object() || !cat.contains("list") ||
            !cat["list"].is_array()) {
          continue;
        }
        const bool is_official = j_str(cat, "displayType") == "TOP_3" ||
                                 j_str(cat, "categoryCode") == "OFFICIAL";
        if ((pass == 0) != is_official) {
          continue;
        }
        for (const auto &el : cat["list"]) {
          if (!el.is_object()) {
            continue;
          }
          const std::string target_type = j_str(el, "targetType");
          if (!target_type.empty() && target_type != "PLAYLIST") {
            continue;
          }
          ToplistItem item = parse_item(el, is_official);
          if (item.id > 0 && seen.insert(item.id).second) {
            out.list.push_back(std::move(item));
          }
        }
      }
    }
  } else if (doc.contains("list") && doc["list"].is_array()) {
    for (const auto &el : doc["list"]) {
      if (!el.is_object()) {
        continue;
      }
      ToplistItem item = parse_item(el, true);
      if (item.id > 0) {
        out.list.push_back(std::move(item));
      }
    }
  }
  return out;
}

Result<std::vector<MusicDetail>>
CloudMusicClient::get_similar_songs(std::int64_t song_id, int limit,
                                    int offset) {
  nlohmann::json data;
  data["songid"] = song_id;
  data["limit"] = limit;
  data["offset"] = offset;

  const auto opts = make_endpoint_options("/api/v1/discovery/simiSong",
                                          data.dump(), default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_similar_songs"));

  std::vector<MusicDetail> songs;
  if (j_int(doc, "code", -1) == 200 && doc.contains("songs") &&
      doc["songs"].is_array()) {
    for (const auto &s : doc["songs"]) {
      songs.push_back(parse_music_detail(s));
    }
  }
  return songs;
}

Result<std::vector<PlaylistSummary>>
CloudMusicClient::get_similar_playlists(std::int64_t song_id, int limit,
                                        int offset) {
  nlohmann::json data;
  data["songid"] = song_id;
  data["limit"] = limit;
  data["offset"] = offset;

  const auto opts = make_endpoint_options("/api/discovery/simiPlaylist",
                                          data.dump(), default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_similar_playlists"));

  std::vector<PlaylistSummary> pls;
  if (j_int(doc, "code", -1) == 200 && doc.contains("playlists") &&
      doc["playlists"].is_array()) {
    for (const auto &p : doc["playlists"]) {
      pls.push_back(parse_playlist_summary(p));
    }
  }
  return pls;
}

Result<std::vector<ArtistBrief>>
CloudMusicClient::get_similar_artists(std::int64_t artist_id) {
  nlohmann::json data;
  data["artistid"] = artist_id;

  const auto opts = make_endpoint_options("/api/discovery/simiArtist",
                                          data.dump(), default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_similar_artists"));

  std::vector<ArtistBrief> artists;
  if (j_int(doc, "code", -1) == 200 && doc.contains("artists") &&
      doc["artists"].is_array()) {
    for (const auto &a : doc["artists"]) {
      artists.push_back(parse_artist_brief(a));
    }
  }
  return artists;
}

Result<bool> CloudMusicClient::like_song(std::int64_t id, bool like,
                                         std::int64_t user_id) {
  std::int64_t resolved_uid =
      user_id > 0 ? user_id : cached_user_id_.load(std::memory_order_relaxed);
  if (resolved_uid <= 0 && cookie_jar_) {
    if (const auto mu = cookie_jar_->cookie_value("MUSIC_U");
        mu.has_value() && !mu->empty()) {
      auto status = get_login_status();
      if (status && status->is_login && status->user_id() > 0) {
        resolved_uid = status->user_id();
      }
    }
  }

  nlohmann::json data;
  data["trackId"] = std::to_string(id);
  if (resolved_uid > 0) {
    data["userid"] = std::to_string(resolved_uid);
  }
  data["like"] = like;

  const auto opts = make_endpoint_options("/api/song/like", data.dump(),
                                          default_crypto_, true);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "like_song"));
  const bool ok = (j_int(doc, "code", -1) == 200);
  if (ok) {
    if (like) {
      favorites_.add(id);
    } else {
      favorites_.remove(id);
    }
  }
  return ok;
}

Result<std::vector<std::int64_t>>
CloudMusicClient::get_like_list(std::int64_t uid,
                                std::int64_t liked_playlist_id) {
  std::int64_t liked_pid = liked_playlist_id;
  if (liked_pid <= 0 && uid > 0) {
    for (int offset = 0; offset < 1000;) {
      auto page = get_user_playlists(uid, 100, offset);
      if (!page || !page->is_success || page->playlists.empty()) {
        break;
      }
      for (const auto &pl : page->playlists) {
        if (pl.creator.user_id == uid && pl.special_type == 5 && pl.id > 0) {
          liked_pid = pl.id;
          break;
        }
      }
      if (liked_pid > 0 || !page->more) {
        break;
      }
      offset += static_cast<int>(page->playlists.size());
    }
  }

  if (liked_pid > 0) {
    nlohmann::json req;
    req["id"] = liked_pid;
    req["n"] = 0;
    req["s"] = 0;
    req["newStyle"] = true;
    const auto opts = make_endpoint_options(
        "/api/v6/playlist/detail", req.dump(), default_crypto(), false);
    if (auto resp = http_.api_request(opts)) {
      if (auto doc = parse_response_json(*resp, "get_like_list")) {
        if (j_int(*doc, "code", -1) == 200 && doc->contains("playlist") &&
            (*doc)["playlist"].is_object()) {
          const auto &pl = (*doc)["playlist"];
          std::vector<std::int64_t> ids;
          if (pl.contains("trackIds") && pl["trackIds"].is_array()) {
            ids.reserve(pl["trackIds"].size());
            for (const auto &el : pl["trackIds"]) {
              const std::int64_t tid =
                  el.is_object()
                      ? j_i64(el, "id", 0)
                      : (el.is_number_integer() ? el.get<std::int64_t>() : 0);
              if (tid > 0) {
                ids.push_back(tid);
              }
            }
          }
          favorites_.update(ids);
          return ids;
        }
      }
    }
  }

  nlohmann::json data;
  data["uid"] = uid;

  const EncryptionMode fallback_mode = default_crypto() == EncryptionMode::Weapi
                                           ? EncryptionMode::Weapi
                                           : EncryptionMode::Eapi;
  ApiRequestOptions opts = make_endpoint_options(
      "/api/song/like/get", data.dump(), fallback_mode, false);
  opts.crypto = fallback_mode;
  if (opts.crypto == EncryptionMode::Eapi) {
    opts.url = "https://music.163.com/eapi/song/like/get";
  }
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "get_like_list"));

  std::vector<std::int64_t> ids;
  if (j_int(doc, "code", -1) == 200 && doc.contains("ids") &&
      doc["ids"].is_array()) {
    ids.reserve(doc["ids"].size());
    for (const auto &v : doc["ids"]) {
      if (v.is_number_integer()) {
        ids.push_back(v.get<std::int64_t>());
      }
    }
    favorites_.update(ids);
  }
  return ids;
}

Result<LyricResult> CloudMusicClient::get_lyric(std::int64_t id) {
  nlohmann::json data;
  data["os"] = "pc";
  data["id"] = id;
  data["lv"] = -1;
  data["kv"] = -1;
  data["tv"] = -1;
  data["rv"] = -1;
  data["yv"] = -1;
  data["yrc"] = "true";
  data["showRole"] = "true";
  data["cp"] = "true";

  ApiRequestOptions opts = make_endpoint_options(
      "/api/song/lyric/v1", data.dump(), default_crypto(), false);
  opts.connect_timeout_ms = 4000;
  opts.read_timeout_ms = 5000;

  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "get_lyric"));

  LyricResult out{};
  out.code = j_int(doc, "code", -1);
  if (doc.contains("lrc") && doc["lrc"].is_object()) {
    out.original =
        replace_all_str(j_str(doc["lrc"], "lyric"), "\xE3\x80\x80", " ");
  }

  if (doc.contains("lyricUser") && doc["lyricUser"].is_object()) {
    out.lyric_user = j_str(doc["lyricUser"], "nickname");
  }
  if (doc.contains("transUser") && doc["transUser"].is_object()) {
    out.trans_user = j_str(doc["transUser"], "nickname");
  }

  if (doc.contains("ytlrc") && doc["ytlrc"].is_object()) {
    out.dynamic_translation = j_str(doc["ytlrc"], "lyric");
  }
  if (doc.contains("ttlrc") && doc["ttlrc"].is_object() &&
      !j_str(doc["ttlrc"], "lyric").empty()) {
    out.translation = j_str(doc["ttlrc"], "lyric");
  } else if (doc.contains("tlyric") && doc["tlyric"].is_object()) {
    out.translation = j_str(doc["tlyric"], "lyric");
  }

  if (doc.contains("yromalrc") && doc["yromalrc"].is_object()) {
    out.dynamic_roma = j_str(doc["yromalrc"], "lyric");
  }
  if (doc.contains("romalrc") && doc["romalrc"].is_object()) {
    out.roma = j_str(doc["romalrc"], "lyric");
  }

  if (doc.contains("yrc") && doc["yrc"].is_object()) {
    out.dynamic = j_str(doc["yrc"], "lyric");
  }

  if (j_bool(doc, "nolyric", false) && out.original.empty() &&
      out.dynamic.empty()) {
    return LyricResult{out.code};
  }

  int count_brackets = 0;
  for (std::size_t i = 0; i < out.original.size(); ++i) {
    if (out.original[i] == '[' && (i == 0 || out.original[i - 1] == '\n')) {
      ++count_brackets;
    }
  }
  out.approx_lines = count_brackets;
  return out;
}

Result<std::vector<LyricLine>>
CloudMusicClient::get_parsed_lyric(std::int64_t id) {
  BMN_TRY_ASSIGN(const auto raw_lyric, get_lyric(id));
  return lyric::parse_lyric(raw_lyric);
}

Result<MusicSearchResult> CloudMusicClient::search(std::string_view keywords,
                                                   SearchType type, int limit,
                                                   int offset) {
  if (default_crypto() != EncryptionMode::Plain) {
    return cloud_search(keywords, type, limit, offset);
  }

  nlohmann::json data;
  data["s"] = std::string(keywords);
  data["type"] = static_cast<int>(type);
  data["limit"] = limit;
  data["offset"] = offset;

  const auto opts = make_endpoint_options("/api/search/get", data.dump(),
                                          default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "search"));

  MusicSearchResult out{};
  out.code = j_int(doc, "code", -1);
  out.raw_json = resp.body;
  if (out.code != 200 || !doc.contains("result") ||
      !doc["result"].is_object()) {
    return out;
  }

  const auto &res = doc["result"];
  out.has_more = j_bool(res, "hasMore", false);
  out.song_count = j_int(res, "songCount", 0);
  if (res.contains("songs") && res["songs"].is_array()) {
    out.songs.reserve(res["songs"].size());
    for (const auto &s : res["songs"]) {
      out.songs.push_back(parse_music_detail(s));
    }
  }
  return out;
}

Result<MusicSearchResult>
CloudMusicClient::cloud_search(std::string_view keywords, SearchType type,
                               int limit, int offset) {
  if (type == SearchType::Song) {
    nlohmann::json data;
    data["keyword"] = std::string(keywords);
    data["scene"] = "normal";
    data["limit"] = limit;
    data["offset"] = offset;
    data["needCorrect"] = true;

    const auto opts = make_endpoint_options(
        "/api/search/song/list/page", data.dump(), default_crypto_, false);
    BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
    BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "cloud_search"));

    MusicSearchResult out{};
    out.code = j_int(doc, "code", -1);
    out.raw_json = resp.body;
    if (out.code != 200) {
      return out;
    }
    out.songs = parse_search_song_page(doc, limit, offset, out.song_count,
                                       out.has_more);
    return out;
  }

  nlohmann::json data;
  data["s"] = std::string(keywords);
  data["type"] = static_cast<int>(type);
  data["limit"] = limit;
  data["offset"] = offset;
  data["total"] = true;

  const auto opts = make_endpoint_options("/api/cloudsearch/pc", data.dump(),
                                          default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "cloud_search"));

  MusicSearchResult out{};
  out.code = j_int(doc, "code", -1);
  out.raw_json = resp.body;
  if (out.code != 200 || !doc.contains("result") ||
      !doc["result"].is_object()) {
    return out;
  }

  const auto &res = doc["result"];
  out.song_count = j_int(res, "songCount", 0);
  out.has_more = (offset + limit) < out.song_count;
  if (res.contains("songs") && res["songs"].is_array()) {
    out.songs.reserve(res["songs"].size());
    for (const auto &s : res["songs"]) {
      out.songs.push_back(parse_music_detail(s));
    }
  }
  return out;
}

Result<std::vector<std::string>>
CloudMusicClient::get_search_suggest(std::string_view keywords,
                                     std::string_view type) {
  std::vector<std::string> suggestions;
  std::unordered_set<std::string> seen;
  auto push_unique = [&](std::string kw) {
    if (!kw.empty() && seen.insert(kw).second) {
      suggestions.push_back(std::move(kw));
    }
  };

  if (type == "type" || type == "web") {
    nlohmann::json data;
    data["s"] = std::string(keywords);
    const auto opts = make_endpoint_options(
        "/api/search/suggest/web", data.dump(), default_crypto_, false);
    BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
    BMN_TRY_ASSIGN(const auto doc,
                   parse_response_json(resp, "get_search_suggest"));
    if (j_int(doc, "code", 200) != 200 || !doc.contains("result") ||
        !doc["result"].is_object()) {
      return suggestions;
    }
    const auto &res = doc["result"];
    if (res.contains("songs") && res["songs"].is_array()) {
      for (const auto &item : res["songs"]) {
        push_unique(j_str(item, "name"));
      }
    }
    if (type == "web") {
      for (const char *group : {"artists", "albums", "playlists"}) {
        if (res.contains(group) && res[group].is_array()) {
          for (const auto &item : res[group]) {
            push_unique(j_str(item, "name"));
          }
        }
      }
    }
    return suggestions;
  }

  nlohmann::json data;
  data["keyword"] = std::string(keywords);
  const auto opts = make_endpoint_options("/api/search/pc/suggest/keyword/get",
                                          data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_search_suggest"));

  if (j_int(doc, "code", -1) != 200) {
    return suggestions;
  }
  if (doc.contains("data") && doc["data"].is_object()) {
    const auto &d = doc["data"];
    if (d.contains("suggests") && d["suggests"].is_array()) {
      for (const auto &item : d["suggests"]) {
        push_unique(j_str(item, "keyword"));
      }
    }
    if (suggestions.empty() && d.contains("recs") && d["recs"].is_array()) {
      for (const auto &item : d["recs"]) {
        push_unique(item.is_string() ? item.get<std::string>()
                                     : j_str(item, "keyword"));
      }
    }
  } else if (doc.contains("result") && doc["result"].is_object()) {
    const auto &res = doc["result"];
    if (res.contains("allMatch") && res["allMatch"].is_array()) {
      for (const auto &item : res["allMatch"]) {
        push_unique(j_str(item, "keyword"));
      }
    } else if (res.contains("songs") && res["songs"].is_array()) {
      for (const auto &item : res["songs"]) {
        push_unique(j_str(item, "name"));
      }
    }
  }
  return suggestions;
}

Result<DailySigninResult> CloudMusicClient::daily_signin(int type) {
  nlohmann::json data;
  data["type"] = type;

  const auto opts = make_endpoint_options("/api/point/dailyTask", data.dump(),
                                          default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "daily_signin"));

  DailySigninResult out{};
  out.code = j_int(doc, "code", -1);
  out.message = j_str(doc, "msg", j_str(doc, "message"));
  if (out.code == 200) {
    out.point = j_int(doc, "point", 0);
    if (out.message.empty()) {
      out.message = "ok";
    }
  }
  return out;
}

Result<std::vector<SignLottery>> CloudMusicClient::get_sign_lotteries() {
  const auto opts = make_endpoint_options("/api/pointmall/user/sign/config",
                                          "{}", default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_sign_lotteries"));

  const int code = j_int(doc, "code", -1);
  if (code != 200) {
    return make_error(Errc::ApiError,
                      j_str(doc, "message", "Sign config unavailable"), "",
                      code);
  }
  std::vector<SignLottery> out;
  if (doc.contains("data") && doc["data"].is_object() &&
      doc["data"].contains("lotteryConfig") &&
      doc["data"]["lotteryConfig"].is_array()) {
    for (const auto &item : doc["data"]["lotteryConfig"]) {
      SignLottery lottery{};
      lottery.sign_day = j_int(item, "signDay", 0);
      lottery.lottery_id = j_i64(item, "baseLotteryId", 0);
      lottery.status = j_int(item, "baseLotteryStatus", 0);
      if (item.contains("baseGrant") && item["baseGrant"].is_object()) {
        lottery.grant_type = j_int(item["baseGrant"], "type", 0);
      }
      out.push_back(lottery);
    }
  }
  return out;
}

Result<SignCalendar> CloudMusicClient::get_sign_calendar() {
  const auto opts = make_endpoint_options("/api/pointmall/sign/calendar", "{}",
                                          default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_sign_calendar"));

  SignCalendar out{};
  out.code = j_int(doc, "code", -1);
  if (out.code != 200) {
    return make_error(Errc::ApiError,
                      j_str(doc, "message", "Sign calendar unavailable"), "",
                      out.code);
  }
  if (doc.contains("data") && doc["data"].is_object()) {
    out.sign_str = j_str(doc["data"], "signStr");
    out.now = j_i64(doc["data"], "curTimeStamp", 0);
  }
  return out;
}

Result<bool> CloudMusicClient::yunbei_sign() {
  const auto opts = make_endpoint_options("/api/pointmall/user/sign", "{}",
                                          default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "yunbei_sign"));

  const int code = j_int(doc, "code", -1);
  if (code != 200) {
    return make_error(Errc::ApiError, j_str(doc, "message", "Sign failed"), "",
                      code);
  }
  if (doc.contains("data") && doc["data"].is_object()) {
    return j_bool(doc["data"], "sign", false);
  }
  return false;
}

Result<bool> CloudMusicClient::claim_sign_lottery(std::int64_t lottery_id) {
  nlohmann::json data;
  data["userLotteryId"] = lottery_id;

  const auto opts =
      make_endpoint_options("/api/pointmall/user/sign/lottery/get", data.dump(),
                            default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "claim_sign_lottery"));

  const int code = j_int(doc, "code", -1);
  if (code != 200) {
    return make_error(Errc::ApiError, j_str(doc, "message", "Claim failed"), "",
                      code);
  }
  return doc.contains("data") && !doc["data"].is_null() &&
         !(doc["data"].is_boolean() && !doc["data"].get<bool>());
}

Result<MusicSignStatus> CloudMusicClient::get_music_sign_status(int scene) {
  nlohmann::json data;
  data["type"] = scene;

  const auto opts =
      make_endpoint_options("/api/vipnewcenter/app/minidesk/music/sign/pc",
                            data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_music_sign_status"));

  MusicSignStatus out{};
  out.code = j_int(doc, "code", -1);
  if (out.code != 200) {
    return make_error(Errc::ApiError,
                      j_str(doc, "message", "Music sign unavailable"), "",
                      out.code);
  }
  if (doc.contains("data") && doc["data"].is_object()) {
    const auto &d = doc["data"];
    out.title = j_str(d, "text");
    out.subtitle = j_str(d, "subText");
    out.button = j_str(d, "btnText");
    if (d.contains("signInfoList") && d["signInfoList"].is_array()) {
      for (const auto &item : d["signInfoList"]) {
        MusicSignDay day{};
        day.label = j_str(item, "dayText");
        day.signed_in = j_bool(item, "sign", false);
        day.today = j_bool(item, "today", false);
        out.days.push_back(day);
      }
    }
  }
  return out;
}

Result<bool> CloudMusicClient::music_sign() {
  const auto opts = make_endpoint_options("/api/vip-center-bff/task/sign", "{}",
                                          default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "music_sign"));

  const int code = j_int(doc, "code", -1);
  if (code != 200) {
    return make_error(Errc::ApiError, j_str(doc, "message", "Check-in failed"),
                      "", code);
  }
  return doc.contains("data") && !doc["data"].is_null() &&
         !(doc["data"].is_boolean() && !doc["data"].get<bool>());
}

Result<MusicSignRecord>
CloudMusicClient::record_music_sign(std::int64_t sign_day_time) {
  nlohmann::json data;
  data["signDayTime"] = sign_day_time;
  data["type"] = 1;

  const auto opts = make_endpoint_options(
      "/api/vipnewcenter/app/level/user/checkin/history/detail", data.dump(),
      default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "record_music_sign"));

  const int code = j_int(doc, "code", -1);
  if (code != 200 || !doc.contains("data") || !doc["data"].is_object()) {
    return make_error(Errc::ApiError,
                      j_str(doc, "message", "Music sign record failed"), "",
                      code);
  }
  MusicSignRecord out{};
  const auto &d = doc["data"];
  out.wish_words = j_str(d, "wishWords");
  if (d.contains("songInfo") && d["songInfo"].is_object()) {
    const auto &song = d["songInfo"];
    out.song_id = j_i64(song, "songId", 0);
    out.song_name = j_str(song, "songName");
    out.artist_name = j_str(song, "artistName");
    out.cover_url = j_str(song, "cover");
  }
  return out;
}

Result<UserLevelResult> CloudMusicClient::get_user_level() {
  const auto opts =
      make_endpoint_options("/api/user/level", "{}", default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "get_user_level"));

  UserLevelResult out{};
  out.code = j_int(doc, "code", -1);
  if (out.code != 200) {
    return make_error(Errc::ApiError,
                      j_str(doc, "message", "User level unavailable"), "",
                      out.code);
  }
  out.full = j_bool(doc, "full", false);
  if (doc.contains("data") && doc["data"].is_object()) {
    const auto &d = doc["data"];
    out.level = j_int(d, "level", 0);
    out.progress = j_double(d, "progress", 0.0);
    out.now_play_count = j_int(d, "nowPlayCount", 0);
    out.next_play_count = j_int(d, "nextPlayCount", 0);
    out.now_login_count = j_int(d, "nowLoginCount", 0);
    out.next_login_count = j_int(d, "nextLoginCount", 0);
    out.info = j_str(d, "info");
  }
  return out;
}

Result<PersonalizedPlaylistResult>
CloudMusicClient::get_personalized_playlists(int limit) {
  nlohmann::json data;
  data["limit"] = limit;

  const auto opts = make_endpoint_options("/api/personalized/playlist",
                                          data.dump(), default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_personalized_playlists"));

  PersonalizedPlaylistResult out{};
  out.code = j_int(doc, "code", -1);
  if (out.code == 200 && doc.contains("result") && doc["result"].is_array()) {
    for (const auto &el : doc["result"]) {
      if (!el.is_object()) {
        continue;
      }
      PersonalizedPlaylist pp{};
      pp.id = j_i64(el, "id", 0);
      pp.type = j_int(el, "type", 0);
      pp.name = j_str(el, "name");
      pp.pic_url = j_str(el, "picUrl");
      pp.play_count = j_i64(el, "playCount", 0);
      pp.track_count = j_int(el, "trackCount", 0);
      pp.alg = j_str(el, "alg");
      out.playlists.push_back(std::move(pp));
    }
  }
  return out;
}

Result<std::vector<MusicDetail>> CloudMusicClient::get_daily_recommend_songs() {
  const auto opts = make_endpoint_options("/api/v3/discovery/recommend/songs",
                                          "{}", default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_daily_recommend_songs"));

  const int code = j_int(doc, "code", -1);
  if (code != 200 || !doc.contains("data") || !doc["data"].is_object()) {
    return make_error(Errc::ApiError,
                      j_str(doc, "message", "Daily recommend failed"),
                      resp.body, code);
  }
  std::vector<MusicDetail> out;
  const auto &d = doc["data"];
  if (d.contains("dailySongs") && d["dailySongs"].is_array()) {
    for (const auto &s : d["dailySongs"]) {
      out.push_back(parse_music_detail(s));
    }
  }
  return out;
}

Result<DokiPlaylistResult>
CloudMusicClient::get_doki_playlist(std::int64_t playlist_id,
                                    std::int64_t start_song_id) {
  BMN_TRY_ASSIGN(const auto pl, get_playlist_detail(playlist_id));
  return get_doki_playlist(pl, start_song_id);
}

Result<DokiPlaylistResult>
CloudMusicClient::get_doki_playlist(const PlaylistDetail &playlist,
                                    std::int64_t start_song_id) {
  if (playlist.tracks.empty()) {
    return make_error(Errc::InvalidArgument,
                      "Playlist has no tracks for intelligence mode");
  }
  nlohmann::json data;
  data["playlistId"] = std::to_string(playlist.id);
  data["songId"] = std::to_string(start_song_id);
  data["type"] = "fromPlayAll";
  data["startMusicId"] = std::to_string(playlist.tracks.front().song_id);
  data["count"] = std::to_string(playlist.tracks.size());

  const auto opts = make_endpoint_options("/api/playmode/intelligence/list",
                                          data.dump(), default_crypto_, true);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_doki_playlist"));

  DokiPlaylistResult out{};
  out.code = j_int(doc, "code", -1);
  out.message = j_str(doc, "message");
  if (out.code != 200 || !doc.contains("data") || !doc["data"].is_array()) {
    out.is_success = false;
    return out;
  }

  std::unordered_map<std::int64_t, MusicDetail> map_by_id;
  for (const auto &m : playlist.tracks) {
    map_by_id.emplace(m.song_id, m);
  }

  out.is_success = true;
  struct PendingTrackSlot {
    std::int64_t id = 0;
    std::optional<MusicDetail> detail;
  };
  std::vector<PendingTrackSlot> slots;
  slots.reserve(doc["data"].size());
  std::vector<std::int64_t> missing_ids;
  std::unordered_set<std::int64_t> missing_seen;

  for (const auto &el : doc["data"]) {
    if (!el.is_object()) {
      continue;
    }
    const bool recommended = j_bool(el, "recommended", false);
    const std::int64_t sid = j_i64(el, "id", 0);
    if (!recommended) {
      if (const auto it = map_by_id.find(sid); it != map_by_id.end()) {
        slots.push_back({sid, it->second});
        continue;
      }
    }
    if (el.contains("songInfo") && el["songInfo"].is_object()) {
      auto parsed = parse_music_detail(el["songInfo"]);
      if (parsed.song_id > 0) {
        slots.push_back({parsed.song_id, std::move(parsed)});
        continue;
      }
    }
    if (sid > 0) {
      slots.push_back({sid, std::nullopt});
      if (missing_seen.insert(sid).second) {
        missing_ids.push_back(sid);
      }
    }
  }

  std::unordered_map<std::int64_t, MusicDetail> fetched_by_id;
  for (std::size_t offset = 0; offset < missing_ids.size(); offset += 1000) {
    const std::size_t count =
        std::min<std::size_t>(1000, missing_ids.size() - offset);
    auto batch_res = get_songs_detail(
        std::span<const std::int64_t>(missing_ids.data() + offset, count));
    if (batch_res) {
      for (auto &song : *batch_res) {
        if (song.song_id > 0) {
          fetched_by_id.emplace(song.song_id, std::move(song));
        }
      }
    }
  }

  out.musics.reserve(slots.size());
  for (auto &slot : slots) {
    if (slot.detail.has_value()) {
      out.musics.push_back(std::move(*slot.detail));
    } else if (const auto it = fetched_by_id.find(slot.id);
               it != fetched_by_id.end()) {
      out.musics.push_back(it->second);
    }
  }
  return out;
}

Result<std::vector<MusicDetail>>
CloudMusicClient::get_intelligence_songs(std::int64_t playlist_id,
                                         std::int64_t song_id) {
  nlohmann::json data;
  data["playlistId"] = std::to_string(playlist_id);
  data["songId"] = std::to_string(song_id);
  data["type"] = "fromPlayOne";
  data["startMusicId"] = std::to_string(song_id);
  data["count"] = "1";

  const auto opts = make_endpoint_options("/api/playmode/intelligence/list",
                                          data.dump(), default_crypto_, true);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_intelligence_songs"));

  const int code = j_int(doc, "code", -1);
  if (code != 200 || !doc.contains("data") || !doc["data"].is_array()) {
    return make_error(Errc::ApiError,
                      j_str(doc, "message", "Intelligence list error"),
                      resp.body, code);
  }

  struct PendingTrackSlot {
    std::int64_t id = 0;
    std::optional<MusicDetail> detail;
  };
  std::vector<PendingTrackSlot> slots;
  slots.reserve(doc["data"].size());
  std::vector<std::int64_t> missing_ids;
  std::unordered_set<std::int64_t> missing_seen;

  for (const auto &item : doc["data"]) {
    if (!item.is_object()) {
      continue;
    }
    if (item.contains("songInfo") && item["songInfo"].is_object()) {
      auto parsed = parse_music_detail(item["songInfo"]);
      if (parsed.song_id > 0) {
        slots.push_back({parsed.song_id, std::move(parsed)});
        continue;
      }
    }
    const std::int64_t sid = j_i64(item, "id", 0);
    if (sid > 0) {
      slots.push_back({sid, std::nullopt});
      if (missing_seen.insert(sid).second) {
        missing_ids.push_back(sid);
      }
    }
  }

  std::unordered_map<std::int64_t, MusicDetail> fetched_by_id;
  for (std::size_t offset = 0; offset < missing_ids.size(); offset += 1000) {
    const std::size_t count =
        std::min<std::size_t>(1000, missing_ids.size() - offset);
    auto batch_res = get_songs_detail(
        std::span<const std::int64_t>(missing_ids.data() + offset, count));
    if (batch_res) {
      for (auto &song : *batch_res) {
        if (song.song_id > 0) {
          fetched_by_id.emplace(song.song_id, std::move(song));
        }
      }
    }
  }

  std::vector<MusicDetail> songs;
  songs.reserve(slots.size());
  for (auto &slot : slots) {
    if (slot.detail.has_value()) {
      songs.push_back(std::move(*slot.detail));
    } else if (const auto it = fetched_by_id.find(slot.id);
               it != fetched_by_id.end()) {
      songs.push_back(it->second);
    }
  }
  return songs;
}

Result<AlbumDetailResult>
CloudMusicClient::get_album_detail(std::int64_t album_id) {
  const auto opts =
      make_endpoint_options("/api/v1/album/" + std::to_string(album_id), "{}",
                            default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "get_album_detail"));

  AlbumDetailResult out{};
  out.code = j_int(doc, "code", -1);
  if (out.code != 200 || !doc.contains("album") || !doc["album"].is_object()) {
    out.is_success = false;
    return out;
  }

  out.is_success = true;
  const auto &al = doc["album"];
  out.album_id = j_i64(al, "id", album_id);
  out.name = j_str(al, "name");
  out.pic_url = j_str(al, "picUrl");
  out.description = j_str(al, "description");
  out.publish_time = j_i64(al, "publishTime", 0);
  out.company = j_str(al, "company");
  out.sub_type = j_str(al, "subType");
  out.size = j_int(al, "size", 0);
  if (al.contains("info") && al["info"].is_object()) {
    out.comment_count = j_int(al["info"], "commentCount", 0);
  }
  if (al.contains("artists") && al["artists"].is_array()) {
    for (const auto &ar : al["artists"]) {
      if (ar.is_object()) {
        const std::string ar_name = j_str(ar, "name");
        if (!ar_name.empty()) {
          out.artists.push_back(ar_name);
          out.artist_ids.push_back(j_i64(ar, "id", 0));
        }
      }
    }
  }
  if (doc.contains("songs") && doc["songs"].is_array()) {
    for (const auto &s : doc["songs"]) {
      out.songs.push_back(parse_music_detail(s));
    }
  }
  return out;
}

Result<AlbumDynamicResult>
CloudMusicClient::get_album_dynamic(std::int64_t album_id) {
  nlohmann::json data;
  data["id"] = album_id;

  const auto opts = make_endpoint_options("/api/album/detail/dynamic",
                                          data.dump(), default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_album_dynamic"));

  AlbumDynamicResult out{};
  out.code = j_int(doc, "code", -1);
  out.subscribed = j_bool(doc, "isSub", false);
  out.sub_count = j_i64(doc, "subCount", 0);
  out.comment_count = j_int(doc, "commentCount", 0);
  out.share_count = j_int(doc, "shareCount", 0);
  return out;
}

Result<ArtistSongsResult>
CloudMusicClient::get_artist_top_songs(std::int64_t artist_id) {
  nlohmann::json data;
  data["id"] = artist_id;

  const auto opts = make_endpoint_options("/api/artist/top/song", data.dump(),
                                          default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_artist_top_songs"));

  ArtistSongsResult out{};
  out.code = j_int(doc, "code", -1);
  if (out.code != 200) {
    out.is_success = false;
    return out;
  }
  out.is_success = true;
  out.more = j_bool(doc, "more", false);
  if (doc.contains("songs") && doc["songs"].is_array()) {
    out.total = static_cast<int>(doc["songs"].size());
    for (const auto &s : doc["songs"]) {
      out.songs.push_back(parse_music_detail(s));
    }
  }
  return out;
}

Result<std::string> CloudMusicClient::homepage(bool refresh) {
  nlohmann::json cursor;
  cursor["offset"] = 0;
  cursor["blockCodeOrderList"] = nlohmann::json::array({
      "HOMEPAGE_BLOCK_PLAYLIST_RCMD",
      "HOMEPAGE_BLOCK_STYLE_RCMD",
      "HOMEPAGE_BLOCK_MGC_PLAYLIST",
  });

  nlohmann::json ext_info;
  ext_info["abInfo"] = {{"hp-new-homepageV3.1", "t3"}};

  nlohmann::json data;
  data["refresh"] = refresh;
  data["cursor"] = cursor.dump();
  data["extInfo"] = ext_info.dump();
  data["newStyle"] = true;

  const auto opts = make_endpoint_options("/api/homepage/block/page",
                                          data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  return resp.body;
}

Result<HomePageResult> CloudMusicClient::get_homepage_blocks(bool refresh) {
  BMN_TRY_ASSIGN(const auto body, homepage(refresh));
  const auto doc = nlohmann::json::parse(body, nullptr, false);
  HomePageResult out{};
  if (!doc.is_object()) {
    return out;
  }
  out.code = j_int(doc, "code", -1);
  if (!doc.contains("data") || !doc["data"].is_object() ||
      !doc["data"].contains("blocks") || !doc["data"]["blocks"].is_array()) {
    return out;
  }
  auto fill_from_ui = [](const nlohmann::json &ui, std::string &name_out,
                         std::string &pic_out) {
    if (!ui.is_object()) {
      return;
    }
    if (name_out.empty() && ui.contains("mainTitle") &&
        ui["mainTitle"].is_object()) {
      name_out = j_str(ui["mainTitle"], "title");
    }
    if (pic_out.empty()) {
      if (ui.contains("image") && ui["image"].is_object()) {
        pic_out = j_str(ui["image"], "imageUrl");
      } else if (ui.contains("images") && ui["images"].is_array() &&
                 !ui["images"].empty() && ui["images"][0].is_object()) {
        pic_out = j_str(ui["images"][0], "imageUrl");
      }
    }
  };

  for (const auto &block : doc["data"]["blocks"]) {
    if (!block.is_object()) {
      continue;
    }
    HomeBlock entry{};
    entry.code = j_str(block, "blockCode", j_str(block, "code"));
    if (block.contains("uiElement") && block["uiElement"].is_object()) {
      const auto &bui = block["uiElement"];
      if (bui.contains("subTitle") && bui["subTitle"].is_object()) {
        entry.title = j_str(bui["subTitle"], "title");
      }
      if (entry.title.empty() && bui.contains("mainTitle") &&
          bui["mainTitle"].is_object()) {
        entry.title = j_str(bui["mainTitle"], "title");
      }
    }
    if (!block.contains("creatives") || !block["creatives"].is_array()) {
      out.blocks.push_back(std::move(entry));
      continue;
    }
    for (const auto &creative : block["creatives"]) {
      if (!creative.is_object() || !creative.contains("resources") ||
          !creative["resources"].is_array()) {
        continue;
      }
      const nlohmann::json *creative_ui =
          creative.contains("uiElement") && creative["uiElement"].is_object()
              ? &creative["uiElement"]
              : nullptr;
      for (const auto &res : creative["resources"]) {
        if (!res.is_object()) {
          continue;
        }
        const std::string type = j_str(res, "resourceType");
        const nlohmann::json *ext = res.contains("resourceExtInfo") &&
                                            res["resourceExtInfo"].is_object()
                                        ? &res["resourceExtInfo"]
                                        : nullptr;
        if (type == "list" || type == "playlist") {
          PersonalizedPlaylist item{};
          item.id = j_i64(res, "resourceId", j_i64(creative, "creativeId", 0));
          item.alg = j_str(res, "alg", j_str(creative, "alg"));
          if (res.contains("uiElement")) {
            fill_from_ui(res["uiElement"], item.name, item.pic_url);
          }
          if (creative_ui != nullptr) {
            fill_from_ui(*creative_ui, item.name, item.pic_url);
          }
          if (ext != nullptr) {
            item.play_count = j_i64(*ext, "playCount", 0);
          }
          if (item.id > 0) {
            entry.playlists.push_back(std::move(item));
          }
        } else if (type == "song" && ext != nullptr &&
                   ext->contains("songData") &&
                   (*ext)["songData"].is_object()) {
          MusicDetail song = parse_music_detail((*ext)["songData"]);
          if (song.song_id > 0) {
            entry.songs.push_back(std::move(song));
          }
        }
      }
    }
    out.blocks.push_back(std::move(entry));
  }
  return out;
}

Result<PlaylistDetail> CloudMusicClient::get_private_radar_playlist() {
  constexpr std::int64_t kFallbackRadarId = 3136952023;
  std::int64_t radar_id = 0;

  nlohmann::json data;
  data["newStyle"] = true;
  const auto opts = make_endpoint_options("/api/pc/customize/block/page",
                                          data.dump(), default_crypto_, false);
  if (auto resp = http_.api_request(opts)) {
    if (auto doc = parse_response_json(*resp, "get_private_radar_playlist");
        doc && j_int(*doc, "code", -1) == 200 && doc->contains("data") &&
        (*doc)["data"].is_object() && (*doc)["data"].contains("blocks") &&
        (*doc)["data"]["blocks"].is_array()) {
      for (const auto &block : (*doc)["data"]["blocks"]) {
        if (!block.is_object()) {
          continue;
        }
        const std::string code =
            j_str(block, "code", j_str(block, "blockCode"));
        if (!code.empty() && code != "CUSTOMIZE_PLAYLIST_MGC") {
          continue;
        }
        if (!block.contains("creatives") || !block["creatives"].is_array()) {
          continue;
        }
        for (const auto &creative : block["creatives"]) {
          if (!creative.is_object()) {
            continue;
          }
          if (creative.contains("resources") &&
              creative["resources"].is_array()) {
            for (const auto &res : creative["resources"]) {
              if (!res.is_object()) {
                continue;
              }
              const std::string rtype = j_str(res, "resourceType");
              if (rtype == "playlist" || rtype == "list" || rtype.empty()) {
                radar_id = j_i64(res, "resourceId", 0);
                if (radar_id > 0) {
                  break;
                }
              }
            }
          }
          if (radar_id <= 0) {
            radar_id = j_i64(creative, "creativeId", 0);
          }
          if (radar_id > 0) {
            break;
          }
        }
        if (radar_id > 0) {
          break;
        }
      }
    }
  }

  return get_playlist_detail(radar_id > 0 ? radar_id : kFallbackRadarId);
}

Result<std::string> CloudMusicClient::batch(std::string_view batch_json) {
  const auto opts = make_endpoint_options("/api/batch", std::string(batch_json),
                                          default_crypto_, true);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  return resp.body;
}

Result<bool> CloudMusicClient::post_client_log(std::string_view logs_json) {
  nlohmann::json data;
  data["logs"] = std::string(logs_json);
  ApiRequestOptions opts = make_endpoint_options(
      "/api/feedback/weblog", data.dump(), EncryptionMode::Eapi, false);
  if (opts.crypto != EncryptionMode::Weapi) {
    opts.crypto = EncryptionMode::Eapi;
    opts.ua = UserAgentType::Client;
    opts.url = "https://clientlog.music.163.com/eapi/feedback/weblog";
    opts.os = "osx";
    opts.encrypted_response = false;
    opts.allow_degrade = false;
  }
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "post_client_log"));
  return j_int(doc, "code", -1) == 200;
}

Result<bool> CloudMusicClient::notify_music_play_start(std::int64_t id,
                                                       std::int64_t source_id) {
  const std::string source = source_id > 0 ? std::to_string(source_id) : "";
  nlohmann::json action_json;
  action_json["id"] = id;
  action_json["type"] = "song";
  action_json["mainsite"] = "1";
  action_json["mainsiteWeb"] = "1";
  action_json["content"] = source.empty() ? "" : "id=" + source;

  nlohmann::json entry;
  entry["action"] = "startplay";
  entry["json"] = std::move(action_json);
  return post_client_log(nlohmann::json::array({std::move(entry)}).dump());
}

Result<bool> CloudMusicClient::notify_music_play_done(
    std::int64_t id, int played_sec, std::string_view end, bool local,
    std::int64_t source_id, std::string_view source_type) {
  const std::string source = source_id > 0 ? std::to_string(source_id) : "";
  nlohmann::json action_json;
  action_json["download"] = local ? 1 : 0;
  action_json["end"] = std::string(end);
  action_json["id"] = id;
  action_json["sourceId"] = source;
  action_json["time"] = std::max(1, played_sec);
  action_json["type"] = "song";
  action_json["wifi"] = 0;
  action_json["source"] =
      source_type.empty() ? std::string("list") : std::string(source_type);
  action_json["mainsite"] = "1";
  action_json["mainsiteWeb"] = "1";
  action_json["content"] = source.empty() ? "" : "id=" + source;

  nlohmann::json entry;
  entry["action"] = "play";
  entry["json"] = std::move(action_json);
  return post_client_log(nlohmann::json::array({std::move(entry)}).dump());
}

Result<crypto::XeapiPublicKey>
CloudMusicClient::refresh_xeapi_public_key(std::string_view online_api_path) {
  if (!online_api_path.empty()) {
    const auto cur = http_.xeapi_public_key();
    const std::string req_json =
        crypto::xeapi_build_pubkey_request(cur.version, "active");
    const auto opts = make_endpoint_options(online_api_path, req_json,
                                            EncryptionMode::Eapi, false);
    BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
    BMN_TRY_ASSIGN(auto pk, crypto::xeapi_parse_pubkey_response(resp.body));
    http_.set_xeapi_public_key(pk);
    return pk;
  }
  auto loaded = http_.load_local_xeapi_public_key();
  if (loaded) {
    return loaded;
  }
  auto fallback = crypto::xeapi_default_public_key();
  http_.set_xeapi_public_key(fallback);
  return fallback;
}

Result<HttpResponse>
CloudMusicClient::request_raw(const ApiRequestOptions &options) {
  return http_.api_request(options);
}

}
