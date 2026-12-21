#pragma once

#include <vector>

class Overlay {
public:
    struct MarkRect {
        float x = 0.0f;
        float y = 0.0f;
        float w = 0.0f;
        float h = 0.0f;

        bool contains(float px, float py) const {
            return px >= x && px <= x + w && py >= y && py <= y + h;
        }
    };

    Overlay* host;
    std::vector<MarkRect> markRects;
    std::vector<MarkRect> shownRects;

    Overlay();
    virtual ~Overlay() = default;

    virtual bool isOpen();
    virtual void release();
    virtual void draw();
    virtual bool scroll(double amount);
    virtual bool stepBack();
    virtual bool bounded();
    virtual bool contains(float x, float y);
    void mark(float x, float y, float w, float h);
    void clearMark();
    bool shownAt(float x, float y) const;
};

class SubOverlay final : public Overlay {
public:
    bool isOpen() override;
    void release() override;
    void draw() override;
    bool stepBack() override;
    bool scroll(double amount) override;
};

class MenuOverlay final : public Overlay {
public:
    bool isOpen() override;
    void release() override;
    void draw() override;
    bool scroll(double amount) override;
};

class PopupOverlay final : public Overlay {
public:
    bool isOpen() override;
    void release() override;
    void draw() override;
    bool scroll(double amount) override;
};

class PickerOverlay final : public Overlay {
public:
    bool isOpen() override;
    void release() override;
    void draw() override;
    bool scroll(double amount) override;
};

class SwatchOverlay final : public Overlay {
public:
    bool isOpen() override;
    void release() override;
    void draw() override;
};

class FieldMenuOverlay final : public Overlay {
public:
    bool isOpen() override;
    void release() override;
    void draw() override;
};
