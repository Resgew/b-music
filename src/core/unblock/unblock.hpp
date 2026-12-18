#pragma once

#include <core/base/error.hpp>
#include <core/base/types.hpp>
#include <core/network/http.hpp>

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace b_music_base_ncm::unblock {

enum class UnblockSource : std::uint8_t {
  Kuwo = 0,
  GdStudio = 1,
  Toubiec = 2,
};

enum class GdStudioNode : std::uint8_t { Auto, Org, Xyz, MusicApi };

struct KuwoCandidate {
  std::string name;
  std::string rid;
  std::int64_t duration_ms = -1;
};

std::string kuwo_build_track_url(std::string_view rid,
                                 std::string_view format = "mp3");
Result<std::string> kuwo_search(HttpClient &http, const MusicDetail &song);
Result<std::string> kuwo_track(HttpClient &http, std::string_view rid);
Result<PlayUrlInfo> kuwo_match(HttpClient &http, const MusicDetail &song);

Result<PlayUrlInfo> gdstudio_play_url(HttpClient &http, std::int64_t song_id,
                                      int br = 320,
                                      GdStudioNode node = GdStudioNode::Auto);
Result<PlayUrlInfo> toubiec_play_url(HttpClient &http, std::int64_t song_id,
                                     std::string_view level = "standard");

Result<PlayUrlInfo>
unblock_play_url(HttpClient &http, const MusicDetail &song,
                 std::string_view level = "standard",
                 std::span<const UnblockSource> sources = {});

}
