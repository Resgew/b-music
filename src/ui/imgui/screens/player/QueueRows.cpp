#include "ui/imgui/screens/player/QueueRows.h"
#include "app/player/Player.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiState.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>

bool QueueRows::holding() const {
    return drag.from >= 0;
}

bool QueueRows::dragging() const {
    return drag.active;
}

void QueueRows::press(size_t place, float y) {
    if (NewUi::pendingClick && Player::canReorderQueue()) {
        drag.press(Player::queueRevision(), (int) place, y);
    }
}

bool QueueRows::doubleClick(size_t index) {
    constexpr double DOUBLE_CLICK = 0.35;
    double now = ImGui::GetTime();
    bool twice = lastRow == index && now - lastClick < DOUBLE_CLICK;
    lastRow = twice ? (size_t) -1 : index;
    lastClick = now;
    return twice;
}

void QueueRows::draw(const MusicRows::TrackFrame& frame, float smooth, float& offset, float maxOffset, bool blocked,
                     const std::function<bool(size_t, size_t, float, bool)>& drawRow) {
    float top = frame.top;
    float bottom = frame.bottom;
    float rowH = frame.rowH;
    int count = (int) Player::queue().size();
    if (revision != Player::queueRevision()) {
        revision = Player::queueRevision();
        lastRow = (size_t) -1;
    }
    float y = top - smooth;
    if (drag.update(revision, count, blocked || !Player::canReorderQueue())) {
        lastRow = (size_t) -1;
        NewUi::rightClick = false;
        if (NewUi::mouseDown) {
            float edge = std::min(rowH * 0.75f, (bottom - top) * 0.5f);
            float speed = std::clamp(NewUi::mouseY - bottom + edge, 0.0f, edge) -
                    std::clamp(top + edge - NewUi::mouseY, 0.0f, edge);
            offset = std::clamp(offset + speed * 14.0f * UiRender::deltaTime(), 0.0f, maxOffset);
            UiState::keepLive();
        }
        auto move = drag.draw(frame, y, count, true, [&](int source, int place, float rowY) {
            drawRow((size_t) place, Player::slot((size_t) source), rowY, true);
        });
        if (move) {
            Player::moveQueueItem(move->from, move->to);
        }
        return;
    }
    int first = std::max(0, (int) std::floor(smooth / rowH));
    for (int i = first; i < count; i++) {
        float rowY = y + (float) i * rowH;
        if (rowY > bottom || drawRow((size_t) i, Player::slot((size_t) i), rowY, blocked)) {
            break;
        }
    }
}
