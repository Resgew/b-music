#pragma once

#include "ui/imgui/screens/theme/ThemeResolver.h"

namespace ThemeManager {

    void draw(float left, float width, bool covered);
    void settingRow(const ThemeSetting& setting, float left, float width, float y, bool blocked);
}
