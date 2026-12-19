#include "ui/imgui/screens/settings/SettingsSpec.h"
#include "ui/imgui/screens/settings/SettingsScreenInternal.h"

#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"

#include <utility>
#include <vector>

namespace SettingsScreen::spec {

    Row Row::toggle(std::string id, std::string label, std::function<bool()> read, std::function<void(bool)> write,
                    std::string keywords, std::function<bool()> visible) {
        Row row;
        row.id = std::move(id);
        row.label = std::move(label);
        row.keywords = std::move(keywords);
        row.kind = RowKind::Toggle;
        row.visible = std::move(visible);
        std::string controlId = row.id;
        std::string text = row.label;
        row.draw = [controlId, text, read = std::move(read), write = std::move(write)](float y, bool blocked) {
            ::Page::label(text, y);
            detail::toggle(controlId, read, write, y, blocked);
        };
        return row;
    }

    Row Row::select(std::string id, std::string label, std::function<std::shared_ptr<Choice>()> choice,
                    std::string keywords, float width, std::function<bool()> visible) {
        Row row;
        row.id = std::move(id);
        row.label = std::move(label);
        row.keywords = std::move(keywords);
        row.kind = RowKind::Select;
        row.visible = std::move(visible);
        std::string controlId = row.id;
        std::string text = row.label;
        row.draw = [controlId, text, choice = std::move(choice), width](float y, bool blocked) {
            ::Page::label(text, y);
            detail::select(controlId, choice(), y, blocked, width);
        };
        return row;
    }

    Row Row::font(std::string id, std::string label, int slot, std::string keywords, std::function<bool()> visible) {
        Row row;
        row.id = std::move(id);
        row.label = std::move(label);
        row.keywords = std::move(keywords);
        row.kind = RowKind::Font;
        row.visible = std::move(visible);
        std::string controlId = row.id;
        std::string text = row.label;
        row.draw = [controlId, text, slot](float y, bool blocked) {
            ::Page::label(text, y);
            detail::fontRow(controlId, slot, y, blocked);
        };
        return row;
    }

    Row Row::action(std::string id, std::string label, std::string buttonText, int glyph,
                    std::function<void()> onPress, std::string keywords, std::function<bool()> visible) {
        Row row;
        row.id = std::move(id);
        row.label = std::move(label);
        row.keywords = std::move(keywords);
        row.kind = RowKind::Action;
        row.visible = std::move(visible);
        std::string controlId = row.id;
        std::string text = row.label;
        row.draw = [controlId, text, buttonText = std::move(buttonText), glyph, onPress = std::move(onPress)](
                           float y, bool blocked) {
            ::Page::label(text, y);
            if (detail::action(controlId, buttonText, glyph, y, blocked) && onPress) {
                onPress();
            }
        };
        return row;
    }

    Row Row::custom(std::string id, std::string label, std::string keywords,
                    std::function<void(float y, bool blocked)> draw, RowKind kind, std::function<bool()> visible) {
        Row row;
        row.id = std::move(id);
        row.label = std::move(label);
        row.keywords = std::move(keywords);
        row.kind = kind;
        row.visible = std::move(visible);
        row.draw = std::move(draw);
        return row;
    }

    bool pageVisible(const Page& page) {
        return !page.visible || page.visible();
    }

    std::vector<Row> visibleRows(const Group& group) {
        if (!group.rows) {
            return {};
        }
        std::vector<Row> all = group.rows();
        std::vector<Row> out;
        out.reserve(all.size());
        for (Row& row : all) {
            if (!row.visible || row.visible()) {
                out.push_back(std::move(row));
            }
        }
        return out;
    }

    int rowCount(const Group& group) {
        if (group.custom) {
            return group.customCount ? group.customCount() : 0;
        }
        return (int) visibleRows(group).size();
    }

    std::vector<SearchRow> searchRows(const std::vector<Page>& pages) {
        std::vector<SearchRow> out;
        for (const Page& page : pages) {
            if (!pageVisible(page)) {
                continue;
            }
            out.push_back({&page, page.title, page.keywords, false});
            if (!page.groups) {
                continue;
            }
            for (const Group& group : page.groups()) {
                std::vector<Row> rows;
                if (group.custom) {
                    if (group.searchMeta) {
                        for (Row& row : group.searchMeta()) {
                            if (!row.visible || row.visible()) {
                                rows.push_back(std::move(row));
                            }
                        }
                    }
                } else {
                    rows = visibleRows(group);
                }
                for (const Row& row : rows) {
                    std::string keywords = row.keywords;
                    if (!group.caption.empty()) {
                        if (!keywords.empty()) {
                            keywords += " ";
                        }
                        keywords += group.caption;
                    }
                    out.push_back({&page, row.label, std::move(keywords), true});
                }
            }
        }
        return out;
    }

    void renderGroup(const Group& group, float y, bool blocked) {
        if (group.custom) {
            group.custom(y, blocked);
            return;
        }
        for (const Row& row : visibleRows(group)) {
            if (row.draw) {
                row.draw(y, blocked);
            }
            y += ::Page::ROW_H;
        }
    }

    void renderPage(const Page& page, bool covered) {
        if (page.custom) {
            page.custom(covered);
            return;
        }
        if (!page.groups) {
            return;
        }

        struct PreparedGroup {
            Group group;
            std::vector<Row> rows;
            int count = 0;
        };

        std::vector<PreparedGroup> active;
        std::vector<std::pair<std::string, float>> offsets;
        float height = 0.0f;
        for (Group& group : page.groups()) {
            PreparedGroup prepared;
            prepared.group = std::move(group);
            if (prepared.group.custom) {
                prepared.count = prepared.group.customCount ? prepared.group.customCount() : 0;
            } else {
                prepared.rows = visibleRows(prepared.group);
                prepared.count = (int) prepared.rows.size();
            }
            if (prepared.count <= 0) {
                continue;
            }
            if (!active.empty()) {
                height += ::Page::GAP;
            }
            offsets.emplace_back(prepared.group.id, height);
            height += (!prepared.group.caption.empty() ? ::Page::CAPTION_H : 0.0f) +
                    (float) prepared.count * ::Page::ROW_H;
            active.push_back(std::move(prepared));
        }

        if (page.beforeRender) {
            page.beforeRender(offsets);
        }
        if (active.empty()) {
            return;
        }

        ::Page::Scroll body(page.pageId, ::Page::top(),
                            MainWindow::contentBottom() - MainWindow::contentInset() - 14.0f, height);
        bool outside = body.begin();
        bool blocked = outside || covered;
        float y = body.top - body.offset;
        for (const PreparedGroup& item : active) {
            if (!item.group.caption.empty()) {
                ::Page::caption(item.group.caption, y);
                y += ::Page::CAPTION_H;
            }
            ::Page::card(y, item.count);
            if (item.group.custom) {
                item.group.custom(y, blocked);
            } else {
                float rowY = y;
                for (const Row& row : item.rows) {
                    if (row.draw) {
                        row.draw(rowY, blocked);
                    }
                    rowY += ::Page::ROW_H;
                }
            }
            y += (float) item.count * ::Page::ROW_H + ::Page::GAP;
        }
        body.end();
    }
}
