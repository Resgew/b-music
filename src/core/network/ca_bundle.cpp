#include <core/network/ca_bundle.hpp>

#include <curl/curl.h>

#include <array>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>

namespace b_music_base_ncm {

namespace {

std::string find_ca() {
#if defined(_WIN32) || defined(__APPLE__)
  return {};
#else
  for (const char *name : {"CURL_CA_BUNDLE", "SSL_CERT_FILE"}) {
    const char *env = std::getenv(name);
    if (env != nullptr && *env != '\0') {
      return env;
    }
  }
  constexpr std::array<const char *, 6> kCaFiles = {
      "/etc/ssl/certs/ca-certificates.crt",
      "/etc/pki/tls/certs/ca-bundle.crt",
      "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem",
      "/etc/ssl/ca-bundle.pem",
      "/etc/pki/tls/cacert.pem",
      "/etc/ssl/cert.pem",
  };
  for (const char *path : kCaFiles) {
    std::error_code ec;
    if (std::filesystem::is_regular_file(path, ec)) {
      return path;
    }
  }
  return {};
#endif
}

}

void apply_system_ca(void *curl) {
  static const std::string path = find_ca();
  if (curl != nullptr && !path.empty()) {
    curl_easy_setopt(static_cast<CURL *>(curl), CURLOPT_CAINFO, path.c_str());
  }
}

}
