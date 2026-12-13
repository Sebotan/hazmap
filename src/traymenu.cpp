#include "traymenu.h"

#include <shellscalingapi.h>
#include <windowsx.h>

#include <algorithm>

namespace {

constexpr float WIDTH = 176;
constexpr float PAD = 6;
constexpr float ROW = 34;
constexpr float GAP = 9;
constexpr float HEIGHT = PAD + ROW + GAP + ROW + PAD;
constexpr float RADIUS = 14;
constexpr UINT_PTR FRAME_TIMER = 1;
constexpr UINT_PTR OUTSIDE_TIMER = 2;

const D2D1_COLOR_F BASE = gfx::rgba(0, 0, 0);
const D2D1_COLOR_F PANEL = gfx::rgba(0x1d, 0x1f, 0x1f);
const D2D1_COLOR_F LINE = gfx::rgba(0x2a, 0x2d, 0x2d);
const D2D1_COLOR_F EDGE = gfx::rgba(0x2a, 0x2d, 0x2d);
const D2D1_COLOR_F TEXT = gfx::rgba(255, 255, 255);
const D2D1_COLOR_F DIM = gfx::rgba(255, 255, 255, 0.6f);
const D2D1_COLOR_F RED = gfx::rgba(0xff, 0x6b, 0x5e);

// lucide icons (ISC), see THIRD-PARTY-NOTICES.txt
constexpr char GEAR[] =
    "M12.22 2h-.44a2 2 0 0 0-2 2v.18a2 2 0 0 1-1 1.73l-.43.25a2 2 0 0 1-2 0l-.15-.08a2 2 0 0 0-2.73.73l-.22.38a2 2 0 0 0 .73 2.73l.15.1a2 2 0 0 1 1 1.72v.51"
    "a2 2 0 0 1-1 1.74l-.15.09a2 2 0 0 0-.73 2.73l.22.38a2 2 0 0 0 2.73.73l.15-.08a2 2 0 0 1 2 0l.43.25a2 2 0 0 1 1 1.73V20a2 2 0 0 0 2 2h.44a2 2 0 0 0 2-2"
    "v-.18a2 2 0 0 1 1-1.73l.43-.25a2 2 0 0 1 2 0l.15.08a2 2 0 0 0 2.73-.73l.22-.39a2 2 0 0 0-.73-2.73l-.15-.08a2 2 0 0 1-1-1.74v-.5a2 2 0 0 1 1-1.74"
    "l.15-.09a2 2 0 0 0 .73-2.73l-.22-.38a2 2 0 0 0-2.73-.73l-.15.08a2 2 0 0 1-2 0l-.43-.25a2 2 0 0 1-1-1.73V4a2 2 0 0 0-2-2Z";
constexpr char POWER[] = "M12 2v10M18.4 6.6a9 9 0 1 1-12.77.04";

TrayMenu* instance = nullptr;

float rowTop(int item) {
    return PAD + item * (ROW + GAP);
}

}

void TrayMenu::show(HINSTANCE module, POINT at) {
    if (handle) hide();
    static bool registered = false;
    if (!registered) {
        WNDCLASSW windowClass{};
        windowClass.lpfnWndProc = proc;
        windowClass.hInstance = module;
        windowClass.lpszClassName = L"HazmapNativeTrayMenu";
        windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        RegisterClassW(&windowClass);
        registered = true;
    }
    HMONITOR monitor = MonitorFromPoint(at, MONITOR_DEFAULTTONEAREST);
    UINT dpiX = 96, dpiY = 96;
    GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY);
    scale = dpiX / 96.0f;
    MONITORINFO info{sizeof info};
    GetMonitorInfoW(monitor, &info);
    const RECT area = info.rcWork;
    const int width = static_cast<int>(std::ceil(WIDTH * scale));
    const int height = static_cast<int>(std::ceil(HEIGHT * scale));
    const int gap = (int)(6 * scale);
    x = at.x + width <= area.right ? at.x : at.x - width;
    y = at.y - height - gap >= area.top ? at.y - height - gap : at.y + gap;
    x = std::clamp(x, static_cast<int>(area.left) + gap, static_cast<int>(area.right) - width - gap);
    y = std::clamp(y, static_cast<int>(area.top) + gap, static_cast<int>(area.bottom) - height - gap);

    instance = this;
    hover = -1;
    closing = false;
    activated = false;
    buttonsWereDown = true;
    for (Tween& tween : highlight) tween.jump(0);
    appear.jump(0);
    openedAt = nowSeconds();
    appear.set(1, openedAt, 0.16f, ease::out);
    surface.resize(width, height);
    handle = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"HazmapNativeTrayMenu", L"Hazmap", WS_POPUP, x, y, width, height, nullptr,
                             nullptr, module, nullptr);
    if (!handle) return;
    paint();
    ShowWindow(handle, SW_SHOW);
    SetForegroundWindow(handle);
    SetFocus(handle);
    SetTimer(handle, OUTSIDE_TIMER, 50, nullptr);
    schedule();
}

// windows doesnt always send deactivate so just poll the mouse
void TrayMenu::watchOutside() {
    const bool down = (GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON) | GetAsyncKeyState(VK_MBUTTON)) & 0x8000;
    const bool pressed = down && !buttonsWereDown;
    buttonsWereDown = down;
    if (!pressed) return;
    POINT cursor;
    GetCursorPos(&cursor);
    RECT r;
    GetWindowRect(handle, &r);
    if (!PtInRect(&r, cursor)) hide();
}

void TrayMenu::hide() {
    if (!handle) return;
    HWND window = handle;
    handle = nullptr;
    timerOn = false;
    DestroyWindow(window);
}

void TrayMenu::schedule() {
    if (!handle || timerOn) return;
    timerOn = true;
    SetTimer(handle, FRAME_TIMER, 15, nullptr);
}

void TrayMenu::paint() {
    if (!handle) return;
    ID2D1DeviceContext* context = surface.begin();
    if (!context) return;
    const double now = nowSeconds();
    const float shown = std::clamp(appear.value(now), 0.0f, 1.0f);
    context->Clear(D2D1::ColorF(0, 0));
    const float grow = 0.96f + 0.04f * shown;
    const D2D1_MATRIX_3X2_F base = D2D1::Matrix3x2F::Scale(grow, grow, {WIDTH / 2, HEIGHT}) * D2D1::Matrix3x2F::Scale(scale, scale);
    context->SetTransform(base);

    ComPtr<ID2D1SolidColorBrush> brush;
    context->CreateSolidColorBrush(BASE, &brush);
    const auto fill = [&](D2D1_ROUNDED_RECT shape, D2D1_COLOR_F c) {
        brush->SetColor(c);
        context->FillRoundedRectangle(shape, brush.Get());
    };
    fill({{0, 0, WIDTH, HEIGHT}, RADIUS, RADIUS}, BASE);
    brush->SetColor(EDGE);
    context->DrawRoundedRectangle({{0.5f, 0.5f, WIDTH - 0.5f, HEIGHT - 0.5f}, RADIUS - 0.5f, RADIUS - 0.5f}, brush.Get(), 1);

    if (!gear) gear = gfx::svgPath(GEAR);
    if (!power) power = gfx::svgPath(POWER);
    ComPtr<ID2D1StrokeStyle> round;
    gfx::d2d()->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND), nullptr, 0,
                                  &round);
    const auto format = gfx::font(L"Segoe UI", 12.5f, DWRITE_FONT_WEIGHT_NORMAL);
    const wchar_t* names[] = {L"Settings", L"Close Hazmap"};
    for (int item = 0; item < 2; ++item) {
        const float top = rowTop(item);
        const float lit = highlight[item].value(now);
        if (lit > 0.001f) fill({{PAD, top, WIDTH - PAD, top + ROW}, ROW / 2 - 4, ROW / 2 - 4}, {PANEL.r, PANEL.g, PANEL.b, lit});
        const D2D1_COLOR_F ink = item == Close ? gfx::mix(DIM, RED, lit) : gfx::mix(DIM, TEXT, lit);
        const float iconSize = 15;
        const float iconLeft = PAD + 12;
        const float iconTop = top + (ROW - iconSize) / 2;
        context->SetTransform(D2D1::Matrix3x2F::Scale(iconSize / 24, iconSize / 24) * D2D1::Matrix3x2F::Translation(iconLeft, iconTop) * base);
        brush->SetColor(ink);
        context->DrawGeometry(item == Settings ? gear.Get() : power.Get(), brush.Get(), 2 * 24 / iconSize * 0.75f, round.Get());
        if (item == Settings) context->DrawEllipse(D2D1::Ellipse({12, 12}, 3, 3), brush.Get(), 2 * 24 / iconSize * 0.75f);
        context->SetTransform(base);
        const auto text = gfx::layout(format.Get(), names[item]);
        DWRITE_TEXT_METRICS metrics{};
        text->GetMetrics(&metrics);
        brush->SetColor(item == Close ? gfx::mix(TEXT, RED, lit) : TEXT);
        context->DrawTextLayout({iconLeft + iconSize + 11, top + (ROW - metrics.height) / 2}, text.Get(), brush.Get());
    }
    brush->SetColor(LINE);
    const float lineY = rowTop(1) - GAP / 2;
    context->FillRectangle({PAD + 8, lineY - 0.5f, WIDTH - PAD - 8, lineY + 0.5f}, brush.Get());
    context->SetTransform(D2D1::Matrix3x2F::Identity());
    if (!surface.end()) return;
    surface.present(handle, x, y, static_cast<BYTE>(std::lround(255 * shown)));
}

int TrayMenu::itemAt(LPARAM lparam) const {
    const float px = GET_X_LPARAM(lparam) / scale;
    const float py = GET_Y_LPARAM(lparam) / scale;
    if (px < PAD || px > WIDTH - PAD) return -1;
    for (int item = 0; item < 2; ++item) {
        if (py >= rowTop(item) && py <= rowTop(item) + ROW) return item;
    }
    return -1;
}

void TrayMenu::setHover(int item) {
    if (item == hover) return;
    const double now = nowSeconds();
    if (hover >= 0) highlight[hover].set(0, now, 0.15f, ease::standard);
    if (item >= 0) highlight[item].set(1, now, 0.12f, ease::standard);
    hover = item;
    schedule();
}

void TrayMenu::pick(int item) {
    if (item < 0 || closing) return;
    closing = true;
    hide();
    if (onPick) onPick(static_cast<Item>(item));
}

LRESULT CALLBACK TrayMenu::proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (instance && instance->handle == window) return instance->handle_message(message, wparam, lparam);
    return DefWindowProcW(window, message, wparam, lparam);
}

LRESULT TrayMenu::handle_message(UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_TIMER: {
        if (wparam == OUTSIDE_TIMER) {
            watchOutside();
            return 0;
        }
        paint();
        const double now = nowSeconds();
        bool moving = appear.moving(now);
        for (const Tween& tween : highlight) moving |= tween.moving(now);
        if (!moving && handle) {
            KillTimer(handle, FRAME_TIMER);
            timerOn = false;
        }
        return 0;
    }
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT track{sizeof track, TME_LEAVE, handle, 0};
        TrackMouseEvent(&track);
        setHover(itemAt(lparam));
        return 0;
    }
    case WM_MOUSELEAVE:
        setHover(-1);
        return 0;
    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
        pick(itemAt(lparam));
        return 0;
    case WM_KEYDOWN:
        if (wparam == VK_ESCAPE) hide();
        else if (wparam == VK_DOWN || wparam == VK_UP) setHover(hover < 0 ? (wparam == VK_DOWN ? 0 : 1) : 1 - hover);
        else if (wparam == VK_RETURN || wparam == VK_SPACE) pick(hover);
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wparam) != WA_INACTIVE) activated = true;
        else if (activated) hide();
        return 0;
    case WM_MOUSEACTIVATE:
        return MA_ACTIVATE;
    }
    return DefWindowProcW(handle, message, wparam, lparam);
}
