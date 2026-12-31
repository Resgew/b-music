#include "ui/imgui/screens/settings/SettingsSpec.h"
#include "ui/imgui/screens/settings/SettingsScreenInternal.h"

#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace SettingsScreen::spec {

    namespace {
        int order(RowKind kind) {
            switch (kind) {
                case RowKind::Select: return 0;
                case RowKind::Toggle: return 2;
                case RowKind::Action: return 3;
                default: return 1;
            }
        }
    }

    Row Row::toggle(std::string id, std::string label, std::function<bool()> read, std::function<void(bool)> write,
                    std::string keywords, std::function<bool()> visible, std::function<bool()> enabled) {
        Row row;
        row.id = std::move(id);
        row.label = std::move(label);
        row.keywords = std::move(keywords);
        row.kind = RowKind::Toggle;
        row.visible = std::move(visible);
        std::string controlId = row.id;
        std::string text = row.label;
        row.draw = [controlId, text, read = std::move(read), write = std::move(write),
                    enabled = std::move(enabled)](float y, bool blocked) {
            bool off = enabled && !enabled();
            float alpha = UiRender::alphaMul;
            if (off) {
                UiRender::alphaMul *= 0.45f;
            }
            ::Page::label(text, y);
            detail::toggle(controlId, read, write, y, blocked || off);
            UiRender::alphaMul = alpha;
        };
        return row;
    }

    Row Row::select(std::string id, std::string label, std::function<std::shared_ptr<Choice>()> choice,
                    std::string keywords, float width, std::function<bool()> visible) {
        Row row = customSelect(
                id, std::move(label), std::move(keywords),
                [id, choice = std::move(choice)](float y, bool blocked, float w) {
                    detail::select(id, choice(), y, blocked, w);
                },
                width);
        row.visible = std::move(visible);
        return row;
    }

    Row Row::customSelect(std::string id, std::string label, std::string keywords, SelectDraw draw, float width,
                          std::function<bool()> enabled) {
        Row row;
        row.id = std::move(id);
        row.label = label;
        row.keywords = std::move(keywords);
        row.kind = RowKind::Select;
        row.drawSelect = [label = std::move(label), draw = std::move(draw), width,
                          enabled = std::move(enabled)](float y, bool blocked, float room) {
            float fieldW = std::min(width, room);
            float labelW = std::max(0.0f, ::Page::controlRight() - fieldW - detail::LABEL_GAP - ::Page::labelX());
            bool off = enabled && !enabled();
            float alpha = UiRender::alphaMul;
            if (off) {
                UiRender::alphaMul *= 0.45f;
            }
            ::Page::label(label, y, labelW, blocked);
            if (fieldW >= 26.0f) {
                draw(y, blocked || off, fieldW);
            }
            UiRender::alphaMul = alpha;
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
            detail::fontRow(controlId, text, slot, y, blocked);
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

    Row Row::link(std::string id, std::string label, std::function<void()> onPress, std::function<bool()> visible) {
        Row row = action(std::move(id), std::move(label), "前往", Icon::CHEVRON_RIGHT, std::move(onPress), {},
                         std::move(visible));
        row.searchable = false;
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
        std::stable_sort(out.begin(), out.end(),
                         [](const Row& a, const Row& b) { return order(a.kind) < order(b.kind); });
        return out;
    }

    void renderRows(const std::vector<Row>& rows, float y, bool blocked) {
        constexpr float MIN_SELECT_W = 80.0f;
        float available = std::max(0.0f, ::Page::controlRight() - ::Page::labelX());
        float room = available;
        for (const Row& row : rows) {
            if (row.drawSelect) {
                room = std::min(room, ::Page::controlRight() - detail::afterLabel(row.label));
            }
        }
        room = std::max(room, std::min(MIN_SELECT_W, available));
        for (const Row& row : rows) {
            if (row.drawSelect) {
                row.drawSelect(y, blocked, room);
            } else if (row.draw) {
                row.draw(y, blocked);
            }
            y += ::Page::ROW_H;
        }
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
                    if (!row.searchable) {
                        continue;
                    }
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

    PreparedGroups prepareGroups(std::vector<Group> groups) {
        PreparedGroups prepared;
        for (Group& group : groups) {
            PreparedGroup item;
            item.group = std::move(group);
            if (item.group.custom) {
                item.count = item.group.customCount ? item.group.customCount() : 0;
            } else {
                item.rows = visibleRows(item.group);
                item.count = (int) item.rows.size();
            }
            if (item.count <= 0) {
                continue;
            }
            if (!prepared.items.empty()) {
                prepared.height += ::Page::GAP;
            }
            prepared.offsets.emplace_back(item.group.id, prepared.height);
            prepared.height += (!item.group.caption.empty() ? ::Page::CAPTION_H : 0.0f) +
                    (float) item.count * ::Page::ROW_H;
            prepared.items.push_back(std::move(item));
        }
        return prepared;
    }

    void renderGroups(const PreparedGroups& prepared, float y, bool blocked) {
        for (const PreparedGroup& item : prepared.items) {
            if (!item.group.caption.empty()) {
                ::Page::caption(item.group.caption, y);
                y += ::Page::CAPTION_H;
            }
            ::Page::card(y, item.count);
            if (item.group.custom) {
                item.group.custom(y, blocked);
            } else {
                renderRows(item.rows, y, blocked);
            }
            y += (float) item.count * ::Page::ROW_H + ::Page::GAP;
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

        PreparedGroups prepared = prepareGroups(page.groups());
        if (page.beforeRender) {
            page.beforeRender(prepared.offsets);
        }
        if (prepared.items.empty()) {
            return;
        }

        ::Page::Scroll body(page.pageId, ::Page::top(),
                            MainWindow::contentBottom() - MainWindow::contentInset() - 14.0f, prepared.height);
        bool outside = body.begin();
        bool blocked = outside || covered;
        renderGroups(prepared, body.top - body.offset, blocked);
        body.end();
    }
}
