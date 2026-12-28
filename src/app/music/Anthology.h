#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace Anthology {

    enum class Source { Builtin, Custom, Mixed };
    enum class RefreshMode { OnSong, EveryMinute };

    struct Entry {
        std::string title;
        std::string dynasty;
        std::string author;
        std::vector<std::string> lines;
        bool custom = false;
    };

    Source source();
    void setSource(Source value);
    RefreshMode refreshMode();
    void setRefreshMode(RefreshMode value);
    std::string customPath();
    void setCustomPath(const std::string& path);
    void reload();
    unsigned revision();
    bool loading();
    size_t count();
    const Entry* at(size_t index);
    size_t pickRandom(size_t currentIndex, bool hasCurrent);
    Entry localized(const Entry& entry);
}
