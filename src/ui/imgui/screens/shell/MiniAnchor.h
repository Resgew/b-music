#pragma once

#include <cstdlib>

class MiniAnchor {
public:
    void start(int value) {
        edge = value;
    }

    void follow(int x, int y, int height, bool up) {
        if (std::abs(x - left) > SLACK || std::abs(y - top) > SLACK) {
            edge = up ? y + height : y;
        }
    }

    int place(int height, bool up) const {
        return up ? edge - height : edge;
    }

    void settle(int x, int y) {
        left = x;
        top = y;
    }

    int bottom(int resting, bool up) const {
        return up ? edge : edge + resting;
    }

    int inside(bool up) const {
        return up ? edge - 1 : edge;
    }

private:
    static constexpr int SLACK = 3;

    int edge = 0;
    int left = 0;
    int top = 0;
};
