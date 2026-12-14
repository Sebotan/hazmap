#pragma once
#include "gfx.h"
#include "mapview.h"
#include "rustplus.h"

#include <array>
#include <functional>

struct Screen {
    RECT bounds{};
    float scaleFactor = 1;
    int width = 0;
    int height = 0;
    float unit = 1;
    int margin = 24;
};

struct Placement {
    float x = 0;
    float y = 0;
    float side = 0;
};

Screen primaryScreen();
Placement placeSquare(const Screen& screen);

class Overlay {
public:
    std::function<void()> onSignIn;
    std::function<void()> onOpenSettings;
    std::function<void()> onOpenRust;

    bool create(HINSTANCE instance);
    void place();
    void update(const LiveData& data);
    void coloursChanged();
    void playersChanged();
    void badgesChanged();
    void hold(bool on);
    void assetsChanged();
    HWND window() const { return handle; }
    static LRESULT CALLBACK proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);

private:
    enum class Hit { None, Map, StateButton, Rail, RailButton, Square };

    HWND handle = nullptr;
    gfx::Surface surface;
    MapView map;
    LinkState state = LinkState::Loading;
    bool hasMap = false;
    int windowX = 0, windowY = 0;
    float zoom = 1;
    float placedZoom = 0;
    bool shown = false;
    bool held = false;
    float zoomFactor = 1;
    bool railLeft = false;

    double shownAt = 0;
    bool railOpen = false;
    Tween railClosed{1};
    Tween railOpacity{0};
    std::array<Tween, 6> buttonScale;
    std::array<Tween, 6> buttonOpacity;
    std::array<Tween, 6> buttonOn;
    std::array<Tween, 6> buttonHover;
    Tween stateHover{0};
    Tween stateScale{1};
    int hoverButton = -1;
    int pressedButton = -1;
    bool hoverStateButton = false;
    bool pressedStateButton = false;
    bool dragging = false;
    D2D1_POINT_2F lastPointer{};
    bool tracking = false;
    bool timerOn = false;
    HHOOK clickWatch = nullptr;

    ComPtr<ID2D1BitmapRenderTarget> mapTarget;
    ComPtr<ID2D1DeviceContext> mapContext;
    ID2D1DeviceContext* resourceOwner = nullptr;
    ComPtr<ID2D1Bitmap> squareShadow, railShadow;
    ComPtr<ID2D1SolidColorBrush> brush;
    ComPtr<IDWriteTextFormat> stateFont, stateButtonFont;
    std::map<std::string, ComPtr<ID2D1PathGeometry>> paths;

    D2D1_POINT_2F squareOrigin() const;
    D2D1_RECT_F mapRect() const;
    D2D1_RECT_F railRect() const;
    D2D1_RECT_F railButtonRect(int index) const;
    D2D1_RECT_F stateButtonRect();
    void ensureFonts();
    void show(bool on);
    bool buttonOnState(int index) const;
    Hit hitTest(float x, float y, int* button = nullptr);

    void setRail(bool open);
    void press(int index);
    void setState(LinkState next);
    void paint();
    void schedule();
    bool animating(double now);
    void watchClicks(bool on);
    ID2D1PathGeometry* path(const char* key, const char* data);
    std::wstring stateText() const;
    std::wstring stateButtonText() const;

    LRESULT handle_message(UINT message, WPARAM wparam, LPARAM lparam);
    static LRESULT CALLBACK watchOutside(int code, WPARAM message, LPARAM data);
};
