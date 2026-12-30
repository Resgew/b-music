#include "json_helpers.hpp"

#include <core/client/client.hpp>

namespace b_music_base_ncm {

namespace {

using namespace detail;

int comment_server_resource_type(CommentResourceType type) noexcept {
  switch (type) {
  case CommentResourceType::Song:
    return 4;
  case CommentResourceType::Mv:
    return 5;
  case CommentResourceType::Playlist:
    return 0;
  case CommentResourceType::Album:
    return 3;
  case CommentResourceType::DjProgram:
    return 1;
  case CommentResourceType::Video:
    return 62;
  case CommentResourceType::Event:
    return 2;
  case CommentResourceType::DjRadio:
    return 14;
  }
  return 4;
}

}

Result<PlaylistSummary>
CloudMusicClient::create_playlist(std::string_view name, bool privacy,
                                  std::string_view type) {
  nlohmann::json data;
  data["name"] = std::string(name);
  data["privacy"] = privacy ? "10" : "0";
  data["type"] = std::string(type);

  const auto opts = make_endpoint_options("/api/playlist/create", data.dump(),
                                          default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "create_playlist"));

  const int code = j_int(doc, "code", -1);
  if (code != 200 || !doc.contains("playlist") ||
      !doc["playlist"].is_object()) {
    return make_error(Errc::ApiError,
                      j_str(doc, "message", "Failed to create playlist"),
                      resp.body, code);
  }
  return parse_playlist_summary(doc["playlist"]);
}

Result<bool>
CloudMusicClient::delete_playlists(std::span<const std::int64_t> playlist_ids) {
  nlohmann::json arr = nlohmann::json::array();
  for (std::int64_t id : playlist_ids) {
    arr.push_back(id);
  }
  nlohmann::json data;
  data["ids"] = arr.dump();

  const auto opts = make_endpoint_options("/api/playlist/remove", data.dump(),
                                          default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "delete_playlists"));
  return j_int(doc, "code", -1) == 200;
}

Result<bool> CloudMusicClient::subscribe_playlist(std::int64_t playlist_id,
                                                  bool subscribe) {
  nlohmann::json data;
  data["id"] = playlist_id;

  const std::string path =
      subscribe ? "/api/playlist/subscribe" : "/api/playlist/unsubscribe";
  const auto opts =
      make_endpoint_options(path, data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "subscribe_playlist"));
  return j_int(doc, "code", -1) == 200;
}

Result<bool>
CloudMusicClient::update_playlist(std::int64_t playlist_id,
                                  std::string_view name, std::string_view desc,
                                  std::span<const std::string> tags) {
  std::string joined_tags;
  for (std::size_t i = 0; i < tags.size(); ++i) {
    if (i > 0) {
      joined_tags.push_back(';');
    }
    joined_tags += tags[i];
  }

  nlohmann::json name_req;
  name_req["id"] = playlist_id;
  name_req["name"] = std::string(name);

  nlohmann::json desc_req;
  desc_req["id"] = playlist_id;
  desc_req["desc"] = std::string(desc);

  nlohmann::json tags_req;
  tags_req["id"] = playlist_id;
  tags_req["tags"] = joined_tags;

  nlohmann::json batch_obj;
  batch_obj["/api/playlist/update/name"] = name_req.dump();
  batch_obj["/api/playlist/desc/update"] = desc_req.dump();
  batch_obj["/api/playlist/tags/update"] = tags_req.dump();

  BMN_TRY_ASSIGN(const auto res_str, batch(batch_obj.dump()));
  const auto doc = nlohmann::json::parse(res_str, nullptr, false);
  if (doc.is_discarded() || !doc.is_object()) {
    return make_error(Errc::JsonParseError, "Invalid update_playlist response");
  }
  return j_int(doc, "code", -1) == 200;
}

Result<bool> CloudMusicClient::make_playlist_public(std::int64_t playlist_id) {
  nlohmann::json data;
  data["id"] = playlist_id;
  data["privacy"] = 0;

  const auto opts = make_endpoint_options("/api/playlist/update/privacy",
                                          data.dump(), default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "make_playlist_public"));
  const int code = j_int(doc, "code", -1);
  if (code != 200) {
    return make_error(Errc::ApiError,
                      j_str(doc, "message", "Failed to make playlist public"),
                      resp.body, code);
  }
  return true;
}

Result<bool> CloudMusicClient::update_playlist_order(
    std::span<const std::int64_t> playlist_ids) {
  nlohmann::json arr = nlohmann::json::array();
  for (std::int64_t id : playlist_ids) {
    arr.push_back(id);
  }
  nlohmann::json data;
  data["ids"] = arr.dump();

  const auto opts = make_endpoint_options("/api/playlist/order/update",
                                          data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "update_playlist_order"));
  return j_int(doc, "code", -1) == 200;
}

Result<bool> CloudMusicClient::update_playlist_track_order(
    std::int64_t playlist_id, std::span<const std::int64_t> track_ids) {
  nlohmann::json arr = nlohmann::json::array();
  for (std::int64_t id : track_ids) {
    arr.push_back(id);
  }
  nlohmann::json data;
  data["pid"] = playlist_id;
  data["trackIds"] = arr.dump();
  data["op"] = "update";

  const auto opts = make_endpoint_options("/api/v1/playlist/manipulate/tracks",
                                          data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "update_playlist_track_order"));
  return j_int(doc, "code", -1) == 200;
}

Result<PlaylistCatalogueResult> CloudMusicClient::get_playlist_categories() {
  const auto opts = make_endpoint_options("/api/playlist/catalogue", "{}",
                                          default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_playlist_categories"));

  PlaylistCatalogueResult out{};
  out.code = j_int(doc, "code", -1);
  if (doc.contains("all") && doc["all"].is_object()) {
    out.all_name = j_str(doc["all"], "name");
  }
  if (doc.contains("categories") && doc["categories"].is_object()) {
    for (auto it = doc["categories"].begin(); it != doc["categories"].end();
         ++it) {
      if (it.value().is_string()) {
        out.category_groups.push_back(it.value().get<std::string>());
      }
    }
  }
  if (doc.contains("sub") && doc["sub"].is_array()) {
    for (const auto &s : doc["sub"]) {
      if (!s.is_object()) {
        continue;
      }
      PlaylistCategory cat{};
      cat.name = j_str(s, "name");
      cat.category = j_int(s, "category", 0);
      cat.hot = j_bool(s, "hot", false);
      out.categories.push_back(std::move(cat));
    }
  }
  return out;
}

Result<PlaylistListResult> CloudMusicClient::get_top_playlists(
    std::string_view cat, std::string_view order, int limit, int offset) {
  nlohmann::json data;
  data["cat"] = std::string(cat);
  data["order"] = std::string(order);
  data["limit"] = limit;
  data["offset"] = offset;
  data["total"] = true;

  const auto opts = make_endpoint_options("/api/playlist/list", data.dump(),
                                          default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_top_playlists"));

  PlaylistListResult out{};
  out.code = j_int(doc, "code", -1);
  out.total = j_int(doc, "total", 0);
  out.more = j_bool(doc, "more", false);
  if (doc.contains("playlists") && doc["playlists"].is_array()) {
    for (const auto &p : doc["playlists"]) {
      out.playlists.push_back(parse_playlist_summary(p));
    }
  }
  return out;
}

Result<PlaylistListResult>
CloudMusicClient::get_highquality_playlists(std::string_view cat, int limit,
                                            std::int64_t last_time) {
  nlohmann::json data;
  data["cat"] = std::string(cat);
  data["limit"] = limit;
  data["lasttime"] = last_time;
  data["total"] = true;

  const auto opts = make_endpoint_options("/api/playlist/highquality/list",
                                          data.dump(), default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_highquality_playlists"));

  PlaylistListResult out{};
  out.code = j_int(doc, "code", -1);
  out.total = j_int(doc, "total", 0);
  out.more = j_bool(doc, "more", false);
  out.last_time = j_i64(doc, "lasttime", 0);
  if (doc.contains("playlists") && doc["playlists"].is_array()) {
    for (const auto &p : doc["playlists"]) {
      out.playlists.push_back(parse_playlist_summary(p));
    }
  }
  return out;
}

Result<ArtistDetailResult>
CloudMusicClient::get_artist_detail(std::int64_t artist_id) {
  nlohmann::json data;
  data["id"] = artist_id;

  const auto opts = make_endpoint_options("/api/artist/head/info/get",
                                          data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_artist_detail"));

  ArtistDetailResult out{};
  out.code = j_int(doc, "code", -1);
  if (doc.contains("data") && doc["data"].is_object()) {
    const auto &d = doc["data"];
    out.video_count = j_int(d, "videoCount", 0);
    if (d.contains("identify") && d["identify"].is_object()) {
      out.identify_desc = j_str(d["identify"], "imageDesc");
    }
    if (d.contains("artist") && d["artist"].is_object()) {
      out.artist = parse_artist_brief(d["artist"]);
      out.brief_desc = j_str(d["artist"], "briefDesc");
      out.cover_url = j_str(d["artist"], "cover");
    }
    if (d.contains("user") && d["user"].is_object()) {
      out.user_id = j_i64(d["user"], "userId", 0);
    }
  }
  return out;
}

Result<ArtistSongsResult> CloudMusicClient::get_artist_songs(
    std::int64_t artist_id, std::string_view order, int limit, int offset) {
  nlohmann::json data;
  data["id"] = artist_id;
  data["private_cloud"] = "true";
  data["work_type"] = 1;
  data["order"] = std::string(order);
  data["offset"] = offset;
  data["limit"] = limit;

  const auto opts = make_endpoint_options("/api/v1/artist/songs", data.dump(),
                                          default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "get_artist_songs"));

  ArtistSongsResult out{};
  out.code = j_int(doc, "code", -1);
  out.is_success = (out.code == 200);
  out.more = j_bool(doc, "more", false);
  out.total = j_int(doc, "total", 0);
  if (doc.contains("songs") && doc["songs"].is_array()) {
    for (const auto &s : doc["songs"]) {
      out.songs.push_back(parse_music_detail(s));
    }
  }
  return out;
}

Result<ArtistAlbumsResult>
CloudMusicClient::get_artist_albums(std::int64_t artist_id, int limit,
                                    int offset) {
  nlohmann::json data;
  data["limit"] = limit;
  data["offset"] = offset;
  data["total"] = true;

  const auto opts =
      make_endpoint_options("/api/artist/albums/" + std::to_string(artist_id),
                            data.dump(), default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_artist_albums"));

  ArtistAlbumsResult out{};
  out.code = j_int(doc, "code", -1);
  out.has_more = j_bool(doc, "more", false);
  if (doc.contains("artist") && doc["artist"].is_object()) {
    out.artist = parse_artist_brief(doc["artist"]);
  }
  if (doc.contains("hotAlbums") && doc["hotAlbums"].is_array()) {
    for (const auto &al : doc["hotAlbums"]) {
      out.albums.push_back(parse_album_brief(al));
    }
  }
  return out;
}

Result<std::vector<MvBrief>>
CloudMusicClient::get_artist_mvs(std::int64_t artist_id, int limit,
                                 int offset) {
  nlohmann::json data;
  data["artistId"] = artist_id;
  data["limit"] = limit;
  data["offset"] = offset;
  data["total"] = true;

  const auto opts = make_endpoint_options("/api/artist/mvs", data.dump(),
                                          default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "get_artist_mvs"));

  std::vector<MvBrief> mvs;
  if (doc.contains("mvs") && doc["mvs"].is_array()) {
    for (const auto &m : doc["mvs"]) {
      mvs.push_back(parse_mv_brief(m));
    }
  }
  return mvs;
}

Result<bool> CloudMusicClient::get_artist_followed(std::int64_t artist_id) {
  nlohmann::json data;
  data["id"] = artist_id;

  const auto opts = make_endpoint_options("/api/artist/detail/dynamic",
                                          data.dump(), default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_artist_followed"));
  return j_bool(doc, "followed", false);
}

Result<bool> CloudMusicClient::subscribe_artist(std::int64_t artist_id,
                                                bool subscribe) {
  nlohmann::json data;
  data["artistId"] = artist_id;
  data["artistIds"] = "[" + std::to_string(artist_id) + "]";

  const std::string path = subscribe ? "/api/artist/sub" : "/api/artist/unsub";
  const auto opts =
      make_endpoint_options(path, data.dump(), default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "subscribe_artist"));
  return j_int(doc, "code", -1) == 200;
}

Result<std::vector<ArtistBrief>>
CloudMusicClient::get_subscribed_artists(int limit, int offset) {
  nlohmann::json data;
  data["limit"] = limit;
  data["offset"] = offset;
  data["total"] = true;

  const auto opts = make_endpoint_options("/api/artist/sublist", data.dump(),
                                          default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_subscribed_artists"));

  std::vector<ArtistBrief> out;
  if (doc.contains("data") && doc["data"].is_array()) {
    for (const auto &a : doc["data"]) {
      out.push_back(parse_artist_brief(a));
    }
  }
  return out;
}

Result<AlbumListResult>
CloudMusicClient::get_new_albums(std::string_view area, int limit, int offset) {
  nlohmann::json data;
  data["area"] = std::string(area);
  data["limit"] = limit;
  data["offset"] = offset;
  data["total"] = true;

  const auto opts = make_endpoint_options("/api/album/new", data.dump(),
                                          default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "get_new_albums"));

  AlbumListResult out{};
  out.code = j_int(doc, "code", -1);
  out.total = j_int(doc, "total", 0);
  out.has_more = (offset + limit) < out.total;
  if (doc.contains("albums") && doc["albums"].is_array()) {
    for (const auto &al : doc["albums"]) {
      out.albums.push_back(parse_album_brief(al));
    }
  }
  return out;
}

Result<bool> CloudMusicClient::subscribe_album(std::int64_t album_id,
                                               bool subscribe) {
  nlohmann::json data;
  data["id"] = album_id;

  const std::string path = subscribe ? "/api/album/sub" : "/api/album/unsub";
  const auto opts =
      make_endpoint_options(path, data.dump(), default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "subscribe_album"));
  return j_int(doc, "code", -1) == 200;
}

Result<AlbumListResult> CloudMusicClient::get_subscribed_albums(int limit,
                                                                int offset) {
  nlohmann::json data;
  data["limit"] = limit;
  data["offset"] = offset;
  data["total"] = true;

  const auto opts = make_endpoint_options("/api/album/sublist", data.dump(),
                                          default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_subscribed_albums"));

  AlbumListResult out{};
  out.code = j_int(doc, "code", -1);
  out.total = j_int(doc, "count", 0);
  out.has_more = j_bool(doc, "hasMore", false);
  if (doc.contains("data") && doc["data"].is_array()) {
    for (const auto &al : doc["data"]) {
      out.albums.push_back(parse_album_brief(al));
    }
  }
  return out;
}

Result<TypedSearchResult>
CloudMusicClient::search_typed(std::string_view keywords, SearchType type,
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
    BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "search_typed"));

    TypedSearchResult out{};
    out.code = j_int(doc, "code", -1);
    out.type = type;
    out.raw_json = resp.body;
    if (out.code != 200) {
      return out;
    }
    out.songs = parse_search_song_page(doc, limit, offset, out.total_count,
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
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "search_typed"));

  TypedSearchResult out{};
  out.code = j_int(doc, "code", -1);
  out.type = type;
  out.raw_json = resp.body;
  if (out.code != 200 || !doc.contains("result") ||
      !doc["result"].is_object()) {
    return out;
  }

  const auto &res = doc["result"];
  if (res.contains("songs") && res["songs"].is_array()) {
    out.total_count = j_int(res, "songCount", 0);
    for (const auto &s : res["songs"]) {
      out.songs.push_back(parse_music_detail(s));
    }
  }
  if (res.contains("albums") && res["albums"].is_array()) {
    out.total_count = j_int(res, "albumCount", out.total_count);
    for (const auto &al : res["albums"]) {
      out.albums.push_back(parse_album_brief(al));
    }
  }
  if (res.contains("artists") && res["artists"].is_array()) {
    out.total_count = j_int(res, "artistCount", out.total_count);
    for (const auto &ar : res["artists"]) {
      out.artists.push_back(parse_artist_brief(ar));
    }
  }
  if (res.contains("playlists") && res["playlists"].is_array()) {
    out.total_count = j_int(res, "playlistCount", out.total_count);
    for (const auto &pl : res["playlists"]) {
      out.playlists.push_back(parse_playlist_summary(pl));
    }
  }
  if (res.contains("userprofiles") && res["userprofiles"].is_array()) {
    out.total_count = j_int(res, "userprofileCount", out.total_count);
    for (const auto &u : res["userprofiles"]) {
      out.users.push_back(parse_user_info(u));
    }
  }
  if (res.contains("mvs") && res["mvs"].is_array()) {
    out.total_count = j_int(res, "mvCount", out.total_count);
    for (const auto &m : res["mvs"]) {
      out.mvs.push_back(parse_mv_brief(m));
    }
  }
  if (res.contains("djRadios") && res["djRadios"].is_array()) {
    out.total_count = j_int(res, "djRadiosCount", out.total_count);
    for (const auto &dj : res["djRadios"]) {
      out.dj_radios.push_back(parse_dj_radio(dj));
    }
  }
  out.has_more = (offset + limit) < out.total_count;
  return out;
}

Result<std::vector<HotSearchItem>> CloudMusicClient::get_hot_search_list() {
  const auto opts = make_endpoint_options("/api/search/pc/chart/list", "{}",
                                          default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_hot_search_list"));

  std::vector<HotSearchItem> out;
  auto parse_hot_array = [&](const nlohmann::json &arr) {
    if (!arr.is_array()) {
      return;
    }
    for (const auto &el : arr) {
      if (!el.is_object()) {
        continue;
      }
      HotSearchItem item{};
      item.search_word = j_str(el, "searchWord", j_str(el, "toUserWord"));
      item.score = j_i64(el, "score", 0);
      item.content = j_str(el, "content");
      item.icon_url = j_str(el, "iconUrl");
      item.icon_type = j_int(el, "iconType", 0);
      if (!item.search_word.empty()) {
        out.push_back(std::move(item));
      }
    }
  };

  if (doc.contains("data") && doc["data"].is_object()) {
    const auto &d = doc["data"];
    std::string tab_id = "HOT_SEARCH_SONG#@#";
    if (d.contains("tabInfo") && d["tabInfo"].is_object() &&
        d["tabInfo"].contains("list") && d["tabInfo"]["list"].is_array() &&
        !d["tabInfo"]["list"].empty()) {
      bool has_song_tab = false;
      std::string first_id;
      for (const auto &t : d["tabInfo"]["list"]) {
        if (!t.is_object()) {
          continue;
        }
        const std::string tid = j_str(t, "id");
        if (first_id.empty() && !tid.empty()) {
          first_id = tid;
        }
        if (tid == tab_id) {
          has_song_tab = true;
          break;
        }
      }
      if (!has_song_tab && !first_id.empty()) {
        tab_id = std::move(first_id);
      }
    }
    if (d.contains("items") && d["items"].is_object()) {
      const auto &items = d["items"];
      if (items.contains(tab_id) && items[tab_id].is_array()) {
        parse_hot_array(items[tab_id]);
      } else {
        for (auto it = items.begin(); it != items.end(); ++it) {
          if (it.value().is_array() && !it.value().empty()) {
            parse_hot_array(it.value());
            break;
          }
        }
      }
    }
    if (out.empty() && !tab_id.empty()) {
      nlohmann::json detail_req;
      detail_req["id"] = tab_id;
      const auto detail_opts =
          make_endpoint_options("/api/search/pc/chart/detail",
                                detail_req.dump(), default_crypto_, false);
      if (auto dresp = http_.api_request(detail_opts)) {
        if (auto ddoc =
                parse_response_json(*dresp, "get_hot_search_chart_detail");
            ddoc && ddoc->contains("data") && (*ddoc)["data"].is_object() &&
            (*ddoc)["data"].contains("itemList")) {
          parse_hot_array((*ddoc)["data"]["itemList"]);
        }
      }
    }
  } else if (doc.contains("data") && doc["data"].is_array()) {
    parse_hot_array(doc["data"]);
  }
  return out;
}

Result<DefaultSearchKeyword> CloudMusicClient::get_default_search_keyword() {
  const auto opts = make_endpoint_options("/api/search/default/keyword/get",
                                          "{}", default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_default_search_keyword"));

  DefaultSearchKeyword out{};
  out.code = j_int(doc, "code", -1);
  if (doc.contains("data") && doc["data"].is_object()) {
    const auto &d = doc["data"];
    const nlohmann::json *kw = &d;
    if (d.contains("keywords") && d["keywords"].is_array() &&
        !d["keywords"].empty() && d["keywords"][0].is_object()) {
      kw = &d["keywords"][0];
    }
    out.show_keyword = j_str(*kw, "showKeyword");
    out.real_keyword = j_str(*kw, "realkeyword");
    out.search_type = j_int(*kw, "searchType", 1);
  }
  return out;
}

Result<SearchMultimatchResult>
CloudMusicClient::get_search_multimatch(std::string_view keywords) {
  nlohmann::json data;
  data["keyword"] = std::string(keywords);
  data["scene"] = "normal";

  const auto opts = make_endpoint_options("/api/search/bestmatch/get",
                                          data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_search_multimatch"));

  SearchMultimatchResult out{};
  out.code = j_int(doc, "code", -1);
  if (doc.contains("data") && doc["data"].is_object() &&
      doc["data"].contains("resDTOList") &&
      doc["data"]["resDTOList"].is_array()) {
    for (const auto &entry : doc["data"]["resDTOList"]) {
      if (!entry.is_object()) {
        continue;
      }
      const nlohmann::json &dto =
          entry.contains("resourceDTO") && entry["resourceDTO"].is_object()
              ? entry["resourceDTO"]
              : entry;
      const std::string rtype =
          j_str(dto, "resourceType",
                j_str(dto, "type", j_str(entry, "resourceType")));
      const nlohmann::json &base =
          dto.contains("baseInfo") && dto["baseInfo"].is_object()
              ? dto["baseInfo"]
              : dto;
      const std::int64_t dto_id = j_i64(dto, "resourceId", 0);
      std::string ui_image;
      if (dto.contains("uiElement") && dto["uiElement"].is_object() &&
          dto["uiElement"].contains("image") &&
          dto["uiElement"]["image"].is_object()) {
        ui_image = j_str(dto["uiElement"]["image"], "imageUrl");
      }

      if (rtype == "artist") {
        const nlohmann::json &src =
            base.contains("artistDTO") && base["artistDTO"].is_object()
                ? base["artistDTO"]
                : base;
        ArtistBrief ar = parse_artist_brief(src);
        if (ar.id <= 0) {
          ar.id = dto_id;
        }
        if (ar.pic_url.empty() && !ui_image.empty()) {
          ar.pic_url = ui_image;
          ar.avatar_url = ui_image;
        }
        if (ar.id > 0) {
          out.artists.push_back(std::move(ar));
        }
      } else if (rtype == "album") {
        const nlohmann::json &src =
            base.contains("albumDTO") && base["albumDTO"].is_object()
                ? base["albumDTO"]
                : base;
        AlbumBrief al = parse_album_brief(src);
        if (al.id <= 0) {
          al.id = dto_id;
        }
        if (al.pic_url.empty() && !ui_image.empty()) {
          al.pic_url = ui_image;
        }
        if (al.id > 0) {
          out.albums.push_back(std::move(al));
        }
      } else if (rtype == "playlist" || rtype == "list") {
        const nlohmann::json &src =
            base.contains("playlistDTO") && base["playlistDTO"].is_object()
                ? base["playlistDTO"]
                : base;
        PlaylistSummary pl = parse_playlist_summary(src);
        if (pl.id <= 0) {
          pl.id = dto_id;
        }
        if (pl.cover_img_url.empty() && !ui_image.empty()) {
          pl.cover_img_url = ui_image;
        }
        if (pl.id > 0) {
          out.playlists.push_back(std::move(pl));
        }
      } else if (rtype == "song") {
        const nlohmann::json &src = base.contains("simpleSongData") &&
                                            base["simpleSongData"].is_object()
                                        ? base["simpleSongData"]
                                        : base;
        MusicDetail song = parse_music_detail(src);
        if (song.song_id <= 0) {
          song.song_id = dto_id;
        }
        if (song.song_id > 0) {
          out.songs.push_back(std::move(song));
        }
      }
    }
  } else if (doc.contains("result") && doc["result"].is_object()) {
    const auto &r = doc["result"];
    if (r.contains("artist") && r["artist"].is_array()) {
      for (const auto &a : r["artist"]) {
        out.artists.push_back(parse_artist_brief(a));
      }
    }
    if (r.contains("album") && r["album"].is_array()) {
      for (const auto &al : r["album"]) {
        out.albums.push_back(parse_album_brief(al));
      }
    }
    if (r.contains("playlist") && r["playlist"].is_array()) {
      for (const auto &pl : r["playlist"]) {
        out.playlists.push_back(parse_playlist_summary(pl));
      }
    }
    if (r.contains("song") && r["song"].is_array()) {
      for (const auto &s : r["song"]) {
        out.songs.push_back(parse_music_detail(s));
      }
    }
  }
  return out;
}

std::string CloudMusicClient::make_comment_thread_id(CommentResourceType type,
                                                     std::int64_t resource_id) {
  std::string prefix = "R_SO_4_";
  switch (type) {
  case CommentResourceType::Song:
    prefix = "R_SO_4_";
    break;
  case CommentResourceType::Mv:
    prefix = "R_MV_5_";
    break;
  case CommentResourceType::Playlist:
    prefix = "A_PL_0_";
    break;
  case CommentResourceType::Album:
    prefix = "R_AL_3_";
    break;
  case CommentResourceType::DjProgram:
    prefix = "A_DJ_1_";
    break;
  case CommentResourceType::Video:
    prefix = "R_VI_62_";
    break;
  case CommentResourceType::Event:
    prefix = "A_EV_2_";
    break;
  case CommentResourceType::DjRadio:
    prefix = "A_DR_14_";
    break;
  }
  return prefix + std::to_string(resource_id);
}

Result<CommentListResult> CloudMusicClient::get_comments(
    CommentResourceType type, std::int64_t resource_id, int page_no,
    int page_size, CommentSortType sort_type, std::string_view cursor,
    std::string_view thread_id) {
  const int safe_page = std::max(1, page_no);
  const int safe_size = std::max(1, page_size);
  const std::string resolved_thread =
      thread_id.empty() ? make_comment_thread_id(type, resource_id)
                        : std::string(thread_id);

  CommentSortType effective_sort = sort_type;
  if (effective_sort == CommentSortType::Recommended &&
      !resolved_thread.starts_with("R_SO_4_")) {
    effective_sort = CommentSortType::Default;
  }

  auto build_cursor = [&](CommentSortType st) {
    std::string out_cursor(cursor);
    if (safe_page <= 1) {
      if (out_cursor.empty()) {
        out_cursor = "0";
      }
    } else if (out_cursor.empty() || out_cursor == "0") {
      const int offset = (safe_page - 1) * safe_size;
      if (st == CommentSortType::Popular) {
        out_cursor = "normalHot#" + std::to_string(offset);
      } else if (st == CommentSortType::Recommended) {
        out_cursor = std::to_string(offset);
      } else {
        out_cursor = "0";
      }
    }
    return out_cursor;
  };

  auto request_once =
      [&](CommentSortType st,
          const std::string &req_cursor) -> Result<nlohmann::json> {
    nlohmann::json data;
    data["threadId"] = resolved_thread;
    data["pageNo"] = safe_page;
    data["pageSize"] = safe_size;
    data["showInner"] = true;
    data["sortType"] = static_cast<int>(st);
    data["cursor"] = req_cursor;

    const auto opts = make_endpoint_options(
        "/api/v2/resource/comments", data.dump(), default_crypto_, false);
    BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
    return parse_response_json(resp, "get_comments");
  };

  BMN_TRY_ASSIGN(auto doc,
                 request_once(effective_sort, build_cursor(effective_sort)));
  if (j_int(doc, "code", -1) == 400 &&
      effective_sort == CommentSortType::Recommended && safe_page <= 1) {
    effective_sort = CommentSortType::Default;
    BMN_TRY_ASSIGN(doc,
                   request_once(effective_sort, build_cursor(effective_sort)));
  }

  CommentListResult out{};
  out.code = j_int(doc, "code", -1);
  if (doc.contains("data") && doc["data"].is_object()) {
    const auto &d = doc["data"];
    out.total_count = j_int(d, "totalCount", 0);
    out.has_more = j_bool(d, "hasMore", false);
    out.cursor = j_str(d, "cursor");
    if (d.contains("comments") && d["comments"].is_array()) {
      for (const auto &c : d["comments"]) {
        out.comments.push_back(parse_comment_item(c));
      }
    }
    if ((out.cursor.empty() || out.cursor == "0") && out.has_more &&
        !out.comments.empty()) {
      if (effective_sort == CommentSortType::Latest ||
          effective_sort == CommentSortType::Default) {
        if (out.comments.back().time > 0) {
          out.cursor = std::to_string(out.comments.back().time);
        }
      } else if (effective_sort == CommentSortType::Popular) {
        out.cursor = "normalHot#" + std::to_string(safe_page * safe_size);
      } else {
        out.cursor = std::to_string(safe_page * safe_size);
      }
    }
  }
  return out;
}

Result<FloorCommentResult> CloudMusicClient::get_floor_comments(
    CommentResourceType type, std::int64_t resource_id,
    std::int64_t parent_comment_id, int limit, std::int64_t time,
    std::string_view thread_id) {
  nlohmann::json data;
  data["parentCommentId"] = parent_comment_id;
  data["threadId"] = thread_id.empty()
                         ? make_comment_thread_id(type, resource_id)
                         : std::string(thread_id);
  data["limit"] = limit;
  data["time"] = time;

  const auto opts = make_endpoint_options("/api/resource/comment/floor/get",
                                          data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_floor_comments"));

  FloorCommentResult out{};
  out.code = j_int(doc, "code", -1);
  if (doc.contains("data") && doc["data"].is_object()) {
    const auto &d = doc["data"];
    out.total_count = j_int(d, "totalCount", 0);
    out.has_more = j_bool(d, "hasMore", false);
    out.next_time = j_i64(d, "time", -1);
    if (d.contains("ownerComment") && d["ownerComment"].is_object()) {
      out.owner_comment = parse_comment_item(d["ownerComment"]);
    }
    if (d.contains("bestComments") && d["bestComments"].is_array()) {
      for (const auto &c : d["bestComments"]) {
        out.best_comments.push_back(parse_comment_item(c));
      }
    }
    if (d.contains("comments") && d["comments"].is_array()) {
      for (const auto &c : d["comments"]) {
        out.comments.push_back(parse_comment_item(c));
      }
    }
  }
  return out;
}

Result<bool> CloudMusicClient::like_comment(CommentResourceType type,
                                            std::int64_t resource_id,
                                            std::int64_t comment_id, bool like,
                                            std::string_view thread_id) {
  nlohmann::json data;
  data["threadId"] = thread_id.empty()
                         ? make_comment_thread_id(type, resource_id)
                         : std::string(thread_id);
  data["commentId"] = comment_id;

  const std::string path =
      like ? "/api/v1/comment/like" : "/api/v1/comment/unlike";
  const auto opts =
      make_endpoint_options(path, data.dump(), default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "like_comment"));
  return j_int(doc, "code", -1) == 200;
}

Result<CommentItem> CloudMusicClient::add_comment(CommentResourceType type,
                                                  std::int64_t resource_id,
                                                  std::string_view content,
                                                  std::int64_t reply_comment_id,
                                                  std::string_view thread_id) {
  nlohmann::json data;
  data["threadId"] = thread_id.empty()
                         ? make_comment_thread_id(type, resource_id)
                         : std::string(thread_id);
  data["content"] = std::string(content);
  data["resourceType"] = comment_server_resource_type(type);
  data["resourceId"] = resource_id;
  if (reply_comment_id > 0) {
    data["commentId"] = reply_comment_id;
  } else {
    data["expressionPicId"] = -1;
    data["bubbleId"] = -1;
  }

  const std::string path = reply_comment_id > 0
                               ? "/api/v1/resource/comments/reply"
                               : "/api/resource/comments/add";
  const auto opts =
      make_endpoint_options(path, data.dump(), default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "add_comment"));

  const int code = j_int(doc, "code", -1);
  if (code != 200) {
    return make_error(Errc::ApiError,
                      j_str(doc, "msg", "Failed to add comment"), resp.body,
                      code);
  }
  if (doc.contains("comment") && doc["comment"].is_object()) {
    return parse_comment_item(doc["comment"]);
  }
  return CommentItem{};
}

Result<bool> CloudMusicClient::delete_comment(CommentResourceType type,
                                              std::int64_t resource_id,
                                              std::int64_t comment_id,
                                              std::string_view thread_id) {
  nlohmann::json data;
  data["threadId"] = thread_id.empty()
                         ? make_comment_thread_id(type, resource_id)
                         : std::string(thread_id);
  data["commentId"] = comment_id;

  const auto opts = make_endpoint_options("/api/resource/comments/delete",
                                          data.dump(), default_crypto(), false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc, parse_response_json(resp, "delete_comment"));
  return j_int(doc, "code", -1) == 200;
}

}
