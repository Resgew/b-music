#pragma once

#include <core/base/error.hpp>
#include <core/base/types.hpp>
#include <core/cookie/cookie.hpp>
#include <core/crypto/crypto.hpp>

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
  long connect_timeout_ms = 20000;
  long read_timeout_ms = 20000;
  bool follow_redirects = true;
  bool verify_tls = true;
  std::string proxy_url;
  bool disable_proxy = false;
  std::string app_ver = "2.10.11";
  std::string app_ver_full = "3.1.44.205670";
  std::string device_id =
      "85AB8BCFA09AAC6B2AB29B93E50D6106B4F62F1D00E04C8E4D0B";
  std::string os_ver = "Microsoft-Windows-10-Home-China-build-22621-64bit";
  std::string client_sign =
      "A0:29:42:EA:F5:F6@@@303030305F303030305F303030305F303030315F363437395F41"
      "3741305F464132305F304430462@@@@@@916b3d6e-c58d-47f7-a316-8f753e2a075a312"
      "44077e6f6945327b380d9d975dbb7";
  std::string real_ip;
  bool auto_save_cookies = false;
  std::filesystem::path cookie_file_path;
};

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
      bool include_cookies = false);

  Result<HttpResponse> api_request(const ApiRequestOptions &options);

  [[nodiscard]] static std::string choose_user_agent(UserAgentType ua,
                                                     std::string_view app_ver);

private:
  mutable std::mutex mutex_;
  HttpConfig config_;
  std::shared_ptr<CookieJar> cookie_jar_;
  crypto::XeapiPublicKey xeapi_pubkey_;
  crypto::XeapiSession xeapi_session_;
};

}
