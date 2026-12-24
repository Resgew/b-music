#include "app/music/TtmlLyrics.h"

#define AMLL_PARSER_IMPLEMENTATION
#include "amll_parser.hpp"

#include <algorithm>
#include <cctype>
#include <iterator>
#include <string>
#include <vector>

namespace TtmlLyrics {

    namespace {
        std::string normalizeLang(std::string_view raw) {
            std::string out;
            out.reserve(raw.size());
            for (unsigned char c : raw) {
                if (c == '_') {
                    out.push_back('-');
                } else {
                    out.push_back((char) std::tolower(c));
                }
            }
            return out;
        }

        bool isZhHans(const std::string& lang) {
            return lang == "zh-hans" || lang == "zh-hans-cn" || lang == "zh-cn" || lang == "zh-sg" ||
                   lang.rfind("zh-hans-", 0) == 0;
        }

        bool isZhHant(const std::string& lang) {
            return lang == "zh-hant" || lang == "zh-hant-tw" || lang == "zh-tw" || lang == "zh-hk" || lang == "zh-mo" ||
                   lang.rfind("zh-hant-", 0) == 0;
        }

        std::string primarySubtag(const std::string& lang) {
            size_t dash = lang.find('-');
            return dash == std::string::npos ? lang : lang.substr(0, dash);
        }

        std::string canonicalLanguageCode(std::string_view raw) {
            std::string norm = normalizeLang(raw);
            if (norm.empty()) {
                return std::string();
            }
            if (isZhHans(norm)) {
                return "zh-Hans";
            }
            if (isZhHant(norm)) {
                return "zh-Hant";
            }
            if (norm == "zh") {
                return "zh";
            }
            std::string primary = primarySubtag(norm);
            static constexpr const char* KNOWN_PRIMARY[] = {"en", "ja", "ko", "fr", "de", "es", "ru",
                                                            "pt", "it", "th", "vi", "id", "ar"};
            for (const char* code : KNOWN_PRIMARY) {
                if (primary == code) {
                    return primary;
                }
            }
            return norm;
        }

        bool isReplacement(const amll_parser::SubLyricContent& item) {
            return item.type.has_value() && normalizeLang(*item.type) == "replacement";
        }

        int defaultFallbackRank(const amll_parser::SubLyricContent& item) {
            if (!item.language.has_value() || item.language->empty()) {
                return 0;
            }
            std::string lang = normalizeLang(*item.language);
            if (lang == "zh-hans" || lang == "zh-hans-cn" || lang == "zh-cn" || lang == "zh-sg") {
                return 40;
            }
            if (lang.rfind("zh-hans-", 0) == 0) {
                return 35;
            }
            if (isZhHant(lang)) {
                return 25;
            }
            if (lang == "zh" || lang.rfind("zh-", 0) == 0) {
                return 15;
            }
            return 0;
        }

        int languageMatchRank(const amll_parser::SubLyricContent& item, const std::string& target) {
            if (!item.language.has_value() || item.language->empty()) {
                return 0;
            }
            std::string lang = normalizeLang(*item.language);
            if (target == "zh-hans") {
                if (lang == "zh-hans" || lang == "zh-hans-cn" || lang == "zh-cn" || lang == "zh-sg") {
                    return 100;
                }
                if (lang.rfind("zh-hans-", 0) == 0) {
                    return 95;
                }
                if (lang == "zh") {
                    return 60;
                }
                if (isZhHant(lang)) {
                    return 40;
                }
                if (lang.rfind("zh-", 0) == 0) {
                    return 30;
                }
                return 0;
            }
            if (target == "zh-hant") {
                if (lang == "zh-hant" || lang == "zh-hant-tw" || lang == "zh-tw" || lang == "zh-hk" || lang == "zh-mo") {
                    return 100;
                }
                if (lang.rfind("zh-hant-", 0) == 0) {
                    return 95;
                }
                if (lang == "zh") {
                    return 60;
                }
                if (isZhHans(lang)) {
                    return 40;
                }
                if (lang.rfind("zh-", 0) == 0) {
                    return 30;
                }
                return 0;
            }
            if (target == "zh") {
                if (lang == "zh") {
                    return 100;
                }
                if (isZhHans(lang)) {
                    return 90;
                }
                if (isZhHant(lang)) {
                    return 85;
                }
                if (lang.rfind("zh-", 0) == 0) {
                    return 80;
                }
                return 0;
            }
            if (lang == target) {
                return 100;
            }
            if (lang.rfind(target + "-", 0) == 0) {
                return 95;
            }
            std::string targetPrimary = primarySubtag(target);
            if (primarySubtag(lang) == targetPrimary && targetPrimary != "zh") {
                return 85;
            }
            return defaultFallbackRank(item);
        }

        std::string normalizeNewlines(std::string_view raw) {
            std::string out;
            out.reserve(raw.size());
            for (size_t i = 0; i < raw.size(); ++i) {
                if (raw[i] == '\r') {
                    if (i + 1 < raw.size() && raw[i + 1] == '\n') {
                        ++i;
                    }
                    out.push_back('\n');
                } else {
                    out.push_back(raw[i]);
                }
            }
            size_t start = 0;
            size_t end = out.size();
            while (start < end && std::isspace((unsigned char) out[start]) != 0) {
                ++start;
            }
            while (end > start && std::isspace((unsigned char) out[end - 1]) != 0) {
                --end;
            }
            return out.substr(start, end - start);
        }

        void collectLanguages(const std::vector<amll_parser::SubLyricContent>& items,
                              std::vector<std::string>& out) {
            for (const auto& item : items) {
                if (item.text.empty() || isReplacement(item) || !item.language.has_value() || item.language->empty()) {
                    continue;
                }
                std::string code = canonicalLanguageCode(*item.language);
                if (!code.empty() && std::find(out.begin(), out.end(), code) == out.end()) {
                    out.push_back(std::move(code));
                }
            }
        }

        std::string pickTranslation(const std::vector<amll_parser::SubLyricContent>& items,
                                    const std::string& target) {
            if (target == "all") {
                std::vector<std::string> seen;
                std::string out;
                for (const auto& item : items) {
                    if (item.text.empty() || isReplacement(item)) {
                        continue;
                    }
                    std::string cleaned = normalizeNewlines(item.text);
                    if (cleaned.empty() || std::find(seen.begin(), seen.end(), cleaned) != seen.end()) {
                        continue;
                    }
                    if (!out.empty()) {
                        out.push_back('\n');
                    }
                    out += cleaned;
                    seen.push_back(std::move(cleaned));
                }
                return out;
            }
            const amll_parser::SubLyricContent* best = nullptr;
            int bestRank = -1;
            for (const auto& item : items) {
                if (item.text.empty() || isReplacement(item)) {
                    continue;
                }
                int rank = languageMatchRank(item, target);
                if (best == nullptr || rank > bestRank) {
                    best = &item;
                    bestRank = rank;
                }
            }
            return best != nullptr ? best->text : std::string();
        }

        std::string pickRomanization(const std::vector<amll_parser::SubLyricContent>& items) {
            const amll_parser::SubLyricContent* chosen = nullptr;
            for (const auto& item : items) {
                if (isReplacement(item)) {
                    continue;
                }
                if (!item.words.empty()) {
                    chosen = &item;
                    break;
                }
                if (chosen == nullptr && !normalizeNewlines(item.text).empty()) {
                    chosen = &item;
                }
            }
            if (chosen == nullptr) {
                return std::string();
            }
            std::string text = normalizeNewlines(chosen->text);
            if (text.empty() && !chosen->words.empty()) {
                std::string joined;
                for (const auto& w : chosen->words) {
                    joined += w.text;
                    if (w.ends_with_space) {
                        joined.push_back(' ');
                    }
                }
                text = normalizeNewlines(joined);
            }
            return text;
        }

        const amll_parser::SubLyricContent* selectRomanizationItem(
                const std::vector<amll_parser::SubLyricContent>& items) {
            const amll_parser::SubLyricContent* chosen = nullptr;
            for (const auto& item : items) {
                if (isReplacement(item)) {
                    continue;
                }
                if (!item.words.empty()) {
                    return &item;
                }
                if (chosen == nullptr && !normalizeNewlines(item.text).empty()) {
                    chosen = &item;
                }
            }
            return chosen;
        }

        void mapWords(const std::vector<amll_parser::Syllable>& srcWords,
                      bool isFallback,
                      const std::vector<amll_parser::SubLyricContent>& romans,
                      std::vector<b_music_base_ncm::DynamicLyricWord>& outWords,
                      std::string& outRoman) {
            const amll_parser::SubLyricContent* chosenRoman = selectRomanizationItem(romans);
            if (chosenRoman != nullptr) {
                outRoman = pickRomanization(romans);
            }

            if (srcWords.empty() || isFallback) {
                return;
            }

            std::vector<amll_parser::AmllWord> aligned;
            aligned.reserve(srcWords.size());
            for (const auto& w : srcWords) {
                amll_parser::AmllWord aw;
                aw.start_time = w.start_time;
                aw.end_time = w.end_time;
                aw.word = w.ends_with_space ? (w.text + " ") : w.text;
                aw.obscene = w.obscene;
                aw.empty_beat = w.empty_beat;
                aligned.push_back(std::move(aw));
            }

            if (chosenRoman != nullptr && !chosenRoman->words.empty()) {
                amll_parser::align_romanization(aligned, chosenRoman->words);
            }

            outWords.reserve(srcWords.size());
            for (size_t i = 0; i < srcWords.size(); ++i) {
                const auto& w = srcWords[i];
                const auto& aw = aligned[i];
                if (aw.word.empty()) {
                    continue;
                }
                b_music_base_ncm::DynamicLyricWord item;
                item.time = std::max(0, w.start_time);
                item.duration = std::max(0, w.end_time - w.start_time);
                item.word = aw.word;
                item.ends_with_space = w.ends_with_space;
                item.roman_word = aw.roman_word;
                item.obscene = w.obscene;
                item.empty_beat = w.empty_beat.value_or(0);
                if (!w.ruby.empty()) {
                    item.ruby.reserve(w.ruby.size());
                    for (const auto& r : w.ruby) {
                        b_music_base_ncm::LyricRubyTag tag;
                        tag.time = std::max(0, r.start_time);
                        tag.duration = std::max(0, r.end_time - r.start_time);
                        tag.text = r.text;
                        item.ruby.push_back(std::move(tag));
                    }
                }
                outWords.push_back(std::move(item));
            }
        }

        std::string joinValues(const std::vector<std::string>& values) {
            std::string out;
            for (size_t i = 0; i < values.size(); ++i) {
                if (i > 0) {
                    out += " / ";
                }
                out += values[i];
            }
            return out;
        }
    }

    Document parse(std::string_view xml, std::string_view translationLanguage) {
        Document doc;
        std::string target = normalizeLang(translationLanguage);
        if (target.empty()) {
            target = "zh-hans";
        }
        auto parsed = amll_parser::parse_ttml_document(xml, {.require_line_key = false, .allow_ms_suffix = true});
        if (!parsed) {
            return doc;
        }
        const auto& result = *parsed;

        amll_parser::DuetTracker duetTracker;
        doc.lines.reserve(result.lines.size());

        for (const auto& src : result.lines) {
            bool isDuet = duetTracker.next(result.metadata, src.agent_id);
            bool hasMainText = !src.text.empty();
            std::vector<const amll_parser::BackgroundVocal*> bgList;
            if (!src.background_vocals.empty()) {
                bgList.reserve(src.background_vocals.size());
                for (const auto& bg : src.background_vocals) {
                    if (!bg.text.empty()) {
                        bgList.push_back(&bg);
                    }
                }
            } else if (src.background_vocal.has_value() && !src.background_vocal->text.empty()) {
                bgList.push_back(&(*src.background_vocal));
            }
            bool hasBg = !bgList.empty();
            if (!hasMainText && !hasBg) {
                continue;
            }

            collectLanguages(src.translations, doc.translationLanguages);
            for (const auto* bg : bgList) {
                collectLanguages(bg->translations, doc.translationLanguages);
            }

            if (!hasMainText && hasBg) {
                for (size_t idx = 0; idx < bgList.size(); ++idx) {
                    const auto* bg = bgList[idx];
                    b_music_base_ncm::LyricLine line;
                    line.duet = isDuet;
                    line.time = std::max(0, bg->start_time);
                    line.duration = std::max(0, bg->end_time - line.time);
                    line.original_lyric = bg->text;
                    line.translated_lyric = pickTranslation(bg->translations, target);
                    if (idx == 0 && line.translated_lyric.empty()) {
                        line.translated_lyric = pickTranslation(src.translations, target);
                    }
                    const auto& romans = (idx == 0 && bg->romanizations.empty()) ? src.romanizations : bg->romanizations;
                    mapWords(bg->words, bg->is_fallback_word, romans, line.dynamic_lyric, line.roman_lyric);
                    doc.lines.push_back(std::move(line));
                }
                continue;
            }

            b_music_base_ncm::LyricLine line;
            line.duet = isDuet;
            line.time = std::max(0, src.start_time);
            line.duration = std::max(0, src.end_time - line.time);
            line.original_lyric = src.text;
            line.translated_lyric = pickTranslation(src.translations, target);
            mapWords(src.words, src.is_fallback_word, src.romanizations, line.dynamic_lyric, line.roman_lyric);

            if (bgList.size() == 1) {
                const auto& bg = *bgList.front();
                line.background_lyric = bg.text;
                line.background_time = std::max(0, bg.start_time);
                line.background_duration = std::max(0, bg.end_time - line.background_time);
                line.background_translated_lyric = pickTranslation(bg.translations, target);
                mapWords(bg.words,
                         bg.is_fallback_word,
                         bg.romanizations,
                         line.background_dynamic_lyric,
                         line.background_roman_lyric);
            } else if (bgList.size() > 1) {
                int bgStart = std::max(0, bgList.front()->start_time);
                int bgEnd = std::max(bgStart, bgList.front()->end_time);
                for (const auto* bg : bgList) {
                    const int s = std::max(0, bg->start_time);
                    const int e = std::max(s, bg->end_time);
                    bgStart = std::min(bgStart, s);
                    bgEnd = std::max(bgEnd, e);

                    if (!line.background_lyric.empty()) {
                        line.background_lyric.push_back(' ');
                    }
                    line.background_lyric += bg->text;

                    std::string tr = pickTranslation(bg->translations, target);
                    if (!tr.empty()) {
                        if (!line.background_translated_lyric.empty()) {
                            line.background_translated_lyric.push_back(target == "all" ? '\n' : ' ');
                        }
                        line.background_translated_lyric += tr;
                    }

                    std::vector<b_music_base_ncm::DynamicLyricWord> words;
                    std::string roman;
                    mapWords(bg->words, bg->is_fallback_word, bg->romanizations, words, roman);
                    if (!roman.empty()) {
                        if (!line.background_roman_lyric.empty()) {
                            line.background_roman_lyric.push_back(' ');
                        }
                        line.background_roman_lyric += roman;
                    }
                    if (!words.empty()) {
                        if (!line.background_dynamic_lyric.empty()) {
                            auto& prev = line.background_dynamic_lyric.back();
                            if (!prev.word.empty() && !std::isspace((unsigned char) prev.word.back())) {
                                prev.word.push_back(' ');
                                prev.ends_with_space = true;
                            }
                        }
                        line.background_dynamic_lyric.insert(line.background_dynamic_lyric.end(),
                                                             std::make_move_iterator(words.begin()),
                                                             std::make_move_iterator(words.end()));
                    }
                }
                line.background_time = bgStart;
                line.background_duration = std::max(0, bgEnd - bgStart);
            }

            doc.lines.push_back(std::move(line));
        }

        if (!result.metadata.author_names.empty()) {
            doc.contributor = joinValues(result.metadata.author_names);
        } else {
            doc.contributor = joinValues(result.metadata.author_ids);
        }
        return doc;
    }
}
