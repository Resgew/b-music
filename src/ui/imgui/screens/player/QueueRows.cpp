#include "ui/imgui/screens/music/SongSelection.h"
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
    using namespace SongSelection;
    List selection("queue", count, [](size_t i) -> const auto& { return Player::queue()[Player::slot(i)]; },
                   QUEUE, Surface::Queue, !blocked, Player::slot);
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
    bool overBar = selection.active() && NewUi::mouseY >= bottom - SPACE;
    int first = std::max(0, (int) std::floor(smooth / rowH));
    for (int i = first; i < count; i++) {
        float rowY = y + (float) i * rowH;
        if (rowY > bottom) {
            break;
        }
        bool busy = selection.input(i, frame.x, rowY, frame.width, rowH, blocked || overBar || NewUi::mouseY < top ||
                                    NewUi::mouseY > bottom);
        if (drawRow((size_t) i, Player::slot((size_t) i), rowY, busy)) {
            break;
        }
        selection.mark(i, frame.x + 22, rowY + rowH / 2, 0);
    }
    toolbar(Surface::Queue, frame.x, bottom, frame.width, blocked);
}
