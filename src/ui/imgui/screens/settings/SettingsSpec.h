#pragma once

#include "ui/imgui/value/Values.h"

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace SettingsScreen::spec {

    enum class RowKind { Toggle, Select, Color, Text, Font, Action, Custom };

    struct Row {
        using SelectDraw = std::function<void(float y, bool blocked, float width)>;

        std::string id;
        std::string label;
        std::string keywords;
        RowKind kind = RowKind::Custom;
        bool searchable = true;
        std::function<bool()> visible;
        std::function<void(float y, bool blocked)> draw;
        SelectDraw drawSelect;

        static Row toggle(std::string id, std::string label, std::function<bool()> read,
                          std::function<void(bool)> write, std::string keywords = {},
                          std::function<bool()> visible = {}, std::function<bool()> enabled = {});
        static Row select(std::string id, std::string label, std::function<std::shared_ptr<Choice>()> choice,
                          std::string keywords = {}, float width = 180.0f, std::function<bool()> visible = {});
        static Row customSelect(std::string id, std::string label, std::string keywords, SelectDraw draw,
                                float width = 180.0f, std::function<bool()> enabled = {});
        static Row font(std::string id, std::string label, int slot, std::string keywords = {},
                        std::function<bool()> visible = {});
        static Row action(std::string id, std::string label, std::string buttonText, int glyph,
                          std::function<void()> onPress, std::string keywords = {},
                          std::function<bool()> visible = {});
        static Row link(std::string id, std::string label, std::function<void()> onPress,
                        std::function<bool()> visible = {});
        static Row custom(std::string id, std::string label, std::string keywords,
                          std::function<void(float y, bool blocked)> draw, RowKind kind = RowKind::Custom,
                          std::function<bool()> visible = {});
    };

    struct Group {
        std::string id;
        std::string caption;
        std::function<std::vector<Row>()> rows;
        std::function<void(float y, bool blocked)> custom;
        std::function<int()> customCount;
        std::function<std::vector<Row>()> searchMeta;
    };

    struct Page {
        int section = 0;
        std::string pageId;
        std::string title;
        int glyph = 0;
        std::string group;
        std::function<bool()> visible;
        std::string keywords;
        std::function<std::vector<Group>()> groups;
        std::function<void(bool covered)> custom;
        std::function<void(const std::vector<std::pair<std::string, float>>& offsets)> beforeRender;
    };

    struct SearchRow {
        const Page* page = nullptr;
        std::string label;
        std::string keywords;
        bool row = true;
    };

    struct PreparedGroup {
        Group group;
        std::vector<Row> rows;
        int count = 0;
    };

    struct PreparedGroups {
        std::vector<PreparedGroup> items;
        std::vector<std::pair<std::string, float>> offsets;
        float height = 0.0f;
    };

    bool pageVisible(const Page& page);
    std::vector<Row> visibleRows(const Group& group);
    PreparedGroups prepareGroups(std::vector<Group> groups);
    void renderRows(const std::vector<Row>& rows, float y, bool blocked);
    void renderGroups(const PreparedGroups& prepared, float y, bool blocked);
    std::vector<SearchRow> searchRows(const std::vector<Page>& pages);
    void renderPage(const Page& page, bool covered);
}
