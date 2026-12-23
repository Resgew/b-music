#include "ui/imgui/screens/theme/ThemeFonts.h"

#include "app/system/Config.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/screens/theme/ThemeStore.h"
#include "ui/imgui/theme/ThemePaintSpec.h"

#include <algorithm>
#include <map>
#include <memory>
#include <string>

namespace ThemeFonts {

    namespace {
        ThemePaintSpec::FontSpec last[ThemePaintSpec::FONT_ROLES];
        Choice lastUser;
        Choice chosenUser;
        bool userRestored = false;
        bool userSuspended = false;
        float lastScale = -1.0f;
        bool synced = false;

        std::string text(const nlohmann::json& node, const char* key) {
            auto found = node.find(key);
            return found != node.end() && found->is_string() ? found->get<std::string>() : std::string();
        }

        int number(const nlohmann::json& node, const char* key) {
            auto found = node.find(key);
            return found != node.end() && found->is_number_integer() ? found->get<int>() : 0;
        }

        void restoreUser() {
            if (userRestored) {
                return;
            }
            userRestored = true;
            const nlohmann::json& data = Config::data();
            auto found = data.find("uiFont");
            if (found == data.end() || !found->is_object()) {
                return;
            }
            chosenUser.name = text(*found, "name");
            chosenUser.style = text(*found, "style");
            chosenUser.file = text(*found, "file");
            chosenUser.face = number(*found, "face");
            chosenUser.weight = number(*found, "weight");
            chosenUser.boldFile = text(*found, "boldFile");
            chosenUser.boldFace = number(*found, "boldFace");
            chosenUser.boldWeight = number(*found, "boldWeight");
            if (chosenUser.file.empty()) {
                chosenUser = Choice();
            }
        }

        UiFont::FontChoice makeUserChoice(const std::string& file, int face, int weight) {
            UiFont::FontChoice choice;
            choice.spec = file;
            choice.face = face;
            choice.weight = weight;
            choice.key = "user:" + file + "#" + std::to_string(face) + "@" + std::to_string(weight);
            return choice;
        }
    }

    float userScale() {
        const nlohmann::json& doc = Config::data();
        auto it = doc.find("themeFontScale");
        float scale = it != doc.end() && it->is_number() ? it->get<float>() : 1.0f;
        return std::clamp(scale, 0.9f, 1.15f);
    }

    void setUserScale(float scale) {
        Config::data()["themeFontScale"] = std::clamp(scale, 0.9f, 1.15f);
        Config::save();
    }

    Choice userFont() {
        restoreUser();
        return chosenUser;
    }

    void setUserFont(const Choice& choice) {
        restoreUser();
        chosenUser = choice.file.empty() ? Choice() : choice;
        nlohmann::json& data = Config::data();
        if (chosenUser.file.empty()) {
            data.erase("uiFont");
        } else {
            data["uiFont"] = {{"name", chosenUser.name},         {"style", chosenUser.style},
                              {"file", chosenUser.file},         {"face", chosenUser.face},
                              {"weight", chosenUser.weight},     {"boldFile", chosenUser.boldFile},
                              {"boldFace", chosenUser.boldFace}, {"boldWeight", chosenUser.boldWeight}};
        }
        Config::save();
    }

    void suspendUserFont(bool on) {
        userSuspended = on;
    }

    std::string userFontLabel() {
        Choice choice = userFont();
        if (choice.file.empty()) {
            return "默认";
        }
        return choice.style.empty() ? choice.name : choice.name + " " + choice.style;
    }

    void sync() {
        restoreUser();
        const ThemePaintSpec::Spec& spec = ThemePaintSpec::current();
        float scale = userScale();
        const Choice user = userSuspended ? Choice() : chosenUser;
        if (!synced || scale != lastScale || user != lastUser ||
            !std::equal(std::begin(last), std::end(last), std::begin(spec.fonts))) {
            synced = true;
            lastScale = scale;
            lastUser = user;
            std::copy(std::begin(spec.fonts), std::end(spec.fonts), std::begin(last));
            UiFont::FontSet set;
            set.scale = scale;
            std::map<std::string, std::shared_ptr<const std::string>> files;
            for (int role = 0; role < ThemePaintSpec::FONT_ROLES; role++) {
                const ThemePaintSpec::FontSpec& font = spec.fonts[role];
                UiFont::FontChoice& choice = set.roles[role];
                if (!font.source.empty()) {
                    auto cached = files.find(font.source);
                    if (cached == files.end()) {
                        std::string owner;
                        std::string path;
                        std::shared_ptr<const std::string> data;
                        if (ThemePaintSpec::splitSource(font.source, owner, path)) {
                            if (std::optional<std::string> bytes = ThemeStore::read(owner, path)) {
                                data = std::make_shared<const std::string>(std::move(*bytes));
                            }
                        }
                        cached = files.emplace(font.source, data).first;
                    }
                    choice.data = cached->second;
                    choice.face = font.face;
                    choice.weight = font.weight;
                    choice.key = "theme:" + font.source + "#" + std::to_string(font.face) + "@" +
                            std::to_string(font.weight);
                    if (choice.data || font.system.empty()) {
                        continue;
                    }
                    choice = UiFont::FontChoice();
                }
                for (const std::string& name : font.system) {
                    std::string found = UiFont::systemFontSpec(name);
                    if (!found.empty()) {
                        choice.spec = found;
                        choice.weight = font.weight;
                        choice.key = "system:" + found + "@" + std::to_string(font.weight);
                        break;
                    }
                }
            }
            if (!user.file.empty()) {
                set.roles[0] = makeUserChoice(user.file, user.face, user.weight);
                const std::string& boldFile = user.boldFile.empty() ? user.file : user.boldFile;
                int boldFace = user.boldFile.empty() ? user.face : user.boldFace;
                int boldWeight = user.boldFile.empty() ? user.weight : user.boldWeight;
                UiFont::FontChoice bold = makeUserChoice(boldFile, boldFace, boldWeight);
                set.roles[1] = bold;
                set.roles[2] = bold;
            }
            UiFont::request(set);
        }
        UiFont::applyPending();
    }
}
