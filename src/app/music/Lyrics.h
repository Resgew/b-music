#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Lyrics {

    enum class State { Idle, Loading, Ready, Missing, Instrumental, Failed };
    enum class Priority { Amll, Ncm };
    enum class Script { Original, Simplified, Traditional };

    struct RubyTag {
        int start = 0;
        int duration = 0;
        std::string text;
    };

    struct Word {
        int start = 0;
        int duration = 0;
        std::string text;
        std::string roman;
        bool obscene = false;
        int emptyBeat = 0;
        std::vector<RubyTag> ruby;
    };

    struct Line {
        int start = 0;
        int duration = 0;
        std::string text;
        std::string translation;
        std::string roman;
        std::vector<Word> words;
        bool interlude = false;
        bool credit = false;
        bool duet = false;
        std::string background;
        int backgroundStart = 0;
        int backgroundDuration = 0;
        std::vector<Word> backgroundWords;
        std::string backgroundTranslation;
        std::string backgroundRoman;
    };

    Priority priority();
    void setPriority(Priority value);
    Script script();
    void setScript(Script value);
    std::string translationLanguage();
    void setTranslationLanguage(const std::string& value);
    bool fallbackMismatchedDynamic();
    void setFallbackMismatchedDynamic(bool value);
    bool preferLineLyrics();
    void setPreferLineLyrics(bool value);
    std::vector<std::string> translationLanguages();
    std::string translationLanguageLabel(const std::string& code);
    void poll();
    void retry();
    void reload();
    State state();
    std::int64_t song();
    const std::vector<Line>& lines();
    bool synced();
    bool dynamic();
    bool translated();
    bool romanized();
    bool hasVisibleRuby(std::string_view baseText, const std::vector<RubyTag>& ruby);
    bool hasRuby();
    unsigned revision();
}
