#pragma once

#include <algorithm>
#include <string>
#include <vector>

namespace LyricsText {

    inline size_t charLength(unsigned char lead) {
        if (lead < 0x80) {
            return 1;
        }
        if ((lead & 0xE0) == 0xC0) {
            return 2;
        }
        if ((lead & 0xF0) == 0xE0) {
            return 3;
        }
        return (lead & 0xF8) == 0xF0 ? 4 : 1;
    }

    inline char32_t decodeAt(const std::string& text, size_t at, size_t length) {
        unsigned char lead = (unsigned char) text[at];
        if (length == 1) {
            return lead;
        }
        char32_t value = length == 2 ? (lead & 0x1F) : length == 3 ? (lead & 0x0F) : (lead & 0x07);
        for (size_t i = 1; i < length && at + i < text.size(); i++) {
            value = (value << 6) | ((unsigned char) text[at + i] & 0x3F);
        }
        return value;
    }

    inline bool wide(char32_t c) {
        return (c >= 0x2E80 && c <= 0x9FFF) || (c >= 0xAC00 && c <= 0xD7AF) || (c >= 0xF900 && c <= 0xFAFF) ||
                (c >= 0xFF00 && c <= 0xFFEF) || (c >= 0x20000 && c <= 0x2FA1F);
    }

    inline std::vector<std::string> characters(const std::string& text) {
        std::vector<std::string> out;
        for (size_t at = 0; at < text.size();) {
            size_t length = std::min(charLength((unsigned char) text[at]), text.size() - at);
            out.push_back(text.substr(at, length));
            at += length;
        }
        return out;
    }

    inline std::string trimmedRight(const std::string& text) {
        size_t end = text.size();
        while (end > 0 && text[end - 1] == ' ') {
            end--;
        }
        return text.substr(0, end);
    }

    inline void unwrap(std::string& head, std::string& rear) {
        std::string tail = trimmedRight(rear);
        size_t open = head.rfind("(", 0) == 0 ? 1 : head.rfind("\xEF\xBC\x88", 0) == 0 ? 3 : 0;
        size_t close = tail.empty()                                                         ? 0
                : tail.back() == ')'                                                        ? 1
                : tail.size() >= 3 && tail.compare(tail.size() - 3, 3, "\xEF\xBC\x89") == 0 ? 3
                                                                                            : 0;
        if (open == 0 || close == 0) {
            return;
        }
        rear = tail.substr(0, tail.size() - close);
        head.erase(0, open);
    }

    inline bool startsWide(const std::string& text) {
        if (text.empty()) {
            return false;
        }
        size_t length = std::min(charLength((unsigned char) text[0]), text.size());
        return wide(decodeAt(text, 0, length));
    }

    inline std::vector<std::string> pieces(const std::string& text) {
        std::vector<std::string> out;
        std::string piece;
        auto flush = [&]() {
            if (!piece.empty()) {
                out.push_back(piece);
                piece.clear();
            }
        };
        for (size_t at = 0; at < text.size();) {
            size_t length = std::min(charLength((unsigned char) text[at]), text.size() - at);
            char32_t c = decodeAt(text, at, length);
            std::string part = text.substr(at, length);
            if (c == ' ') {
                piece += part;
                flush();
            } else if (wide(c)) {
                flush();
                piece = part;
                flush();
            } else {
                piece += part;
            }
            at += length;
        }
        flush();
        return out;
    }

    inline std::string maskObscene(const std::string& text) {
        std::vector<std::string> chars = characters(text);
        size_t contentCount = 0;
        for (const std::string& ch : chars) {
            if (ch != " ") {
                contentCount++;
            }
        }
        if (contentCount == 0) {
            return text;
        }
        std::string out;
        out.reserve(text.size());
        bool keptFirst = false;
        for (const std::string& ch : chars) {
            if (ch == " ") {
                out += ch;
            } else if (contentCount > 1 && !keptFirst) {
                out += ch;
                keptFirst = true;
            } else {
                out.push_back('*');
            }
        }
        return out;
    }
}
