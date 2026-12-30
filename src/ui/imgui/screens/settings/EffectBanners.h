#pragma once

namespace EffectBanners {

    constexpr float HEIGHT = 116.0f;

    void reset();
    void draw(float x, float y, float w, bool inside);
    bool editing();
    void closeEditor();
    void editor(float x, float y, float w, float h);
}
