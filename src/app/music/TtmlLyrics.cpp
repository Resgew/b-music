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
        std::string normalizeLang(const std::string& raw) {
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

        bool isReplacement(const amll_parser::SubLyricContent& item) {
            return item.type.has_value() && normalizeLang(*item.type) == "replacement";
        }

        int translationRank(const amll_parser::SubLyricContent& item) {
            if (!item.language.has_value() || item.language->empty()) {
                return 0;
            }
            std::string lang = normalizeLang(*item.language);
            if (lang == "zh-hans" || lang == "zh-hans-cn" || lang == "zh-cn" || lang == "zh-sg") {
                return 4;
            }
            if (lang.rfind("zh-hans", 0) == 0) {
                return 3;
            }
            if (lang == "zh-hant" || lang == "zh-hant-tw" || lang == "zh-tw" || lang == "zh-hk" || lang == "zh-mo") {
                return 2;
            }
            if (lang == "zh" || lang.rfind("zh-", 0) == 0) {
                return 1;
            }
            return 0;
        }

        std::string pickTranslation(const std::vector<amll_parser::SubLyricContent>& items) {
            const amll_parser::SubLyricContent* best = nullptr;
            int bestRank = -1;
            for (const auto& item : items) {
                if (item.text.empty() || isReplacement(item)) {
                    continue;
                }
                int rank = translationRank(item);
                if (best == nullptr || rank > bestRank) {
                    best = &item;
                    bestRank = rank;
                }
            }
            return best != nullptr ? best->text : std::string();
        }

        void mapWords(const std::vector<amll_parser::Syllable>& srcWords,
                      bool isFallback,
                      const std::vector<amll_parser::SubLyricContent>& romans,
                      std::vector<b_music_base_ncm::DynamicLyricWord>& outWords,
                      std::string& outRoman) {
            const amll_parser::SubLyricContent* chosenRoman = romans.empty() ? nullptr : &romans.front();
            if (chosenRoman != nullptr && chosenRoman->words.empty()) {
                outRoman = chosenRoman->text;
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

    Document parse(std::string_view xml) {
        Document doc;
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

            if (!hasMainText && hasBg) {
                for (size_t idx = 0; idx < bgList.size(); ++idx) {
                    const auto* bg = bgList[idx];
                    b_music_base_ncm::LyricLine line;
                    line.duet = isDuet;
                    line.time = std::max(0, bg->start_time);
                    line.duration = std::max(0, bg->end_time - line.time);
                    line.original_lyric = bg->text;
                    line.translated_lyric = pickTranslation(bg->translations);
                    if (idx == 0 && line.translated_lyric.empty()) {
                        line.translated_lyric = pickTranslation(src.translations);
                    }
                    mapWords(bg->words, bg->is_fallback_word, bg->romanizations, line.dynamic_lyric, line.roman_lyric);
                    doc.lines.push_back(std::move(line));
                }
                continue;
            }

            b_music_base_ncm::LyricLine line;
            line.duet = isDuet;
            line.time = std::max(0, src.start_time);
            line.duration = std::max(0, src.end_time - line.time);
            line.original_lyric = src.text;
            line.translated_lyric = pickTranslation(src.translations);
            mapWords(src.words, src.is_fallback_word, src.romanizations, line.dynamic_lyric, line.roman_lyric);

            if (bgList.size() == 1) {
                const auto& bg = *bgList.front();
                line.background_lyric = bg.text;
                line.background_time = std::max(0, bg.start_time);
                line.background_duration = std::max(0, bg.end_time - line.background_time);
                line.background_translated_lyric = pickTranslation(bg.translations);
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

                    std::string tr = pickTranslation(bg->translations);
                    if (!tr.empty()) {
                        if (!line.background_translated_lyric.empty()) {
                            line.background_translated_lyric.push_back(' ');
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
