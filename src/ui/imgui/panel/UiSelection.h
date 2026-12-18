#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace UiSelection {

    bool beginFrame();
    void endFrame();
    bool keyPressed(int key);
    void exclude(float x, float y, float w, float h);
    void span(const std::string& value, float x, float y, float h, int family, float size);
    void paragraph(std::span<const std::string> lines, float x, float y, float h, int family, float size,
                   std::string_view source = {});
    void textLine(const std::string& value, float x, float y, float h, uint32_t rgba, int family, float size,
                  float lineSize = 0.0f);
}
