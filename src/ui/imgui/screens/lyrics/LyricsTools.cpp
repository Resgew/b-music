#include "ui/imgui/screens/lyrics/LyricsTools.h"

#include "app/system/Config.h"
#include "app/system/Json.h"
#include "ui/imgui/screens/lyrics/DesktopLyrics.h"
#include "ui/imgui/screens/lyrics/LyricsExport.h"
#include "ui/imgui/screens/shell/SvgIcon.h"

#include <algorithm>
#include <string>

namespace LyricsTools {

    namespace {
        constexpr const char* KEY = "lyricsTools";
        constexpr const char* DRAG_DISABLED_KEY = "lyricsToolsDisableDrag";
        constexpr const char* IDS[COUNT] = {"export", "motion", "desktopLyrics", "quality", "equalizer",
                                            "volume", "ruby",   "romanization",  "translation"};
        constexpr const char* PLACES[] = {"rail", "fold", "hidden"};

        std::vector<Entry> list;
        bool loaded = false;
        int dragDisabledState = -1;

        std::vector<Entry> defaults() {
            std::vector<Entry> out;
            for (int i = 0; i < COUNT; i++) {
                out.push_back({(Tool) i, Place::Rail});
            }
            return out;
        }

        int toolOf(const std::string& id) {
            for (int i = 0; i < COUNT; i++) {
                if (id == IDS[i]) {
                    return i;
                }
            }
            return -1;
        }

        auto locate(Tool tool) {
            return std::find_if(list.begin(), list.end(), [tool](const Entry& entry) { return entry.tool == tool; });
        }

        void load() {
            loaded = true;
            list.clear();
            const nlohmann::json& doc = Config::data();
            auto stored = doc.is_object() ? doc.find(KEY) : doc.end();
            if (stored != doc.end() && stored->is_array()) {
                for (const nlohmann::json& item : *stored) {
                    int tool = toolOf(Json::text(item, "tool"));
                    if (tool < 0 || locate((Tool) tool) != list.end()) {
                        continue;
                    }
                    Place place = Place::Rail;
                    std::string value = Json::text(item, "place");
                    for (int i = 0; i < (int) std::size(PLACES); i++) {
                        if (value == PLACES[i]) {
                            place = (Place) i;
                        }
                    }
                    list.push_back({(Tool) tool, place});
                }
            }
            for (int i = 0; i < COUNT; i++) {
                if (locate((Tool) i) != list.end()) {
                    continue;
                }
                auto at = list.begin();
                for (int before = i - 1; before >= 0; before--) {
                    auto previous = locate((Tool) before);
                    if (previous != list.end()) {
                        at = previous + 1;
                        break;
                    }
                }
                list.insert(at, {(Tool) i, Place::Rail});
            }
        }

        void save() {
            if (list == defaults()) {
                Config::data().erase(KEY);
            } else {
                nlohmann::json out = nlohmann::json::array();
                for (const Entry& entry : list) {
                    out.push_back({{"tool", IDS[(int) entry.tool]}, {"place", PLACES[(int) entry.place]}});
                }
                Config::data()[KEY] = std::move(out);
            }
            Config::save();
        }
    }

    const std::vector<Entry>& entries() {
        if (!loaded) {
            load();
        }
        return list;
    }

    void place(Tool tool, Place value) {
        entries();
        auto it = locate(tool);
        if (it == list.end() || it->place == value) {
            return;
        }
        it->place = value;
        save();
    }

    void move(Tool tool, Tool target) {
        entries();
        auto from = locate(tool);
        auto to = locate(target);
        if (from == list.end() || to == list.end() || from == to) {
            return;
        }
        auto toIndex = to - list.begin();
        Entry moved = *from;
        list.erase(from);
        list.insert(list.begin() + toIndex, moved);
        save();
    }

    void reorder(Tool tool, Place value, Tool anchor, bool after) {
        entries();
        auto from = locate(tool);
        if (from == list.end()) {
            return;
        }
        if (tool == anchor) {
            if (from->place != value) {
                from->place = value;
                save();
            }
            return;
        }
        Entry moved = *from;
        moved.place = value;
        list.erase(from);
        auto to = locate(anchor);
        if (to == list.end()) {
            list.push_back(moved);
        } else {
            list.insert(after ? to + 1 : to, moved);
        }
        save();
    }

    void restore() {
        list = defaults();
        loaded = true;
        save();
    }

    bool dragDisabled() {
        if (dragDisabledState < 0) {
            dragDisabledState = Json::boolean(Config::data(), DRAG_DISABLED_KEY, false) ? 1 : 0;
        }
        return dragDisabledState == 1;
    }

    void setDragDisabled(bool value) {
        dragDisabledState = value ? 1 : 0;
        if (value) {
            Config::data()[DRAG_DISABLED_KEY] = true;
        } else {
            Config::data().erase(DRAG_DISABLED_KEY);
        }
        Config::save();
    }

    bool supported(Tool tool) {
        if (tool == Tool::DesktopLyrics) {
            return DesktopLyrics::supported();
        }
        if (tool == Tool::Export) {
            return LyricsExport::supported();
        }
        return true;
    }

    const char* name(Tool tool) {
        switch (tool) {
            case Tool::Export: return "导出歌词视频";
            case Tool::Motion: return "动态歌词";
            case Tool::DesktopLyrics: return "桌面歌词";
            case Tool::Quality: return "音质";
            case Tool::Equalizer: return "音效和均衡器";
            case Tool::Volume: return "音量";
            case Tool::Ruby: return "显示振假名";
            case Tool::Romanization: return "显示罗马音";
            case Tool::Translation: return "显示翻译";
        }
        return "";
    }

    int shape(Tool tool) {
        switch (tool) {
            case Tool::Export: return (int) SvgIcon::Shape::Video;
            case Tool::Motion: return (int) SvgIcon::Shape::Clapperboard;
            case Tool::DesktopLyrics: return (int) SvgIcon::Shape::Captions;
            case Tool::Quality: return (int) SvgIcon::Shape::Quality;
            case Tool::Equalizer: return (int) SvgIcon::Shape::Equalizer;
            case Tool::Volume: return (int) SvgIcon::Shape::VolumeHigh;
            case Tool::Ruby: return (int) SvgIcon::Shape::Ruby;
            case Tool::Romanization: return (int) SvgIcon::Shape::Romanization;
            case Tool::Translation: return (int) SvgIcon::Shape::Languages;
        }
        return (int) SvgIcon::Shape::VolumeHigh;
    }
}
