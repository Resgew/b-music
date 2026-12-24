#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace Lyrics {

    enum class State { Idle, Loading, Ready, Missing, Instrumental, Failed };
    enum class Priority { Amll, Ncm };
    enum class Script { Original, Simplified, Traditional };

    struct Word {
        int start = 0;
        int duration = 0;
        std::string text;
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
    };

    Priority priority();
    void setPriority(Priority value);
    Script script();
    void setScript(Script value);
    void poll();
    void retry();
    void reload();
    State state();
    std::int64_t song();
    const std::vector<Line>& lines();
    bool synced();
    bool dynamic();
    bool translated();
    unsigned revision();
}
