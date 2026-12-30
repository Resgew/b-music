#pragma once

#include <core/base/error.hpp>
#include <core/base/types.hpp>
#include <core/network/http.hpp>

#include <nlohmann/json.hpp>

#include <cstdlib>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace b_music_base_ncm::detail {

inline std::string j_str(const nlohmann::json &obj, const char *key,
                         std::string_view fallback = {}) {
  if (!obj.is_object() || !obj.contains(key)) {
    return std::string(fallback);
  }
  const auto &v = obj[key];
  if (v.is_string()) {
    return v.get<std::string>();
  }
  if (v.is_number_integer()) {
    return std::to_string(v.get<std::int64_t>());
  }
  if (v.is_boolean()) {
    return v.get<bool>() ? "true" : "false";
  }
  return std::string(fallback);
}

inline int j_int(const nlohmann::json &obj, const char *key, int fallback = 0) {
  if (!obj.is_object() || !obj.contains(key)) {
    return fallback;
  }
  const auto &v = obj[key];
  if (v.is_number_integer()) {
    return v.get<int>();
  }
  if (v.is_number_float()) {
    return static_cast<int>(v.get<double>());
  }
  if (v.is_string()) {
    const auto s = v.get<std::string>();
    char *end_ptr = nullptr;
    const long val = std::strtol(s.c_str(), &end_ptr, 10);
    if (end_ptr != s.c_str()) {
      return static_cast<int>(val);
    }
  }
  return fallback;
}

inline std::int64_t j_i64(const nlohmann::json &obj, const char *key,
                          std::int64_t fallback = 0) {
  if (!obj.is_object() || !obj.contains(key)) {
    return fallback;
  }
  const auto &v = obj[key];
  if (v.is_number_integer()) {
    return v.get<std::int64_t>();
  }
  if (v.is_number_float()) {
    return static_cast<std::int64_t>(v.get<double>());
  }
  if (v.is_string()) {
    const auto s = v.get<std::string>();
    char *end_ptr = nullptr;
    const long long val = std::strtoll(s.c_str(), &end_ptr, 10);
    if (end_ptr != s.c_str()) {
      return static_cast<std::int64_t>(val);
    }
  }
  return fallback;
}

inline double j_double(const nlohmann::json &obj, const char *key,
                       double fallback = 0.0) {
  if (!obj.is_object() || !obj.contains(key)) {
    return fallback;
  }
  const auto &v = obj[key];
  if (v.is_number()) {
    return v.get<double>();
  }
  return fallback;
}

inline bool j_bool(const nlohmann::json &obj, const char *key,
                   bool fallback = false) {
  if (!obj.is_object() || !obj.contains(key)) {
    return fallback;
  }
  const auto &v = obj[key];
  if (v.is_boolean()) {
    return v.get<bool>();
  }
  if (v.is_number_integer()) {
    return v.get<int>() != 0;
  }
  if (v.is_string()) {
    const auto s = v.get<std::string>();
    return s == "true" || s == "1";
  }
  return fallback;
}

inline std::vector<std::string> j_str_array(const nlohmann::json &obj,
                                            const char *key) {
  std::vector<std::string> out;
  if (!obj.is_object() || !obj.contains(key) || !obj[key].is_array()) {
    return out;
  }
  for (const auto &el : obj[key]) {
    if (el.is_string()) {
      out.push_back(el.get<std::string>());
    }
  }
  return out;
}

inline Result<nlohmann::json> parse_response_json(const HttpResponse &resp,
                                                  std::string_view context) {
  if (resp.body.empty()) {
    return make_error(Errc::JsonParseError, "Empty HTTP response body",
                      std::string(context), resp.status_code);
  }
  auto doc = nlohmann::json::parse(resp.body, nullptr, false);
  if (doc.is_discarded() || !doc.is_object()) {
    return make_error(Errc::JsonParseError, "Failed to parse JSON response",
                      std::string(context), resp.status_code);
  }
  return doc;
}

inline double j_number(const nlohmann::json &obj, const char *key) {
  if (!obj.is_object() || !obj.contains(key) || !obj[key].is_number()) {
    return std::numeric_limits<double>::quiet_NaN();
  }
  return obj[key].get<double>();
}

inline std::optional<std::string> j_opt_str(const nlohmann::json &obj,
                                            const char *key) {
  if (!obj.is_object() || !obj.contains(key) || !obj[key].is_string()) {
    return std::nullopt;
  }
  return obj[key].get<std::string>();
}

inline std::vector<double> j_number_array(const nlohmann::json &obj,
                                          const char *key) {
  std::vector<double> out;
  if (!obj.is_object() || !obj.contains(key) || !obj[key].is_array()) {
    return out;
  }
  for (const auto &el : obj[key]) {
    out.push_back(el.is_number() ? el.get<double>()
                                 : std::numeric_limits<double>::quiet_NaN());
  }
  return out;
}

inline std::optional<FeatureSpan> j_feature_span(const nlohmann::json &obj,
                                                 const char *key) {
  if (!obj.is_object() || !obj.contains(key) || !obj[key].is_object()) {
    return std::nullopt;
  }
  FeatureSpan span{};
  span.start = j_number(obj[key], "s");
  span.end = j_number(obj[key], "e");
  return span;
}

inline SongFeature parse_song_feature(const nlohmann::json &item) {
  SongFeature f{};
  if (!item.is_object()) {
    return f;
  }
  f.song_id = j_i64(item, "songId", 0);
  f.mode = j_opt_str(item, "mode");
  f.genre = j_opt_str(item, "genre");
  if (item.contains("genreIdList") && item["genreIdList"].is_array()) {
    for (const auto &el : item["genreIdList"]) {
      if (el.is_number_integer()) {
        f.genre_ids.push_back(el.get<std::int64_t>());
      }
    }
  }
  f.bpm = j_number(item, "bpm");
  f.rep_bpm = j_number(item, "repBpm");
  f.version = j_int(item, "version", 0);
  if (item.contains("paragraph") && item["paragraph"].is_array()) {
    for (const auto &el : item["paragraph"]) {
      FeatureParagraph p{};
      p.start = j_number(el, "s");
      p.end = j_number(el, "e");
      p.label = j_str(el, "t");
      p.confidence = j_double(el, "conf", 0.0);
      f.paragraphs.push_back(p);
    }
  }
  f.voice_time = j_feature_span(item, "voiceTime");
  f.drum_time = j_feature_span(item, "drumTime");
  f.bass_time = j_feature_span(item, "baseTime");
  f.accompaniment_time = j_feature_span(item, "accTime");
  f.silence_time = j_feature_span(item, "silenceTime");
  f.start_accompaniment_energy = j_number_array(item, "startAccEnergy");
  f.end_accompaniment_energy = j_number_array(item, "endAccEnergy");
  f.start_spectrum = j_number_array(item, "startSpectrum");
  f.end_spectrum = j_number_array(item, "endSpectrum");
  if (item.contains("beat") && item["beat"].is_object()) {
    const auto &b = item["beat"];
    FeatureBeat beat{};
    beat.beats_per_bar = j_number(b, "beatsPerBar");
    beat.beat_first = j_number(b, "beatFirst");
    beat.confidence = j_number(b, "conf");
    beat.downbeats = j_opt_str(b, "downbeatCompressed");
    f.beat = beat;
  }
  return f;
}

inline UserInfo parse_user_info(const nlohmann::json &u) {
  UserInfo info{};
  if (!u.is_object()) {
    return info;
  }
  info.user_id = j_i64(u, "userId", -114514);
  info.nickname = j_str(u, "nickname");
  info.avatar_url = j_str(u, "avatarUrl");
  info.signature = j_str(u, "signature");
  info.gender = j_int(u, "gender", 0);
  info.birthday = j_i64(u, "birthday", 0);
  info.province = j_int(u, "province", 0);
  info.city = j_int(u, "city", 0);
  info.vip_type = j_int(u, "vipType", 0);
  info.followed = j_bool(u, "followed", false);
  return info;
}

inline MusicDetail
parse_music_detail(const nlohmann::json &song_obj,
                   const nlohmann::json *priv_obj = nullptr) {
  MusicDetail m{};
  if (!song_obj.is_object()) {
    return m;
  }
  m.is_success = true;
  m.code = 200;
  m.message = "ok";
  m.song_id = j_i64(song_obj, "id", -1);
  m.name = j_str(song_obj, "name");
  m.song_type = j_int(song_obj, "t", 0);
  m.is_cloud_disk_song = (m.song_type != 0);
  m.heat = j_double(song_obj, "pop", j_double(song_obj, "popularity", 0.0));
  m.duration = j_i64(song_obj, "dt", j_i64(song_obj, "duration", 0));
  m.mv_id = j_i64(song_obj, "mv", j_i64(song_obj, "mvid", 0));

  const nlohmann::json *artists = nullptr;
  if (song_obj.contains("ar") && song_obj["ar"].is_array()) {
    artists = &song_obj["ar"];
  } else if (song_obj.contains("artists") && song_obj["artists"].is_array()) {
    artists = &song_obj["artists"];
  }
  if (artists != nullptr) {
    for (const auto &ar : *artists) {
      if (ar.is_object()) {
        const std::string ar_name = j_str(ar, "name");
        if (!ar_name.empty()) {
          m.singers.push_back(ar_name);
          m.singer_ids.push_back(j_i64(ar, "id", 0));
        }
      }
    }
  }

  m.aliases = j_str_array(song_obj, "alia");
  if (m.aliases.empty()) {
    m.aliases = j_str_array(song_obj, "alias");
  }
  m.translations = j_str_array(song_obj, "tns");
  if (m.translations.empty()) {
    m.translations = j_str_array(song_obj, "transNames");
  }

  const nlohmann::json *al = nullptr;
  if (song_obj.contains("al") && song_obj["al"].is_object()) {
    al = &song_obj["al"];
  } else if (song_obj.contains("album") && song_obj["album"].is_object()) {
    al = &song_obj["album"];
  }
  if (al != nullptr) {
    m.album = j_str(*al, "name");
    m.album_id = j_i64(*al, "id", 0);
    m.pic_url = j_str(*al, "picUrl");
  }

  const auto matches = [&](const nlohmann::json &priv) {
    return priv.is_object() &&
           (!priv.contains("id") || j_i64(priv, "id", 0) == m.song_id);
  };
  const auto *effective_priv = priv_obj;
  if (!effective_priv || !matches(*effective_priv)) {
    const auto it = song_obj.find("privilege");
    effective_priv = it != song_obj.end() && matches(*it) ? &*it : nullptr;
  }

  if (effective_priv) {
    m.play_level = j_str(*effective_priv, "plLevel");
    m.fee = j_int(*effective_priv, "fee", j_int(song_obj, "fee", 0));
    m.sp = j_int(*effective_priv, "sp", 7);
    const auto st = j_str(*effective_priv, "st");
    m.is_cloud_disk_song |= j_bool(*effective_priv, "cs");
    m.need_vip = (m.fee == 1);
    m.no_copyright = st == "-200" && !m.is_cloud_disk_song;
    m.copyright_known = st == "0" || m.no_copyright;
  } else {
    m.fee = j_int(song_obj, "fee", 0);
    m.sp = 7;
    m.need_vip = (m.fee == 1);
    m.no_copyright = false;
  }

  return m;
}

inline std::vector<MusicDetail> parse_music_details(const nlohmann::json &songs,
                                                    const nlohmann::json &doc) {
  std::unordered_map<std::int64_t, const nlohmann::json *> by_id;
  const auto privs = doc.find("privileges");
  if (privs != doc.end() && privs->is_array()) {
    by_id.reserve(privs->size());
    for (const auto &priv : *privs) {
      const auto id = j_i64(priv, "id", 0);
      if (id > 0) {
        by_id.emplace(id, &priv);
      }
    }
  }
  std::vector<MusicDetail> out;
  out.reserve(songs.size());
  for (const auto &song : songs) {
    const auto it = by_id.find(j_i64(song, "id", 0));
    out.push_back(
        parse_music_detail(song, it == by_id.end() ? nullptr : it->second));
  }
  return out;
}

inline std::vector<MusicDetail>
parse_search_song_page(const nlohmann::json &doc, int limit, int offset,
                       int &total_out, bool &has_more_out) {
  std::vector<MusicDetail> songs;
  total_out = 0;
  has_more_out = false;
  if (!doc.contains("data") || !doc["data"].is_object()) {
    return songs;
  }
  const auto &d = doc["data"];
  total_out = j_int(d, "totalCount", 0);
  has_more_out = j_bool(d, "hasMore", (offset + limit) < total_out);
  if (!d.contains("resources") || !d["resources"].is_array()) {
    return songs;
  }
  const auto &resources = d["resources"];
  songs.reserve(resources.size());
  for (const auto &res : resources) {
    if (!res.is_object()) {
      continue;
    }
    const nlohmann::json *base =
        res.contains("baseInfo") && res["baseInfo"].is_object()
            ? &res["baseInfo"]
            : nullptr;
    const nlohmann::json *song_data =
        base != nullptr && base->contains("simpleSongData") &&
                (*base)["simpleSongData"].is_object()
            ? &(*base)["simpleSongData"]
            : base;
    if (song_data == nullptr) {
      continue;
    }
    const nlohmann::json *priv = nullptr;
    if (song_data->contains("privilege") &&
        (*song_data)["privilege"].is_object()) {
      priv = &(*song_data)["privilege"];
    } else if (base != nullptr && base->contains("privilege") &&
               (*base)["privilege"].is_object()) {
      priv = &(*base)["privilege"];
    } else if (res.contains("privilege") && res["privilege"].is_object()) {
      priv = &res["privilege"];
    }
    MusicDetail detail = parse_music_detail(*song_data, priv);
    if (detail.song_id <= 0) {
      detail.song_id = j_i64(res, "resourceId", -1);
    }
    if (detail.song_id > 0) {
      songs.push_back(std::move(detail));
    }
  }
  if (songs.empty() && has_more_out) {
    total_out = 0;
    has_more_out = false;
  }
  return songs;
}

inline PlaylistSummary parse_playlist_summary(const nlohmann::json &item) {
  PlaylistSummary ps{};
  if (!item.is_object()) {
    return ps;
  }
  ps.name = j_str(item, "name");
  ps.id = j_i64(item, "id", 0);
  ps.description = j_str(item, "description");
  ps.tags = j_str_array(item, "tags");
  ps.cover_img_url = j_str(item, "coverImgUrl", j_str(item, "picUrl"));
  ps.play_count = j_i64(item, "playCount", j_i64(item, "playcount", 0));
  ps.track_count = j_int(item, "trackCount", j_int(item, "trackcount", 0));
  ps.subscribed = j_bool(item, "subscribed", false);
  ps.special_type = j_int(item, "specialType", 0);
  if (item.contains("creator") && item["creator"].is_object()) {
    ps.creator = parse_user_info(item["creator"]);
  }
  return ps;
}

inline ArtistBrief parse_artist_brief(const nlohmann::json &ar) {
  ArtistBrief out{};
  if (!ar.is_object()) {
    return out;
  }
  out.id = j_i64(ar, "id", 0);
  out.name = j_str(ar, "name");
  out.pic_url = j_str(ar, "picUrl", j_str(ar, "img1v1Url", j_str(ar, "cover")));
  out.avatar_url = j_str(ar, "avatar", out.pic_url);
  out.aliases = j_str_array(ar, "alias");
  if (out.aliases.empty()) {
    out.aliases = j_str_array(ar, "alia");
  }
  out.album_size = j_int(ar, "albumSize", 0);
  out.music_size = j_int(ar, "musicSize", 0);
  out.mv_size = j_int(ar, "mvSize", 0);
  out.followed = j_bool(ar, "followed", false);
  return out;
}

inline AlbumBrief parse_album_brief(const nlohmann::json &al) {
  AlbumBrief out{};
  if (!al.is_object()) {
    return out;
  }
  out.id = j_i64(al, "id", 0);
  out.name = j_str(al, "name");
  out.pic_url = j_str(al, "picUrl");
  out.publish_time = j_i64(al, "publishTime", j_i64(al, "subTime", 0));
  out.size = j_int(al, "size", 0);
  if (al.contains("artists") && al["artists"].is_array()) {
    for (const auto &a : al["artists"]) {
      const std::string n = j_str(a, "name");
      if (!n.empty()) {
        out.artists.push_back(n);
      }
    }
  } else if (al.contains("artist") && al["artist"].is_object()) {
    const std::string n = j_str(al["artist"], "name");
    if (!n.empty()) {
      out.artists.push_back(n);
    }
  }
  return out;
}

inline MvBrief parse_mv_brief(const nlohmann::json &mv) {
  MvBrief out{};
  if (!mv.is_object()) {
    return out;
  }
  out.id = j_i64(mv, "id", 0);
  out.name = j_str(mv, "name");
  out.artist_name = j_str(mv, "artistName");
  out.artist_id = j_i64(mv, "artistId", 0);
  if ((out.artist_id == 0 || out.artist_name.empty()) &&
      mv.contains("artists") && mv["artists"].is_array() &&
      !mv["artists"].empty() && mv["artists"][0].is_object()) {
    if (out.artist_id == 0) {
      out.artist_id = j_i64(mv["artists"][0], "id", 0);
    }
    if (out.artist_name.empty()) {
      out.artist_name = j_str(mv["artists"][0], "name");
    }
  }
  out.cover_url =
      j_str(mv, "cover", j_str(mv, "imgurl", j_str(mv, "imgurl16v9")));
  out.play_count = j_i64(mv, "playCount", 0);
  out.duration_ms = j_i64(mv, "duration", 0);
  out.publish_time = j_str(mv, "publishTime");
  return out;
}

inline DjRadioInfo parse_dj_radio(const nlohmann::json &dj) {
  DjRadioInfo out{};
  if (!dj.is_object()) {
    return out;
  }
  out.id = j_i64(dj, "id", 0);
  out.name = j_str(dj, "name");
  out.pic_url = j_str(dj, "picUrl");
  out.desc = j_str(dj, "desc", j_str(dj, "rcmdText"));
  out.category = j_str(dj, "category");
  out.program_count = j_int(dj, "programCount", 0);
  out.sub_count = j_i64(dj, "subCount", 0);
  out.subed = j_bool(dj, "subed", false);
  out.play_count = j_i64(dj, "playCount", 0);
  out.rcmd_text = j_str(dj, "rcmdText", j_str(dj, "rcmdtext"));
  if (dj.contains("dj") && dj["dj"].is_object()) {
    out.dj = parse_user_info(dj["dj"]);
  }
  return out;
}

inline CommentItem parse_comment_item(const nlohmann::json &c) {
  CommentItem out{};
  if (!c.is_object()) {
    return out;
  }
  out.comment_id = j_i64(c, "commentId", 0);
  out.parent_comment_id = j_i64(c, "parentCommentId", 0);
  out.content = j_str(c, "content");
  out.time = j_i64(c, "time", 0);
  out.time_str = j_str(c, "timeStr");
  out.liked_count = j_i64(c, "likedCount", 0);
  out.reply_count = j_int(c, "replyCount", 0);
  out.liked = j_bool(c, "liked", false);
  out.thread_id = j_str(c, "threadId");
  if (c.contains("ipLocation") && c["ipLocation"].is_object()) {
    out.ip_location = j_str(c["ipLocation"], "location");
  }
  if (c.contains("user") && c["user"].is_object()) {
    out.user = parse_user_info(c["user"]);
  }
  if (c.contains("beReplied") && c["beReplied"].is_array() &&
      !c["beReplied"].empty() && c["beReplied"][0].is_object()) {
    const auto &replied = c["beReplied"][0];
    out.be_replied_comment_id = j_i64(replied, "beRepliedCommentId", 0);
    if (replied.contains("user") && replied["user"].is_object()) {
      out.be_replied_user = parse_user_info(replied["user"]);
    }
  }
  return out;
}

inline PlayUrlInfo parse_play_url_item(const nlohmann::json &item) {
  PlayUrlInfo info{};
  if (!item.is_object()) {
    return info;
  }
  info.id = j_i64(item, "id", 0);
  info.url = j_str(item, "url");
  info.br = j_i64(item, "br", 0);
  info.size = j_i64(item, "size", 0);
  info.md5 = j_str(item, "md5");
  info.code = j_int(item, "code", -1);
  info.type = j_str(item, "type");
  info.encode_type = j_str(item, "encodeType");
  info.level = j_str(item, "level");
  bool trial_by_priv = false;
  if (item.contains("freeTrialPrivilege") &&
      item["freeTrialPrivilege"].is_object()) {
    const auto &ftp = item["freeTrialPrivilege"];
    trial_by_priv = j_bool(ftp, "resConsumable", false) &&
                    j_bool(ftp, "userConsumable", false);
  }
  info.free_trial =
      (item.contains("freeTrialInfo") && !item["freeTrialInfo"].is_null()) ||
      trial_by_priv;
  info.source = "ncm";
  return info;
}

inline std::optional<AudioQualitySpec>
parse_quality_spec(const nlohmann::json &parent, const char *key) {
  if (!parent.is_object() || !parent.contains(key) ||
      !parent[key].is_object()) {
    return std::nullopt;
  }
  const auto &q = parent[key];
  AudioQualitySpec spec{};
  spec.br = j_i64(q, "br", 0);
  spec.size = j_i64(q, "size", 0);
  spec.sample_rate = j_int(q, "sr", 0);
  spec.volume_delta = j_double(q, "vd", 0.0);
  return spec;
}

}
