#include <core/client/json_helpers.hpp>
#include <core/crypto/crypto.hpp>
#include <core/unblock/unblock.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <mutex>

namespace b_music_base_ncm::unblock {

namespace {

using Clock = std::chrono::steady_clock;
using detail::j_double;
using detail::j_int;
using detail::j_str;

constexpr std::array<std::string_view, 3> kSites = {
    "https://music.gdstudio.org", "https://music.gdstudio.xyz",
    "https://music-api.gdstudio.xyz"};
constexpr auto kUserAgent = "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) "
                            "AppleWebKit/605.1.15 (KHTML, like Gecko) "
                            "Version/17.0 Safari/605.1.15";

std::vector<std::pair<std::string, std::string>>
headers(std::string_view site) {
  return {{"User-Agent", kUserAgent}, {"Referer", std::string(site) + "/"}};
}

struct TimeOffset {
  std::int64_t seconds = 0;
  Clock::time_point expires{};
};

std::int64_t unix_time() {
  return std::chrono::duration_cast<std::chrono::seconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

std::int64_t node_time(HttpClient &http, std::size_t index) {
  static std::mutex mutex;
  static std::array<TimeOffset, kSites.size()> offsets{};
  {
    std::lock_guard lock(mutex);
    if (Clock::now() < offsets[index].expires) {
      return unix_time() + offsets[index].seconds;
    }
  }

  const auto site = kSites[index];
  const auto resp = http.raw_request(
      HttpMethod::Get, std::string(site) + "/time", {}, headers(site));
  if (resp && resp->status_code == 200) {
    const std::string_view body = resp->body;
    const auto first = body.find_first_not_of(" \r\n\t");
    if (first != std::string_view::npos) {
      const auto last = body.find_last_not_of(" \r\n\t") + 1;
      std::int64_t time = 0;
      const auto end = body.data() + last;
      const auto parsed = std::from_chars(body.data() + first, end, time);
      if (parsed.ec == std::errc{} && parsed.ptr == end && time > 0) {
        std::lock_guard lock(mutex);
        offsets[index] = {time - unix_time(),
                          Clock::now() + std::chrono::minutes(5)};
        return time;
      }
    }
  }
  return unix_time();
}

Result<PlayUrlInfo> resolve_node(HttpClient &http, std::size_t index,
                                 std::int64_t song_id, int br) {
  const std::string site(kSites[index]);
  const auto base =
      site + "/api.php?types=url&source=netease&id=" + std::to_string(song_id) +
      "&br=";
  const auto signature =
      index < 2
          ? "&s=" + crypto::gdstudio_signature(song_id, node_time(http, index))
          : std::string{};
  const auto request_headers = headers(site);
  constexpr std::array<int, 3> kLosslessRates = {999, 740, 320};
  const auto rates = br == 999 ? std::span<const int>(kLosslessRates)
                               : std::span<const int>(&br, 1);

  for (int rate : rates) {
    BMN_TRY_ASSIGN(const auto response,
                   http.raw_request(HttpMethod::Get,
                                    base + std::to_string(rate) + signature, {},
                                    request_headers));
    if (response.status_code != 200) {
      return make_error(Errc::HttpStatusError, "GD Studio request failed");
    }
    const auto doc = nlohmann::json::parse(response.body, nullptr, false);
    if (!doc.is_object()) {
      return make_error(Errc::JsonParseError, "Invalid GD Studio response");
    }
    auto url = j_str(doc, "url");
    if (url.starts_with("//")) {
      url = "https:" + url;
    } else if (url.starts_with("http://")) {
      url.replace(0, 4, "https");
    }
    if (!url.starts_with("https://") || url.size() <= 8) {
      continue;
    }

    const auto actual_rate = j_int(doc, "br", rate);
    const auto bytes = j_double(doc, "size", 0.0);
    PlayUrlInfo info{};
    info.id = song_id;
    info.url = std::move(url);
    info.br = static_cast<std::int64_t>(actual_rate) * 1000;
    if (bytes > 0.0 && bytes < 1.0e12) {
      info.size = std::llround(bytes);
    }
    info.code = 200;
    info.level = actual_rate >= 999   ? "hires"
                 : actual_rate >= 740 ? "lossless"
                 : actual_rate >= 320 ? "exhigh"
                                      : "standard";
    info.type = actual_rate >= 740 ? "flac" : "mp3";
    info.encode_type = info.type;
    info.source = "gdstudio";
    return info;
  }
  return make_error(Errc::NotFound, "No GD Studio audio URL");
}

}

Result<PlayUrlInfo> gdstudio_play_url(HttpClient &http, std::int64_t song_id,
                                      int br, GdStudioNode node) {
  if (song_id <= 0) {
    return make_error(Errc::InvalidArgument, "Invalid song ID");
  }
  auto config = http.config();
  config.connect_timeout_ms = 4000;
  config.read_timeout_ms = 8000;
  config.auto_save_cookies = false;
  HttpClient resolver(std::move(config));
  std::array<std::size_t, kSites.size()> order = {0, 1, 2};
  if (node != GdStudioNode::Auto) {
    const auto index = static_cast<std::size_t>(node) - 1;
    if (index >= kSites.size()) {
      return make_error(Errc::InvalidArgument, "Invalid GD Studio node");
    }
    std::rotate(order.begin(), order.begin() + index,
                order.begin() + index + 1);
  }

  auto last_error = make_error(Errc::NotFound, "No GD Studio audio URL");
  for (std::size_t index : order) {
    auto result = resolve_node(resolver, index, song_id, br);
    if (result) {
      return result;
    }
    last_error = result.error();
  }
  return last_error;
}

}
