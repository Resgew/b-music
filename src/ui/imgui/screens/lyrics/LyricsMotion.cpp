#include "ui/imgui/screens/lyrics/LyricsMotion.h"
#include "app/music/Lyrics.h"
#include "app/system/Config.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/screens/lyrics/LyricsFeed.h"
#include "ui/imgui/screens/lyrics/LyricsText.h"
#include "ui/imgui/screens/shell/MainWindow.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace LyricsMotion {

    namespace {
        constexpr double LEAD_MS = 360.0;
        constexpr float STAGE_Y = 0.48f;
        constexpr float BASE_RATIO = 0.062f;
        constexpr float BASE_MIN = 30.0f;
        constexpr float BASE_MAX = 76.0f;
        constexpr float FILL = 0.8f;
        constexpr float ROW = 1.26f;
        constexpr size_t MAX_ROWS = 3;
        constexpr float SHRINK = 0.9f;
        constexpr float MIN_SHRINK = 0.6f;
        constexpr float SHORT_BOOST = 1.3f;
        constexpr float SHORT_FILL = 0.7f;
        constexpr float CASCADE_BOOST = 1.3f;
        constexpr float CASCADE_ROW = 1.14f;
        constexpr float CASCADE_SPAN = 0.42f;
        constexpr float CASCADE_UNIT = 0.5f;
        constexpr size_t CASCADE_UNITS = 4;
        constexpr size_t CASCADE_CHARS = 24;
        constexpr float SOLO_BOOST = 1.6f;
        constexpr float SOLO_FILL = 0.72f;
        constexpr size_t SOLO_MIN = 2;
        constexpr size_t SOLO_MAX = 5;
        constexpr float SOLO_PACE = 340.0f;
        constexpr float SOLO_OUT = 90.0f;
        constexpr int BALANCE_STEPS = 12;
        constexpr float REVEAL_LEAD = 70.0f;
        constexpr float SUNG_TONE = 0.88f;
        constexpr float AFTERGLOW = 320.0f;
        constexpr int LONG_NOTE_MS = 1000;
        constexpr size_t LONG_NOTE_CHARS = 7;
        constexpr int ASSEMBLE_MS = 420;
        constexpr size_t ASSEMBLE_MIN = 4;
        constexpr size_t ASSEMBLE_MAX = 12;
        constexpr float ASSEMBLE_LEAD = 140.0f;
        constexpr float ASSEMBLE_SPREAD_X = 1.5f;
        constexpr float ASSEMBLE_SPREAD_Y = 1.0f;
        constexpr float PUSH = 0.07f;
        constexpr float DRIFT = 0.05f;
        constexpr float FOLLOW = 0.3f;
        constexpr float CASCADE_FOLLOW = 0.45f;
        constexpr float PUNCH_GAIN = 1.16f;
        constexpr float PUNCH_PULL = 0.4f;
        constexpr float PUNCH_SHARE = 0.7f;
        constexpr float PUNCH_PUSH_MIN = 600.0f;
        constexpr float PUNCH_PUSH_MAX = 1300.0f;
        constexpr float PUNCH_IN = 280.0f;
        constexpr float PUNCH_OUT = 450.0f;
        constexpr float PUNCH_DIM = 0.4f;
        constexpr float GLOW = 0.14f;
        constexpr float HOLD_EDGE = 0.12f;
        constexpr float HOLD_SPREAD = 0.2f;
        constexpr float HOLD_WIDE = 1.1f;
        constexpr float HOLD_GROW = 0.03f;
        constexpr float HOLD_CREST = 0.1f;
        constexpr float HOLD_RISE = 0.02f;
        constexpr float HOLD_LIFT = 0.06f;
        constexpr float ECHO_RATIO = 0.56f;
        constexpr float ECHO_GAP = 0.42f;
        constexpr float ECHO_TONE = 0.8f;
        constexpr float ECHO_REST = 0.5f;
        constexpr float ECHO_POP = 0.22f;
        constexpr float ECHO_IN = 170.0f;
        constexpr float ECHO_SETTLE = 380.0f;
        constexpr float ECHO_HOLD = 500.0f;
        constexpr float ECHO_OUT = 420.0f;
        constexpr int ECHO_MS = 400;
        constexpr float ENTER_TIME = 0.3f;
        constexpr float TRAVEL_TIME = 0.9f;
        constexpr float TRAVEL_CURVE = 1.25f;
        constexpr float FADE_TIME = 0.4f;
        constexpr float CLEAR_GAP = 0.75f;
        constexpr float CLEAR_PAD = 0.15f;
        constexpr float EDGE_REACH = 16.0f;
        constexpr float EDGE_BAND = 0.13f;
        constexpr float PAN_ROOM = 0.7f;
        constexpr float STEP_MIN = 0.3f;
        constexpr float STEP_MAX = 0.9f;
        constexpr float PITCH_STEP = 2.5f;
        constexpr double PITCH_LEAST = 1200.0;
        constexpr float TRAIL_TONE = 0.3f;
        constexpr size_t TRAIL_MAX = 3;
        constexpr double OVERLAP_LEAD = 160.0;
        constexpr float EXTRA_RATIO = 0.46f;
        constexpr float EXTRA_MIN = 15.0f;
        constexpr float EXTRA_MAX = 24.0f;
        constexpr float EXTRA_ROW = 1.45f;
        constexpr float EXTRA_TONE = 0.62f;
        constexpr float ECHO_NOTE_RATIO = 0.82f;
        constexpr float ECHO_NOTE_MIN = 12.0f;
        constexpr float ECHO_NOTE_TONE = 0.52f;
        constexpr float ECHO_SECTION_GAP = 0.45f;
        constexpr float ECHO_NOTE_GAP = 0.08f;
        constexpr int BAR_COUNT = 5;
        constexpr float BAR_WIDE = 0.2f;
        constexpr float BAR_GAP = 0.27f;
        constexpr float BAR_TALL = 2.3f;
        constexpr float BAR_SOUND = 0.66f;
        constexpr float BAR_KICK = 0.42f;
        constexpr float BAR_IDLE = 0.04f;
        constexpr float BAR_HOP = 0.1f;
        constexpr float BAR_DIM = 0.55f;
        constexpr float BAR_RISE = 26.0f;
        constexpr float BAR_FALL = 7.0f;
        constexpr float KICK_FALL = 6.0f;
        constexpr float BAKE[] = {18.0f, 22.0f,  27.0f,  33.0f,  40.0f,  48.0f,  58.0f, 70.0f,
                                  84.0f, 100.0f, 120.0f, 144.0f, 172.0f, 206.0f, 248.0f};
        constexpr float BAKE_HEADROOM = 1.04f;
        constexpr double OVERLAP_MS = 250.0;
        constexpr float TEMPO_BASE = 380.0f;
        constexpr float TEMPO_MIN = 0.35f;
        constexpr float FAST_PACE = 280.0f;
        constexpr int FAST_LINE = 1600;
        constexpr float RUSH_LINE = 2600.0f;
        constexpr float RUSH_MIN = 0.55f;
        constexpr float CALM_LINE = 3000.0f;
        constexpr float CALM_MIN = 0.3f;
        constexpr size_t TITLE_MIN = 2;
        constexpr size_t UNIT_PARTS = 6;
        constexpr size_t UNIT_LETTERS = 16;
        constexpr float PUNCH_SAFE = 0.86f;
        constexpr double LEAD_MAX = 460.0;
        constexpr float NOTE_IN = 450.0f;
        constexpr float SYNTH_MIN = 90.0f;
        constexpr float SYNTH_MAX = 320.0f;
        constexpr float SYNTH_SHARE = 0.75f;
        constexpr float VOICE_NEAR = 0.1f;
        constexpr float VOICE_FAR = 0.24f;
        constexpr float SHARED_SIZE = 0.84f;
        constexpr float SHARED_WIDTH = 0.52f;
        constexpr float STACK_UP = 0.2f;
        constexpr float STACK_DOWN = 0.17f;
        constexpr float STACK_TALL = 0.44f;
        constexpr float GRADE_ROOM = 1.2f;
        constexpr float GRADE_HIGH = 1.06f;
        constexpr float GRADE_LOW = 0.4f;
        constexpr float GRADE_FAR = 1.3f;
        constexpr int SAME_LINE_MS = 400;

        enum class Layout { Block, Cascade, Solo };
        enum class Enter { Cut, Fade, Rise, Grow, Shrink, Slide, Type, Track, COUNT };
        enum class Leave { Tilt, Pan };
        enum class Move { Push, Pull, Drift, Still, COUNT };

        constexpr Enter CALM[] = {Enter::Fade, Enter::Cut, Enter::Rise, Enter::Type};
        constexpr Enter QUICK[] = {Enter::Cut, Enter::Fade, Enter::Rise};
        constexpr Leave ROUTES[] = {Leave::Tilt, Leave::Pan, Leave::Tilt, Leave::Tilt};
        constexpr float ENTER_ZOOMS[] = {0.84f, 1.0f, 1.14f};

        struct Letter {
            std::string text;
            float x = 0.0f;
            float dx = 0.0f;
            float dy = 0.0f;
            float w = 0.0f;
        };

        struct Word {
            std::string text;
            std::string roman;
            float x = 0.0f;
            float base = 0.0f;
            float width = 0.0f;
            float fit = 0.0f;
            float baseWidth = 0.0f;
            float baseFit = 0.0f;
            float rubyWidth = 0.0f;
            float baseOffset = 0.0f;
            float rubyOffsetX = 0.0f;
            float size = 0.0f;
            int start = 0;
            int duration = 0;
            int segment = 0;
            int appear = 0;
            int until = 0;
            int punchFrom = 0;
            int punchTo = 0;
            float spanX = 0.0f;
            float spanFit = 0.0f;
            bool glue = false;
            bool joined = false;
            bool title = false;
            bool emphasis = false;
            bool held = false;
            bool obscene = false;
            int emptyBeat = 0;
            float anchor = 0.5f;
            bool scatter = false;
            Enter enter = Enter::Rise;
            std::vector<Letter> letters;
            std::vector<Lyrics::RubyTag> ruby;
        };

        struct Note {
            std::string text;
            float x = 0.0f;
            float base = 0.0f;
            float size = 0.0f;
            int family = UiFont::MOTION_NOTE;
            float tone = EXTRA_TONE;
            int start = 0;
        };

        struct Echo {
            std::string text;
            float x = 0.0f;
            float base = 0.0f;
            float size = 0.0f;
            float width = 0.0f;
            float advance = 0.0f;
            float baseFit = 0.0f;
            float baseOffset = 0.0f;
            float rubyWidth = 0.0f;
            int start = 0;
            int duration = 0;
            std::vector<Lyrics::RubyTag> ruby;
        };

        struct Segment {
            int start = 0;
            int end = 0;
            float width = 0.0f;
        };

        struct Vec {
            float x = 0.0f;
            float y = 0.0f;
        };

        struct Veil {
            float left = 0.0f;
            float top = 0.0f;
            float right = 0.0f;
            float bottom = 0.0f;
            float band = 1.0f;
            float strength = 0.0f;
        };

        struct Shot {
            int line = -1;
            int start = 0;
            int duration = 0;
            bool interlude = false;
            Layout layout = Layout::Block;
            Leave leave = Leave::Tilt;
            float way = 1.0f;
            Vec at;
            float span = 1.0f;
            float shade = 1.0f;
            float shadeFrom = 1.0f;
            float shadeTo = 1.0f;
            Move move = Move::Push;
            float side = 1.0f;
            float entry = 1.0f;
            float layoutBase = 0.0f;
            float size = 0.0f;
            float width = 0.0f;
            float height = 0.0f;
            float bottom = 0.0f;
            std::vector<Word> words;
            std::vector<Segment> segments;
            std::vector<Note> notes;
            std::vector<Echo> echoes;
            float cx = 0.0f;
            float cy = 0.0f;
            float zoom = 1.0f;
            float age = 0.0f;
            float gone = 0.0f;
            bool placed = false;
            int voice = 0;
            bool shared = false;
            float tempo = 1.0f;
            float rush = 1.0f;
            float px = 0.0f;
            float py = 0.0f;
            float grade = 0.0f;
            bool below = false;
            bool showWordRoman = false;
        };

        Shot current;
        Shot partner;
        Shot outgoing;
        unsigned builtRevision = ~0u;
        std::int64_t builtSong = 0;
        float baking = 1.0f;
        float builtWidth = -1.0f;
        float builtHeight = -1.0f;
        bool reflowPending = false;
        bool builtTranslation = true;
        bool builtRomanization = true;
        bool builtRuby = true;
        bool builtSwapOrder = false;
        bool builtFixFuck = true;
        unsigned builtFonts = 0;
        float clock = 0.0f;
        Vec rig;
        Vec rigFrom;
        float travel = 1.0f;
        float travelTime = 1.0f;
        std::vector<Shot> trail;
        Vec lastStep;
        float heading = 1.0f;
        bool retrace = false;
        int sungStart = 0;
        int sungSpan = 0;
        Veil veil;
        float bars[AudioPulse::BANDS] = {};
        float kick = 0.0f;
        uint32_t beatSeen = 0;

        uint32_t white(float alpha) {
            int a = (int) std::lround(std::clamp(alpha, 0.0f, 1.0f) * 255.0f);
            return ((uint32_t) a << 24) | 0x00FFFFFFu;
        }

        float smooth(float t) {
            t = std::clamp(t, 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }

        float easeOut(float t) {
            t = std::clamp(t, 0.0f, 1.0f);
            float inverse = 1.0f - t;
            return 1.0f - inverse * inverse * inverse;
        }

        float mix(float a, float b, float t) {
            return a + (b - a) * t;
        }

        float follow(float value, float target, float speed, float dt) {
            return target + (value - target) * std::exp(-speed * dt);
        }

        uint32_t scramble(uint32_t value) {
            value ^= value >> 16;
            value *= 0x7FEB352Du;
            value ^= value >> 15;
            value *= 0x846CA68Bu;
            value ^= value >> 16;
            return value;
        }

        float signedUnit(uint32_t seed) {
            return (float) (scramble(seed) & 0xFFFFu) / 32767.5f - 1.0f;
        }

        bool translationOn() {
            return LyricsFeed::translation(Config::data().value("lyricTranslation", true));
        }

        bool romanizationOn() {
            return LyricsFeed::romanization(Config::data().value("lyricRomanization", false));
        }

        bool rubyOn() {
            return LyricsFeed::ruby(Config::data().value("lyricRuby", true));
        }

        bool swapOrderOn() {
            return LyricsFeed::swapSubLyrics(Config::data().value("lyricSwapTranslationRoman", false));
        }

        struct Unit {
            size_t first = 0;
            size_t last = 0;
            float width = 0.0f;
            float fit = 0.0f;
        };

        float rubySizeFor(float fontSize) {
            return std::max(9.0f, std::round(fontSize * 0.36f));
        }

        void measureWord(Word& word, float size) {
            word.size = size;
            word.baseWidth = UiFont::width(word.text, UiFont::MOTION_LYRIC, size);
            word.baseFit = UiFont::width(LyricsText::trimmedRight(word.text), UiFont::MOTION_LYRIC, size);
            word.rubyWidth = 0.0f;
            word.baseOffset = 0.0f;
            word.rubyOffsetX = 0.0f;
            if (!word.ruby.empty()) {
                float rubySize = rubySizeFor(size);
                for (const Lyrics::RubyTag& tag : word.ruby) {
                    word.rubyWidth += UiFont::width(tag.text, UiFont::MOTION_NOTE, rubySize);
                }
                float pad = word.rubyWidth > word.baseFit ? std::round(rubySize * 0.14f) : 0.0f;
                float slotFit = std::max(word.baseFit, word.rubyWidth + pad * 2.0f);
                float trail = std::max(0.0f, word.baseWidth - word.baseFit);
                word.fit = slotFit;
                word.width = slotFit + trail;
                word.baseOffset = (slotFit - word.baseFit) * 0.5f;
                word.rubyOffsetX = (slotFit - word.rubyWidth) * 0.5f;
            } else {
                word.width = word.baseWidth;
                word.fit = word.baseFit;
            }
        }

        void measure(std::vector<Word>& words, float size) {
            for (Word& word : words) {
                measureWord(word, size);
            }
        }

        std::vector<Unit> unitsOf(const std::vector<Word>& words, bool phrases) {
            std::vector<Unit> units;
            Unit unit;
            bool open = false;
            for (size_t i = 0; i < words.size(); i++) {
                if (!open) {
                    unit = Unit();
                    unit.first = i;
                    open = true;
                }
                unit.fit = unit.width + words[i].fit;
                unit.width += words[i].width;
                unit.last = i;
                bool ends = i + 1 == words.size() ||
                        (!words[i].glue &&
                         (words[i].text.back() == ' ' || (!phrases && i - unit.first + 1 >= UNIT_PARTS) ||
                          (!phrases &&
                           (LyricsText::startsWide(words[i].text) || LyricsText::startsWide(words[i + 1].text)))));
                if (ends) {
                    units.push_back(unit);
                    open = false;
                }
            }
            return units;
        }

        std::vector<size_t> breaks(const std::vector<Unit>& units, float width) {
            std::vector<size_t> starts;
            float x = 0.0f;
            for (size_t i = 0; i < units.size(); i++) {
                if (starts.empty() || (x > 0.0f && x + units[i].fit > width)) {
                    starts.push_back(i);
                    x = 0.0f;
                }
                x += units[i].width;
            }
            return starts;
        }

        std::vector<size_t> balanced(const std::vector<Unit>& units, float width) {
            std::vector<size_t> starts = breaks(units, width);
            if (starts.size() < 2) {
                return starts;
            }
            float low = width * 0.35f;
            float high = width;
            for (int step = 0; step < BALANCE_STEPS; step++) {
                float middle = (low + high) * 0.5f;
                if (breaks(units, middle).size() == starts.size()) {
                    high = middle;
                } else {
                    low = middle;
                }
            }
            return breaks(units, high);
        }

        size_t letterCount(const std::string& text) {
            return LyricsText::characters(LyricsText::trimmedRight(text)).size();
        }

        bool plainLetters(const std::string& text) {
            std::string core = LyricsText::trimmedRight(text);
            size_t letters = 0;
            for (unsigned char c : core) {
                if (c >= 0x80) {
                    return false;
                }
                if (std::isalpha(c) != 0) {
                    letters++;
                }
            }
            return letters >= ASSEMBLE_MIN;
        }

        bool longNote(const Word& word) {
            if (word.duration < LONG_NOTE_MS && word.emptyBeat <= 0) {
                return false;
            }
            size_t count = letterCount(word.text);
            return count > 0 && count <= LONG_NOTE_CHARS;
        }

        bool hasRubyIn(const std::vector<Word>& words) {
            for (const Word& word : words) {
                if (!word.ruby.empty()) {
                    return true;
                }
            }
            return false;
        }

        bool hasRomanIn(const std::vector<Word>& words) {
            for (const Word& word : words) {
                if (!word.roman.empty()) {
                    return true;
                }
            }
            return false;
        }

        void spell(Word& word, uint32_t seed) {
            word.letters.clear();
            std::vector<std::string> parts = LyricsText::characters(LyricsText::trimmedRight(word.text));
            float x = word.baseOffset;
            for (size_t i = 0; i < parts.size(); i++) {
                Letter letter;
                letter.text = parts[i];
                letter.x = x;
                float lean = parts.size() > 1 ? (float) i / (float) (parts.size() - 1) : 0.0f;
                letter.dx = (signedUnit(seed + (uint32_t) i * 7u) * 0.7f + (lean - 0.35f) * 0.9f) * word.size *
                        ASSEMBLE_SPREAD_X;
                letter.dy = signedUnit(seed + (uint32_t) i * 13u + 5u) * word.size * ASSEMBLE_SPREAD_Y;
                letter.w = UiFont::width(parts[i], UiFont::MOTION_LYRIC, word.size);
                x += letter.w;
                word.letters.push_back(std::move(letter));
            }
        }

        void centre(Shot& shot) {
            if (shot.words.empty()) {
                return;
            }
            float left = 1e9f;
            float right = -1e9f;
            for (const Word& word : shot.words) {
                left = std::min(left, word.x);
                right = std::max(right, word.x + word.fit);
            }
            float shiftX = -(left + right) * 0.5f;
            float shiftY = -shot.height * 0.5f;
            for (Word& word : shot.words) {
                word.x += shiftX;
                word.base += shiftY;
            }
            shot.width = right - left;
        }

        void layoutBlock(Shot& shot, std::vector<Word> words, float base, float room) {
            float size = base;
            std::vector<Unit> units;
            std::vector<size_t> starts;
            auto flow = [&]() {
                measure(words, size);
                units = unitsOf(words, true);
                for (const Unit& unit : units) {
                    if (unit.fit > room) {
                        units = unitsOf(words, false);
                        break;
                    }
                }
                starts = balanced(units, room);
            };
            flow();
            while (starts.size() > MAX_ROWS && size > base * MIN_SHRINK) {
                size = std::floor(size * SHRINK);
                flow();
            }
            if (starts.size() == 1) {
                float widest = 0.0f;
                for (const Unit& unit : units) {
                    widest += unit.width;
                }
                float boost = std::min(SHORT_BOOST, room * SHORT_FILL / std::max(1.0f, widest));
                if (boost > 1.05f) {
                    size = std::floor(size * boost);
                    flow();
                }
            }
            bool hasRuby = hasRubyIn(words);
            float rowScale = ROW;
            if (hasRuby) {
                rowScale += 0.38f;
            }
            if (shot.showWordRoman) {
                rowScale += 0.30f;
            }
            float rowH = std::round(size * rowScale);
            float baseline = UiFont::lineBaseline(0.0f, rowH, UiFont::MOTION_LYRIC, size) +
                    (hasRuby && !shot.showWordRoman ? size * 0.14f : 0.0f);
            for (size_t r = 0; r < starts.size(); r++) {
                size_t from = starts[r];
                size_t to = r + 1 < starts.size() ? starts[r + 1] : units.size();
                float width = 0.0f;
                for (size_t u = from; u < to; u++) {
                    width = u + 1 == to ? width + units[u].fit : width + units[u].width;
                }
                float x = -width * 0.5f;
                for (size_t u = from; u < to; u++) {
                    for (size_t i = units[u].first; i <= units[u].last; i++) {
                        words[i].x = x;
                        words[i].base = (float) r * rowH + baseline;
                        x += words[i].width;
                    }
                }
            }
            shot.size = size;
            shot.height = (float) starts.size() * rowH;
            shot.words = std::move(words);
            centre(shot);
        }

        void layoutCascade(Shot& shot, std::vector<Word> words, float base, float room) {
            float size = std::floor(base * CASCADE_BOOST);
            measure(words, size);
            std::vector<Unit> units = unitsOf(words, false);
            float widest = 0.0f;
            for (const Unit& unit : units) {
                widest = std::max(widest, unit.fit);
            }
            if (widest > room * CASCADE_UNIT) {
                size = std::floor(size * room * CASCADE_UNIT / widest);
                measure(words, size);
                units = unitsOf(words, false);
            }
            static const float two[] = {-0.55f, 0.55f};
            static const float three[] = {-1.0f, 0.85f, 0.1f};
            static const float four[] = {-0.9f, 0.3f, -0.25f, 1.0f};
            const float* table = units.size() == 2 ? two : units.size() == 3 ? three : four;
            bool hasRuby = hasRubyIn(words);
            float rowScale = CASCADE_ROW;
            if (hasRuby) {
                rowScale += 0.38f;
            }
            if (shot.showWordRoman) {
                rowScale += 0.30f;
            }
            float rowH = std::round(size * rowScale);
            float baseline = UiFont::lineBaseline(0.0f, rowH, UiFont::MOTION_LYRIC, size) +
                    (hasRuby && !shot.showWordRoman ? size * 0.14f : 0.0f);
            for (size_t u = 0; u < units.size(); u++) {
                float limit = std::max(0.0f, (room - units[u].fit) * 0.5f);
                float centreX = std::clamp(table[u] * shot.side * room * CASCADE_SPAN * 0.5f, -limit, limit);
                float x = centreX - units[u].fit * 0.5f;
                for (size_t i = units[u].first; i <= units[u].last; i++) {
                    words[i].x = x;
                    words[i].base = (float) u * rowH + baseline;
                    x += words[i].width;
                }
            }
            shot.size = size;
            shot.height = (float) units.size() * rowH;
            shot.words = std::move(words);
            centre(shot);
        }

        void layoutSolo(Shot& shot, std::vector<Word> words, const std::vector<Unit>& groups, float base, float room) {
            float big = std::floor(base * SOLO_BOOST);
            bool hasRuby = hasRubyIn(words);
            float rowScale = ROW + (hasRuby ? 0.38f : 0.0f) + (shot.showWordRoman ? 0.30f : 0.0f);
            float rowH = std::round(big * rowScale);
            shot.width = 0.0f;
            for (size_t g = 0; g < groups.size(); g++) {
                float size = big;
                auto fit = [&]() {
                    float x = 0.0f;
                    float span = 0.0f;
                    for (size_t i = groups[g].first; i <= groups[g].last; i++) {
                        measureWord(words[i], size);
                        span = x + words[i].fit;
                        x += words[i].width;
                    }
                    return span;
                };
                float span = fit();
                if (span > room * SOLO_FILL) {
                    size = std::floor(size * room * SOLO_FILL / span);
                    span = fit();
                }
                float baseline = UiFont::lineBaseline(0.0f, rowH, UiFont::MOTION_LYRIC, size) - rowH * 0.5f +
                        (hasRuby && !shot.showWordRoman ? size * 0.14f : 0.0f);
                float x = -span * 0.5f;
                for (size_t i = groups[g].first; i <= groups[g].last; i++) {
                    words[i].x = x;
                    words[i].base = baseline;
                    words[i].segment = (int) g;
                    x += words[i].width;
                }
                Segment segment;
                segment.start = words[groups[g].first].start;
                segment.width = span;
                shot.segments.push_back(segment);
                shot.width = std::max(shot.width, span);
            }
            for (size_t g = 0; g < shot.segments.size(); g++) {
                shot.segments[g].end = g + 1 < shot.segments.size() ? shot.segments[g + 1].start : 0x7FFFFFFF;
            }
            shot.size = big;
            shot.height = rowH;
            shot.words = std::move(words);
        }

        void addNotes(Shot& shot, const std::string& text, int family, float size, float tone, float room, int start) {
            std::string trimmed = LyricsText::trimmedRight(text);
            if (trimmed.empty()) {
                return;
            }
            float rowH = std::round(size * EXTRA_ROW);
            for (const std::string& row : UiFont::wrap(trimmed, family, size, room)) {
                Note note;
                note.text = row;
                note.size = size;
                note.family = family;
                note.tone = tone;
                note.start = start;
                float width = UiFont::width(row, family, size);
                note.x = -width * 0.5f;
                note.base = shot.bottom + UiFont::lineBaseline(0.0f, rowH, family, size);
                shot.width = std::max(shot.width, width);
                shot.bottom += rowH;
                shot.below = true;
                shot.notes.push_back(std::move(note));
            }
        }

        void addEchoes(Shot& shot, const Lyrics::Line& line, float room, bool translation, bool romanization, bool ruby,
                       bool swapOrder, float extra) {
            if (shot.words.empty()) {
                return;
            }
            std::vector<Lyrics::Word> source = line.backgroundWords;
            if (source.empty() && !line.background.empty()) {
                int start = line.backgroundStart;
                int duration = line.backgroundDuration;
                if (duration <= 0) {
                    start = line.start;
                    for (const Word& word : shot.words) {
                        start = std::max(start, word.start + word.duration);
                    }
                    duration = ECHO_MS;
                }
                source.push_back({start, duration, line.background});
            }
            if (source.empty()) {
                return;
            }
            const Word& last = shot.words.back();
            float size = std::max(EXTRA_MIN, std::round(last.size * ECHO_RATIO));
            float echoRubySize = std::max(8.5f, std::round(size * 0.36f));
            bool anyEchoRuby = false;
            std::vector<Echo> echoes;
            float total = 0.0f;
            int echoStart = source.front().start;
            for (const Lyrics::Word& word : source) {
                Echo echo;
                echo.text = LyricsText::trimmedRight(word.text);
                if (echo.text.empty()) {
                    continue;
                }
                echo.size = size;
                echo.start = word.start;
                echo.duration = word.duration;
                echoStart = std::min(echoStart, echo.start);
                echo.baseFit = UiFont::width(echo.text, UiFont::MOTION_LYRIC, size);
                float rawAdv = UiFont::width(word.text, UiFont::MOTION_LYRIC, size);
                if (ruby && Lyrics::hasVisibleRuby(word.text, word.ruby)) {
                    echo.ruby = word.ruby;
                    anyEchoRuby = true;
                    for (const Lyrics::RubyTag& tag : echo.ruby) {
                        echo.rubyWidth += UiFont::width(tag.text, UiFont::MOTION_NOTE, echoRubySize);
                    }
                    float pad = echo.rubyWidth > echo.baseFit ? std::round(echoRubySize * 0.14f) : 0.0f;
                    float slotFit = std::max(echo.baseFit, echo.rubyWidth + pad * 2.0f);
                    float trail = std::max(0.0f, rawAdv - echo.baseFit);
                    echo.width = slotFit;
                    echo.advance = slotFit + trail;
                    echo.baseOffset = (slotFit - echo.baseFit) * 0.5f;
                } else {
                    echo.width = echo.baseFit;
                    echo.advance = rawAdv;
                }
                total += echo.advance;
                echoes.push_back(std::move(echo));
            }
            if (echoes.empty()) {
                return;
            }
            total += echoes.back().width - echoes.back().advance;
            std::string bgRoman = romanization ? LyricsText::trimmedRight(line.backgroundRoman) : std::string();
            std::string bgTranslation =
                    translation ? LyricsText::trimmedRight(line.backgroundTranslation) : std::string();
            bool hasBgNote = !bgRoman.empty() || !bgTranslation.empty();
            float left = last.x + last.fit + last.size * ECHO_GAP;
            bool beside = shot.layout != Layout::Solo && echoes.front().start >= last.start &&
                    left + total <= room * 0.5f && !hasBgNote && (!anyEchoRuby || hasRubyIn(shot.words));
            if (beside) {
                shot.width = std::max(shot.width, (left + total) * 2.0f);
                for (Echo& echo : echoes) {
                    echo.x = left;
                    echo.base = last.base;
                    left += echo.advance;
                }
            } else {
                if (!shot.notes.empty()) {
                    shot.bottom += std::round(extra * ECHO_SECTION_GAP);
                }
                float rubyBand = anyEchoRuby ? echoRubySize + std::round(size * 0.08f) : 0.0f;
                float rowH = std::round(size * EXTRA_ROW) + rubyBand;
                bool centered = !shot.notes.empty() || hasBgNote;
                size_t from = 0;
                while (from < echoes.size()) {
                    size_t to = from;
                    float span = 0.0f;
                    while (to < echoes.size() && (to == from || span + echoes[to].advance <= room)) {
                        span += echoes[to].advance;
                        to++;
                    }
                    span += echoes[to - 1].width - echoes[to - 1].advance;
                    bool only = !centered && from == 0 && to == echoes.size() && shot.layout != Layout::Solo;
                    float x = only ? std::clamp(last.x + last.fit - span, -room * 0.5f,
                                                std::max(-room * 0.5f, room * 0.5f - span))
                                   : -span * 0.5f;
                    for (size_t i = from; i < to; i++) {
                        echoes[i].x = x;
                        echoes[i].base = shot.bottom + rubyBand +
                                UiFont::lineBaseline(0.0f, rowH - rubyBand, UiFont::MOTION_LYRIC, size);
                        x += echoes[i].advance;
                    }
                    float rowLeft = only ? std::clamp(last.x + last.fit - span, -room * 0.5f,
                                                      std::max(-room * 0.5f, room * 0.5f - span))
                                         : -span * 0.5f;
                    shot.width = std::max(shot.width, std::max(std::fabs(rowLeft), std::fabs(rowLeft + span)) * 2.0f);
                    shot.bottom += rowH;
                    shot.below = true;
                    from = to;
                }
                if (hasBgNote) {
                    shot.bottom += std::round(size * ECHO_NOTE_GAP);
                    float noteSize =
                            std::clamp(std::round(extra * ECHO_NOTE_RATIO), ECHO_NOTE_MIN, std::min(extra, size));
                    if (swapOrder) {
                        if (!bgTranslation.empty()) {
                            addNotes(shot, bgTranslation, UiFont::MOTION_NOTE, noteSize, ECHO_NOTE_TONE, room,
                                     echoStart);
                        }
                        if (!bgRoman.empty()) {
                            addNotes(shot, bgRoman, UiFont::MOTION_NOTE, noteSize, ECHO_NOTE_TONE * 0.88f, room,
                                     echoStart);
                        }
                    } else {
                        if (!bgRoman.empty()) {
                            addNotes(shot, bgRoman, UiFont::MOTION_NOTE, noteSize, ECHO_NOTE_TONE * 0.88f, room,
                                     echoStart);
                        }
                        if (!bgTranslation.empty()) {
                            addNotes(shot, bgTranslation, UiFont::MOTION_NOTE, noteSize, ECHO_NOTE_TONE, room,
                                     echoStart);
                        }
                    }
                }
            }
            shot.echoes = std::move(echoes);
        }

        bool sings(const Lyrics::Line& line) {
            return !line.credit && !line.interlude;
        }

        bool overlapping(int index) {
            const std::vector<Lyrics::Line>& lines = LyricsFeed::lines();
            const Lyrics::Line& line = lines[(size_t) index];
            for (int i = index - 1; i >= 0 && i >= index - 3; i--) {
                const Lyrics::Line& before = lines[(size_t) i];
                if (sings(before) && before.start + before.duration > line.start + OVERLAP_MS) {
                    return true;
                }
            }
            for (int i = index + 1; i < (int) lines.size() && i <= index + 3; i++) {
                const Lyrics::Line& after = lines[(size_t) i];
                if (sings(after) && after.start + OVERLAP_MS < line.start + line.duration) {
                    return true;
                }
            }
            return false;
        }

        bool duetSong() {
            static unsigned checked = ~0u;
            static bool found = false;
            if (checked != LyricsFeed::revision()) {
                checked = LyricsFeed::revision();
                found = false;
                for (const Lyrics::Line& line : LyricsFeed::lines()) {
                    found = found || line.duet;
                }
            }
            return found;
        }

        std::string plainKey(const std::string& text) {
            static const char* skipped[] = {"\xE2\x80\x99", "\xE2\x80\x98", "\xEF\xBC\x8C", "\xE3\x80\x82",
                                            "\xEF\xBC\x81", "\xEF\xBC\x9F", "\xE3\x80\x81", "\xE2\x80\xA6",
                                            "\xE2\x80\x94", "\xC2\xB7",     "\xE3\x80\x8A", "\xE3\x80\x8B",
                                            "\xE2\x80\x9C", "\xE2\x80\x9D", "\xE3\x80\x80"};
            std::string out;
            for (const std::string& part : LyricsText::characters(text)) {
                if (part.size() == 1) {
                    unsigned char c = (unsigned char) part[0];
                    if (std::isalnum(c) != 0) {
                        out += (char) std::tolower(c);
                    }
                    continue;
                }
                bool skip = false;
                for (const char* mark : skipped) {
                    skip = skip || part == mark;
                }
                if (!skip) {
                    out += part;
                }
            }
            return out;
        }

        std::string titleKey() {
            std::string name = LyricsFeed::title();
            if (name.empty()) {
                return std::string();
            }
            for (const char* cut : {" (", "(", "\xEF\xBC\x88", " - ", " feat", " ft.", "[", "\xE3\x80\x90"}) {
                size_t at = name.find(cut);
                if (at != std::string::npos && at > 0) {
                    name = name.substr(0, at);
                }
            }
            std::string key = plainKey(name);
            return LyricsText::characters(key).size() >= TITLE_MIN ? key : std::string();
        }

        void bindTitle(std::vector<Word>& words) {
            std::string key = titleKey();
            if (key.empty() || words.size() < 2) {
                return;
            }
            std::string joined;
            std::vector<size_t> starts;
            for (const Word& word : words) {
                starts.push_back(joined.size());
                joined += plainKey(word.text);
            }
            starts.push_back(joined.size());
            for (size_t at = joined.find(key); at != std::string::npos; at = joined.find(key, at + 1)) {
                auto first = std::find(starts.begin(), starts.end(), at);
                auto last = std::find(starts.begin(), starts.end(), at + key.size());
                if (first == starts.end() || last == starts.end()) {
                    continue;
                }
                size_t from = (size_t) (first - starts.begin());
                size_t to = (size_t) (last - starts.begin());
                while (to > from + 1 && starts[to - 1] == starts[to]) {
                    to--;
                }
                auto open = [&](size_t i) {
                    return i == 0 || i >= words.size() || words[i - 1].text.back() == ' ' ||
                            LyricsText::startsWide(words[i - 1].text) || LyricsText::startsWide(words[i].text);
                };
                if (!open(from) || !open(to)) {
                    continue;
                }
                for (size_t i = from; i < to && i < words.size(); i++) {
                    words[i].title = true;
                    words[i].glue = i + 1 < to;
                }
            }
        }

        float baseSize(float w, bool shared) {
            float base = std::clamp(std::round(w * BASE_RATIO), BASE_MIN, BASE_MAX);
            return shared ? std::round(base * SHARED_SIZE) : base;
        }

        Shot build(int index, float w, bool translation, bool romanization, bool ruby, bool swapOrder, bool fixFuck) {
            Shot shot;
            const std::vector<Lyrics::Line>& lines = LyricsFeed::lines();
            if (index < 0 || index >= (int) lines.size()) {
                return shot;
            }
            const Lyrics::Line& line = lines[(size_t) index];
            shot.line = index;
            shot.start = line.start;
            shot.duration = line.duration;
            shot.interlude = line.interlude;
            shot.shared = !line.interlude && overlapping(index);
            float base = baseSize(w, shot.shared);
            shot.layoutBase = base;
            shot.size = base;
            if (line.interlude) {
                return shot;
            }
            shot.voice = duetSong() ? (line.duet ? 1 : -1) : 0;
            std::vector<Word> words;
            bool timed = !line.words.empty();
            if (timed) {
                for (const Lyrics::Word& from : line.words) {
                    if (from.text.empty()) {
                        continue;
                    }
                    Word word;
                    word.text = (!fixFuck && from.obscene) ? LyricsText::maskObscene(from.text) : from.text;
                    word.roman = from.roman;
                    word.start = from.start;
                    word.duration = from.duration;
                    word.obscene = from.obscene;
                    word.emptyBeat = from.emptyBeat;
                    if (ruby && Lyrics::hasVisibleRuby(from.text, from.ruby)) {
                        word.ruby = from.ruby;
                    }
                    words.push_back(std::move(word));
                }
            } else {
                for (const std::string& piece : LyricsText::pieces(line.text)) {
                    Word word;
                    word.text = piece;
                    words.push_back(std::move(word));
                }
            }
            for (size_t i = 0; i < words.size(); i++) {
                size_t lead = words[i].text.find_first_not_of(' ');
                if (lead == 0) {
                    continue;
                }
                if (i > 0 && words[i - 1].text.back() != ' ') {
                    words[i - 1].text += ' ';
                }
                if (lead == std::string::npos) {
                    words.erase(words.begin() + (std::ptrdiff_t) i);
                    i--;
                    continue;
                }
                words[i].text.erase(0, lead);
            }
            if (words.empty()) {
                return shot;
            }
            bindTitle(words);
            float room = w * FILL * (shot.shared && shot.voice != 0 ? SHARED_WIDTH : 1.0f);
            measure(words, base);
            std::vector<Unit> units = unitsOf(words, false);
            if (!timed) {
                float gap =
                        std::clamp((float) line.duration * SYNTH_SHARE / (float) units.size(), SYNTH_MIN, SYNTH_MAX);
                for (size_t u = 0; u < units.size(); u++) {
                    for (size_t i = units[u].first; i <= units[u].last; i++) {
                        words[i].start = line.start + (int) std::lround(gap * (float) u);
                        words[i].duration = (int) std::lround(gap);
                    }
                }
            }
            bool wideText = false;
            size_t chars = 0;
            for (const Word& word : words) {
                wideText = wideText || LyricsText::startsWide(word.text);
                chars += letterCount(word.text);
            }
            uint32_t seed = scramble((uint32_t) index * 2654435761u + (uint32_t) line.start);
            shot.side = (seed & 1u) != 0 ? -1.0f : 1.0f;
            shot.leave = ROUTES[(seed >> 8) % 4u];
            shot.way = shot.leave == Leave::Tilt ? 1.0f : shot.side;
            shot.move = (Move) ((seed >> 12) % (uint32_t) Move::COUNT);
            shot.entry = ENTER_ZOOMS[(seed >> 16) % 3u];
            std::vector<Unit> groups = unitsOf(words, wideText);
            float pace =
                    (float) (words.back().start - words.front().start) / (float) std::max<size_t>(1, groups.size() - 1);
            bool soloFits = timed && groups.size() >= SOLO_MIN && groups.size() <= SOLO_MAX && pace >= SOLO_PACE;
            bool cascadeFits =
                    !wideText && units.size() >= 2 && units.size() <= CASCADE_UNITS && chars <= CASCADE_CHARS;
            std::vector<Layout> options = {Layout::Block};
            float beat = units.size() > 1
                    ? (float) (words[units.back().first].start - words.front().start) / (float) (units.size() - 1)
                    : (float) line.duration;
            shot.tempo = std::clamp(beat / TEMPO_BASE, TEMPO_MIN, 1.0f);
            bool hurried = beat < FAST_PACE || line.duration < FAST_LINE;
            if (hurried) {
                shot.leave = Leave::Tilt;
                shot.way = 1.0f;
                shot.entry = 1.0f;
            }
            if (cascadeFits && !shot.shared && !hurried) {
                options.push_back(Layout::Cascade);
            }
            if (soloFits && !shot.shared && !hurried) {
                options.push_back(Layout::Solo);
                options.push_back(Layout::Solo);
            }
            shot.layout = options[(seed >> 4) % options.size()];
            Enter enter = (Enter) ((seed >> 20) % (uint32_t) Enter::COUNT);
            if (units.size() > 9 || wideText || shot.shared) {
                enter = CALM[(seed >> 20) % 4u];
            }
            if (hurried) {
                enter = QUICK[(seed >> 20) % 3u];
            }
            const Unit& tail = units.back();
            size_t tailIndex = tail.last;
            bool assemble = timed && !wideText && tail.first == tail.last && plainLetters(words[tailIndex].text) &&
                    letterCount(words[tailIndex].text) <= ASSEMBLE_MAX && words[tailIndex].duration >= ASSEMBLE_MS &&
                    ((seed >> 24) & 1u) != 0 && !shot.shared && !hurried;
            for (Word& word : words) {
                word.enter = enter;
            }
            for (const Unit& unit : units) {
                int from = words[unit.first].start;
                int until = from;
                int trigger = -1;
                size_t letters = 0;
                bool named = false;
                for (size_t i = unit.first; i <= unit.last; i++) {
                    from = std::min(from, words[i].start);
                    until = std::max(until, words[i].start + words[i].duration);
                    letters += letterCount(words[i].text);
                    named = named || words[i].glue;
                    if (trigger < 0 && longNote(words[i])) {
                        trigger = words[i].start;
                    }
                }
                if (trigger < 0 && unit.last > unit.first && !named && until - from >= LONG_NOTE_MS && letters > 0 &&
                    letters <= LONG_NOTE_CHARS) {
                    trigger = from;
                }
                bool whole = named || letters <= UNIT_LETTERS;
                for (size_t i = unit.first; i <= unit.last; i++) {
                    Word& word = words[i];
                    int hit = whole ? trigger : longNote(word) ? word.start : -1;
                    word.joined = whole;
                    word.appear = whole ? from : word.start;
                    word.until = whole ? until : word.start + word.duration;
                    word.held = timed && hit >= 0;
                    word.emphasis = word.held && !shot.shared;
                    word.punchFrom = hit;
                    word.punchTo = word.until;
                }
            }
            shot.showWordRoman = romanization && hasRomanIn(words);
            if (shot.layout == Layout::Solo) {
                for (size_t g = 0; g < groups.size(); g++) {
                    Enter style = g + 1 == groups.size()    ? enter
                            : ((seed >> (g + 5)) & 1u) != 0 ? Enter::Cut
                                                            : Enter::Fade;
                    for (size_t i = groups[g].first; i <= groups[g].last; i++) {
                        words[i].enter = style;
                    }
                }
                layoutSolo(shot, std::move(words), groups, base, room);
            } else if (shot.layout == Layout::Cascade) {
                layoutCascade(shot, std::move(words), base, room);
            } else {
                layoutBlock(shot, std::move(words), base, room);
            }
            for (size_t i = 0; i < shot.words.size(); i++) {
                spell(shot.words[i], seed + 97u + (uint32_t) i * 31u);
            }
            for (const Unit& unit : units) {
                const Word& head = shot.words[unit.first];
                const Word& rear = shot.words[unit.last];
                float left = head.x;
                float span = rear.x + rear.fit - head.x;
                bool level = head.joined;
                for (size_t i = unit.first; i <= unit.last; i++) {
                    level = level && shot.words[i].base == head.base;
                }
                for (size_t i = unit.first; i <= unit.last; i++) {
                    Word& word = shot.words[i];
                    word.spanX = level ? left : word.x;
                    word.spanFit = level ? span : word.fit;
                    size_t lead = level ? unit.first : i;
                    size_t rear = level ? unit.last : i;
                    bool opens = lead == 0 || shot.words[lead - 1].base != word.base;
                    bool closes = rear + 1 >= shot.words.size() || shot.words[rear + 1].base != word.base;
                    word.anchor = shot.layout == Layout::Solo ? 0.5f : closes ? 0.0f : opens ? 1.0f : 0.5f;
                    if (unit.last > unit.first &&
                        (word.enter == Enter::Track || (word.enter == Enter::Type && word.title))) {
                        word.enter = Enter::Fade;
                    }
                }
            }
            shot.words[tailIndex].scatter = assemble && !shot.words[tailIndex].title;
            shot.bottom = shot.height * 0.5f + shot.size * 0.3f;
            float extra = std::clamp(std::round(base * EXTRA_RATIO), EXTRA_MIN, EXTRA_MAX);
            auto addRoman = [&] {
                if (!romanization || shot.showWordRoman || line.roman.empty()) {
                    return;
                }
                if (!shot.notes.empty()) {
                    shot.bottom += std::round(extra * 0.22f);
                }
                float romanSize = std::clamp(std::round(extra * 0.88f), EXTRA_MIN, extra);
                addNotes(shot, line.roman, UiFont::MOTION_NOTE, romanSize, EXTRA_TONE * 0.88f, room, shot.start);
            };
            auto addTranslation = [&] {
                if (!translation || line.translation.empty()) {
                    return;
                }
                if (!shot.notes.empty()) {
                    shot.bottom += std::round(extra * 0.22f);
                }
                addNotes(shot, line.translation, UiFont::MOTION_NOTE, extra, EXTRA_TONE, room, shot.start);
            };
            if (swapOrder) {
                addTranslation();
                addRoman();
            } else {
                addRoman();
                addTranslation();
            }
            addEchoes(shot, line, room, translation, romanization, ruby, swapOrder, extra);
            return shot;
        }

        void refit(Shot& shot, Shot rebuilt) {
            if (rebuilt.line < 0) {
                shot = {};
                return;
            }
            float ratio = rebuilt.size / std::max(1.0f, shot.size);
            rebuilt.cx = shot.cx * ratio;
            rebuilt.cy = shot.cy * ratio;
            rebuilt.zoom = shot.zoom / ratio;
            rebuilt.grade = shot.grade / ratio;
            rebuilt.age = shot.age;
            rebuilt.px = shot.px;
            rebuilt.py = shot.py;
            rebuilt.placed = true;
            if (&shot == &current) {
                // Trail positions are relative to the current shot's layout.
                for (Shot& past : trail) {
                    past.at.x *= ratio;
                    past.at.y *= ratio;
                    past.span *= ratio;
                }
            }
            shot = std::move(rebuilt);
        }

        int lineAt(double ms) {
            const std::vector<Lyrics::Line>& lines = LyricsFeed::lines();
            int found = -1;
            for (int i = 0; i < (int) lines.size(); i++) {
                if (lines[(size_t) i].credit) {
                    continue;
                }
                if (lines[(size_t) i].start > ms) {
                    break;
                }
                found = i;
            }
            return found;
        }

        int partnerAt(int target) {
            const auto& lines = LyricsFeed::lines();
            int found = -1;
            int distance = SAME_LINE_MS + 1;
            for (int i = target - 1; i >= 0; i--) {
                const auto& line = lines[(size_t) i];
                if (line.start < partner.start - SAME_LINE_MS) {
                    break;
                }
                int delta = std::abs(line.start - partner.start);
                if (sings(line) && line.duet == (partner.voice > 0) && delta < distance) {
                    found = i;
                    distance = delta;
                }
            }
            return found;
        }

        int targetAt(double ms) {
            const std::vector<Lyrics::Line>& lines = LyricsFeed::lines();
            int now = lineAt(ms + LEAD_MS);
            int ahead = lineAt(ms + LEAD_MAX);
            if (ahead == now) {
                return now;
            }
            if (now >= 0 && ms < (double) lines[(size_t) now].start + (double) lines[(size_t) now].duration) {
                return now;
            }
            return ahead;
        }

        float holdOf(const Word& word, double ms) {
            if (!word.held) {
                return 0.0f;
            }
            float in = smooth((float) (ms - (word.punchFrom - 100.0)) / PUNCH_IN);
            float out = 1.0f - smooth((float) (ms - (word.punchTo - 150.0)) / PUNCH_OUT);
            return in * out;
        }

        float punchOf(const Word& word, double ms) {
            if (!word.emphasis) {
                return 0.0f;
            }
            float push =
                    std::clamp((float) (word.punchTo - word.punchFrom) * PUNCH_SHARE, PUNCH_PUSH_MIN, PUNCH_PUSH_MAX);
            float in = smooth((float) (ms - (word.punchFrom - 100.0)) / push);
            float out = 1.0f - smooth((float) (ms - (word.punchTo - 150.0)) / PUNCH_OUT);
            return in * out;
        }

        struct Aim {
            float x = 0.0f;
            float y = 0.0f;
            float zoom = 1.0f;
            float urgency = 0.0f;
        };

        Aim aimFor(const Shot& shot, double ms, float w, float h, float fit = 1.0f) {
            Aim aim;
            if (shot.width > 1.0f) {
                fit = std::min(fit, w * 0.94f / (shot.width * (1.0f + PUSH)));
            }
            float tall = shot.bottom + shot.height * 0.5f;
            if (tall > 1.0f) {
                fit = std::min(fit, h * 0.84f / (tall * (1.0f + PUSH)));
            }
            float progress = shot.duration > 0
                    ? std::clamp((float) (ms - shot.start) / (float) shot.duration, 0.0f, 1.0f)
                    : 0.0f;
            float travel = shot.move == Move::Push ? progress : shot.move == Move::Pull ? 1.0f - progress : 0.5f;
            float reach = std::clamp((float) shot.duration / CALM_LINE, CALM_MIN, 1.0f);
            aim.zoom = fit * (1.0f + PUSH * (0.5f + (travel - 0.5f) * reach));
            float middle = shot.below ? (shot.bottom - shot.height * 0.5f) * 0.5f : 0.0f;
            aim.y = middle;
            if (shot.layout != Layout::Solo && !shot.words.empty()) {
                const Word* active = &shot.words.front();
                for (const Word& word : shot.words) {
                    if (word.start <= ms) {
                        active = &word;
                    }
                }
                const Word& last = shot.words.back();
                float share = (shot.layout == Layout::Cascade ? CASCADE_FOLLOW : FOLLOW) * shot.tempo * reach;
                aim.x = (active->x + active->fit * 0.5f - (last.x + last.fit * 0.5f)) * share;
                aim.y = middle + (active->base - last.base) * share;
            }
            if (shot.move == Move::Drift) {
                aim.x += shot.side * (progress - 0.5f) * w * DRIFT * reach / aim.zoom;
            }
            float slackX = std::max(0.0f, (w * 0.97f / aim.zoom - shot.width) * 0.5f);
            float slackY = std::max(0.0f, (h * 0.92f / aim.zoom - tall) * 0.5f);
            aim.x = std::clamp(aim.x, -slackX, slackX);
            aim.y = std::clamp(aim.y, middle - slackY, middle + slackY);
            for (const Word& word : shot.words) {
                float punch = punchOf(word, ms);
                if (punch <= aim.urgency) {
                    continue;
                }
                float wide = std::max(1.0f, word.spanFit);
                float close = std::max(aim.zoom, std::min(aim.zoom * PUNCH_GAIN, w * PUNCH_SAFE / wide));
                aim.urgency = punch;
                aim.zoom = mix(aim.zoom, close, punch);
                aim.x = mix(aim.x, word.spanX + word.spanFit * 0.5f, punch * PUNCH_PULL);
                aim.y = mix(aim.y, word.base - word.size * 0.3f, punch * PUNCH_PULL);
            }
            return aim;
        }

        float bakeFor(float pixels) {
            float wanted = pixels * BAKE_HEADROOM;
            for (float step : BAKE) {
                if (step >= wanted) {
                    return step;
                }
            }
            return BAKE[sizeof(BAKE) / sizeof(BAKE[0]) - 1];
        }

        void glyphs(const std::string& text, float x, float base, float pixels, uint32_t color, int family,
                    float still = 0.0f) {
            if (text.empty() || pixels < 2.0f || (color >> 24) == 0) {
                return;
            }
            float bake = bakeFor((still > 0.0f ? still : pixels) * baking);
            float savedFactor = UiRender::scaleFactor;
            float savedX = UiRender::pivotX;
            float savedY = UiRender::pivotY;
            UiRender::pivotX = x * UiRender::uiScale + UiRender::offsetX;
            UiRender::pivotY = base * UiRender::uiScale + UiRender::offsetY;
            UiRender::scaleFactor = pixels / bake;
            UiFont::drawOnBaseline(text, x, base, color, family, bake);
            UiRender::scaleFactor = savedFactor;
            UiRender::pivotX = savedX;
            UiRender::pivotY = savedY;
        }

        struct Lens {
            float ox = 0.0f;
            float oy = 0.0f;
            float cx = 0.0f;
            float cy = 0.0f;
            float zoom = 1.0f;

            float x(float world) const {
                return ox + (world - cx) * zoom;
            }

            float y(float world) const {
                return oy + (world - cy) * zoom;
            }
        };

        struct Pose {
            float alpha = 1.0f;
            float dx = 0.0f;
            float dy = 0.0f;
            float scale = 1.0f;
            float spacing = 0.0f;
            int shown = -1;
        };

        Pose poseFor(const Word& word, float t, float tempo) {
            Pose pose;
            float em = word.size;
            t /= std::max(0.1f, tempo);
            switch (word.enter) {
                case Enter::Cut: pose.alpha = smooth(t / 45.0f); break;
                case Enter::Fade: pose.alpha = smooth(t / 460.0f); break;
                case Enter::Rise:
                    pose.alpha = smooth(t / 200.0f);
                    pose.dy = (1.0f - easeOut(t / 340.0f)) * 0.3f * em * (0.5f + 0.5f * tempo);
                    break;
                case Enter::Grow:
                    pose.alpha = smooth(t / 240.0f);
                    pose.scale = 0.7f + 0.3f * easeOut(t / 440.0f);
                    break;
                case Enter::Shrink:
                    pose.alpha = smooth(t / 200.0f);
                    pose.scale = 1.34f - 0.34f * easeOut(t / 480.0f);
                    break;
                case Enter::Slide:
                    pose.alpha = smooth(t / 220.0f);
                    pose.dx = (1.0f - easeOut(t / 400.0f)) * 0.9f * em;
                    break;
                case Enter::Type: {
                    float count = (float) std::max<size_t>(1, word.letters.size());
                    float step = std::clamp((float) word.duration * 0.8f / count, 26.0f, 90.0f);
                    pose.shown = (int) std::floor(t / step) + 1;
                    break;
                }
                case Enter::Track:
                    pose.alpha = smooth(t / 320.0f);
                    pose.spacing = (1.0f - easeOut(t / 560.0f)) * 0.34f * em;
                    break;
                default: break;
            }
            return pose;
        }

        struct Swell {
            float shift = 0.0f;
            float scale = 1.0f;
            float lift = 0.0f;
            float glow = 0.0f;
        };

        Swell swellFor(const Word& word, const Letter& letter, double ms) {
            Swell swell;
            float hold = holdOf(word, ms);
            if (hold <= 0.01f) {
                return swell;
            }
            float length = std::max(200.0f, (float) (word.punchTo - word.punchFrom) - 150.0f);
            float along = std::clamp((float) (ms - word.punchFrom) / length, 0.0f, 1.0f);
            float crest = -HOLD_EDGE + (1.0f + 2.0f * HOLD_EDGE) * along;
            float span = std::max(1.0f, word.spanFit);
            float spread = std::max(HOLD_SPREAD, HOLD_WIDE * word.size / span);
            float edge = (word.x + letter.x - word.spanX) / span;
            float away = (edge + letter.w * 0.5f / span - crest) / spread;
            float peak = std::exp(-away * away);
            auto grown = [&](float at) {
                return HOLD_GROW * at +
                        HOLD_CREST * spread * 0.8862269f * (std::erf((at - crest) / spread) + std::erf(crest / spread));
            };
            float beatBoost = 1.0f + (float) std::min(word.emptyBeat, 4) * 0.10f;
            swell.shift = hold * span * (grown(edge) - grown(word.anchor));
            swell.scale = 1.0f + hold * (HOLD_GROW + HOLD_CREST * peak) * beatBoost;
            swell.lift = hold * (HOLD_RISE + HOLD_LIFT * peak) * word.size * beatBoost;
            swell.glow = hold * (0.6f + 0.9f * peak) * beatBoost;
            return swell;
        }

        void letterOut(const Word& word, const Letter& letter, float x, float y, float pixels, float zoom, float shown,
                       float lit, double ms, float still) {
            Swell swell = swellFor(word, letter, ms);
            float size = pixels * swell.scale;
            x += swell.shift * zoom;
            y -= swell.lift * zoom;
            if (swell.glow > 0.02f) {
                float spread = std::max(1.0f, size * 0.022f);
                uint32_t halo = white(lit * GLOW * swell.glow);
                for (int d = 0; d < 4; d++) {
                    float ox = d == 0 ? spread : d == 1 ? -spread : 0.0f;
                    float oy = d == 2 ? spread : d == 3 ? -spread : 0.0f;
                    glyphs(letter.text, x + ox, y + oy, size, halo, UiFont::MOTION_LYRIC, still);
                }
            }
            glyphs(letter.text, x, y, size, white(shown), UiFont::MOTION_LYRIC, still);
        }

        void shroud(float strength) {
            veil.strength = strength;
            if (strength <= 0.0f) {
                UiFont::clearFade();
                return;
            }
            UiFont::Fade fade;
            fade.left = veil.left;
            fade.top = veil.top;
            fade.right = veil.right;
            fade.bottom = veil.bottom;
            fade.band = veil.band;
            fade.strength = strength;
            UiFont::setFade(fade);
        }

        float veiled(float left, float top, float right, float bottom) {
            if (veil.strength <= 0.0f) {
                return 1.0f;
            }
            float room = std::min(std::min(left - veil.left, veil.right - right),
                                  std::min(top - veil.top, veil.bottom - bottom));
            return mix(1.0f, smooth(room / veil.band), veil.strength);
        }

        void drawWordRuby(const Word& word, float centerX, float baseY, float basePixels, float scale,
                          double ms, float wordGlow, float alpha) {
            if (word.ruby.empty() || alpha <= 0.003f) {
                return;
            }
            float size = basePixels * scale;
            float rubySize = std::max(9.0f, size * 0.36f);
            std::vector<float> tagWidths;
            tagWidths.reserve(word.ruby.size());
            float totalW = 0.0f;
            for (const Lyrics::RubyTag& tag : word.ruby) {
                float tw = UiFont::width(tag.text, UiFont::MOTION_NOTE, rubySize);
                tagWidths.push_back(tw);
                totalW += tw;
            }
            float rx = centerX - totalW * 0.5f;
            float ry = baseY - UiFont::ascent(UiFont::MOTION_LYRIC, size) - rubySize * 0.22f;
            for (size_t i = 0; i < word.ruby.size(); i++) {
                const Lyrics::RubyTag& tag = word.ruby[i];
                float tagTone = 0.50f;
                if (tag.start > 0 || tag.duration > 0) {
                    float tagEnd = (float) (tag.start + std::max(tag.duration, 120));
                    if (ms >= tag.start) {
                        float litIn = smooth((float) (ms - tag.start) / 90.0f);
                        float tagGlow = 1.0f - smooth(((float) ms - tagEnd) / AFTERGLOW);
                        tagTone = mix(0.50f, 0.82f + 0.18f * tagGlow, litIn);
                    }
                } else if (word.start > 0 || word.duration > 0) {
                    if (ms >= word.start) {
                        float litIn = smooth((float) (ms - word.start) / 90.0f);
                        tagTone = mix(0.50f, 0.82f + 0.18f * wordGlow, litIn);
                    }
                } else {
                    tagTone = 0.88f;
                }
                glyphs(tag.text, rx, ry, rubySize, white(alpha * tagTone * 0.90f), UiFont::MOTION_NOTE, rubySize);
                rx += tagWidths[i];
            }
        }

        void drawWordRoman(const Shot& shot, const Word& word, float centerX, float baseY, float size, double ms,
                           float glow, float alpha) {
            if (!shot.showWordRoman || word.roman.empty() || alpha <= 0.003f) {
                return;
            }
            float romanSize = std::max(10.0f, size * 0.28f);
            float romanW = UiFont::width(word.roman, UiFont::MOTION_NOTE, romanSize);
            float rx = centerX - romanW * 0.5f;
            float ry = baseY + romanSize * 1.15f;
            float romanTone = ms >= word.start ? (0.72f + 0.28f * glow) : 0.52f;
            glyphs(word.roman, rx, ry, romanSize, white(alpha * romanTone * 0.86f), UiFont::MOTION_NOTE, romanSize);
        }

        void drawWord(const Shot& shot, const Word& word, const Lens& lens, double ms, float alpha, float crowd) {
            if (word.letters.empty()) {
                return;
            }
            alpha *= 1.0f - PUNCH_DIM * std::max(0.0f, crowd - punchOf(word, ms));
            if (shot.layout == Layout::Solo) {
                const Segment& segment = shot.segments[(size_t) word.segment];
                if ((size_t) word.segment + 1 < shot.segments.size()) {
                    alpha *= 1.0f - smooth(((float) ms - ((float) segment.end - REVEAL_LEAD - SOLO_OUT)) / SOLO_OUT);
                }
                if (ms < segment.start - REVEAL_LEAD - 40.0) {
                    return;
                }
            }
            if (alpha <= 0.003f) {
                return;
            }
            float end = (float) std::max(word.until, word.start + 120);
            float glow = ms >= word.start ? 1.0f - smooth(((float) ms - end) / AFTERGLOW) : 1.0f;
            float tone = word.title ? 1.0f : SUNG_TONE + (1.0f - SUNG_TONE) * glow;
            float pixels = word.size * lens.zoom;
            if (word.scatter) {
                float span = std::clamp((float) word.duration * 0.7f, 380.0f, 900.0f);
                float count = (float) word.letters.size();
                float uLast = 0.0f;
                float maxLift = 0.0f;
                for (size_t i = 0; i < word.letters.size(); i++) {
                    const Letter& letter = word.letters[i];
                    float stagger = count > 1.0f ? span * 0.4f * (float) i / (count - 1.0f) : 0.0f;
                    float u = ((float) (ms - (word.start - ASSEMBLE_LEAD)) - stagger) / (span * 0.6f);
                    if (u <= 0.0f) {
                        continue;
                    }
                    uLast = std::max(uLast, u);
                    maxLift = std::max(maxLift, swellFor(word, letter, ms).lift * lens.zoom);
                    float away = 1.0f - easeOut(u);
                    letterOut(word, letter, lens.x(word.x + letter.x + letter.dx * away),
                              lens.y(word.base + letter.dy * away), pixels, lens.zoom, alpha * tone * smooth(u * 1.8f),
                              alpha, ms, pixels);
                }
                if (uLast > 0.0f) {
                    float rubyFade = smooth((uLast - 0.15f) / 0.7f);
                    float centerX = lens.x(word.x + word.fit * 0.5f);
                    float baseY = lens.y(word.base);
                    drawWordRuby(word, centerX, baseY - maxLift * 0.85f, pixels, 1.0f, ms, glow, alpha * rubyFade);
                    drawWordRoman(shot, word, centerX, baseY, pixels, ms, glow, alpha * rubyFade);
                }
                return;
            }
            float t = (float) (ms - ((word.enter == Enter::Type ? word.start : word.appear) - REVEAL_LEAD));
            if (t <= 0.0f) {
                return;
            }
            Pose pose = poseFor(word, t, shot.tempo);
            float shown = alpha * tone * pose.alpha;
            float size = pixels * pose.scale;
            float y = lens.y(word.base + pose.dy);
            float pivot = pose.scale > 1.0f ? word.spanX : word.spanX + word.spanFit * 0.5f;
            float wordScreenX = lens.x(pivot + pose.dx + (word.x - pivot) * pose.scale);
            if (pose.shown >= 0 || pose.spacing != 0.0f || holdOf(word, ms) > 0.01f) {
                float maxLift = 0.0f;
                float minX = 0.0f;
                float maxX = 0.0f;
                bool hasBounds = false;
                float letterZoom = lens.zoom * pose.scale;
                for (size_t i = 0; i < word.letters.size(); i++) {
                    const Letter& letter = word.letters[i];
                    float at = word.x + letter.x + (float) i * pose.spacing;
                    float baseLetterX = lens.x(pivot + pose.dx + (at - pivot) * pose.scale);
                    Swell swell = swellFor(word, letter, ms);
                    float lx = baseLetterX + swell.shift * letterZoom;
                    float lw = letter.w * swell.scale * letterZoom;
                    if (!hasBounds) {
                        minX = lx;
                        maxX = lx + lw;
                        hasBounds = true;
                    } else {
                        minX = std::min(minX, lx);
                        maxX = std::max(maxX, lx + lw);
                    }
                    maxLift = std::max(maxLift, swell.lift * letterZoom);
                    if (pose.shown < 0 || (int) i < pose.shown) {
                        letterOut(word, letter, baseLetterX, y, size, letterZoom, shown, alpha * pose.alpha, ms,
                                  pixels);
                    }
                }
                float rubyReveal = pose.shown < 0
                        ? 1.0f
                        : smooth((float) pose.shown / (float) std::max<size_t>(1, word.letters.size()));
                float centerX = hasBounds ? (minX + maxX) * 0.5f
                                          : wordScreenX + word.fit * lens.zoom * pose.scale * 0.5f;
                drawWordRuby(word, centerX, y - maxLift * 0.85f, pixels, pose.scale, ms, glow,
                             alpha * pose.alpha * rubyReveal);
                drawWordRoman(shot, word, centerX, y, size, ms, glow, alpha * pose.alpha * rubyReveal);
                return;
            }
            float baseScreenX = wordScreenX + word.baseOffset * lens.zoom * pose.scale;
            float centerX = wordScreenX + word.fit * lens.zoom * pose.scale * 0.5f;
            glyphs(LyricsText::trimmedRight(word.text), baseScreenX, y, size, white(shown), UiFont::MOTION_LYRIC,
                   pixels);
            drawWordRuby(word, centerX, y, pixels, pose.scale, ms, glow, alpha * pose.alpha);
            drawWordRoman(shot, word, centerX, y, size, ms, glow, alpha * pose.alpha);
        }

        void drawEcho(const Echo& echo, const Lens& lens, double ms, float alpha, float extras) {
            float t = (float) (ms - (echo.start - REVEAL_LEAD));
            if (t <= 0.0f) {
                return;
            }
            float end = (float) (echo.start + std::max(echo.duration, 120));
            float live = 1.0f - smooth(((float) ms - end - ECHO_HOLD) / ECHO_OUT);
            float glow = 1.0f - smooth(((float) ms - end) / AFTERGLOW);
            float tone = ECHO_REST + (ECHO_TONE - ECHO_REST) * glow;
            float scale = 1.0f + ECHO_POP * (1.0f - easeOut(t / ECHO_SETTLE));
            float echoAlpha = alpha * tone * smooth(t / ECHO_IN) * std::max(extras, live);
            float x = lens.x(echo.x + echo.width * 0.5f) - echo.width * lens.zoom * scale * 0.5f;
            float y = lens.y(echo.base);
            float size = echo.size * lens.zoom * scale;
            glyphs(echo.text, x + echo.baseOffset * lens.zoom * scale, y, size, white(echoAlpha), UiFont::MOTION_LYRIC,
                   echo.size * lens.zoom);
            if (!echo.ruby.empty()) {
                float rubySize = std::max(8.5f, size * 0.36f);
                std::vector<float> tagWidths;
                tagWidths.reserve(echo.ruby.size());
                float totalW = 0.0f;
                for (const Lyrics::RubyTag& tag : echo.ruby) {
                    float tw = UiFont::width(tag.text, UiFont::MOTION_NOTE, rubySize);
                    tagWidths.push_back(tw);
                    totalW += tw;
                }
                float rx = x + (echo.width * lens.zoom * scale - totalW) * 0.5f;
                float ry = y - UiFont::ascent(UiFont::MOTION_LYRIC, size) - rubySize * 0.22f;
                for (size_t i = 0; i < echo.ruby.size(); i++) {
                    const Lyrics::RubyTag& tag = echo.ruby[i];
                    float tagTone = 0.55f;
                    if (tag.start > 0 || tag.duration > 0) {
                        float tagEnd = (float) (tag.start + std::max(tag.duration, 120));
                        if (ms >= tag.start) {
                            float litIn = smooth((float) (ms - tag.start) / 90.0f);
                            float tagGlow = 1.0f - smooth(((float) ms - tagEnd) / AFTERGLOW);
                            tagTone = mix(0.55f, 0.85f + 0.15f * tagGlow, litIn);
                        }
                    } else if (echo.start > 0 || echo.duration > 0) {
                        if (ms >= echo.start) {
                            float litIn = smooth((float) (ms - echo.start) / 90.0f);
                            tagTone = mix(0.55f, 0.85f + 0.15f * glow, litIn);
                        }
                    } else {
                        tagTone = 0.88f;
                    }
                    glyphs(tag.text, rx, ry, rubySize,
                           white(alpha * smooth(t / ECHO_IN) * std::max(extras, live) * tagTone * 0.88f),
                           UiFont::MOTION_NOTE, rubySize);
                    rx += tagWidths[i];
                }
            }
        }

        void drawBars(const Shot& shot, const Lens& lens, double ms, float alpha) {
            static const int source[BAR_COUNT] = {4, 2, 0, 1, 3};
            static const float reach[BAR_COUNT] = {0.5f, 0.78f, 1.0f, 0.78f, 0.5f};
            float span = std::max(1.0f, (float) shot.duration);
            float progress = std::clamp((float) (ms - shot.start) / span, 0.0f, 1.0f);
            float unit = shot.size * lens.zoom;
            float wide = unit * BAR_WIDE;
            float step = wide + unit * BAR_GAP;
            float y = lens.y(0.0f) - kick * unit * BAR_HOP;
            for (int j = 0; j < BAR_COUNT; j++) {
                float lit = std::clamp(progress * (float) BAR_COUNT - (float) j, 0.0f, 1.0f);
                float idle = 0.5f + 0.5f * std::sin(clock * 2.4f - (float) j * 0.9f);
                float value = std::clamp(bars[source[j]] * BAR_SOUND + kick * BAR_KICK + idle * BAR_IDLE, 0.0f, 1.0f);
                float tall = wide + (unit * BAR_TALL * reach[j] - wide) * value;
                float at = lens.x(0.0f) + ((float) j - (float) (BAR_COUNT - 1) * 0.5f) * step;
                UiRender::roundRect(at - wide * 0.5f, y - tall * 0.5f, wide, tall, wide * 0.5f,
                                    white(alpha * (BAR_DIM + (1.0f - BAR_DIM) * lit) * veiled(at, y, at, y)));
            }
        }

        void drawShot(const Shot& shot, const Lens& lens, double ms, float alpha, float extras = 1.0f) {
            if (alpha <= 0.003f || shot.line < 0) {
                return;
            }
            if (shot.interlude) {
                drawBars(shot, lens, ms, alpha);
                return;
            }
            float crowd = 0.0f;
            for (const Word& word : shot.words) {
                crowd = std::max(crowd, punchOf(word, ms));
            }
            for (const Word& word : shot.words) {
                drawWord(shot, word, lens, ms, alpha, crowd);
            }
            float crowdDim = 1.0f - PUNCH_DIM * crowd;
            for (const Note& note : shot.notes) {
                float settled = smooth((float) (ms - (note.start - REVEAL_LEAD)) / NOTE_IN) * crowdDim;
                if (settled <= 0.003f) {
                    continue;
                }
                glyphs(note.text, lens.x(note.x), lens.y(note.base), note.size * lens.zoom,
                       white(alpha * note.tone * settled * extras), note.family);
            }
            for (const Echo& echo : shot.echoes) {
                drawEcho(echo, lens, ms, alpha * (1.0f - PUNCH_DIM * crowd), extras);
            }
        }

        struct Spot {
            float x = 0.0f;
            float y = 0.0f;
            float w = 0.0f;
            float h = 0.0f;
            float scale = 1.0f;
        };

        Spot spotFor(const Shot& shot, const Shot& other, bool upper, float w, float h) {
            Spot spot;
            if (reflowPending && shot.layoutBase > 0.0f) {
                // Both voices use the full viewport to choose the base size, before fitting their own columns.
                spot.scale = baseSize(w, shot.shared) / shot.layoutBase;
            }
            spot.x = (float) shot.voice * w * (shot.shared ? VOICE_FAR : VOICE_NEAR);
            spot.w = shot.shared && shot.voice != 0 ? w * SHARED_WIDTH : w;
            spot.h = h;
            if (other.line >= 0 && !other.interlude && other.voice == shot.voice) {
                spot.y = upper ? -h * STACK_UP : h * STACK_DOWN;
                spot.h = h * STACK_TALL;
            }
            return spot;
        }

        void steer(Shot& shot, const Spot& spot, double ms, float dt) {
            Aim aim = aimFor(shot, ms, spot.w, spot.h, spot.scale);
            shot.cx = follow(shot.cx, aim.x, 6.0f + 2.0f * aim.urgency, dt);
            shot.cy = follow(shot.cy, aim.y, 6.0f + 2.0f * aim.urgency, dt);
            shot.zoom = follow(shot.zoom, aim.zoom, 7.0f, dt);
            shot.px = follow(shot.px, spot.x, 7.0f, dt);
            shot.py = follow(shot.py, spot.y, 7.0f, dt);
            shot.age += dt;
        }

        void begin(Shot& shot, double ms, float w, float h) {
            Aim aim = aimFor(shot, ms, w, h);
            shot.cx = aim.x;
            shot.cy = aim.y;
            shot.zoom = aim.zoom * shot.entry;
            shot.grade = aim.zoom * GRADE_ROOM;
            shot.age = 0.0f;
            shot.gone = 0.0f;
            shot.placed = true;
        }

        struct Box {
            float left = 0.0f;
            float top = 0.0f;
            float right = 0.0f;
            float bottom = 0.0f;
        };

        Box boxOf(const Shot& shot) {
            float pad = shot.size * CLEAR_PAD;
            Box box;
            box.left = shot.px + (-shot.width * 0.5f - pad - shot.cx) * shot.zoom;
            box.right = shot.px + (shot.width * 0.5f + pad - shot.cx) * shot.zoom;
            box.top = shot.py + (-shot.height * 0.5f - pad - shot.cy) * shot.zoom;
            box.bottom = shot.py + (std::max(shot.height * 0.5f, shot.bottom) + pad - shot.cy) * shot.zoom;
            return box;
        }

        float turnFor() {
            if (current.interlude || sungSpan <= 0) {
                return 0.0f;
            }
            double from = (double) current.start / 1000.0;
            double to = std::min(from + (double) current.duration / 1000.0, LyricsFeed::pitchReach());
            if ((to - from) * 1000.0 < std::min((double) current.duration, PITCH_LEAST)) {
                return 0.0f;
            }
            float before = 0.0f;
            float after = 0.0f;
            if (!LyricsFeed::pitch((double) sungStart / 1000.0, (double) (sungStart + sungSpan) / 1000.0, before) ||
                !LyricsFeed::pitch(from, to, after)) {
                return 0.0f;
            }
            float change = after - before;
            return change >= PITCH_STEP ? -1.0f : change <= -PITCH_STEP ? 1.0f : 0.0f;
        }

        Vec stepFor(const Shot& old, float w, float h) {
            Box from = boxOf(old);
            Box to = boxOf(current);
            float gap = std::max(old.size, current.size) * CLEAR_GAP;
            float way = old.way;
            float turn = turnFor();
            bool sideways = turn == 0.0f && old.leave == Leave::Pan &&
                    (from.right - from.left + to.right - to.left) * 0.5f + gap <= w * PAN_ROOM;
            Vec step;
            if (sideways) {
                if (lastStep.x * way < 0.0f) {
                    way = -way;
                }
                float before = std::max(0.0f, way > 0.0f ? from.right : -from.left);
                float after = std::max(0.0f, way > 0.0f ? -to.left : to.right);
                step.x = way * std::clamp(before + after + gap, w * STEP_MIN, w * STEP_MAX);
            } else {
                if (turn != 0.0f) {
                    heading = turn;
                }
                way = heading;
                float rows = old.py + (old.height * 0.5f + old.size * CLEAR_PAD - old.cy) * old.zoom;
                float before = std::max(0.0f, way > 0.0f ? rows : -from.top);
                float after = std::max(0.0f, way > 0.0f ? -to.top : to.bottom);
                step.y = way * std::clamp(before + after + gap, h * STEP_MIN, h * STEP_MAX);
            }
            return step;
        }

        void rebase(const Shot& seat, const Vec& step) {
            float zoom = std::max(0.05f, current.zoom);
            for (Shot& past : trail) {
                past.at = {current.cx + (seat.px - current.px - step.x + (past.at.x - seat.cx) * seat.zoom) / zoom,
                           current.cy + (seat.py - current.py - step.y + (past.at.y - seat.cy) * seat.zoom) / zoom};
                past.span *= seat.zoom / zoom;
            }
        }

        Lens lensFor(const Shot& shot, const Lens& stage) {
            Lens lens = stage;
            lens.ox += shot.px - rig.x;
            lens.oy += shot.py - rig.y;
            lens.cx = shot.cx;
            lens.cy = shot.cy;
            lens.zoom = shot.zoom;
            return lens;
        }

        Lens lensPast(const Shot& past, const Lens& stage) {
            Lens lens = stage;
            lens.ox += current.px - rig.x + (past.at.x - current.cx) * current.zoom;
            lens.oy += current.py - rig.y + (past.at.y - current.cy) * current.zoom;
            lens.zoom = past.span * current.zoom;
            return lens;
        }

        void present(Shot& shot, const Lens& lens, double ms, float alpha, float extras = 1.0f,
                     float high = GRADE_HIGH) {
            if (shot.grade <= 0.0f || lens.zoom > shot.grade * high || lens.zoom < shot.grade * GRADE_LOW) {
                shot.grade = lens.zoom * GRADE_ROOM;
            }
            baking = shot.grade / std::max(0.01f, lens.zoom);
            drawShot(shot, lens, ms, alpha, extras);
            baking = 1.0f;
        }
    }

    namespace {
        struct Scene {
            Shot current;
            Shot partner;
            Shot outgoing;
            unsigned builtRevision = ~0u;
            std::int64_t builtSong = 0;
            float builtWidth = -1.0f;
            float builtHeight = -1.0f;
            bool reflowPending = false;
            bool builtTranslation = true;
            bool builtRomanization = true;
            bool builtRuby = true;
            bool builtSwapOrder = false;
            bool builtFixFuck = true;
            unsigned builtFonts = 0;
            float clock = 0.0f;
            Vec rig;
            Vec rigFrom;
            float travel = 1.0f;
            float travelTime = 1.0f;
            std::vector<Shot> trail;
            Vec lastStep;
            float heading = 1.0f;
            bool retrace = false;
            int sungStart = 0;
            int sungSpan = 0;
            float bars[AudioPulse::BANDS] = {};
            float kick = 0.0f;
            uint32_t beatSeen = 0;
        };

        Scene parked;
    }

    void swapScene() {
        std::swap(current, parked.current);
        std::swap(partner, parked.partner);
        std::swap(outgoing, parked.outgoing);
        std::swap(builtRevision, parked.builtRevision);
        std::swap(builtSong, parked.builtSong);
        std::swap(builtWidth, parked.builtWidth);
        std::swap(builtHeight, parked.builtHeight);
        std::swap(reflowPending, parked.reflowPending);
        std::swap(builtTranslation, parked.builtTranslation);
        std::swap(builtRomanization, parked.builtRomanization);
        std::swap(builtRuby, parked.builtRuby);
        std::swap(builtSwapOrder, parked.builtSwapOrder);
        std::swap(builtFixFuck, parked.builtFixFuck);
        std::swap(builtFonts, parked.builtFonts);
        std::swap(clock, parked.clock);
        std::swap(rig, parked.rig);
        std::swap(rigFrom, parked.rigFrom);
        std::swap(travel, parked.travel);
        std::swap(travelTime, parked.travelTime);
        std::swap(trail, parked.trail);
        std::swap(lastStep, parked.lastStep);
        std::swap(heading, parked.heading);
        std::swap(retrace, parked.retrace);
        std::swap(sungStart, parked.sungStart);
        std::swap(sungSpan, parked.sungSpan);
        std::swap(bars, parked.bars);
        std::swap(kick, parked.kick);
        std::swap(beatSeen, parked.beatSeen);
    }

    void reset() {
        current = Shot();
        partner = Shot();
        outgoing = Shot();
        trail.clear();
        lastStep = Vec();
        heading = 1.0f;
        retrace = false;
        sungSpan = 0;
        rig = Vec();
        rigFrom = Vec();
        travel = 1.0f;
        builtRevision = ~0u;
        builtSong = 0;
        reflowPending = false;
    }

    void draw(float x, float y, float w, float h, float alpha) {
        float dt = std::clamp(LyricsFeed::delta(), 0.0f, 0.05f);
        clock += dt;
        AudioPulse::Frame pulse = LyricsFeed::pulse();
        if (pulse.beats != beatSeen) {
            beatSeen = pulse.beats;
            kick = std::max(kick, pulse.strength);
        }
        kick = follow(kick, 0.0f, KICK_FALL, dt);
        for (int i = 0; i < AudioPulse::BANDS; i++) {
            bars[i] = follow(bars[i], pulse.bands[i], pulse.bands[i] > bars[i] ? BAR_RISE : BAR_FALL, dt);
        }
        if (w < 80.0f || h < 80.0f || LyricsFeed::lines().empty()) {
            return;
        }
        double ms = LyricsFeed::position() * 1000.0;
        unsigned revision = LyricsFeed::revision();
        std::int64_t song = LyricsFeed::song();
        bool translation = translationOn();
        bool romanization = romanizationOn();
        bool ruby = rubyOn();
        bool swapOrder = swapOrderOn();
        bool fixFuck = Config::data().value("fixFuck", true);
        int target = targetAt(ms);
        unsigned fonts = UiFont::lyricGeneration(UiFont::LYRIC_MOTION);
        bool resized = std::fabs(w - builtWidth) > 0.5f || std::fabs(h - builtHeight) > 0.5f;
        bool styleChanged = translation != builtTranslation || romanization != builtRomanization ||
                ruby != builtRuby || swapOrder != builtSwapOrder || fixFuck != builtFixFuck || fonts != builtFonts;
        bool sameSong = song == builtSong;
        bool revised = revision != builtRevision;
        if (sameSong && !styleChanged && !LyricsFeed::offline()) {
            // steer() already fits the shot to the live viewport. Keep the words
            // and camera in motion until the final line breaks are known.
            if (MainWindow::resizing()) {
                reflowPending = reflowPending || resized;
                resized = false;
            } else if (reflowPending) {
                // A line ending on this frame may still move into the other voice.
                if (!revised && current.line >= 0) {
                    refit(current, build(current.line, w, translation, romanization, ruby, swapOrder, fixFuck));
                }
                if (!revised && partner.line >= 0) {
                    refit(partner, build(partner.line, w, translation, romanization, ruby, swapOrder, fixFuck));
                }
                builtWidth = w;
                builtHeight = h;
                reflowPending = false;
                resized = false;
            }
        }
        bool stale = !sameSong || revised || resized || styleChanged;
        bool swapped = revised && sameSong && !resized && !styleChanged && builtRevision != ~0u && current.placed &&
                current.line >= 0;
        Shot none;
        if (swapped) {
            stale = false;
            builtRevision = revision;
            builtWidth = w;
            builtHeight = h;
            Shot rebuilt = build(target, w, translation, romanization, ruby, swapOrder, fixFuck);
            if (rebuilt.line >= 0 && rebuilt.interlude == current.interlude &&
                std::abs(rebuilt.start - current.start) <= SAME_LINE_MS) {
                refit(current, std::move(rebuilt));
                swapped = false;
            }
            if (partner.line >= 0) {
                int index = swapped ? -1 : partnerAt(target);
                if (index >= 0) {
                    refit(partner, build(index, w, translation, romanization, ruby, swapOrder, fixFuck));
                } else {
                    outgoing = std::move(partner);
                    outgoing.gone = 0.0f;
                    partner = Shot();
                }
            }
        }
        if (stale) {
            reflowPending = false;
            Shot rebuilt = build(target, w, translation, romanization, ruby, swapOrder, fixFuck);
            Spot spot = spotFor(rebuilt, none, false, w, h);
            if (sameSong && !revised && current.placed && current.line == target) {
                rebuilt.cx = current.cx;
                rebuilt.cy = current.cy;
                rebuilt.zoom = current.zoom;
                rebuilt.age = current.age;
                rebuilt.px = current.px;
                rebuilt.py = current.py;
                rebuilt.placed = true;
            } else {
                begin(rebuilt, ms, spot.w, spot.h);
                rebuilt.px = spot.x;
                rebuilt.py = spot.y;
            }
            current = std::move(rebuilt);
            partner = Shot();
            outgoing = Shot();
            trail.clear();
            lastStep = Vec();
            heading = 1.0f;
            retrace = false;
            sungSpan = 0;
            rig = Vec();
            rigFrom = Vec();
            travel = 1.0f;
            builtRevision = revision;
            builtSong = song;
            builtWidth = w;
            builtHeight = h;
            builtTranslation = translation;
            builtRomanization = romanization;
            builtRuby = ruby;
            builtSwapOrder = swapOrder;
            builtFixFuck = fixFuck;
            builtFonts = fonts;
        } else if (target != current.line || swapped) {
            Shot next = build(target, w, translation, romanization, ruby, swapOrder, fixFuck);
            if (current.line >= 0 && !current.interlude) {
                sungStart = current.start;
                sungSpan = current.duration;
            }
            bool unsung = current.voice != next.voice;
            for (const Word& word : current.words) {
                unsung = unsung || word.start >= next.start;
            }
            bool singing = unsung && !swapped && current.line >= 0 && !current.interlude && current.line < target &&
                    std::max(ms, (double) next.start - OVERLAP_LEAD) + OVERLAP_MS <
                            (double) current.start + (double) current.duration;
            Shot seat;
            seat.cx = current.cx;
            seat.cy = current.cy;
            seat.zoom = current.zoom;
            seat.px = current.px;
            seat.py = current.py;
            bool seated = current.line >= 0 && current.placed;
            Shot prior;
            if (singing && next.line >= 0 && !next.interlude) {
                if (partner.line >= 0) {
                    outgoing = std::move(partner);
                    outgoing.gone = 0.0f;
                }
                partner = std::move(current);
            } else {
                prior = std::move(current);
                if (partner.line >= 0 && partner.line > target) {
                    partner = Shot();
                }
            }
            current = std::move(next);
            float rush = std::clamp((float) current.duration / RUSH_LINE, RUSH_MIN, 1.0f);
            if (prior.line >= 0) {
                current.entry = 1.0f;
            }
            Spot spot = spotFor(current, partner, false, w, h);
            begin(current, ms, spot.w, spot.h);
            current.px = spot.x;
            current.py = spot.y;
            Vec step;
            if (prior.line >= 0 && partner.line < 0) {
                step = stepFor(prior, w, h);
                retrace = step.y * lastStep.y < 0.0f;
                if (outgoing.line >= 0) {
                    outgoing.px -= step.x;
                    outgoing.py -= step.y;
                }
                for (Shot& past : trail) {
                    past.shadeFrom = past.shade;
                    past.shadeTo = 0.0f;
                }
                prior.at = Vec();
                prior.span = 1.0f;
                prior.shade = 1.0f;
                prior.shadeFrom = 1.0f;
                prior.shadeTo = prior.interlude || current.interlude ? 0.0f : TRAIL_TONE;
                trail.push_back(std::move(prior));
                if (trail.size() > TRAIL_MAX) {
                    trail.erase(trail.begin());
                }
                rigFrom = {rig.x - step.x, rig.y - step.y};
                rig = rigFrom;
                travel = 0.0f;
                travelTime = TRAVEL_TIME * rush;
                lastStep = step;
            } else if (prior.line >= 0) {
                outgoing = std::move(prior);
                outgoing.gone = 0.0f;
            }
            outgoing.rush = rush;
            if (seated) {
                rebase(seat, step);
            } else {
                trail.clear();
            }
        }
        if (partner.line >= 0 &&
            (ms > (double) partner.start + (double) partner.duration + 150.0 || ms < partner.start)) {
            outgoing = std::move(partner);
            outgoing.gone = 0.0f;
            partner = Shot();
        }
        if (current.line >= 0) {
            const Shot& beside = partner.line < 0 && outgoing.line >= 0 ? outgoing : partner;
            steer(current, spotFor(current, beside, false, w, h), ms, dt);
        }
        if (partner.line >= 0) {
            steer(partner, spotFor(partner, current, true, w, h), ms, dt);
        }
        if (travel < 1.0f) {
            travel = std::min(1.0f, travel + dt / std::max(0.05f, travelTime));
        }
        float along = 1.0f - std::pow(1.0f - travel, TRAVEL_CURVE);
        float glide = along * along * along * (along * (along * 6.0f - 15.0f) + 10.0f);
        rig = {rigFrom.x * (1.0f - glide), rigFrom.y * (1.0f - glide)};
        bool crowded = partner.line >= 0 || outgoing.line >= 0;
        for (size_t i = 0; i < trail.size(); i++) {
            Shot& past = trail[i];
            if (crowded || (retrace && i + 1 < trail.size())) {
                past.shadeFrom = std::max(0.0f, past.shadeFrom - dt / FADE_TIME);
                past.shadeTo = std::min(past.shadeTo, past.shadeFrom) * (past.shadeFrom > 0.0f ? 1.0f : 0.0f);
            }
            past.shade = mix(past.shadeFrom, past.shadeTo, glide);
        }
        if (travel >= 1.0f) {
            std::erase_if(trail, [](const Shot& past) { return past.shadeTo <= 0.0f; });
        }
        if (outgoing.line >= 0) {
            outgoing.gone += dt / (FADE_TIME * outgoing.rush);
            if (outgoing.gone >= 1.0f) {
                outgoing = Shot();
            }
        }
        float saved = UiRender::alphaMul;
        UiRender::alphaMul = saved * alpha;
        UiFont::setShift(0.0f);
        UiRender::scissor(x - EDGE_REACH, y, w + EDGE_REACH * 2.0f, h);
        Lens stage;
        stage.ox = x + w * 0.5f;
        stage.oy = y + h * STAGE_Y;
        veil.left = x;
        veil.top = y;
        veil.right = x + w;
        veil.bottom = y + h;
        veil.band = std::max(12.0f, std::min(w, h) * EDGE_BAND);
        shroud(1.0f);
        for (Shot& past : trail) {
            present(past, lensPast(past, stage), ms, past.shade,
                    std::clamp((past.shade - TRAIL_TONE) / (1.0f - TRAIL_TONE), 0.0f, 1.0f), GRADE_FAR);
        }
        shroud(1.0f - glide);
        if (outgoing.line >= 0) {
            present(outgoing, lensFor(outgoing, stage), ms, 1.0f - smooth(outgoing.gone));
        }
        for (Shot* shot : {&partner, &current}) {
            if (shot->line < 0) {
                continue;
            }
            present(*shot, lensFor(*shot, stage), ms, smooth(shot->age / (ENTER_TIME * shot->tempo)));
        }
        shroud(0.0f);
        UiRender::unscissor();
        UiRender::alphaMul = saved;
    }
}
