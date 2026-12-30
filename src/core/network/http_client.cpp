#include <core/network/ca_bundle.hpp>
#include <core/network/device_info.hpp>
#include <core/network/http.hpp>

#include <curl/curl.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <sstream>

namespace b_music_base_ncm {

namespace {

std::mutex g_proxy_mutex;
GlobalProxyMode g_proxy_mode = GlobalProxyMode::None;
std::string g_proxy_url;
std::atomic<std::uint64_t> g_proxy_epoch{1};
constexpr std::size_t kMaxPooledCurlHandles = 8;
constexpr std::size_t kLargeUploadBodyThreshold = 65536;

class CurlGlobalGuard {
public:
  CurlGlobalGuard() { curl_global_init(CURL_GLOBAL_DEFAULT); }
  ~CurlGlobalGuard() { curl_global_cleanup(); }
};

void ensure_curl_global() {
  static CurlGlobalGuard guard;
  (void)guard;
}

std::string to_lower_ascii(std::string_view sv) {
  std::string out;
  out.reserve(sv.size());
  for (unsigned char c : sv) {
    out.push_back(static_cast<char>(std::tolower(c)));
  }
  return out;
}

std::string trim_ascii(std::string_view sv) {
  std::size_t start = 0;
  while (start < sv.size() &&
         std::isspace(static_cast<unsigned char>(sv[start])) != 0) {
    ++start;
  }
  std::size_t end = sv.size();
  while (end > start &&
         std::isspace(static_cast<unsigned char>(sv[end - 1])) != 0) {
    --end;
  }
  return std::string(sv.substr(start, end - start));
}

std::size_t curl_write_cb(char *ptr, std::size_t size, std::size_t nmemb,
                          void *userdata) {
  const std::size_t total = size * nmemb;
  auto *buf = static_cast<std::vector<std::uint8_t> *>(userdata);
  buf->insert(buf->end(), reinterpret_cast<const std::uint8_t *>(ptr),
              reinterpret_cast<const std::uint8_t *>(ptr) + total);
  return total;
}

std::size_t curl_header_cb(char *buffer, std::size_t size, std::size_t nitems,
                           void *userdata) {
  const std::size_t total = size * nitems;
  auto *headers =
      static_cast<std::map<std::string, std::vector<std::string>> *>(userdata);
  std::string_view line(buffer, total);
  const auto colon = line.find(':');
  if (colon != std::string_view::npos) {
    const std::string key = to_lower_ascii(trim_ascii(line.substr(0, colon)));
    const std::string val = trim_ascii(line.substr(colon + 1));
    if (!key.empty()) {
      (*headers)[key].push_back(val);
    }
  }
  return total;
}

std::string generate_request_id() {
  const auto now_sec = std::chrono::duration_cast<std::chrono::seconds>(
                           std::chrono::system_clock::now().time_since_epoch())
                           .count();
  return std::to_string(now_sec);
}

bool bytes_are_json_container(std::span<const std::uint8_t> bytes) {
  std::size_t idx = 0;
  while (idx < bytes.size() && std::isspace(bytes[idx]) != 0) {
    ++idx;
  }
  if (idx >= bytes.size() || (bytes[idx] != '{' && bytes[idx] != '[')) {
    return false;
  }
  return nlohmann::json::accept(bytes.begin(), bytes.end());
}

bool response_looks_like_json(const HttpResponse &resp) {
  return bytes_are_json_container(resp.raw_bytes);
}

bool response_is_route_missing(const HttpResponse &resp) {
  const auto doc = nlohmann::json::parse(resp.body, nullptr, false);
  if (doc.is_discarded() || !doc.is_object()) {
    return false;
  }
  const auto code_it = doc.find("code");
  if (code_it == doc.end() || !code_it->is_number_integer() ||
      code_it->get<int>() != 404) {
    return false;
  }
  std::string msg;
  if (const auto it = doc.find("message"); it != doc.end() && it->is_string()) {
    msg = it->get<std::string>();
  } else if (const auto it2 = doc.find("msg");
             it2 != doc.end() && it2->is_string()) {
    msg = it2->get<std::string>();
  }
  const std::string lower = to_lower_ascii(msg);
  return msg.find("\xE6\x8E\xA5\xE5\x8F\xA3") != std::string::npos ||
         lower.find("not found") != std::string::npos ||
         lower.find("no such") != std::string::npos;
}

bool is_write_api(std::string_view path) {
  static constexpr std::string_view kWritePaths[] = {
      "/api/album/sub",
      "/api/album/unsub",
      "/api/artist/sub",
      "/api/artist/unsub",
      "/api/batch",
      "/api/cloud/del",
      "/api/cloud/pub/v2",
      "/api/cloud/user/song/match",
      "/api/djradio/sub",
      "/api/djradio/unsub",
      "/api/feedback/weblog",
      "/api/listen/together/end/v2",
      "/api/listen/together/heartbeat",
      "/api/listen/together/invite/message/send",
      "/api/listen/together/play/command/report",
      "/api/listen/together/play/invitation/accept",
      "/api/listen/together/room/create",
      "/api/listen/together/sync/list/command/report",
      "/api/login",
      "/api/login/token/refresh",
      "/api/logout",
      "/api/msg/private/send",
      "/api/mv/sub",
      "/api/mv/unsub",
      "/api/playlist/cover/update",
      "/api/playlist/create",
      "/api/playlist/desc/update",
      "/api/playlist/order/update",
      "/api/playlist/remove",
      "/api/playlist/subscribe",
      "/api/playlist/tags/update",
      "/api/playlist/unsubscribe",
      "/api/playlist/update/name",
      "/api/playlist/update/privacy",
      "/api/point/dailyTask",
      "/api/pointmall/user/sign",
      "/api/pointmall/user/sign/lottery/get",
      "/api/radio/trash/add",
      "/api/resource/comments/add",
      "/api/resource/comments/delete",
      "/api/resource/like",
      "/api/resource/unlike",
      "/api/share/friends/resource",
      "/api/sms/captcha/sent",
      "/api/vipauth/app/interests/auth/set",
      "/api/sms/captcha/verify",
      "/api/song/like",
      "/api/upload/cloud/info/v2",
      "/api/upload/img/op",
      "/api/user/avatar/upload/v1",
      "/api/user/profile/update",
      "/api/v1/comment/like",
      "/api/v1/comment/unlike",
      "/api/v1/playlist/manipulate/tracks",
      "/api/v1/resource/comments/reply",
      "/api/vip-center-bff/task/sign",
      "/api/w/login/cellphone",
  };
  if (path.starts_with("/api/user/follow/") ||
      path.starts_with("/api/user/delfollow/")) {
    return true;
  }
  return std::find(std::begin(kWritePaths), std::end(kWritePaths), path) !=
         std::end(kWritePaths);
}

bool can_resend(const ApiRequestOptions &options,
                const Result<HttpResponse> &resp) {
  if (!is_write_api(options.api_path)) {
    return true;
  }
  return resp && (resp->status_code == 404 || response_is_route_missing(*resp));
}

ApiRequestOptions build_degraded_eapi_options(const ApiRequestOptions &orig,
                                              std::string_view reason) {
  ApiRequestOptions out = orig;
  out.crypto = EncryptionMode::Eapi;
  out.ua = UserAgentType::Client;

  std::string_view subpath = orig.api_path;
  if (subpath.starts_with("/api/")) {
    subpath.remove_prefix(5);
  } else if (subpath.starts_with("/")) {
    subpath.remove_prefix(1);
  }

  std::string query_suffix;
  if (const auto qpos = orig.url.find('?'); qpos != std::string::npos) {
    query_suffix = orig.url.substr(qpos);
  }

  if (orig.api_path == "/api/song/like/get" ||
      orig.api_path == "/api/register/anonimous") {
    out.url =
        "https://music.163.com/eapi/" + std::string(subpath) + query_suffix;
  } else {
    out.url = "https://interface.music.163.com/eapi/" + std::string(subpath) +
              query_suffix;
  }
  out.extra_headers.emplace_back("X-Client-Enc-State", "DEGRADE");
  out.extra_headers.emplace_back("X-Degrade-Reason", std::string(reason));
  return out;
}

ApiRequestOptions build_degraded_weapi_options(const ApiRequestOptions &orig) {
  ApiRequestOptions out = orig;
  out.crypto = EncryptionMode::Weapi;
  out.ua = UserAgentType::Pc;
  out.encrypted_response = false;

  std::string_view subpath = orig.api_path;
  if (subpath.starts_with("/api/")) {
    subpath.remove_prefix(5);
  } else if (subpath.starts_with("/")) {
    subpath.remove_prefix(1);
  }

  std::string query_suffix;
  if (const auto qpos = orig.url.find('?'); qpos != std::string::npos) {
    query_suffix = orig.url.substr(qpos);
  }
  out.url =
      "https://music.163.com/weapi/" + std::string(subpath) + query_suffix;

  out.extra_headers.erase(
      std::remove_if(out.extra_headers.begin(), out.extra_headers.end(),
                     [](const std::pair<std::string, std::string> &kv) {
                       return kv.first == "X-Client-Enc-State" ||
                              kv.first == "X-Degrade-Reason";
                     }),
      out.extra_headers.end());
  return out;
}

std::string resolve_header_field(std::string_view cfg_override,
                                 const CookieJar &jar,
                                 std::string_view cookie_name,
                                 std::string_view url,
                                 std::string_view fallback) {
  if (!cfg_override.empty()) {
    return std::string(cfg_override);
  }
  if (const auto val = jar.cookie_value(cookie_name, url);
      val.has_value() && !val->empty()) {
    return *val;
  }
  return std::string(fallback);
}

std::string resolve_app_ver(const HttpConfig &cfg, const CookieJar *jar,
                            std::string_view url) {
  if (!cfg.app_ver_full.empty() && cfg.app_ver_full != kDefaultAppVerFull) {
    return cfg.app_ver_full;
  }
  if (jar != nullptr) {
    if (const auto val = jar->cookie_value("appver", url);
        val.has_value() && !val->empty()) {
      return *val;
    }
  }
  return cfg.app_ver_full.empty() ? std::string(kDefaultAppVerFull)
                                  : cfg.app_ver_full;
}

nlohmann::json build_client_header_json(const HttpConfig &cfg,
                                        const CookieJar &jar,
                                        std::string_view url,
                                        const std::string &anti_cheat_token) {
  const auto &dev = local_device_info();
  nlohmann::json header = nlohmann::json::object();
  header["os"] = "pc";
  header["appver"] = resolve_app_ver(cfg, &jar, url);
  header["deviceId"] =
      resolve_header_field(cfg.device_id, jar, "deviceId", url, dev.device_id);
  header["requestId"] = generate_request_id();
  header["clientSign"] = resolve_header_field(
      cfg.client_sign, jar, "clientSign", url, dev.client_sign);
  header["osver"] =
      resolve_header_field(cfg.os_ver, jar, "osver", url, dev.os_ver);
  header["Nm-GCore-Status"] = "1";

  if (!anti_cheat_token.empty()) {
    header["X-antiCheatToken"] = anti_cheat_token;
  }

  const auto music_u = jar.cookie_value("MUSIC_U", url);
  const auto music_a = jar.cookie_value("MUSIC_A", url);
  const auto csrf = jar.cookie_value("__csrf");

  if (music_u.has_value() && !music_u->empty()) {
    header["MUSIC_U"] = *music_u;
  } else if (music_a.has_value() && !music_a->empty()) {
    header["MUSIC_A"] = *music_a;
  }
  if (csrf.has_value() && !csrf->empty()) {
    header["__csrf"] = *csrf;
  }
  if (url.find("/login/token/refresh") != std::string_view::npos) {
    const auto music_r_u = jar.cookie_value("MUSIC_R_U");
    if (music_r_u.has_value() && !music_r_u->empty()) {
      header["MUSIC_R_U"] = *music_r_u;
    }
  }
  return header;
}

std::string json_object_to_form(const nlohmann::json &obj) {
  std::string out;
  if (!obj.is_object()) {
    return out;
  }
  for (auto it = obj.begin(); it != obj.end(); ++it) {
    if (!out.empty()) {
      out.push_back('&');
    }
    std::string val_str;
    if (it.value().is_string()) {
      val_str = it.value().get<std::string>();
    } else if (it.value().is_boolean()) {
      val_str = it.value().get<bool>() ? "true" : "false";
    } else if (it.value().is_null()) {
      val_str.clear();
    } else {
      val_str = it.value().dump();
    }
    out += crypto::url_encode(it.key()) + "=" + crypto::url_encode(val_str);
  }
  return out;
}

std::filesystem::path default_aegis_pubkey_path() {
#if defined(_WIN32)
  if (const char *local_app = std::getenv("LOCALAPPDATA");
      local_app != nullptr && *local_app != '\0') {
    return std::filesystem::path(local_app) / "NetEase" / "CloudMusic" /
           "Aegis" / "pubkey";
  }
#endif
  return {};
}

}

HttpClient::HttpClient(HttpConfig config, std::shared_ptr<CookieJar> cookie_jar)
    : config_(std::move(config)),
      cookie_jar_(cookie_jar ? std::move(cookie_jar)
                             : std::make_shared<CookieJar>()),
      xeapi_pubkey_(crypto::xeapi_default_public_key()) {
  ensure_curl_global();
  (void)load_local_xeapi_public_key();
}

HttpClient::~HttpClient() {
  std::lock_guard<std::mutex> lock(curl_pool_mutex_);
  for (void *h : curl_pool_) {
    if (h != nullptr) {
      curl_easy_cleanup(static_cast<CURL *>(h));
    }
  }
  curl_pool_.clear();
}

HttpConfig HttpClient::config() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return config_;
}

void HttpClient::set_config(HttpConfig config) {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    config_ = std::move(config);
  }
  config_epoch_.fetch_add(1, std::memory_order_release);
}

std::uint64_t HttpClient::current_pool_epoch() const noexcept {
  const std::uint64_t ce = config_epoch_.load(std::memory_order_acquire);
  const std::uint64_t pe = g_proxy_epoch.load(std::memory_order_acquire);
  return (ce << 32) ^ pe;
}

void *HttpClient::acquire_curl_handle(std::uint64_t &out_epoch) {
  out_epoch = current_pool_epoch();
  CURL *reused = nullptr;
  {
    std::lock_guard<std::mutex> lock(curl_pool_mutex_);
    if (curl_pool_epoch_ != out_epoch) {
      for (void *h : curl_pool_) {
        if (h != nullptr) {
          curl_easy_cleanup(static_cast<CURL *>(h));
        }
      }
      curl_pool_.clear();
      curl_pool_epoch_ = out_epoch;
    }
    if (!curl_pool_.empty()) {
      reused = static_cast<CURL *>(curl_pool_.back());
      curl_pool_.pop_back();
    }
  }
  if (reused != nullptr) {
    curl_easy_reset(reused);
    return reused;
  }
  return curl_easy_init();
}

void HttpClient::release_curl_handle(void *handle, std::uint64_t epoch,
                                     bool reusable) {
  if (handle == nullptr) {
    return;
  }
  CURL *easy = static_cast<CURL *>(handle);
  if (!reusable || epoch != current_pool_epoch()) {
    curl_easy_cleanup(easy);
    return;
  }
  curl_easy_reset(easy);
  bool stored = false;
  {
    std::lock_guard<std::mutex> lock(curl_pool_mutex_);
    if (curl_pool_epoch_ == epoch &&
        curl_pool_.size() < kMaxPooledCurlHandles) {
      curl_pool_.push_back(easy);
      stored = true;
    }
  }
  if (!stored) {
    curl_easy_cleanup(easy);
  }
}

void HttpClient::set_xeapi_public_key(crypto::XeapiPublicKey pubkey) {
  std::lock_guard<std::mutex> lock(mutex_);
  xeapi_pubkey_ = std::move(pubkey);
}

crypto::XeapiPublicKey HttpClient::xeapi_public_key() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return xeapi_pubkey_;
}

Result<crypto::XeapiPublicKey> HttpClient::load_local_xeapi_public_key(
    const std::filesystem::path &pubkey_path) {
  const auto target =
      pubkey_path.empty() ? default_aegis_pubkey_path() : pubkey_path;
  if (target.empty()) {
    return make_error(Errc::NotFound, "No local Aegis pubkey path configured");
  }
  std::ifstream ifs(target, std::ios::in | std::ios::binary);
  if (!ifs.is_open()) {
    return make_error(Errc::NotFound, "Local Aegis pubkey file not found",
                      target.string());
  }
  std::ostringstream oss;
  oss << ifs.rdbuf();
  std::string raw_text = trim_ascii(oss.str());
  if (!raw_text.empty() && raw_text.front() != '{') {
    if (auto decoded = crypto::base64_decode(raw_text);
        decoded && !decoded->empty()) {
      raw_text.assign(reinterpret_cast<const char *>(decoded->data()),
                      decoded->size());
    }
  }
  const auto parsed = nlohmann::json::parse(raw_text, nullptr, false);
  if (parsed.is_discarded() || !parsed.is_object()) {
    return make_error(Errc::JsonParseError, "Invalid Aegis pubkey JSON",
                      target.string());
  }

  crypto::XeapiPublicKey pk = crypto::xeapi_default_public_key();
  if (parsed.contains("publicKey") && parsed["publicKey"].is_string()) {
    pk.public_key = parsed["publicKey"].get<std::string>();
  }
  if (parsed.contains("version")) {
    if (parsed["version"].is_string()) {
      pk.version = parsed["version"].get<std::string>();
    } else if (parsed["version"].is_number_integer()) {
      pk.version = std::to_string(parsed["version"].get<std::int64_t>());
    }
  }
  if (parsed.contains("sk") && parsed["sk"].is_string()) {
    pk.sk = parsed["sk"].get<std::string>();
  }
  if (parsed.contains("nextUpdateTime") &&
      parsed["nextUpdateTime"].is_number_integer()) {
    pk.next_update_time = parsed["nextUpdateTime"].get<std::int64_t>();
  }

  set_xeapi_public_key(pk);
  return pk;
}

crypto::XeapiSession HttpClient::xeapi_session() const {
  std::lock_guard<std::mutex> lock(mutex_);
  if (xeapi_session_.session_id.empty() || xeapi_session_.session_key.empty()) {
    return {};
  }
  if (xeapi_session_updated_at_ == std::chrono::steady_clock::time_point{} ||
      std::chrono::steady_clock::now() - xeapi_session_updated_at_ >=
          std::chrono::minutes(1)) {
    return {};
  }
  return xeapi_session_;
}

void HttpClient::set_xeapi_session(crypto::XeapiSession session) {
  std::lock_guard<std::mutex> lock(mutex_);
  const std::size_t klen = session.session_key.size();
  const bool valid =
      !session.session_id.empty() && (klen == 16 || klen == 24 || klen == 32);
  xeapi_session_ = valid ? std::move(session) : crypto::XeapiSession{};
  xeapi_session_updated_at_ = valid ? std::chrono::steady_clock::now()
                                    : std::chrono::steady_clock::time_point{};
}

void HttpClient::clear_xeapi_session() {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    xeapi_session_ = {};
    xeapi_session_updated_at_ = {};
  }
  std::lock_guard<std::mutex> dlock(degrade_mutex_);
  xeapi_failures_ = 0;
  xeapi_window_start_ = {};
  xeapi_degrade_until_ = {};
}

bool HttpClient::is_xeapi_globally_degraded() {
  std::lock_guard<std::mutex> lock(degrade_mutex_);
  const auto now = std::chrono::steady_clock::now();
  if (xeapi_degrade_until_ != std::chrono::steady_clock::time_point{} &&
      now < xeapi_degrade_until_) {
    return true;
  }
  return false;
}

void HttpClient::record_xeapi_outcome(bool success) {
  std::lock_guard<std::mutex> lock(degrade_mutex_);
  const auto now = std::chrono::steady_clock::now();
  if (success) {
    xeapi_failures_ = 0;
    xeapi_degrade_until_ = {};
    return;
  }
  if (xeapi_failures_ == 0 ||
      now - xeapi_window_start_ > std::chrono::seconds(60)) {
    xeapi_window_start_ = now;
    xeapi_failures_ = 1;
  } else {
    ++xeapi_failures_;
  }
  if (xeapi_failures_ >= 3) {
    xeapi_degrade_until_ = now + std::chrono::seconds(300);
    xeapi_failures_ = 0;
  }
}

std::string HttpClient::choose_user_agent(UserAgentType ua,
                                          std::string_view app_ver) {
  const std::string_view resolved_ver =
      app_ver.empty() ? kDefaultAppVerFull : app_ver;
  switch (ua) {
  case UserAgentType::Pc:
#if defined(_WIN32)
    return "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
           "(KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36";
#elif defined(__APPLE__)
    return "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) "
           "AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 "
           "Safari/537.36";
#else
    return "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 "
           "(KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36";
#endif
  case UserAgentType::Mobile:
    return "Mozilla/5.0 (iPhone; CPU iPhone OS 13_5_1 like Mac OS X) "
           "AppleWebKit/605.1.15 (KHTML, like Gecko) Version/13.1.1 "
           "Mobile/15E148 Safari/604.1";
  case UserAgentType::Client:
#if defined(_WIN32)
    return "Mozilla/5.0 (Windows NT 10.0; WOW64) AppleWebKit/537.36 "
           "(KHTML, like Gecko) Safari/537.36 Chrome/91.0.4472.164 "
           "NeteaseMusicDesktop/" +
           std::string(resolved_ver);
#elif defined(__APPLE__)
    return "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) "
           "AppleWebKit/537.36 (KHTML, like Gecko) Safari/537.36 "
           "Chrome/91.0.4472.164 NeteaseMusicDesktop/" +
           std::string(resolved_ver);
#else
    return "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 "
           "(KHTML, like Gecko) Safari/537.36 Chrome/91.0.4472.164 "
           "NeteaseMusicDesktop/" +
           std::string(resolved_ver);
#endif
  }
  return "Mozilla/5.0";
}

void HttpClient::ensure_anonymous_session(const HttpConfig &cfg,
                                          std::string_view app_ver) {
  if (!cookie_jar_) {
    return;
  }
  if (const auto mu = cookie_jar_->cookie_value("MUSIC_U");
      mu.has_value() && !mu->empty()) {
    return;
  }
  if (const auto ma = cookie_jar_->cookie_value("MUSIC_A", "/");
      ma.has_value() && !ma->empty()) {
    return;
  }

  std::lock_guard<std::mutex> lock(anon_mutex_);
  if (const auto mu = cookie_jar_->cookie_value("MUSIC_U");
      mu.has_value() && !mu->empty()) {
    return;
  }
  if (const auto ma = cookie_jar_->cookie_value("MUSIC_A", "/");
      ma.has_value() && !ma->empty()) {
    return;
  }

  const auto now = std::chrono::steady_clock::now();
  if (now < anon_retry_after_) {
    return;
  }
  anon_retry_after_ = now + std::chrono::seconds(60);

  constexpr std::string_view kAnonUrl =
      "https://music.163.com/eapi/register/anonimous";
  constexpr std::string_view kAnonApiPath = "/api/register/anonimous";

  const std::string dev_id =
      resolve_header_field(cfg.device_id, *cookie_jar_, "deviceId", kAnonUrl,
                           local_device_info().device_id);
  nlohmann::json obj = nlohmann::json::object();
  obj["username"] = crypto::anonymous_username(dev_id);
  obj["e_r"] = false;
  obj["https"] = "true";
  obj["header"] = build_client_header_json(cfg, *cookie_jar_, kAnonUrl, {});

  auto enc_body = crypto::eapi_encrypt_request(kAnonApiPath, obj.dump());
  if (!enc_body) {
    return;
  }

  std::vector<std::pair<std::string, std::string>> headers;
  headers.emplace_back("Accept", "*/*");
  headers.emplace_back("User-Agent",
                       choose_user_agent(UserAgentType::Client, app_ver));
  if (!cfg.real_ip.empty()) {
    headers.emplace_back("X-Real-IP", cfg.real_ip);
    headers.emplace_back("X-Forwarded-For", cfg.real_ip);
  }
  headers.emplace_back("Content-Type", "application/x-www-form-urlencoded");
  headers.emplace_back("Origin", "orpheus://orpheus");
  headers.emplace_back(
      "MConfig-Info",
      "{\"IuRPVVmc3WWul9fT\":{\"version\":401408,\"appver\":\"" +
          std::string(app_ver) + "\"}}");
  headers.emplace_back("MG-Product-Name", "music");
  headers.emplace_back("Nm-GCore-Status", "1");

  auto resp = raw_request(HttpMethod::Post, kAnonUrl, *enc_body, headers, true);
  if (!resp || resp->status_code != 200) {
    return;
  }

  if (const auto any_ma = cookie_jar_->cookie_value("MUSIC_A");
      any_ma.has_value() && !any_ma->empty()) {
    if (const auto root_ma = cookie_jar_->cookie_value("MUSIC_A", "/");
        !root_ma.has_value() || root_ma->empty()) {
      cookie_jar_->set_cookie("MUSIC_A", *any_ma, "/", ".music.163.com", false);
    }
    anon_retry_after_ = {};
  }
}

void apply_http_config_to_curl(void *curl, const HttpConfig &cfg,
                               std::string_view url) {
  if (curl == nullptr) {
    return;
  }
  CURL *easy = static_cast<CURL *>(curl);
  curl_easy_setopt(easy, CURLOPT_SSL_VERIFYPEER, cfg.verify_tls ? 1L : 0L);
  curl_easy_setopt(easy, CURLOPT_SSL_VERIFYHOST, cfg.verify_tls ? 2L : 0L);

  GlobalProxyMode global_mode = GlobalProxyMode::None;
  std::string global_proxy;
  {
    std::lock_guard<std::mutex> lock(g_proxy_mutex);
    global_mode = g_proxy_mode;
    global_proxy = g_proxy_url;
  }

  if (cfg.disable_proxy || global_mode == GlobalProxyMode::Direct) {
    curl_easy_setopt(easy, CURLOPT_PROXY, "");
    curl_easy_setopt(easy, CURLOPT_NOPROXY, "*");
  } else if (!cfg.proxy_url.empty()) {
    const std::string clean_proxy = trim_ascii(cfg.proxy_url);
    curl_easy_setopt(easy, CURLOPT_PROXY, clean_proxy.c_str());
  } else if (global_mode == GlobalProxyMode::Custom && !global_proxy.empty()) {
    curl_easy_setopt(easy, CURLOPT_PROXY, global_proxy.c_str());
  } else {
    const bool is_https = url.empty() || url.starts_with("https://");
    const char *env_p =
        is_https ? std::getenv("https_proxy") : std::getenv("http_proxy");
    if (env_p == nullptr || *env_p == '\0') {
      env_p = is_https ? std::getenv("HTTPS_PROXY") : std::getenv("HTTP_PROXY");
    }
    if (env_p != nullptr && *env_p != '\0') {
      const std::string clean_proxy = trim_ascii(env_p);
      curl_easy_setopt(easy, CURLOPT_PROXY, clean_proxy.c_str());
    }
  }
}

Result<HttpResponse> HttpClient::raw_request(
    HttpMethod method, std::string_view url, std::string_view body,
    const std::vector<std::pair<std::string, std::string>> &headers,
    bool include_cookies, long connect_timeout_ms, long read_timeout_ms) {
  ensure_curl_global();
  const HttpConfig cfg = config();

  std::uint64_t pool_epoch = 0;
  CURL *easy = static_cast<CURL *>(acquire_curl_handle(pool_epoch));
  if (easy == nullptr) {
    return make_error(Errc::NetworkFailure, "curl_easy_init failed");
  }

  HttpResponse response{};
  std::string url_str(url);
  std::string body_str(body);

  const long eff_connect_ms =
      connect_timeout_ms > 0 ? connect_timeout_ms : cfg.connect_timeout_ms;
  const long eff_read_ms =
      read_timeout_ms > 0 ? read_timeout_ms : cfg.read_timeout_ms;

  curl_easy_setopt(easy, CURLOPT_URL, url_str.c_str());
  curl_easy_setopt(easy, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(easy, CURLOPT_CONNECTTIMEOUT_MS, eff_connect_ms);
  if (body_str.size() > kLargeUploadBodyThreshold) {
    const long low_speed_sec = std::max<long>(15L, (eff_read_ms + 999) / 1000);
    curl_easy_setopt(easy, CURLOPT_LOW_SPEED_LIMIT, 1024L);
    curl_easy_setopt(easy, CURLOPT_LOW_SPEED_TIME, low_speed_sec);
  } else {
    curl_easy_setopt(easy, CURLOPT_TIMEOUT_MS, eff_connect_ms + eff_read_ms);
  }
  curl_easy_setopt(easy, CURLOPT_FOLLOWLOCATION,
                   cfg.follow_redirects ? 1L : 0L);
  apply_system_ca(easy);
  curl_easy_setopt(easy, CURLOPT_ACCEPT_ENCODING, "gzip, deflate");
  apply_http_config_to_curl(easy, cfg, url_str);

  if (method == HttpMethod::Post) {
    curl_easy_setopt(easy, CURLOPT_POST, 1L);
    curl_easy_setopt(easy, CURLOPT_POSTFIELDS, body_str.data());
    curl_easy_setopt(easy, CURLOPT_POSTFIELDSIZE,
                     static_cast<long>(body_str.size()));
  } else if (method == HttpMethod::Put) {
    curl_easy_setopt(easy, CURLOPT_CUSTOMREQUEST, "PUT");
    curl_easy_setopt(easy, CURLOPT_POSTFIELDS, body_str.data());
    curl_easy_setopt(easy, CURLOPT_POSTFIELDSIZE,
                     static_cast<long>(body_str.size()));
  } else {
    curl_easy_setopt(easy, CURLOPT_HTTPGET, 1L);
  }

  struct curl_slist *header_list = nullptr;
  for (const auto &[k, v] : headers) {
    const std::string line = k + ": " + v;
    header_list = curl_slist_append(header_list, line.c_str());
  }
  if (include_cookies && cookie_jar_) {
    const std::string cookie_hdr = cookie_jar_->request_cookie_header(url);
    if (!cookie_hdr.empty()) {
      const std::string line = "Cookie: " + cookie_hdr;
      header_list = curl_slist_append(header_list, line.c_str());
    }
  }
  if (header_list != nullptr) {
    curl_easy_setopt(easy, CURLOPT_HTTPHEADER, header_list);
  }

  curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, curl_write_cb);
  curl_easy_setopt(easy, CURLOPT_WRITEDATA, &response.raw_bytes);
  curl_easy_setopt(easy, CURLOPT_HEADERFUNCTION, curl_header_cb);
  curl_easy_setopt(easy, CURLOPT_HEADERDATA, &response.headers);

  const CURLcode code = curl_easy_perform(easy);
  long http_status = 0;
  if (code == CURLE_OK) {
    curl_easy_getinfo(easy, CURLINFO_RESPONSE_CODE, &http_status);
  }

  if (header_list != nullptr) {
    curl_slist_free_all(header_list);
  }
  release_curl_handle(easy, pool_epoch, code == CURLE_OK);

  if (code != CURLE_OK) {
    return make_error(Errc::NetworkFailure, curl_easy_strerror(code), url_str);
  }

  response.status_code = static_cast<int>(http_status);

  if (include_cookies && cookie_jar_) {
    if (const auto it = response.headers.find("set-cookie");
        it != response.headers.end() && !it->second.empty()) {
      cookie_jar_->add_set_cookie_headers(it->second);
      if (cfg.auto_save_cookies) {
        (void)cookie_jar_->save_encrypted_file(cfg.cookie_file_path);
      }
    }
  }

  if (crypto::is_gzip_compressed(response.raw_bytes)) {
    auto inflated = crypto::gzip_decompress(response.raw_bytes);
    if (inflated) {
      response.raw_bytes = std::move(*inflated);
      response.decompressed = true;
    }
  }

  response.body.assign(
      reinterpret_cast<const char *>(response.raw_bytes.data()),
      response.raw_bytes.size());
  return response;
}

Result<HttpResponse> HttpClient::api_request(const ApiRequestOptions &options) {
  const HttpConfig cfg = config();
  const std::string app_ver =
      resolve_app_ver(cfg, cookie_jar_.get(), options.url);
  if (options.api_path != "/api/register/anonimous") {
    ensure_anonymous_session(cfg, app_ver);
  }
  if (!options.allow_degrade || (options.crypto != EncryptionMode::Xeapi &&
                                 options.crypto != EncryptionMode::Eapi)) {
    return execute_api_request(options, cfg, app_ver);
  }

  std::optional<Result<HttpResponse>> xe_attempt;
  std::string eapi_reason = "SingleDegrade";
  if (options.crypto == EncryptionMode::Xeapi) {
    if (is_xeapi_globally_degraded()) {
      eapi_reason = "GlobalDegrade";
    } else {
      auto xe_resp = execute_api_request(options, cfg, app_ver);
      const bool xe_ok = xe_resp && xe_resp->status_code == 200 &&
                         response_looks_like_json(*xe_resp);
      record_xeapi_outcome(xe_ok);
      if (xe_ok && !response_is_route_missing(*xe_resp)) {
        return xe_resp;
      }
      if (!can_resend(options, xe_resp)) {
        return xe_resp;
      }
      xe_attempt.emplace(std::move(xe_resp));
    }
  }

  const ApiRequestOptions eapi_opts =
      options.crypto == EncryptionMode::Xeapi
          ? build_degraded_eapi_options(options, eapi_reason)
          : options;
  auto ea_resp = execute_api_request(eapi_opts, cfg, app_ver);
  const bool ea_ok = ea_resp && ea_resp->status_code == 200 &&
                     response_looks_like_json(*ea_resp);
  if (ea_ok && !response_is_route_missing(*ea_resp)) {
    return ea_resp;
  }
  if (!can_resend(options, ea_resp)) {
    return ea_resp;
  }

  const ApiRequestOptions weapi_opts = build_degraded_weapi_options(options);
  auto we_resp = execute_api_request(weapi_opts, cfg, app_ver);
  const bool we_ok = we_resp && we_resp->status_code == 200 &&
                     response_looks_like_json(*we_resp);
  if (we_ok) {
    return we_resp;
  }
  if (ea_resp) {
    return ea_resp;
  }
  if (xe_attempt.has_value() && *xe_attempt) {
    return std::move(*xe_attempt);
  }
  if (we_resp) {
    return we_resp;
  }
  return ea_resp;
}

Result<HttpResponse>
HttpClient::execute_api_request(const ApiRequestOptions &options,
                                const HttpConfig &cfg,
                                const std::string &app_ver) {
  std::string body_data;
  std::vector<std::pair<std::string, std::string>> headers;

  headers.emplace_back("Accept", "*/*");
  headers.emplace_back("User-Agent", choose_user_agent(options.ua, app_ver));
  if (!cfg.real_ip.empty()) {
    headers.emplace_back("X-Real-IP", cfg.real_ip);
    headers.emplace_back("X-Forwarded-For", cfg.real_ip);
  }

  if (options.method == HttpMethod::Post) {
    headers.emplace_back("Content-Type", "application/x-www-form-urlencoded");
  }

  if (options.crypto == EncryptionMode::Weapi) {
    BMN_TRY_ASSIGN(const auto payload,
                   crypto::weapi_encrypt(options.json_data));
    body_data = payload.to_form_body();
    if (options.url.find("music.163.com") != std::string::npos) {
      headers.emplace_back("Referer", "https://music.163.com");
    }
  } else if (options.crypto == EncryptionMode::Eapi) {
    nlohmann::json obj = nlohmann::json::parse(
        options.json_data.empty() ? "{}" : options.json_data, nullptr, false);
    if (obj.is_discarded() || !obj.is_object()) {
      return make_error(Errc::InvalidArgument, "Invalid EAPI JSON payload");
    }

    std::string anti_cheat;
    if (options.need_anti_cheat_token) {
      anti_cheat = crypto::watchman_generate_token();
      headers.emplace_back("X-antiCheatToken", anti_cheat);
      obj["checkToken"] = anti_cheat;
    }

    obj["e_r"] = options.encrypted_response;
    obj["https"] = "true";
    obj["header"] =
        build_client_header_json(cfg, *cookie_jar_, options.url, anti_cheat);
    if (!options.os.empty()) {
      obj["header"]["os"] = options.os;
    }

    headers.emplace_back("Origin", "orpheus://orpheus");
    headers.emplace_back(
        "MConfig-Info",
        "{\"IuRPVVmc3WWul9fT\":{\"version\":401408,\"appver\":\"" + app_ver +
            "\"}}");
    headers.emplace_back("MG-Product-Name", "music");
    headers.emplace_back("Nm-GCore-Status", "1");

    const std::string api_path =
        options.api_path.empty() ? "/api" : options.api_path;
    BMN_TRY_ASSIGN(body_data,
                   crypto::eapi_encrypt_request(api_path, obj.dump()));
  } else if (options.crypto == EncryptionMode::Xeapi) {
    nlohmann::json obj = nlohmann::json::parse(
        options.json_data.empty() ? "{}" : options.json_data, nullptr, false);
    if (obj.is_discarded() || !obj.is_object()) {
      return make_error(Errc::InvalidArgument, "Invalid XEAPI JSON payload");
    }

    std::string anti_cheat;
    if (options.need_anti_cheat_token) {
      anti_cheat = crypto::watchman_generate_token();
      headers.emplace_back("X-antiCheatToken", anti_cheat);
      obj["checkToken"] = anti_cheat;
    }

    obj["e_r"] = options.encrypted_response ? "true" : "false";
    obj["header"] =
        build_client_header_json(cfg, *cookie_jar_, options.url, anti_cheat)
            .dump();

    const std::string form_body = json_object_to_form(obj);
    std::string query_string;
    if (const auto qpos = options.url.find('?'); qpos != std::string::npos) {
      query_string = options.url.substr(qpos + 1);
    }

    const auto pubkey = xeapi_public_key();
    const auto session = xeapi_session();
    BMN_TRY_ASSIGN(body_data,
                   crypto::xeapi_encrypt_request(form_body, query_string,
                                                 pubkey, session, "pc"));

    headers.emplace_back("Origin", "orpheus://orpheus");
    headers.emplace_back("X-Client-Enc-State", "ENCRYPTED");
    headers.emplace_back("x-aeapi", "true");
    headers.emplace_back("x-os", "pc");
    headers.emplace_back("x-appver", app_ver);
    headers.emplace_back(
        "MConfig-Info",
        "{\"IuRPVVmc3WWul9fT\":{\"version\":7340032,\"appver\":\"" + app_ver +
            "\"}}");
    headers.emplace_back("MG-Product-Name", "music");
    headers.emplace_back("Nm-GCore-Status", "1");
  } else {
    body_data = options.json_data;
  }

  for (const auto &kv : options.extra_headers) {
    headers.push_back(kv);
  }

  bool jar_cookies = true;
  if (!options.os.empty() && cookie_jar_) {
    std::string cookie;
    bool replaced = false;
    bool appver_replaced = false;
    const std::string stored = cookie_jar_->request_cookie_header(options.url);
    std::size_t start = 0;
    while (start <= stored.size()) {
      std::size_t end = stored.find("; ", start);
      std::string part = stored.substr(
          start, end == std::string::npos ? std::string::npos : end - start);
      if (part.starts_with("os=")) {
        part = "os=" + options.os;
        replaced = true;
      } else if (part.starts_with("appver=") && !app_ver.empty()) {
        part = "appver=" + app_ver;
        appver_replaced = true;
      }
      if (!part.empty()) {
        cookie += cookie.empty() ? part : "; " + part;
      }
      if (end == std::string::npos) {
        break;
      }
      start = end + 2;
    }
    if (!replaced) {
      cookie += cookie.empty() ? "os=" + options.os : "; os=" + options.os;
    }
    if (!appver_replaced && !app_ver.empty()) {
      cookie += cookie.empty() ? "appver=" + app_ver : "; appver=" + app_ver;
    }
    headers.emplace_back("Cookie", cookie);
    jar_cookies = false;
  }

  BMN_TRY_ASSIGN(auto resp,
                 raw_request(options.method, options.url, body_data, headers,
                             jar_cookies, options.connect_timeout_ms,
                             options.read_timeout_ms));

  if (options.crypto == EncryptionMode::Xeapi) {
    const auto ssid_it = resp.headers.find("x-encr-ssid");
    const auto sskey_it = resp.headers.find("x-encr-sskey");
    if (ssid_it != resp.headers.end() && !ssid_it->second.empty() &&
        sskey_it != resp.headers.end() && !sskey_it->second.empty()) {
      crypto::XeapiSession next_sess{};
      next_sess.session_id = ssid_it->second.back();
      const std::string &raw_key = sskey_it->second.back();
      if (raw_key.size() == 16 || raw_key.size() == 24 ||
          raw_key.size() == 32) {
        next_sess.session_key = raw_key;
      } else {
        auto decoded = crypto::base64_decode(raw_key);
        if (decoded && (decoded->size() == 16 || decoded->size() == 24 ||
                        decoded->size() == 32)) {
          next_sess.session_key.assign(
              reinterpret_cast<const char *>(decoded->data()), decoded->size());
        }
      }
      const std::size_t klen = next_sess.session_key.size();
      if (!next_sess.session_id.empty() &&
          (klen == 16 || klen == 24 || klen == 32)) {
        set_xeapi_session(std::move(next_sess));
      }
    }
  }

  if ((options.crypto == EncryptionMode::Eapi ||
       options.crypto == EncryptionMode::Xeapi) &&
      !resp.raw_bytes.empty()) {
    if (!bytes_are_json_container(resp.raw_bytes) &&
        (resp.raw_bytes.size() % 16 == 0)) {
      auto dec = crypto::eapi_decrypt_response(resp.raw_bytes);
      if (dec) {
        resp.decrypted = true;
        resp.decompressed = resp.decompressed || dec->compressed;
        resp.raw_bytes = std::move(dec->body);
        resp.body.assign(reinterpret_cast<const char *>(resp.raw_bytes.data()),
                         resp.raw_bytes.size());
      }
    }
  }

  return resp;
}

void set_global_proxy_override(GlobalProxyMode mode, std::string proxy_url) {
  {
    std::lock_guard<std::mutex> lock(g_proxy_mutex);
    g_proxy_mode = mode;
    if (mode == GlobalProxyMode::Custom) {
      g_proxy_url = trim_ascii(proxy_url);
    } else {
      g_proxy_url.clear();
    }
  }
  g_proxy_epoch.fetch_add(1, std::memory_order_release);
}

void apply_global_proxy_to_curl(void *curl) {
  if (curl == nullptr) {
    return;
  }
  GlobalProxyMode mode = GlobalProxyMode::None;
  std::string url;
  {
    std::lock_guard<std::mutex> lock(g_proxy_mutex);
    mode = g_proxy_mode;
    url = g_proxy_url;
  }
  CURL *easy = static_cast<CURL *>(curl);
  if (mode == GlobalProxyMode::Direct) {
    curl_easy_setopt(easy, CURLOPT_PROXY, "");
    curl_easy_setopt(easy, CURLOPT_NOPROXY, "*");
  } else if (mode == GlobalProxyMode::Custom && !url.empty()) {
    curl_easy_setopt(easy, CURLOPT_PROXY, url.c_str());
  }
}

}
