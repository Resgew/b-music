#pragma once

#include <core/base/error.hpp>
#include <core/base/types.hpp>
#include <core/cookie/cookie.hpp>
#include <core/crypto/crypto.hpp>
#include <core/network/device_info.hpp>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace b_music_base_ncm {

enum class HttpMethod : std::uint8_t {
  Get = 0,
  Post = 1,
  Put = 2,
};

enum class GlobalProxyMode : std::uint8_t {
  None = 0,
  Direct = 1,
  Custom = 2,
};

void set_global_proxy_override(GlobalProxyMode mode,
                               std::string proxy_url = {});
void apply_global_proxy_to_curl(void *curl);

struct HttpConfig {
  long connect_timeout_ms = 6000;
  long read_timeout_ms = 10000;
  bool follow_redirects = true;
  bool verify_tls = true;
  std::string proxy_url;
  bool disable_proxy = false;
  std::string app_ver{kDefaultAppVer};
  std::string app_ver_full{kDefaultAppVerFull};
  std::string device_id;
  std::string os_ver;
  std::string client_sign;
  std::string real_ip;
  bool auto_save_cookies = false;
  std::filesystem::path cookie_file_path;
};

void apply_http_config_to_curl(void *curl, const HttpConfig &cfg,
                               std::string_view url = {});

struct HttpResponse {
  int status_code = 0;
  std::string body;
  std::vector<std::uint8_t> raw_bytes;
  std::map<std::string, std::vector<std::string>> headers;
  bool decrypted = false;
  bool decompressed = false;
};

struct ApiRequestOptions {
  HttpMethod method = HttpMethod::Post;
  std::string url;
  std::string api_path;
  std::string json_data = "{}";
  EncryptionMode crypto = EncryptionMode::Eapi;
  UserAgentType ua = UserAgentType::Client;
  bool need_anti_cheat_token = false;
  bool encrypted_response = false;
  bool allow_degrade = true;
  long connect_timeout_ms = 0;
  long read_timeout_ms = 0;
  std::vector<std::pair<std::string, std::string>> extra_headers;
  std::string os;
};

class HttpClient {
public:
  explicit HttpClient(HttpConfig config = {},
                      std::shared_ptr<CookieJar> cookie_jar = nullptr);
  ~HttpClient();

  HttpClient(const HttpClient &) = delete;
  HttpClient &operator=(const HttpClient &) = delete;

  [[nodiscard]] CookieJar &cookie_jar() noexcept { return *cookie_jar_; }
  [[nodiscard]] const CookieJar &cookie_jar() const noexcept {
    return *cookie_jar_;
  }
  [[nodiscard]] std::shared_ptr<CookieJar> cookie_jar_ptr() const noexcept {
    return cookie_jar_;
  }

  [[nodiscard]] HttpConfig config() const;
  void set_config(HttpConfig config);

  void set_xeapi_public_key(crypto::XeapiPublicKey pubkey);
  [[nodiscard]] crypto::XeapiPublicKey xeapi_public_key() const;
  Result<crypto::XeapiPublicKey>
  load_local_xeapi_public_key(const std::filesystem::path &pubkey_path = {});

  [[nodiscard]] crypto::XeapiSession xeapi_session() const;
  void set_xeapi_session(crypto::XeapiSession session);
  void clear_xeapi_session();

  Result<HttpResponse> raw_request(
      HttpMethod method, std::string_view url, std::string_view body = {},
      const std::vector<std::pair<std::string, std::string>> &headers = {},
      bool include_cookies = false, long connect_timeout_ms = 0,
      long read_timeout_ms = 0);

  Result<HttpResponse> api_request(const ApiRequestOptions &options);

  [[nodiscard]] static std::string
  choose_user_agent(UserAgentType ua,
                    std::string_view app_ver = kDefaultAppVerFull);

private:
  void ensure_anonymous_session(const HttpConfig &cfg,
                                std::string_view app_ver);
  Result<HttpResponse> execute_api_request(const ApiRequestOptions &options,
                                           const HttpConfig &cfg,
                                           const std::string &app_ver);
  bool is_xeapi_globally_degraded();
  void record_xeapi_outcome(bool success);
  std::uint64_t current_pool_epoch() const noexcept;
  void *acquire_curl_handle(std::uint64_t &out_epoch);
  void release_curl_handle(void *handle, std::uint64_t epoch, bool reusable);

  mutable std::mutex mutex_;
  HttpConfig config_;
  std::atomic<std::uint64_t> config_epoch_{1};
  std::mutex curl_pool_mutex_;
  std::vector<void *> curl_pool_;
  std::uint64_t curl_pool_epoch_ = 0;
  std::shared_ptr<CookieJar> cookie_jar_;
  crypto::XeapiPublicKey xeapi_pubkey_;
  crypto::XeapiSession xeapi_session_;
  std::chrono::steady_clock::time_point xeapi_session_updated_at_{};
  std::mutex anon_mutex_;
  std::chrono::steady_clock::time_point anon_retry_after_{};
  std::mutex degrade_mutex_;
  int xeapi_failures_ = 0;
  std::chrono::steady_clock::time_point xeapi_window_start_{};
  std::chrono::steady_clock::time_point xeapi_degrade_until_{};
};

}
