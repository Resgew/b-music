#include <core/audio/effects.hpp>
#include <core/client/json_helpers.hpp>

#include <algorithm>
#include <array>

namespace b_music_base_ncm::audio {

using namespace b_music_base_ncm::detail;

namespace {

constexpr std::array<double, 5> kPreGain{0.0, -0.5, -1.2, -2.1, -3.0};

struct Choice {
  bool bass = false;
  bool treble = false;
  bool vocal = false;
  bool vibe = false;
  bool live = false;

  std::size_t count() const {
    return static_cast<std::size_t>(bass) + static_cast<std::size_t>(treble) +
           static_cast<std::size_t>(vocal) +
           static_cast<std::size_t>(vibe || live);
  }
};

const nlohmann::json &member(const nlohmann::json &obj, const char *key) {
  static const nlohmann::json none = nlohmann::json::object();
  const auto it = obj.is_object() ? obj.find(key) : obj.end();
  return obj.is_object() && it != obj.end() ? *it : none;
}

std::optional<double> number(const nlohmann::json &list, std::size_t index) {
  if (!list.is_array() || list.size() <= index || !list[index].is_number()) {
    return std::nullopt;
  }
  return list[index].get<double>();
}

std::optional<double> average(const nlohmann::json &list, bool from_end) {
  if (!list.is_array() || list.size() < 3) {
    return std::nullopt;
  }
  const std::size_t last = list.size() - 1;
  const auto a = number(list, from_end ? last : 0);
  const auto b = number(list, from_end ? last - 1 : 1);
  const auto c = number(list, from_end ? last - 2 : 2);
  if (!a || !b || !c) {
    return std::nullopt;
  }
  return (*a + *b + *c) / 3.0;
}

bool bass_fits(const nlohmann::json &feature, const nlohmann::json &eqs) {
  const auto drums = number(member(feature, "vocal_drum_bass_other_ratio"), 1);
  const auto low = number(member(feature, "low_mid_high_ratio"), 0);
  const auto level = average(eqs, false);
  return !(drums && *drums < 0.05) &&
         !(low && level && *level + 6.0 * (1.0 - *low) > 6.0);
}

bool treble_fits(const nlohmann::json &feature, const nlohmann::json &eqs) {
  const auto level = average(eqs, true);
  return !(j_double(feature, "vocal_main_freq") > 600.0) &&
         !(j_double(feature, "audio_spectral_centroid") > 4000.0) &&
         !(level && *level > 5.0);
}

bool vocal_fits(const nlohmann::json &feature) {
  const auto vocals = number(member(feature, "vocal_drum_bass_other_ratio"), 0);
  return !(vocals && *vocals < 0.2);
}

void lower_input(nlohmann::json &root, double amount) {
  auto &cmp = root["cmp"];
  if (!cmp.is_object()) {
    cmp = {{"attack", 0},  {"release", 0},  {"range", 0},    {"ratio", 1},
           {"pregain", 0}, {"postgain", 0}, {"threshold", 0}};
  }
  cmp["pregain"] = j_double(cmp, "pregain") + amount;
}

}

Result<std::string>
compose_master_effect(std::string_view song_json, std::string_view base_json,
                      std::string_view options_json,
                      std::span<const MasterPreference> preferences,
                      bool spatial) {
  const auto options = nlohmann::json::parse(options_json, nullptr, false);
  if (!options.is_object()) {
    return make_error(Errc::JsonParseError, "Preference JSON is invalid");
  }
  nlohmann::json root;
  nlohmann::json feature;
  const bool analyzed = !song_json.empty();
  if (analyzed) {
    const auto song = nlohmann::json::parse(song_json, nullptr, false);
    if (!song.is_object()) {
      return make_error(Errc::JsonParseError, "Sound effect JSON is invalid");
    }
    root = member(song, "aev2");
    feature = member(song, "feature");
  } else {
    const auto styles = nlohmann::json::parse(base_json, nullptr, false);
    root = member(member(styles, "key_transparent"), "effect");
    if (root.empty()) {
      return make_error(Errc::JsonParseError, "Base sound JSON is invalid");
    }
  }
  if (!root.is_object()) {
    root = nlohmann::json::object();
  }

  const auto wants = [&](MasterPreference value) {
    return !spatial && std::find(preferences.begin(), preferences.end(),
                                 value) != preferences.end();
  };
  const auto &eqs = member(member(root, "eq"), "eqs");
  const bool echoes = j_bool(member(root, "rvb"), "on", false);
  Choice pick;
  pick.bass =
      wants(MasterPreference::Bass) && analyzed && bass_fits(feature, eqs);
  pick.treble = wants(MasterPreference::Treble) && treble_fits(feature, eqs);
  pick.vocal =
      wants(MasterPreference::Vocal) && analyzed && vocal_fits(feature);
  pick.vibe = wants(MasterPreference::Vibe);
  pick.live = wants(MasterPreference::Live);
  if (pick.vibe && pick.live) {
    pick.live = analyzed && !echoes;
    pick.vibe = !pick.live;
  }

  if (pick.bass || pick.treble) {
    const auto &low = member(member(options, "en_bass"), "bt");
    const auto &high = member(member(options, "en_treble"), "bt");
    root["bt"] = {{"on", true},
                  {"bass", pick.bass ? j_double(low, "bass") : 0.0},
                  {"treble", pick.treble ? j_double(high, "treble") : 0.0}};
  }
  if (pick.vocal) {
    root["peq"] = member(member(options, "en_vocal"), "peq");
  }
  if (pick.vibe) {
    if (echoes && analyzed) {
      root["rvb"]["on"] = false;
    }
    const auto &vibe = member(options, "en_vibe");
    root["se"] = member(vibe, "se");
    lower_input(root, j_double(member(vibe, "cmp"), "pregain"));
  }
  if (pick.live) {
    root["rvb"] = member(member(options, "en_live"), "rvb");
  }
  if (const std::size_t count = pick.count(); count != 0) {
    lower_input(root, kPreGain[count]);
  }
  if (spatial && member(member(root, "eq"), "eqs").is_array()) {
    for (auto &gain : root["eq"]["eqs"]) {
      if (gain.is_number()) {
        gain = 0.8 * gain.get<double>();
      }
    }
  }
  if (const auto &cmp = member(root, "cmp");
      member(cmp, "pregain").is_number()) {
    root["cmp"]["on"] = j_double(cmp, "pregain") != 0.0;
  }
  nlohmann::json out;
  out["aev2"] = std::move(root);
  return out.dump();
}

}
