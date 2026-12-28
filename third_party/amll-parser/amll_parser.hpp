#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#ifdef AMLL_PARSER_HEADER_ONLY
#ifndef AMLL_PARSER_IMPLEMENTATION
#define AMLL_PARSER_IMPLEMENTATION
#endif
#define AMLL_PARSER_API inline
#else
#define AMLL_PARSER_API
#endif

namespace amll_parser {

enum class ErrorCode : std::uint32_t {
    Ok = 0,
    InvalidArgument,
    XmlParseError,
    TimeParseError,
};

enum class DiagnosticCode : std::uint32_t {
    InvalidTime,
    InvalidAttributeValue,
};

struct Diagnostic {
    DiagnosticCode code = DiagnosticCode::InvalidTime;
    std::string message;
};

struct Error {
    ErrorCode code = ErrorCode::Ok;
    std::string message;

    constexpr explicit operator bool() const noexcept {
        return code != ErrorCode::Ok;
    }
};

template <typename T>
class Result {
public:
    using value_type = T;

    Result(const T& value) : storage_(std::in_place_index<0>, value) {}
    Result(T&& value) noexcept(std::is_nothrow_move_constructible_v<T>)
        : storage_(std::in_place_index<0>, std::move(value)) {}
    Result(const Error& error) : storage_(std::in_place_index<1>, error) {}
    Result(Error&& error) noexcept : storage_(std::in_place_index<1>, std::move(error)) {}

    [[nodiscard]] constexpr bool has_value() const noexcept {
        return storage_.index() == 0;
    }

    constexpr explicit operator bool() const noexcept {
        return has_value();
    }

    [[nodiscard]] T& value() & {
        return std::get<0>(storage_);
    }

    [[nodiscard]] const T& value() const& {
        return std::get<0>(storage_);
    }

    [[nodiscard]] T&& value() && {
        return std::get<0>(std::move(storage_));
    }

    T& operator*() & {
        return value();
    }

    const T& operator*() const& {
        return value();
    }

    T&& operator*() && {
        return std::move(*this).value();
    }

    T* operator->() {
        return &value();
    }

    const T* operator->() const {
        return &value();
    }

    [[nodiscard]] Error& error() & {
        return std::get<1>(storage_);
    }

    [[nodiscard]] const Error& error() const& {
        return std::get<1>(storage_);
    }

    [[nodiscard]] Error&& error() && {
        return std::get<1>(std::move(storage_));
    }

private:
    std::variant<T, Error> storage_;
};

enum class TimingMode {
    Unknown,
    Word,
    Line,
};

struct RubyTag {
    std::string text;
    int start_time = 0;
    int end_time = 0;
};

struct Syllable {
    std::string text;
    int start_time = 0;
    int end_time = 0;
    bool ends_with_space = false;
    std::vector<RubyTag> ruby;
    bool obscene = false;
    std::optional<int> empty_beat;
};

struct SubLyricContent {
    std::optional<std::string> language;
    std::optional<std::string> type;
    std::string text;
    std::vector<Syllable> words;
};

struct BackgroundVocal {
    std::string text;
    int start_time = 0;
    int end_time = 0;
    std::vector<Syllable> words;
    bool is_fallback_word = false;
    std::vector<SubLyricContent> translations;
    std::vector<SubLyricContent> romanizations;
};

struct LyricBase {
    std::string text;
    int start_time = 0;
    int end_time = 0;
    std::vector<Syllable> words;
    bool is_fallback_word = false;
    std::vector<SubLyricContent> translations;
    std::vector<SubLyricContent> romanizations;
    std::optional<BackgroundVocal> background_vocal;
    std::vector<BackgroundVocal> background_vocals;
};

struct LyricLine : LyricBase {
    std::string id;
    std::optional<std::string> agent_id;
    std::optional<std::string> song_part;
    std::optional<int> block_index;
};

struct Agent {
    std::string id;
    std::optional<std::string> name;
    std::optional<std::string> type;
};

struct PlatformIds {
    std::vector<std::string> ncm_music_id;
    std::vector<std::string> qq_music_id;
    std::vector<std::string> spotify_id;
    std::vector<std::string> apple_music_id;
};

struct Metadata {
    std::optional<std::string> language;
    TimingMode timing_mode = TimingMode::Unknown;
    std::vector<std::string> songwriters;
    std::vector<std::string> title;
    std::vector<std::string> artist;
    std::vector<std::string> album;
    std::vector<std::string> isrc;
    std::vector<std::string> author_ids;
    std::vector<std::string> author_names;
    std::map<std::string, Agent> agents;
    PlatformIds platform_ids;
    std::vector<std::pair<std::string, std::vector<std::string>>> raw_properties;
};

struct TtmlResult {
    Metadata metadata;
    std::vector<LyricLine> lines;
    std::vector<Diagnostic> diagnostics;
};

struct ParseOptions {
    bool require_line_key = true;
    bool allow_ms_suffix = false;
    bool strict_time_parsing = false;
};

struct AmllWordBase {
    int start_time = 0;
    int end_time = 0;
    std::string word;
};

struct AmllWord : AmllWordBase {
    std::string roman_word;
    bool obscene = false;
    std::optional<int> empty_beat;
    std::vector<AmllWordBase> ruby;
};

struct AmllLine {
    std::vector<AmllWord> words;
    std::string translated_lyric;
    std::string roman_lyric;
    bool is_bg = false;
    bool is_duet = false;
    int start_time = 0;
    int end_time = 0;
};

struct AmllMetadataEntry {
    std::string key;
    std::vector<std::string> values;
};

struct AmllResult {
    std::vector<AmllLine> lines;
    std::vector<AmllMetadataEntry> metadata;
};

struct ToAmllOptions {
    std::optional<std::string> translation_language;
    std::optional<std::string> romanization_language;
    bool fallback_to_first_translation = true;
    bool fallback_to_first_romanization = true;
};

class DuetTracker {
public:
    AMLL_PARSER_API bool next(const Metadata& meta, const std::optional<std::string>& agent_id);

private:
    std::optional<std::string> last_person_agent_id_;
    bool last_person_is_duet_ = false;
};

AMLL_PARSER_API void align_romanization(std::vector<AmllWord>& amll_words,
                                        const std::vector<Syllable>& roman_words);

AMLL_PARSER_API Result<TtmlResult> parse_ttml_document(std::string_view xml,
                                                       const ParseOptions& options = {});

AMLL_PARSER_API AmllResult to_amll_lyrics(const TtmlResult& result,
                                          const ToAmllOptions& options = {});

AMLL_PARSER_API Result<AmllResult> parse_ttml(std::string_view xml,
                                              const ToAmllOptions& amll_options = {},
                                              const ParseOptions& parse_options = {});

} // namespace amll_parser

#ifdef AMLL_PARSER_IMPLEMENTATION

namespace amll_parser {

namespace detail {

inline constexpr std::string_view NS_TT = "http://www.w3.org/ns/ttml";
inline constexpr std::string_view NS_TTM = "http://www.w3.org/ns/ttml#metadata";
inline constexpr std::string_view NS_ITUNES = "http://music.apple.com/lyric-ttml-internal";
inline constexpr std::string_view NS_ITUNES_LEGACY = "http://itunes.apple.com/lyric-ttml-extensions";
inline constexpr std::string_view NS_AMLL = "http://www.example.com/ns/amll";
inline constexpr std::string_view NS_XML = "http://www.w3.org/XML/1998/namespace";
inline constexpr std::string_view NS_XMLNS = "http://www.w3.org/2000/xmlns/";
inline constexpr std::string_view NS_TTS = "http://www.w3.org/ns/ttml#styling";

inline constexpr std::string_view VAL_AGENT_DEFAULT = "v1";
inline constexpr std::string_view VAL_GROUP = "group";
inline constexpr std::string_view VAL_OTHER = "other";

inline void append_utf8(std::string& out, std::uint32_t cp) {
    if (cp < 0x80U) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800U) {
        out.push_back(static_cast<char>(0xC0U | (cp >> 6U)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    } else if (cp < 0x10000U) {
        out.push_back(static_cast<char>(0xE0U | (cp >> 12U)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    } else {
        out.push_back(static_cast<char>(0xF0U | (cp >> 18U)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 12U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    }
}

inline std::size_t decode_utf8_at(std::string_view s, std::size_t pos, std::uint32_t& cp) {
    const auto b0 = static_cast<unsigned char>(s[pos]);
    if (b0 < 0x80U) {
        cp = b0;
        return 1;
    }
    if ((b0 & 0xE0U) == 0xC0U && pos + 1 < s.size()) {
        const auto b1 = static_cast<unsigned char>(s[pos + 1]);
        if ((b1 & 0xC0U) == 0x80U) {
            cp = ((static_cast<std::uint32_t>(b0 & 0x1FU)) << 6U) | (b1 & 0x3FU);
            return 2;
        }
    } else if ((b0 & 0xF0U) == 0xE0U && pos + 2 < s.size()) {
        const auto b1 = static_cast<unsigned char>(s[pos + 1]);
        const auto b2 = static_cast<unsigned char>(s[pos + 2]);
        if ((b1 & 0xC0U) == 0x80U && (b2 & 0xC0U) == 0x80U) {
            cp = ((static_cast<std::uint32_t>(b0 & 0x0FU)) << 12U) |
                 ((static_cast<std::uint32_t>(b1 & 0x3FU)) << 6U) | (b2 & 0x3FU);
            return 3;
        }
    } else if ((b0 & 0xF8U) == 0xF0U && pos + 3 < s.size()) {
        const auto b1 = static_cast<unsigned char>(s[pos + 1]);
        const auto b2 = static_cast<unsigned char>(s[pos + 2]);
        const auto b3 = static_cast<unsigned char>(s[pos + 3]);
        if ((b1 & 0xC0U) == 0x80U && (b2 & 0xC0U) == 0x80U && (b3 & 0xC0U) == 0x80U) {
            cp = ((static_cast<std::uint32_t>(b0 & 0x07U)) << 18U) |
                 ((static_cast<std::uint32_t>(b1 & 0x3FU)) << 12U) |
                 ((static_cast<std::uint32_t>(b2 & 0x3FU)) << 6U) | (b3 & 0x3FU);
            return 4;
        }
    }
    cp = b0;
    return 1;
}

inline bool is_unicode_whitespace(std::uint32_t cp) noexcept {
    if (cp < 0x80U) {
        return cp == ' ' || cp == '\t' || cp == '\n' || cp == '\r' || cp == '\f' || cp == '\v';
    }
    return cp == 0x00A0U || cp == 0x1680U || (cp >= 0x2000U && cp <= 0x200AU) || cp == 0x2028U ||
           cp == 0x2029U || cp == 0x202FU || cp == 0x205FU || cp == 0x3000U || cp == 0xFEFFU;
}

inline bool is_horizontal_whitespace(std::uint32_t cp) noexcept {
    return is_unicode_whitespace(cp) && cp != '\n' && cp != '\r';
}

inline std::string normalize_text(std::string_view input, bool trim_edges) {
    std::string out;
    out.reserve(input.size());
    bool in_ws = false;
    bool ws_has_newline = false;
    bool saw_non_ws = false;
    std::size_t pos = 0;
    while (pos < input.size()) {
        std::uint32_t cp = 0;
        const std::size_t len = decode_utf8_at(input, pos, cp);
        if (is_unicode_whitespace(cp)) {
            in_ws = true;
            if (cp == '\n' || cp == '\r') {
                ws_has_newline = true;
            }
        } else {
            if (in_ws && (!trim_edges || saw_non_ws)) {
                out.push_back(ws_has_newline ? '\n' : ' ');
            }
            out.append(input.substr(pos, len));
            in_ws = false;
            ws_has_newline = false;
            saw_non_ws = true;
        }
        pos += len;
    }
    if (in_ws && !trim_edges) {
        out.push_back(ws_has_newline ? '\n' : ' ');
    }
    return out;
}

inline std::string normalize_inline_text_chunk(std::string_view raw_text,
                                              bool preserve_newlines = false) {
    std::string normalized = normalize_text(raw_text, false);
    if (normalized.empty() || normalized == "\n") {
        return {};
    }
    if (normalized.front() == '\n') {
        normalized.erase(normalized.begin());
    }
    if (!normalized.empty() && normalized.back() == '\n') {
        normalized.pop_back();
    }
    if (!preserve_newlines) {
        std::replace(normalized.begin(), normalized.end(), '\n', ' ');
    }
    return normalized;
}

inline std::string trim_start(std::string_view input) {
    std::size_t pos = 0;
    while (pos < input.size()) {
        std::uint32_t cp = 0;
        const std::size_t len = decode_utf8_at(input, pos, cp);
        if (!is_unicode_whitespace(cp)) {
            break;
        }
        pos += len;
    }
    return std::string(input.substr(pos));
}

inline std::string trim_end(std::string_view input) {
    std::size_t last_non_ws_end = 0;
    std::size_t pos = 0;
    while (pos < input.size()) {
        std::uint32_t cp = 0;
        const std::size_t len = decode_utf8_at(input, pos, cp);
        if (!is_unicode_whitespace(cp)) {
            last_non_ws_end = pos + len;
        }
        pos += len;
    }
    return std::string(input.substr(0, last_non_ws_end));
}

inline std::string trim_end_horizontal(std::string_view input) {
    std::size_t last_end = 0;
    std::size_t pos = 0;
    while (pos < input.size()) {
        std::uint32_t cp = 0;
        const std::size_t len = decode_utf8_at(input, pos, cp);
        if (!is_horizontal_whitespace(cp)) {
            last_end = pos + len;
        }
        pos += len;
    }
    return std::string(input.substr(0, last_end));
}

inline std::string trim_both(std::string_view input) {
    std::size_t start = 0;
    std::size_t pos = 0;
    while (pos < input.size()) {
        std::uint32_t cp = 0;
        const std::size_t len = decode_utf8_at(input, pos, cp);
        if (!is_unicode_whitespace(cp)) {
            start = pos;
            break;
        }
        pos += len;
        start = pos;
    }
    if (start >= input.size()) {
        return {};
    }
    std::size_t end = start;
    pos = start;
    while (pos < input.size()) {
        std::uint32_t cp = 0;
        const std::size_t len = decode_utf8_at(input, pos, cp);
        if (!is_unicode_whitespace(cp)) {
            end = pos + len;
        }
        pos += len;
    }
    return std::string(input.substr(start, end - start));
}

inline bool starts_with_whitespace(std::string_view input) noexcept {
    if (input.empty()) {
        return false;
    }
    std::uint32_t cp = 0;
    decode_utf8_at(input, 0, cp);
    return is_unicode_whitespace(cp);
}

inline bool ends_with_whitespace(std::string_view input) noexcept {
    if (input.empty()) {
        return false;
    }
    std::size_t pos = 0;
    std::uint32_t last_cp = 0;
    while (pos < input.size()) {
        pos += decode_utf8_at(input, pos, last_cp);
    }
    return is_unicode_whitespace(last_cp);
}

inline bool starts_with_horizontal_whitespace(std::string_view input) noexcept {
    if (input.empty()) {
        return false;
    }
    std::uint32_t cp = 0;
    decode_utf8_at(input, 0, cp);
    return is_horizontal_whitespace(cp);
}

inline bool ends_with_horizontal_whitespace(std::string_view input) noexcept {
    if (input.empty()) {
        return false;
    }
    std::size_t pos = 0;
    std::uint32_t last_cp = 0;
    while (pos < input.size()) {
        pos += decode_utf8_at(input, pos, last_cp);
    }
    return is_horizontal_whitespace(last_cp);
}

inline std::size_t paren_open_len_at(std::string_view input, std::size_t pos) noexcept {
    if (pos < input.size() && input[pos] == '(') {
        return 1;
    }
    if (pos + 3 <= input.size() && input.substr(pos, 3) == "\xEF\xBC\x88") {
        return 3;
    }
    return 0;
}

inline std::size_t paren_close_len_at(std::string_view input, std::size_t pos) noexcept {
    if (pos < input.size() && input[pos] == ')') {
        return 1;
    }
    if (pos + 3 <= input.size() && input.substr(pos, 3) == "\xEF\xBC\x89") {
        return 3;
    }
    return 0;
}

inline bool has_wrapping_parens(std::string_view input,
                                std::size_t& open_len,
                                std::size_t& close_len) noexcept {
    open_len = paren_open_len_at(input, 0);
    if (open_len == 0) {
        return false;
    }
    int depth = 1;
    std::size_t pos = open_len;
    while (pos < input.size()) {
        if (const std::size_t o = paren_open_len_at(input, pos); o > 0) {
            ++depth;
            pos += o;
        } else if (const std::size_t c = paren_close_len_at(input, pos); c > 0) {
            --depth;
            pos += c;
            if (depth == 0) {
                if (pos == input.size()) {
                    close_len = c;
                    return true;
                }
                return false;
            }
        } else {
            ++pos;
        }
    }
    return false;
}

inline std::string unwrap_outer_parens(std::string_view input, bool& unwrapped) {
    std::size_t open_len = 0;
    std::size_t close_len = 0;
    if (!has_wrapping_parens(input, open_len, close_len)) {
        unwrapped = false;
        return std::string(input);
    }
    unwrapped = true;
    return trim_both(input.substr(open_len, input.size() - open_len - close_len));
}

inline std::string strip_one_leading_paren(std::string_view input) {
    const std::size_t open_len = paren_open_len_at(input, 0);
    return std::string(input.substr(open_len));
}

inline std::string strip_one_trailing_paren(std::string_view input) {
    if (!input.empty() && input.back() == ')') {
        return std::string(input.substr(0, input.size() - 1));
    }
    if (input.size() >= 3 && input.substr(input.size() - 3, 3) == "\xEF\xBC\x89") {
        return std::string(input.substr(0, input.size() - 3));
    }
    return std::string(input);
}

inline void dedupe_in_place(std::vector<std::string>& items) {
    std::set<std::string> seen;
    std::vector<std::string> out;
    out.reserve(items.size());
    for (auto& item : items) {
        if (seen.insert(item).second) {
            out.push_back(std::move(item));
        }
    }
    items = std::move(out);
}

inline void append_raw_property(
    std::vector<std::pair<std::string, std::vector<std::string>>>& props,
    const std::string& key,
    const std::string& value) {
    for (auto& entry : props) {
        if (entry.first == key) {
            entry.second.push_back(value);
            return;
        }
    }
    props.emplace_back(key, std::vector<std::string>{value});
}

inline bool parse_nonneg_int_strict(std::string_view s, int& out) noexcept {
    if (s.empty()) {
        return false;
    }
    std::int64_t val = 0;
    constexpr std::int64_t kMaxInt = std::numeric_limits<int>::max();
    for (char c : s) {
        if (c < '0' || c > '9') {
            return false;
        }
        val = val * 10 + (c - '0');
        if (val > kMaxInt) {
            return false;
        }
    }
    out = static_cast<int>(val);
    return true;
}

inline bool ascii_iequals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        unsigned char ca = static_cast<unsigned char>(a[i]);
        unsigned char cb = static_cast<unsigned char>(b[i]);
        if (ca >= 'A' && ca <= 'Z') {
            ca = static_cast<unsigned char>(ca + ('a' - 'A'));
        }
        if (cb >= 'A' && cb <= 'Z') {
            cb = static_cast<unsigned char>(cb + ('a' - 'A'));
        }
        if (ca != cb) {
            return false;
        }
    }
    return true;
}

inline bool parse_all_digits(std::string_view s, std::int64_t& out) noexcept {
    if (s.empty()) {
        return false;
    }
    std::int64_t val = 0;
    for (char c : s) {
        if (c < '0' || c > '9') {
            return false;
        }
        if (val > (std::numeric_limits<std::int64_t>::max() - 9) / 10) {
            return false;
        }
        val = val * 10 + (c - '0');
    }
    out = val;
    return true;
}

inline bool parse_decimal_to_scaled_int64(std::string_view s,
                                          int scale_pow10,
                                          std::int64_t& out) noexcept {
    if (s.empty()) {
        return false;
    }
    constexpr std::int64_t kMaxMs = std::numeric_limits<int>::max();
    std::int64_t scale = 1;
    for (int i = 0; i < scale_pow10; ++i) {
        scale *= 10;
    }
    const std::int64_t max_int_part = kMaxMs / scale;

    std::size_t i = 0;
    bool saw_int_digit = false;
    std::int64_t int_part = 0;
    while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
        saw_int_digit = true;
        const std::int64_t digit = s[i] - '0';
        if (int_part > (max_int_part - digit) / 10) {
            return false;
        }
        int_part = int_part * 10 + digit;
        ++i;
    }

    std::int64_t frac_part = 0;
    bool round_up = false;
    if (i < s.size()) {
        if (s[i] != '.') {
            return false;
        }
        ++i;
        if (i >= s.size()) {
            return false;
        }
        int frac_digits = 0;
        while (i < s.size()) {
            const char c = s[i++];
            if (c < '0' || c > '9') {
                return false;
            }
            if (frac_digits < scale_pow10) {
                frac_part = frac_part * 10 + (c - '0');
            } else if (frac_digits == scale_pow10) {
                round_up = (c >= '5');
            }
            ++frac_digits;
        }
        while (frac_digits < scale_pow10) {
            frac_part *= 10;
            ++frac_digits;
        }
    } else if (!saw_int_digit) {
        return false;
    }

    if (int_part > (kMaxMs - frac_part) / scale) {
        return false;
    }
    std::int64_t total = int_part * scale + frac_part;
    if (round_up) {
        if (total >= kMaxMs) {
            return false;
        }
        ++total;
    }
    out = total;
    return true;
}

inline bool try_parse_time_ms(std::string_view raw, bool allow_ms_suffix, int& out_ms) noexcept {
    const std::string clean = trim_both(raw);
    if (clean.empty()) {
        return false;
    }
    constexpr std::int64_t kMaxMs = std::numeric_limits<int>::max();

    if (clean.size() > 2 && clean.compare(clean.size() - 2, 2, "ms") == 0) {
        if (!allow_ms_suffix) {
            return false;
        }
        const std::string_view num_sv(clean.data(), clean.size() - 2);
        std::int64_t ms = 0;
        if (!parse_decimal_to_scaled_int64(num_sv, 0, ms)) {
            return false;
        }
        out_ms = static_cast<int>(ms);
        return true;
    }
    if (clean.back() == 's') {
        const std::string_view num_sv(clean.data(), clean.size() - 1);
        std::int64_t ms = 0;
        if (!parse_decimal_to_scaled_int64(num_sv, 3, ms)) {
            return false;
        }
        out_ms = static_cast<int>(ms);
        return true;
    }

    std::vector<std::string_view> parts;
    std::size_t start = 0;
    while (true) {
        const std::size_t colon = clean.find(':', start);
        if (colon == std::string::npos) {
            parts.push_back(std::string_view(clean).substr(start));
            break;
        }
        parts.push_back(std::string_view(clean).substr(start, colon - start));
        start = colon + 1;
        if (parts.size() >= 3) {
            return false;
        }
    }
    if (parts.empty() || parts.size() > 3) {
        return false;
    }

    std::int64_t hours = 0;
    std::int64_t minutes = 0;
    std::int64_t sec_ms = 0;
    if (parts.size() == 3) {
        if (!parse_all_digits(parts[0], hours) || !parse_all_digits(parts[1], minutes) ||
            !parse_decimal_to_scaled_int64(parts[2], 3, sec_ms)) {
            return false;
        }
    } else if (parts.size() == 2) {
        if (!parse_all_digits(parts[0], minutes) ||
            !parse_decimal_to_scaled_int64(parts[1], 3, sec_ms)) {
            return false;
        }
    } else {
        if (!parse_decimal_to_scaled_int64(parts[0], 3, sec_ms)) {
            return false;
        }
    }

    constexpr std::int64_t kMsPerHour = 3600000;
    constexpr std::int64_t kMsPerMinute = 60000;
    if (hours > kMaxMs / kMsPerHour) {
        return false;
    }
    std::int64_t total = hours * kMsPerHour;
    if (minutes > (kMaxMs - total) / kMsPerMinute) {
        return false;
    }
    total += minutes * kMsPerMinute;
    if (sec_ms > kMaxMs - total) {
        return false;
    }
    total += sec_ms;
    out_ms = static_cast<int>(total);
    return true;
}

namespace xml {

enum class NodeKind {
    Document,
    Element,
    Text,
};

struct Attribute {
    std::string qualified_name;
    std::string prefix;
    std::string local_name;
    std::string ns_uri;
    std::string value;
};

struct Node {
    NodeKind kind = NodeKind::Text;
    std::string qualified_name;
    std::string prefix;
    std::string local_name;
    std::string ns_uri;
    std::vector<Attribute> attrs;
    std::vector<Node> children;
    std::string text;
};

inline void split_qname(std::string_view qname, std::string& prefix, std::string& local) {
    const std::size_t colon = qname.find(':');
    if (colon == std::string_view::npos) {
        prefix.clear();
        local.assign(qname);
    } else {
        prefix.assign(qname.substr(0, colon));
        local.assign(qname.substr(colon + 1));
    }
}

inline bool is_xml_space(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

inline bool is_name_stop(char c) noexcept {
    return is_xml_space(c) || c == '>' || c == '/' || c == '=' || c == '<' || c == '"' || c == '\'';
}

inline bool is_valid_qname(std::string_view name) noexcept {
    if (name.empty()) {
        return false;
    }
    const auto first = static_cast<unsigned char>(name.front());
    if (first < 0x20U || (first >= '0' && first <= '9') || first == '-' || first == '.' ||
        first == ':') {
        return false;
    }
    if (name.back() == ':') {
        return false;
    }
    int colon_count = 0;
    for (char ch : name) {
        const auto c = static_cast<unsigned char>(ch);
        if (c < 0x20U) {
            return false;
        }
        if (ch == ':') {
            ++colon_count;
            if (colon_count > 1) {
                return false;
            }
        }
    }
    return true;
}

inline std::string normalize_line_endings(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    for (std::size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] == '\r') {
            if (i + 1 < raw.size() && raw[i + 1] == '\n') {
                ++i;
            }
            out.push_back('\n');
        } else {
            out.push_back(raw[i]);
        }
    }
    return out;
}

inline bool is_named_entity_token(std::string_view entity) noexcept {
    if (entity.empty()) {
        return false;
    }
    const unsigned char first = static_cast<unsigned char>(entity.front());
    if (!((first >= 'a' && first <= 'z') || (first >= 'A' && first <= 'Z') || first == '_')) {
        return false;
    }
    for (std::size_t k = 1; k < entity.size(); ++k) {
        const unsigned char c = static_cast<unsigned char>(entity[k]);
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_';
        if (!ok) {
            return false;
        }
    }
    return true;
}

inline std::uint32_t lookup_html_entity(std::string_view entity) noexcept {
    struct Entry {
        std::string_view name;
        std::uint32_t cp;
    };
    static constexpr Entry kEntities[] = {
        {"nbsp", 0x00A0U},   {"copy", 0x00A9U},  {"reg", 0x00AEU},   {"trade", 0x2122U},
        {"mdash", 0x2014U},  {"ndash", 0x2013U}, {"hellip", 0x2026U}, {"lsquo", 0x2018U},
        {"rsquo", 0x2019U},  {"ldquo", 0x201CU}, {"rdquo", 0x201DU}, {"middot", 0x00B7U},
        {"bull", 0x2022U},   {"times", 0x00D7U}, {"ensp", 0x2002U},  {"emsp", 0x2003U},
        {"thinsp", 0x2009U},
    };
    for (const auto& entry : kEntities) {
        if (entry.name == entity) {
            return entry.cp;
        }
    }
    return 0;
}

inline bool decode_entities(std::string_view raw, std::string& out, Error& err) {
    out.clear();
    out.reserve(raw.size());
    std::size_t i = 0;
    while (i < raw.size()) {
        if (raw[i] == '\r') {
            if (i + 1 < raw.size() && raw[i + 1] == '\n') {
                ++i;
            }
            out.push_back('\n');
            ++i;
            continue;
        }
        if (raw[i] != '&') {
            out.push_back(raw[i++]);
            continue;
        }
        const std::size_t semi = raw.find(';', i + 1);
        if (semi == std::string_view::npos || semi - i > 32) {
            err = Error{ErrorCode::XmlParseError, "Invalid or unterminated XML entity reference."};
            return false;
        }
        const std::string_view entity = raw.substr(i + 1, semi - i - 1);
        if (entity == "amp") {
            out.push_back('&');
        } else if (entity == "lt") {
            out.push_back('<');
        } else if (entity == "gt") {
            out.push_back('>');
        } else if (entity == "quot") {
            out.push_back('"');
        } else if (entity == "apos") {
            out.push_back('\'');
        } else if (entity.size() >= 2 && entity[0] == '#') {
            bool hex = false;
            std::size_t start = 1;
            if (entity[1] == 'x' || entity[1] == 'X') {
                hex = true;
                start = 2;
            }
            if (start >= entity.size()) {
                err = Error{ErrorCode::XmlParseError, "Empty numeric XML character reference."};
                return false;
            }
            std::uint32_t cp = 0;
            for (std::size_t k = start; k < entity.size(); ++k) {
                const char c = entity[k];
                std::uint32_t digit = 0;
                if (c >= '0' && c <= '9') {
                    digit = static_cast<std::uint32_t>(c - '0');
                } else if (hex && c >= 'a' && c <= 'f') {
                    digit = static_cast<std::uint32_t>(10 + (c - 'a'));
                } else if (hex && c >= 'A' && c <= 'F') {
                    digit = static_cast<std::uint32_t>(10 + (c - 'A'));
                } else {
                    err = Error{ErrorCode::XmlParseError,
                                "Invalid digit in numeric XML character reference."};
                    return false;
                }
                cp = cp * (hex ? 16U : 10U) + digit;
                if (cp > 0x10FFFFU) {
                    err = Error{ErrorCode::XmlParseError,
                                "XML character reference out of Unicode range."};
                    return false;
                }
            }
            if (cp == 0 || (cp >= 0xD800U && cp <= 0xDFFFU)) {
                err = Error{ErrorCode::XmlParseError, "Invalid Unicode scalar value in XML."};
                return false;
            }
            append_utf8(out, cp);
        } else if (const std::uint32_t html_cp = lookup_html_entity(entity); html_cp != 0) {
            append_utf8(out, html_cp);
        } else if (is_named_entity_token(entity)) {
            out.append(raw.substr(i, semi - i + 1));
        } else {
            err = Error{ErrorCode::XmlParseError, "Unknown XML entity reference."};
            return false;
        }
        i = semi + 1;
    }
    return true;
}

class Parser {
public:
    explicit Parser(std::string_view src) : src_(src) {
        if (src_.size() >= 3 && static_cast<unsigned char>(src_[0]) == 0xEFU &&
            static_cast<unsigned char>(src_[1]) == 0xBBU &&
            static_cast<unsigned char>(src_[2]) == 0xBFU) {
            pos_ = 3;
        }
    }

    Result<Node> parse() {
        Node doc;
        doc.kind = NodeKind::Document;

        std::unordered_map<std::string, std::string> root_ns;
        root_ns.emplace("xml", std::string(NS_XML));
        root_ns.emplace("xmlns", std::string(NS_XMLNS));

        bool saw_root = false;
        while (pos_ < src_.size()) {
            if (src_[pos_] == '<') {
                if (starts_with("<?")) {
                    if (!skip_pi()) {
                        return err_;
                    }
                } else if (starts_with("<!--")) {
                    if (!skip_comment()) {
                        return err_;
                    }
                } else if (starts_with("<!DOCTYPE")) {
                    if (saw_root) {
                        return Error{ErrorCode::XmlParseError,
                                     "Unexpected DOCTYPE declaration after root element."};
                    }
                    if (!skip_doctype()) {
                        return err_;
                    }
                } else if (starts_with("</") || starts_with("<![CDATA[")) {
                    return Error{ErrorCode::XmlParseError,
                                 "Unexpected markup outside root element."};
                } else {
                    if (saw_root) {
                        return Error{ErrorCode::XmlParseError,
                                     "Multiple root elements in XML document."};
                    }
                    Node root_el;
                    if (!parse_element(root_ns, std::string_view{}, 0, root_el)) {
                        return err_;
                    }
                    doc.children.push_back(std::move(root_el));
                    saw_root = true;
                }
            } else {
                const char c = src_[pos_];
                if (!is_xml_space(c)) {
                    return Error{ErrorCode::XmlParseError,
                                 "Unexpected character data outside root element."};
                }
                ++pos_;
            }
        }

        if (!saw_root) {
            return Error{ErrorCode::XmlParseError, "XML document has no root element."};
        }
        return doc;
    }

private:
    static constexpr int kMaxDepth = 128;

    std::string_view src_;
    std::size_t pos_ = 0;
    Error err_;

    bool starts_with(std::string_view prefix) const noexcept {
        return src_.substr(pos_, prefix.size()) == prefix;
    }

    void skip_ws() noexcept {
        while (pos_ < src_.size() && is_xml_space(src_[pos_])) {
            ++pos_;
        }
    }

    bool skip_pi() {
        pos_ += 2;
        const std::size_t end = src_.find("?>", pos_);
        if (end == std::string_view::npos) {
            err_ = Error{ErrorCode::XmlParseError, "Unterminated processing instruction."};
            return false;
        }
        pos_ = end + 2;
        return true;
    }

    bool skip_comment() {
        pos_ += 4;
        const std::size_t end = src_.find("-->", pos_);
        if (end == std::string_view::npos) {
            err_ = Error{ErrorCode::XmlParseError, "Unterminated XML comment."};
            return false;
        }
        pos_ = end + 3;
        return true;
    }

    bool skip_doctype() {
        pos_ += 9;
        int bracket_depth = 0;
        while (pos_ < src_.size()) {
            const char c = src_[pos_];
            if (c == '"' || c == '\'') {
                const char quote = c;
                ++pos_;
                const std::size_t end_q = src_.find(quote, pos_);
                if (end_q == std::string_view::npos) {
                    err_ = Error{ErrorCode::XmlParseError, "Unterminated string in DOCTYPE."};
                    return false;
                }
                pos_ = end_q + 1;
            } else if (c == '[') {
                ++bracket_depth;
                ++pos_;
            } else if (c == ']') {
                if (bracket_depth > 0) {
                    --bracket_depth;
                }
                ++pos_;
            } else if (c == '>' && bracket_depth == 0) {
                ++pos_;
                return true;
            } else {
                ++pos_;
            }
        }
        err_ = Error{ErrorCode::XmlParseError, "Unterminated DOCTYPE declaration."};
        return false;
    }

    std::string_view read_name() noexcept {
        const std::size_t start = pos_;
        while (pos_ < src_.size() && !is_name_stop(src_[pos_])) {
            ++pos_;
        }
        return src_.substr(start, pos_ - start);
    }

    bool parse_element(const std::unordered_map<std::string, std::string>& parent_ns,
                       std::string_view parent_default_ns,
                       int depth,
                       Node& out) {
        if (depth >= kMaxDepth) {
            err_ = Error{ErrorCode::XmlParseError, "XML nesting depth limit exceeded."};
            return false;
        }
        ++pos_;
        const std::string_view qname = read_name();
        if (!is_valid_qname(qname)) {
            err_ = Error{ErrorCode::XmlParseError, "Invalid XML element tag name."};
            return false;
        }

        out.kind = NodeKind::Element;
        out.qualified_name.assign(qname);
        split_qname(qname, out.prefix, out.local_name);

        std::vector<Attribute> raw_attrs;
        bool self_closing = false;

        while (true) {
            skip_ws();
            if (pos_ >= src_.size()) {
                err_ = Error{ErrorCode::XmlParseError, "Unexpected end of XML inside start tag."};
                return false;
            }
            if (src_[pos_] == '/') {
                if (pos_ + 1 >= src_.size() || src_[pos_ + 1] != '>') {
                    err_ = Error{ErrorCode::XmlParseError, "Malformed self-closing XML tag."};
                    return false;
                }
                pos_ += 2;
                self_closing = true;
                break;
            }
            if (src_[pos_] == '>') {
                ++pos_;
                break;
            }

            const std::string_view attr_name = read_name();
            if (!is_valid_qname(attr_name)) {
                err_ = Error{ErrorCode::XmlParseError, "Malformed XML attribute name."};
                return false;
            }
            for (const auto& existing : raw_attrs) {
                if (existing.qualified_name == attr_name) {
                    err_ = Error{ErrorCode::XmlParseError,
                                 "Duplicate XML attribute \"" + std::string(attr_name) + "\"."};
                    return false;
                }
            }
            skip_ws();
            if (pos_ >= src_.size() || src_[pos_] != '=') {
                err_ = Error{ErrorCode::XmlParseError, "Expected '=' after XML attribute name."};
                return false;
            }
            ++pos_;
            skip_ws();
            if (pos_ >= src_.size() || (src_[pos_] != '"' && src_[pos_] != '\'')) {
                err_ = Error{ErrorCode::XmlParseError, "Expected quoted XML attribute value."};
                return false;
            }
            const char quote = src_[pos_++];
            const std::size_t val_end = src_.find(quote, pos_);
            if (val_end == std::string_view::npos) {
                err_ = Error{ErrorCode::XmlParseError, "Unterminated XML attribute value."};
                return false;
            }
            const std::string_view raw_val = src_.substr(pos_, val_end - pos_);
            pos_ = val_end + 1;

            Attribute attr;
            attr.qualified_name.assign(attr_name);
            split_qname(attr_name, attr.prefix, attr.local_name);
            if (!decode_entities(raw_val, attr.value, err_)) {
                return false;
            }
            raw_attrs.push_back(std::move(attr));
        }

        const std::unordered_map<std::string, std::string>* active_ns = &parent_ns;
        std::unordered_map<std::string, std::string> local_ns;
        std::string_view default_ns = parent_default_ns;
        std::string local_default_ns;

        for (const auto& attr : raw_attrs) {
            if (attr.qualified_name == "xmlns") {
                local_default_ns = attr.value;
                default_ns = local_default_ns;
            } else if (attr.prefix == "xmlns" && !attr.local_name.empty()) {
                if (active_ns == &parent_ns) {
                    local_ns = parent_ns;
                    active_ns = &local_ns;
                }
                local_ns[attr.local_name] = attr.value;
            }
        }

        if (out.prefix.empty()) {
            out.ns_uri.assign(default_ns);
        } else {
            const auto found = active_ns->find(out.prefix);
            if (found != active_ns->end()) {
                out.ns_uri = found->second;
            }
        }

        out.attrs.reserve(raw_attrs.size());
        for (auto& attr : raw_attrs) {
            if (attr.qualified_name == "xmlns" || attr.prefix == "xmlns") {
                attr.ns_uri.assign(NS_XMLNS);
            } else if (!attr.prefix.empty()) {
                const auto found = active_ns->find(attr.prefix);
                if (found != active_ns->end()) {
                    attr.ns_uri = found->second;
                }
            }
            if (attr.ns_uri != NS_XMLNS && !attr.ns_uri.empty()) {
                for (const auto& existing : out.attrs) {
                    if (existing.ns_uri == attr.ns_uri && existing.local_name == attr.local_name) {
                        err_ = Error{ErrorCode::XmlParseError,
                                     "Duplicate expanded XML attribute name \"" + attr.local_name +
                                         "\"."};
                        return false;
                    }
                }
            }
            out.attrs.push_back(std::move(attr));
        }

        if (self_closing) {
            return true;
        }

        while (pos_ < src_.size()) {
            if (src_[pos_] != '<') {
                const std::size_t next_lt = src_.find('<', pos_);
                const std::size_t end = next_lt == std::string_view::npos ? src_.size() : next_lt;
                std::string decoded;
                if (!decode_entities(src_.substr(pos_, end - pos_), decoded, err_)) {
                    return false;
                }
                Node text_node;
                text_node.kind = NodeKind::Text;
                text_node.text = std::move(decoded);
                out.children.push_back(std::move(text_node));
                pos_ = end;
            } else if (starts_with("<!--")) {
                if (!skip_comment()) {
                    return false;
                }
            } else if (starts_with("<![CDATA[")) {
                pos_ += 9;
                const std::size_t end = src_.find("]]>", pos_);
                if (end == std::string_view::npos) {
                    err_ = Error{ErrorCode::XmlParseError, "Unterminated CDATA section."};
                    return false;
                }
                Node text_node;
                text_node.kind = NodeKind::Text;
                text_node.text = normalize_line_endings(src_.substr(pos_, end - pos_));
                out.children.push_back(std::move(text_node));
                pos_ = end + 3;
            } else if (starts_with("<?")) {
                if (!skip_pi()) {
                    return false;
                }
            } else if (starts_with("</")) {
                pos_ += 2;
                const std::string_view close_name = read_name();
                skip_ws();
                if (pos_ >= src_.size() || src_[pos_] != '>') {
                    err_ = Error{ErrorCode::XmlParseError, "Malformed XML closing tag."};
                    return false;
                }
                ++pos_;
                if (close_name != out.qualified_name) {
                    err_ = Error{ErrorCode::XmlParseError,
                                 "Mismatched XML closing tag </" + std::string(close_name) +
                                     "> for <" + out.qualified_name + ">."};
                    return false;
                }
                return true;
            } else {
                Node child;
                if (!parse_element(*active_ns, default_ns, depth + 1, child)) {
                    return false;
                }
                out.children.push_back(std::move(child));
            }
        }

        err_ = Error{ErrorCode::XmlParseError,
                     "Unclosed XML element <" + out.qualified_name + ">."};
        return false;
    }
};

inline Result<Node> parse(std::string_view xml) {
    Parser parser(xml);
    return parser.parse();
}

inline const Node* document_element(const Node& doc) noexcept {
    for (const auto& child : doc.children) {
        if (child.kind == NodeKind::Element) {
            return &child;
        }
    }
    return nullptr;
}

inline void collect_by_tag_name(const Node& node,
                                std::string_view name,
                                std::vector<const Node*>& out) {
    for (const auto& child : node.children) {
        if (child.kind != NodeKind::Element) {
            continue;
        }
        if (child.local_name == name || child.qualified_name == name) {
            out.push_back(&child);
        }
        collect_by_tag_name(child, name, out);
    }
}

inline void collect_by_tag_name_ns(const Node& node,
                                   std::string_view ns_uri,
                                   std::string_view local_name,
                                   std::vector<const Node*>& out) {
    for (const auto& child : node.children) {
        if (child.kind != NodeKind::Element) {
            continue;
        }
        if (child.ns_uri == ns_uri && child.local_name == local_name) {
            out.push_back(&child);
        }
        collect_by_tag_name_ns(child, ns_uri, local_name, out);
    }
}

inline std::vector<const Node*> get_elements_by_tag_name(const Node& node, std::string_view name) {
    std::vector<const Node*> out;
    collect_by_tag_name(node, name, out);
    return out;
}

inline std::vector<const Node*> get_elements_by_tag_name_ns(const Node& node,
                                                            std::string_view ns_uri,
                                                            std::string_view local_name) {
    std::vector<const Node*> out;
    collect_by_tag_name_ns(node, ns_uri, local_name, out);
    return out;
}

inline void collect_by_tag_name_ns_or_empty(const Node& node,
                                             std::string_view ns_uri,
                                             std::string_view local_name,
                                             std::vector<const Node*>& out) {
    for (const auto& child : node.children) {
        if (child.kind != NodeKind::Element) {
            continue;
        }
        if (child.local_name == local_name && (child.ns_uri == ns_uri || child.ns_uri.empty())) {
            out.push_back(&child);
        }
        collect_by_tag_name_ns_or_empty(child, ns_uri, local_name, out);
    }
}

inline std::vector<const Node*> get_elements_by_tag_name_compat(const Node& node,
                                                                std::string_view ns_uri,
                                                                std::string_view local_name) {
    std::vector<const Node*> out = get_elements_by_tag_name_ns(node, ns_uri, local_name);
    if (out.empty()) {
        collect_by_tag_name_ns_or_empty(node, ns_uri, local_name, out);
    }
    return out;
}

inline void collect_by_tag_name_ns_or_qname(const Node& node,
                                            std::string_view ns_uri,
                                            std::string_view local_name,
                                            std::string_view fallback_qname,
                                            std::vector<const Node*>& out) {
    for (const auto& child : node.children) {
        if (child.kind != NodeKind::Element) {
            continue;
        }
        if ((child.ns_uri == ns_uri && child.local_name == local_name) ||
            (child.ns_uri.empty() && child.qualified_name == fallback_qname)) {
            out.push_back(&child);
        }
        collect_by_tag_name_ns_or_qname(child, ns_uri, local_name, fallback_qname, out);
    }
}

inline std::vector<const Node*> get_elements_by_tag_name_ns_or_qname(const Node& node,
                                                                     std::string_view ns_uri,
                                                                     std::string_view local_name,
                                                                     std::string_view fallback_qname) {
    std::vector<const Node*> out;
    collect_by_tag_name_ns_or_qname(node, ns_uri, local_name, fallback_qname, out);
    return out;
}

inline void collect_by_tag_name_itunes_ns(const Node& node,
                                          std::string_view local_name,
                                          std::vector<const Node*>& out) {
    for (const auto& child : node.children) {
        if (child.kind != NodeKind::Element) {
            continue;
        }
        if (child.local_name == local_name &&
            (child.ns_uri == NS_ITUNES || child.ns_uri == NS_ITUNES_LEGACY)) {
            out.push_back(&child);
        }
        collect_by_tag_name_itunes_ns(child, local_name, out);
    }
}

inline void collect_by_tag_name_itunes_compat(const Node& node,
                                              std::string_view local_name,
                                              std::vector<const Node*>& out) {
    for (const auto& child : node.children) {
        if (child.kind != NodeKind::Element) {
            continue;
        }
        if (child.local_name == local_name &&
            (child.ns_uri == NS_ITUNES || child.ns_uri == NS_ITUNES_LEGACY ||
             child.ns_uri == NS_TT || child.ns_uri.empty())) {
            out.push_back(&child);
        }
        collect_by_tag_name_itunes_compat(child, local_name, out);
    }
}

inline std::vector<const Node*> get_elements_by_tag_name_itunes(const Node& node,
                                                                std::string_view local_name) {
    std::vector<const Node*> out;
    collect_by_tag_name_itunes_ns(node, local_name, out);
    if (out.empty()) {
        collect_by_tag_name_itunes_compat(node, local_name, out);
    }
    return out;
}

inline bool is_tt_element(const Node& el, std::string_view local_name) noexcept {
    return el.local_name == local_name && (el.ns_uri == NS_TT || el.ns_uri.empty());
}

inline bool is_br_element(const Node& el) noexcept {
    return el.local_name == "br" &&
           (el.ns_uri == NS_TT || el.ns_uri == NS_ITUNES || el.ns_uri == NS_ITUNES_LEGACY ||
            el.ns_uri.empty());
}

inline std::optional<std::string> get_attribute(const Node& el, std::string_view qname) {
    for (const auto& attr : el.attrs) {
        if (attr.qualified_name == qname) {
            return attr.value;
        }
    }
    return std::nullopt;
}

inline std::optional<std::string> get_attribute_ns(const Node& el,
                                                   std::string_view ns_uri,
                                                   std::string_view local_name) {
    for (const auto& attr : el.attrs) {
        if (attr.ns_uri == ns_uri && attr.local_name == local_name) {
            return attr.value;
        }
    }
    return std::nullopt;
}

inline std::optional<std::string> get_attr_compat(const Node& el,
                                                  std::string_view ns_uri,
                                                  std::string_view local_name,
                                                  std::string_view fallback_name = {}) {
    if (!ns_uri.empty()) {
        if (auto ns_val = get_attribute_ns(el, ns_uri, local_name);
            ns_val.has_value() && !ns_val->empty()) {
            return ns_val;
        }
    }
    if (!fallback_name.empty()) {
        for (const auto& attr : el.attrs) {
            if (attr.ns_uri.empty() && attr.qualified_name == fallback_name &&
                !attr.value.empty()) {
                return attr.value;
            }
        }
    }
    for (const auto& attr : el.attrs) {
        if (attr.ns_uri.empty() && attr.prefix.empty() && attr.local_name == local_name) {
            return attr.value;
        }
    }
    return std::nullopt;
}

inline std::optional<std::string> get_itunes_attr(const Node& el, std::string_view local_name) {
    if (auto ns_val = get_attribute_ns(el, NS_ITUNES, local_name);
        ns_val.has_value() && !ns_val->empty()) {
        return ns_val;
    }
    if (auto legacy_val = get_attribute_ns(el, NS_ITUNES_LEGACY, local_name);
        legacy_val.has_value() && !legacy_val->empty()) {
        return legacy_val;
    }
    for (const auto& attr : el.attrs) {
        if (attr.ns_uri.empty() && attr.prefix == "itunes" && attr.local_name == local_name &&
            !attr.value.empty()) {
            return attr.value;
        }
    }
    for (const auto& attr : el.attrs) {
        if (attr.ns_uri.empty() && attr.prefix.empty() && attr.local_name == local_name) {
            return attr.value;
        }
    }
    return std::nullopt;
}

inline void append_text_content(const Node& node, std::string& out) {
    if (node.kind == NodeKind::Text) {
        out += node.text;
        return;
    }
    if (node.kind == NodeKind::Element && is_br_element(node)) {
        out.push_back('\n');
        return;
    }
    for (const auto& child : node.children) {
        append_text_content(child, out);
    }
}

inline std::string text_content(const Node& node) {
    std::string out;
    append_text_content(node, out);
    return out;
}

} // namespace xml

struct SidecarEntry {
    std::vector<SubLyricContent> translations;
    std::vector<SubLyricContent> romanizations;
    std::vector<std::pair<std::size_t, SubLyricContent>> bg_translations;
    std::vector<std::pair<std::size_t, SubLyricContent>> bg_romanizations;
};

struct TimingRange {
    bool has_timing = false;
    int start_time = 0;
    int end_time = 0;
};

struct WordContext {
    bool has_timing = false;
    int start_time = 0;
    int end_time = 0;
    TimingRange line_timing;
    bool preserve_newlines = false;
    bool obscene = false;
    std::optional<int> empty_beat;
};

struct ParsedState {
    std::string full_text;
    std::string pending_leading_text;
    std::vector<Syllable> words;
    std::vector<SubLyricContent> translations;
    std::vector<SubLyricContent> romanizations;
    std::vector<std::pair<std::size_t, SubLyricContent>> bg_translations;
    std::vector<std::pair<std::size_t, SubLyricContent>> bg_romanizations;
    std::vector<BackgroundVocal> background_vocals;
};

struct ExtractedSubPair {
    std::optional<SubLyricContent> main;
    std::vector<SubLyricContent> bgs;
};

class TtmlDocParser {
public:
    explicit TtmlDocParser(const ParseOptions& options) : options_(options) {}

    Result<TtmlResult> parse(std::string_view xml_str) {
        if (xml_str.empty()) {
            return Error{ErrorCode::InvalidArgument, "Input must be a non-empty XML string."};
        }

        auto doc_res = xml::parse(xml_str);
        if (!doc_res) {
            return doc_res.error();
        }
        const xml::Node& doc = doc_res.value();

        TtmlResult result;
        std::unordered_map<std::string, SidecarEntry> sidecar;
        parse_head(doc, result.metadata, sidecar);
        if (fatal_error_.has_value()) {
            return *fatal_error_;
        }

        if (const xml::Node* root = xml::document_element(doc)) {
            if (auto lang = xml::get_attr_compat(*root, NS_XML, "lang");
                lang.has_value() && !lang->empty()) {
                result.metadata.language = *lang;
            }
            if (auto timing = xml::get_itunes_attr(*root, "timing");
                timing.has_value()) {
                if (*timing == "Word") {
                    result.metadata.timing_mode = TimingMode::Word;
                } else if (*timing == "Line") {
                    result.metadata.timing_mode = TimingMode::Line;
                }
            }
        }

        parse_body(doc, result, sidecar);
        if (fatal_error_.has_value()) {
            return *fatal_error_;
        }

        if (result.metadata.timing_mode == TimingMode::Unknown) {
            result.metadata.timing_mode = infer_timing_mode(result.lines);
        }

        result.diagnostics = std::move(diagnostics_);
        return result;
    }

private:
    ParseOptions options_;
    int auto_line_id_ = 0;
    std::vector<Diagnostic> diagnostics_;
    std::optional<Error> fatal_error_;

    bool parse_time_attr(std::string_view raw, std::string_view attr_name, int& out_ms) {
        if (try_parse_time_ms(raw, options_.allow_ms_suffix, out_ms)) {
            return true;
        }
        out_ms = 0;
        std::string msg = "Invalid time value \"" + std::string(raw) + "\" in attribute \"" +
                          std::string(attr_name) + "\".";
        diagnostics_.push_back(Diagnostic{DiagnosticCode::InvalidTime, msg});
        if (options_.strict_time_parsing && !fatal_error_.has_value()) {
            fatal_error_ = Error{ErrorCode::TimeParseError, std::move(msg)};
        }
        return false;
    }

    bool parse_obscene_attr(const xml::Node& el) {
        const auto raw = xml::get_attr_compat(el, NS_AMLL, "obscene", "amll:obscene");
        if (!raw.has_value()) {
            return false;
        }
        const std::string clean = trim_both(*raw);
        if (clean.empty()) {
            return false;
        }
        if (ascii_iequals(clean, "true") || clean == "1") {
            return true;
        }
        if (ascii_iequals(clean, "false") || clean == "0") {
            return false;
        }
        diagnostics_.push_back(
            Diagnostic{DiagnosticCode::InvalidAttributeValue,
                       "Invalid amll:obscene value \"" + clean + "\"."});
        return false;
    }

    std::optional<int> parse_empty_beat_attr(const xml::Node& el) {
        const auto raw = xml::get_attr_compat(el, NS_AMLL, "empty-beat", "amll:empty-beat");
        if (!raw.has_value()) {
            return std::nullopt;
        }
        const std::string clean = trim_both(*raw);
        if (clean.empty()) {
            return std::nullopt;
        }
        int parsed = 0;
        if (!parse_nonneg_int_strict(clean, parsed)) {
            diagnostics_.push_back(
                Diagnostic{DiagnosticCode::InvalidAttributeValue,
                           "Invalid amll:empty-beat value \"" + clean + "\"."});
            return std::nullopt;
        }
        return parsed;
    }

    static TimingMode infer_timing_mode(const std::vector<LyricLine>& lines) noexcept {
        for (const auto& line : lines) {
            if (line.words.size() > 1) {
                return TimingMode::Word;
            }
            for (const auto& bg : line.background_vocals) {
                if (bg.words.size() > 1) {
                    return TimingMode::Word;
                }
            }
            if (line.background_vocal.has_value() && line.background_vocal->words.size() > 1) {
                return TimingMode::Word;
            }
        }
        return TimingMode::Line;
    }

    static bool is_zero_fallback_word(const std::vector<Syllable>& words) noexcept {
        return words.size() == 1 && words[0].start_time == 0 && words[0].end_time == 0;
    }

    static void deduplicate_metadata(Metadata& meta) {
        dedupe_in_place(meta.title);
        dedupe_in_place(meta.artist);
        dedupe_in_place(meta.album);
        dedupe_in_place(meta.isrc);
        dedupe_in_place(meta.author_ids);
        dedupe_in_place(meta.author_names);
        dedupe_in_place(meta.songwriters);
        dedupe_in_place(meta.platform_ids.ncm_music_id);
        dedupe_in_place(meta.platform_ids.qq_music_id);
        dedupe_in_place(meta.platform_ids.spotify_id);
        dedupe_in_place(meta.platform_ids.apple_music_id);
        for (auto& [key, values] : meta.raw_properties) {
            (void)key;
            dedupe_in_place(values);
        }
    }

    void parse_head(const xml::Node& doc,
                    Metadata& meta,
                    std::unordered_map<std::string, SidecarEntry>& sidecar) {
        const auto heads = xml::get_elements_by_tag_name_compat(doc, NS_TT, "head");
        if (heads.empty()) {
            return;
        }
        for (const xml::Node* head : heads) {
            parse_ttm_elements(*head, meta);
            parse_amll_meta(*head, meta);
            parse_itunes_extensions(*head, meta, sidecar);
        }
        deduplicate_metadata(meta);
    }

    static void parse_ttm_elements(const xml::Node& head, Metadata& meta) {
        const auto titles =
            xml::get_elements_by_tag_name_ns_or_qname(head, NS_TTM, "title", "ttm:title");
        for (const xml::Node* title_el : titles) {
            const std::string title_text = trim_both(xml::text_content(*title_el));
            if (!title_text.empty()) {
                meta.title.push_back(title_text);
            }
        }

        const auto agents =
            xml::get_elements_by_tag_name_ns_or_qname(head, NS_TTM, "agent", "ttm:agent");
        for (const xml::Node* agent_el : agents) {
            const auto id = xml::get_attr_compat(*agent_el, NS_XML, "id");
            if (!id.has_value() || id->empty()) {
                continue;
            }
            Agent agent;
            agent.id = *id;
            if (auto type = xml::get_attr_compat(*agent_el, NS_TTM, "type", "ttm:type");
                type.has_value() && !type->empty()) {
                agent.type = *type;
            }
            const auto names =
                xml::get_elements_by_tag_name_ns_or_qname(*agent_el, NS_TTM, "name", "ttm:name");
            for (const xml::Node* name_el : names) {
                const std::string raw_name = trim_both(xml::text_content(*name_el));
                if (!raw_name.empty()) {
                    agent.name = raw_name;
                    break;
                }
            }
            meta.agents[*id] = std::move(agent);
        }
    }

    static void parse_amll_meta(const xml::Node& head, Metadata& meta) {
        const auto metas =
            xml::get_elements_by_tag_name_ns_or_qname(head, NS_AMLL, "meta", "amll:meta");
        for (const xml::Node* el : metas) {
            const auto key = xml::get_attr_compat(*el, NS_AMLL, "key", "amll:key");
            const auto raw_value = xml::get_attr_compat(*el, NS_AMLL, "value", "amll:value");
            if (!key.has_value() || key->empty() || !raw_value.has_value() || raw_value->empty()) {
                continue;
            }
            const std::string value = trim_both(*raw_value);
            if (value.empty()) {
                continue;
            }
            if (*key == "musicName") {
                meta.title.push_back(value);
            } else if (*key == "artists") {
                meta.artist.push_back(value);
            } else if (*key == "album") {
                meta.album.push_back(value);
            } else if (*key == "isrc") {
                meta.isrc.push_back(value);
            } else if (*key == "ttmlAuthorGithub") {
                meta.author_ids.push_back(value);
            } else if (*key == "ttmlAuthorGithubLogin") {
                meta.author_names.push_back(value);
            } else if (*key == "ncmMusicId") {
                meta.platform_ids.ncm_music_id.push_back(value);
            } else if (*key == "qqMusicId") {
                meta.platform_ids.qq_music_id.push_back(value);
            } else if (*key == "spotifyId") {
                meta.platform_ids.spotify_id.push_back(value);
            } else if (*key == "appleMusicId") {
                meta.platform_ids.apple_music_id.push_back(value);
            } else {
                append_raw_property(meta.raw_properties, *key, value);
            }
        }
    }

    ExtractedSubPair extract_sub_content(const LyricBase& base,
                                         const std::optional<std::string>& lang,
                                         const std::optional<std::string>& type,
                                         bool ignore_words) const {
        ExtractedSubPair out;
        const std::string main_text = normalize_text(base.text, true);
        const bool has_main_words = !ignore_words && !base.words.empty();
        if (!main_text.empty() || has_main_words) {
            SubLyricContent main;
            main.text = main_text;
            if (lang.has_value() && !lang->empty()) {
                main.language = *lang;
            }
            if (type.has_value() && !type->empty()) {
                main.type = *type;
            }
            if (has_main_words && !is_zero_fallback_word(base.words)) {
                main.words = base.words;
            }
            out.main = std::move(main);
        }

        for (const BackgroundVocal& bg_vocal : base.background_vocals) {
            const std::string bg_text = normalize_text(bg_vocal.text, true);
            const bool has_bg_words = !ignore_words && !bg_vocal.words.empty();
            if (!bg_text.empty() || has_bg_words) {
                SubLyricContent bg;
                bg.text = bg_text;
                if (lang.has_value() && !lang->empty()) {
                    bg.language = *lang;
                }
                if (type.has_value() && !type->empty()) {
                    bg.type = *type;
                }
                if (has_bg_words && !is_zero_fallback_word(bg_vocal.words)) {
                    bg.words = bg_vocal.words;
                }
                out.bgs.push_back(std::move(bg));
            }
        }

        return out;
    }

    void parse_itunes_extensions(const xml::Node& head,
                                 Metadata& meta,
                                 std::unordered_map<std::string, SidecarEntry>& sidecar) {
        const auto itunes_metas = xml::get_elements_by_tag_name_itunes(head, "iTunesMetadata");
        for (const xml::Node* itunes_meta : itunes_metas) {
            const auto writers_containers =
                xml::get_elements_by_tag_name_itunes(*itunes_meta, "songwriters");
            for (const xml::Node* writers_container : writers_containers) {
                const auto writers =
                    xml::get_elements_by_tag_name_itunes(*writers_container, "songwriter");
                for (const xml::Node* writer : writers) {
                    const std::string name = trim_both(xml::text_content(*writer));
                    if (!name.empty()) {
                        meta.songwriters.push_back(name);
                    }
                }
            }

            auto process_entries = [&](std::string_view container_tag,
                                       std::string_view item_tag,
                                       bool is_translation) {
                const auto containers =
                    xml::get_elements_by_tag_name_itunes(*itunes_meta, container_tag);
                for (const xml::Node* container : containers) {
                    const auto items = xml::get_elements_by_tag_name_itunes(*container, item_tag);
                    for (const xml::Node* item : items) {
                        const auto lang = xml::get_attr_compat(*item, NS_XML, "lang");
                        const bool item_preserve = resolve_preserve_newlines(*item, false);
                        const auto type = is_translation
                                              ? xml::get_attribute(*item, "type")
                                              : std::optional<std::string>{};
                        const auto text_nodes = xml::get_elements_by_tag_name_itunes(*item, "text");
                        for (const xml::Node* text_node : text_nodes) {
                            const auto for_id = xml::get_attribute(*text_node, "for");
                            if (!for_id.has_value() || for_id->empty()) {
                                continue;
                            }
                            const LyricBase parsed =
                                parse_common_content(*text_node, {}, item_preserve);
                            ExtractedSubPair pair = extract_sub_content(parsed, lang, type, false);
                            SidecarEntry& entry = sidecar[*for_id];
                            if (pair.main.has_value()) {
                                if (is_translation) {
                                    entry.translations.push_back(std::move(*pair.main));
                                } else {
                                    entry.romanizations.push_back(std::move(*pair.main));
                                }
                            }
                            for (std::size_t idx = 0; idx < pair.bgs.size(); ++idx) {
                                if (is_translation) {
                                    entry.bg_translations.emplace_back(idx, std::move(pair.bgs[idx]));
                                } else {
                                    entry.bg_romanizations.emplace_back(idx,
                                                                        std::move(pair.bgs[idx]));
                                }
                            }
                        }
                    }
                }
            };

            process_entries("translations", "translation", true);
            process_entries("transliterations", "transliteration", false);
        }
    }

    static bool div_has_direct_p(const xml::Node& div) noexcept {
        for (const auto& child : div.children) {
            if (child.kind == xml::NodeKind::Element && xml::is_tt_element(child, "p")) {
                return true;
            }
        }
        return false;
    }

    static bool div_has_child_div(const xml::Node& div) noexcept {
        for (const auto& child : div.children) {
            if (child.kind == xml::NodeKind::Element && xml::is_tt_element(child, "div")) {
                return true;
            }
        }
        return false;
    }

    void process_div_element(const xml::Node& div,
                             TtmlResult& result,
                             const std::unordered_map<std::string, SidecarEntry>& sidecar,
                             const std::optional<std::string>& inherited_song_part,
                             int& current_block_index) {
        std::optional<std::string> song_part = xml::get_itunes_attr(div, "song-part");
        if (!song_part.has_value() || song_part->empty()) {
            song_part = xml::get_itunes_attr(div, "songPart");
        }
        if (!song_part.has_value() || song_part->empty()) {
            song_part = inherited_song_part;
        }

        const bool allocates_block = div_has_direct_p(div) || !div_has_child_div(div);
        int own_block_index = current_block_index;
        if (allocates_block) {
            own_block_index = ++current_block_index;
        }

        for (const auto& child : div.children) {
            if (child.kind != xml::NodeKind::Element) {
                continue;
            }
            if (xml::is_tt_element(child, "div")) {
                process_div_element(child, result, sidecar, song_part, current_block_index);
            } else if (xml::is_tt_element(child, "p")) {
                process_line_element(child, result.lines, sidecar, song_part, own_block_index);
            }
        }
    }

    void parse_body(const xml::Node& doc,
                    TtmlResult& result,
                    const std::unordered_map<std::string, SidecarEntry>& sidecar) {
        const auto bodies = xml::get_elements_by_tag_name_compat(doc, NS_TT, "body");
        if (bodies.empty()) {
            return;
        }
        int current_block_index = 0;

        for (const xml::Node* body : bodies) {
            for (const auto& child : body->children) {
                if (child.kind != xml::NodeKind::Element) {
                    continue;
                }
                if (xml::is_tt_element(child, "div")) {
                    process_div_element(child,
                                        result,
                                        sidecar,
                                        std::nullopt,
                                        current_block_index);
                } else if (xml::is_tt_element(child, "p")) {
                    ++current_block_index;
                    process_line_element(child,
                                         result.lines,
                                         sidecar,
                                         std::nullopt,
                                         current_block_index);
                }
            }
        }
    }

    void process_line_element(const xml::Node& p,
                              std::vector<LyricLine>& lines,
                              const std::unordered_map<std::string, SidecarEntry>& sidecar,
                              const std::optional<std::string>& song_part,
                              int block_index) {
        auto id = xml::get_itunes_attr(p, "key");
        if (!id.has_value() || id->empty()) {
            if (options_.require_line_key) {
                return;
            }
        }

        LyricBase base = parse_common_content(p);
        if (base.text.empty() && base.words.empty() && base.background_vocals.empty()) {
            return;
        }
        if (!id.has_value() || id->empty()) {
            id = "__auto_" + std::to_string(++auto_line_id_);
        }

        LyricLine line;
        static_cast<LyricBase&>(line) = std::move(base);
        line.id = *id;
        if (song_part.has_value() && !song_part->empty()) {
            line.song_part = *song_part;
        }
        line.block_index = block_index;
        if (auto agent_id = xml::get_attr_compat(p, NS_TTM, "agent", "ttm:agent");
            agent_id.has_value() && !agent_id->empty()) {
            line.agent_id = *agent_id;
        }

        const auto found = sidecar.find(line.id);
        if (found != sidecar.end()) {
            const SidecarEntry& ext = found->second;
            line.translations.insert(line.translations.end(),
                                     ext.translations.begin(),
                                     ext.translations.end());
            line.romanizations.insert(line.romanizations.end(),
                                      ext.romanizations.begin(),
                                      ext.romanizations.end());
            if (!line.background_vocals.empty()) {
                for (const auto& [idx, sub] : ext.bg_translations) {
                    const std::size_t target = idx < line.background_vocals.size() ? idx : 0;
                    line.background_vocals[target].translations.push_back(sub);
                }
                for (const auto& [idx, sub] : ext.bg_romanizations) {
                    const std::size_t target = idx < line.background_vocals.size() ? idx : 0;
                    line.background_vocals[target].romanizations.push_back(sub);
                }
            }
        }

        if (!line.background_vocals.empty()) {
            line.background_vocal = line.background_vocals.front();
        } else {
            line.background_vocal.reset();
        }

        lines.push_back(std::move(line));
    }

    static bool resolve_preserve_newlines(const xml::Node& el, bool inherited) {
        const auto space = xml::get_attr_compat(el, NS_XML, "space", "xml:space");
        if (!space.has_value() || space->empty()) {
            return inherited;
        }
        if (*space == "preserve") {
            return true;
        }
        if (*space == "default") {
            return false;
        }
        return inherited;
    }

    LyricBase parse_common_content(const xml::Node& el,
                                   const TimingRange& inherited_timing = {},
                                   bool inherited_preserve_newlines = false) {
        const bool preserve_newlines =
            resolve_preserve_newlines(el, inherited_preserve_newlines);
        const auto begin_attr = xml::get_attr_compat(el, NS_TT, "begin", "begin");
        const auto end_attr = xml::get_attr_compat(el, NS_TT, "end", "end");
        const bool has_begin = begin_attr.has_value() && !begin_attr->empty();
        const bool has_end = end_attr.has_value() && !end_attr->empty();
        int orig_start = 0;
        int orig_end = 0;
        if (has_begin) {
            parse_time_attr(*begin_attr, "begin", orig_start);
        }
        if (has_end) {
            parse_time_attr(*end_attr, "end", orig_end);
        }

        WordContext child_ctx;
        child_ctx.preserve_newlines = preserve_newlines;
        if (has_begin && has_end) {
            child_ctx.line_timing = TimingRange{true, orig_start, orig_end};
        } else if (has_begin) {
            const int end_hint = inherited_timing.has_timing
                                     ? std::max(orig_start, inherited_timing.end_time)
                                     : orig_start;
            child_ctx.line_timing = TimingRange{true, orig_start, end_hint};
        } else if (has_end) {
            const int start_hint = inherited_timing.has_timing
                                       ? std::min(inherited_timing.start_time, orig_end)
                                       : 0;
            child_ctx.line_timing = TimingRange{true, start_hint, orig_end};
        } else {
            child_ctx.line_timing = inherited_timing;
        }

        ParsedState state;
        for (const auto& child : el.children) {
            if (child.kind == xml::NodeKind::Text) {
                process_text_node(state, child.text, preserve_newlines);
            } else if (child.kind == xml::NodeKind::Element) {
                process_element_node(state, child, child_ctx);
            }
        }

        if (!state.background_vocals.empty()) {
            for (auto& [idx, sub] : state.bg_translations) {
                const std::size_t target = idx < state.background_vocals.size() ? idx : 0;
                state.background_vocals[target].translations.push_back(std::move(sub));
            }
            for (auto& [idx, sub] : state.bg_romanizations) {
                const std::size_t target = idx < state.background_vocals.size() ? idx : 0;
                state.background_vocals[target].romanizations.push_back(std::move(sub));
            }
        }

        finalize_words(state.words);

        int start_time = orig_start;
        int end_time = orig_end;
        calculate_time_range(start_time,
                             end_time,
                             has_begin,
                             has_end,
                             state.words,
                             state.background_vocals,
                             inherited_timing);

        const std::string clean_text = normalize_text(state.full_text, true);
        const bool has_time_attrs = has_begin || has_end || inherited_timing.has_timing;
        bool is_fallback = false;
        if (state.words.empty() && !clean_text.empty() && has_time_attrs) {
            Syllable fallback;
            fallback.text = clean_text;
            fallback.start_time = has_begin ? orig_start : start_time;
            fallback.end_time = has_end ? orig_end : end_time;
            fallback.ends_with_space = false;
            state.words.push_back(std::move(fallback));
            is_fallback = true;
        }

        LyricBase out;
        out.text = clean_text;
        out.start_time = start_time;
        out.end_time = end_time;
        out.words = std::move(state.words);
        out.is_fallback_word = is_fallback;
        out.translations = std::move(state.translations);
        out.romanizations = std::move(state.romanizations);
        if (!state.background_vocals.empty()) {
            out.background_vocal = state.background_vocals.front();
        }
        out.background_vocals = std::move(state.background_vocals);
        return out;
    }

    static void calculate_time_range(int& start_time,
                                     int& end_time,
                                     bool has_begin,
                                     bool has_end,
                                     const std::vector<Syllable>& words,
                                     const std::vector<BackgroundVocal>& bg_vocals,
                                     const TimingRange& inherited_timing) noexcept {
        bool has_child = false;
        int min_child_start = std::numeric_limits<int>::max();
        int max_child_end = 0;

        for (const auto& w : words) {
            has_child = true;
            if (w.start_time < min_child_start) {
                min_child_start = w.start_time;
            }
            if (w.end_time > max_child_end) {
                max_child_end = w.end_time;
            }
        }
        for (const auto& bg_vocal : bg_vocals) {
            if (bg_vocal.start_time == 0 && bg_vocal.end_time == 0 && bg_vocal.words.empty()) {
                continue;
            }
            has_child = true;
            if (bg_vocal.start_time < min_child_start) {
                min_child_start = bg_vocal.start_time;
            }
            if (bg_vocal.end_time > max_child_end) {
                max_child_end = bg_vocal.end_time;
            }
        }
        if (!has_begin) {
            if (has_child && min_child_start != std::numeric_limits<int>::max()) {
                start_time = min_child_start;
            } else if (inherited_timing.has_timing) {
                start_time = inherited_timing.start_time;
            }
        }
        if (!has_end) {
            if (has_child) {
                end_time = max_child_end;
            } else if (inherited_timing.has_timing) {
                end_time = inherited_timing.end_time;
            }
        }
    }

    static void finalize_words(std::vector<Syllable>& words) {
        while (!words.empty()) {
            words.front().text = trim_start(words.front().text);
            if (words.front().text.empty() && words.front().ruby.empty()) {
                words.erase(words.begin());
            } else {
                break;
            }
        }
        while (!words.empty()) {
            words.back().text = trim_end(words.back().text);
            if (words.back().text.empty() && words.back().ruby.empty()) {
                words.pop_back();
            } else {
                break;
            }
        }
        if (!words.empty()) {
            words.back().ends_with_space = false;
        }
    }

    static void append_untimed_text(ParsedState& state, std::string_view normalized) {
        if (normalized == " ") {
            if (!state.words.empty()) {
                if (!state.words.back().text.empty() && state.words.back().text.back() != '\n') {
                    state.words.back().ends_with_space = true;
                }
            } else if (!state.pending_leading_text.empty() &&
                       state.pending_leading_text.back() != ' ' &&
                       state.pending_leading_text.back() != '\n') {
                state.pending_leading_text.push_back(' ');
            }
            return;
        }

        if (state.words.empty()) {
            state.pending_leading_text += normalized;
            return;
        }

        const bool lead_ws = starts_with_horizontal_whitespace(normalized);
        const bool trail_ws = ends_with_horizontal_whitespace(normalized);
        const std::string clean = trim_both(normalized);
        if (clean.empty()) {
            return;
        }

        if (state.words.back().ruby.empty()) {
            if ((state.words.back().ends_with_space || lead_ws) &&
                !state.words.back().text.empty() && state.words.back().text.back() != '\n' &&
                clean.front() != '\n') {
                state.words.back().text.push_back(' ');
            }
            state.words.back().text += clean;
            state.words.back().ends_with_space = trail_ws && state.words.back().text.back() != '\n';
        } else {
            if (lead_ws && !state.words.back().text.empty() &&
                state.words.back().text.back() != '\n') {
                state.words.back().ends_with_space = true;
            }
            Syllable syl;
            syl.text = clean;
            syl.start_time = state.words.back().end_time;
            syl.end_time = state.words.back().end_time;
            syl.ends_with_space = trail_ws && clean.back() != '\n';
            state.words.push_back(std::move(syl));
        }
    }

    static void process_line_break(ParsedState& state) {
        state.full_text.push_back('\n');
        if (state.words.empty()) {
            if (!state.pending_leading_text.empty() && state.pending_leading_text.back() != '\n') {
                state.pending_leading_text.push_back('\n');
            }
            return;
        }
        state.words.back().ends_with_space = false;
        if (state.words.back().ruby.empty()) {
            if (state.words.back().text.empty() || state.words.back().text.back() != '\n') {
                state.words.back().text.push_back('\n');
            }
        } else {
            Syllable br_syl;
            br_syl.text = "\n";
            br_syl.start_time = state.words.back().end_time;
            br_syl.end_time = state.words.back().end_time;
            state.words.push_back(std::move(br_syl));
        }
    }

    static void process_text_node(ParsedState& state,
                                  std::string_view raw_text,
                                  bool preserve_newlines = false) {
        const std::string normalized = normalize_inline_text_chunk(raw_text, preserve_newlines);
        if (normalized.empty()) {
            return;
        }
        state.full_text += normalized;
        append_untimed_text(state, normalized);
    }

    static void emit_word_text(ParsedState& state,
                               std::string_view raw_text,
                               const WordContext& ctx) {
        const std::string normalized =
            normalize_inline_text_chunk(raw_text, ctx.preserve_newlines);
        if (normalized.empty()) {
            return;
        }
        state.full_text += normalized;

        if (!ctx.has_timing || normalized == " ") {
            append_untimed_text(state, normalized);
            return;
        }

        const bool starts_ws = starts_with_horizontal_whitespace(normalized);
        const bool ends_ws = ends_with_horizontal_whitespace(normalized);
        const std::string clean_text = trim_both(normalized);

        if (starts_ws && !state.words.empty() && !state.words.back().text.empty() &&
            state.words.back().text.back() != '\n') {
            state.words.back().ends_with_space = true;
        }
        if (!clean_text.empty()) {
            Syllable syl;
            if (state.words.empty() && !state.pending_leading_text.empty()) {
                std::string lead = trim_start(normalize_text(state.pending_leading_text, false));
                state.pending_leading_text.clear();
                if (!lead.empty()) {
                    if (starts_ws && lead.back() != ' ' && lead.back() != '\n') {
                        lead.push_back(' ');
                    }
                    syl.text = lead + clean_text;
                } else {
                    syl.text = clean_text;
                }
            } else {
                syl.text = clean_text;
            }
            syl.start_time = ctx.start_time;
            syl.end_time = ctx.end_time;
            syl.ends_with_space = ends_ws && !syl.text.empty() && syl.text.back() != '\n';
            syl.obscene = ctx.obscene;
            syl.empty_beat = ctx.empty_beat;
            state.words.push_back(std::move(syl));
        }
    }

    static bool is_special_element(const xml::Node& el) {
        if (xml::is_br_element(el)) {
            return true;
        }
        const auto ruby_attr = xml::get_attr_compat(el, NS_TTS, "ruby", "tts:ruby");
        if (ruby_attr.has_value() && *ruby_attr == "container") {
            return true;
        }
        const auto role = xml::get_attr_compat(el, NS_TTM, "role", "ttm:role");
        if (role.has_value() &&
            (*role == "x-bg" || *role == "x-translation" || *role == "x-roman")) {
            return true;
        }
        const auto begin_attr = xml::get_attr_compat(el, NS_TT, "begin", "begin");
        const auto end_attr = xml::get_attr_compat(el, NS_TT, "end", "end");
        return begin_attr.has_value() && !begin_attr->empty() && end_attr.has_value() &&
               !end_attr->empty();
    }

    static bool has_special_descendant(const xml::Node& el) {
        for (const auto& child : el.children) {
            if (child.kind != xml::NodeKind::Element) {
                continue;
            }
            if (is_special_element(child) || has_special_descendant(child)) {
                return true;
            }
        }
        return false;
    }

    void process_element_node(ParsedState& state,
                              const xml::Node& el,
                              const WordContext& word_ctx = {}) {
        if (xml::is_br_element(el)) {
            process_line_break(state);
            return;
        }

        const auto ruby_attr = xml::get_attr_compat(el, NS_TTS, "ruby", "tts:ruby");
        if (ruby_attr.has_value() && *ruby_attr == "container") {
            process_ruby_element(state, el, word_ctx);
            return;
        }

        const auto role = xml::get_attr_compat(el, NS_TTM, "role", "ttm:role");
        if (role.has_value() && *role == "x-bg") {
            state.background_vocals.push_back(
                parse_background_vocal(el, word_ctx.line_timing, word_ctx.preserve_newlines));
        } else if (role.has_value() && *role == "x-translation") {
            auto sub = parse_inline_sub_content(el, word_ctx.preserve_newlines);
            if (sub.main.has_value()) {
                state.translations.push_back(std::move(*sub.main));
            }
            for (std::size_t idx = 0; idx < sub.bgs.size(); ++idx) {
                state.bg_translations.emplace_back(idx, std::move(sub.bgs[idx]));
            }
        } else if (role.has_value() && *role == "x-roman") {
            auto sub = parse_inline_sub_content(el, word_ctx.preserve_newlines);
            if (sub.main.has_value()) {
                state.romanizations.push_back(std::move(*sub.main));
            }
            for (std::size_t idx = 0; idx < sub.bgs.size(); ++idx) {
                state.bg_romanizations.emplace_back(idx, std::move(sub.bgs[idx]));
            }
        } else {
            process_word_element(state, el, word_ctx);
        }
    }

    static void collect_inline_text(const xml::Node& node,
                                    bool preserve_newlines,
                                    std::string& out) {
        if (node.kind == xml::NodeKind::Text) {
            out += normalize_inline_text_chunk(node.text, preserve_newlines);
            return;
        }
        if (node.kind == xml::NodeKind::Element) {
            if (xml::is_br_element(node)) {
                out.push_back('\n');
                return;
            }
            const bool child_preserve = resolve_preserve_newlines(node, preserve_newlines);
            for (const auto& child : node.children) {
                collect_inline_text(child, child_preserve, out);
            }
        }
    }

    void process_ruby_element(ParsedState& state,
                              const xml::Node& container,
                              const WordContext& parent_ctx) {
        const bool container_preserve =
            resolve_preserve_newlines(container, parent_ctx.preserve_newlines);
        const bool is_obscene = parent_ctx.obscene || parse_obscene_attr(container);
        std::optional<int> empty_beat = parse_empty_beat_attr(container);
        if (!empty_beat.has_value()) {
            empty_beat = parent_ctx.empty_beat;
        }

        auto try_read_time_range = [&](const xml::Node& node, int& out_start, int& out_end) -> bool {
            const auto b = xml::get_attr_compat(node, NS_TT, "begin", "begin");
            const auto e = xml::get_attr_compat(node, NS_TT, "end", "end");
            if (!b.has_value() || b->empty() || !e.has_value() || e->empty()) {
                return false;
            }
            int s = 0;
            int t = 0;
            const bool ok_b = parse_time_attr(*b, "begin", s);
            const bool ok_e = parse_time_attr(*e, "end", t);
            if (!ok_b || !ok_e) {
                return false;
            }
            out_start = s;
            out_end = t;
            return true;
        };

        auto has_valid_timed_descendant = [&](auto&& self, const xml::Node& node) -> bool {
            for (const auto& sub : node.children) {
                if (sub.kind != xml::NodeKind::Element) {
                    continue;
                }
                const auto sb = xml::get_attr_compat(sub, NS_TT, "begin", "begin");
                const auto se = xml::get_attr_compat(sub, NS_TT, "end", "end");
                int dummy_s = 0;
                int dummy_e = 0;
                if (sb.has_value() && !sb->empty() && se.has_value() && !se->empty() &&
                    try_parse_time_ms(*sb, options_.allow_ms_suffix, dummy_s) &&
                    try_parse_time_ms(*se, options_.allow_ms_suffix, dummy_e)) {
                    return true;
                }
                if (self(self, sub)) {
                    return true;
                }
            }
            return false;
        };

        auto validate_nested_times = [&](auto&& self, const xml::Node& node) -> void {
            for (const auto& sub : node.children) {
                if (sub.kind != xml::NodeKind::Element) {
                    continue;
                }
                int dummy_s = 0;
                int dummy_e = 0;
                try_read_time_range(sub, dummy_s, dummy_e);
                self(self, sub);
            }
        };

        int container_start = 0;
        int container_end = 0;
        const bool has_container_time =
            try_read_time_range(container, container_start, container_end);

        struct PendingRubyTag {
            std::string text;
            bool has_time = false;
            int start_time = 0;
            int end_time = 0;
            TimingRange local_fallback;
        };

        std::string base_text;
        bool has_base_time = false;
        int base_start = std::numeric_limits<int>::max();
        int base_end = 0;
        std::vector<PendingRubyTag> pending_tags;

        auto merge_base_time = [&](int bs, int be) {
            if (!has_base_time) {
                has_base_time = true;
                base_start = bs;
                base_end = be;
            } else {
                base_start = std::min(base_start, bs);
                base_end = std::max(base_end, be);
            }
        };

        auto scan_nested_base_times = [&](auto&& self, const xml::Node& node) -> bool {
            bool found = false;
            for (const auto& sub : node.children) {
                if (sub.kind != xml::NodeKind::Element) {
                    continue;
                }
                int bs = 0;
                int be = 0;
                if (try_read_time_range(sub, bs, be)) {
                    merge_base_time(bs, be);
                    found = true;
                } else if (self(self, sub)) {
                    found = true;
                }
            }
            return found;
        };

        auto collect_ruby_base = [&](const xml::Node& b_node, bool inherited_preserve) -> bool {
            const bool b_preserve = resolve_preserve_newlines(b_node, inherited_preserve);
            collect_inline_text(b_node, b_preserve, base_text);
            int bs = 0;
            int be = 0;
            if (try_read_time_range(b_node, bs, be)) {
                merge_base_time(bs, be);
                return true;
            }
            return scan_nested_base_times(scan_nested_base_times, b_node);
        };

        auto emit_ruby_segments = [&](auto&& self,
                                      const xml::Node& node,
                                      bool preserve,
                                      const TimingRange& inherited_fallback) -> void {
            for (const auto& sub : node.children) {
                if (sub.kind == xml::NodeKind::Text) {
                    const std::string text =
                        trim_both(normalize_inline_text_chunk(sub.text, preserve));
                    if (!text.empty()) {
                        PendingRubyTag tag;
                        tag.text = text;
                        tag.local_fallback = inherited_fallback;
                        pending_tags.push_back(std::move(tag));
                    }
                    continue;
                }
                if (sub.kind != xml::NodeKind::Element) {
                    continue;
                }
                const bool sub_preserve = resolve_preserve_newlines(sub, preserve);
                int sub_s = 0;
                int sub_e = 0;
                const bool sub_has_time = try_read_time_range(sub, sub_s, sub_e);
                const TimingRange sub_fallback = sub_has_time
                                                     ? TimingRange{true, sub_s, sub_e}
                                                     : inherited_fallback;
                if (has_valid_timed_descendant(has_valid_timed_descendant, sub)) {
                    self(self, sub, sub_preserve, sub_fallback);
                    continue;
                }
                validate_nested_times(validate_nested_times, sub);
                std::string raw;
                collect_inline_text(sub, sub_preserve, raw);
                const std::string text = trim_both(raw);
                if (text.empty()) {
                    continue;
                }
                PendingRubyTag tag;
                tag.text = text;
                if (sub_has_time) {
                    tag.has_time = true;
                    tag.start_time = sub_s;
                    tag.end_time = sub_e;
                } else {
                    tag.local_fallback = inherited_fallback;
                }
                pending_tags.push_back(std::move(tag));
            }
        };

        auto collect_ruby_text = [&](const xml::Node& t_node,
                                     bool inherited_preserve,
                                     const TimingRange& text_container_timing) {
            const bool t_preserve = resolve_preserve_newlines(t_node, inherited_preserve);
            int t_start = 0;
            int t_end = 0;
            const bool t_has_time = try_read_time_range(t_node, t_start, t_end);
            const TimingRange node_fallback = t_has_time ? TimingRange{true, t_start, t_end}
                                                         : text_container_timing;

            if (!has_valid_timed_descendant(has_valid_timed_descendant, t_node)) {
                validate_nested_times(validate_nested_times, t_node);
                std::string raw;
                collect_inline_text(t_node, t_preserve, raw);
                const std::string text = trim_both(raw);
                if (text.empty()) {
                    return;
                }
                PendingRubyTag tag;
                tag.text = text;
                if (node_fallback.has_timing) {
                    tag.has_time = true;
                    tag.start_time = node_fallback.start_time;
                    tag.end_time = node_fallback.end_time;
                }
                pending_tags.push_back(std::move(tag));
                return;
            }

            emit_ruby_segments(emit_ruby_segments, t_node, t_preserve, node_fallback);
        };

        for (const auto& child : container.children) {
            if (child.kind != xml::NodeKind::Element) {
                continue;
            }
            const auto child_ruby = xml::get_attr_compat(child, NS_TTS, "ruby", "tts:ruby");
            if (!child_ruby.has_value()) {
                continue;
            }
            if (*child_ruby == "base") {
                collect_ruby_base(child, container_preserve);
            } else if (*child_ruby == "baseContainer") {
                const bool bc_preserve = resolve_preserve_newlines(child, container_preserve);
                int bc_start = 0;
                int bc_end = 0;
                const bool bc_has_time = try_read_time_range(child, bc_start, bc_end);
                bool any_child_base_time = false;
                for (const auto& b_node : child.children) {
                    if (b_node.kind != xml::NodeKind::Element) {
                        continue;
                    }
                    const auto b_attr = xml::get_attr_compat(b_node, NS_TTS, "ruby", "tts:ruby");
                    if (!b_attr.has_value() || *b_attr != "base") {
                        continue;
                    }
                    if (collect_ruby_base(b_node, bc_preserve)) {
                        any_child_base_time = true;
                    }
                }
                if (!any_child_base_time && bc_has_time) {
                    merge_base_time(bc_start, bc_end);
                }
            } else if (*child_ruby == "text") {
                collect_ruby_text(child, container_preserve, {});
            } else if (*child_ruby == "textContainer") {
                const bool tc_preserve = resolve_preserve_newlines(child, container_preserve);
                int tc_start = 0;
                int tc_end = 0;
                const bool tc_has_time = try_read_time_range(child, tc_start, tc_end);
                const TimingRange tc_timing{tc_has_time, tc_start, tc_end};
                for (const auto& t_node : child.children) {
                    if (t_node.kind != xml::NodeKind::Element) {
                        continue;
                    }
                    const auto t_attr = xml::get_attr_compat(t_node, NS_TTS, "ruby", "tts:ruby");
                    if (!t_attr.has_value() || *t_attr != "text") {
                        continue;
                    }
                    collect_ruby_text(t_node, tc_preserve, tc_timing);
                }
            }
        }

        bool has_fallback_time = false;
        int fallback_start = 0;
        int fallback_end = 0;
        if (has_base_time) {
            has_fallback_time = true;
            fallback_start = base_start;
            fallback_end = base_end;
        } else if (has_container_time) {
            has_fallback_time = true;
            fallback_start = container_start;
            fallback_end = container_end;
        } else if (parent_ctx.has_timing) {
            has_fallback_time = true;
            fallback_start = parent_ctx.start_time;
            fallback_end = parent_ctx.end_time;
        } else if (parent_ctx.line_timing.has_timing) {
            has_fallback_time = true;
            fallback_start = parent_ctx.line_timing.start_time;
            fallback_end = parent_ctx.line_timing.end_time;
        }

        if (base_text.empty()) {
            return;
        }
        state.full_text += base_text;

        bool has_explicit_ruby_time = false;
        int explicit_start = std::numeric_limits<int>::max();
        int explicit_end = 0;
        auto merge_explicit_time = [&](int s, int e) {
            if (!has_explicit_ruby_time) {
                has_explicit_ruby_time = true;
                explicit_start = s;
                explicit_end = e;
            } else {
                explicit_start = std::min(explicit_start, s);
                explicit_end = std::max(explicit_end, e);
            }
        };
        for (const auto& pt : pending_tags) {
            if (pt.has_time) {
                merge_explicit_time(pt.start_time, pt.end_time);
            } else if (pt.local_fallback.has_timing) {
                merge_explicit_time(pt.local_fallback.start_time, pt.local_fallback.end_time);
            }
        }

        int start_time = 0;
        int end_time = 0;
        if (has_base_time) {
            start_time = base_start;
            end_time = base_end;
        } else if (has_explicit_ruby_time) {
            start_time = explicit_start;
            end_time = explicit_end;
        } else if (has_fallback_time) {
            start_time = fallback_start;
            end_time = fallback_end;
        }

        const bool has_word_time = has_base_time || has_explicit_ruby_time || has_fallback_time;
        std::vector<RubyTag> ruby_tags;
        ruby_tags.reserve(pending_tags.size());
        for (auto& pt : pending_tags) {
            RubyTag tag;
            tag.text = std::move(pt.text);
            if (pt.has_time) {
                tag.start_time = pt.start_time;
                tag.end_time = pt.end_time;
            } else if (pt.local_fallback.has_timing) {
                tag.start_time = pt.local_fallback.start_time;
                tag.end_time = pt.local_fallback.end_time;
            } else if (has_word_time) {
                tag.start_time = start_time;
                tag.end_time = end_time;
            }
            ruby_tags.push_back(std::move(tag));
        }

        const std::string clean_base = trim_both(base_text);
        if (!clean_base.empty()) {
            const bool starts_ws = starts_with_horizontal_whitespace(base_text);
            const bool ends_ws = ends_with_horizontal_whitespace(base_text);
            if (state.words.empty() && !state.pending_leading_text.empty()) {
                std::string lead_norm = trim_start(normalize_text(state.pending_leading_text, false));
                state.pending_leading_text.clear();
                const bool lead_ends_ws = ends_with_horizontal_whitespace(lead_norm);
                const std::string lead_clean = trim_end_horizontal(lead_norm);
                if (!lead_clean.empty()) {
                    Syllable lead_syl;
                    lead_syl.text = lead_clean;
                    lead_syl.start_time = start_time;
                    lead_syl.end_time = start_time;
                    lead_syl.ends_with_space =
                        (lead_ends_ws || starts_ws) && lead_clean.back() != '\n';
                    state.words.push_back(std::move(lead_syl));
                }
            } else if (starts_ws && !state.words.empty() && !state.words.back().text.empty() &&
                       state.words.back().text.back() != '\n') {
                state.words.back().ends_with_space = true;
            }
            Syllable syl;
            syl.text = clean_base;
            syl.start_time = start_time;
            syl.end_time = end_time;
            syl.ends_with_space = ends_ws && clean_base.back() != '\n';
            syl.ruby = std::move(ruby_tags);
            syl.obscene = is_obscene;
            syl.empty_beat = empty_beat;
            state.words.push_back(std::move(syl));
        }
    }

    void process_word_element(ParsedState& state,
                              const xml::Node& el,
                              const WordContext& parent_ctx) {
        const auto w_begin = xml::get_attr_compat(el, NS_TT, "begin", "begin");
        const auto w_end = xml::get_attr_compat(el, NS_TT, "end", "end");

        WordContext ctx = parent_ctx;
        ctx.preserve_newlines = resolve_preserve_newlines(el, parent_ctx.preserve_newlines);
        ctx.obscene = parent_ctx.obscene || parse_obscene_attr(el);
        if (auto beat = parse_empty_beat_attr(el); beat.has_value()) {
            ctx.empty_beat = beat;
        }
        if (w_begin.has_value() && !w_begin->empty() && w_end.has_value() && !w_end->empty()) {
            ctx.has_timing = true;
            parse_time_attr(*w_begin, "begin", ctx.start_time);
            parse_time_attr(*w_end, "end", ctx.end_time);
        }

        if (has_special_descendant(el)) {
            for (const auto& child : el.children) {
                if (child.kind == xml::NodeKind::Text) {
                    emit_word_text(state, child.text, ctx);
                } else if (child.kind == xml::NodeKind::Element) {
                    process_element_node(state, child, ctx);
                }
            }
            return;
        }

        const std::string raw_text = xml::text_content(el);
        emit_word_text(state, raw_text, ctx);
    }

    BackgroundVocal parse_background_vocal(const xml::Node& el,
                                           const TimingRange& inherited_timing = {},
                                           bool inherited_preserve_newlines = false) {
        LyricBase parsed =
            parse_common_content(el, inherited_timing, inherited_preserve_newlines);
        BackgroundVocal bg;
        bool unwrapped = false;
        bg.text = unwrap_outer_parens(parsed.text, unwrapped);
        bg.start_time = parsed.start_time;
        bg.end_time = parsed.end_time;
        bg.words = std::move(parsed.words);
        bg.is_fallback_word = parsed.is_fallback_word;
        bg.translations = std::move(parsed.translations);
        bg.romanizations = std::move(parsed.romanizations);

        if (unwrapped && !bg.words.empty()) {
            bg.words.front().text = trim_start(strip_one_leading_paren(bg.words.front().text));
            bg.words.back().text = trim_end(strip_one_trailing_paren(bg.words.back().text));
            finalize_words(bg.words);
        }
        return bg;
    }

    ExtractedSubPair parse_inline_sub_content(const xml::Node& el,
                                              bool inherited_preserve_newlines = false) {
        const auto lang = xml::get_attr_compat(el, NS_XML, "lang");
        const LyricBase parsed = parse_common_content(el, {}, inherited_preserve_newlines);
        return extract_sub_content(parsed, lang, std::nullopt, true);
    }
};

inline AmllLine convert_base_to_amll_line(const LyricBase& source,
                                          bool is_bg,
                                          bool is_duet,
                                          const ToAmllOptions& options) {
    AmllLine out;
    out.is_bg = is_bg;
    out.is_duet = is_duet;
    out.start_time = source.start_time;
    out.end_time = source.end_time;

    if (!source.words.empty()) {
        out.words.reserve(source.words.size());
        for (const auto& w : source.words) {
            AmllWord aw;
            aw.start_time = w.start_time;
            aw.end_time = w.end_time;
            aw.word = w.ends_with_space ? (w.text + " ") : w.text;
            aw.obscene = w.obscene;
            aw.empty_beat = w.empty_beat;
            if (!w.ruby.empty()) {
                aw.ruby.reserve(w.ruby.size());
                for (const auto& r : w.ruby) {
                    aw.ruby.push_back(AmllWordBase{r.start_time, r.end_time, r.text});
                }
            }
            out.words.push_back(std::move(aw));
        }
    } else if (!source.text.empty()) {
        AmllWord fallback;
        fallback.start_time = source.start_time;
        fallback.end_time = source.end_time;
        fallback.word = source.text;
        out.words.push_back(std::move(fallback));
    }

    if (!source.translations.empty()) {
        const SubLyricContent* chosen = nullptr;
        if (options.translation_language.has_value()) {
            for (const auto& t : source.translations) {
                if (t.language == options.translation_language) {
                    chosen = &t;
                    break;
                }
            }
            if (chosen == nullptr && options.fallback_to_first_translation) {
                chosen = &source.translations.front();
            }
        } else {
            chosen = &source.translations.front();
        }
        if (chosen != nullptr) {
            out.translated_lyric = chosen->text;
        }
    }

    if (!source.romanizations.empty()) {
        const SubLyricContent* chosen = nullptr;
        if (options.romanization_language.has_value()) {
            for (const auto& r : source.romanizations) {
                if (r.language == options.romanization_language) {
                    chosen = &r;
                    break;
                }
            }
            if (chosen == nullptr && options.fallback_to_first_romanization) {
                chosen = &source.romanizations.front();
            }
        } else {
            chosen = &source.romanizations.front();
        }
        if (chosen != nullptr) {
            if (chosen->words.empty()) {
                out.roman_lyric = chosen->text;
            } else if (!out.words.empty()) {
                align_romanization(out.words, chosen->words);
            }
        }
    }

    return out;
}

inline AmllLine convert_bg_to_amll_line(const BackgroundVocal& bg,
                                        bool is_duet,
                                        const ToAmllOptions& options) {
    LyricBase proxy;
    proxy.text = bg.text;
    proxy.start_time = bg.start_time;
    proxy.end_time = bg.end_time;
    proxy.words = bg.words;
    proxy.is_fallback_word = bg.is_fallback_word;
    proxy.translations = bg.translations;
    proxy.romanizations = bg.romanizations;
    return convert_base_to_amll_line(proxy, true, is_duet, options);
}

} // namespace detail

AMLL_PARSER_API bool DuetTracker::next(const Metadata& meta,
                                       const std::optional<std::string>& agent_id_opt) {
    const std::string agent_id = (agent_id_opt.has_value() && !agent_id_opt->empty())
                                     ? *agent_id_opt
                                     : std::string(detail::VAL_AGENT_DEFAULT);
    std::optional<std::string> agent_type;
    const auto found = meta.agents.find(agent_id);
    const bool is_declared = found != meta.agents.end();
    if (is_declared) {
        agent_type = found->second.type;
    }

    if (agent_type.has_value() && *agent_type == detail::VAL_GROUP) {
        return false;
    }
    if (!last_person_agent_id_.has_value()) {
        const bool is_duet = is_declared
                                 ? (agent_type.has_value() && *agent_type == detail::VAL_OTHER)
                                 : (agent_id != detail::VAL_AGENT_DEFAULT);
        last_person_agent_id_ = agent_id;
        last_person_is_duet_ = is_duet;
        return is_duet;
    }
    if (*last_person_agent_id_ == agent_id) {
        return last_person_is_duet_;
    }
    last_person_agent_id_ = agent_id;
    last_person_is_duet_ = !last_person_is_duet_;
    return last_person_is_duet_;
}

AMLL_PARSER_API void align_romanization(std::vector<AmllWord>& amll_words,
                                        const std::vector<Syllable>& roman_words) {
    constexpr double kMinIouThreshold = 0.1;
    constexpr int kFastTrackToleranceMs = 2;

    std::size_t roman_search_start = 0;
    for (auto& main : amll_words) {
        const int main_end = main.end_time;
        double max_iou = 0.0;
        std::size_t best_index = std::numeric_limits<std::size_t>::max();
        bool fast_matched = false;

        std::size_t j = roman_search_start;
        while (j < roman_words.size()) {
            const Syllable& sub = roman_words[j];
            if (std::abs(main.start_time - sub.start_time) <= kFastTrackToleranceMs) {
                main.roman_word = sub.text;
                roman_search_start = j + 1;
                fast_matched = true;
                break;
            }

            const int overlap_start = std::max(main.start_time, sub.start_time);
            const int overlap_end = std::min(main_end, sub.end_time);
            const int intersection = std::max(0, overlap_end - overlap_start);
            if (intersection > 0) {
                const int union_start = std::min(main.start_time, sub.start_time);
                const int union_end = std::max(main_end, sub.end_time);
                const int union_duration = std::max(1, union_end - union_start);
                const double iou =
                    static_cast<double>(intersection) / static_cast<double>(union_duration);
                if (iou > max_iou) {
                    max_iou = iou;
                    best_index = j;
                }
            }

            if (sub.start_time >= main_end) {
                break;
            }
            ++j;
        }

        if (!fast_matched && best_index != std::numeric_limits<std::size_t>::max() &&
            max_iou >= kMinIouThreshold) {
            main.roman_word = roman_words[best_index].text;
            roman_search_start = best_index + 1;
        }
    }
}

AMLL_PARSER_API Result<TtmlResult> parse_ttml_document(std::string_view xml,
                                                       const ParseOptions& options) {
    detail::TtmlDocParser parser(options);
    return parser.parse(xml);
}

AMLL_PARSER_API AmllResult to_amll_lyrics(const TtmlResult& result, const ToAmllOptions& options) {
    AmllResult out;
    DuetTracker tracker;

    for (const auto& line : result.lines) {
        const bool is_duet = tracker.next(result.metadata, line.agent_id);
        if (!line.words.empty() || !line.text.empty()) {
            out.lines.push_back(detail::convert_base_to_amll_line(line, false, is_duet, options));
        }
        if (!line.background_vocals.empty()) {
            for (const auto& bg : line.background_vocals) {
                if (!bg.words.empty() || !bg.text.empty()) {
                    out.lines.push_back(detail::convert_bg_to_amll_line(bg, is_duet, options));
                }
            }
        } else if (line.background_vocal.has_value() &&
                   (!line.background_vocal->words.empty() || !line.background_vocal->text.empty())) {
            out.lines.push_back(
                detail::convert_bg_to_amll_line(*line.background_vocal, is_duet, options));
        }
    }

    const Metadata& meta = result.metadata;
    auto push_meta = [&](const char* key, const std::vector<std::string>& vals) {
        if (!vals.empty()) {
            out.metadata.push_back(AmllMetadataEntry{key, vals});
        }
    };

    push_meta("musicName", meta.title);
    push_meta("artists", meta.artist);
    push_meta("album", meta.album);
    push_meta("isrc", meta.isrc);
    push_meta("ttmlAuthorGithub", meta.author_ids);
    push_meta("ttmlAuthorGithubLogin", meta.author_names);
    if (meta.language.has_value()) {
        out.metadata.push_back(AmllMetadataEntry{"language", {*meta.language}});
    }
    if (meta.timing_mode == TimingMode::Word) {
        out.metadata.push_back(AmllMetadataEntry{"timingMode", {"Word"}});
    } else if (meta.timing_mode == TimingMode::Line) {
        out.metadata.push_back(AmllMetadataEntry{"timingMode", {"Line"}});
    }
    push_meta("songwriters", meta.songwriters);
    push_meta("ncmMusicId", meta.platform_ids.ncm_music_id);
    push_meta("qqMusicId", meta.platform_ids.qq_music_id);
    push_meta("spotifyId", meta.platform_ids.spotify_id);
    push_meta("appleMusicId", meta.platform_ids.apple_music_id);
    for (const auto& [key, vals] : meta.raw_properties) {
        out.metadata.push_back(AmllMetadataEntry{key, vals});
    }

    return out;
}

AMLL_PARSER_API Result<AmllResult> parse_ttml(std::string_view xml,
                                              const ToAmllOptions& amll_options,
                                              const ParseOptions& parse_options) {
    auto doc_res = parse_ttml_document(xml, parse_options);
    if (!doc_res) {
        return doc_res.error();
    }
    return to_amll_lyrics(doc_res.value(), amll_options);
}

} // namespace amll_parser

#endif // AMLL_PARSER_IMPLEMENTATION
