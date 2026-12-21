#pragma once

#include "app/music/LocalIndex.h"
#include "app/music/MusicSearch.h"

#include <optional>

namespace LocalBindDialog {

    void openBind(const LocalIndex::IndexedFile& entry, const MusicSearch::Song& song);
    void openTechInfo(const std::optional<LocalIndex::IndexedFile>& entry, const MusicSearch::Song& song);
}
