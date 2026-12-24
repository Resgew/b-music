#include "ui/imgui/screens/player/MiniLyrics.h"

#include "app/music/Lyrics.h"
#include "app/player/Player.h"
#include "app/system/Config.h"
#include "app/system/Json.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiState.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace MiniLyrics {

    namespace {
        constexpr double DRIFT_MS = 150.0;
        constexpr double CATCH_UP = 6.0;
        constexpr double WAKE_MS = 150.0;

        int enabledState = -1;
        double clockMs = 0.0;
        int clockFrame = -1;
        std::int64_t clockSong = 0;

        std::string flattenLines(const std::string& text) {
            std::string out;
            out.reserve(text.size());
            size_t start = 0;
            while (start <= text.size()) {
                size_t end = text.find_first_of("\r\n", start);
                size_t stop = end == std::string::npos ? text.size() : end;
                size_t first = start;
                while (first < stop && (text[first] == ' ' || text[first] == '\t')) {
                    first++;
                }
                size_t last = stop;
                while (last > first && (text[last - 1] == ' ' || text[last - 1] == '\t')) {
                    last--;
                }
                if (last > first) {
                    if (!out.empty()) {
                        out += " / ";
                    }
                    out.append(text, first, last - first);
                }
                if (end == std::string::npos) {
                    break;
                }
                start = end + 1;
            }
            return out;
        }
    }

    bool enabled() {
        if (enabledState < 0) {
            enabledState = Json::boolean(Config::data(), "miniPlayerLyrics", true) ? 1 : 0;
        }
        return enabledState == 1;
    }

    void setEnabled(bool on) {
        enabledState = on ? 1 : 0;
        Config::data()["miniPlayerLyrics"] = on;
        Config::save();
    }

    double now() {
        int frame = ImGui::GetFrameCount();
        if (frame == clockFrame) {
            return clockMs;
        }
        const MusicSearch::Song* song = Player::current();
        std::int64_t id = song != nullptr ? song->id : 0;
        double actual = Player::position() * 1000.0;
        bool steady = frame == clockFrame + 1 && id == clockSong && Player::state() == Player::State::Playing &&
                !Player::waiting();
        if (steady) {
            double dt = ImGui::GetIO().DeltaTime;
            clockMs += dt * 1000.0 * Player::speed();
            double error = actual - clockMs;
            clockMs = std::fabs(error) > DRIFT_MS ? actual : clockMs + error * (1.0 - std::exp(-CATCH_UP * dt));
        } else {
            clockMs = actual;
        }
        clockFrame = frame;
        clockSong = id;
        return clockMs;
    }

    bool find(const MusicSearch::Song* song, double nowMs, Cue& out) {
        if (!enabled() || song == nullptr || Lyrics::state() != Lyrics::State::Ready || Lyrics::song() != song->id ||
            !Lyrics::synced()) {
            return false;
        }
        const std::vector<Lyrics::Line>& lines = Lyrics::lines();
        int active = -1;
        for (int i = 0; i < (int) lines.size(); i++) {
            if (lines[(size_t) i].credit) {
                continue;
            }
            double until = lines[(size_t) i].start - nowMs;
            if (until > 0.0) {
                if (until < WAKE_MS && Player::state() == Player::State::Playing) {
                    UiState::keepLive();
                }
                break;
            }
            active = i;
        }
        if (active < 0 || lines[(size_t) active].interlude || lines[(size_t) active].text.empty()) {
            return false;
        }
        const Lyrics::Line& line = lines[(size_t) active];
        int span = line.duration;
        if (span <= 0) {
            for (size_t i = (size_t) active + 1; i < lines.size(); i++) {
                if (!lines[i].credit) {
                    span = lines[i].start - line.start;
                    break;
                }
            }
        }
        out.song = Lyrics::song();
        out.revision = Lyrics::revision();
        out.index = active;
        out.start = line.start;
        out.span = span;
        out.text = line.text;
        bool transOn = Json::boolean(Config::data(), "lyricTranslation", true);
        bool romanOn = Json::boolean(Config::data(), "lyricRomanization", false);
        bool swapOrder = Json::boolean(Config::data(), "lyricSwapTranslationRoman", false);
        auto pickSub = [&](bool firstRoman) {
            if (firstRoman) {
                if (romanOn && !line.roman.empty()) {
                    out.translation = flattenLines(line.roman);
                } else if (transOn && !line.translation.empty()) {
                    out.translation = flattenLines(line.translation);
                } else {
                    out.translation.clear();
                }
            } else {
                if (transOn && !line.translation.empty()) {
                    out.translation = flattenLines(line.translation);
                } else if (romanOn && !line.roman.empty()) {
                    out.translation = flattenLines(line.roman);
                } else {
                    out.translation.clear();
                }
            }
        };
        pickSub(!swapOrder);
        return true;
    }

    float scroll(const Cue& cue, const std::string& text, float fontSize, float room, double nowMs, bool& moving,
                 bool& overflowLeft, bool& overflowRight) {
        overflowLeft = false;
        overflowRight = false;
        float textW = UiFont::width(text, UiFont::MEDIUM, fontSize);
        if (textW <= room || room <= 1.0f) {
            return 0.0f;
        }
        float overflow = textW - room;
        double span = cue.span > 0 ? (double) cue.span : std::max(2500.0, (double) overflow / 40.0 * 1000.0);
        float p = std::clamp((float) ((nowMs - cue.start) / std::max(span, 1000.0)), 0.0f, 1.0f);
        if (Player::state() == Player::State::Playing && p > 0.12f && p < 0.88f) {
            moving = true;
        }
        float shift = overflow * std::clamp((p - 0.15f) / 0.70f, 0.0f, 1.0f);
        overflowLeft = shift > 1.0f;
        overflowRight = overflow - shift > 1.0f;
        return shift;
    }
}
