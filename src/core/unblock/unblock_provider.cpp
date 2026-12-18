#include <core/crypto/crypto.hpp>
#include <core/unblock/unblock.hpp>

#include <nlohmann/json.hpp>

#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>

namespace b_music_base_ncm::unblock {

namespace {

std::string json_get_str(const nlohmann::json &j, const char *key) {
  if (!j.is_object() || !j.contains(key)) {
    return {};
  }
  const auto &v = j[key];
  if (v.is_string()) {
    return v.get<std::string>();
  }
  if (v.is_number_integer()) {
    return std::to_string(v.get<std::int64_t>());
  }
  return {};
}

std::int64_t json_get_i64(const nlohmann::json &j, const char *key,
                          std::int64_t fallback = -1) {
  if (!j.is_object() || !j.contains(key)) {
    return fallback;
  }
  const auto &v = j[key];
  if (v.is_number_integer()) {
    return v.get<std::int64_t>();
  }
  if (v.is_string()) {
    const auto s = v.get<std::string>();
    char *end_ptr = nullptr;
    const long long parsed = std::strtoll(s.c_str(), &end_ptr, 10);
    if (end_ptr != s.c_str()) {
      return static_cast<std::int64_t>(parsed);
    }
  }
  return fallback;
}

nlohmann::json parse_relaxed_json(std::string_view raw) {
  auto doc = nlohmann::json::parse(raw.begin(), raw.end(), nullptr, false);
  if (!doc.is_discarded()) {
    return doc;
  }
  std::string normalized;
  normalized.reserve(raw.size() + 32);
  bool in_single = false;
  bool in_double = false;
  for (std::size_t i = 0; i < raw.size(); ++i) {
    const char c = raw[i];
    if (in_single) {
      if (c == '\\' && i + 1 < raw.size()) {
        const char next = raw[i + 1];
        if (next == '\'') {
          normalized.push_back('\'');
        } else {
          normalized.push_back('\\');
          normalized.push_back(next);
        }
        ++i;
      } else if (c == '\'') {
        normalized.push_back('"');
        in_single = false;
      } else if (c == '"') {
        normalized.push_back('\\');
        normalized.push_back('"');
      } else {
        normalized.push_back(c);
      }
    } else if (in_double) {
      normalized.push_back(c);
      if (c == '\\' && i + 1 < raw.size()) {
        normalized.push_back(raw[++i]);
      } else if (c == '"') {
        in_double = false;
      }
    } else {
      if (c == '\'') {
        normalized.push_back('"');
        in_single = true;
      } else if (c == '"') {
        normalized.push_back('"');
        in_double = true;
      } else {
        normalized.push_back(c);
      }
    }
  }
  return nlohmann::json::parse(normalized, nullptr, false);
}

bool is_valid_kuwo_audio_url(std::string_view u) noexcept {
  return u.starts_with("http") &&
         u.find("other-er.kuwo.cn") == std::string_view::npos;
}

std::string extract_url_token(std::string_view text) {
  const auto pos = text.find("url=");
  if (pos == std::string_view::npos) {
    return {};
  }
  std::size_t start = pos + 4;
  std::size_t end = start;
  while (end < text.size() &&
         std::isspace(static_cast<unsigned char>(text[end])) == 0) {
    ++end;
  }
  return std::string(text.substr(start, end - start));
}

}

std::string kuwo_build_track_url(std::string_view rid,
                                 std::string_view format) {
  const std::string query =
      "corp=kuwo&source=kwplayer_ar_5.1.0.0_B_jiakong_vh.apk&p2p=1&type="
      "convert_url2&sig=0&format=" +
      std::string(format) + "&rid=" + std::string(rid);
  const std::span<const std::uint8_t> query_bytes(
      reinterpret_cast<const std::uint8_t *>(query.data()), query.size());
  const auto encrypted =
      crypto::kuwo_des_encrypt_ksing(query_bytes, crypto::kuwo_secret_key());
  return "http://mobi.kuwo.cn/mobi.s?f=kuwo&q=" +
         crypto::base64_encode(encrypted);
}

Result<std::string> kuwo_search(HttpClient &http, const MusicDetail &song) {
  if (song.name.empty()) {
    return make_error(Errc::InvalidArgument, "Song name is empty");
  }
  std::string keyword = song.name;
  if (!song.singers.empty() && !song.singers.front().empty()) {
    keyword += " " + song.singers.front();
  }
  const std::string encoded_kw = crypto::url_encode(keyword);
  const std::string url =
      "http://search.kuwo.cn/r.s?client=kt&all=" + encoded_kw +
      "&pn=0&rn=10&uid=794762570&ver=kwplayer_ar_9.2.2.1&vipver=1&"
      "show_copyright_off=1&newver=1&ft=music&cluster=0&strategy=2012&"
      "encoding=utf8&rformat=json&vermerge=1&mobi=1&issubtitle=1";

  const std::vector<std::pair<std::string, std::string>> headers = {
      {"User-Agent", "okhttp/3.10.0"}};
  BMN_TRY_ASSIGN(const auto resp,
                 http.raw_request(HttpMethod::Get, url, {}, headers, false));
  const auto root = parse_relaxed_json(resp.body);
  if (root.is_discarded() || !root.is_object()) {
    return make_error(Errc::JsonParseError, "Failed to parse Kuwo search JSON");
  }

  const nlohmann::json *abslist = nullptr;
  if (root.contains("abslist") && root["abslist"].is_array()) {
    abslist = &root["abslist"];
  } else if (root.contains("content") && root["content"].is_array()) {
    for (const auto &section : root["content"]) {
      if (section.is_object() && section.contains("musicpage") &&
          section["musicpage"].is_object() &&
          section["musicpage"].contains("abslist") &&
          section["musicpage"]["abslist"].is_array()) {
        abslist = &section["musicpage"]["abslist"];
        break;
      }
    }
  }

  if (abslist == nullptr || abslist->empty()) {
    return make_error(Errc::NotFound, "No Kuwo candidates found");
  }

  std::vector<KuwoCandidate> candidates;
  for (const auto &item : *abslist) {
    if (!item.is_object()) {
      continue;
    }
    KuwoCandidate cand{};
    cand.name = json_get_str(item, "SONGNAME");
    cand.rid = json_get_str(item, "MUSICRID");
    const std::string_view prefix = "MUSIC_";
    if (cand.rid.starts_with(prefix)) {
      cand.rid.erase(0, prefix.size());
    }
    const std::int64_t raw_dur = json_get_i64(item, "DURATION", -1);
    if (raw_dur > 0) {
      cand.duration_ms = (raw_dur < 10000) ? (raw_dur * 1000) : raw_dur;
    }
    if (!cand.rid.empty()) {
      candidates.push_back(std::move(cand));
    }
  }

  if (candidates.empty()) {
    return make_error(Errc::NotFound, "No valid Kuwo RID in search results");
  }

  const std::int64_t target_ms = (song.duration > 0 && song.duration < 10000)
                                     ? (song.duration * 1000)
                                     : song.duration;
  const std::size_t check_limit = candidates.size() < 5 ? candidates.size() : 5;
  if (target_ms > 0) {
    for (std::size_t i = 0; i < check_limit; ++i) {
      if (candidates[i].duration_ms > 0 &&
          std::llabs(candidates[i].duration_ms - target_ms) < 5000) {
        return candidates[i].rid;
      }
    }
  }
  return candidates.front().rid;
}

Result<std::string> kuwo_track(HttpClient &http, std::string_view rid) {
  if (rid.empty()) {
    return make_error(Errc::InvalidArgument, "Kuwo RID is empty");
  }
  const std::vector<std::pair<std::string, std::string>> headers = {
      {"User-Agent", "okhttp/3.10.0"}};

  const std::string url = kuwo_build_track_url(rid, "mp3");
  auto resp = http.raw_request(HttpMethod::Get, url, {}, headers, false);
  if (resp && resp->status_code == 200) {
    const std::string direct = extract_url_token(resp->body);
    if (is_valid_kuwo_audio_url(direct)) {
      return direct;
    }
  }

  const std::string v3_url =
      "https://antiserver.kuwo.cn/anti.s?type=convert_url3&br=320kmp3&rid=" +
      std::string(rid);
  if (auto v3_resp =
          http.raw_request(HttpMethod::Get, v3_url, {}, headers, false);
      v3_resp && v3_resp->status_code == 200) {
    const auto v3_doc = nlohmann::json::parse(v3_resp->body, nullptr, false);
    if (!v3_doc.is_discarded() && v3_doc.is_object()) {
      const std::string resolved = json_get_str(v3_doc, "url");
      if (is_valid_kuwo_audio_url(resolved)) {
        return resolved;
      }
    }
  }

  const std::string fallback_url =
      "http://antiserver.kuwo.cn/anti.s?type=convert_url&format=mp3&response="
      "url&rid=MUSIC_" +
      std::string(rid);
  BMN_TRY_ASSIGN(
      const auto fb_resp,
      http.raw_request(HttpMethod::Get, fallback_url, {}, headers, false));
  std::string trimmed = fb_resp.body;
  while (!trimmed.empty() &&
         std::isspace(static_cast<unsigned char>(trimmed.back())) != 0) {
    trimmed.pop_back();
  }
  if (is_valid_kuwo_audio_url(trimmed)) {
    return trimmed;
  }
  return make_error(Errc::NotFound, "Failed to resolve Kuwo track URL");
}

Result<PlayUrlInfo> kuwo_match(HttpClient &http, const MusicDetail &song) {
  BMN_TRY_ASSIGN(const auto rid, kuwo_search(http, song));
  BMN_TRY_ASSIGN(auto url, kuwo_track(http, rid));
  PlayUrlInfo info{};
  info.id = song.song_id;
  info.url = std::move(url);
  info.code = 200;
  info.type = "mp3";
  info.encode_type = "mp3";
  info.level = "standard";
  info.source = "kuwo";
  return info;
}

Result<PlayUrlInfo> toubiec_play_url(HttpClient &http, std::int64_t song_id,
                                     std::string_view level) {
  nlohmann::json body;
  body["url"] = "https://music.163.com/song?id=" + std::to_string(song_id);
  body["level"] = std::string(level);
  body["type"] = "song";

  const std::vector<std::pair<std::string, std::string>> headers = {
      {"Content-Type", "application/json"}};
  BMN_TRY_ASSIGN(const auto resp,
                 http.raw_request(HttpMethod::Post,
                                  "https://api.toubiec.cn/api/music_v1.php",
                                  body.dump(), headers, false));
  const auto doc = nlohmann::json::parse(resp.body, nullptr, false);
  if (doc.is_discarded() || !doc.is_object()) {
    return make_error(Errc::JsonParseError, "Invalid Toubiec JSON response");
  }
  std::string play_url = json_get_str(doc, "url");
  if (play_url.empty() && doc.contains("data") && doc["data"].is_object()) {
    play_url = json_get_str(doc["data"], "url");
  }
  if (play_url.empty()) {
    return make_error(Errc::NotFound, "Empty URL from Toubiec");
  }
  PlayUrlInfo info{};
  info.id = song_id;
  info.url = std::move(play_url);
  info.code = 200;
  info.level = std::string(level);
  info.source = "toubiec";
  return info;
}

Result<PlayUrlInfo> unblock_play_url(HttpClient &http, const MusicDetail &song,
                                     std::string_view level,
                                     std::span<const UnblockSource> sources) {
  constexpr std::array<UnblockSource, 3> kDefaultOrder = {
      UnblockSource::Kuwo, UnblockSource::GdStudio, UnblockSource::Toubiec};
  const std::span<const UnblockSource> order =
      sources.empty() ? std::span<const UnblockSource>(kDefaultOrder) : sources;

  Error last_err = make_error(Errc::NotFound, "All unblock providers failed");
  for (UnblockSource src : order) {
    Result<PlayUrlInfo> attempt = last_err;
    switch (src) {
    case UnblockSource::Kuwo:
      attempt = kuwo_match(http, song);
      break;
    case UnblockSource::GdStudio:
      attempt = gdstudio_play_url(
          http, song.song_id,
          level == "lossless" || level == "hires" ? 999 : 320);
      break;
    case UnblockSource::Toubiec:
      attempt = toubiec_play_url(http, song.song_id, level);
      break;
    }
    if (attempt && !attempt->url.empty()) {
      return attempt;
    }
    if (!attempt) {
      last_err = attempt.error();
    }
  }
  return last_err;
}

}
