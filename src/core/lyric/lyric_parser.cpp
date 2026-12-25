#include <core/lyric/lyric.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <set>
#include <tuple>

namespace b_music_base_ncm::lyric {

namespace {

std::string trim_str(std::string_view sv) {
  std::size_t start = 0;
  while (start < sv.size() &&
         std::isspace(static_cast<unsigned char>(sv[start])) != 0) {
    ++start;
  }
  std::size_t end = sv.size();
  while (end > start &&
         std::isspace(static_cast<unsigned char>(sv[end - 1])) != 0) {
    --end;
  }
  return std::string(sv.substr(start, end - start));
}

std::vector<std::string_view> split_lines(std::string_view text) {
  std::vector<std::string_view> lines;
  std::size_t pos = 0;
  while (pos <= text.size()) {
    const auto nl = text.find('\n', pos);
    if (nl == std::string_view::npos) {
      std::string_view tail = text.substr(pos);
      if (!tail.empty() && tail.back() == '\r') {
        tail.remove_suffix(1);
      }
      lines.push_back(tail);
      break;
    }
    std::string_view line = text.substr(pos, nl - pos);
    if (!line.empty() && line.back() == '\r') {
      line.remove_suffix(1);
    }
    lines.push_back(line);
    pos = nl + 1;
  }
  return lines;
}

std::vector<char32_t> utf8_to_codepoints(std::string_view s) {
  std::vector<char32_t> out;
  out.reserve(s.size());
  std::size_t i = 0;
  while (i < s.size()) {
    const unsigned char c0 = static_cast<unsigned char>(s[i]);
    if (c0 < 0x80U) {
      out.push_back(c0);
      ++i;
    } else if ((c0 & 0xe0U) == 0xc0U && i + 1 < s.size()) {
      const char32_t cp =
          ((c0 & 0x1fU) << 6U) | (static_cast<unsigned char>(s[i + 1]) & 0x3fU);
      out.push_back(cp);
      i += 2;
    } else if ((c0 & 0xf0U) == 0xe0U && i + 2 < s.size()) {
      const char32_t cp =
          ((c0 & 0x0fU) << 12U) |
          ((static_cast<unsigned char>(s[i + 1]) & 0x3fU) << 6U) |
          (static_cast<unsigned char>(s[i + 2]) & 0x3fU);
      out.push_back(cp);
      i += 3;
    } else if ((c0 & 0xf8U) == 0xf0U && i + 3 < s.size()) {
      const char32_t cp =
          ((c0 & 0x07U) << 18U) |
          ((static_cast<unsigned char>(s[i + 1]) & 0x3fU) << 12U) |
          ((static_cast<unsigned char>(s[i + 2]) & 0x3fU) << 6U) |
          (static_cast<unsigned char>(s[i + 3]) & 0x3fU);
      out.push_back(cp);
      i += 4;
    } else {
      out.push_back(c0);
      ++i;
    }
  }
  return out;
}

void append_utf8(std::string &out, char32_t cp) {
  if (cp < 0x80U) {
    out.push_back(static_cast<char>(cp));
  } else if (cp < 0x800U) {
    out.push_back(static_cast<char>(0xc0U | ((cp >> 6U) & 0x1fU)));
    out.push_back(static_cast<char>(0x80U | (cp & 0x3fU)));
  } else if (cp < 0x10000U) {
    out.push_back(static_cast<char>(0xe0U | ((cp >> 12U) & 0x0fU)));
    out.push_back(static_cast<char>(0x80U | ((cp >> 6U) & 0x3fU)));
    out.push_back(static_cast<char>(0x80U | (cp & 0x3fU)));
  } else {
    out.push_back(static_cast<char>(0xf0U | ((cp >> 18U) & 0x07U)));
    out.push_back(static_cast<char>(0x80U | ((cp >> 12U) & 0x3fU)));
    out.push_back(static_cast<char>(0x80U | ((cp >> 6U) & 0x3fU)));
    out.push_back(static_cast<char>(0x80U | (cp & 0x3fU)));
  }
}

bool is_cjk_cp(char32_t cp) noexcept {
  return (cp >= 0x4E00U && cp <= 0x9FFFU) || (cp >= 0x3400U && cp <= 0x4DBFU) ||
         (cp >= 0xF900U && cp <= 0xFAFFU) || (cp >= 0x3040U && cp <= 0x30FFU) ||
         (cp >= 0xFF65U && cp <= 0xFF9FU) || (cp >= 0x20000U && cp <= 0x2FA1FU);
}

bool has_cjk(std::string_view s) {
  for (char32_t cp : utf8_to_codepoints(s)) {
    if (is_cjk_cp(cp)) {
      return true;
    }
  }
  return false;
}

bool is_punct_or_symbol_cp(char32_t cp) noexcept {
  if (cp < 0x80U) {
    return std::ispunct(static_cast<unsigned char>(cp)) != 0;
  }
  return (cp >= 0x2000U && cp <= 0x206FU) || (cp >= 0x2190U && cp <= 0x2BFFU) ||
         (cp >= 0x3000U && cp <= 0x303FU) || (cp >= 0xFE30U && cp <= 0xFE6FU) ||
         (cp >= 0xFF01U && cp <= 0xFF0FU) || (cp >= 0xFF1AU && cp <= 0xFF20U) ||
         (cp >= 0xFF3BU && cp <= 0xFF40U) || (cp >= 0xFF5BU && cp <= 0xFF65U);
}

bool is_pause_punct_word(std::string_view word) {
  const auto cps = utf8_to_codepoints(word);
  if (cps.size() != 1) {
    return false;
  }
  const char32_t c = cps[0];
  return c == ',' || c == '.' || c == 0xFF0CU || c == 0x3002U || c == '!' ||
         c == '?' || c == 0xFF1FU || c == 0xFF01U || c == 0x3001U ||
         c == 0xFF1BU || c == 0xFF1AU || c == 0x2026U || c == 0x2014U ||
         c == '~' || c == 0xFF5EU || c == 0x00B7U || c == 0x2018U ||
         c == 0x2019U || c == 0x201CU || c == 0x201DU || c == 0xFF9EU;
}

bool is_contraction_word(std::string_view word) {
  const auto cps = utf8_to_codepoints(word);
  if (cps.empty()) {
    return false;
  }
  std::size_t idx = 0;
  while (idx < cps.size() && ((cps[idx] >= 'a' && cps[idx] <= 'z') ||
                              (cps[idx] >= 'A' && cps[idx] <= 'Z'))) {
    ++idx;
  }
  if (idx == 0) {
    return false;
  }
  while (idx < cps.size() &&
         (cps[idx] == '\'' || cps[idx] == 0x2018U || cps[idx] == 0x2019U)) {
    ++idx;
  }
  while (idx < cps.size() && ((cps[idx] >= 'a' && cps[idx] <= 'z') ||
                              (cps[idx] >= 'A' && cps[idx] <= 'Z'))) {
    ++idx;
  }
  return idx == cps.size();
}

bool is_all_punct_or_ws(std::string_view word) {
  const auto cps = utf8_to_codepoints(word);
  if (cps.empty()) {
    return true;
  }
  for (char32_t cp : cps) {
    if (cp <= 0x20U || cp == 0x3000U || is_punct_or_symbol_cp(cp)) {
      continue;
    }
    return false;
  }
  return true;
}

bool parse_lrc_prefix_timestamp(std::string_view s, int &out_ms,
                                std::size_t &out_end) {
  if (s.size() < 3 || s[0] != '[') {
    return false;
  }
  const auto close = s.find(']');
  if (close == std::string_view::npos || close <= 1) {
    return false;
  }
  const std::string_view inside = s.substr(1, close - 1);
  for (char c : inside) {
    if (!((c >= '0' && c <= '9') || c == ':' || c == '.')) {
      return false;
    }
  }

  int minutes = 0;
  std::string_view sec_part = inside;
  const auto first_colon = inside.find(':');
  if (first_colon != std::string_view::npos) {
    if (first_colon == 0) {
      return false;
    }
    for (std::size_t i = 0; i < first_colon; ++i) {
      if (inside[i] < '0' || inside[i] > '9') {
        return false;
      }
      minutes = minutes * 10 + (inside[i] - '0');
    }
    sec_part = inside.substr(first_colon + 1);
  }
  if (sec_part.empty()) {
    return false;
  }

  std::string sec_str(sec_part);
  std::replace(sec_str.begin(), sec_str.end(), ':', '.');
  if (std::count(sec_str.begin(), sec_str.end(), '.') > 1) {
    return false;
  }
  char *end_ptr = nullptr;
  const double sec = std::strtod(sec_str.c_str(), &end_ptr);
  if (end_ptr != sec_str.c_str() + sec_str.size()) {
    return false;
  }

  out_ms = static_cast<int>(std::llround((minutes * 60.0 + sec) * 1000.0));
  out_end = close + 1;
  return true;
}

bool contains_meta_time_tag(std::string_view s) {
  std::size_t pos = 0;
  while ((pos = s.find('[', pos)) != std::string_view::npos) {
    const auto close = s.find(']', pos + 1);
    if (close == std::string_view::npos) {
      break;
    }
    const std::string_view inside = s.substr(pos + 1, close - pos - 1);
    const auto dash = inside.find('-');
    if (dash != std::string_view::npos && dash > 0 &&
        dash + 1 < inside.size()) {
      bool valid = true;
      for (std::size_t i = 0; i < dash; ++i) {
        const char c = inside[i];
        if (!((c >= '0' && c <= '9') || c == ':' || c == '.')) {
          valid = false;
          break;
        }
      }
      for (std::size_t i = dash + 1; i < inside.size(); ++i) {
        if (inside[i] < '0' || inside[i] > '9') {
          valid = false;
          break;
        }
      }
      if (valid) {
        return true;
      }
    }
    pos = close + 1;
  }
  return false;
}

std::vector<std::string> split_ws_tokens(std::string_view text) {
  std::vector<std::string> tokens;
  std::size_t i = 0;
  while (i < text.size()) {
    while (i < text.size() &&
           std::isspace(static_cast<unsigned char>(text[i])) != 0) {
      ++i;
    }
    if (i >= text.size()) {
      break;
    }
    const std::size_t start = i;
    while (i < text.size() &&
           std::isspace(static_cast<unsigned char>(text[i])) == 0) {
      ++i;
    }
    tokens.emplace_back(text.substr(start, i - start));
  }
  return tokens;
}

std::string normalize_for_match(std::string_view text) {
  const std::string replaced = replace_chinese_symbols_to_english(text);
  std::string out;
  out.reserve(replaced.size());
  for (char32_t cp : utf8_to_codepoints(replaced)) {
    if (cp <= 0x20U || cp == 0x3000U) {
      continue;
    }
    if (cp >= 'A' && cp <= 'Z') {
      cp = cp - 'A' + 'a';
    }
    append_utf8(out, cp);
  }
  return out;
}

double normalized_distance(std::string_view norm_a, std::string_view norm_b,
                           int &out_sim) {
  out_sim = calc_similarity(norm_a, norm_b);
  const std::size_t len_a = utf8_to_codepoints(norm_a).size();
  const std::size_t len_b = utf8_to_codepoints(norm_b).size();
  const std::size_t max_len = std::max(len_a, len_b);
  if (max_len == 0) {
    return 0.0;
  }
  return static_cast<double>(out_sim) / static_cast<double>(max_len);
}

std::vector<LyricPureLine>
attach_original_lyric(std::vector<LyricPureLine> target_lyric,
                      const std::vector<LyricPureLine> &original_lyrics) {
  if (target_lyric.empty()) {
    return target_lyric;
  }

  std::set<int> lyric_times;
  for (const auto &v : target_lyric) {
    if (!trim_str(v.lyric).empty()) {
      lyric_times.insert(v.time);
    }
  }
  std::set<int> orig_times;
  for (const auto &v : original_lyrics) {
    if (!trim_str(v.lyric).empty()) {
      orig_times.insert(v.time);
    }
  }
  std::size_t inter_count = 0;
  for (int lt : lyric_times) {
    for (int t : orig_times) {
      if (std::abs(lt - t) <= 20) {
        ++inter_count;
        break;
      }
    }
  }

  const bool equal_mode =
      !lyric_times.empty() && (static_cast<double>(inter_count) /
                               static_cast<double>(lyric_times.size())) >= 0.1;

  struct Pair {
    int diff = 0;
    std::size_t orig_idx = 0;
    std::size_t target_idx = 0;
  };
  std::vector<bool> orig_used(original_lyrics.size(), false);
  std::vector<bool> target_used(target_lyric.size(), false);
  auto match_within = [&](int limit_ms) {
    std::vector<Pair> pairs;
    for (std::size_t oi = 0; oi < original_lyrics.size(); ++oi) {
      if (orig_used[oi] || trim_str(original_lyrics[oi].lyric).empty()) {
        continue;
      }
      for (std::size_t ti = 0; ti < target_lyric.size(); ++ti) {
        if (target_used[ti] || trim_str(target_lyric[ti].lyric).empty()) {
          continue;
        }
        const int diff =
            std::abs(target_lyric[ti].time - original_lyrics[oi].time);
        if (diff <= limit_ms) {
          pairs.push_back({diff, oi, ti});
        }
      }
    }
    std::stable_sort(pairs.begin(), pairs.end(),
                     [](const Pair &a, const Pair &b) {
                       return std::tie(a.diff, a.orig_idx, a.target_idx) <
                              std::tie(b.diff, b.orig_idx, b.target_idx);
                     });
    for (const auto &p : pairs) {
      if (orig_used[p.orig_idx] || target_used[p.target_idx]) {
        continue;
      }
      orig_used[p.orig_idx] = true;
      target_used[p.target_idx] = true;
      target_lyric[p.target_idx].original_lyric =
          original_lyrics[p.orig_idx].lyric;
    }
  };
  match_within(20);
  match_within(equal_mode ? 500 : 2000);
  return target_lyric;
}

bool is_yrc_aligned(const std::vector<LyricPureLine> &pure_lines,
                    const std::vector<LyricLine> &processed) {
  if (processed.empty()) {
    return false;
  }
  std::size_t non_empty = 0;
  std::size_t hits = 0;
  for (const auto &line : pure_lines) {
    if (trim_str(line.lyric).empty()) {
      continue;
    }
    ++non_empty;
    for (const auto &v : processed) {
      if (std::abs(v.time - line.time) <= 20) {
        ++hits;
        break;
      }
    }
  }
  if (non_empty == 0) {
    return false;
  }
  return static_cast<double>(hits) / static_cast<double>(non_empty) >= 0.5;
}

template <typename Getter, typename Setter>
std::vector<LyricPureLine>
attach_yrc_aligned_lyric(const std::vector<LyricPureLine> &pure_lines,
                         std::vector<LyricLine> &processed, Getter getter,
                         Setter setter) {
  std::vector<LyricPureLine> leftover;
  for (const auto &line : pure_lines) {
    if (trim_str(line.lyric).empty()) {
      continue;
    }
    std::vector<std::size_t> cands;
    for (std::size_t j = 0; j < processed.size(); ++j) {
      if (std::abs(processed[j].time - line.time) <= 20) {
        cands.push_back(j);
      }
    }
    if (cands.empty()) {
      leftover.push_back(line);
      continue;
    }
    const std::string norm_a = normalize_for_match(line.original_lyric);
    if (cands.size() == 1) {
      const std::size_t j = cands[0];
      auto &v = processed[j];
      if (!getter(v).empty()) {
        leftover.push_back(line);
        continue;
      }
      if (!norm_a.empty()) {
        const std::string norm_b = normalize_for_match(v.original_lyric);
        int sim = 0;
        if (!norm_b.empty() && normalized_distance(norm_a, norm_b, sim) > 0.6) {
          leftover.push_back(line);
          continue;
        }
      } else if (v.duration == 0) {
        bool has_nearby_timed = false;
        if (j > 0 && std::abs(processed[j - 1].time - line.time) <= 100 &&
            processed[j - 1].duration > 0) {
          has_nearby_timed = true;
        }
        if (j + 1 < processed.size() &&
            std::abs(processed[j + 1].time - line.time) <= 100 &&
            processed[j + 1].duration > 0) {
          has_nearby_timed = true;
        }
        if (has_nearby_timed) {
          leftover.push_back(line);
          continue;
        }
      }
      setter(v, line.lyric);
      continue;
    }

    std::size_t best_idx = processed.size();
    double best_dist = 2.0;
    bool best_zero_dur = true;
    int best_diff = 21;
    for (std::size_t j : cands) {
      const auto &v = processed[j];
      if (!getter(v).empty()) {
        continue;
      }
      const int diff = std::abs(v.time - line.time);
      const bool zero_dur = (v.duration == 0);
      double dist = 0.0;
      if (!norm_a.empty()) {
        const std::string norm_b = normalize_for_match(v.original_lyric);
        int sim = 0;
        dist = norm_b.empty() ? 1.0 : normalized_distance(norm_a, norm_b, sim);
      }
      const bool better =
          best_idx == processed.size() ||
          (!norm_a.empty()
               ? std::tie(dist, zero_dur, diff) <
                     std::tie(best_dist, best_zero_dur, best_diff)
               : std::tie(zero_dur, diff) < std::tie(best_zero_dur, best_diff));
      if (better) {
        best_idx = j;
        best_dist = dist;
        best_zero_dur = zero_dur;
        best_diff = diff;
      }
    }
    if (best_idx == processed.size() || (!norm_a.empty() && best_dist > 0.6)) {
      leftover.push_back(line);
      continue;
    }
    setter(processed[best_idx], line.lyric);
  }
  return leftover;
}

template <typename Getter, typename Setter>
void attach_lyric_to_dynamic(const std::vector<LyricPureLine> &pure_lines,
                             std::vector<LyricLine> &processed, Getter getter,
                             Setter setter, bool only_if_empty = false) {
  if (processed.empty()) {
    return;
  }
  for (const auto &line : pure_lines) {
    if (trim_str(line.lyric).empty()) {
      continue;
    }
    std::size_t target_idx = 0;
    for (std::size_t j = 0; j < processed.size(); ++j) {
      if (std::abs(processed[target_idx].time - line.time) >
          std::abs(processed[j].time - line.time)) {
        target_idx = j;
      }
    }

    std::vector<std::size_t> seq;
    seq.push_back(target_idx);
    for (std::size_t offset = 1; offset <= 5; ++offset) {
      if (target_idx >= offset) {
        seq.push_back(target_idx - offset);
      }
      if (target_idx + offset < processed.size()) {
        seq.push_back(target_idx + offset);
      }
    }

    const std::string norm_a = normalize_for_match(line.original_lyric);
    if (!only_if_empty) {
      std::size_t best_idx = target_idx;
      double min_weight = 1e18;
      for (std::size_t idx : seq) {
        const auto &v = processed[idx];
        const int dt = std::abs(v.time - line.time);
        const bool is_empty = getter(v).empty();
        const std::string norm_b = normalize_for_match(v.original_lyric);
        const bool has_cmp = !norm_a.empty() && !norm_b.empty();
        int sim = 0;
        const double dist =
            has_cmp ? normalized_distance(norm_a, norm_b, sim) : 0.0;
        const double zero_dur_pen = (!has_cmp && v.duration == 0) ? 200.0 : 0.0;
        const double base_weight = (has_cmp ? dist * 6000.0 : 0.0) +
                                   static_cast<double>(dt) + zero_dur_pen;
        const double weight = base_weight + (is_empty ? 0.0 : 5000.0);
        if (weight < min_weight) {
          min_weight = weight;
          best_idx = idx;
        }
      }
      auto &target = processed[best_idx];
      const std::string cur = getter(target);
      setter(target, cur.empty() ? line.lyric : (cur + " " + line.lyric));
      continue;
    }

    const std::string norm_line = normalize_for_match(line.lyric);
    struct Cand {
      bool valid = false;
      std::size_t idx = 0;
      int dt = 0;
      double dist = 0.0;
      bool has_cmp = false;
      double weight = 1e18;
    };
    Cand best_empty{};
    Cand best_filled{};
    bool same_text_filled = false;
    for (std::size_t idx : seq) {
      const auto &v = processed[idx];
      const int dt = std::abs(v.time - line.time);
      const std::string cur = getter(v);
      const bool is_empty = cur.empty();
      if (!is_empty && dt <= 1500 && !norm_line.empty() &&
          normalize_for_match(cur) == norm_line) {
        same_text_filled = true;
      }
      const std::string norm_b = normalize_for_match(v.original_lyric);
      const bool has_cmp = !norm_a.empty() && !norm_b.empty();
      int sim = 0;
      const double dist =
          has_cmp ? normalized_distance(norm_a, norm_b, sim) : 0.0;
      const double zero_dur_pen = (!has_cmp && v.duration == 0) ? 200.0 : 0.0;
      const double base_weight = (has_cmp ? dist * 6000.0 : 0.0) +
                                 static_cast<double>(dt) + zero_dur_pen;
      if (is_empty) {
        if (!best_empty.valid || base_weight < best_empty.weight) {
          best_empty = {true, idx, dt, dist, has_cmp, base_weight};
        }
      } else {
        if (!best_filled.valid || base_weight < best_filled.weight) {
          best_filled = {true, idx, dt, dist, has_cmp, base_weight};
        }
      }
    }

    if (!best_empty.valid || same_text_filled) {
      continue;
    }
    if (best_empty.has_cmp) {
      if (best_empty.dist > 0.75 ||
          (best_empty.dist > 0.5 && best_empty.dt > 200)) {
        continue;
      }
    } else if (best_empty.dt > 1500) {
      continue;
    }
    if (best_filled.valid) {
      if (best_empty.has_cmp && best_filled.has_cmp && best_empty.dist > 0.5 &&
          best_filled.dist <= 0.35) {
        continue;
      }
      if (best_filled.dt <= 20 && best_empty.dt > 100 &&
          (!best_empty.has_cmp || !best_filled.has_cmp ||
           best_filled.dist <= best_empty.dist)) {
        continue;
      }
      if (!best_empty.has_cmp && best_filled.dt <= 50 && best_empty.dt > 300) {
        continue;
      }
    }
    setter(processed[best_empty.idx], line.lyric);
  }
}

}

int calc_similarity(std::string_view a, std::string_view b) {
  const auto ca = utf8_to_codepoints(a);
  const auto cb = utf8_to_codepoints(b);
  const std::size_t m = ca.size();
  const std::size_t n = cb.size();

  std::vector<int> prev(n + 1);
  std::vector<int> curr(n + 1);
  for (std::size_t j = 0; j <= n; ++j) {
    prev[j] = static_cast<int>(j);
  }

  for (std::size_t i = 1; i <= m; ++i) {
    curr[0] = static_cast<int>(i);
    for (std::size_t j = 1; j <= n; ++j) {
      if (ca[i - 1] == cb[j - 1]) {
        curr[j] = prev[j - 1];
      } else {
        curr[j] = std::min({prev[j - 1] + 1, curr[j - 1] + 1, prev[j] + 1});
      }
    }
    std::swap(prev, curr);
  }
  return prev[n];
}

bool is_english_sentence(std::string_view text) {
  const auto cps = utf8_to_codepoints(text);
  bool has_valid = false;
  for (char32_t cp : cps) {
    if (is_punct_or_symbol_cp(cp)) {
      continue;
    }
    if (cp <= 0x20U || cp == '_' || (cp >= '0' && cp <= '9') ||
        (cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z') ||
        (cp >= 0x00C0U && cp <= 0x024FU)) {
      has_valid = true;
      continue;
    }
    return false;
  }
  return has_valid;
}

std::string replace_chinese_symbols_to_english(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (char32_t cp : utf8_to_codepoints(text)) {
    switch (cp) {
    case 0x2018U:
    case 0x2019U:
    case 0x2032U:
      out.push_back('\'');
      break;
    case 0x201CU:
    case 0x201DU:
    case 0x2033U:
      out.push_back('"');
      break;
    case 0xFF08U:
      out.push_back('(');
      break;
    case 0xFF09U:
      out.push_back(')');
      break;
    case 0xFF0CU:
      out.push_back(',');
      break;
    case 0xFF01U:
      out.push_back('!');
      break;
    case 0xFF1FU:
      out.push_back('?');
      break;
    case 0xFF1AU:
      out.push_back(':');
      break;
    case 0xFF1BU:
      out.push_back(';');
      break;
    default:
      append_utf8(out, cp);
      break;
    }
  }
  return out;
}

std::vector<LyricPureLine> parse_unsynced_lyrics(std::string_view lyric_text) {
  std::vector<LyricPureLine> result;
  for (std::string_view raw_line : split_lines(lyric_text)) {
    const std::string trimmed = trim_str(raw_line);
    if (trimmed.empty() || contains_meta_time_tag(trimmed)) {
      continue;
    }
    LyricPureLine item{};
    item.time = 999999999;
    item.lyric = trimmed;
    item.unsynced = true;
    result.push_back(std::move(item));
  }
  if (!result.empty()) {
    LyricPureLine header{};
    header.time = 0;
    header.lyric =
        "\xE6\xAD\x8C\xE8\xAF\x8D\xE4\xB8\x8D\xE6\x94\xAF\xE6\x8C\x81"
        "\xE6\xBB\x9A\xE5\x8A\xA8";
    header.unsynced = true;
    result.insert(result.begin(), std::move(header));
  }
  return result;
}

std::vector<LyricPureLine> parse_pure_lyric(std::string_view lyric_text) {
  std::vector<LyricPureLine> result;
  for (std::string_view raw_line : split_lines(lyric_text)) {
    std::string trimmed = trim_str(raw_line);
    std::vector<int> timestamps;
    while (true) {
      int ts_ms = 0;
      std::size_t end_pos = 0;
      if (parse_lrc_prefix_timestamp(trimmed, ts_ms, end_pos)) {
        timestamps.push_back(ts_ms);
        trimmed = trim_str(std::string_view(trimmed).substr(end_pos));
      } else {
        break;
      }
    }
    for (int ts : timestamps) {
      LyricPureLine item{};
      item.time = ts;
      item.lyric = trimmed;
      result.push_back(std::move(item));
    }
  }

  if (result.empty() && !trim_str(lyric_text).empty()) {
    return parse_unsynced_lyrics(lyric_text);
  }

  std::stable_sort(result.begin(), result.end(),
                   [](const LyricPureLine &a, const LyricPureLine &b) {
                     return a.time < b.time;
                   });
  return result;
}

std::vector<LyricLine> parse_pure_dynamic_lyric(std::string_view lyric_text) {
  std::vector<LyricLine> result;
  const std::string trimmed_all = trim_str(lyric_text);
  for (std::string_view raw_line : split_lines(trimmed_all)) {
    std::string tmp = trim_str(raw_line);
    if (tmp.size() < 4 || tmp[0] != '[') {
      continue;
    }
    const auto close_bracket = tmp.find(']');
    const auto comma = tmp.find(',');
    if (close_bracket == std::string::npos || comma == std::string::npos ||
        comma >= close_bracket || comma == 1) {
      continue;
    }
    bool digits_ok = true;
    for (std::size_t i = 1; i < close_bracket; ++i) {
      if (i != comma && (tmp[i] < '0' || tmp[i] > '9')) {
        digits_ok = false;
        break;
      }
    }
    if (!digits_ok) {
      continue;
    }

    const int line_time = std::atoi(tmp.substr(1, comma - 1).c_str());
    const int line_dur =
        std::atoi(tmp.substr(comma + 1, close_bracket - comma - 1).c_str());
    std::string_view rest = std::string_view(tmp).substr(close_bracket + 1);

    std::vector<DynamicLyricWord> words;
    while (!rest.empty()) {
      const auto open_paren = rest.find('(');
      if (open_paren == std::string_view::npos) {
        break;
      }
      const auto close_paren = rest.find(')', open_paren + 1);
      if (close_paren == std::string_view::npos) {
        break;
      }
      const std::string_view meta =
          rest.substr(open_paren + 1, close_paren - open_paren - 1);
      const auto c1 = meta.find(',');
      const auto c2 = (c1 == std::string_view::npos) ? std::string_view::npos
                                                     : meta.find(',', c1 + 1);
      if (c1 == std::string_view::npos || c2 == std::string_view::npos) {
        break;
      }

      const int w_time = std::atoi(std::string(meta.substr(0, c1)).c_str());
      const int w_dur =
          std::atoi(std::string(meta.substr(c1 + 1, c2 - c1 - 1)).c_str());
      const int w_flag = std::atoi(std::string(meta.substr(c2 + 1)).c_str());

      const auto next_open = rest.find('(', close_paren + 1);
      const std::string_view word_sv =
          (next_open == std::string_view::npos)
              ? rest.substr(close_paren + 1)
              : rest.substr(close_paren + 1, next_open - close_paren - 1);

      const auto splited = split_ws_tokens(word_sv);
      if (!splited.empty()) {
        const int splited_dur = w_dur / static_cast<int>(splited.size());
        for (std::size_t i = 0; i < splited.size(); ++i) {
          DynamicLyricWord dw{};
          dw.time = w_time + static_cast<int>(i) * splited_dur;
          dw.duration = splited_dur;
          dw.flag = w_flag;
          if (i == splited.size() - 1) {
            dw.word = (!word_sv.empty() && word_sv.back() == ' ')
                          ? (splited[i] + " ")
                          : splited[i];
          } else if (i == 0) {
            dw.word = (!word_sv.empty() && word_sv.front() == ' ')
                          ? (" " + splited[i])
                          : splited[i];
          } else {
            dw.word = splited[i] + " ";
          }
          words.push_back(std::move(dw));
        }
      } else if (!word_sv.empty()) {
        DynamicLyricWord dw{};
        dw.time = w_time;
        dw.duration = w_dur;
        dw.flag = w_flag;
        dw.word = std::string(word_sv);
        words.push_back(std::move(dw));
      }

      if (next_open == std::string_view::npos) {
        break;
      }
      rest = rest.substr(next_open);
    }

    LyricLine line_obj{};
    line_obj.time = line_time;
    line_obj.duration = line_dur;
    line_obj.dynamic_lyric_time = line_time;
    for (const auto &w : words) {
      line_obj.original_lyric += w.word;
    }
    line_obj.dynamic_lyric = std::move(words);
    result.push_back(std::move(line_obj));
  }

  std::stable_sort(
      result.begin(), result.end(),
      [](const LyricLine &a, const LyricLine &b) { return a.time < b.time; });
  return result;
}

std::vector<LyricLine> process_lyric(std::vector<LyricLine> lines) {
  if (!lines.empty() && lines.back().time == 5940000 &&
      lines.back().duration == 0) {
    LyricLine pure{};
    pure.time = 0;
    pure.duration = 5940000;
    pure.original_lyric =
        "\xE7\xBA\xAF\xE9\x9F\xB3\xE4\xB9\x90\xEF\xBC\x8C\xE8\xAF\xB7\xE6\xAC"
        "\xA3\xE8\xB5\x8F";
    return {std::move(pure)};
  }

  std::vector<LyricLine> result;
  bool is_space = false;
  for (std::size_t i = 0; i < lines.size(); ++i) {
    auto &cur = lines[i];
    if (trim_str(cur.original_lyric).empty()) {
      if (i + 1 < lines.size() && lines[i + 1].time - cur.time > 5000 &&
          !is_space) {
        result.push_back(std::move(cur));
        is_space = true;
      }
    } else {
      is_space = false;
      result.push_back(std::move(cur));
    }
  }

  while (!result.empty() && result.front().original_lyric.empty()) {
    result.erase(result.begin());
  }

  if (!result.empty() && result.front().time > 5000) {
    LyricLine intro{};
    intro.time = 500;
    intro.duration = result.front().time - 500;
    intro.original_lyric.clear();
    result.insert(result.begin(), std::move(intro));
  }

  for (auto &line : result) {
    if (!is_english_sentence(line.original_lyric)) {
      continue;
    }
    for (auto &w : line.dynamic_lyric) {
      w.word = replace_chinese_symbols_to_english(w.word);
    }
    line.original_lyric =
        replace_chinese_symbols_to_english(line.original_lyric);
  }

  return result;
}

namespace {

std::vector<LyricPureLine> parse_roman_lines(std::string_view roman) {
  const auto parsed = parse_pure_lyric(roman);
  if (parsed.empty()) {
    return {};
  }
  if (!parsed.front().unsynced) {
    return parsed;
  }
  const auto dyn = parse_pure_dynamic_lyric(roman);
  if (dyn.empty()) {
    return {};
  }
  std::vector<LyricPureLine> out;
  out.reserve(dyn.size());
  for (const auto &line : dyn) {
    LyricPureLine item{};
    item.time = line.time;
    item.lyric = trim_str(line.original_lyric);
    item.unsynced = false;
    out.push_back(std::move(item));
  }
  return out;
}

template <typename Getter, typename Setter>
void attach_lrc_track(const std::vector<LyricPureLine> &pure_track,
                      std::vector<LyricLine> &result, Getter getter,
                      Setter setter, int fuzzy_tolerance_ms,
                      bool allow_append_exact) {
  std::vector<const LyricPureLine *> unmatched;
  for (const auto &item : pure_track) {
    if (trim_str(item.lyric).empty()) {
      continue;
    }
    auto it =
        std::find_if(result.begin(), result.end(), [&](const LyricLine &l) {
          return l.time == item.time && !trim_str(l.original_lyric).empty() &&
                 getter(l).empty();
        });
    if (it == result.end() && allow_append_exact) {
      it = std::find_if(result.begin(), result.end(), [&](const LyricLine &l) {
        return l.time == item.time;
      });
    }
    if (it != result.end()) {
      const std::string cur = getter(*it);
      if (cur.empty()) {
        setter(*it, item.lyric);
      } else if (allow_append_exact) {
        setter(*it, cur + " " + item.lyric);
      }
    } else {
      unmatched.push_back(&item);
    }
  }
  if (fuzzy_tolerance_ms <= 0 || unmatched.empty()) {
    return;
  }
  struct Pair {
    int diff = 0;
    std::size_t u_idx = 0;
    std::size_t r_idx = 0;
  };
  std::vector<Pair> pairs;
  for (std::size_t ui = 0; ui < unmatched.size(); ++ui) {
    for (std::size_t ri = 0; ri < result.size(); ++ri) {
      if (trim_str(result[ri].original_lyric).empty() ||
          !getter(result[ri]).empty()) {
        continue;
      }
      const int diff = std::abs(result[ri].time - unmatched[ui]->time);
      if (diff <= fuzzy_tolerance_ms) {
        pairs.push_back({diff, ui, ri});
      }
    }
  }
  std::stable_sort(pairs.begin(), pairs.end(),
                   [](const Pair &a, const Pair &b) {
                     return std::tie(a.diff, a.u_idx, a.r_idx) <
                            std::tie(b.diff, b.u_idx, b.r_idx);
                   });
  std::vector<bool> u_used(unmatched.size(), false);
  std::vector<bool> r_used(result.size(), false);
  for (const auto &p : pairs) {
    if (u_used[p.u_idx] || r_used[p.r_idx]) {
      continue;
    }
    u_used[p.u_idx] = true;
    r_used[p.r_idx] = true;
    setter(result[p.r_idx], unmatched[p.u_idx]->lyric);
  }
}

template <typename Getter, typename Setter>
void attach_dynamic_track(std::string_view primary_dynamic,
                          std::string_view fallback_lrc,
                          const std::vector<LyricPureLine> &orig_pure,
                          std::vector<LyricLine> &processed, Getter getter,
                          Setter setter, bool is_roman) {
  auto primary_lines = is_roman ? parse_roman_lines(primary_dynamic)
                                : parse_pure_lyric(primary_dynamic);
  auto fallback_lines = is_roman ? parse_roman_lines(fallback_lrc)
                                 : parse_pure_lyric(fallback_lrc);
  bool has_primary = false;
  if (!primary_lines.empty()) {
    auto attached_primary =
        attach_original_lyric(std::move(primary_lines), orig_pure);
    if (is_yrc_aligned(attached_primary, processed)) {
      auto leftover =
          attach_yrc_aligned_lyric(attached_primary, processed, getter, setter);
      if (!leftover.empty()) {
        attach_lyric_to_dynamic(leftover, processed, getter, setter, true);
      }
    } else {
      attach_lyric_to_dynamic(attached_primary, processed, getter, setter,
                              false);
    }
    has_primary = true;
  }
  if (!fallback_lines.empty()) {
    auto attached_fallback =
        attach_original_lyric(std::move(fallback_lines), orig_pure);
    if (!has_primary && is_yrc_aligned(attached_fallback, processed)) {
      auto leftover = attach_yrc_aligned_lyric(attached_fallback, processed,
                                               getter, setter);
      if (!leftover.empty()) {
        attach_lyric_to_dynamic(leftover, processed, getter, setter, true);
      }
    } else {
      attach_lyric_to_dynamic(attached_fallback, processed, getter, setter,
                              has_primary);
    }
  }
}

std::string normalize_for_consistency(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (char32_t cp : utf8_to_codepoints(text)) {
    if (cp >= 0xFF01U && cp <= 0xFF5EU) {
      cp -= 0xFEE0U;
    }
    if (cp <= 0x20U || cp == 0x3000U || is_punct_or_symbol_cp(cp)) {
      continue;
    }
    if (cp >= 'A' && cp <= 'Z') {
      cp = cp - 'A' + 'a';
    }
    append_utf8(out, cp);
  }
  return out;
}

std::string strip_parenthetical_notes(std::string_view text) {
  const auto cps = utf8_to_codepoints(text);
  std::vector<std::size_t> open_stack;
  std::vector<bool> skip(cps.size(), false);
  for (std::size_t i = 0; i < cps.size(); ++i) {
    if (cps[i] == '(' || cps[i] == 0xFF08U) {
      open_stack.push_back(i);
    } else if (cps[i] == ')' || cps[i] == 0xFF09U) {
      if (!open_stack.empty()) {
        const std::size_t open_idx = open_stack.back();
        open_stack.pop_back();
        for (std::size_t k = open_idx; k <= i; ++k) {
          skip[k] = true;
        }
      }
    }
  }
  std::string out;
  out.reserve(text.size());
  for (std::size_t i = 0; i < cps.size(); ++i) {
    if (!skip[i]) {
      append_utf8(out, cps[i]);
    }
  }
  return out;
}

int count_ellipsis_marks(std::string_view text) {
  const auto cps = utf8_to_codepoints(text);
  int count = 0;
  std::size_t i = 0;
  while (i < cps.size()) {
    const char32_t cp = cps[i];
    if (cp == 0x2026U || cp == 0x22EFU) {
      ++count;
      while (i < cps.size() && (cps[i] == 0x2026U || cps[i] == 0x22EFU)) {
        ++i;
      }
      continue;
    }
    if (cp == 0x30FBU || cp == 0x00B7U) {
      std::size_t j = i;
      while (j < cps.size() && (cps[j] == 0x30FBU || cps[j] == 0x00B7U)) {
        ++j;
      }
      if (j - i >= 2) {
        ++count;
      }
      i = j;
      continue;
    }
    if (cp == '.') {
      std::size_t j = i;
      std::size_t dots = 0;
      while (j < cps.size()) {
        if (cps[j] == '.') {
          ++dots;
          ++j;
          if (j + 1 < cps.size() && cps[j] == ' ' && cps[j + 1] == '.') {
            ++j;
          }
        } else {
          break;
        }
      }
      if (dots >= 3) {
        ++count;
      }
      i = j;
      continue;
    }
    ++i;
  }
  return count;
}

std::size_t common_prefix_codepoints(std::string_view a, std::string_view b) {
  const auto ca = utf8_to_codepoints(a);
  const auto cb = utf8_to_codepoints(b);
  const std::size_t limit = std::min(ca.size(), cb.size());
  std::size_t n = 0;
  while (n < limit && ca[n] == cb[n]) {
    ++n;
  }
  return n;
}

bool is_json_credit_line(std::string_view text) {
  const std::string trimmed = trim_str(text);
  if (trimmed.size() < 2 || trimmed.front() != '{' || trimmed.back() != '}') {
    return false;
  }
  const auto doc = nlohmann::json::parse(trimmed, nullptr, false);
  return !doc.is_discarded() && doc.is_object() && doc.contains("c") &&
         doc["c"].is_array();
}

bool has_usable_lrc_lines(const std::vector<LyricPureLine> &pure_orig) {
  for (const auto &line : pure_orig) {
    if (line.unsynced) {
      continue;
    }
    if (!trim_str(line.lyric).empty() && !is_json_credit_line(line.lyric)) {
      return true;
    }
  }
  return false;
}

bool is_order_consistent(const std::vector<int> &matched, std::size_t y_idx,
                         std::size_t l_pos) {
  const int target = static_cast<int>(l_pos);
  for (std::size_t left = y_idx; left > 0; --left) {
    if (matched[left - 1] >= 0) {
      if (matched[left - 1] >= target) {
        return false;
      }
      break;
    }
  }
  for (std::size_t right = y_idx + 1; right < matched.size(); ++right) {
    if (matched[right] >= 0) {
      if (matched[right] <= target) {
        return false;
      }
      break;
    }
  }
  return true;
}

void fallback_mismatched_dynamic_lines(
    const std::vector<LyricPureLine> &orig_pure,
    const std::vector<LyricPureLine> &roman_pure,
    std::vector<LyricLine> &processed) {
  std::vector<std::size_t> lrc_indices;
  lrc_indices.reserve(orig_pure.size());
  for (std::size_t i = 0; i < orig_pure.size(); ++i) {
    if (!trim_str(orig_pure[i].lyric).empty() &&
        !is_json_credit_line(orig_pure[i].lyric)) {
      lrc_indices.push_back(i);
    }
  }
  if (lrc_indices.empty() || processed.empty()) {
    return;
  }

  std::vector<std::string> norm_y_vec(processed.size());
  std::vector<int> ell_y_vec(processed.size(), 0);
  for (std::size_t yi = 0; yi < processed.size(); ++yi) {
    if (!trim_str(processed[yi].original_lyric).empty()) {
      norm_y_vec[yi] = normalize_for_consistency(
          strip_parenthetical_notes(processed[yi].original_lyric));
      ell_y_vec[yi] = count_ellipsis_marks(processed[yi].original_lyric);
    }
  }

  std::vector<std::string> norm_l_vec(lrc_indices.size());
  std::vector<int> ell_l_vec(lrc_indices.size(), 0);
  for (std::size_t lp = 0; lp < lrc_indices.size(); ++lp) {
    const auto &text = orig_pure[lrc_indices[lp]].lyric;
    norm_l_vec[lp] = normalize_for_consistency(strip_parenthetical_notes(text));
    ell_l_vec[lp] = count_ellipsis_marks(text);
  }

  struct LockPair {
    double dist = 0.0;
    int dt = 0;
    std::size_t y_idx = 0;
    std::size_t l_pos = 0;
  };
  std::vector<LockPair> lock_pairs;
  for (std::size_t yi = 0; yi < processed.size(); ++yi) {
    if (trim_str(processed[yi].original_lyric).empty() ||
        norm_y_vec[yi].empty()) {
      continue;
    }
    for (std::size_t lp = 0; lp < lrc_indices.size(); ++lp) {
      if (norm_l_vec[lp].empty()) {
        continue;
      }
      const int dt =
          std::abs(processed[yi].time - orig_pure[lrc_indices[lp]].time);
      if (dt > 5000) {
        continue;
      }
      if (ell_y_vec[yi] > ell_l_vec[lp]) {
        continue;
      }
      int sim = 0;
      const double dist =
          normalized_distance(norm_y_vec[yi], norm_l_vec[lp], sim);
      if (dist <= 0.15) {
        lock_pairs.push_back({dist, dt, yi, lp});
      }
    }
  }

  struct LockScore {
    int count = 0;
    double total_dist = 0.0;
    std::int64_t total_dt = 0;
    int last_edge = -1;
  };
  auto better_lock_score = [](const LockScore &a, const LockScore &b) {
    if (a.count != b.count) {
      return a.count > b.count;
    }
    if (std::abs(a.total_dist - b.total_dist) > 1e-9) {
      return a.total_dist < b.total_dist;
    }
    return a.total_dt < b.total_dt;
  };

  std::vector<LockScore> bit(lrc_indices.size() + 1);
  auto bit_query = [&](std::size_t n) {
    LockScore best{};
    for (std::size_t i = n; i > 0; i -= i & (~i + 1)) {
      if (better_lock_score(bit[i], best)) {
        best = bit[i];
      }
    }
    return best;
  };
  auto bit_update = [&](std::size_t idx, const LockScore &val) {
    for (std::size_t i = idx; i < bit.size(); i += i & (~i + 1)) {
      if (better_lock_score(val, bit[i])) {
        bit[i] = val;
      }
    }
  };

  std::vector<int> prev_edge(lock_pairs.size(), -1);
  LockScore best_overall{};
  std::size_t group_begin = 0;
  while (group_begin < lock_pairs.size()) {
    std::size_t group_end = group_begin + 1;
    while (group_end < lock_pairs.size() &&
           lock_pairs[group_end].y_idx == lock_pairs[group_begin].y_idx) {
      ++group_end;
    }
    std::vector<std::pair<std::size_t, LockScore>> pending;
    pending.reserve(group_end - group_begin);
    for (std::size_t e = group_begin; e < group_end; ++e) {
      const auto &p = lock_pairs[e];
      const LockScore prev = bit_query(p.l_pos);
      LockScore cand{};
      cand.count = prev.count + 1;
      cand.total_dist = prev.total_dist + p.dist;
      cand.total_dt = prev.total_dt + p.dt;
      cand.last_edge = static_cast<int>(e);
      prev_edge[e] = prev.last_edge;
      pending.emplace_back(p.l_pos + 1, cand);
    }
    for (const auto &[pos, cand] : pending) {
      bit_update(pos, cand);
      if (better_lock_score(cand, best_overall)) {
        best_overall = cand;
      }
    }
    group_begin = group_end;
  }

  std::vector<int> y_matched(processed.size(), -1);
  std::vector<bool> l_used(lrc_indices.size(), false);
  for (int e = best_overall.last_edge; e >= 0;
       e = prev_edge[static_cast<std::size_t>(e)]) {
    const auto &p = lock_pairs[static_cast<std::size_t>(e)];
    y_matched[p.y_idx] = static_cast<int>(p.l_pos);
    l_used[p.l_pos] = true;
  }

  struct FallbackPair {
    bool ellipsis_anomaly = false;
    int dt = 0;
    double dist = 0.0;
    std::size_t y_idx = 0;
    std::size_t l_pos = 0;
  };
  std::vector<FallbackPair> fb_pairs;
  for (std::size_t yi = 0; yi < processed.size(); ++yi) {
    if (y_matched[yi] >= 0 || trim_str(processed[yi].original_lyric).empty()) {
      continue;
    }
    int lo_l = -1;
    for (std::size_t left = yi; left > 0; --left) {
      if (y_matched[left - 1] >= 0) {
        lo_l = y_matched[left - 1];
        break;
      }
    }
    int hi_l = static_cast<int>(lrc_indices.size());
    for (std::size_t right = yi + 1; right < processed.size(); ++right) {
      if (y_matched[right] >= 0) {
        hi_l = y_matched[right];
        break;
      }
    }
    for (int lp_i = lo_l + 1; lp_i < hi_l; ++lp_i) {
      const std::size_t lp = static_cast<std::size_t>(lp_i);
      if (l_used[lp]) {
        continue;
      }
      const int dt =
          std::abs(processed[yi].time - orig_pure[lrc_indices[lp]].time);
      if (dt > 2000) {
        continue;
      }
      const bool ellipsis_anomaly = (ell_y_vec[yi] > ell_l_vec[lp]);
      const bool has_norm = !norm_y_vec[yi].empty() && !norm_l_vec[lp].empty();
      double dist = 1.0;
      std::size_t prefix_cp = 0;
      if (has_norm) {
        int sim = 0;
        dist = normalized_distance(norm_y_vec[yi], norm_l_vec[lp], sim);
        prefix_cp = common_prefix_codepoints(norm_y_vec[yi], norm_l_vec[lp]);
      }
      const bool ellipsis_match =
          ellipsis_anomaly && (prefix_cp >= 3 || dist <= 0.75);
      const bool divergence_match = has_norm && dist >= 0.25 && dist <= 0.65 &&
                                    (prefix_cp >= 4 || dt <= 500);
      if (ellipsis_match || divergence_match) {
        fb_pairs.push_back({ellipsis_anomaly, dt, dist, yi, lp});
      }
    }
  }

  std::stable_sort(fb_pairs.begin(), fb_pairs.end(),
                   [](const FallbackPair &a, const FallbackPair &b) {
                     if (a.ellipsis_anomaly != b.ellipsis_anomaly) {
                       return a.ellipsis_anomaly;
                     }
                     return std::tie(a.dt, a.dist, a.y_idx, a.l_pos) <
                            std::tie(b.dt, b.dist, b.y_idx, b.l_pos);
                   });

  for (const auto &p : fb_pairs) {
    if (y_matched[p.y_idx] >= 0 || l_used[p.l_pos] ||
        !is_order_consistent(y_matched, p.y_idx, p.l_pos)) {
      continue;
    }
    y_matched[p.y_idx] = static_cast<int>(p.l_pos);
    l_used[p.l_pos] = true;
    auto &line = processed[p.y_idx];
    const std::size_t orig_lrc_idx = lrc_indices[p.l_pos];
    const auto &lrc = orig_pure[orig_lrc_idx];
    line.original_lyric = lrc.lyric;
    line.raw_lyric = lrc.lyric;
    line.dynamic_lyric.clear();
    line.dynamic_lyric_time = 0;

    int next_lrc_time = -1;
    for (std::size_t next_lp = p.l_pos + 1; next_lp < lrc_indices.size();
         ++next_lp) {
      const int t = orig_pure[lrc_indices[next_lp]].time;
      if (t > lrc.time) {
        next_lrc_time = t;
        break;
      }
    }
    int lrc_end_time = next_lrc_time;
    for (std::size_t k = orig_lrc_idx + 1; k < orig_pure.size(); ++k) {
      const int kt = orig_pure[k].time;
      if (next_lrc_time >= 0 && kt >= next_lrc_time) {
        break;
      }
      if (trim_str(orig_pure[k].lyric).empty() && kt > lrc.time &&
          (next_lrc_time < 0 || next_lrc_time - kt > 5000)) {
        lrc_end_time = kt;
        break;
      }
    }
    if (lrc_end_time > lrc.time) {
      int new_dur = lrc_end_time - lrc.time;
      for (std::size_t ny = p.y_idx + 1; ny < processed.size(); ++ny) {
        const auto &nxt = processed[ny];
        if (trim_str(nxt.original_lyric).empty()) {
          continue;
        }
        int nxt_start = nxt.time;
        if (nxt.dynamic_lyric_time != 0 && nxt_start > nxt.dynamic_lyric_time) {
          nxt_start = nxt.dynamic_lyric_time;
        }
        if (nxt_start > line.time) {
          new_dur = std::min(new_dur, nxt_start - line.time);
          break;
        }
      }
      line.duration = std::max(0, new_dur);
    }

    if (!roman_pure.empty()) {
      const LyricPureLine *best_roman = nullptr;
      int best_diff = 251;
      for (const auto &r : roman_pure) {
        if (trim_str(r.lyric).empty()) {
          continue;
        }
        const int diff = std::abs(r.time - lrc.time);
        if (diff <= 250 && diff < best_diff) {
          best_diff = diff;
          best_roman = &r;
        }
      }
      if (best_roman != nullptr) {
        if (line.roman_lyric.empty() ||
            count_ellipsis_marks(line.roman_lyric) >
                count_ellipsis_marks(best_roman->lyric) ||
            p.dist >= 0.25) {
          line.roman_lyric = best_roman->lyric;
        }
      }
    }
  }
}

std::vector<LyricLine>
parse_lyric_impl(std::string_view original, std::string_view translated,
                 std::string_view dynamic_translated, std::string_view roman,
                 std::string_view dynamic_roman, std::string_view dynamic,
                 int approx_lines, ParseOptions options) {
  std::vector<LyricPureLine> prefetched_orig;
  bool has_prefetched_orig = false;
  bool prefer_line = false;
  if (!trim_str(dynamic).empty() && options.prefer_line_lyrics &&
      !trim_str(original).empty()) {
    prefetched_orig = parse_pure_lyric(original);
    has_prefetched_orig = true;
    prefer_line = has_usable_lrc_lines(prefetched_orig);
  }
  if (trim_str(dynamic).empty() || prefer_line) {
    const auto pure_orig = has_prefetched_orig ? std::move(prefetched_orig)
                                               : parse_pure_lyric(original);
    std::vector<LyricLine> result;
    result.reserve(pure_orig.size());
    for (const auto &v : pure_orig) {
      LyricLine line{};
      line.time = v.time;
      line.original_lyric = v.lyric;
      line.duration = 0;
      line.unsynced = v.unsynced;
      result.push_back(std::move(line));
    }

    const bool fallback_trans =
        trim_str(translated).empty() && !trim_str(dynamic_translated).empty();
    const bool fallback_roman =
        trim_str(roman).empty() && !trim_str(dynamic_roman).empty();
    const std::string_view lrc_trans =
        fallback_trans ? dynamic_translated : translated;
    const std::string_view lrc_roman = fallback_roman ? dynamic_roman : roman;

    const auto pure_trans = parse_pure_lyric(lrc_trans);
    attach_lrc_track(
        pure_trans, result,
        [](const LyricLine &l) -> const std::string & {
          return l.translated_lyric;
        },
        [](LyricLine &l, std::string val) {
          l.translated_lyric = std::move(val);
        },
        fallback_trans ? 1500 : 0, true);

    const auto pure_roman = parse_roman_lines(lrc_roman);
    attach_lrc_track(
        pure_roman, result,
        [](const LyricLine &l) -> const std::string & { return l.roman_lyric; },
        [](LyricLine &l, std::string val) { l.roman_lyric = std::move(val); },
        fallback_roman ? 1500 : 300, false);

    std::stable_sort(
        result.begin(), result.end(),
        [](const LyricLine &a, const LyricLine &b) { return a.time < b.time; });

    auto post = process_lyric(std::move(result));
    for (std::size_t i = 0; i + 1 < post.size(); ++i) {
      if (post[i].duration == 0 && !post[i].unsynced) {
        post[i].duration = std::max(0, post[i + 1].time - post[i].time);
      }
    }
    for (auto &line : post) {
      if (line.original_lyric.empty()) {
        line.interlude = true;
      }
    }
    return post;
  }

  auto processed = parse_pure_dynamic_lyric(dynamic);
  if (processed.empty() ||
      (approx_lines > 0 &&
       static_cast<double>(approx_lines - static_cast<int>(processed.size())) >
           static_cast<double>(approx_lines) * 0.7)) {
    return parse_lyric_impl(original, translated, dynamic_translated, roman,
                            dynamic_roman, {}, 0, options);
  }

  const auto orig_pure = has_prefetched_orig ? std::move(prefetched_orig)
                                             : parse_pure_lyric(original);
  attach_dynamic_track(
      dynamic_translated, translated, orig_pure, processed,
      [](const LyricLine &l) -> const std::string & {
        return l.translated_lyric;
      },
      [](LyricLine &l, std::string val) {
        l.translated_lyric = std::move(val);
      },
      false);
  attach_dynamic_track(
      dynamic_roman, roman, orig_pure, processed,
      [](const LyricLine &l) -> const std::string & { return l.roman_lyric; },
      [](LyricLine &l, std::string val) { l.roman_lyric = std::move(val); },
      true);

  std::vector<LyricPureLine> raw_attached;
  raw_attached.reserve(orig_pure.size());
  for (const auto &line : orig_pure) {
    if (trim_str(line.lyric).empty()) {
      continue;
    }
    LyricPureLine item = line;
    item.original_lyric = item.lyric;
    raw_attached.push_back(std::move(item));
  }
  attach_lyric_to_dynamic(
      raw_attached, processed,
      [](const LyricLine &l) -> const std::string & { return l.raw_lyric; },
      [](LyricLine &l, std::string val) { l.raw_lyric = std::move(val); },
      false);

  if (options.fallback_mismatched_dynamic_lines) {
    auto roma_pure = parse_roman_lines(roman);
    const bool has_roma = std::any_of(
        roma_pure.begin(), roma_pure.end(),
        [](const LyricPureLine &r) { return !trim_str(r.lyric).empty(); });
    if (!has_roma && !trim_str(dynamic_roman).empty()) {
      roma_pure = parse_roman_lines(dynamic_roman);
    }
    fallback_mismatched_dynamic_lines(orig_pure, roma_pure, processed);
  }

  for (std::size_t i = 0; i + 1 < processed.size(); ++i) {
    auto &cur = processed[i];
    auto &nxt = processed[i + 1];
    if (!trim_str(cur.original_lyric).empty() &&
        !trim_str(nxt.original_lyric).empty() && cur.duration > 0) {
      const int cur_end =
          (cur.dynamic_lyric_time != 0 ? cur.dynamic_lyric_time : cur.time) +
          cur.duration;
      int nxt_start = nxt.time;
      if (nxt.dynamic_lyric_time != 0 && nxt_start > nxt.dynamic_lyric_time) {
        nxt_start = nxt.dynamic_lyric_time;
      }
      if (nxt_start - cur_end >= 5000) {
        LyricLine silent{};
        silent.time = cur_end;
        silent.duration = nxt_start - cur_end;
        processed.insert(processed.begin() + static_cast<std::ptrdiff_t>(i + 1),
                         std::move(silent));
      }
    }
  }

  for (auto &line : processed) {
    std::string raw = trim_str(line.raw_lyric);
    for (auto &dw : line.dynamic_lyric) {
      const std::string w_trim = trim_str(dw.word);
      if (!w_trim.empty() && raw.starts_with(w_trim)) {
        raw.erase(0, w_trim.size());
      } else {
        break;
      }
      std::size_t ws_count = 0;
      while (ws_count < raw.size() &&
             std::isspace(static_cast<unsigned char>(raw[ws_count])) != 0) {
        ++ws_count;
      }
      if (ws_count > 0) {
        raw.erase(0, ws_count);
        if (dw.word.empty() || dw.word.back() != ' ') {
          dw.word.push_back(' ');
        }
      }
    }
    if (!line.dynamic_lyric.empty()) {
      line.original_lyric.clear();
      for (const auto &dw : line.dynamic_lyric) {
        line.original_lyric += dw.word;
      }
    }
  }

  for (auto &line : processed) {
    for (auto &dw : line.dynamic_lyric) {
      if (has_cjk(dw.word)) {
        dw.is_cjk = true;
      }
      if (!dw.word.empty() && dw.word.back() == ' ') {
        dw.ends_with_space = true;
      }
    }
  }

  for (auto &line : processed) {
    auto &dl = line.dynamic_lyric;
    if (dl.size() <= 1) {
      continue;
    }
    std::vector<int> search_indexes;
    search_indexes.push_back(-1);
    for (std::size_t j = 0; j + 1 < dl.size(); ++j) {
      const auto &cw = dl[j];
      if (cw.ends_with_space || is_pause_punct_word(cw.word)) {
        if (!is_contraction_word(cw.word)) {
          search_indexes.push_back(static_cast<int>(j));
        }
      }
    }
    search_indexes.push_back(static_cast<int>(dl.size() - 1));

    for (std::size_t j = search_indexes.size() - 1; j >= 1; --j) {
      int target_idx = -1;
      for (int k = search_indexes[j]; k > search_indexes[j - 1]; --k) {
        const std::string w = trim_str(dl[static_cast<std::size_t>(k)].word);
        if (is_all_punct_or_ws(w)) {
          continue;
        }
        target_idx = k;
        break;
      }
      if (target_idx >= 0 &&
          dl[static_cast<std::size_t>(target_idx)].duration >= 1000) {
        dl[static_cast<std::size_t>(target_idx)].trailing = true;
      }
    }
  }

  auto post = process_lyric(std::move(processed));
  for (auto &line : post) {
    if (line.original_lyric.empty()) {
      line.interlude = true;
    }
  }
  return post;
}

}

std::vector<LyricLine> parse_lyric(std::string_view original,
                                   std::string_view translated,
                                   std::string_view roman,
                                   std::string_view dynamic, int approx_lines,
                                   ParseOptions options) {
  return parse_lyric_impl(original, translated, {}, roman, {}, dynamic,
                          approx_lines, options);
}

std::vector<LyricLine> parse_lyric(const LyricResult &result,
                                   ParseOptions options) {
  return parse_lyric_impl(result.original, result.translation,
                          result.dynamic_translation, result.roma,
                          result.dynamic_roma, result.dynamic,
                          result.approx_lines, options);
}

const LyricLine *find_lyric_line_at(std::span<const LyricLine> lines,
                                    double time_ms) noexcept {
  if (lines.empty()) {
    return nullptr;
  }
  std::ptrdiff_t lo = 0;
  std::ptrdiff_t hi = static_cast<std::ptrdiff_t>(lines.size()) - 1;
  const LyricLine *found = nullptr;

  while (lo <= hi) {
    const std::ptrdiff_t mid = lo + (hi - lo) / 2;
    const auto &mid_line = lines[static_cast<std::size_t>(mid)];
    if (static_cast<double>(mid_line.time) > time_ms) {
      hi = mid - 1;
    } else {
      found = &mid_line;
      lo = mid + 1;
    }
  }
  return found;
}

}
