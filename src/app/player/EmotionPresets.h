#pragma once

#include <memory>
#include <string>

namespace EmotionPresets {

    bool installed();
    std::shared_ptr<const std::string> load();
}
