#pragma once
#include "gfx.h"

#include <array>
#include <functional>

class TrayMenu {
public:
    enum Item { Settings = 0, Close = 1 };
    std::function<void(Item)> onPick;

    void show(HINSTANCE module, POINT at);
    void hide();
    bool isOpen() const { return handle != nullptr; }

private:
    HWND handle = nullptr;
    gfx::Surface surface;
    float scale = 1;
    int x = 0, y = 0;
    int hover = -1;
    bool timerOn = false;
    bool closing = false;
    bool activated = false;
    bool buttonsWereDown = true;
    double openedAt = 0;
    Tween appear{0};
    std::array<Tween, 2> highlight{Tween{0}, Tween{0}};
    ComPtr<ID2D1PathGeometry> gear, power;

    static LRESULT CALLBACK proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    LRESULT handle_message(UINT message, WPARAM wparam, LPARAM lparam);
    void paint();
    void schedule();
    void watchOutside();
    void setHover(int item);
    void pick(int item);
    int itemAt(LPARAM lparam) const;
};
