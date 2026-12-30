#include "app/music/Lyrics.h"
#include "app/music/ChineseText.h"
#include "app/music/MusicApi.h"
#include "app/music/TtmlLyrics.h"
#include "app/system/ProxyHttp.h"
#include "app/player/Player.h"
#include "app/system/Config.h"
#include "app/system/Json.h"
#include "app/system/Notices.h"

#include <core/lyric/lyric.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <utility>

namespace Lyrics {

    namespace {
        constexpr size_t CACHE_LIMIT = 16;

        struct Entry {
            State state = State::Loading;
            std::vector<Line> lines;
            bool synced = true;
            bool dynamic = false;
            bool translated = false;
            bool romanized = false;
            bool ruby = false;
            unsigned used = 0;
        };

        std::map<std::int64_t, Entry> cache;

        enum class Applied { None, Ncm, Ttml, Merged, Failed };

        struct Sources {
            std::uint64_t generation = 0;
            Applied applied = Applied::None;
            bool ncmDone = false;
            bool ncmBusy = false;
            bool ncmFailed = false;
            bool ncmHasRaw = false;
            bool ncmParsedFallbackMismatch = false;
            bool ncmParsedPreferLine = false;
            int ncmTries = 0;
            std::chrono::steady_clock::time_point ncmRetry{};
            b_music_base_ncm::LyricResult ncmRaw;
            std::vector<b_music_base_ncm::LyricLine> ncm;
            std::string ncmLyricUser;
            std::string ncmTransUser;
            bool ttmlDone = false;
            bool ttmlBusy = false;
            bool ttmlWanted = false;
            bool ttmlParseFailed = false;
            bool ttmlDiagnosticsLogged = false;
            std::string ttmlParseError;
            std::string ttmlParsedLang;
            int ttmlTries = 0;
            std::chrono::steady_clock::time_point ttmlRetry{};
            std::vector<b_music_base_ncm::LyricLine> ttml;
            std::string ttmlRaw;
            std::string ttmlContributor;
            std::vector<std::string> ttmlLanguages;
        };

        struct NcmPayload {
            b_music_base_ncm::LyricResult raw;
            std::vector<b_music_base_ncm::LyricLine> lines;
            std::string lyricUser;
            std::string transUser;
        };

        std::map<std::int64_t, Sources> sources;
        constexpr const char* AMLL_MIRRORS[] = {"https://cdn.jsdelivr.net/gh/amll-dev/amll-ttml-db@main/ncm-lyrics/",
                                                "https://fastly.jsdelivr.net/gh/amll-dev/amll-ttml-db@main/ncm-lyrics/",
                                                "https://cdn.jsdmirror.com/gh/amll-dev/amll-ttml-db@main/ncm-lyrics/",
                                                "https://cdn.jsdelivr.net/gh/Steve-xmh/amll-ttml-db@main/ncm-lyrics/"};
        constexpr size_t AMLL_MIRROR_COUNT = sizeof(AMLL_MIRRORS) / sizeof(AMLL_MIRRORS[0]);
        constexpr size_t AMLL_DOMESTIC_MIRROR = 2;
        std::atomic<size_t> mirrorStart{0};
        std::atomic<bool> mirrorPinned{false};
        constexpr int MATCH_MS = 1200;
        constexpr int NCM_TRIES = 2;
        constexpr int NCM_RETRY_SECONDS = 2;
        constexpr int TTML_TRIES = 2;
        constexpr int TTML_RETRY_SECONDS = 3;
        constexpr long TTML_CONNECT_SECONDS = 3;
        constexpr long TTML_TOTAL_SECONDS = 5;
        constexpr long long TTML_NOTICE_MS = 6000;
        std::int64_t current = 0;
        unsigned clock = 0;
        std::uint64_t sourceGeneration = 0;
        unsigned revisionCount = 0;
        int priorityState = -1;
        int scriptState = -1;
        int fallbackMismatchedState = -1;
        int preferLineState = -1;
        bool translationLangLoaded = false;
        std::string translationLangState;
        constexpr const char* DEFAULT_TRANSLATION_LANG = "zh-Hans";
        constexpr const char* SCRIPT_KEYS[] = {"original", "simplified", "traditional"};
        const std::vector<Line> none;

        std::string trim(const std::string& text) {
            size_t start = 0;
            size_t end = text.size();
            while (start < end && std::isspace((unsigned char) text[start]) != 0) {
                start++;
            }
            while (end > start && std::isspace((unsigned char) text[end - 1]) != 0) {
                end--;
            }
            return text.substr(start, end - start);
        }

        constexpr int INTRO_MIN_MS = 4000;
        constexpr int INTRO_START_MS = 500;
        constexpr int GAP_MIN_MS = 5000;
        constexpr int GAP_LEAD_MS = 1200;
        constexpr size_t CREDIT_KEY_MAX = 12;

        size_t codepoints(const std::string& text) {
            size_t count = 0;
            for (unsigned char c : text) {
                if ((c & 0xC0) != 0x80) {
                    count++;
                }
            }
            return count;
        }

        bool creditLike(const std::string& text) {
            size_t wide = text.find("\xEF\xBC\x9A");
            size_t narrow = text.find(':');
            size_t at = std::min(wide, narrow);
            if (at == std::string::npos || at == 0) {
                return false;
            }
            std::string key = text.substr(0, at);
            return codepoints(key) <= CREDIT_KEY_MAX && key.find(' ') == std::string::npos;
        }

        void fillGaps(std::vector<Line>& lines) {
            int heard = 0;
            for (size_t i = 0; i + 1 < lines.size(); i++) {
                const Line& line = lines[i];
                int end = line.start + line.duration;
                if (line.backgroundDuration > 0) {
                    end = std::max(end, line.backgroundStart + line.backgroundDuration);
                }
                for (const Word& word : line.backgroundWords) {
                    end = std::max(end, word.start + word.duration);
                }
                heard = std::max(heard, end);
                const Line& next = lines[i + 1];
                if (line.interlude || next.interlude || line.words.empty() || creditLike(line.text) ||
                    creditLike(next.text) || next.start - heard < GAP_MIN_MS) {
                    continue;
                }
                Line gap;
                gap.start = heard + GAP_LEAD_MS;
                gap.duration = next.start - gap.start;
                gap.interlude = true;
                lines.insert(lines.begin() + (std::ptrdiff_t) i + 1, std::move(gap));
                i++;
            }
        }

        void separateCredits(std::vector<Line>& lines) {
            size_t first = 0;
            while (first < lines.size() &&
                   (lines[first].interlude || lines[first].credit || creditLike(lines[first].text))) {
                if (!lines[first].interlude) {
                    lines[first].credit = true;
                }
                first++;
            }
            size_t last = lines.size();
            while (last > first &&
                   (lines[last - 1].interlude || lines[last - 1].credit || creditLike(lines[last - 1].text))) {
                if (!lines[last - 1].interlude) {
                    lines[last - 1].credit = true;
                }
                last--;
            }
            std::vector<Line> spoken;
            std::vector<Line> credits;
            for (size_t i = 0; i < lines.size(); i++) {
                if (lines[i].credit) {
                    credits.push_back(std::move(lines[i]));
                } else if (!(lines[i].interlude && (i < first || i >= last))) {
                    spoken.push_back(std::move(lines[i]));
                }
            }
            if (!spoken.empty()) {
                if (spoken.front().interlude) {
                    int end = spoken.front().start + spoken.front().duration;
                    spoken.front().start = INTRO_START_MS;
                    spoken.front().duration = std::max(0, end - INTRO_START_MS);
                } else if (spoken.front().start > INTRO_MIN_MS) {
                    Line intro;
                    intro.start = INTRO_START_MS;
                    intro.duration = spoken.front().start - INTRO_START_MS;
                    intro.interlude = true;
                    spoken.insert(spoken.begin(), std::move(intro));
                }
            }
            for (Line& credit : credits) {
                credit.words.clear();
                spoken.push_back(std::move(credit));
            }
            lines = std::move(spoken);
        }

        constexpr const char* SCROLL_NOTICE = "歌词不支持滚动";
        constexpr const char* INSTRUMENTAL_WORD = "纯音乐";
        constexpr const char* ENJOY_WORD = "欣赏";
        constexpr const char* MASKED[] = {"masturbate", "fuck", "shit", "bitch", "damn", "dick"};
        constexpr const char* STAR_VARIANTS[] = {"\xEF\xBC\x8A", "\xE2\x88\x97", "\xEF\xB9\xA1", "\xE2\x9C\xB1"};

        bool letter(char c) {
            return std::isalpha((unsigned char) c) != 0;
        }

        bool upper(char c) {
            return std::isupper((unsigned char) c) != 0;
        }

        bool sentenceStart(const std::string& before) {
            for (size_t i = before.size(); i > 0; i--) {
                char c = before[i - 1];
                if (std::isspace((unsigned char) c) != 0 || c == '"' || c == '\'' || c == '(') {
                    continue;
                }
                return c == '.' || c == '!' || c == '?';
            }
            return true;
        }

        std::string neighbour(const std::string& text, bool backwards) {
            std::string word;
            if (backwards) {
                size_t end = text.size();
                while (end > 0 && !letter(text[end - 1])) {
                    end--;
                }
                size_t start = end;
                while (start > 0 && letter(text[start - 1])) {
                    start--;
                }
                return text.substr(start, end - start);
            }
            size_t start = 0;
            while (start < text.size() && !letter(text[start])) {
                start++;
            }
            size_t end = start;
            while (end < text.size() && letter(text[end])) {
                end++;
            }
            return text.substr(start, end - start);
        }

        int loudness(const std::string& word) {
            if (word.size() < 2) {
                return 0;
            }
            bool all = std::all_of(word.begin(), word.end(), [](char c) { return upper(c); });
            return all ? 1 : -1;
        }

        std::string starWord(const std::string& before, const std::string& after, size_t length) {
            const char* word = length == 4 ? "fuck" : length == 5 ? "bitch" : nullptr;
            if (word == nullptr) {
                return std::string(length, '*');
            }
            std::string out = word;
            char previous = before.empty() ? ' ' : before.back();
            int left = loudness(neighbour(before, true));
            int right = loudness(neighbour(after, false));
            bool shouting = (left > 0 || right > 0) && left >= 0 && right >= 0;
            if (shouting) {
                for (char& c : out) {
                    c = (char) std::toupper((unsigned char) c);
                }
            } else if (!letter(previous) && sentenceStart(before)) {
                out[0] = (char) std::toupper((unsigned char) out[0]);
            }
            return out;
        }

        std::string unmask(const std::string& run) {
            size_t first = run.find('*');
            size_t last = run.rfind('*');
            int known = 0;
            bool loud = true;
            for (char c : run) {
                if (c != '*') {
                    known++;
                    loud = loud && upper(c);
                }
            }
            loud = loud && known >= 2;
            for (const char* candidate : MASKED) {
                std::string word = candidate;
                if (word.size() > run.size()) {
                    continue;
                }
                for (size_t offset = 0; offset + word.size() <= run.size(); offset++) {
                    if (first < offset || last >= offset + word.size()) {
                        continue;
                    }
                    bool fits = true;
                    for (size_t i = 0; i < word.size() && fits; i++) {
                        char c = run[offset + i];
                        fits = c == '*' || std::tolower((unsigned char) c) == word[i];
                    }
                    if (!fits) {
                        continue;
                    }
                    std::string out = run;
                    for (size_t i = 0; i < word.size(); i++) {
                        if (out[offset + i] == '*') {
                            out[offset + i] = loud ? (char) std::toupper((unsigned char) word[i]) : word[i];
                        }
                    }
                    return out;
                }
            }
            return run;
        }

        std::string squeeze(const std::string& text) {
            std::string out;
            out.reserve(text.size());
            for (char c : text) {
                if (c == ' ' && !out.empty() && out.back() == ' ') {
                    continue;
                }
                out += c;
            }
            return out;
        }

        std::string plainStars(const std::string& text) {
            std::string out = text;
            for (const char* variant : STAR_VARIANTS) {
                std::string from = variant;
                size_t at = 0;
                while ((at = out.find(from, at)) != std::string::npos) {
                    out.replace(at, from.size(), "*");
                    at++;
                }
            }
            return out;
        }

        std::string unmaskText(const std::string& text, const std::string& context) {
            std::string out;
            out.reserve(text.size());
            size_t at = 0;
            while (at < text.size()) {
                char c = text[at];
                if (!letter(c) && c != '*') {
                    out += c;
                    at++;
                    continue;
                }
                size_t end = at;
                while (end < text.size() && (letter(text[end]) || text[end] == '*')) {
                    end++;
                }
                std::string run = text.substr(at, end - at);
                if (run.find('*') == std::string::npos) {
                    out += run;
                } else if (run.find_first_not_of('*') == std::string::npos) {
                    out += starWord(context + out, text.substr(end), run.size());
                } else {
                    out += unmask(run);
                }
                at = end;
            }
            return out;
        }

        std::string uncensor(const std::string& text, const std::string& context) {
            return squeeze(unmaskText(plainStars(text), context));
        }

        void repair(Line& line) {
            line.text = uncensor(line.text, std::string());
            std::string joined;
            for (Word& word : line.words) {
                word.text = plainStars(word.text);
                joined += word.text;
            }
            std::string fixed = unmaskText(joined, std::string());
            size_t offset = 0;
            for (Word& word : line.words) {
                word.text = fixed.substr(offset, word.text.size());
                offset += word.text.size();
            }
            std::string context;
            for (Word& word : line.words) {
                word.text = squeeze(word.text);
                if (!context.empty() && context.back() == ' ') {
                    size_t lead = word.text.find_first_not_of(' ');
                    word.text.erase(0, lead == std::string::npos ? word.text.size() : lead);
                }
                context += word.text;
            }
        }

        std::string jsonCredit(const std::string& text) {
            if (text.empty() || text.front() != '{') {
                return {};
            }
            nlohmann::json doc = nlohmann::json::parse(text, nullptr, false);
            if (doc.is_discarded() || !doc.is_object() || !doc.contains("c") || !doc["c"].is_array()) {
                return {};
            }
            std::string out;
            for (const nlohmann::json& part : doc["c"]) {
                if (part.is_object() && part.contains("tx") && part["tx"].is_string()) {
                    out += part["tx"].get<std::string>();
                }
            }
            return trim(out);
        }

        bool scrollNotice(const std::string& text) {
            return text.find(SCROLL_NOTICE) != std::string::npos;
        }

        bool instrumentalNotice(const std::string& text) {
            return text.find(INSTRUMENTAL_WORD) != std::string::npos && text.find(ENJOY_WORD) != std::string::npos;
        }

        constexpr size_t TAG_MAX = 40;

        std::string untag(const std::string& text) {
            std::string rest = text;
            for (;;) {
                if (rest.size() < 3 || rest.front() != '#') {
                    break;
                }
                size_t close = rest.find('#', 1);
                if (close == std::string::npos || close == 1 || close - 1 > TAG_MAX) {
                    break;
                }
                size_t after = rest.find_first_not_of(' ', close + 1);
                if (after == std::string::npos) {
                    return {};
                }
                if (rest[after] == '|') {
                    rest = trim(rest.substr(after + 1));
                } else if (rest[after] == '#') {
                    rest = rest.substr(after);
                } else {
                    return text;
                }
            }
            return rest;
        }

        void behead(Line& line, const std::string& removed) {
            std::string joined;
            for (const Word& word : line.words) {
                joined += word.text;
            }
            if (joined.compare(0, removed.size(), removed) != 0) {
                line.words.clear();
                return;
            }
            size_t skipped = 0;
            size_t first = 0;
            while (first < line.words.size() && skipped + line.words[first].text.size() <= removed.size()) {
                skipped += line.words[first].text.size();
                first++;
            }
            line.words.erase(line.words.begin(), line.words.begin() + (std::ptrdiff_t) first);
            if (line.words.empty()) {
                return;
            }
            Word& lead = line.words.front();
            lead.text.erase(0, removed.size() - skipped);
            size_t solid = lead.text.find_first_not_of(' ');
            lead.text.erase(0, solid == std::string::npos ? lead.text.size() : solid);
            int end = line.start + line.duration;
            line.start = lead.start;
            line.duration = std::max(0, end - line.start);
        }

        struct Mix {
            size_t kana = 0;
            size_t han = 0;
        };

        void weigh(const std::string& text, Mix& mix) {
            for (size_t i = 0; i + 2 < text.size(); i++) {
                unsigned char lead = (unsigned char) text[i];
                unsigned char next = (unsigned char) text[i + 1];
                unsigned char last = (unsigned char) text[i + 2];
                if (lead == 0xE3 && next >= 0x81 && next <= 0x83) {
                    bool mark = next == 0x83 && (last == 0xBB || last == 0xBC);
                    mix.kana += mark ? 0 : 1;
                } else if (lead >= 0xE4 && lead <= 0xE9) {
                    mix.han++;
                }
            }
        }

        bool kana(const std::string& text) {
            Mix mix;
            weigh(text, mix);
            return mix.kana > 0;
        }

        std::string rescript(const std::string& text, Script target) {
            if (text.empty()) {
                return text;
            }
            if (text.find('\n') == std::string::npos) {
                if (kana(text)) {
                    return text;
                }
                return target == Script::Traditional ? ChineseText::traditional(text) : ChineseText::simplified(text);
            }
            std::string out;
            out.reserve(text.size());
            size_t start = 0;
            while (start <= text.size()) {
                size_t end = text.find('\n', start);
                size_t stop = end == std::string::npos ? text.size() : end;
                std::string segment = text.substr(start, stop - start);
                if (!segment.empty() && !kana(segment)) {
                    segment = target == Script::Traditional ? ChineseText::traditional(segment)
                                                            : ChineseText::simplified(segment);
                }
                out += segment;
                if (end == std::string::npos) {
                    break;
                }
                out += '\n';
                start = end + 1;
            }
            return out;
        }

        std::string unrepeated(const std::string& text) {
            if (text.find('\n') == std::string::npos) {
                return text;
            }
            std::vector<std::string> kept;
            std::string out;
            size_t start = 0;
            while (start <= text.size()) {
                size_t end = std::min(text.find('\n', start), text.size());
                std::string row = text.substr(start, end - start);
                if (std::find(kept.begin(), kept.end(), row) == kept.end()) {
                    out += (kept.empty() ? "" : "\n") + row;
                    kept.push_back(std::move(row));
                }
                start = end + 1;
            }
            return out;
        }

        void rescript(std::vector<Word>& words, Script target) {
            std::string joined;
            for (const Word& word : words) {
                joined += word.text;
            }
            std::string changed = rescript(joined, target);
            if (changed == joined) {
                return;
            }
            size_t at = 0;
            for (size_t i = 0; i < words.size(); i++) {
                size_t end = at;
                for (size_t left = codepoints(words[i].text); left > 0 && end < changed.size(); left--) {
                    end++;
                    while (end < changed.size() && ((unsigned char) changed[end] & 0xC0) == 0x80) {
                        end++;
                    }
                }
                if (i + 1 == words.size()) {
                    end = changed.size();
                }
                words[i].text = changed.substr(at, end - at);
                at = end;
            }
        }

        void rescript(Entry& entry) {
            Script target = script();
            if (target == Script::Original) {
                return;
            }
            Mix mix;
            for (const Line& line : entry.lines) {
                if (!line.credit) {
                    weigh(line.text, mix);
                    weigh(line.background, mix);
                }
            }
            bool japanese = mix.kana > 0 && mix.kana * 10 >= mix.kana + mix.han;
            for (Line& line : entry.lines) {
                line.translation = unrepeated(rescript(line.translation, target));
                line.backgroundTranslation = unrepeated(rescript(line.backgroundTranslation, target));
                if (japanese) {
                    continue;
                }
                line.text = rescript(line.text, target);
                line.background = rescript(line.background, target);
                rescript(line.words, target);
                rescript(line.backgroundWords, target);
            }
        }

        Word mapWord(const b_music_base_ncm::DynamicLyricWord& from) {
            Word out;
            out.start = std::max(0, from.time);
            out.duration = std::max(0, from.duration);
            out.text = from.word;
            out.roman = from.roman_word;
            out.obscene = from.obscene;
            out.emptyBeat = std::max(0, from.empty_beat);
            if (!from.ruby.empty()) {
                out.ruby.reserve(from.ruby.size());
                for (const auto& tag : from.ruby) {
                    if (tag.text.empty()) {
                        continue;
                    }
                    out.ruby.push_back({std::max(0, tag.time), std::max(0, tag.duration), tag.text});
                }
            }
            return out;
        }

        Entry convert(const std::vector<b_music_base_ncm::LyricLine>& source) {
            bool fix = Config::data().value("fixFuck", true);
            Entry entry;
            bool spoken = false;
            bool instrumental = false;
            std::string carried;
            std::string carriedRoman;
            for (const b_music_base_ncm::LyricLine& from : source) {
                Line line;
                line.start = std::max(0, from.time);
                line.duration = std::max(0, from.duration);
                line.text = trim(from.original_lyric);
                if (from.unsynced) {
                    entry.synced = false;
                }
                std::string credit = jsonCredit(line.text);
                if (!credit.empty()) {
                    line.text = credit;
                    line.credit = true;
                    entry.lines.push_back(std::move(line));
                    continue;
                }
                if (scrollNotice(line.text)) {
                    continue;
                }
                if (instrumentalNotice(line.text)) {
                    instrumental = true;
                    continue;
                }
                std::string kept = untag(line.text);
                std::string meaning = untag(trim(from.translated_lyric));
                std::string roma = untag(trim(from.roman_lyric));
                if (kept.empty() && !line.text.empty()) {
                    carried = meaning;
                    carriedRoman = roma;
                    continue;
                }
                std::string removed = line.text.substr(0, line.text.size() - kept.size());
                line.text = kept;
                line.translation = unrepeated(meaning.empty() ? carried : meaning);
                carried.clear();
                line.roman = roma.empty() ? carriedRoman : roma;
                carriedRoman.clear();
                line.duet = from.duet;
                line.background = trim(from.background_lyric);
                line.backgroundStart = std::max(0, from.background_time);
                line.backgroundDuration = std::max(0, from.background_duration);
                line.backgroundTranslation = unrepeated(trim(from.background_translated_lyric));
                line.backgroundRoman = untag(trim(from.background_roman_lyric));
                for (const b_music_base_ncm::DynamicLyricWord& word : from.background_dynamic_lyric) {
                    if (word.word.empty()) {
                        continue;
                    }
                    line.backgroundWords.push_back(mapWord(word));
                }
                for (const b_music_base_ncm::DynamicLyricWord& word : from.dynamic_lyric) {
                    if (word.word.empty()) {
                        continue;
                    }
                    line.words.push_back(mapWord(word));
                }
                if (!removed.empty()) {
                    behead(line, removed);
                }
                line.interlude = from.interlude || line.text.empty();
                if (fix) {
                    repair(line);
                }
                if (!line.words.empty()) {
                    entry.dynamic = true;
                }
                if (!line.translation.empty() || !line.backgroundTranslation.empty()) {
                    entry.translated = true;
                }
                if (!line.interlude) {
                    spoken = true;
                }
                entry.lines.push_back(std::move(line));
            }
            if (!spoken) {
                entry.lines.clear();
                entry.state = instrumental ? State::Instrumental : State::Missing;
                return entry;
            }
            std::stable_sort(entry.lines.begin(), entry.lines.end(),
                             [](const Line& a, const Line& b) { return a.start < b.start; });
            entry.state = State::Ready;
            rescript(entry);
            if (entry.synced) {
                fillGaps(entry.lines);
                separateCredits(entry.lines);
            } else {
                for (Line& line : entry.lines) {
                    line.start = 0;
                    line.duration = 0;
                }
                std::stable_partition(entry.lines.begin(), entry.lines.end(),
                                      [](const Line& line) { return !line.credit; });
            }
            for (const Line& line : entry.lines) {
                if (line.credit) {
                    continue;
                }
                bool hasRoman = !line.roman.empty() || !line.backgroundRoman.empty();
                if (!hasRoman) {
                    for (const Word& w : line.words) {
                        if (!w.roman.empty()) {
                            hasRoman = true;
                            break;
                        }
                    }
                }
                if (!hasRoman) {
                    for (const Word& w : line.backgroundWords) {
                        if (!w.roman.empty()) {
                            hasRoman = true;
                            break;
                        }
                    }
                }
                if (hasRoman) {
                    entry.romanized = true;
                    break;
                }
            }
            for (const Line& line : entry.lines) {
                if (line.credit) {
                    continue;
                }
                bool foundRuby = false;
                for (const Word& w : line.words) {
                    if (hasVisibleRuby(w.text, w.ruby)) {
                        foundRuby = true;
                        break;
                    }
                }
                if (!foundRuby) {
                    for (const Word& w : line.backgroundWords) {
                        if (hasVisibleRuby(w.text, w.ruby)) {
                            foundRuby = true;
                            break;
                        }
                    }
                }
                if (foundRuby) {
                    entry.ruby = true;
                    break;
                }
            }
            return entry;
        }

        void prune() {
            while (cache.size() > CACHE_LIMIT) {
                auto oldest = cache.end();
                for (auto it = cache.begin(); it != cache.end(); ++it) {
                    if (it->first == current || it->second.state == State::Loading) {
                        continue;
                    }
                    if (oldest == cache.end() || it->second.used < oldest->second.used) {
                        oldest = it;
                    }
                }
                if (oldest == cache.end()) {
                    return;
                }
                sources.erase(oldest->first);
                cache.erase(oldest);
            }
        }

        const Entry* active() {
            auto found = cache.find(current);
            return found == cache.end() ? nullptr : &found->second;
        }
    }

    namespace {
        bool borrowTranslations(std::vector<b_music_base_ncm::LyricLine>& lines,
                                const std::vector<b_music_base_ncm::LyricLine>& from) {
            bool borrowed = false;
            for (auto& line : lines) {
                if (!line.translated_lyric.empty()) {
                    continue;
                }
                const b_music_base_ncm::LyricLine* best = nullptr;
                int gap = MATCH_MS + 1;
                for (const auto& other : from) {
                    int distance = std::abs(other.time - line.time);
                    if (!other.translated_lyric.empty() && distance < gap) {
                        gap = distance;
                        best = &other;
                    }
                }
                if (best != nullptr) {
                    line.translated_lyric = best->translated_lyric;
                    borrowed = true;
                }
            }
            return borrowed;
        }

        std::string normalizeMatchKey(std::string_view text) {
            std::string out;
            out.reserve(text.size());
            for (size_t i = 0; i < text.size();) {
                unsigned char c = (unsigned char) text[i];
                if (c < 0x80) {
                    if (std::isalnum(c) != 0) {
                        out.push_back((char) std::tolower(c));
                    }
                    i++;
                    continue;
                }
                size_t len = (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 1;
                if (i + len > text.size()) {
                    break;
                }
                std::string_view ch = text.substr(i, len);
                static constexpr const char* SKIP_UTF8[] = {
                        "\xE3\x80\x80", "\xEF\xBC\x8C", "\xE3\x80\x82", "\xEF\xBC\x81", "\xEF\xBC\x9F",
                        "\xE3\x80\x81", "\xE2\x80\xA6", "\xE2\x80\x94", "\xC2\xB7",     "\xEF\xBC\x88",
                        "\xEF\xBC\x89", "\xE2\x80\x9C", "\xE2\x80\x9D", "\xE2\x80\x98", "\xE2\x80\x99",
                        "\xEF\xBC\x9A", "\xEF\xBC\x9B", "\xE3\x80\x8A", "\xE3\x80\x8B",
                };
                bool skip = false;
                for (const char* mark : SKIP_UTF8) {
                    if (ch == mark) {
                        skip = true;
                        break;
                    }
                }
                if (!skip) {
                    out.append(ch);
                }
                i += len;
            }
            return out;
        }

        int originalSimilarity(std::string_view a, std::string_view b, int distanceMs) {
            std::string ka = normalizeMatchKey(a);
            std::string kb = normalizeMatchKey(b);
            if (ka.empty() || kb.empty()) {
                return distanceMs <= 300 ? 60 : -1;
            }
            if (ka == kb) {
                return 100;
            }
            int sim = b_music_base_ncm::lyric::calc_similarity(ka, kb);
            if (sim >= 55) {
                return sim;
            }
            size_t shorter = std::min(ka.size(), kb.size());
            if (shorter >= 4 && (ka.find(kb) != std::string::npos || kb.find(ka) != std::string::npos)) {
                return 60;
            }
            return -1;
        }

        bool borrowRomanizations(std::vector<b_music_base_ncm::LyricLine>& lines,
                                 const std::vector<b_music_base_ncm::LyricLine>& from) {
            bool borrowed = false;
            std::vector<bool> usedMain(from.size(), false);
            std::vector<bool> usedBg(from.size(), false);

            for (auto& line : lines) {
                if (line.roman_lyric.empty() && !line.original_lyric.empty()) {
                    size_t bestIdx = from.size();
                    int bestGap = MATCH_MS + 1;
                    int bestSim = -1;
                    for (size_t j = 0; j < from.size(); ++j) {
                        if (usedMain[j] || from[j].roman_lyric.empty()) {
                            continue;
                        }
                        int distance = std::abs(from[j].time - line.time);
                        if (distance > MATCH_MS) {
                            continue;
                        }
                        int sim = originalSimilarity(line.original_lyric, from[j].original_lyric, distance);
                        if (sim < 0) {
                            continue;
                        }
                        if (distance < bestGap || (distance == bestGap && sim > bestSim)) {
                            bestGap = distance;
                            bestSim = sim;
                            bestIdx = j;
                        }
                    }
                    if (bestIdx < from.size()) {
                        usedMain[bestIdx] = true;
                        line.roman_lyric = from[bestIdx].roman_lyric;
                        borrowed = true;
                    }
                }

                if (!line.background_lyric.empty() && line.background_roman_lyric.empty()) {
                    int bgTime = line.background_time > 0 ? line.background_time : line.time;
                    size_t bestBgIdx = from.size();
                    int bestBgGap = MATCH_MS + 1;
                    int bestBgSim = -1;
                    for (size_t j = 0; j < from.size(); ++j) {
                        if (usedBg[j] || from[j].background_roman_lyric.empty()) {
                            continue;
                        }
                        int otherBgTime = from[j].background_time > 0 ? from[j].background_time : from[j].time;
                        int distance = std::abs(otherBgTime - bgTime);
                        if (distance > MATCH_MS) {
                            continue;
                        }
                        int sim = originalSimilarity(line.background_lyric, from[j].background_lyric, distance);
                        if (sim < 0) {
                            continue;
                        }
                        if (distance < bestBgGap || (distance == bestBgGap && sim > bestBgSim)) {
                            bestBgGap = distance;
                            bestBgSim = sim;
                            bestBgIdx = j;
                        }
                    }
                    if (bestBgIdx < from.size()) {
                        usedBg[bestBgIdx] = true;
                        line.background_roman_lyric = from[bestBgIdx].background_roman_lyric;
                        borrowed = true;
                    } else {
                        size_t bestMainIdx = from.size();
                        int bestGap = MATCH_MS + 1;
                        int bestSim = -1;
                        for (size_t j = 0; j < from.size(); ++j) {
                            if (usedMain[j] || from[j].roman_lyric.empty()) {
                                continue;
                            }
                            int distance = std::abs(from[j].time - bgTime);
                            if (distance > MATCH_MS) {
                                continue;
                            }
                            int sim = originalSimilarity(line.background_lyric, from[j].original_lyric, distance);
                            if (sim < 0) {
                                continue;
                            }
                            if (distance < bestGap || (distance == bestGap && sim > bestSim)) {
                                bestGap = distance;
                                bestSim = sim;
                                bestMainIdx = j;
                            }
                        }
                        if (bestMainIdx < from.size()) {
                            usedMain[bestMainIdx] = true;
                            line.background_roman_lyric = from[bestMainIdx].roman_lyric;
                            borrowed = true;
                        }
                    }
                }
            }
            return borrowed;
        }

        void applyTtmlParse(std::int64_t id, Sources& found, const std::string& lang) {
            TtmlLyrics::Document doc = TtmlLyrics::parse(found.ttmlRaw, lang);
            found.ttmlParsedLang = lang;
            if (!doc.ok) {
                std::fprintf(stderr, "[TtmlLyrics] Parse failed for song %lld: %s\n", (long long) id,
                             doc.error.c_str());
                found.ttmlParseFailed = true;
                found.ttmlParseError = std::move(doc.error);
                found.ttml.clear();
                found.ttmlContributor.clear();
                found.ttmlLanguages.clear();
                return;
            }
            found.ttmlParseFailed = false;
            found.ttmlParseError.clear();
            if (!doc.diagnostics.empty() && !found.ttmlDiagnosticsLogged) {
                for (const auto& diag : doc.diagnostics) {
                    std::fprintf(stderr, "[TtmlLyrics] Song %lld diagnostic: %s\n", (long long) id, diag.c_str());
                }
                found.ttmlDiagnosticsLogged = true;
            }
            found.ttml = std::move(doc.lines);
            found.ttmlContributor = std::move(doc.contributor);
            found.ttmlLanguages = std::move(doc.translationLanguages);
        }

        void ensureTtmlLanguage(std::int64_t id, Sources& found) {
            if (found.ttmlRaw.empty() || found.ttmlParseFailed) {
                return;
            }
            const std::string target = translationLanguage();
            if (found.ttmlParsedLang != target) {
                applyTtmlParse(id, found, target);
                found.applied = Applied::None;
            }
        }

        b_music_base_ncm::lyric::ParseOptions ncmParseOptions() {
            b_music_base_ncm::lyric::ParseOptions opts;
            opts.fallback_mismatched_dynamic_lines = fallbackMismatchedDynamic();
            opts.prefer_line_lyrics = preferLineLyrics();
            return opts;
        }

        void ensureNcmParsed(Sources& found) {
            if (!found.ncmHasRaw) {
                return;
            }
            const auto opts = ncmParseOptions();
            if (found.ncmParsedFallbackMismatch == opts.fallback_mismatched_dynamic_lines &&
                found.ncmParsedPreferLine == opts.prefer_line_lyrics) {
                return;
            }
            found.ncm = b_music_base_ncm::lyric::parse_lyric(found.ncmRaw, opts);
            found.ncmParsedFallbackMismatch = opts.fallback_mismatched_dynamic_lines;
            found.ncmParsedPreferLine = opts.prefer_line_lyrics;
            found.applied = Applied::None;
        }

        void appendMetaLine(Entry& entry, const std::string& label, const std::string& value) {
            std::string text = trim(value);
            if (text.empty()) {
                return;
            }
            Line line;
            line.text = label + text;
            line.credit = true;
            entry.lines.push_back(std::move(line));
        }

        void appendMetadata(Entry& entry, const std::string& contributor, const std::string& translator,
                            const char* source) {
            if (entry.state != State::Ready) {
                return;
            }
            appendMetaLine(entry, "歌词贡献者：", contributor);
            appendMetaLine(entry, "翻译贡献者：", translator);
            appendMetaLine(entry, "歌词来源：", source);
        }

        void fetchNcm(std::int64_t id);
        void fetchTtml(std::int64_t id);

        bool wantsTtml(const Sources& found) {
            return priority() == Priority::Amll || found.ttmlWanted;
        }

        void settle(std::int64_t id) {
            auto source = sources.find(id);
            auto target = cache.find(id);
            if (source == sources.end() || target == cache.end()) {
                return;
            }
            Sources& found = source->second;
            ensureTtmlLanguage(id, found);
            ensureNcmParsed(found);
            const bool ncmInitialPending =
                    !found.ncmDone && (found.ncmTries == 0 || (found.ncmBusy && found.ncmTries == 1));
            const bool ttmlInitialPending =
                    !found.ttmlDone && (found.ttmlTries == 0 || (found.ttmlBusy && found.ttmlTries == 1));
            unsigned used = target->second.used;
            Applied plan = Applied::None;
            Entry next;
            if (priority() == Priority::Ncm) {
                if (ncmInitialPending) {
                    return;
                }
                Entry ncmEntry;
                bool needFallback = found.ncmFailed || !found.ncmHasRaw;
                if (found.ncmHasRaw && !found.ncmFailed) {
                    ncmEntry = convert(found.ncm);
                    needFallback = ncmEntry.state == State::Missing;
                }
                if (!needFallback) {
                    plan = Applied::Ncm;
                    next = std::move(ncmEntry);
                    appendMetadata(next, found.ncmLyricUser,
                                   next.translated ? found.ncmTransUser : std::string(), "网易云");
                } else {
                    found.ttmlWanted = true;
                    if (!found.ttml.empty()) {
                        next = convert(found.ttml);
                        if (next.state == State::Ready) {
                            plan = Applied::Ttml;
                            appendMetadata(next, found.ttmlContributor, std::string(), "AMLL-TTML");
                        }
                    }
                    if (plan == Applied::None) {
                        if (id == current && !found.ttmlDone && !found.ttmlBusy &&
                            std::chrono::steady_clock::now() >= found.ttmlRetry) {
                            fetchTtml(id);
                        }
                        if (ttmlInitialPending) {
                            return;
                        }
                        if (found.ncmHasRaw && !found.ncmFailed) {
                            plan = Applied::Ncm;
                            next = std::move(ncmEntry);
                            appendMetadata(next, found.ncmLyricUser,
                                           next.translated ? found.ncmTransUser : std::string(), "网易云");
                        } else {
                            plan = Applied::Failed;
                            next = target->second;
                            next.state = State::Failed;
                        }
                    }
                }
            } else {
                bool ncmUsable = found.ncmHasRaw && !found.ncmFailed && !found.ncm.empty();
                if (!found.ttml.empty()) {
                    std::vector<b_music_base_ncm::LyricLine> lines = found.ttml;
                    bool borrowed = false;
                    if (ncmUsable) {
                        borrowed = borrowTranslations(lines, found.ncm);
                        borrowRomanizations(lines, found.ncm);
                    }
                    next = convert(lines);
                    if (next.state == State::Ready) {
                        plan = ncmUsable ? Applied::Merged : Applied::Ttml;
                        appendMetadata(next, found.ttmlContributor,
                                       (borrowed && next.translated) ? found.ncmTransUser : std::string(),
                                       "AMLL-TTML");
                    }
                }
                if (plan == Applied::None && !ncmInitialPending) {
                    if (found.ncmHasRaw && !found.ncmFailed) {
                        Entry ncmEntry = convert(found.ncm);
                        if (ncmEntry.state != State::Missing || !ttmlInitialPending) {
                            plan = Applied::Ncm;
                            next = std::move(ncmEntry);
                            appendMetadata(next, found.ncmLyricUser,
                                           next.translated ? found.ncmTransUser : std::string(), "网易云");
                        }
                    } else if (!ttmlInitialPending) {
                        plan = Applied::Failed;
                        next = target->second;
                        next.state = State::Failed;
                    }
                }
            }
            if (plan == Applied::None || plan == found.applied) {
                return;
            }
            found.applied = plan;
            target->second = std::move(next);
            target->second.used = used;
            if (id == current) {
                revisionCount++;
            }
        }

        void refreshNcmParsing() {
            for (auto& [id, source] : sources) {
                if (id == current) {
                    ensureNcmParsed(source);
                    source.applied = Applied::None;
                    settle(id);
                } else {
                    source.applied = Applied::None;
                }
            }
        }
    }

    namespace {
        size_t chooseMirrorStart() {
            if (mirrorPinned.load(std::memory_order_relaxed)) {
                return mirrorStart.load(std::memory_order_relaxed);
            }
            bool direct = ProxyHttp::overrideMode() == ProxyHttp::OverrideMode::Direct ||
                    (ProxyHttp::overrideMode() == ProxyHttp::OverrideMode::None && !ProxyHttp::enabled());
            return direct ? AMLL_DOMESTIC_MIRROR : 0;
        }

        void fetchNcm(std::int64_t id) {
            auto source = sources.find(id);
            if (source == sources.end() || source->second.ncmBusy || source->second.ncmDone) {
                return;
            }
            source->second.ncmBusy = true;
            source->second.ncmTries++;
            const std::uint64_t gen = source->second.generation;
            const auto parseOpts = ncmParseOptions();
            MusicApi::request<NcmPayload>(
                    [id, parseOpts](MusicApi::Client& client) -> MusicApi::Result<NcmPayload> {
                        auto raw = client.get_lyric(id);
                        if (!raw) {
                            return raw.error();
                        }
                        NcmPayload payload;
                        payload.lines = b_music_base_ncm::lyric::parse_lyric(*raw, parseOpts);
                        payload.lyricUser = raw->lyric_user;
                        payload.transUser = raw->trans_user;
                        payload.raw = std::move(*raw);
                        return payload;
                    },
                    [id, gen, parseOpts](MusicApi::Result<NcmPayload> result) {
                        auto source = sources.find(id);
                        if (source == sources.end() || source->second.generation != gen) {
                            return;
                        }
                        Sources& found = source->second;
                        found.ncmBusy = false;
                        if (!result && found.ncmTries < NCM_TRIES) {
                            found.ncmFailed = true;
                            found.ncmRetry =
                                    std::chrono::steady_clock::now() + std::chrono::seconds(NCM_RETRY_SECONDS);
                            settle(id);
                            return;
                        }
                        found.ncmDone = true;
                        found.ncmFailed = !result;
                        if (result) {
                            found.ncmRaw = std::move(result->raw);
                            found.ncmHasRaw = true;
                            found.ncmParsedFallbackMismatch = parseOpts.fallback_mismatched_dynamic_lines;
                            found.ncmParsedPreferLine = parseOpts.prefer_line_lyrics;
                            found.ncm = std::move(result->lines);
                            found.ncmLyricUser = std::move(result->lyricUser);
                            found.ncmTransUser = std::move(result->transUser);
                        }
                        settle(id);
                    });
        }

        void fetchTtml(std::int64_t id) {
            auto source = sources.find(id);
            if (source == sources.end() || source->second.ttmlBusy || source->second.ttmlDone) {
                return;
            }
            source->second.ttmlBusy = true;
            source->second.ttmlTries++;
            const std::uint64_t gen = source->second.generation;
            MusicApi::request<std::string>(
                    [id](MusicApi::Client&) -> MusicApi::Result<std::string> {
                        std::string reason;
                        size_t first = chooseMirrorStart();
                        for (size_t step = 0; step < AMLL_MIRROR_COUNT; step++) {
                            size_t index = (first + step) % AMLL_MIRROR_COUNT;
                            ProxyHttp::Response response =
                                    ProxyHttp::get(std::string(AMLL_MIRRORS[index]) + std::to_string(id) + ".ttml",
                                                   TTML_CONNECT_SECONDS, TTML_TOTAL_SECONDS);
                            if (response.reached && response.status == 200) {
                                mirrorStart.store(index, std::memory_order_relaxed);
                                mirrorPinned.store(true, std::memory_order_relaxed);
                                return response.body;
                            }
                            if (response.reached && response.status == 404) {
                                mirrorStart.store(index, std::memory_order_relaxed);
                                mirrorPinned.store(true, std::memory_order_relaxed);
                                return std::string();
                            }
                            if (reason.empty()) {
                                reason = ProxyHttp::describe(response);
                            }
                        }
                        return b_music_base_ncm::make_error(b_music_base_ncm::Errc::NetworkFailure, reason, "AMLL");
                    },
                    [id, gen](MusicApi::Result<std::string> result) {
                        auto source = sources.find(id);
                        if (source == sources.end() || source->second.generation != gen) {
                            return;
                        }
                        Sources& found = source->second;
                        found.ttmlBusy = false;
                        if (!result && found.ttmlTries < TTML_TRIES) {
                            found.ttmlRetry =
                                    std::chrono::steady_clock::now() + std::chrono::seconds(TTML_RETRY_SECONDS);
                            settle(id);
                            return;
                        }
                        found.ttmlDone = true;
                        if (result && !result->empty()) {
                            found.ttmlRaw = *result;
                            found.ttmlDiagnosticsLogged = false;
                            applyTtmlParse(id, found, translationLanguage());
                        }
                        if (!result && id == current && wantsTtml(found)) {
                            const std::string& reason = result.error().message;
                            Notices::offer(
                                    Notices::Kind::Failed,
                                    reason.empty() ? std::string("AMLL 歌词获取失败") : "AMLL 歌词获取失败：" + reason,
                                    "重试", "正在重新获取",
                                    [id] {
                                        auto again = sources.find(id);
                                        if (again == sources.end() || again->second.ttmlBusy || !again->second.ttmlDone) {
                                            return;
                                        }
                                        again->second.ttmlDone = false;
                                        again->second.ttmlTries = 0;
                                        fetchTtml(id);
                                    },
                                    TTML_NOTICE_MS);
                        }
                        settle(id);
                    });
        }
    }

    Priority priority() {
        if (priorityState < 0) {
            priorityState = Json::text(Config::data(), "lyricPriority", "amll") == "ncm" ? (int) Priority::Ncm
                                                                                         : (int) Priority::Amll;
        }
        return (Priority) priorityState;
    }

    void setPriority(Priority value) {
        if (priority() == value) {
            return;
        }
        priorityState = (int) value;
        Config::data()["lyricPriority"] = value == Priority::Ncm ? "ncm" : "amll";
        Config::save();
        for (auto& [id, source] : sources) {
            source.applied = Applied::None;
            source.ttmlWanted = false;
            settle(id);
        }
        if (current != 0 && value == Priority::Amll) {
            auto source = sources.find(current);
            if (source != sources.end() && !source->second.ttmlDone && !source->second.ttmlBusy) {
                source->second.ttmlRetry = {};
                fetchTtml(current);
            }
        }
    }

    Script script() {
        if (scriptState < 0) {
            std::string saved = Json::text(Config::data(), "lyricScript", SCRIPT_KEYS[0]);
            scriptState = saved == SCRIPT_KEYS[1] ? 1 : saved == SCRIPT_KEYS[2] ? 2 : 0;
        }
        return (Script) scriptState;
    }

    void setScript(Script value) {
        if (script() == value) {
            return;
        }
        scriptState = (int) value;
        Config::data()["lyricScript"] = SCRIPT_KEYS[scriptState];
        Config::save();
        for (auto& [id, source] : sources) {
            source.applied = Applied::None;
            settle(id);
        }
    }

    std::string translationLanguage() {
        if (!translationLangLoaded) {
            std::string saved = Json::text(Config::data(), "lyricTranslationLanguage", DEFAULT_TRANSLATION_LANG);
            translationLangState = saved.empty() ? std::string(DEFAULT_TRANSLATION_LANG) : std::move(saved);
            translationLangLoaded = true;
        }
        return translationLangState;
    }

    void setTranslationLanguage(const std::string& value) {
        std::string next = value.empty() ? std::string(DEFAULT_TRANSLATION_LANG) : value;
        if (translationLanguage() == next) {
            return;
        }
        translationLangState = std::move(next);
        Config::data()["lyricTranslationLanguage"] = translationLangState;
        Config::save();
        for (auto& [id, source] : sources) {
            if (id == current) {
                ensureTtmlLanguage(id, source);
                source.applied = Applied::None;
                settle(id);
            } else {
                source.applied = Applied::None;
            }
        }
    }

    std::vector<std::string> translationLanguages() {
        auto source = sources.find(current);
        return source == sources.end() ? std::vector<std::string>{} : source->second.ttmlLanguages;
    }

    bool fallbackMismatchedDynamic() {
        if (fallbackMismatchedState < 0) {
            fallbackMismatchedState = Config::data().value("lyricFallbackMismatchedDynamic", false) ? 1 : 0;
        }
        return fallbackMismatchedState != 0;
    }

    void setFallbackMismatchedDynamic(bool value) {
        if (fallbackMismatchedDynamic() == value) {
            return;
        }
        fallbackMismatchedState = value ? 1 : 0;
        Config::data()["lyricFallbackMismatchedDynamic"] = value;
        Config::save();
        refreshNcmParsing();
    }

    bool preferLineLyrics() {
        if (preferLineState < 0) {
            preferLineState = Config::data().value("lyricPreferLine", false) ? 1 : 0;
        }
        return preferLineState != 0;
    }

    void setPreferLineLyrics(bool value) {
        if (preferLineLyrics() == value) {
            return;
        }
        preferLineState = value ? 1 : 0;
        Config::data()["lyricPreferLine"] = value;
        Config::save();
        refreshNcmParsing();
    }

    std::string translationLanguageLabel(const std::string& code) {
        if (code.empty()) {
            return "简体中文";
        }
        std::string norm;
        norm.reserve(code.size());
        for (unsigned char c : code) {
            norm.push_back(c == '_' ? '-' : (char) std::tolower(c));
        }
        if (norm == "all") {
            return "全部";
        }
        if (norm == "zh-hans" || norm == "zh-hans-cn" || norm == "zh-cn" || norm == "zh-sg") {
            return "简体中文";
        }
        if (norm == "zh-hant" || norm == "zh-hant-tw" || norm == "zh-tw" || norm == "zh-hk" || norm == "zh-mo") {
            return "繁体中文";
        }
        if (norm == "zh") {
            return "中文";
        }
        if (norm == "en") {
            return "英语";
        }
        if (norm == "ja") {
            return "日语";
        }
        if (norm == "ko") {
            return "韩语";
        }
        if (norm == "fr") {
            return "法语";
        }
        if (norm == "de") {
            return "德语";
        }
        if (norm == "es") {
            return "西班牙语";
        }
        if (norm == "ru") {
            return "俄语";
        }
        if (norm == "pt") {
            return "葡萄牙语";
        }
        if (norm == "it") {
            return "意大利语";
        }
        if (norm == "th") {
            return "泰语";
        }
        if (norm == "vi") {
            return "越南语";
        }
        if (norm == "id") {
            return "印尼语";
        }
        if (norm == "ar") {
            return "阿拉伯语";
        }
        return code;
    }

    void poll() {
        const MusicSearch::Song* playing = Player::current();
        std::int64_t id = playing != nullptr ? playing->id : 0;
        if (id != current) {
            current = id;
            revisionCount++;
        }
        if (id == 0) {
            return;
        }
        auto found = cache.find(id);
        if (found != cache.end()) {
            found->second.used = ++clock;
            auto source = sources.find(id);
            if (source != sources.end()) {
                ensureTtmlLanguage(id, source->second);
                ensureNcmParsed(source->second);
                if (source->second.applied == Applied::None &&
                    (source->second.ncmDone || source->second.ttmlDone || source->second.ncmTries > 0 ||
                     source->second.ttmlTries > 0)) {
                    settle(id);
                }
                const auto now = std::chrono::steady_clock::now();
                if (!source->second.ncmDone && !source->second.ncmBusy && now >= source->second.ncmRetry) {
                    fetchNcm(id);
                }
                if (wantsTtml(source->second) && !source->second.ttmlDone && !source->second.ttmlBusy &&
                    now >= source->second.ttmlRetry) {
                    fetchTtml(id);
                }
            }
            return;
        }
        Entry& entry = cache[id];
        entry.used = ++clock;
        Sources fresh;
        fresh.generation = ++sourceGeneration;
        sources[id] = std::move(fresh);
        prune();
        fetchNcm(id);
        if (priority() == Priority::Amll) {
            fetchTtml(id);
        }
    }

    void reload() {
        cache.clear();
        sources.clear();
        revisionCount++;
    }

    void retry() {
        auto found = cache.find(current);
        if (found != cache.end() && found->second.state == State::Failed) {
            sources.erase(found->first);
            cache.erase(found);
            revisionCount++;
        }
    }

    State state() {
        if (current == 0) {
            return State::Idle;
        }
        const Entry* entry = active();
        return entry == nullptr ? State::Loading : entry->state;
    }

    std::int64_t song() {
        return current;
    }

    const std::vector<Line>& lines() {
        const Entry* entry = active();
        return entry == nullptr || entry->state != State::Ready ? none : entry->lines;
    }

    bool synced() {
        const Entry* entry = active();
        return entry == nullptr || entry->synced;
    }

    bool dynamic() {
        const Entry* entry = active();
        return entry != nullptr && entry->dynamic;
    }

    bool translated() {
        const Entry* entry = active();
        return entry != nullptr && entry->translated;
    }

    bool romanized() {
        const Entry* entry = active();
        return entry != nullptr && entry->romanized;
    }

    bool hasVisibleRuby(std::string_view baseText, const std::vector<RubyTag>& ruby) {
        if (ruby.empty()) {
            return false;
        }
        std::string joined;
        for (const RubyTag& tag : ruby) {
            joined += tag.text;
        }
        joined = trim(joined);
        if (joined.empty()) {
            return false;
        }
        std::string base = trim(std::string(baseText));
        if (base.empty()) {
            return false;
        }
        return joined != base;
    }

    bool hasRuby() {
        const Entry* entry = active();
        return entry != nullptr && entry->ruby;
    }

    unsigned revision() {
        return revisionCount;
    }
}
