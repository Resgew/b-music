#pragma once

#include <core/base/types.hpp>

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace b_music_base_ncm::lyric {

int calc_similarity(std::string_view a, std::string_view b);

bool is_english_sentence(std::string_view text);
std::string replace_chinese_symbols_to_english(std::string_view text);

std::vector<LyricPureLine> parse_pure_lyric(std::string_view lyric_text);
std::vector<LyricPureLine> parse_unsynced_lyrics(std::string_view lyric_text);
std::vector<LyricLine> parse_pure_dynamic_lyric(std::string_view lyric_text);
std::vector<LyricLine> process_lyric(std::vector<LyricLine> lines);

struct ParseOptions {
  bool fallback_mismatched_dynamic_lines = false;
  bool prefer_line_lyrics = false;
};

std::vector<LyricLine>
parse_lyric(std::string_view original, std::string_view translated = {},
            std::string_view roman = {}, std::string_view dynamic = {},
            int approx_lines = 0, ParseOptions options = {});

std::vector<LyricLine> parse_lyric(const LyricResult &result,
                                   ParseOptions options = {});

const LyricLine *find_lyric_line_at(std::span<const LyricLine> lines,
                                    double time_ms) noexcept;

}
