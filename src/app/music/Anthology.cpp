#include "app/music/Anthology.h"
#include "app/music/AnthologyData.h"
#include "app/music/ChineseText.h"
#include "app/music/Lyrics.h"
#include "app/system/Config.h"
#include "app/system/Files.h"
#include "app/system/Json.h"
#include "app/system/TaskThreads.h"
#include "app/system/Text.h"

#include <nlohmann/json.hpp>
#include <zlib.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <memory>
#include <random>
#include <string_view>
#include <system_error>
#include <vector>

namespace Anthology {

    namespace {
        constexpr auto SOURCE_KEY = "anthologySource";
        constexpr auto PATH_KEY = "anthologyCustomPath";
        constexpr auto REFRESH_KEY = "anthologyRefresh";
        constexpr size_t MAX_FILES = 500;
        constexpr uintmax_t MAX_FILE_BYTES = 1024 * 1024;
        constexpr size_t MAX_BUILTIN_BYTES = 32 * 1024 * 1024;
        constexpr size_t BUILTIN_GROUP_COUNT = 9;

        struct BuiltinJob {
            std::atomic<bool> done{false};
            std::vector<Entry> entries;
            std::array<std::vector<size_t>, BUILTIN_GROUP_COUNT> groups;
        };

        struct CustomJob {
            std::atomic<bool> done{false};
            std::atomic<bool> cancelled{false};
            std::string path;
            std::vector<Entry> entries;
        };

        bool configInitialized = false;
        Source cachedSource = Source::Builtin;
        RefreshMode cachedRefresh = RefreshMode::OnSong;
        std::string cachedPath;

        std::vector<Entry> builtinEntries;
        std::array<std::vector<size_t>, BUILTIN_GROUP_COUNT> builtinGroups;
        std::vector<Entry> customEntries;
        std::shared_ptr<BuiltinJob> builtinJob;
        std::shared_ptr<CustomJob> customJob;
        bool builtinLoaded = false;
        bool builtinLoadStarted = false;
        bool customLoaded = false;
        bool customLoadStarted = false;
        std::string loadedCustomPath;
        unsigned rev = 1;
        std::mt19937 rng{std::random_device{}()};

        struct LoaderThreads {
            TaskThreads workers;
            ~LoaderThreads() {
                if (customJob) {
                    customJob->cancelled.store(true, std::memory_order_relaxed);
                }
                workers.joinAll();
            }
        };
        LoaderThreads loaderThreads;

        void ensureConfigLoaded() {
            if (configInitialized) {
                return;
            }
            configInitialized = true;
            std::string value = Json::text(Config::data(), SOURCE_KEY, "builtin");
            if (value == "custom") {
                cachedSource = Source::Custom;
            } else if (value == "mixed") {
                cachedSource = Source::Mixed;
            } else {
                cachedSource = Source::Builtin;
            }
            cachedRefresh = Json::text(Config::data(), REFRESH_KEY, "song") == "minute"
                    ? RefreshMode::EveryMinute
                    : RefreshMode::OnSong;
            cachedPath = Json::text(Config::data(), PATH_KEY);
        }

        std::string_view trimView(std::string_view text) {
            size_t start = 0;
            while (start < text.size() && std::isspace(static_cast<unsigned char>(text[start]))) {
                ++start;
            }
            size_t end = text.size();
            while (end > start && std::isspace(static_cast<unsigned char>(text[end - 1]))) {
                --end;
            }
            return text.substr(start, end - start);
        }

        std::string trim(std::string_view text) {
            return std::string(trimView(text));
        }

        std::string normalizeText(std::string text) {
            if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
                static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF) {
                text.erase(0, 3);
            }
            std::string out;
            out.reserve(text.size());
            for (size_t i = 0; i < text.size(); ++i) {
                if (text[i] == '\r') {
                    out.push_back('\n');
                    if (i + 1 < text.size() && text[i + 1] == '\n') {
                        ++i;
                    }
                } else {
                    out.push_back(text[i]);
                }
            }
            return out;
        }

        std::vector<std::string> splitLines(std::string_view text) {
            std::vector<std::string> out;
            size_t pos = 0;
            while (pos <= text.size()) {
                size_t next = text.find('\n', pos);
                if (next == std::string_view::npos) {
                    out.emplace_back(text.substr(pos));
                    break;
                }
                out.emplace_back(text.substr(pos, next - pos));
                pos = next + 1;
            }
            return out;
        }

        void trimEmptyLines(std::vector<std::string>& lines) {
            while (!lines.empty() && trimView(lines.front()).empty()) {
                lines.erase(lines.begin());
            }
            while (!lines.empty() && trimView(lines.back()).empty()) {
                lines.pop_back();
            }
        }

        std::string stripTitlePrefix(std::string_view line) {
            std::string_view trimmed = line;
            while (!trimmed.empty() && std::isspace(static_cast<unsigned char>(trimmed.front()))) {
                trimmed.remove_prefix(1);
            }
            size_t hashes = 0;
            while (hashes < trimmed.size() && trimmed[hashes] == '#') {
                ++hashes;
            }
            if (hashes >= 1 && hashes <= 3 && hashes < trimmed.size() && trimmed[hashes] == ' ') {
                return trim(trimmed.substr(hashes + 1));
            }
            return {};
        }

        std::string stripAuthorPrefix(std::string_view line) {
            std::string t = trim(line);
            for (std::string_view prefix : {"——", "--", "— ", "作者：", "作者:"}) {
                if (t.starts_with(prefix)) {
                    return trim(std::string_view(t).substr(prefix.size()));
                }
            }
            return {};
        }

        bool isRuleLine(std::string_view line) {
            std::string t = trim(line);
            if (t.size() < 3) {
                return false;
            }
            for (char c : t) {
                if (c != '-') {
                    return false;
                }
            }
            return true;
        }

        std::string lowerExt(const std::filesystem::path& path) {
            std::string ext = Text::extension(path);
            for (char& c : ext) {
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
            return ext;
        }

        bool isSupportedExt(std::string_view ext) {
            return ext == ".json" || ext == ".txt" || ext == ".md";
        }

        void parseJsonObject(const nlohmann::json& item, bool custom, std::vector<Entry>& out) {
            if (!item.is_object()) {
                return;
            }
            Entry entry;
            entry.title = trim(Json::text(item, "title"));
            entry.dynasty = trim(Json::text(item, "dynasty"));
            entry.author = trim(Json::text(item, "author"));
            entry.custom = custom;

            auto readLineArray = [&](const char* key) {
                auto it = item.find(key);
                if (it == item.end() || !it->is_array()) {
                    return;
                }
                for (const auto& elem : *it) {
                    if (elem.is_string()) {
                        std::string normalized = normalizeText(elem.get<std::string>());
                        for (auto& line : splitLines(normalized)) {
                            entry.lines.push_back(trim(line));
                        }
                    }
                }
                trimEmptyLines(entry.lines);
            };
            readLineArray("lines");
            if (entry.lines.empty()) {
                readLineArray("paragraphs");
            }
            if (entry.lines.empty()) {
                std::string body = Json::text(item, "content");
                if (body.empty()) {
                    body = Json::text(item, "text");
                }
                if (!body.empty()) {
                    body = normalizeText(std::move(body));
                    for (auto& line : splitLines(body)) {
                        entry.lines.push_back(trim(line));
                    }
                }
                trimEmptyLines(entry.lines);
            }

            bool hasContent = false;
            for (const auto& line : entry.lines) {
                if (!line.empty()) {
                    hasContent = true;
                    break;
                }
            }
            if (hasContent) {
                out.push_back(std::move(entry));
            }
        }

        void parseJson(std::string_view data, bool custom, std::vector<Entry>& out) {
            nlohmann::json doc = nlohmann::json::parse(data.begin(), data.end(), nullptr, false);
            if (doc.is_discarded()) {
                return;
            }
            if (doc.is_array()) {
                for (const auto& item : doc) {
                    parseJsonObject(item, custom, out);
                }
            } else if (doc.is_object()) {
                auto itemsIt = doc.find("items");
                if (itemsIt != doc.end() && itemsIt->is_array()) {
                    for (const auto& item : *itemsIt) {
                        parseJsonObject(item, custom, out);
                    }
                } else {
                    parseJsonObject(doc, custom, out);
                }
            }
        }

        void parseTextBlock(std::vector<std::string> block, bool singleBlock, const std::string& fallbackTitle,
                            std::vector<Entry>& out) {
            trimEmptyLines(block);
            if (block.empty()) {
                return;
            }
            Entry entry;
            entry.custom = true;

            if (std::string title = stripTitlePrefix(block.front()); !title.empty()) {
                entry.title = std::move(title);
                block.erase(block.begin());
                trimEmptyLines(block);
            }
            if (block.size() > 1) {
                if (std::string author = stripAuthorPrefix(block.front()); !author.empty()) {
                    entry.author = std::move(author);
                    block.erase(block.begin());
                    trimEmptyLines(block);
                }
            }
            if (entry.author.empty() && block.size() > 1) {
                if (std::string author = stripAuthorPrefix(block.back()); !author.empty()) {
                    entry.author = std::move(author);
                    block.pop_back();
                    trimEmptyLines(block);
                }
            }
            if (singleBlock && entry.title.empty()) {
                entry.title = fallbackTitle;
            }

            bool hasContent = false;
            for (auto& line : block) {
                std::string t = trim(line);
                if (!t.empty()) {
                    hasContent = true;
                }
                entry.lines.push_back(std::move(t));
            }
            trimEmptyLines(entry.lines);
            if (hasContent) {
                out.push_back(std::move(entry));
            }
        }

        bool isYamlKeyLine(std::string_view line) {
            if (line.empty()) {
                return false;
            }
            unsigned char first = static_cast<unsigned char>(line.front());
            if (std::isspace(first) || line.front() == '#' || line.front() == '-') {
                return false;
            }
            size_t colon = line.find(':');
            if (colon == std::string_view::npos || colon == 0) {
                return false;
            }
            if (colon + 1 < line.size() && line[colon + 1] != ' ' && line[colon + 1] != '\t') {
                return false;
            }
            std::string_view key = line.substr(0, colon);
            for (char ch : key) {
                unsigned char c = static_cast<unsigned char>(ch);
                if (std::isspace(c) || c < 0x20) {
                    return false;
                }
            }
            return true;
        }

        void stripFrontmatter(std::vector<std::string>& lines) {
            if (lines.empty() || trimView(lines[0]) != "---") {
                return;
            }
            bool hasKeyValue = false;
            for (size_t closing = 1; closing < lines.size(); ++closing) {
                std::string_view raw = lines[closing];
                std::string_view t = trimView(raw);
                if (t == "---" || t == "...") {
                    if (hasKeyValue) {
                        lines.erase(lines.begin(), lines.begin() + static_cast<std::ptrdiff_t>(closing + 1));
                    }
                    return;
                }
                if (t.empty() || t.front() == '#') {
                    continue;
                }
                if (raw.front() == ' ' || raw.front() == '\t') {
                    if (!hasKeyValue) {
                        return;
                    }
                    continue;
                }
                if (t == "-" || t.starts_with("- ") || t.starts_with("-\t")) {
                    if (!hasKeyValue) {
                        return;
                    }
                    continue;
                }
                if (isYamlKeyLine(raw)) {
                    hasKeyValue = true;
                    continue;
                }
                return;
            }
        }

        void parseTextFile(std::string_view data, bool isMarkdown, const std::string& fallbackTitle,
                           std::vector<Entry>& out) {
            std::vector<std::string> allLines = splitLines(data);
            if (isMarkdown) {
                stripFrontmatter(allLines);
            }
            bool hasRule = false;
            for (const auto& line : allLines) {
                if (isRuleLine(line)) {
                    hasRule = true;
                    break;
                }
            }

            std::vector<std::vector<std::string>> blocks;
            if (hasRule) {
                std::vector<std::string> current;
                for (auto& line : allLines) {
                    if (isRuleLine(line)) {
                        trimEmptyLines(current);
                        if (!current.empty()) {
                            blocks.push_back(std::move(current));
                            current.clear();
                        }
                    } else {
                        current.push_back(std::move(line));
                    }
                }
                trimEmptyLines(current);
                if (!current.empty()) {
                    blocks.push_back(std::move(current));
                }
            } else {
                std::vector<std::string> current;
                size_t emptyRun = 0;
                for (auto& line : allLines) {
                    if (trimView(line).empty()) {
                        ++emptyRun;
                        current.push_back(std::move(line));
                    } else {
                        if (emptyRun >= 2) {
                            while (!current.empty() && trimView(current.back()).empty()) {
                                current.pop_back();
                            }
                            trimEmptyLines(current);
                            if (!current.empty()) {
                                blocks.push_back(std::move(current));
                                current.clear();
                            }
                        }
                        emptyRun = 0;
                        current.push_back(std::move(line));
                    }
                }
                trimEmptyLines(current);
                if (!current.empty()) {
                    blocks.push_back(std::move(current));
                }
            }

            bool single = blocks.size() == 1;
            for (auto& block : blocks) {
                parseTextBlock(std::move(block), single, fallbackTitle, out);
            }
        }

        bool inflateBuiltin(const unsigned char* src, unsigned int srcSize, std::string& out) {
            if (src == nullptr || srcSize == 0) {
                return false;
            }
            z_stream stream{};
            if (inflateInit(&stream) != Z_OK) {
                return false;
            }
            stream.next_in = const_cast<Bytef*>(src);
            stream.avail_in = static_cast<uInt>(srcSize);
            out.clear();
            char chunk[65536];
            int status = Z_OK;
            while (status == Z_OK) {
                stream.next_out = reinterpret_cast<Bytef*>(chunk);
                stream.avail_out = static_cast<uInt>(sizeof(chunk));
                status = inflate(&stream, Z_NO_FLUSH);
                size_t produced = sizeof(chunk) - stream.avail_out;
                if (produced > 0) {
                    if (out.size() + produced > MAX_BUILTIN_BYTES) {
                        inflateEnd(&stream);
                        out.clear();
                        return false;
                    }
                    out.append(chunk, produced);
                }
            }
            inflateEnd(&stream);
            if (status != Z_STREAM_END) {
                out.clear();
                return false;
            }
            return true;
        }

        void parseBuiltinStream(std::string_view raw, std::vector<Entry>& entries,
                                std::array<std::vector<size_t>, BUILTIN_GROUP_COUNT>& groups) {
            size_t pos = 0;
            while (pos <= raw.size()) {
                size_t nextRec = raw.find('\x1E', pos);
                std::string_view rec = nextRec == std::string_view::npos ? raw.substr(pos) : raw.substr(pos, nextRec - pos);
                if (!rec.empty()) {
                    std::string_view fields[5];
                    size_t fpos = 0;
                    int fi = 0;
                    while (fi < 4) {
                        size_t sep = rec.find('\x1F', fpos);
                        if (sep == std::string_view::npos) {
                            break;
                        }
                        fields[fi++] = rec.substr(fpos, sep - fpos);
                        fpos = sep + 1;
                    }
                    if (fi == 4) {
                        fields[4] = rec.substr(fpos);
                        if (!fields[4].empty()) {
                            Entry entry;
                            entry.title.assign(fields[1]);
                            entry.dynasty.assign(fields[2]);
                            entry.author.assign(fields[3]);
                            entry.custom = false;
                            bool hasContent = false;
                            size_t lpos = 0;
                            while (lpos <= fields[4].size()) {
                                size_t nextLine = fields[4].find('\n', lpos);
                                std::string_view line = nextLine == std::string_view::npos
                                        ? fields[4].substr(lpos)
                                        : fields[4].substr(lpos, nextLine - lpos);
                                if (!trimView(line).empty()) {
                                    hasContent = true;
                                }
                                entry.lines.emplace_back(line);
                                if (nextLine == std::string_view::npos) {
                                    break;
                                }
                                lpos = nextLine + 1;
                            }
                            if (hasContent) {
                                size_t idx = entries.size();
                                size_t gid = 0;
                                if (!fields[0].empty() && fields[0][0] >= '0' &&
                                    fields[0][0] < static_cast<char>('0' + BUILTIN_GROUP_COUNT)) {
                                    gid = static_cast<size_t>(fields[0][0] - '0');
                                }
                                groups[gid].push_back(idx);
                                entries.push_back(std::move(entry));
                            }
                        }
                    }
                }
                if (nextRec == std::string_view::npos) {
                    break;
                }
                pos = nextRec + 1;
            }
        }

        void loadCustomFile(const std::filesystem::path& path, std::vector<Entry>& out) {
            std::error_code ec;
            auto size = std::filesystem::file_size(path, ec);
            if (ec || size == 0 || size > MAX_FILE_BYTES) {
                return;
            }
            auto raw = Files::read(path);
            if (!raw || raw->empty()) {
                return;
            }
            std::string normalized = normalizeText(std::move(*raw));
            std::string ext = lowerExt(path);
            if (ext == ".json") {
                parseJson(normalized, true, out);
            } else {
                parseTextFile(normalized, ext == ".md", Text::fromPath(path.stem()), out);
            }
        }

        void harvestJobs() {
            loaderThreads.workers.reap();
            if (builtinJob && builtinJob->done.load(std::memory_order_acquire)) {
                builtinEntries = std::move(builtinJob->entries);
                builtinGroups = std::move(builtinJob->groups);
                builtinJob.reset();
                builtinLoaded = true;
                if (!builtinEntries.empty()) {
                    ++rev;
                }
            }
            if (customJob && customJob->done.load(std::memory_order_acquire)) {
                bool valid = !customJob->cancelled.load(std::memory_order_relaxed) &&
                        customJob->path == loadedCustomPath;
                if (valid) {
                    customEntries = std::move(customJob->entries);
                    customLoaded = true;
                    if (!customEntries.empty()) {
                        ++rev;
                    }
                }
                customJob.reset();
            }
        }

        void startBuiltinLoad() {
            if (builtinLoaded || builtinLoadStarted) {
                return;
            }
            builtinLoadStarted = true;
            if (AnthologyData::builtinSize == 0) {
                builtinLoaded = true;
                return;
            }
            auto job = std::make_shared<BuiltinJob>();
            builtinJob = job;
            try {
                loaderThreads.workers.start([job] {
                    std::string raw;
                    if (inflateBuiltin(AnthologyData::builtin, AnthologyData::builtinSize, raw)) {
                        parseBuiltinStream(raw, job->entries, job->groups);
                    }
                    job->done.store(true, std::memory_order_release);
                });
            } catch (...) {
                builtinJob.reset();
                builtinLoaded = true;
            }
        }

        void startCustomLoad(const std::string& pathText) {
            if ((customLoaded || customLoadStarted) && loadedCustomPath == pathText) {
                return;
            }
            if (customJob) {
                customJob->cancelled.store(true, std::memory_order_relaxed);
                customJob.reset();
            }
            customEntries.clear();
            loadedCustomPath = pathText;
            customLoaded = false;
            if (pathText.empty()) {
                customLoaded = true;
                customLoadStarted = false;
                return;
            }
            customLoadStarted = true;
            auto job = std::make_shared<CustomJob>();
            job->path = pathText;
            customJob = job;
            try {
                loaderThreads.workers.start([job] {
                    std::filesystem::path root = Text::toPath(job->path);
                    std::error_code ec;
                    auto st = std::filesystem::status(root, ec);
                    if (!ec && std::filesystem::exists(st)) {
                        if (std::filesystem::is_regular_file(st)) {
                            if (isSupportedExt(lowerExt(root))) {
                                loadCustomFile(root, job->entries);
                            }
                        } else if (std::filesystem::is_directory(st)) {
                            std::vector<std::filesystem::path> files;
                            std::filesystem::recursive_directory_iterator it(
                                    root, std::filesystem::directory_options::skip_permission_denied, ec);
                            std::filesystem::recursive_directory_iterator end;
                            while (!ec && it != end && files.size() < MAX_FILES) {
                                if (job->cancelled.load(std::memory_order_relaxed)) {
                                    break;
                                }
                                std::error_code entryEc;
                                if (it->is_regular_file(entryEc) && !entryEc) {
                                    const auto& p = it->path();
                                    if (isSupportedExt(lowerExt(p))) {
                                        files.push_back(p);
                                    }
                                }
                                it.increment(ec);
                            }
                            if (!job->cancelled.load(std::memory_order_relaxed)) {
                                std::sort(files.begin(), files.end());
                                for (const auto& file : files) {
                                    if (job->cancelled.load(std::memory_order_relaxed)) {
                                        break;
                                    }
                                    loadCustomFile(file, job->entries);
                                }
                            }
                        }
                    }
                    job->done.store(true, std::memory_order_release);
                });
            } catch (...) {
                customJob.reset();
                customLoaded = true;
            }
        }

        void ensureLoadedFor(Source mode) {
            harvestJobs();
            if (mode == Source::Builtin || mode == Source::Mixed) {
                startBuiltinLoad();
            }
            if (mode == Source::Custom || mode == Source::Mixed) {
                startCustomLoad(cachedPath);
            }
        }

        std::string convertScript(const std::string& text, Lyrics::Script mode) {
            if (text.empty() || mode == Lyrics::Script::Original) {
                return text;
            }
            return mode == Lyrics::Script::Simplified ? ChineseText::simplified(text) : ChineseText::traditional(text);
        }
    }

    Source source() {
        ensureConfigLoaded();
        return cachedSource;
    }

    void setSource(Source value) {
        ensureConfigLoaded();
        if (value == cachedSource) {
            return;
        }
        cachedSource = value;
        const char* text = value == Source::Custom ? "custom" : value == Source::Mixed ? "mixed" : "builtin";
        Config::data()[SOURCE_KEY] = text;
        Config::save();
        if (customJob) {
            customJob->cancelled.store(true, std::memory_order_relaxed);
            customJob.reset();
        }
        customLoaded = false;
        customLoadStarted = false;
        if (value == Source::Builtin) {
            loadedCustomPath.clear();
            customEntries.clear();
            customEntries.shrink_to_fit();
        }
        ++rev;
    }

    RefreshMode refreshMode() {
        ensureConfigLoaded();
        return cachedRefresh;
    }

    void setRefreshMode(RefreshMode value) {
        ensureConfigLoaded();
        if (value == cachedRefresh) {
            return;
        }
        cachedRefresh = value;
        Config::data()[REFRESH_KEY] = value == RefreshMode::EveryMinute ? "minute" : "song";
        Config::save();
    }

    std::string customPath() {
        ensureConfigLoaded();
        return cachedPath;
    }

    void setCustomPath(const std::string& path) {
        ensureConfigLoaded();
        std::string trimmed = trim(path);
        if (trimmed == cachedPath) {
            return;
        }
        cachedPath = trimmed;
        Config::data()[PATH_KEY] = trimmed;
        Config::save();
        if (cachedSource != Source::Builtin) {
            reload();
        }
    }

    void reload() {
        if (customJob) {
            customJob->cancelled.store(true, std::memory_order_relaxed);
            customJob.reset();
        }
        customLoaded = false;
        customLoadStarted = false;
        loadedCustomPath.clear();
        customEntries.clear();
        ++rev;
    }

    unsigned revision() {
        harvestJobs();
        return rev;
    }

    bool loading() {
        Source mode = source();
        ensureLoadedFor(mode);
        if (mode == Source::Builtin) {
            return !builtinLoaded;
        }
        if (mode == Source::Custom) {
            return !customLoaded;
        }
        return !builtinLoaded || !customLoaded;
    }

    size_t count() {
        Source mode = source();
        ensureLoadedFor(mode);
        if (mode == Source::Builtin) {
            return builtinEntries.size();
        }
        if (mode == Source::Custom) {
            return customEntries.size();
        }
        return builtinEntries.size() + customEntries.size();
    }

    const Entry* at(size_t index) {
        Source mode = source();
        ensureLoadedFor(mode);
        if (mode == Source::Builtin) {
            return index < builtinEntries.size() ? &builtinEntries[index] : nullptr;
        }
        if (mode == Source::Custom) {
            return index < customEntries.size() ? &customEntries[index] : nullptr;
        }
        if (index < builtinEntries.size()) {
            return &builtinEntries[index];
        }
        size_t offset = index - builtinEntries.size();
        return offset < customEntries.size() ? &customEntries[offset] : nullptr;
    }

    size_t pickRandom(size_t currentIndex, bool hasCurrent) {
        Source mode = source();
        size_t total = count();
        if (total <= 1) {
            return 0;
        }
        bool exclude = hasCurrent && currentIndex < total;
        if (mode == Source::Custom) {
            if (exclude) {
                std::uniform_int_distribution<size_t> dist(0, total - 2);
                size_t pick = dist(rng);
                return pick >= currentIndex ? pick + 1 : pick;
            }
            std::uniform_int_distribution<size_t> dist(0, total - 1);
            return dist(rng);
        }

        struct CandidateGroup {
            bool isCustom = false;
            size_t builtinGroup = 0;
            size_t avail = 0;
            bool containsCurrent = false;
            size_t excludePos = 0;
            double weight = 0.0;
        };
        std::vector<CandidateGroup> candidates;
        std::vector<double> weights;
        for (size_t g = 0; g < BUILTIN_GROUP_COUNT; ++g) {
            const auto& group = builtinGroups[g];
            if (group.empty()) {
                continue;
            }
            bool containsCurrent = false;
            size_t excludePos = 0;
            if (exclude && currentIndex >= group.front() && currentIndex <= group.back()) {
                auto it = std::lower_bound(group.begin(), group.end(), currentIndex);
                if (it != group.end() && *it == currentIndex) {
                    containsCurrent = true;
                    excludePos = static_cast<size_t>(it - group.begin());
                }
            }
            size_t avail = containsCurrent ? group.size() - 1 : group.size();
            if (avail == 0) {
                continue;
            }
            double w = std::min(std::sqrt(static_cast<double>(avail)), 30.0);
            candidates.push_back({false, g, avail, containsCurrent, excludePos, w});
            weights.push_back(w);
        }
        if (mode == Source::Mixed && !customEntries.empty()) {
            bool containsCurrent = exclude && currentIndex >= builtinEntries.size();
            size_t avail = containsCurrent ? customEntries.size() - 1 : customEntries.size();
            if (avail > 0) {
                double w = std::min(std::sqrt(static_cast<double>(avail)), 30.0);
                candidates.push_back({true, 0, avail, containsCurrent, 0, w});
                weights.push_back(w);
            }
        }
        if (candidates.empty()) {
            return 0;
        }
        std::discrete_distribution<size_t> groupDist(weights.begin(), weights.end());
        const CandidateGroup& chosen = candidates[groupDist(rng)];
        std::uniform_int_distribution<size_t> itemDist(0, chosen.avail - 1);
        size_t slot = itemDist(rng);
        if (chosen.isCustom) {
            size_t base = builtinEntries.size();
            size_t idx = base + slot;
            if (exclude && currentIndex >= base && idx >= currentIndex) {
                ++idx;
            }
            return idx;
        }
        const auto& group = builtinGroups[chosen.builtinGroup];
        return group[chosen.containsCurrent && slot >= chosen.excludePos ? slot + 1 : slot];
    }

    Entry localized(const Entry& entry) {
        Lyrics::Script mode = Lyrics::script();
        if (mode == Lyrics::Script::Original) {
            return entry;
        }
        Entry out;
        out.title = convertScript(entry.title, mode);
        out.dynasty = convertScript(entry.dynasty, mode);
        out.author = convertScript(entry.author, mode);
        out.custom = entry.custom;
        out.lines.reserve(entry.lines.size());
        for (const auto& line : entry.lines) {
            out.lines.push_back(convertScript(line, mode));
        }
        return out;
    }
}
