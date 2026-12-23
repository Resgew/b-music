#include "app/music/TtmlLyrics.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstdint>
#include <map>
#include <string>
#include <utility>

namespace TtmlLyrics {

    namespace {
        constexpr int DEPTH_LIMIT = 64;

        struct Node {
            std::string name;
            std::vector<std::pair<std::string, std::string>> attrs;
            std::vector<Node> children;
            std::string text;

            bool element() const {
                return !name.empty();
            }

            std::string attr(std::string_view key) const {
                for (const auto& [qualified, value] : attrs) {
                    std::string_view local = qualified;
                    size_t colon = local.find(':');
                    if (colon != std::string_view::npos) {
                        local = local.substr(colon + 1);
                    }
                    if (local == key) {
                        return value;
                    }
                }
                return std::string();
            }
        };

        void append(std::string& out, std::uint32_t code) {
            if (code < 0x80) {
                out += (char) code;
            } else if (code < 0x800) {
                out += (char) (0xC0 | (code >> 6));
                out += (char) (0x80 | (code & 0x3F));
            } else if (code < 0x10000) {
                out += (char) (0xE0 | (code >> 12));
                out += (char) (0x80 | ((code >> 6) & 0x3F));
                out += (char) (0x80 | (code & 0x3F));
            } else {
                out += (char) (0xF0 | (code >> 18));
                out += (char) (0x80 | ((code >> 12) & 0x3F));
                out += (char) (0x80 | ((code >> 6) & 0x3F));
                out += (char) (0x80 | (code & 0x3F));
            }
        }

        std::string decode(std::string_view raw) {
            std::string out;
            out.reserve(raw.size());
            size_t i = 0;
            while (i < raw.size()) {
                if (raw[i] != '&') {
                    out += raw[i++];
                    continue;
                }
                size_t end = raw.find(';', i);
                if (end == std::string_view::npos || end - i > 12) {
                    out += raw[i++];
                    continue;
                }
                std::string_view entity = raw.substr(i + 1, end - i - 1);
                if (entity == "amp") {
                    out += '&';
                } else if (entity == "lt") {
                    out += '<';
                } else if (entity == "gt") {
                    out += '>';
                } else if (entity == "quot") {
                    out += '"';
                } else if (entity == "apos") {
                    out += '\'';
                } else if (!entity.empty() && entity[0] == '#') {
                    bool hex = entity.size() > 1 && (entity[1] == 'x' || entity[1] == 'X');
                    std::string digits(entity.substr(hex ? 2 : 1));
                    char* stop = nullptr;
                    unsigned long code = std::strtoul(digits.c_str(), &stop, hex ? 16 : 10);
                    if (stop != nullptr && *stop == '\0' && !digits.empty() && code > 0 && code < 0x110000) {
                        append(out, (std::uint32_t) code);
                    }
                } else {
                    out.append(raw.substr(i, end - i + 1));
                }
                i = end + 1;
            }
            return out;
        }

        class Reader {
        public:
            explicit Reader(std::string_view source) : text(source) {}

            Node document() {
                Node root;
                root.name = "#document";
                children(root, 0);
                return root;
            }

        private:
            std::string_view text;
            size_t at = 0;

            bool starts(std::string_view prefix) const {
                return text.substr(at, prefix.size()) == prefix;
            }

            void skipPast(std::string_view marker) {
                size_t found = text.find(marker, at);
                at = found == std::string_view::npos ? text.size() : found + marker.size();
            }

            void spaces() {
                while (at < text.size() && std::isspace((unsigned char) text[at]) != 0) {
                    at++;
                }
            }

            std::string name() {
                size_t start = at;
                while (at < text.size() && std::isspace((unsigned char) text[at]) == 0 && text[at] != '>' &&
                       text[at] != '/' && text[at] != '=') {
                    at++;
                }
                return std::string(text.substr(start, at - start));
            }

            void children(Node& parent, int depth) {
                while (at < text.size()) {
                    if (text[at] != '<') {
                        size_t end = text.find('<', at);
                        if (end == std::string_view::npos) {
                            end = text.size();
                        }
                        Node node;
                        node.text = decode(text.substr(at, end - at));
                        parent.children.push_back(std::move(node));
                        at = end;
                        continue;
                    }
                    if (starts("<!--")) {
                        skipPast("-->");
                    } else if (starts("<![CDATA[")) {
                        at += 9;
                        size_t end = text.find("]]>", at);
                        if (end == std::string_view::npos) {
                            end = text.size();
                        }
                        Node node;
                        node.text = std::string(text.substr(at, end - at));
                        parent.children.push_back(std::move(node));
                        at = std::min(text.size(), end + 3);
                    } else if (starts("<?") || starts("<!")) {
                        skipPast(">");
                    } else if (starts("</")) {
                        skipPast(">");
                        return;
                    } else {
                        element(parent, depth);
                    }
                }
            }

            void element(Node& parent, int depth) {
                at++;
                Node node;
                node.name = name();
                while (at < text.size()) {
                    spaces();
                    if (at >= text.size()) {
                        break;
                    }
                    if (text[at] == '/') {
                        skipPast(">");
                        parent.children.push_back(std::move(node));
                        return;
                    }
                    if (text[at] == '>') {
                        at++;
                        if (depth < DEPTH_LIMIT) {
                            children(node, depth + 1);
                        }
                        parent.children.push_back(std::move(node));
                        return;
                    }
                    std::string key = name();
                    spaces();
                    std::string value;
                    if (at < text.size() && text[at] == '=') {
                        at++;
                        spaces();
                        if (at < text.size() && (text[at] == '"' || text[at] == '\'')) {
                            char quote = text[at++];
                            size_t end = text.find(quote, at);
                            if (end == std::string_view::npos) {
                                end = text.size();
                            }
                            value = decode(text.substr(at, end - at));
                            at = std::min(text.size(), end + 1);
                        }
                    }
                    if (key.empty()) {
                        at++;
                        continue;
                    }
                    node.attrs.emplace_back(std::move(key), std::move(value));
                }
                parent.children.push_back(std::move(node));
            }
        };

        std::string localName(const std::string& name) {
            size_t colon = name.find(':');
            return colon == std::string::npos ? name : name.substr(colon + 1);
        }

        void textOf(const Node& node, std::string& out) {
            if (!node.element()) {
                out += node.text;
                return;
            }
            if (localName(node.name) == "br") {
                out += '\n';
                return;
            }
            for (const Node& child : node.children) {
                textOf(child, out);
            }
        }

        std::string textOf(const Node& node) {
            std::string out;
            textOf(node, out);
            return out;
        }

        std::string trim(const std::string& text) {
            size_t start = 0;
            size_t end = text.size();
            while (start < end && std::isspace((unsigned char) text[start]) != 0) {
                start++;
            }
            while (end > start && std::isspace((unsigned char) text[end - 1]) != 0) {
                end--;
            }
            return text.substr(start, end - start);
        }

        void appendLine(std::string& out, const std::string& raw) {
            size_t start = 0;
            while (start <= raw.size()) {
                size_t end = raw.find_first_of("\r\n", start);
                size_t stop = end == std::string::npos ? raw.size() : end;
                std::string part = trim(raw.substr(start, stop - start));
                if (!part.empty()) {
                    if (!out.empty()) {
                        out += '\n';
                    }
                    out += part;
                }
                if (end == std::string::npos) {
                    break;
                }
                start = end + 1;
            }
        }

        int timeOf(const std::string& raw) {
            std::string value = trim(raw);
            if (value.empty()) {
                return -1;
            }
            double scale = 1000.0;
            if (value.size() > 2 && value.compare(value.size() - 2, 2, "ms") == 0) {
                scale = 1.0;
                value.resize(value.size() - 2);
            } else if (value.back() == 's') {
                value.pop_back();
            }
            double total = 0.0;
            size_t start = 0;
            while (true) {
                size_t colon = value.find(':', start);
                std::string part = value.substr(start, colon == std::string::npos ? std::string::npos : colon - start);
                char* stop = nullptr;
                double number = std::strtod(part.c_str(), &stop);
                if (part.empty() || stop == nullptr || *stop != '\0') {
                    return -1;
                }
                if (colon == std::string::npos) {
                    total = total * 60.0 + number;
                    break;
                }
                total = total * 60.0 + number;
                start = colon + 1;
            }
            return (int) (total * scale + 0.5);
        }

        void findAll(const Node& node, std::string_view name, std::vector<const Node*>& out) {
            for (const Node& child : node.children) {
                if (!child.element()) {
                    continue;
                }
                if (localName(child.name) == name) {
                    out.push_back(&child);
                }
                findAll(child, name, out);
            }
        }

        struct SplitText {
            std::string main;
            std::string background;
        };

        void splitText(const Node& node, std::string& mainOut, std::string& bgOut) {
            if (!node.element()) {
                mainOut += node.text;
                return;
            }
            for (const Node& child : node.children) {
                if (child.element() && localName(child.name) == "br") {
                    mainOut += '\n';
                } else if (child.element() && localName(child.name) == "span" && child.attr("role") == "x-bg") {
                    textOf(child, bgOut);
                } else {
                    splitText(child, mainOut, bgOut);
                }
            }
        }

        std::map<std::string, SplitText> headTexts(const Node& root, std::string_view group) {
            std::map<std::string, SplitText> out;
            std::vector<const Node*> groups;
            findAll(root, group, groups);
            for (const Node* entry : groups) {
                std::vector<const Node*> texts;
                findAll(*entry, "text", texts);
                for (const Node* text : texts) {
                    std::string key = text->attr("for");
                    if (key.empty()) {
                        continue;
                    }
                    SplitText split;
                    splitText(*text, split.main, split.background);
                    split.main = trim(split.main);
                    split.background = trim(split.background);
                    if (split.main.empty() && split.background.empty()) {
                        continue;
                    }
                    SplitText& target = out[key];
                    appendLine(target.main, split.main);
                    appendLine(target.background, split.background);
                }
            }
            return out;
        }

        std::string metaValue(const Node& root, std::string_view wanted) {
            std::vector<const Node*> metas;
            findAll(root, "meta", metas);
            std::vector<std::string> values;
            for (const Node* node : metas) {
                if (node->attr("key") != wanted) {
                    continue;
                }
                std::string value = trim(node->attr("value"));
                if (!value.empty() && std::find(values.begin(), values.end(), value) == values.end()) {
                    values.push_back(std::move(value));
                }
            }
            std::string out;
            for (size_t i = 0; i < values.size(); i++) {
                if (i > 0) {
                    out += " / ";
                }
                out += values[i];
            }
            return out;
        }

        struct Words {
            std::vector<b_music_base_ncm::DynamicLyricWord> list;
            std::string loose;

            void add(const Node& span) {
                int begin = timeOf(span.attr("begin"));
                int end = timeOf(span.attr("end"));
                std::string word = textOf(span);
                if (begin < 0 || end < begin) {
                    spill(word);
                    return;
                }
                b_music_base_ncm::DynamicLyricWord item;
                item.time = begin;
                item.duration = end - begin;
                item.word = word;
                list.push_back(std::move(item));
            }

            void spill(const std::string& raw) {
                std::string text = raw;
                bool blank =
                        std::all_of(text.begin(), text.end(), [](unsigned char c) { return std::isspace(c) != 0; });
                if (blank) {
                    if (text.empty() || text.find('\n') != std::string::npos) {
                        return;
                    }
                    text = " ";
                }
                if (!list.empty()) {
                    list.back().word += text;
                } else {
                    loose += text;
                }
            }

            std::string joined() const {
                std::string out = loose;
                for (const auto& word : list) {
                    out += word.word;
                }
                return trim(out);
            }
        };
    }

    Document parse(std::string_view xml) {
        Document doc;
        std::vector<b_music_base_ncm::LyricLine> lines;
        Reader reader(xml);
        Node root = reader.document();
        std::map<std::string, SplitText> translations = headTexts(root, "translation");
        std::map<std::string, SplitText> romans = headTexts(root, "transliteration");
        std::vector<const Node*> bodies;
        findAll(root, "body", bodies);
        if (bodies.empty()) {
            return doc;
        }
        std::vector<const Node*> paragraphs;
        findAll(*bodies.front(), "p", paragraphs);
        for (const Node* p : paragraphs) {
            Words main;
            Words background;
            std::string backgroundTranslation;
            std::string translation;
            std::string roman;
            for (const Node& child : p->children) {
                if (!child.element()) {
                    main.spill(child.text);
                    continue;
                }
                if (localName(child.name) != "span") {
                    continue;
                }
                std::string role = child.attr("role");
                if (role == "x-translation") {
                    std::string partMain;
                    std::string partBg;
                    splitText(child, partMain, partBg);
                    appendLine(translation, partMain);
                    appendLine(backgroundTranslation, partBg);
                } else if (role == "x-roman") {
                    appendLine(roman, textOf(child));
                } else if (role == "x-bg") {
                    for (const Node& inner : child.children) {
                        if (!inner.element()) {
                            background.spill(inner.text);
                            continue;
                        }
                        if (localName(inner.name) != "span") {
                            continue;
                        }
                        std::string innerRole = inner.attr("role");
                        if (innerRole.empty()) {
                            background.add(inner);
                        } else if (innerRole == "x-translation") {
                            appendLine(backgroundTranslation, textOf(inner));
                        }
                    }
                } else {
                    main.add(child);
                }
            }
            b_music_base_ncm::LyricLine line;
            line.original_lyric = main.joined();
            line.background_lyric = background.joined();
            if (line.original_lyric.empty() && line.background_lyric.empty()) {
                continue;
            }
            int begin = timeOf(p->attr("begin"));
            int end = timeOf(p->attr("end"));
            if (begin < 0 && !main.list.empty()) {
                begin = main.list.front().time;
            }
            if (end < 0 && !main.list.empty()) {
                end = main.list.back().time + main.list.back().duration;
            }
            line.time = std::max(0, begin);
            line.duration = std::max(0, end - line.time);
            for (auto& word : main.list) {
                if (!word.word.empty()) {
                    line.dynamic_lyric.push_back(std::move(word));
                }
            }
            bool promotedBackground = line.original_lyric.empty();
            if (promotedBackground) {
                line.original_lyric = line.background_lyric;
                line.background_lyric.clear();
                for (auto& word : background.list) {
                    line.dynamic_lyric.push_back(std::move(word));
                }
                if (trim(translation).empty()) {
                    translation = backgroundTranslation;
                }
            } else {
                line.background_dynamic_lyric = background.list;
                line.background_translated_lyric = trim(backgroundTranslation);
            }
            std::string key = p->attr("key");
            auto foundTranslation = translations.find(key);
            line.translated_lyric = trim(translation);
            if (line.translated_lyric.empty() && foundTranslation != translations.end()) {
                line.translated_lyric = !foundTranslation->second.main.empty()
                        ? foundTranslation->second.main
                        : (promotedBackground ? foundTranslation->second.background : std::string());
            }
            if (!promotedBackground && !line.background_lyric.empty() && line.background_translated_lyric.empty() &&
                foundTranslation != translations.end()) {
                line.background_translated_lyric = foundTranslation->second.background;
            }
            auto foundRoman = romans.find(key);
            line.roman_lyric = trim(roman);
            if (line.roman_lyric.empty() && foundRoman != romans.end()) {
                line.roman_lyric = foundRoman->second.main;
            }
            std::string agent = p->attr("agent");
            line.duet = !agent.empty() && agent != "v1";
            lines.push_back(std::move(line));
        }
        std::stable_sort(lines.begin(), lines.end(), [](const auto& a, const auto& b) { return a.time < b.time; });
        doc.lines = std::move(lines);
        doc.contributor = metaValue(root, "ttmlAuthorGithubLogin");
        if (doc.contributor.empty()) {
            doc.contributor = metaValue(root, "ttmlAuthorGithub");
        }
        return doc;
    }
}
