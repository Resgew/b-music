#include "json_helpers.hpp"

#include <core/audio/effects.hpp>
#include <core/audio/fingerprint.hpp>
#include <core/client/client.hpp>
#include <core/crypto/crypto.hpp>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <fstream>

namespace b_music_base_ncm {

namespace {

using namespace detail;

std::int64_t id_value(const nlohmann::json &value) {
  if (value.is_number_integer()) {
    return value.get<std::int64_t>();
  }
  if (value.is_string()) {
    const auto text = value.get<std::string>();
    std::int64_t out = 0;
    std::from_chars(text.data(), text.data() + text.size(), out);
    return out;
  }
  return 0;
}

std::vector<std::int64_t> parse_id_list(const nlohmann::json &holder) {
  std::vector<std::int64_t> out;
  if (!holder.contains("result") || !holder["result"].is_array()) {
    return out;
  }
  for (const auto &item : holder["result"]) {
    const auto id = id_value(item);
    if (id > 0) {
      out.push_back(id);
    }
  }
  return out;
}

ListenTogetherRoomInfo parse_listen_room(const nlohmann::json &info) {
  ListenTogetherRoomInfo room{};
  room.room_id = j_str(info, "roomId");
  room.chat_room_id = j_str(info, "chatRoomId");
  room.creator_id = j_i64(info, "creatorId");
  room.room_type = j_str(info, "roomType");
  if (info.contains("roomUsers") && info["roomUsers"].is_array()) {
    for (const auto &item : info["roomUsers"]) {
      ListenTogetherUser user{};
      user.user_id = j_i64(item, "userId");
      user.nickname = j_str(item, "nickname");
      user.avatar_url = j_str(item, "avatarUrl");
      if (user.user_id > 0) {
        room.users.push_back(std::move(user));
      }
    }
  }
  return room;
}

ListenTogetherRoom parse_listen_room_result(const nlohmann::json &doc) {
  ListenTogetherRoom out{};
  out.code = j_int(doc, "code", -1);
  out.message = j_str(doc, "message");
  if (doc.contains("data") && doc["data"].is_object()) {
    const auto &d = doc["data"];
    out.type = j_str(d, "type");
    if (d.contains("roomInfo") && d["roomInfo"].is_object()) {
      out.has_room = true;
      out.room = parse_listen_room(d["roomInfo"]);
    }
  }
  return out;
}

ListenTogetherCommand parse_listen_command(const nlohmann::json &item) {
  ListenTogetherCommand out{};
  out.command_type = j_str(item, "commandType");
  out.play_status = j_str(item, "playStatus");
  out.progress_ms = j_i64(item, "progress");
  out.former_song_id = j_i64(item, "formerSongId");
  out.target_song_id = j_i64(item, "targetSongId");
  out.client_seq = j_i64(item, "clientSeq");
  out.server_seq = j_i64(item, "serverSeq");
  out.user_id = j_i64(item, "userId");
  return out;
}

std::vector<ListenTogetherVersion>
parse_listen_versions(const nlohmann::json &items) {
  std::vector<ListenTogetherVersion> out;
  if (!items.is_array()) {
    return out;
  }
  for (const auto &item : items) {
    ListenTogetherVersion version{};
    version.user_id = j_i64(item, "userId");
    version.version = j_i64(item, "version");
    out.push_back(version);
  }
  return out;
}

bool listen_result_ok(const nlohmann::json &doc) {
  if (j_int(doc, "code", -1) != 200) {
    return false;
  }
  return doc.contains("data") && doc["data"].is_object()
             ? j_bool(doc["data"], "result", true)
             : true;
}

void parse_event_resource(const nlohmann::json &payload, EventItem &out) {
  if (payload.contains("song") && payload["song"].is_object()) {
    out.has_song = true;
    out.song = parse_music_detail(payload["song"]);
    out.resource_type = "song";
    out.resource_id = out.song.song_id;
    return;
  }
  if (payload.contains("playlist") && payload["playlist"].is_object()) {
    const auto &p = payload["playlist"];
    out.resource_type = "playlist";
    out.resource_id = j_i64(p, "id", 0);
    out.resource_name = j_str(p, "name");
    out.resource_cover = j_str(p, "coverImgUrl");
    if (p.contains("creator") && p["creator"].is_object()) {
      out.resource_detail = j_str(p["creator"], "nickname");
    }
    return;
  }
  if (payload.contains("album") && payload["album"].is_object()) {
    const auto &a = payload["album"];
    out.resource_type = "album";
    out.resource_id = j_i64(a, "id", 0);
    out.resource_name = j_str(a, "name");
    out.resource_cover = j_str(a, "picUrl");
    if (a.contains("artist") && a["artist"].is_object()) {
      out.resource_detail = j_str(a["artist"], "name");
    }
    return;
  }
  if (payload.contains("mv") && payload["mv"].is_object()) {
    const auto &m = payload["mv"];
    out.resource_type = "mv";
    out.resource_id = j_i64(m, "id", 0);
    out.resource_name = j_str(m, "name");
    out.resource_cover = j_str(m, "imgurl16v9", j_str(m, "imgurl"));
    if (m.contains("artist") && m["artist"].is_object()) {
      out.resource_detail = j_str(m["artist"], "name");
    }
  }
}

void parse_event_pictures(const nlohmann::json &e, EventItem &out) {
  if (!e.contains("pics") || !e["pics"].is_array()) {
    return;
  }
  for (const auto &pic : e["pics"]) {
    if (!pic.is_object()) {
      continue;
    }
    EventPicture item{};
    item.url = j_str(pic, "originUrl");
    item.square = j_str(pic, "pcSquareUrl", j_str(pic, "squareUrl", item.url));
    item.width = j_int(pic, "width", 0);
    item.height = j_int(pic, "height", 0);
    if (!item.url.empty()) {
      out.pictures.push_back(std::move(item));
    }
  }
}

EventItem parse_event(const nlohmann::json &e) {
  EventItem out{};
  out.id = j_i64(e, "id", 0);
  out.type = j_int(e, "type", 0);
  out.time = j_i64(e, "eventTime", 0);
  if (e.contains("user") && e["user"].is_object()) {
    out.user = parse_user_info(e["user"]);
  }
  if (e.contains("ipLocation") && e["ipLocation"].is_object()) {
    out.ip_location = j_str(e["ipLocation"], "location");
  }
  if (e.contains("info") && e["info"].is_object()) {
    const auto &info = e["info"];
    out.thread_id = j_str(info, "threadId");
    out.liked = j_bool(info, "liked", false);
    out.liked_count = j_int(info, "likedCount", 0);
    out.comment_count = j_int(info, "commentCount", 0);
    out.share_count = j_int(info, "shareCount", 0);
  }
  if (out.thread_id.empty()) {
    out.thread_id = j_str(e, "threadId");
  }
  parse_event_pictures(e, out);
  const auto payload = nlohmann::json::parse(j_str(e, "json"), nullptr, false);
  if (!payload.is_object()) {
    return out;
  }
  out.message = j_str(payload, "msg");
  parse_event_resource(payload, out);
  if (payload.contains("event") && payload["event"].is_object()) {
    const auto &origin = payload["event"];
    if (origin.contains("user") && origin["user"].is_object()) {
      out.forward_user = j_str(origin["user"], "nickname");
    }
    const auto inner =
        nlohmann::json::parse(j_str(origin, "json"), nullptr, false);
    if (inner.is_object()) {
      out.forward_message = j_str(inner, "msg");
      if (out.resource_type.empty()) {
        parse_event_resource(inner, out);
      }
    }
    if (out.pictures.empty()) {
      parse_event_pictures(origin, out);
    }
  }
  return out;
}

DjProgramInfo parse_dj_program(const nlohmann::json &p) {
  DjProgramInfo info{};
  if (!p.is_object()) {
    return info;
  }
  info.id = j_i64(p, "id", 0);
  info.name = j_str(p, "name");
  info.description = j_str(p, "description");
  info.cover_url = j_str(p, "coverUrl", j_str(p, "blurCoverUrl"));
  info.create_time = j_i64(p, "createTime", 0);
  info.duration_ms = j_i64(p, "duration", 0);
  info.listener_count = j_i64(p, "listenerCount", 0);
  info.main_song_id = j_i64(p, "mainTrackId", 0);
  info.serial_num = j_int(p, "serialNum", 0);
  if (p.contains("mainSong") && p["mainSong"].is_object()) {
    info.main_song = parse_music_detail(p["mainSong"]);
    if (info.main_song_id == 0) {
      info.main_song_id = info.main_song.song_id;
    }
  }
  if (p.contains("radio") && p["radio"].is_object()) {
    info.radio = parse_dj_radio(p["radio"]);
  }
  return info;
}

DjRadioInfo parse_podcast_creative(const nlohmann::json &creative) {
  DjRadioInfo radio{};
  if (creative.contains("creativeExtInfoVO") &&
      creative["creativeExtInfoVO"].is_object()) {
    const auto &ext = creative["creativeExtInfoVO"];
    if (ext.contains("radio") && ext["radio"].is_object()) {
      radio = parse_dj_radio(ext["radio"]);
    }
  }
  if (radio.id == 0) {
    radio.id = j_i64(creative, "creativeId", 0);
  }
  if (creative.contains("uiElement") && creative["uiElement"].is_object()) {
    const auto &ui = creative["uiElement"];
    if (radio.name.empty() && ui.contains("mainTitle") &&
        ui["mainTitle"].is_object()) {
      radio.name = j_str(ui["mainTitle"], "title");
    }
    if (radio.pic_url.empty() && ui.contains("image") &&
        ui["image"].is_object()) {
      radio.pic_url = j_str(ui["image"], "imageUrl");
    }
    const auto labels = j_str_array(ui, "labelTexts");
    if (!labels.empty()) {
      radio.rcmd_text = labels.front();
    }
  }
  return radio;
}

std::string join_names(const std::vector<std::string> &names) {
  std::string out;
  for (const auto &name : names) {
    if (!out.empty()) {
      out += " / ";
    }
    out += name;
  }
  return out;
}

PrivateMsgContent parse_private_msg(const std::string &raw) {
  PrivateMsgContent out{};
  const auto doc = nlohmann::json::parse(raw, nullptr, false);
  if (doc.is_discarded() || !doc.is_object()) {
    out.text = raw;
    return out;
  }
  out.type = j_int(doc, "type", 0);
  out.text = j_str(doc, "msg");
  out.title = j_str(doc, "title");
  if (doc.contains("song") && doc["song"].is_object()) {
    const MusicDetail song = parse_music_detail(doc["song"]);
    out.resource_type = "song";
    out.resource_id = song.song_id;
    out.resource_name = song.name;
    out.resource_detail = join_names(song.singers);
    out.resource_cover = song.pic_url;
  } else if (doc.contains("playlist") && doc["playlist"].is_object()) {
    const auto &p = doc["playlist"];
    out.resource_type = "playlist";
    out.resource_id = j_i64(p, "id", 0);
    out.resource_name = j_str(p, "name");
    out.resource_cover = j_str(p, "coverImgUrl");
    if (p.contains("creator") && p["creator"].is_object()) {
      out.resource_detail = j_str(p["creator"], "nickname");
    }
  } else if (doc.contains("album") && doc["album"].is_object()) {
    const auto &a = doc["album"];
    out.resource_type = "album";
    out.resource_id = j_i64(a, "id", 0);
    out.resource_name = j_str(a, "name");
    out.resource_cover = j_str(a, "picUrl");
    if (a.contains("artist") && a["artist"].is_object()) {
      out.resource_detail = j_str(a["artist"], "name");
    }
  } else if (doc.contains("program") && doc["program"].is_object()) {
    const auto &p = doc["program"];
    out.resource_type = "program";
    out.resource_id = j_i64(p, "id", 0);
    out.resource_name = j_str(p, "name");
    out.resource_cover = j_str(p, "coverUrl");
    if (p.contains("radio") && p["radio"].is_object()) {
      out.resource_detail = j_str(p["radio"], "name");
    }
  } else if (doc.contains("mvObject") && doc["mvObject"].is_object()) {
    const auto &m = doc["mvObject"];
    out.resource_type = "mv";
    out.resource_id = j_i64(m, "id", 0);
    out.resource_name = j_str(m, "name");
    out.resource_cover = j_str(m, "imgurl", j_str(m, "cover"));
    out.resource_detail = j_str(m, "artistName");
  } else if (doc.contains("generalMsg") && doc["generalMsg"].is_object()) {
    const auto &g = doc["generalMsg"];
    out.resource_type = "general";
    out.resource_id = j_i64(g, "resId", 0);
    out.title = j_str(g, "title", out.title);
    out.resource_name = j_str(g, "resName");
    out.resource_detail = j_str(g, "subTitle");
    out.resource_cover = j_str(g, "cover");
    out.native_url = j_str(g, "nativeUrl");
    out.web_url = j_str(g, "webUrl");
    if (out.text.empty()) {
      out.text = j_str(g, "inboxBriefContent", j_str(g, "noticeMsg"));
    }
  } else if (doc.contains("promotionUrl") && doc["promotionUrl"].is_object()) {
    const auto &p = doc["promotionUrl"];
    out.resource_type = "promotion";
    out.resource_name = j_str(p, "title");
    out.resource_detail = j_str(p, "text");
    out.resource_cover = j_str(p, "coverUrl");
    out.web_url = j_str(p, "url");
  }
  return out;
}

DjRadioListResult parse_dj_radio_list(const nlohmann::json &doc) {
  DjRadioListResult out{};
  out.code = j_int(doc, "code", -1);
  out.count = j_int(doc, "count", 0);
  out.more = j_bool(doc, "hasMore", false);
  if (doc.contains("djRadios") && doc["djRadios"].is_array()) {
    for (const auto &dj : doc["djRadios"]) {
      DjRadioInfo radio = parse_dj_radio(dj);
      if (radio.id != 0) {
        out.radios.push_back(std::move(radio));
      }
    }
  }
  return out;
}

}

Result<CloudDiskListResult> CloudMusicClient::get_cloud_disk_songs(int limit,
                                                                   int offset) {
  nlohmann::json data;
  data["limit"] = limit;
  data["offset"] = offset;

  const auto opts = make_endpoint_options("/api/v1/cloud/get", data.dump(),
                                          default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_cloud_disk_songs"));

  CloudDiskListResult out{};
  out.code = j_int(doc, "code", -1);
  out.count = j_int(doc, "count", 0);
  out.has_more = j_bool(doc, "hasMore", false);
  out.size = j_i64(doc, "size", 0);
  out.max_size = j_i64(doc, "maxSize", 0);
  if (doc.contains("data") && doc["data"].is_array()) {
    for (const auto &el : doc["data"]) {
      if (!el.is_object()) {
        continue;
      }
      CloudDiskSong cs{};
      cs.song_id = j_i64(el, "songId", 0);
      cs.song_name = j_str(el, "songName");
      cs.file_name = j_str(el, "fileName");
      cs.artist = j_str(el, "artist");
      cs.album = j_str(el, "album");
      cs.file_size = j_i64(el, "fileSize", 0);
      cs.bitrate = j_i64(el, "bitrate", 0);
      cs.add_time = j_i64(el, "addTime", 0);
      if (el.contains("simpleSong") && el["simpleSong"].is_object()) {
        cs.simple_song = parse_music_detail(el["simpleSong"]);
      }
      out.songs.push_back(std::move(cs));
    }
  }
  return out;
}

Result<bool> CloudMusicClient::delete_cloud_disk_songs(
    std::span<const std::int64_t> song_ids) {
  nlohmann::json arr = nlohmann::json::array();
  for (std::int64_t id : song_ids) {
    arr.push_back(id);
  }
  nlohmann::json data;
  data["songIds"] = arr;

  const auto opts = make_endpoint_options("/api/cloud/del", data.dump(),
                                          default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "delete_cloud_disk_songs"));
  return j_int(doc, "code", -1) == 200;
}

Result<bool> CloudMusicClient::match_cloud_disk_song(
    std::int64_t uid, std::int64_t cloud_song_id, std::int64_t target_song_id) {
  nlohmann::json data;
  data["userId"] = uid;
  data["songId"] = cloud_song_id;
  data["adjustSongId"] = target_song_id;

  const auto opts = make_endpoint_options("/api/cloud/user/song/match",
                                          data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "match_cloud_disk_song"));
  return j_int(doc, "code", -1) == 200;
}

Result<CloudUploadResult> CloudMusicClient::upload_cloud_disk_song(
    const std::filesystem::path &audio_file, std::string_view song_name,
    std::string_view artist, std::string_view album) {
  std::ifstream ifs(audio_file, std::ios::in | std::ios::binary);
  if (!ifs.is_open()) {
    return make_error(Errc::NotFound, "Audio file not found",
                      audio_file.string());
  }
  std::vector<std::uint8_t> file_bytes((std::istreambuf_iterator<char>(ifs)),
                                       std::istreambuf_iterator<char>());
  if (file_bytes.empty()) {
    return make_error(Errc::InvalidArgument, "Audio file is empty",
                      audio_file.string());
  }

  const std::string file_md5 = crypto::md5_hex(file_bytes, false);
  const std::string file_name =
      audio_file.filename().u8string() != std::u8string{}
          ? audio_file.filename().string()
          : "track.mp3";
  std::string ext = audio_file.extension().string();
  if (!ext.empty() && ext.front() == '.') {
    ext.erase(0, 1);
  }
  if (ext.empty()) {
    ext = "mp3";
  }
  const std::string stem =
      song_name.empty() ? audio_file.stem().string() : std::string(song_name);

  nlohmann::json check_req;
  check_req["bitrate"] = "999000";
  check_req["ext"] = "";
  check_req["length"] = file_bytes.size();
  check_req["md5"] = file_md5;
  check_req["songId"] = "0";
  check_req["version"] = 1;

  const auto check_opts = make_endpoint_options(
      "/api/cloud/upload/check", check_req.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto check_resp, http_.api_request(check_opts));
  BMN_TRY_ASSIGN(const auto check_doc,
                 parse_response_json(check_resp, "cloud_upload_check"));
  const std::string check_song_id = j_str(check_doc, "songId");
  const bool need_upload = j_bool(check_doc, "needUpload", true);

  nlohmann::json alloc_req;
  alloc_req["bucket"] = "jd-musicrep-privatecloud-audio-public";
  alloc_req["ext"] = ext;
  alloc_req["filename"] = stem;
  alloc_req["local"] = false;
  alloc_req["nos_product"] = 3;
  alloc_req["type"] = "audio";
  alloc_req["md5"] = file_md5;

  const auto alloc_opts = make_endpoint_options(
      "/api/nos/token/alloc", alloc_req.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto alloc_resp, http_.api_request(alloc_opts));
  BMN_TRY_ASSIGN(const auto alloc_doc,
                 parse_response_json(alloc_resp, "nos_token_alloc"));
  if (!alloc_doc.contains("result") || !alloc_doc["result"].is_object()) {
    return make_error(Errc::ApiError, "Missing NOS token result",
                      alloc_resp.body, j_int(alloc_doc, "code", -1));
  }
  const auto &nos = alloc_doc["result"];
  const std::string obj_key = j_str(nos, "objectKey");
  const std::string nos_token = j_str(nos, "token");
  const std::int64_t resource_id = j_i64(nos, "resourceId", 0);

  if (need_upload && !obj_key.empty() && !nos_token.empty()) {
    const std::string bucket = "jd-musicrep-privatecloud-audio-public";
    std::string host = "http://45.127.129.8";
    auto lbs = http_.raw_request(
        HttpMethod::Get,
        "https://wanproxy.127.net/lbs?version=1.0&bucketname=" + bucket);
    if (lbs) {
      const auto lbs_doc = nlohmann::json::parse(lbs->body, nullptr, false);
      if (lbs_doc.is_object() && lbs_doc.contains("upload") &&
          lbs_doc["upload"].is_array() && !lbs_doc["upload"].empty() &&
          lbs_doc["upload"][0].is_string()) {
        host = lbs_doc["upload"][0].get<std::string>();
      }
    }
    while (!host.empty() && host.back() == '/') {
      host.pop_back();
    }
    const std::string put_url = host + "/" + bucket + "/" +
                                crypto::url_encode(obj_key) +
                                "?offset=0&complete=true&version=1.0";
    const std::vector<std::pair<std::string, std::string>> put_headers = {
        {"x-nos-token", nos_token},
        {"Content-MD5", file_md5},
        {"Content-Type", "audio/mpeg"},
    };
    const std::string_view bin_view(
        reinterpret_cast<const char *>(file_bytes.data()), file_bytes.size());
    BMN_TRY_ASSIGN(const auto put_resp,
                   http_.raw_request(HttpMethod::Post, put_url, bin_view,
                                     put_headers, false));
    if (put_resp.status_code >= 400) {
      return make_error(Errc::ApiError, "Cloud upload rejected", put_resp.body,
                        put_resp.status_code);
    }
  }

  nlohmann::json info_req;
  info_req["md5"] = file_md5;
  info_req["songid"] = check_song_id;
  info_req["filename"] = file_name;
  info_req["song"] = stem;
  info_req["album"] = album.empty() ? "Unknown Album" : std::string(album);
  info_req["artist"] = artist.empty() ? "Unknown Artist" : std::string(artist);
  info_req["bitrate"] = "999000";
  info_req["resourceId"] = resource_id;

  const auto info_opts = make_endpoint_options(
      "/api/upload/cloud/info/v2", info_req.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto info_resp, http_.api_request(info_opts));
  BMN_TRY_ASSIGN(const auto info_doc,
                 parse_response_json(info_resp, "upload_cloud_info"));
  if (j_int(info_doc, "code", -1) != 200) {
    return make_error(
        Errc::ApiError,
        j_str(info_doc, "msg", j_str(info_doc, "message", "Cloud info failed")),
        info_resp.body, j_int(info_doc, "code", -1));
  }
  const std::string final_song_id = j_str(info_doc, "songId", check_song_id);

  nlohmann::json pub_req;
  pub_req["songid"] = final_song_id;
  const auto pub_opts = make_endpoint_options(
      "/api/cloud/pub/v2", pub_req.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto pub_resp, http_.api_request(pub_opts));
  BMN_TRY_ASSIGN(const auto pub_doc,
                 parse_response_json(pub_resp, "cloud_pub"));

  CloudUploadResult out{};
  out.code = j_int(pub_doc, "code", -1);
  out.is_success = (out.code == 200 || out.code == 201);
  out.song_id = final_song_id;
  out.raw_json = pub_resp.body;
  if (pub_doc.contains("privateCloud") && pub_doc["privateCloud"].is_object() &&
      pub_doc["privateCloud"].contains("simpleSong")) {
    out.song = parse_music_detail(pub_doc["privateCloud"]["simpleSong"]);
  }
  return out;
}

Result<std::string>
CloudMusicClient::update_playlist_cover(std::int64_t playlist_id,
                                        const std::filesystem::path &image_file,
                                        int img_size, int img_x, int img_y) {
  std::ifstream ifs(image_file, std::ios::in | std::ios::binary);
  if (!ifs.is_open()) {
    return make_error(Errc::NotFound, "Cover image file not found",
                      image_file.string());
  }
  std::vector<std::uint8_t> img_bytes((std::istreambuf_iterator<char>(ifs)),
                                      std::istreambuf_iterator<char>());
  if (img_bytes.empty()) {
    return make_error(Errc::InvalidArgument, "Cover image file is empty",
                      image_file.string());
  }
  const bool png = img_bytes.size() > 4 && img_bytes[0] == 0x89 &&
                   img_bytes[1] == 'P' && img_bytes[2] == 'N' &&
                   img_bytes[3] == 'G';
  const std::string ext = png ? "png" : "jpg";
  const std::string mime = png ? "image/png" : "image/jpeg";

  nlohmann::json alloc_req;
  alloc_req["bucket"] = "yyimgs";
  alloc_req["ext"] = ext;
  alloc_req["filename"] = "cover";
  alloc_req["local"] = false;
  alloc_req["nos_product"] = 0;
  alloc_req["return_body"] = "{\"code\":200,\"size\":\"$(ObjectSize)\"}";
  alloc_req["type"] = "other";

  const auto alloc_opts = make_endpoint_options(
      "/api/nos/token/alloc", alloc_req.dump(), default_crypto(), false);
  BMN_TRY_ASSIGN(const auto alloc_resp, http_.api_request(alloc_opts));
  BMN_TRY_ASSIGN(const auto alloc_doc,
                 parse_response_json(alloc_resp, "cover_nos_alloc"));
  if (!alloc_doc.contains("result") || !alloc_doc["result"].is_object()) {
    return make_error(Errc::ApiError, "Missing NOS token for cover upload",
                      alloc_resp.body, j_int(alloc_doc, "code", -1));
  }
  const auto &nos = alloc_doc["result"];
  const std::string obj_key = j_str(nos, "objectKey");
  const std::string nos_token = j_str(nos, "token");
  const std::string doc_id = j_str(nos, "docId");
  if (obj_key.empty() || nos_token.empty() || doc_id.empty()) {
    return make_error(Errc::ApiError, "Incomplete NOS token fields for cover",
                      alloc_resp.body);
  }

  const std::string upload_url = "https://nosup-hz1.127.net/yyimgs/" +
                                 crypto::url_encode(obj_key) +
                                 "?offset=0&complete=true&version=1.0";
  const std::vector<std::pair<std::string, std::string>> up_headers = {
      {"x-nos-token", nos_token},
      {"Content-Type", mime},
  };
  const std::string_view bin_view(
      reinterpret_cast<const char *>(img_bytes.data()), img_bytes.size());
  BMN_TRY(http_.raw_request(HttpMethod::Post, upload_url, bin_view, up_headers,
                            false));

  const std::string op = std::to_string(img_x) + "y" + std::to_string(img_y) +
                         "y" + std::to_string(img_size) + "y" +
                         std::to_string(img_size);
  nlohmann::json op_req;
  op_req["id"] = doc_id;
  op_req["op"] = op;
  ApiRequestOptions op_opts = make_endpoint_options(
      "/api/upload/img/op", op_req.dump(), EncryptionMode::Weapi, false);
  op_opts.url =
      "https://music.163.com/upload/img/op?id=" + crypto::url_encode(doc_id) +
      "&op=" + op;
  op_opts.allow_degrade = false;
  BMN_TRY_ASSIGN(const auto op_resp, http_.api_request(op_opts));
  BMN_TRY_ASSIGN(const auto op_doc,
                 parse_response_json(op_resp, "cover_img_op"));
  if (j_int(op_doc, "code", -1) != 200) {
    return make_error(Errc::ApiError, "Cover crop failed", op_resp.body,
                      j_int(op_doc, "code", -1));
  }
  std::string img_id = j_str(op_doc, "id");
  if (img_id.empty()) {
    img_id = std::to_string(j_i64(op_doc, "id", 0));
  }
  const std::string url = j_str(op_doc, "url");

  nlohmann::json cover_req;
  cover_req["id"] = playlist_id;
  cover_req["coverImgId"] = img_id;
  const auto cover_opts = make_endpoint_options(
      "/api/playlist/cover/update", cover_req.dump(), default_crypto(), false);
  BMN_TRY_ASSIGN(const auto cover_resp, http_.api_request(cover_opts));
  BMN_TRY_ASSIGN(const auto cover_doc,
                 parse_response_json(cover_resp, "update_playlist_cover"));
  const int code = j_int(cover_doc, "code", -1);
  if (code != 200) {
    return make_error(Errc::ApiError,
                      j_str(cover_doc, "message", "Cover update failed"),
                      cover_resp.body, code);
  }
  if (cover_doc.contains("data") && cover_doc["data"].is_object() &&
      !j_str(cover_doc["data"], "url").empty()) {
    return j_str(cover_doc["data"], "url");
  }
  return url;
}

Result<std::vector<DjRadioInfo>>
CloudMusicClient::get_hot_dj_radios(int limit, int offset) {
  nlohmann::json data;
  data["limit"] = limit;
  data["offset"] = offset;

  const auto opts = make_endpoint_options("/api/djradio/hot/v1", data.dump(),
                                          default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_hot_dj_radios"));

  std::vector<DjRadioInfo> out;
  if (doc.contains("djRadios") && doc["djRadios"].is_array()) {
    for (const auto &dj : doc["djRadios"]) {
      out.push_back(parse_dj_radio(dj));
    }
  }
  return out;
}

Result<DjRadioInfo>
CloudMusicClient::get_dj_radio_detail(std::int64_t radio_id) {
  nlohmann::json data;
  data["id"] = radio_id;

  const auto opts = make_endpoint_options("/api/djradio/v3/get", data.dump(),
                                          default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_dj_radio_detail"));

  const int code = j_int(doc, "code", -1);
  if (code != 200 || !doc.contains("data") || !doc["data"].is_object()) {
    return make_error(Errc::ApiError, j_str(doc, "msg", "DJ radio not found"),
                      resp.body, code);
  }
  return parse_dj_radio(doc["data"]);
}

Result<DjProgramListResult>
CloudMusicClient::get_dj_programs(std::int64_t radio_id, int limit, int offset,
                                  bool asc) {
  nlohmann::json data;
  data["radioId"] = radio_id;
  data["limit"] = limit;
  data["offset"] = offset;
  data["asc"] = asc;

  const auto opts = make_endpoint_options("/api/dj/program/byradio",
                                          data.dump(), default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "get_dj_programs"));

  DjProgramListResult out{};
  out.code = j_int(doc, "code", -1);
  out.count = j_int(doc, "count", 0);
  out.more = j_bool(doc, "more", false);
  if (doc.contains("programs") && doc["programs"].is_array()) {
    for (const auto &p : doc["programs"]) {
      out.programs.push_back(parse_dj_program(p));
    }
  }
  return out;
}

Result<DjProgramInfo>
CloudMusicClient::get_dj_program_detail(std::int64_t program_id) {
  nlohmann::json data;
  data["id"] = program_id;

  const auto opts = make_endpoint_options("/api/dj/program/detail", data.dump(),
                                          default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_dj_program_detail"));

  const int code = j_int(doc, "code", -1);
  if (code != 200 || !doc.contains("program") || !doc["program"].is_object()) {
    return make_error(Errc::ApiError, "DJ program not found", resp.body, code);
  }
  return parse_dj_program(doc["program"]);
}

Result<bool> CloudMusicClient::subscribe_dj_radio(std::int64_t radio_id,
                                                  bool subscribe) {
  nlohmann::json data;
  data["id"] = radio_id;

  const std::string path =
      subscribe ? "/api/djradio/sub" : "/api/djradio/unsub";
  const auto opts =
      make_endpoint_options(path, data.dump(), default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "subscribe_dj_radio"));
  return j_int(doc, "code", -1) == 200;
}

Result<std::vector<DjProgramInfo>>
CloudMusicClient::get_recommended_voices(int limit) {
  nlohmann::json data;
  data["limit"] = limit;

  const auto opts = make_endpoint_options("/api/pc/voicelist/rcmd/list",
                                          data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_recommended_voices"));

  std::vector<DjProgramInfo> out;
  if (!doc.contains("data") || !doc["data"].is_object() ||
      !doc["data"].contains("recommendVoiceVOS") ||
      !doc["data"]["recommendVoiceVOS"].is_array()) {
    return out;
  }
  for (const auto &v : doc["data"]["recommendVoiceVOS"]) {
    if (!v.is_object()) {
      continue;
    }
    DjProgramInfo p{};
    if (v.contains("djProgram") && v["djProgram"].is_object()) {
      p = parse_dj_program(v["djProgram"]);
    }
    if (p.id == 0) {
      p.id = j_i64(v, "id", 0);
    }
    if (p.name.empty()) {
      p.name = j_str(v, "name");
    }
    if (p.cover_url.empty()) {
      p.cover_url = j_str(v, "picUrl");
    }
    if (p.duration_ms == 0) {
      p.duration_ms = j_i64(v, "duration", 0);
    }
    if (p.listener_count == 0) {
      p.listener_count = j_i64(v, "playCount", 0);
    }
    if (p.main_song_id == 0) {
      p.main_song_id = j_i64(v, "mainTrackId", 0);
    }
    if (p.radio.id == 0) {
      p.radio.id = j_i64(v, "radioId", 0);
    }
    if (p.radio.name.empty()) {
      p.radio.name = j_str(v, "radioName");
    }
    if (p.radio.category.empty()) {
      p.radio.category = j_str(v, "label");
    }
    if (p.id > 0) {
      out.push_back(std::move(p));
    }
  }
  return out;
}

Result<DjRadioListResult>
CloudMusicClient::get_subscribed_dj_radios(int limit, int offset) {
  nlohmann::json data;
  data["limit"] = limit;
  data["offset"] = offset;
  data["total"] = true;

  const auto opts = make_endpoint_options("/api/djradio/get/subed", data.dump(),
                                          default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_subscribed_dj_radios"));
  return parse_dj_radio_list(doc);
}

Result<std::vector<DjCategory>> CloudMusicClient::get_dj_categories() {
  const auto opts = make_endpoint_options("/api/djradio/category/get", "{}",
                                          default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_dj_categories"));

  const int code = j_int(doc, "code", -1);
  if (code != 200) {
    return make_error(Errc::ApiError,
                      j_str(doc, "message", "DJ categories unavailable"),
                      resp.body, code);
  }
  std::vector<DjCategory> out;
  if (doc.contains("categories") && doc["categories"].is_array()) {
    for (const auto &c : doc["categories"]) {
      if (!c.is_object()) {
        continue;
      }
      DjCategory item{};
      item.id = j_i64(c, "id", 0);
      item.name = j_str(c, "name");
      item.pic_url = j_str(c, "picWebUrl", j_str(c, "pic96x96Url"));
      if (item.id != 0 && !item.name.empty()) {
        out.push_back(std::move(item));
      }
    }
  }
  return out;
}

Result<DjRadioListResult>
CloudMusicClient::get_dj_category_radios(std::int64_t category_id, int limit,
                                         int offset) {
  nlohmann::json data;
  data["cateId"] = category_id;
  data["limit"] = limit;
  data["offset"] = offset;

  const auto opts = make_endpoint_options("/api/djradio/hot", data.dump(),
                                          default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_dj_category_radios"));
  return parse_dj_radio_list(doc);
}

Result<std::vector<PodcastBlock>> CloudMusicClient::get_podcast_home() {
  nlohmann::json data;
  data["cursor"] = "";

  const auto opts = make_endpoint_options("/api/voice/homepage/block/page",
                                          data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "get_podcast_home"));

  const int code = j_int(doc, "code", -1);
  if (code != 200 || !doc.contains("data") || !doc["data"].is_object()) {
    return make_error(Errc::ApiError,
                      j_str(doc, "message", "Podcast home unavailable"),
                      resp.body, code);
  }
  std::vector<PodcastBlock> out;
  const auto &payload = doc["data"];
  if (!payload.contains("blocks") || !payload["blocks"].is_array()) {
    return out;
  }
  for (const auto &block : payload["blocks"]) {
    if (!block.is_object() || !block.contains("creatives") ||
        !block["creatives"].is_array()) {
      continue;
    }
    PodcastBlock item{};
    item.code = j_str(block, "blockCode");
    if (block.contains("uiElement") && block["uiElement"].is_object()) {
      const auto &ui = block["uiElement"];
      if (ui.contains("mainTitle") && ui["mainTitle"].is_object()) {
        item.title = j_str(ui["mainTitle"], "title");
      }
    }
    for (const auto &creative : block["creatives"]) {
      if (!creative.is_object() ||
          j_str(creative, "creativeType") != "voiceList") {
        continue;
      }
      DjRadioInfo radio = parse_podcast_creative(creative);
      if (radio.id != 0 && !radio.name.empty()) {
        item.radios.push_back(std::move(radio));
      }
    }
    if (!item.title.empty() && !item.radios.empty()) {
      out.push_back(std::move(item));
    }
  }
  return out;
}

Result<MvDetailResult> CloudMusicClient::get_mv_detail(std::int64_t mv_id) {
  nlohmann::json data;
  data["id"] = mv_id;

  const auto opts = make_endpoint_options("/api/v1/mv/detail", data.dump(),
                                          default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "get_mv_detail"));

  MvDetailResult out{};
  out.code = j_int(doc, "code", -1);
  out.subscribed = j_bool(doc, "subed", false);
  if (doc.contains("data") && doc["data"].is_object()) {
    const auto &d = doc["data"];
    out.info = parse_mv_brief(d);
    out.desc = j_str(d, "desc", j_str(d, "briefDesc"));
    out.sub_count = j_int(d, "subCount", 0);
    out.share_count = j_int(d, "shareCount", 0);
    out.comment_count = j_int(d, "commentCount", 0);
    if (d.contains("brs") && d["brs"].is_array()) {
      for (const auto &br_item : d["brs"]) {
        if (br_item.is_object()) {
          const int r = j_int(br_item, "br", 0);
          if (r > 0) {
            out.available_resolutions.push_back(r);
          }
        }
      }
    }
  }
  return out;
}

Result<std::vector<MvBrief>>
CloudMusicClient::get_similar_mvs(std::int64_t mv_id) {
  nlohmann::json data;
  data["mvid"] = mv_id;

  const auto opts = make_endpoint_options("/api/discovery/simiMV", data.dump(),
                                          default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "get_similar_mvs"));

  std::vector<MvBrief> out;
  if (doc.contains("mvs") && doc["mvs"].is_array()) {
    for (const auto &mv : doc["mvs"]) {
      MvBrief item = parse_mv_brief(mv);
      if (item.id > 0) {
        out.push_back(std::move(item));
      }
    }
  }
  return out;
}

Result<MvListResult> CloudMusicClient::get_subscribed_mvs(int limit,
                                                          int offset) {
  nlohmann::json data;
  data["limit"] = limit;
  data["offset"] = offset;
  data["total"] = true;

  const auto opts = make_endpoint_options("/api/cloudvideo/allvideo/sublist",
                                          data.dump(), default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_subscribed_mvs"));

  MvListResult out{};
  out.code = j_int(doc, "code", -1);
  out.count = j_int(doc, "count", 0);
  out.has_more = j_bool(doc, "hasMore", false);
  if (doc.contains("data") && doc["data"].is_array()) {
    for (const auto &item : doc["data"]) {
      if (!item.is_object()) {
        continue;
      }
      MvBrief mv{};
      const std::string vid = j_str(item, "vid");
      std::from_chars(vid.data(), vid.data() + vid.size(), mv.id);
      if (mv.id == 0) {
        mv.id = j_i64(item, "vid", 0);
      }
      mv.name = j_str(item, "title");
      mv.cover_url = j_str(item, "coverUrl");
      mv.play_count = j_i64(item, "playTime", 0);
      mv.duration_ms = j_i64(item, "durationms", 0);
      if (item.contains("creator") && item["creator"].is_array() &&
          !item["creator"].empty() && item["creator"][0].is_object()) {
        mv.artist_name = j_str(item["creator"][0], "userName");
        mv.artist_id = j_i64(item["creator"][0], "userId", 0);
      }
      if (mv.id > 0 && j_int(item, "type", 0) == 0) {
        out.mvs.push_back(std::move(mv));
      }
    }
  }
  return out;
}

Result<bool> CloudMusicClient::subscribe_mv(std::int64_t mv_id,
                                            bool subscribe) {
  nlohmann::json data;
  data["mvId"] = mv_id;
  data["mvIds"] = "[" + std::to_string(mv_id) + "]";

  const std::string path = subscribe ? "/api/mv/sub" : "/api/mv/unsub";
  const auto opts =
      make_endpoint_options(path, data.dump(), default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "subscribe_mv"));
  return j_int(doc, "code", -1) == 200;
}

Result<MvPlayUrl> CloudMusicClient::get_mv_play_url(std::int64_t mv_id,
                                                    int resolution) {
  nlohmann::json data;
  data["id"] = mv_id;
  data["r"] = resolution;

  const auto opts = make_endpoint_options("/api/song/enhance/play/mv/url",
                                          data.dump(), default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "get_mv_play_url"));

  MvPlayUrl out{};
  out.code = j_int(doc, "code", -1);
  if (doc.contains("data") && doc["data"].is_object()) {
    const auto &d = doc["data"];
    out.id = j_i64(d, "id", mv_id);
    out.url = j_str(d, "url");
    out.resolution = j_int(d, "r", resolution);
    out.size = j_i64(d, "size", 0);
  }
  return out;
}

Result<std::vector<MlogItem>>
CloudMusicClient::get_song_mlogs(std::int64_t song_id, int limit) {
  nlohmann::json data;
  data["id"] = song_id;
  data["type"] = 2;
  data["rcmdType"] = 20;
  data["limit"] = limit;

  const auto opts = make_endpoint_options("/api/mlog/rcmd/feed/list",
                                          data.dump(), default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "get_song_mlogs"));

  std::vector<MlogItem> out;
  if (doc.contains("data") && doc["data"].is_object() &&
      doc["data"].contains("feeds") && doc["data"]["feeds"].is_array()) {
    for (const auto &f : doc["data"]["feeds"]) {
      if (!f.is_object() || !f.contains("resource") ||
          !f["resource"].is_object()) {
        continue;
      }
      const auto &res = f["resource"];
      MlogItem item{};
      if (res.contains("mlogBaseData") && res["mlogBaseData"].is_object()) {
        const auto &base = res["mlogBaseData"];
        item.id = j_str(base, "id");
        item.text = j_str(base, "text");
        item.cover_url = j_str(base, "coverUrl");
        item.duration_ms = j_i64(base, "duration", 0);
      }
      if (res.contains("mlogExtVO") && res["mlogExtVO"].is_object()) {
        item.liked_count = j_int(res["mlogExtVO"], "likedCount", 0);
      }
      if (res.contains("userProfile") && res["userProfile"].is_object()) {
        item.creator = parse_user_info(res["userProfile"]);
      }
      if (!item.id.empty()) {
        out.push_back(std::move(item));
      }
    }
  }
  return out;
}

Result<MvPlayUrl> CloudMusicClient::get_mlog_play_url(std::string_view mlog_id,
                                                      int resolution) {
  nlohmann::json data;
  data["id"] = std::string(mlog_id);
  data["resolution"] = resolution;
  data["type"] = 1;

  const auto opts = make_endpoint_options("/api/mlog/detail/v1", data.dump(),
                                          default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_mlog_play_url"));

  MvPlayUrl out{};
  out.code = j_int(doc, "code", -1);
  out.mlog_id = std::string(mlog_id);
  if (doc.contains("data") && doc["data"].is_object() &&
      doc["data"].contains("resource") && doc["data"]["resource"].is_object()) {
    const auto &res = doc["data"]["resource"];
    if (res.contains("content") && res["content"].is_object() &&
        res["content"].contains("video") &&
        res["content"]["video"].is_object()) {
      const auto &vid = res["content"]["video"];
      if (vid.contains("urlInfo") && vid["urlInfo"].is_object()) {
        out.url = j_str(vid["urlInfo"], "url");
        out.resolution = j_int(vid["urlInfo"], "r", resolution);
        out.size = j_i64(vid["urlInfo"], "size", 0);
      }
    }
  }
  return out;
}

Result<EventListResult> CloudMusicClient::get_events(int limit,
                                                     std::int64_t last_time) {
  nlohmann::json data;
  data["pagesize"] = limit;
  data["lasttime"] = last_time;
  data["getcounts"] = true;

  const auto opts = make_endpoint_options("/api/v1/event/get", data.dump(),
                                          default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "get_events"));

  EventListResult out{};
  out.code = j_int(doc, "code", -1);
  out.more = j_bool(doc, "more", false);
  out.last_time = j_i64(doc, "lasttime", -1);
  if (doc.contains("event") && doc["event"].is_array()) {
    for (const auto &e : doc["event"]) {
      if (e.is_object()) {
        out.events.push_back(parse_event(e));
      }
    }
  }
  return out;
}

Result<bool> CloudMusicClient::like_resource(std::string_view thread_id,
                                             bool like) {
  nlohmann::json data;
  data["threadId"] = std::string(thread_id);

  const std::string path = like ? "/api/resource/like" : "/api/resource/unlike";
  const auto opts =
      make_endpoint_options(path, data.dump(), default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "like_resource"));
  return j_int(doc, "code", -1) == 200;
}

Result<bool> CloudMusicClient::share_resource(std::string_view type,
                                              std::int64_t id,
                                              std::string_view message) {
  nlohmann::json data;
  data["type"] = std::string(type);
  data["msg"] = std::string(message);
  if (id > 0) {
    data["id"] = id;
  } else {
    data["id"] = "";
  }

  const auto opts = make_endpoint_options("/api/share/friends/resource",
                                          data.dump(), default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "share_resource"));
  const int code = j_int(doc, "code", -1);
  if (code != 200) {
    return make_error(
        Errc::ApiError,
        j_str(doc, "message", j_str(doc, "msg", "Failed to share")), resp.body,
        code);
  }
  return true;
}

Result<UserDetailResult> CloudMusicClient::get_user_detail(std::int64_t uid) {
  const auto opts =
      make_endpoint_options("/api/w/v1/user/detail/" + std::to_string(uid),
                            "{}", default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "get_user_detail"));

  UserDetailResult out{};
  out.code = j_int(doc, "code", 200);
  out.level = j_int(doc, "level", 0);
  out.listen_songs = j_i64(doc, "listenSongs", 0);
  out.create_time = j_i64(doc, "createTime", 0);
  out.create_days = j_int(doc, "createDays", 0);
  if (doc.contains("profile") && doc["profile"].is_object()) {
    const auto &p = doc["profile"];
    out.profile = parse_user_info(p);
    out.follow_count = j_int(p, "follows", 0);
    out.fan_count = j_int(p, "followeds", 0);
    out.playlist_count = j_int(p, "playlistCount", 0);
    out.background_url = j_str(p, "backgroundUrl");
    out.artist_id = j_i64(p, "artistId", 0);
  }
  return out;
}

Result<std::vector<UserBinding>>
CloudMusicClient::get_user_bindings(std::int64_t uid) {
  nlohmann::json data;
  data["userId"] = uid;

  const auto opts =
      make_endpoint_options("/api/w/v1/user/bindings/" + std::to_string(uid),
                            data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_user_bindings"));

  const int code = j_int(doc, "code", -1);
  if (code != 200) {
    return make_error(Errc::ApiError,
                      j_str(doc, "message", "Bindings unavailable"), "", code);
  }
  std::vector<UserBinding> out;
  if (!doc.contains("bindings") || !doc["bindings"].is_array()) {
    return out;
  }
  for (const auto &item : doc["bindings"]) {
    UserBinding binding{};
    binding.type = j_int(item, "type", -1);
    binding.expired = j_bool(item, "expired", false);
    const auto token =
        nlohmann::json::parse(j_str(item, "tokenJsonStr"), nullptr, false);
    if (token.is_object()) {
      switch (binding.type) {
      case 0:
        binding.display = j_str(token, "email");
        break;
      case 1: {
        std::string phone = j_str(token, "cellphone");
        if (phone.size() >= 7) {
          phone = phone.substr(0, 3) + "****" + phone.substr(phone.size() - 4);
        }
        const std::string country = j_str(token, "countrycode");
        binding.display = country.empty() ? phone : "+" + country + " " + phone;
        binding.has_password = j_bool(token, "hasPassword", false);
        break;
      }
      case 2:
        binding.display = j_str(token, "screen_name", j_str(token, "name"));
        break;
      default:
        binding.display = j_str(token, "nickname");
        break;
      }
    }
    out.push_back(binding);
  }
  return out;
}

Result<RegionTable> CloudMusicClient::get_region_codes() {
  const auto opts = make_endpoint_options("/api/lbs/region/code", "{}",
                                          default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "get_region_codes"));

  const int code = j_int(doc, "code", -1);
  if (code != 200) {
    return make_error(Errc::ApiError,
                      j_str(doc, "message", "Region codes unavailable"), "",
                      code);
  }
  RegionTable out{};
  if (!doc.contains("data") || !doc["data"].is_object()) {
    return out;
  }
  const auto &d = doc["data"];
  out.version = j_str(d, "version");
  if (!d.contains("provinces") || !d["provinces"].is_array()) {
    return out;
  }
  for (const auto &item : d["provinces"]) {
    RegionProvince province{};
    province.id = j_int(item, "id", 0);
    province.name = j_str(item, "name");
    if (item.contains("cities") && item["cities"].is_object()) {
      for (auto it = item["cities"].begin(); it != item["cities"].end(); ++it) {
        RegionCity city{};
        const std::string &key = it.key();
        std::from_chars(key.data(), key.data() + key.size(), city.id);
        city.name = it.value().is_string() ? it.value().get<std::string>()
                                           : std::string();
        province.cities.push_back(city);
      }
      std::sort(
          province.cities.begin(), province.cities.end(),
          [](const RegionCity &a, const RegionCity &b) { return a.id < b.id; });
    }
    out.provinces.push_back(province);
  }
  return out;
}

Result<NicknameCheckResult>
CloudMusicClient::check_nickname_available(std::string_view nickname) {
  nlohmann::json data;
  data["nickname"] = std::string(nickname);

  const auto opts = make_endpoint_options("/api/nickname/duplicated",
                                          data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "check_nickname_available"));

  NicknameCheckResult out{};
  out.code = j_int(doc, "code", -1);
  out.duplicated = j_bool(doc, "duplicated", false);
  out.nickname = j_str(doc, "nickname", nickname);
  out.candidate_nicknames = j_str_array(doc, "candidateNicknames");
  return out;
}

Result<bool>
CloudMusicClient::update_user_profile(const UserProfileUpdate &profile) {
  nlohmann::json data;
  data["nickname"] = profile.nickname;
  data["signature"] = profile.signature;
  data["gender"] = profile.gender;
  data["birthday"] = profile.birthday;
  data["province"] = profile.province;
  data["city"] = profile.city;

  const auto opts = make_endpoint_options("/api/user/profile/update",
                                          data.dump(), default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "update_user_profile"));
  const int code = j_int(doc, "code", -1);
  if (code != 200) {
    return make_error(Errc::ApiError, j_str(doc, "message"), "", code);
  }
  return true;
}

Result<bool> CloudMusicClient::update_user_profile(std::string_view nickname,
                                                   std::string_view signature,
                                                   int gender,
                                                   std::int64_t birthday,
                                                   int province, int city) {
  UserProfileUpdate upd{};
  upd.nickname = std::string(nickname);
  upd.signature = std::string(signature);
  upd.gender = gender;
  upd.birthday = birthday;
  upd.province = province;
  upd.city = city;
  return update_user_profile(upd);
}

Result<std::string>
CloudMusicClient::update_user_avatar(const std::filesystem::path &image_file,
                                     int img_size, int img_x, int img_y) {
  std::ifstream ifs(image_file, std::ios::in | std::ios::binary);
  if (!ifs.is_open()) {
    return make_error(Errc::NotFound, "Avatar image file not found",
                      image_file.string());
  }
  std::vector<std::uint8_t> img_bytes((std::istreambuf_iterator<char>(ifs)),
                                      std::istreambuf_iterator<char>());
  if (img_bytes.empty()) {
    return make_error(Errc::InvalidArgument, "Avatar image file is empty",
                      image_file.string());
  }

  std::string ext = image_file.extension().string();
  if (!ext.empty() && ext.front() == '.') {
    ext.erase(0, 1);
  }
  for (char &c : ext) {
    if (c >= 'A' && c <= 'Z') {
      c = static_cast<char>(c - 'A' + 'a');
    }
  }
  if (ext.empty()) {
    ext = "jpg";
  }
  const std::string mime = (ext == "png") ? "image/png" : "image/jpeg";
  const std::string file_name = image_file.filename().empty()
                                    ? ("avatar." + ext)
                                    : image_file.filename().string();

  nlohmann::json alloc_req;
  alloc_req["bucket"] = "yyimgs";
  alloc_req["ext"] = ext;
  alloc_req["filename"] = file_name;
  alloc_req["local"] = false;
  alloc_req["nos_product"] = 0;
  alloc_req["return_body"] = "{\"code\":200,\"size\":\"$(ObjectSize)\"}";
  alloc_req["type"] = "image";

  const auto alloc_opts = make_endpoint_options(
      "/api/nos/token/alloc", alloc_req.dump(), default_crypto(), false);
  BMN_TRY_ASSIGN(const auto alloc_resp, http_.api_request(alloc_opts));
  BMN_TRY_ASSIGN(const auto alloc_doc,
                 parse_response_json(alloc_resp, "avatar_nos_alloc"));
  if (!alloc_doc.contains("result") || !alloc_doc["result"].is_object()) {
    return make_error(Errc::ApiError, "Missing NOS token for avatar upload",
                      alloc_resp.body, j_int(alloc_doc, "code", -1));
  }
  const auto &nos = alloc_doc["result"];
  const std::string obj_key = j_str(nos, "objectKey");
  const std::string nos_token = j_str(nos, "token");
  const std::string doc_id = j_str(nos, "docId");
  if (obj_key.empty() || nos_token.empty() || doc_id.empty()) {
    return make_error(Errc::ApiError, "Incomplete NOS token fields for avatar",
                      alloc_resp.body);
  }

  const std::string upload_url = "https://nosup-hz1.127.net/yyimgs/" +
                                 crypto::url_encode(obj_key) +
                                 "?offset=0&complete=true&version=1.0";
  const std::vector<std::pair<std::string, std::string>> up_headers = {
      {"x-nos-token", nos_token},
      {"Content-Type", mime},
  };
  const std::string_view bin_view(
      reinterpret_cast<const char *>(img_bytes.data()), img_bytes.size());
  BMN_TRY(http_.raw_request(HttpMethod::Post, upload_url, bin_view, up_headers,
                            false));

  nlohmann::json commit_req;
  commit_req["imgid"] = doc_id;
  const std::string query = "?imgid=" + crypto::url_encode(doc_id) +
                            "&imgSize=" + std::to_string(img_size) +
                            "&imgX=" + std::to_string(img_x) +
                            "&imgY=" + std::to_string(img_y);
  ApiRequestOptions commit_opts = make_endpoint_options(
      "/api/user/avatar/upload/v1", commit_req.dump(), default_crypto(), false);
  if (commit_opts.crypto == EncryptionMode::Weapi) {
    commit_opts.url =
        "https://music.163.com/weapi/user/avatar/upload/v1" + query;
  } else {
    commit_opts.url += query;
  }
  BMN_TRY_ASSIGN(const auto commit_resp, http_.api_request(commit_opts));
  BMN_TRY_ASSIGN(const auto commit_doc,
                 parse_response_json(commit_resp, "update_user_avatar"));
  const int code = j_int(commit_doc, "code", -1);
  if (code != 200) {
    return make_error(Errc::ApiError,
                      j_str(commit_doc, "message", "Avatar update failed"),
                      commit_resp.body, code);
  }
  return j_str(commit_doc, "url");
}

Result<std::vector<UserInfo>>
CloudMusicClient::get_user_follows(std::int64_t uid, int limit, int offset) {
  nlohmann::json data;
  data["offset"] = offset;
  data["limit"] = limit;
  data["order"] = true;

  const auto opts =
      make_endpoint_options("/api/user/getfollows/" + std::to_string(uid),
                            data.dump(), default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "get_user_follows"));

  std::vector<UserInfo> out;
  if (doc.contains("follow") && doc["follow"].is_array()) {
    for (const auto &u : doc["follow"]) {
      out.push_back(parse_user_info(u));
    }
  }
  return out;
}

Result<UserListPage> CloudMusicClient::get_user_followers(std::int64_t uid,
                                                          int limit,
                                                          std::int64_t time) {
  nlohmann::json data;
  data["userId"] = uid;
  data["lasttime"] = time;
  data["limit"] = limit;
  data["getcounts"] = true;

  const auto opts =
      make_endpoint_options("/api/user/getfolloweds/" + std::to_string(uid),
                            data.dump(), default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_user_followers"));

  UserListPage out;
  const auto users = doc.find("followeds");
  if (users != doc.end() && users->is_array()) {
    for (const auto &u : *users) {
      out.users.push_back(parse_user_info(u));
    }
    if (!users->empty()) {
      out.last_time = j_i64(users->back(), "time", 0);
    }
  }
  out.more = j_bool(doc, "more", false);
  return out;
}

Result<bool> CloudMusicClient::follow_user(std::int64_t uid, bool follow) {
  const std::string path =
      (follow ? "/api/user/follow/" : "/api/user/delfollow/") +
      std::to_string(uid);
  const auto opts = make_endpoint_options(path, "{}", default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "follow_user"));
  return j_int(doc, "code", -1) == 200;
}

Result<std::vector<PlayRecordItem>>
CloudMusicClient::get_user_play_record(std::int64_t uid, bool week_only) {
  nlohmann::json data;
  data["uid"] = uid;
  data["type"] = week_only ? 1 : 0;

  const auto opts = make_endpoint_options("/api/v1/play/record", data.dump(),
                                          default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_user_play_record"));

  const int code = j_int(doc, "code", -1);
  if (code != 200) {
    return make_error(Errc::ApiError,
                      j_str(doc, "msg", "Play record unavailable"), resp.body,
                      code);
  }
  const char *arr_key = week_only ? "weekData" : "allData";
  std::vector<PlayRecordItem> out;
  if (doc.contains(arr_key) && doc[arr_key].is_array()) {
    for (const auto &el : doc[arr_key]) {
      if (!el.is_object()) {
        continue;
      }
      PlayRecordItem item{};
      item.play_count = j_int(el, "playCount", 0);
      item.score = j_int(el, "score", 0);
      if (el.contains("song") && el["song"].is_object()) {
        item.song = parse_music_detail(el["song"]);
      }
      out.push_back(std::move(item));
    }
  }
  return out;
}

Result<std::vector<RecentSongItem>>
CloudMusicClient::get_recent_played_songs(int limit) {
  nlohmann::json data;
  data["limit"] = limit;

  const auto opts = make_endpoint_options("/api/play-record/song/list",
                                          data.dump(), default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_recent_played_songs"));

  std::vector<RecentSongItem> out;
  if (doc.contains("data") && doc["data"].is_object() &&
      doc["data"].contains("list") && doc["data"]["list"].is_array()) {
    for (const auto &el : doc["data"]["list"]) {
      if (!el.is_object()) {
        continue;
      }
      RecentSongItem item{};
      item.play_time = j_i64(el, "playTime", 0);
      item.resource_id = j_str(el, "resourceId");
      if (el.contains("data") && el["data"].is_object()) {
        item.song = parse_music_detail(el["data"]);
      }
      out.push_back(std::move(item));
    }
  }
  return out;
}

Result<ListenTogetherStatus> CloudMusicClient::listen_together_status() {
  const auto opts = make_endpoint_options("/api/listen/together/status/get",
                                          "{}", default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "listen_together_status"));

  ListenTogetherStatus out{};
  out.code = j_int(doc, "code", -1);
  if (doc.contains("data") && doc["data"].is_object()) {
    const auto &d = doc["data"];
    out.in_room = j_bool(d, "inRoom", false);
    out.status = j_str(d, "status");
    if (d.contains("roomInfo") && d["roomInfo"].is_object()) {
      out.room = parse_listen_room(d["roomInfo"]);
    }
  }
  return out;
}

Result<ListenTogetherRoom> CloudMusicClient::listen_together_create_room() {
  nlohmann::json data;
  data["refer"] = "songDetail";

  const auto opts = make_endpoint_options("/api/listen/together/room/create",
                                          data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "listen_together_create_room"));
  return parse_listen_room_result(doc);
}

Result<ListenTogetherRoom>
CloudMusicClient::listen_together_accept(std::string_view room_id,
                                         std::int64_t inviter_id) {
  nlohmann::json data;
  data["refer"] = "share";
  data["roomId"] = std::string(room_id);
  data["inviterId"] = inviter_id;

  const auto opts =
      make_endpoint_options("/api/listen/together/play/invitation/accept",
                            data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "listen_together_accept"));
  return parse_listen_room_result(doc);
}

Result<ListenTogetherCheck>
CloudMusicClient::listen_together_check(std::string_view room_id) {
  nlohmann::json data;
  data["roomId"] = std::string(room_id);

  const auto opts = make_endpoint_options("/api/listen/together/room/check",
                                          data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "listen_together_check"));

  ListenTogetherCheck out{};
  out.code = j_int(doc, "code", -1);
  out.message = j_str(doc, "message");
  if (doc.contains("data") && doc["data"].is_object()) {
    const auto &d = doc["data"];
    out.joinable = j_bool(d, "joinable", false);
    out.status = j_str(d, "status");
    const auto copywriting = j_str(d, "copywriting");
    if (!copywriting.empty()) {
      out.message = copywriting;
    }
  }
  return out;
}

Result<bool> CloudMusicClient::listen_together_heartbeat(
    std::string_view room_id, std::int64_t song_id,
    std::string_view play_status, std::int64_t progress_ms) {
  nlohmann::json data;
  data["roomId"] = std::string(room_id);
  data["songId"] = std::to_string(song_id);
  data["playStatus"] = std::string(play_status);
  data["progress"] = std::max<std::int64_t>(progress_ms, 1);

  const auto opts = make_endpoint_options("/api/listen/together/heartbeat",
                                          data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "listen_together_heartbeat"));
  return listen_result_ok(doc);
}

Result<bool>
CloudMusicClient::listen_together_end_room(std::string_view room_id) {
  nlohmann::json share;
  share["thisListenCount"] = 1;
  nlohmann::json data;
  data["roomId"] = std::string(room_id);
  data["shareInfo"] = share.dump();

  const auto opts = make_endpoint_options("/api/listen/together/end/v2",
                                          data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "listen_together_end_room"));
  if (j_int(doc, "code", -1) != 200) {
    return false;
  }
  return doc.contains("data") && doc["data"].is_object()
             ? j_bool(doc["data"], "success", true)
             : true;
}

Result<bool> CloudMusicClient::listen_together_report_command(
    std::string_view room_id, const ListenTogetherCommand &command) {
  nlohmann::json info;
  info["commandType"] = command.command_type;
  info["progress"] = command.progress_ms;
  info["playStatus"] = command.play_status;
  info["formerSongId"] = std::to_string(command.former_song_id);
  info["targetSongId"] = std::to_string(command.target_song_id);
  info["clientSeq"] = command.client_seq;

  nlohmann::json data;
  data["roomId"] = std::string(room_id);
  data["commandInfo"] = info.dump();

  const auto opts =
      make_endpoint_options("/api/listen/together/play/command/report",
                            data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "listen_together_report_command"));
  if (j_int(doc, "code", -1) == 488) {
    return make_error(Errc::ApiError, "room lost",
                      "listen_together_report_command", 488);
  }
  return listen_result_ok(doc);
}

Result<bool> CloudMusicClient::listen_together_report_playlist(
    std::string_view room_id, const ListenTogetherPlaylistChange &change) {
  nlohmann::json versions = nlohmann::json::array();
  for (const auto &item : change.versions) {
    nlohmann::json version;
    version["userId"] = item.user_id;
    version["version"] = item.version;
    versions.push_back(std::move(version));
  }
  nlohmann::json randoms = nlohmann::json::array();
  for (std::int64_t id : change.random_list) {
    randoms.push_back(std::to_string(id));
  }
  nlohmann::json displays = nlohmann::json::array();
  for (std::int64_t id : change.display_list) {
    displays.push_back(std::to_string(id));
  }
  nlohmann::json param;
  param["commandType"] = change.command_type;
  param["version"] = versions;
  param["playMode"] = change.play_mode;
  param["anchorSongId"] = change.anchor_song_id > 0
                              ? std::to_string(change.anchor_song_id)
                              : std::string();
  param["anchorPosition"] = change.anchor_position;
  param["randomList"] = randoms;
  param["displayList"] = displays;

  nlohmann::json data;
  data["roomId"] = std::string(room_id);
  data["playlistParam"] = param.dump();

  const auto opts =
      make_endpoint_options("/api/listen/together/sync/list/command/report",
                            data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "listen_together_report_playlist"));
  if (j_int(doc, "code", -1) == 488) {
    return make_error(Errc::ApiError, "room lost",
                      "listen_together_report_playlist", 488);
  }
  return listen_result_ok(doc);
}

Result<ListenTogetherPlaylist>
CloudMusicClient::listen_together_playlist(std::string_view room_id) {
  nlohmann::json data;
  data["roomId"] = std::string(room_id);

  const auto opts =
      make_endpoint_options("/api/listen/together/sync/playlist/get",
                            data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "listen_together_playlist"));

  ListenTogetherPlaylist out{};
  out.code = j_int(doc, "code", -1);
  if (!doc.contains("data") || !doc["data"].is_object()) {
    return out;
  }
  const auto &d = doc["data"];
  if (d.contains("playCommand") && d["playCommand"].is_object()) {
    out.has_command = true;
    out.command = parse_listen_command(d["playCommand"]);
  }
  if (d.contains("playlist") && d["playlist"].is_object()) {
    const auto &list = d["playlist"];
    out.has_list = true;
    out.play_mode = j_str(list, "playMode");
    if (list.contains("displayList") && list["displayList"].is_object()) {
      out.display_list = parse_id_list(list["displayList"]);
    }
    if (list.contains("version")) {
      out.versions = parse_listen_versions(list["version"]);
    }
  }
  return out;
}

Result<std::vector<ListenTogetherFriend>>
CloudMusicClient::listen_together_friends() {
  const auto opts = make_endpoint_options(
      "/api/listen/together/mutual/follows/get", "{}", default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "listen_together_friends"));
  if (j_int(doc, "code", -1) != 200) {
    return make_error(Errc::ApiError, j_str(doc, "message"),
                      "listen_together_friends", j_int(doc, "code", -1));
  }
  std::vector<ListenTogetherFriend> out;
  if (!doc.contains("data") || !doc["data"].is_object() ||
      !doc["data"].contains("result") || !doc["data"]["result"].is_array()) {
    return out;
  }
  for (const auto &item : doc["data"]["result"]) {
    if (!item.is_object() || !item.contains("userInfo") ||
        !item["userInfo"].is_object()) {
      continue;
    }
    const auto &info = item["userInfo"];
    ListenTogetherFriend entry{};
    entry.user.user_id = j_i64(info, "userId");
    entry.user.nickname = j_str(info, "nickname");
    entry.user.avatar_url = j_str(info, "avatarUrl");
    entry.online = j_bool(item, "online", false);
    const auto reasons = j_str_array(item, "recommendReasons");
    entry.reason = reasons.empty() ? j_str(item, "description") : reasons[0];
    if (entry.user.user_id > 0) {
      out.push_back(std::move(entry));
    }
  }
  return out;
}

Result<bool> CloudMusicClient::listen_together_invite(std::string_view room_id,
                                                      std::int64_t user_id) {
  nlohmann::json data;
  data["roomId"] = std::string(room_id);
  data["acceptorId"] = user_id;

  const auto opts =
      make_endpoint_options("/api/listen/together/invite/message/send",
                            data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "listen_together_invite"));
  return j_int(doc, "code", -1) == 200;
}

Result<ImCredentials> CloudMusicClient::get_im_credentials() {
  const auto opts = make_endpoint_options("/api/middle/im/token/get", "{}",
                                          default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_im_credentials"));

  ImCredentials out{};
  out.code = j_int(doc, "code", -1);
  out.app_key = "3a6a3e48f6854dfa4e4464f3bdaec3b4";
  if (doc.contains("data") && doc["data"].is_object()) {
    out.account = j_str(doc["data"], "accId");
    out.token = j_str(doc["data"], "token");
  }
  return out;
}

Result<std::string> CloudMusicClient::resolve_redirect(std::string_view url) {
  HttpConfig config = http_.config();
  config.follow_redirects = false;
  HttpClient probe(config);
  BMN_TRY_ASSIGN(const auto resp, probe.raw_request(HttpMethod::Get, url));
  if (resp.status_code < 300 || resp.status_code >= 400) {
    return std::string();
  }
  const auto found = resp.headers.find("location");
  if (found == resp.headers.end() || found->second.empty()) {
    return std::string();
  }
  return found->second.back();
}

bool CloudMusicClient::parse_listen_together_message(
    std::string_view attach, ListenTogetherMessage &out) {
  auto doc = nlohmann::json::parse(attach, nullptr, false);
  if (doc.is_discarded() || !doc.is_object()) {
    return false;
  }
  nlohmann::json body = doc.contains("content") ? doc["content"] : doc;
  if (body.is_string()) {
    body = nlohmann::json::parse(body.get<std::string>(), nullptr, false);
  }
  if (!body.is_object() || j_int(body, "type", 0) == 0) {
    body = doc;
  }
  out = ListenTogetherMessage{};
  out.type = j_int(body, "type", 0);
  if (out.type == 0) {
    return false;
  }
  nlohmann::json content =
      body.contains("content") ? body["content"] : nlohmann::json::object();
  if (content.is_string()) {
    content = nlohmann::json::parse(content.get<std::string>(), nullptr, false);
  }
  if (!content.is_object()) {
    content = nlohmann::json::object();
  }
  out.room_id = j_str(content, "roomId");
  out.command = parse_listen_command(content);
  const nlohmann::json *user = &content;
  if (content.contains("userInfo") && content["userInfo"].is_object()) {
    user = &content["userInfo"];
  } else if (content.contains("user") && content["user"].is_object()) {
    user = &content["user"];
  }
  out.user.user_id = j_i64(*user, "userId");
  out.user.nickname = j_str(*user, "nickname");
  out.user.avatar_url = j_str(*user, "avatarUrl");
  if (content.contains("ignoreUserIds") &&
      content["ignoreUserIds"].is_array()) {
    for (const auto &id : content["ignoreUserIds"]) {
      const auto value = id_value(id);
      if (value > 0) {
        out.ignore_users.push_back(value);
      }
    }
  }
  return true;
}

Result<std::vector<AudioMatch>> CloudMusicClient::audio_fingerprint_match(
    std::string_view session_id, int duration_sec, std::string_view encoded_fp,
    int times) {
  nlohmann::json data;
  data["sessionId"] = session_id.empty()
                          ? crypto::random_string(16, "0123456789abcdef")
                          : std::string(session_id);
  data["algorithmCode"] = "shazam_v2";
  data["duration"] = duration_sec;
  data["rawdata"] = std::string(encoded_fp);
  data["times"] = times;
  data["decrypt"] = "1";

  const auto opts = make_endpoint_options("/api/music/audio/match", data.dump(),
                                          default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "audio_fingerprint_match"));
  const int code = j_int(doc, "code", -1);
  if (code != 200) {
    return make_error(Errc::ApiError,
                      j_str(doc, "message", "Audio match failed"), resp.body,
                      code);
  }

  std::vector<AudioMatch> matches;
  if (doc.contains("data") && doc["data"].is_object() &&
      doc["data"].contains("result") && doc["data"]["result"].is_array()) {
    for (const auto &item : doc["data"]["result"]) {
      if (!item.is_object() || !item.contains("song") ||
          !item["song"].is_object()) {
        continue;
      }
      AudioMatch match{};
      match.song = parse_music_detail(item["song"]);
      match.start_time_ms = j_i64(item, "startTime", 0);
      matches.push_back(std::move(match));
    }
  }
  return matches;
}

Result<std::vector<AudioMatch>>
CloudMusicClient::recognize_audio(std::span<const float> samples,
                                  std::string_view session_id, int times) {
  BMN_TRY_ASSIGN(const auto fingerprint,
                 audio::encode_audio_fingerprint(samples));
  const int seconds = std::max(
      1, static_cast<int>(samples.size() / audio::kFingerprintSampleRate));
  return audio_fingerprint_match(session_id, seconds, fingerprint, times);
}

Result<PrivateMsgListResult>
CloudMusicClient::get_private_messages(int limit, int offset) {
  nlohmann::json data;
  data["offset"] = offset;
  data["limit"] = limit;
  data["total"] = true;

  const auto opts = make_endpoint_options("/api/msg/private/users", data.dump(),
                                          default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_private_messages"));

  PrivateMsgListResult out{};
  out.code = j_int(doc, "code", -1);
  out.more = j_bool(doc, "more", false);
  out.unread_count = j_int(doc, "newMsgCount", 0);
  if (doc.contains("msgs") && doc["msgs"].is_array()) {
    for (const auto &m : doc["msgs"]) {
      if (!m.is_object()) {
        continue;
      }
      PrivateMsgConversation conv{};
      conv.last_msg_time = j_i64(m, "lastMsgTime", 0);
      conv.last_msg = j_str(m, "lastMsg");
      conv.new_msg_count = j_int(m, "newMsgCount", 0);
      conv.last = parse_private_msg(conv.last_msg);
      if (m.contains("fromUser") && m["fromUser"].is_object()) {
        conv.from_user = parse_user_info(m["fromUser"]);
      }
      out.conversations.push_back(std::move(conv));
    }
  }
  return out;
}

Result<bool>
CloudMusicClient::send_private_text(std::span<const std::int64_t> user_ids,
                                    std::string_view msg) {
  nlohmann::json arr = nlohmann::json::array();
  for (std::int64_t id : user_ids) {
    arr.push_back(id);
  }
  nlohmann::json data;
  data["type"] = "text";
  data["msg"] = std::string(msg);
  data["userIds"] = arr.dump();

  const auto opts = make_endpoint_options("/api/msg/private/send", data.dump(),
                                          default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "send_private_text"));
  return j_int(doc, "code", -1) == 200;
}

Result<PrivateMsgHistoryResult>
CloudMusicClient::get_private_message_history(std::int64_t uid, int limit,
                                              std::int64_t before_time) {
  nlohmann::json data;
  data["userId"] = uid;
  data["limit"] = limit;
  data["time"] = before_time > 0 ? before_time : -1;
  data["total"] = "true";

  const auto opts = make_endpoint_options("/api/msg/private/history",
                                          data.dump(), default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_private_message_history"));

  PrivateMsgHistoryResult out{};
  out.code = j_int(doc, "code", -1);
  out.more = j_bool(doc, "more", false);
  out.is_artist = j_bool(doc, "isArtist", false);
  out.is_subed = j_bool(doc, "isSubed", false);
  if (doc.contains("msgs") && doc["msgs"].is_array()) {
    for (const auto &m : doc["msgs"]) {
      if (!m.is_object()) {
        continue;
      }
      PrivateMsgItem item{};
      item.id = j_i64(m, "id", 0);
      item.time = j_i64(m, "time", 0);
      if (m.contains("fromUser") && m["fromUser"].is_object()) {
        item.from_user = parse_user_info(m["fromUser"]);
      }
      if (m.contains("toUser") && m["toUser"].is_object()) {
        item.to_user = parse_user_info(m["toUser"]);
      }
      item.msg_json = j_str(m, "msg");
      if (!item.msg_json.empty()) {
        item.content = parse_private_msg(item.msg_json);
        item.text = item.content.text;
      }
      out.messages.push_back(std::move(item));
    }
  }
  return out;
}

Result<bool>
CloudMusicClient::send_private_song(std::span<const std::int64_t> user_ids,
                                    std::int64_t song_id,
                                    std::string_view msg) {
  nlohmann::json arr = nlohmann::json::array();
  for (std::int64_t id : user_ids) {
    arr.push_back(id);
  }
  nlohmann::json data;
  data["type"] = "song";
  data["id"] = song_id;
  data["msg"] = std::string(msg);
  data["userIds"] = arr.dump();

  const auto opts = make_endpoint_options("/api/msg/private/send", data.dump(),
                                          default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "send_private_song"));
  return j_int(doc, "code", -1) == 200;
}

Result<bool>
CloudMusicClient::send_private_playlist(std::span<const std::int64_t> user_ids,
                                        std::int64_t playlist_id,
                                        std::string_view msg) {
  nlohmann::json arr = nlohmann::json::array();
  for (std::int64_t id : user_ids) {
    arr.push_back(id);
  }
  nlohmann::json data;
  data["type"] = "playlist";
  data["id"] = playlist_id;
  data["msg"] = std::string(msg);
  data["userIds"] = arr.dump();

  const auto opts = make_endpoint_options("/api/msg/private/send", data.dump(),
                                          default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "send_private_playlist"));
  return j_int(doc, "code", -1) == 200;
}

Result<bool>
CloudMusicClient::send_private_album(std::span<const std::int64_t> user_ids,
                                     std::int64_t album_id,
                                     std::string_view msg) {
  nlohmann::json arr = nlohmann::json::array();
  for (std::int64_t id : user_ids) {
    arr.push_back(id);
  }
  nlohmann::json data;
  data["type"] = "album";
  data["id"] = album_id;
  data["msg"] = std::string(msg);
  data["userIds"] = arr.dump();

  const auto opts = make_endpoint_options("/api/msg/private/send", data.dump(),
                                          default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "send_private_album"));
  return j_int(doc, "code", -1) == 200;
}

Result<MsgCommentListResult>
CloudMusicClient::get_msg_comments(std::int64_t uid, int limit,
                                   std::int64_t before_time) {
  nlohmann::json data;
  data["uid"] = uid;
  data["limit"] = limit;
  data["beforeTime"] = before_time;
  data["total"] = "true";

  const auto opts =
      make_endpoint_options("/api/v1/user/comments/" + std::to_string(uid),
                            data.dump(), default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "get_msg_comments"));

  MsgCommentListResult out{};
  out.code = j_int(doc, "code", -1);
  out.total = j_i64(doc, "total", 0);
  out.more = j_bool(doc, "more", false);
  if (doc.contains("comments") && doc["comments"].is_array()) {
    for (const auto &c : doc["comments"]) {
      if (!c.is_object()) {
        continue;
      }
      MsgCommentItem item{};
      item.comment_id = j_i64(c, "commentId", 0);
      item.parent_comment_id = j_i64(c, "parentCommentId", 0);
      item.combine_id = j_str(c, "combindId");
      item.thread_id = j_str(c, "threadId");
      item.content = j_str(c, "content");
      item.be_replied_content = j_str(c, "beRepliedContent");
      item.resource_json = j_str(c, "resourceJson");
      item.time = j_i64(c, "time", 0);
      item.resource_type = j_int(c, "resourceType", 0);
      item.liked = j_bool(c, "liked", false);
      if (!item.resource_json.empty()) {
        const auto res =
            nlohmann::json::parse(item.resource_json, nullptr, false);
        if (!res.is_discarded() && res.is_object()) {
          item.resource_id = j_i64(res, "id", 0);
          item.resource_name = j_str(res, "name");
          item.resource_cover = j_str(res, "imgUrl");
        }
      }
      if (c.contains("user") && c["user"].is_object()) {
        item.user = parse_user_info(c["user"]);
      }
      if (c.contains("beRepliedUser") && c["beRepliedUser"].is_object()) {
        item.be_replied_user = parse_user_info(c["beRepliedUser"]);
      }
      out.comments.push_back(std::move(item));
    }
  }
  return out;
}

Result<MsgForwardListResult> CloudMusicClient::get_msg_forwards(int limit,
                                                                int offset) {
  nlohmann::json data;
  data["offset"] = offset;
  data["limit"] = limit;
  data["total"] = "true";

  const auto opts = make_endpoint_options("/api/forwards/get", data.dump(),
                                          default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "get_msg_forwards"));

  MsgForwardListResult out{};
  out.code = j_int(doc, "code", 200);
  out.new_count = j_int(doc, "newCount", 0);
  out.last_time = j_i64(doc, "lasttime", 0);
  out.more = j_bool(doc, "more", false);
  if (doc.contains("forwards") && doc["forwards"].is_array()) {
    for (const auto &f : doc["forwards"]) {
      if (!f.is_object()) {
        continue;
      }
      MsgForwardItem item{};
      item.id = j_i64(f, "id", 0);
      item.time = j_i64(f, "time", 0);
      item.user_id = j_i64(f, "userId", 0);
      item.type = j_int(f, "type", 0);
      item.resource_exist = j_bool(f, "resourceExist", true);
      item.json_payload = j_str(f, "json");
      if (item.json_payload.empty() && f.contains("uf") &&
          f["uf"].is_object()) {
        item.json_payload = j_str(f["uf"], "json");
        if (item.id == 0) {
          item.id = j_i64(f["uf"], "id", 0);
        }
        if (item.time == 0) {
          item.time = j_i64(f["uf"], "time", 0);
        }
      }
      if (!item.json_payload.empty()) {
        const auto inner =
            nlohmann::json::parse(item.json_payload, nullptr, false);
        if (!inner.is_discarded() && inner.is_object()) {
          item.thread_id = j_str(inner, "threadId");
          item.comment_content = j_str(inner, "content", j_str(inner, "msg"));
          if (inner.contains("comment") && inner["comment"].is_object()) {
            if (item.comment_content.empty()) {
              item.comment_content = j_str(inner["comment"], "content");
            }
            if (inner["comment"].contains("user") &&
                inner["comment"]["user"].is_object()) {
              item.from_user = parse_user_info(inner["comment"]["user"]);
            }
          } else if (inner.contains("user") && inner["user"].is_object()) {
            item.from_user = parse_user_info(inner["user"]);
          }
          if (inner.contains("resource") && inner["resource"].is_object()) {
            const auto &res = inner["resource"];
            item.resource_name = j_str(res, "name", j_str(res, "title"));
            item.resource_id = j_i64(res, "id", 0);
            item.resource_cover =
                j_str(res, "picUrl",
                      j_str(res, "coverImgUrl", j_str(res, "coverUrl")));
            if (item.resource_cover.empty() && res.contains("album") &&
                res["album"].is_object()) {
              item.resource_cover = j_str(res["album"], "picUrl");
            }
            if (res.contains("artists") && res["artists"].is_array()) {
              for (const auto &artist : res["artists"]) {
                const std::string name = j_str(artist, "name");
                if (name.empty()) {
                  continue;
                }
                if (!item.resource_detail.empty()) {
                  item.resource_detail += " / ";
                }
                item.resource_detail += name;
              }
            }
          }
          item.resource_type = j_int(inner, "resourceType", 0);
          if (item.thread_id.empty() && inner.contains("comment") &&
              inner["comment"].is_object()) {
            item.thread_id = j_str(inner["comment"], "threadId");
          }
        }
      }
      out.forwards.push_back(std::move(item));
    }
  }
  return out;
}

namespace {

const nlohmann::json *object_at(const nlohmann::json &node, const char *key) {
  const auto found = node.find(key);
  return found != node.end() && found->is_object() ? &*found : nullptr;
}

void fill_notice_target(const nlohmann::json &inner, MsgNoticeItem &item) {
  if (const auto *p = object_at(inner, "playlist")) {
    item.target_id = j_i64(*p, "id", 0);
    item.target_name = j_str(*p, "name");
    item.target_cover = j_str(*p, "coverImgUrl");
  } else if (const auto *c = object_at(inner, "comment")) {
    item.target_id = j_i64(*c, "commentId", 0);
    item.target_name = j_str(*c, "content");
    item.thread_id = j_str(*c, "threadId");
  } else if (const auto *t = object_at(inner, "track")) {
    item.target_id = j_i64(*t, "id", 0);
    if (const auto *info = object_at(*t, "info")) {
      item.thread_id = j_str(*info, "threadId");
    }
    const auto body = nlohmann::json::parse(j_str(*t, "json"), nullptr, false);
    if (!body.is_discarded() && body.is_object()) {
      item.target_name = j_str(body, "msg");
      if (const auto *song = object_at(body, "song")) {
        if (item.target_name.empty()) {
          item.target_name = j_str(*song, "name");
        }
        if (const auto *album = object_at(*song, "album")) {
          item.target_cover = j_str(*album, "picUrl");
        }
      }
    }
  } else if (const auto *g = object_at(inner, "program")) {
    item.target_id = j_i64(*g, "id", 0);
    item.target_name = j_str(*g, "name");
    item.target_cover = j_str(*g, "coverUrl");
    item.thread_id = j_str(*g, "commentThreadId");
  } else if (const auto *r = object_at(inner, "djRadio")) {
    item.target_id = j_i64(*r, "id", 0);
    item.target_name = j_str(*r, "name");
    item.target_cover = j_str(*r, "picUrl");
  } else if (const auto *n = object_at(inner, "generalNotice")) {
    item.action = j_str(*n, "actionDesc");
    item.target_name = j_str(*n, "content");
  }
}

}

Result<MsgNoticeListResult>
CloudMusicClient::get_msg_notices(int limit, std::int64_t last_time) {
  nlohmann::json data;
  data["limit"] = limit;
  data["time"] = last_time;

  const auto opts = make_endpoint_options("/api/msg/notices", data.dump(),
                                          default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "get_msg_notices"));

  MsgNoticeListResult out{};
  out.code = j_int(doc, "code", 200);
  out.more = j_bool(doc, "more", false);
  out.last_time = j_i64(doc, "lastTime", 0);
  if (doc.contains("notices") && doc["notices"].is_array()) {
    for (const auto &n : doc["notices"]) {
      if (!n.is_object()) {
        continue;
      }
      MsgNoticeItem item{};
      item.id = j_i64(n, "id", 0);
      item.user_id = j_i64(n, "userId", 0);
      item.time = j_i64(n, "time", 0);
      item.type = j_int(n, "type", 0);
      item.queued = j_bool(n, "queued", false);
      item.push_msg = j_str(n, "pushMsg");
      item.notice_json = j_str(n, "notice");
      const auto inner =
          nlohmann::json::parse(item.notice_json, nullptr, false);
      if (!inner.is_discarded() && inner.is_object()) {
        item.kind = j_int(inner, "type", 0);
        if (inner.contains("user") && inner["user"].is_object()) {
          item.actor = parse_user_info(inner["user"]);
        }
        fill_notice_target(inner, item);
      }
      out.notices.push_back(std::move(item));
    }
  }
  return out;
}

Result<MsgUnreadCountResult> CloudMusicClient::get_msg_unread_count() {
  const auto opts =
      make_endpoint_options("/api/pl/count", "{}", default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_msg_unread_count"));

  MsgUnreadCountResult out{};
  out.code = j_int(doc, "code", -1);
  out.msg = j_int(doc, "msg", 0);
  out.comment = j_int(doc, "comment", 0);
  out.total_comment = j_int(doc, "totalComment", 0);
  out.forward = j_int(doc, "forward", 0);
  out.notice = j_int(doc, "notice", 0);
  out.follow = j_int(doc, "follow", 0);
  out.event = j_int(doc, "event", 0);
  out.push_msg = j_str(doc, "pushMsg");
  out.raw_json = resp.body;
  return out;
}

Result<std::string>
CloudMusicClient::get_notifications(int limit, std::int64_t last_time) {
  nlohmann::json data;
  data["limit"] = limit;
  data["time"] = last_time;

  const auto opts = make_endpoint_options("/api/msg/notices", data.dump(),
                                          default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  return resp.body;
}

namespace {

constexpr std::string_view kSmartEffectLink =
    "https://d2.music.126.net/dmusic/obj/w5zCg8OAw6HDjzjDgMK_/62216307145/3eff/"
    "0421/151f/54952e98082a1f745f7771414e98cb95.ncae";
constexpr std::string_view kSmartEffectMd5 = "54952e98082a1f745f7771414e98cb95";

int sound_effect_interests_type(std::int64_t effect_id) {
  return effect_id >= 200 && effect_id <= 202 ? 116 : 127;
}

SoundEffectPermit parse_sound_effect_permit(const nlohmann::json &auth) {
  SoundEffectPermit out{};
  out.vip_type = j_int(auth, "interestsVipType", 0);
  if (auth.is_object() && auth.contains("authResult")) {
    const auto &result = auth["authResult"];
    out.can_use = j_bool(result, "canUse", false);
    out.use_type = j_int(result, "canUseType", 0);
  }
  return out;
}

}

Result<std::vector<SoundEffectInfo>> CloudMusicClient::get_sound_effects() {
  std::vector<SoundEffectInfo> out;
  for (const int expose_type : {5, 6, 7}) {
    nlohmann::json data;
    data["exposeType"] = expose_type;
    const auto opts = make_endpoint_options("/api/usertool/sound/queryAllSound",
                                            data.dump(), default_crypto_);
    BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
    BMN_TRY_ASSIGN(const auto doc,
                   parse_response_json(resp, "get_sound_effects"));
    const int code = j_int(doc, "code", -1);
    if (code != 200 || !doc.contains("data") || !doc["data"].is_array()) {
      return make_error(Errc::ApiError,
                        j_str(doc, "msg", "Failed to fetch sound effects"),
                        resp.body, code);
    }
    for (const auto &item : doc["data"]) {
      SoundEffectInfo effect{};
      effect.id = j_i64(item, "id");
      effect.name = j_str(item, "name");
      effect.description = j_str(item, "subTitle");
      effect.brief = j_str(item, "exposeDescText", effect.description);
      effect.dark_image = j_str(item, "darkImg");
      effect.light_image = j_str(item, "lightImg");
      effect.featured = expose_type != 7;
      if (item.is_object() && item.contains("soundMaterialList") &&
          item["soundMaterialList"].is_array() &&
          !item["soundMaterialList"].empty()) {
        const auto &material = item["soundMaterialList"][0];
        effect.link = j_str(material, "link");
        effect.md5 = j_str(material, "md5");
      }
      if (item.is_object() && item.contains("vipAuthRespItem")) {
        const auto permit = parse_sound_effect_permit(item["vipAuthRespItem"]);
        effect.vip_type = permit.vip_type;
        effect.can_use = permit.can_use;
      }
      if (effect.id == 200 && effect.link.empty()) {
        effect.link = kSmartEffectLink;
        effect.md5 = kSmartEffectMd5;
      }
      const bool known =
          std::any_of(out.begin(), out.end(),
                      [&](const auto &other) { return other.id == effect.id; });
      if (effect.id > 0 && !effect.name.empty() && !known) {
        out.push_back(std::move(effect));
      }
    }
  }
  return out;
}

Result<SoundEffectPermit>
CloudMusicClient::check_sound_effect(std::int64_t effect_id) {
  const int type = sound_effect_interests_type(effect_id);
  nlohmann::json query;
  query["interestsMap"][std::to_string(type)] =
      nlohmann::json::array({effect_id});
  nlohmann::json data;
  data["queryInfo"] = query.dump();
  const auto opts = make_endpoint_options(
      "/api/vipauth/app/interests/auth/query", data.dump(), default_crypto_);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "check_sound_effect"));
  const int code = j_int(doc, "code", -1);
  if (code == 200 && doc.contains("data") && doc["data"].is_array()) {
    for (const auto &item : doc["data"]) {
      if (j_i64(item, "interestsId") == effect_id &&
          item.contains("authResp")) {
        return parse_sound_effect_permit(item["authResp"]);
      }
    }
  }
  return make_error(Errc::ApiError,
                    j_str(doc, "message", "Sound effect check failed"),
                    resp.body, code);
}

Result<bool>
CloudMusicClient::register_sound_effect_use(std::int64_t effect_id) {
  nlohmann::json data;
  data["interestsType"] = sound_effect_interests_type(effect_id);
  data["interestsId"] = effect_id;
  data["type"] = 0;
  const auto opts = make_endpoint_options("/api/vipauth/app/interests/auth/set",
                                          data.dump(), default_crypto_);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "register_sound_effect_use"));
  const int code = j_int(doc, "code", -1);
  if (code != 200) {
    return make_error(Errc::ApiError,
                      j_str(doc, "message", "Sound effect register failed"),
                      resp.body, code);
  }
  return true;
}

Result<std::vector<std::uint8_t>>
CloudMusicClient::download_sound_effect(const SoundEffectInfo &effect) {
  if (effect.link.empty()) {
    return make_error(Errc::NotFound, "Sound effect has no file");
  }
  BMN_TRY_ASSIGN(auto resp, http_.raw_request(
                                HttpMethod::Get, effect.link, {},
                                {{"User-Agent", HttpClient::choose_user_agent(
                                                    UserAgentType::Client)}}));
  if (resp.status_code != 200 || resp.raw_bytes.empty()) {
    return make_error(Errc::HttpStatusError, "Sound effect download failed", {},
                      resp.status_code);
  }
  std::string expected = effect.md5;
  std::transform(expected.begin(), expected.end(), expected.begin(),
                 [](unsigned char c) {
                   return static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
                 });
  if (!expected.empty() && crypto::md5_hex(resp.raw_bytes) != expected) {
    return make_error(Errc::EncodingFailure, "Sound effect file is damaged");
  }
  return std::move(resp.raw_bytes);
}

Result<std::string>
CloudMusicClient::get_smart_sound_key(std::int64_t song_id) {
  nlohmann::json data;
  data["songId"] = song_id;
  const auto opts = make_endpoint_options("/api/usertool/smart/sound/get",
                                          data.dump(), default_crypto_);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_smart_sound_key"));
  const int code = j_int(doc, "code", -1);
  if (code != 200) {
    return make_error(Errc::ApiError,
                      j_str(doc, "msg", "Smart sound request failed"),
                      resp.body, code);
  }
  if (doc.contains("data") && doc["data"].is_object()) {
    return j_str(doc["data"], "soundKey");
  }
  return std::string{};
}

Result<SoundEffectInfo>
CloudMusicClient::get_master_sound_effect(std::int64_t song_id) {
  nlohmann::json data;
  data["songIds"] = nlohmann::json::array({song_id});
  const auto opts = make_endpoint_options(
      "/api/vip-rights/svip/sound/effect/get", data.dump(), default_crypto_);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_master_sound_effect"));
  const int code = j_int(doc, "code", -1);
  if (code != 200) {
    return make_error(Errc::ApiError,
                      j_str(doc, "message", "Master sound request failed"),
                      resp.body, code);
  }
  SoundEffectInfo out{};
  out.id = song_id;
  if (doc.contains("data") && doc["data"].is_array() && !doc["data"].empty()) {
    const auto &item = doc["data"][0];
    out.name = j_str(item, "baseName");
    out.brief = j_str(item, "shortText");
    out.description = j_str(item, "longText");
    if (item.is_object() && item.contains("effect")) {
      out.link = j_str(item["effect"], "url");
      out.md5 = j_str(item["effect"], "md5");
    }
  }
  return out;
}

Result<MasterSoundMaterial> CloudMusicClient::get_master_sound_material() {
  const auto load = [this](const char *link,
                           const char *md5) -> Result<std::string> {
    SoundEffectInfo file{};
    file.link = link;
    file.md5 = md5;
    BMN_TRY_ASSIGN(const auto data, download_sound_effect(file));
    BMN_TRY_ASSIGN(const auto decoded, audio::decode_effect_file(data));
    return std::string(decoded.data.begin(), decoded.data.end());
  };
  MasterSoundMaterial out{};
  BMN_TRY_ASSIGN(
      out.base,
      load("https://d2.music.126.net/dmusic/obj/w5zCg8OAw6HDjzjDgMK_/"
           "62585077490/d304/ad18/501b/a94beb00c4a298aafb55d76cce1f491b.data"
           "?download=effect_master_ncae_20250915",
           "a94beb00c4a298aafb55d76cce1f491b"));
  BMN_TRY_ASSIGN(
      out.options,
      load("https://d2.music.126.net/dmusic/obj/w5zCg8OAw6HDjzjDgMK_/"
           "62316193532/981d/97b6/8e40/d79417b1e6a0c01144b874dfd87359fa.data"
           "?download=effect_diy_ncae",
           "d79417b1e6a0c01144b874dfd87359fa"));
  return out;
}

Result<std::string>
CloudMusicClient::get_emotion_features(std::int64_t song_id) {
  nlohmann::json data;
  data["songIds"] = nlohmann::json::array({song_id});
  const auto opts = make_endpoint_options(
      "/api/vip-rights/emotion/audio/effect/get", data.dump(), default_crypto_);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_emotion_features"));
  const int code = j_int(doc, "code", -1);
  if (code != 200) {
    return make_error(Errc::ApiError,
                      j_str(doc, "message", "Emotion sound request failed"),
                      resp.body, code);
  }
  if (doc.contains("data") && doc["data"].is_array() && !doc["data"].empty() &&
      doc["data"][0].is_object()) {
    return doc["data"][0].dump();
  }
  return std::string{};
}

}
