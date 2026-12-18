#pragma once

#include <memory>

struct Pixels;

namespace MediaControls {

    std::shared_ptr<const Pixels> artwork();
    bool artworkPending();

    void start(void* window);
    void poll();
    void stop();
    void noteKey();
}
