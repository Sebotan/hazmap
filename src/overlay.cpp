#include "overlay.h"

#include "icons.h"
#include "store.h"

#include <shellscalingapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>

namespace {

constexpr float CANVAS_WIDTH = 390;
constexpr float CANVAS_HEIGHT = 330;
constexpr float SQUARE_LEFT = 12;
constexpr float SQUARE_LEFT_RAIL_LEFT = 78;
constexpr float SQUARE_TOP = 12;
constexpr float SQUARE = 300;
constexpr float PADDING = 8;
constexpr float MAP = SQUARE - PADDING * 2;
constexpr float RAIL_LEFT = 320;
constexpr float RAIL_LEFT_RAIL_LEFT = 18;
constexpr float RAIL_TOP = 21;
constexpr float RAIL_WIDTH = 52;
constexpr float RAIL_PAD = 6;
constexpr float RAIL_BUTTON = 40;
constexpr float RAIL_HEIGHT = RAIL_PAD * 2 + RAIL_BUTTON * 6 + RAIL_PAD * 5;
constexpr float DESIGN_HEIGHT = 1440;
constexpr float EDGE_GAP = 24;
constexpr UINT_PTR FRAME_TIMER = 1;
constexpr UINT_PTR CLOCK_TIMER = 2;
constexpr char STATE_ICON[] = "M1.8 3.6l4-1.6 4.4 1.6 4-1.6v10.4l-4 1.6-4.4-1.6-4 1.6zM5.8 2v10.4M10.2 3.6V14";
const D2D1_COLOR_F MAP_ON = gfx::rgba(91, 111, 56);
const D2D1_COLOR_F MAP_OFF = gfx::rgba(29, 31, 31);
const D2D1_COLOR_F RECESSED = gfx::rgba(0x16, 0x17, 0x16);

Overlay* instance = nullptr;

float cssLineTop(IDWriteTextLayout* layout, float lineHeight) {
    DWRITE_LINE_METRICS line{};
    UINT32 count = 0;
    layout->GetLineMetrics(&line, 1, &count);
    return (lineHeight - line.height) / 2;
}

}

Screen primaryScreen() {
    Screen screen;
    HMONITOR monitor = MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO info{sizeof info};
    GetMonitorInfoW(monitor, &info);
    screen.bounds = info.rcMonitor;
    UINT dpiX = 96;
    UINT dpiY = 96;
    GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY);
    screen.scaleFactor = dpiX / 96.0f;
    screen.width = info.rcMonitor.right - info.rcMonitor.left;
    screen.height = info.rcMonitor.bottom - info.rcMonitor.top;
    screen.unit = screen.height / DESIGN_HEIGHT;
    screen.margin = static_cast<int>(std::lround(EDGE_GAP * screen.unit));
    return screen;
}

Placement placeSquare(const Screen& screen) {
    const Settings& settings = store::get();
    Placement placement;
    placement.side = settings.size * screen.unit;
    const auto keepInside = [&](float value, float max) { return std::min(std::max(value, static_cast<float>(screen.margin)), max); };
    placement.x = keepInside(static_cast<float>(settings.x.value_or(screen.margin)), screen.width - placement.side - screen.margin);
    placement.y = keepInside(static_cast<float>(settings.y.value_or(screen.margin)), screen.height - placement.side - screen.margin);
    return placement;
}

bool Overlay::create(HINSTANCE module) {
    instance = this;
    WNDCLASSW windowClass{};
    windowClass.lpfnWndProc = proc;
    windowClass.hInstance = module;
    windowClass.lpszClassName = L"HazmapNativeMinimap";
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassW(&windowClass);
    handle = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, windowClass.lpszClassName, L"Hazmap", WS_POPUP, 0, 0, 1, 1,
                             nullptr, nullptr, module, nullptr);
    if (!handle) return false;
    const Settings& settings = store::get();
    map.setColours(settings.colours);
    map.setLayers(settings.grid, settings.gridLabels, settings.tunnels);
    map.setPlayerScale(settings.players / 100.0f);
    map.setBadges(settings.clock, settings.playerCount);
    for (int i = 0; i < 6; ++i) {
        buttonScale[i].jump(0.6f);
        buttonOpacity[i].jump(0);
    }
    place();
    SetTimer(handle, CLOCK_TIMER, 1000, nullptr);
    return true;
}

void Overlay::place() {
    const Screen screen = primaryScreen();
    const Placement square = placeSquare(screen);
    zoom = screen.unit * (store::get().size / static_cast<float>(store::STANDARD_SIZE));
    zoomFactor = zoom / screen.scaleFactor;
    railLeft = square.x + square.side / 2 > screen.width / 2.0f;
    const float squareLeft = railLeft ? SQUARE_LEFT_RAIL_LEFT : SQUARE_LEFT;
    windowX = screen.bounds.left + static_cast<int>(std::lround(square.x - squareLeft * zoom));
    windowY = screen.bounds.top + static_cast<int>(std::lround(square.y - SQUARE_TOP * zoom));
    if (zoom == placedZoom) {
        paint();
        return;
    }
    placedZoom = zoom;
    surface.resize(static_cast<int>(std::lround(CANVAS_WIDTH * zoom)), static_cast<int>(std::lround(CANVAS_HEIGHT * zoom)));
    map.resize(std::round(MAP * zoom), zoom);
    squareShadow.Reset();
    railShadow.Reset();
    stateFont.Reset();
    logLine("placed " + std::to_string(surface.width()) + "x" + std::to_string(surface.height()) + " at " + std::to_string(windowX) + "," +
            std::to_string(windowY) + " (rail " + (railLeft ? "left" : "right") + ")");
    paint();
}

void Overlay::update(const LiveData& data) {
    map.update(data);
    hasMap = map.ready();
    setState(data.state == LinkState::Map && !hasMap ? LinkState::Loading : data.state);
    show(!held && data.state != LinkState::Login && data.state != LinkState::Signing);
    schedule();
    paint();
}

void Overlay::hold(bool on) {
    held = on;
    show(!held && state != LinkState::Login && state != LinkState::Signing);
}

void Overlay::show(bool on) {
    if (on == shown) return;
    shown = on;
    if (!on) {
        setRail(false);
        ShowWindow(handle, SW_HIDE);
        return;
    }
    shownAt = nowSeconds();
    paint();
    SetWindowPos(handle, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    schedule();
}

void Overlay::coloursChanged() {
    const Settings& settings = store::get();
    map.setColours(settings.colours);
    schedule();
}

void Overlay::playersChanged() {
    map.setPlayerScale(store::get().players / 100.0f);
    schedule();
}

void Overlay::badgesChanged() {
    const Settings& settings = store::get();
    map.setBadges(settings.clock, settings.playerCount);
    paint();
}

void Overlay::assetsChanged() {
    stateFont.Reset();
    paint();
}

void Overlay::setState(LinkState next) {
    if (next == state) return;
    state = next;
    if (state != LinkState::Map) setRail(false);
}

D2D1_POINT_2F Overlay::squareOrigin() const {
    return {(railLeft ? SQUARE_LEFT_RAIL_LEFT : SQUARE_LEFT) * zoom, SQUARE_TOP * zoom};
}

D2D1_RECT_F Overlay::mapRect() const {
    const auto origin = squareOrigin();
    const float left = origin.x + PADDING * zoom;
    const float top = origin.y + PADDING * zoom;
    const float side = std::round(MAP * zoom);
    return {left, top, left + side, top + side};
}

D2D1_RECT_F Overlay::railRect() const {
    const float left = (railLeft ? RAIL_LEFT_RAIL_LEFT : RAIL_LEFT) * zoom;
    return {left, RAIL_TOP * zoom, left + RAIL_WIDTH * zoom, (RAIL_TOP + RAIL_HEIGHT) * zoom};
}

D2D1_RECT_F Overlay::railButtonRect(int index) const {
    const auto rail = railRect();
    const float left = rail.left + RAIL_PAD * zoom;
    const float top = rail.top + (RAIL_PAD + index * (RAIL_BUTTON + RAIL_PAD)) * zoom;
    return {left, top, left + RAIL_BUTTON * zoom, top + RAIL_BUTTON * zoom};
}

bool Overlay::buttonOnState(int index) const {
    const Settings& settings = store::get();
    switch (index) {
    case 0: return map.following();
    case 3: return settings.grid;
    case 4: return settings.gridLabels;
    case 5: return settings.tunnels;
    default: return false;
    }
}

std::wstring Overlay::stateText() const {
    switch (state) {
    case LinkState::Login: return L"Sign in to Rust+ to see your map";
    case LinkState::Signing: return L"Finish signing in with Steam";
    case LinkState::NoServer: return L"No server paired yet. In game: Esc → Rust+ → Pair";
    default: return L"Connecting to Rust+…";
    }
}

std::wstring Overlay::stateButtonText() const {
    switch (state) {
    case LinkState::Login: return L"Sign in in Settings";
    case LinkState::Signing: return L"Show window";
    case LinkState::NoServer: return L"Open Rust+";
    default: return {};
    }
}

ID2D1PathGeometry* Overlay::path(const char* key, const char* data) {
    auto found = paths.find(key);
    if (found != paths.end()) return found->second.Get();
    auto created = gfx::svgPath(data);
    paths[key] = created;
    return created.Get();
}

void Overlay::ensureFonts() {
    if (stateFont) return;
    stateFont = gfx::font(L"Inter Variable Text", 13 * zoom, DWRITE_FONT_WEIGHT_BOLD);
    stateButtonFont = gfx::font(L"Inter Variable Text", 12 * zoom, DWRITE_FONT_WEIGHT_SEMI_BOLD);
}

D2D1_RECT_F Overlay::stateButtonRect() {
    const std::wstring label = stateButtonText();
    if (label.empty() || state == LinkState::Map) return {};
    ensureFonts();
    auto body = gfx::layout(stateFont.Get(), stateText(), (MAP - 36) * zoom);
    body->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    body->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    DWRITE_TEXT_METRICS bodyMetrics{};
    body->GetMetrics(&bodyMetrics);
    const float textHeight = bodyMetrics.lineCount * 17 * zoom;
    auto button = gfx::layout(stateButtonFont.Get(), label);
    DWRITE_TEXT_METRICS buttonMetrics{};
    button->GetMetrics(&buttonMetrics);
    const float buttonWidth = buttonMetrics.widthIncludingTrailingWhitespace + 24 * zoom;
    const float buttonHeight = buttonMetrics.height + 14 * zoom;
    const float total = 18 * zoom + 10 * zoom + textHeight + 10 * zoom + buttonHeight;
    const auto box = mapRect();
    const float top = box.top + ((box.bottom - box.top) - total) / 2 + 18 * zoom + 10 * zoom + textHeight + 10 * zoom;
    const float centre = (box.left + box.right) / 2;
    return {centre - buttonWidth / 2, top, centre + buttonWidth / 2, top + buttonHeight};
}

Overlay::Hit Overlay::hitTest(float x, float y, int* button) {
    const auto inside = [&](const D2D1_RECT_F& r) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; };
    if (railOpen) {
        for (int i = 0; i < 6; ++i) {
            const auto r = railButtonRect(i);
            const float cx = (r.left + r.right) / 2;
            const float cy = (r.top + r.bottom) / 2;
            if (std::hypot(x - cx, y - cy) <= RAIL_BUTTON / 2 * zoom) {
                if (button) *button = i;
                return Hit::RailButton;
            }
        }
        if (inside(railRect())) return Hit::Rail;
    }
    if (state != LinkState::Map && state != LinkState::Loading && inside(stateButtonRect())) return Hit::StateButton;
    if (inside(mapRect())) return Hit::Map;
    const auto origin = squareOrigin();
    if (inside({origin.x, origin.y, origin.x + SQUARE * zoom, origin.y + SQUARE * zoom})) return Hit::Square;
    return Hit::None;
}

void Overlay::setRail(bool open) {
    const bool shouldOpen = open && state == LinkState::Map;
    if (shouldOpen == railOpen) return;
    railOpen = shouldOpen;
    const double now = nowSeconds();
    if (railOpen) {
        railClosed.set(0, now, 0.5f, ease::spring);
        railOpacity.set(1, now, 0.16f, ease::out);
        for (int i = 0; i < 6; ++i) {
            const float delay = (i * 32 + 60) / 1000.0f;
            buttonScale[i].set(1, now, 0.42f, ease::springHigh, delay);
            buttonOpacity[i].set(1, now, 0.2f, ease::out, delay);
            buttonOn[i].jump(buttonOnState(i) ? 1.0f : 0.0f);
        }
    } else {
        railClosed.set(1, now, 0.32f, ease::out);
        railOpacity.set(0, now, 0.18f, ease::out, 0.08f);
        for (int i = 0; i < 6; ++i) {
            buttonScale[i].set(0.6f, now, 0.2f, ease::out);
            buttonOpacity[i].set(0, now, 0.12f, ease::out);
            buttonHover[i].set(0, now, 0.15f, ease::standard);
        }
        hoverButton = -1;
        pressedButton = -1;
    }
    watchClicks(railOpen);
    schedule();
}

void Overlay::press(int index) {
    Settings settings = store::get();
    switch (index) {
    case 0: map.follow(); break;
    case 1: map.zoomStep(1); break;
    case 2: map.zoomStep(-1); break;
    case 3: settings.grid = !settings.grid; break;
    case 4: settings.gridLabels = !settings.gridLabels; break;
    case 5: settings.tunnels = !settings.tunnels; break;
    default: return;
    }
    if (index >= 3) {
        store::set(settings);
        map.setLayers(settings.grid, settings.gridLabels, settings.tunnels);
    }
    schedule();
}

bool Overlay::animating(double now) {
    bool moving = now - shownAt < 0.6;
    moving |= railClosed.moving(now) || railOpacity.moving(now) || stateHover.moving(now) || stateScale.moving(now);
    for (int i = 0; i < 6; ++i) {
        moving |= buttonScale[i].moving(now) || buttonOpacity[i].moving(now) || buttonOn[i].moving(now) || buttonHover[i].moving(now);
    }
    return moving;
}

void Overlay::schedule() {
    if (!timerOn) {
        timerOn = true;
        SetTimer(handle, FRAME_TIMER, 15, nullptr);
    }
}

void Overlay::paint() {
    if (!shown) return;
    if (!handle) return;
    ID2D1DeviceContext* context = surface.begin();
    if (!context) return;
    const double now = nowSeconds();
    if (resourceOwner != context) {
        resourceOwner = context;
        mapTarget.Reset();
        mapContext.Reset();
        squareShadow.Reset();
        railShadow.Reset();
        brush.Reset();
        map.forget();
    }
    if (!brush) context->CreateSolidColorBrush(D2D1::ColorF(0, 1), &brush);
    context->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);

    for (int i = 0; i < 6; ++i) buttonOn[i].set(buttonOnState(i) ? 1.0f : 0.0f, now, 0.15f, ease::out);

    const auto box = mapRect();
    const float side = box.right - box.left;
    ComPtr<ID2D1Bitmap> mapBitmap;
    if (state == LinkState::Map && hasMap) {
        if (!mapTarget || mapTarget->GetPixelSize().width != static_cast<UINT32>(side)) {
            mapTarget.Reset();
            mapContext.Reset();
            context->CreateCompatibleRenderTarget(D2D1::SizeF(side, side), &mapTarget);
            if (mapTarget) mapTarget.As(&mapContext);
        }
        if (mapContext) {
            mapContext->BeginDraw();
            mapContext->Clear(RECESSED);
            map.draw(mapContext.Get(), now);
            mapContext->EndDraw();
            mapTarget->GetBitmap(&mapBitmap);
        }
    }

    const float dropT = std::min(1.0f, static_cast<float>((now - shownAt) / 0.55));
    const float drop = ease::spring(dropT);
    const float dropScale = 0.82f + 0.18f * drop;
    const float dropOpacity = std::clamp(drop, 0.0f, 1.0f);
    const auto origin = squareOrigin();
    const D2D1_POINT_2F pivot = railLeft ? D2D1_POINT_2F{origin.x + SQUARE * zoom, origin.y} : origin;
    const D2D1_MATRIX_3X2_F squareTransform = D2D1::Matrix3x2F::Scale(dropScale, dropScale, pivot);

    if (!squareShadow) squareShadow = gfx::bitmap(context, gfx::roundedShadow(SQUARE * zoom, SQUARE * zoom, 22 * zoom, 4 * zoom, 0.5f));
    if (!railShadow) railShadow = gfx::bitmap(context, gfx::roundedShadow(RAIL_WIDTH * zoom, RAIL_HEIGHT * zoom, 26 * zoom, 4 * zoom, 0.5f));

    const auto drawShadow = [&](ID2D1Bitmap* shadow, float left, float top, float width, float height) {
        if (!shadow) return;
        const auto size = shadow->GetSize();
        const float marginX = (size.width - width) / 2;
        const float marginY = (size.height - height) / 2;
        context->DrawBitmap(shadow, {left - marginX, top - marginY + 5 * zoom, left - marginX + size.width, top - marginY + 5 * zoom + size.height});
    };

    const float opacity = railOpacity.value(now);
    if (opacity > 0.001f) {
        const auto rail = railRect();
        const float closed = railClosed.value(now);
        const float shift = (railLeft ? 64 : -64) * closed * zoom;
        const float scale = 1 - 0.14f * closed;
        const D2D1_POINT_2F railPivot{railLeft ? rail.right : rail.left, (rail.top + rail.bottom) / 2};
        const D2D1_MATRIX_3X2_F railTransform = D2D1::Matrix3x2F::Scale(scale, scale, railPivot) * D2D1::Matrix3x2F::Translation(shift, 0);
        context->SetTransform(railTransform);
        context->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), opacity), nullptr);
        drawShadow(railShadow.Get(), rail.left, rail.top, rail.right - rail.left, rail.bottom - rail.top);
        brush->SetColor(D2D1::ColorF(0, 1));
        context->FillRoundedRectangle({rail, 26 * zoom, 26 * zoom}, brush.Get());
        for (int i = 0; i < 6; ++i) {
            const float buttonAlpha = std::clamp(buttonOpacity[i].value(now), 0.0f, 1.0f);
            if (buttonAlpha <= 0.001f) continue;
            const auto r = railButtonRect(i);
            const D2D1_POINT_2F middle{(r.left + r.right) / 2, (r.top + r.bottom) / 2};
            const float s = buttonScale[i].value(now);
            context->SetTransform(D2D1::Matrix3x2F::Scale(s, s, middle) * railTransform);
            const float brightness = 1 + 0.25f * buttonHover[i].value(now);
            D2D1_COLOR_F fill = gfx::mix(MAP_OFF, MAP_ON, buttonOn[i].value(now));
            fill = {std::min(1.0f, fill.r * brightness), std::min(1.0f, fill.g * brightness), std::min(1.0f, fill.b * brightness), buttonAlpha};
            brush->SetColor(fill);
            context->FillEllipse(D2D1::Ellipse(middle, RAIL_BUTTON / 2 * zoom, RAIL_BUTTON / 2 * zoom), brush.Get());
            const IconPath& glyph = icons::rail[i];
            const float iconBox = 17 * zoom;
            const float iconScale = iconBox / std::max(glyph.width, glyph.height);
            const float w = glyph.width * iconScale;
            const float h = glyph.height * iconScale;
            context->SetTransform(D2D1::Matrix3x2F::Scale(iconScale, iconScale) * D2D1::Matrix3x2F::Translation(middle.x - w / 2, middle.y - h / 2) *
                                  D2D1::Matrix3x2F::Scale(s, s, middle) * railTransform);
            brush->SetColor({1, 1, 1, buttonAlpha});
            static const char* keys[] = {"r0", "r1", "r2", "r3", "r4", "r5"};
            context->FillGeometry(path(keys[i], glyph.data), brush.Get());
        }
        context->SetTransform(D2D1::Matrix3x2F::Identity());
        context->PopLayer();
    }
    if (dropOpacity > 0.001f) {
        context->SetTransform(squareTransform);
        const bool fading = dropOpacity < 0.999f;
        if (fading) context->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), dropOpacity), nullptr);
        drawShadow(squareShadow.Get(), origin.x, origin.y, SQUARE * zoom, SQUARE * zoom);
        brush->SetColor(D2D1::ColorF(0, 1));
        context->FillRoundedRectangle({{origin.x, origin.y, origin.x + SQUARE * zoom, origin.y + SQUARE * zoom}, 22 * zoom, 22 * zoom}, brush.Get());
        const D2D1_ROUNDED_RECT mapShape{box, 14 * zoom, 14 * zoom};
        brush->SetColor(RECESSED);
        context->FillRoundedRectangle(mapShape, brush.Get());
        if (mapBitmap) {
            ComPtr<ID2D1BitmapBrush> mapBrush;
            context->CreateBitmapBrush(mapBitmap.Get(), &mapBrush);
            mapBrush->SetTransform(D2D1::Matrix3x2F::Translation(box.left, box.top));
            context->FillRoundedRectangle(mapShape, mapBrush.Get());
            ComPtr<ID2D1RoundedRectangleGeometry> clip;
            gfx::d2d()->CreateRoundedRectangleGeometry(mapShape, &clip);
            context->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), clip.Get(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, squareTransform), nullptr);
            map.drawBadges(context, mapBitmap.Get(), D2D1::Matrix3x2F::Translation(box.left, box.top) * squareTransform, now);
            context->SetTransform(squareTransform);
            context->PopLayer();
        } else {
            brush->SetColor({1, 1, 1, 0.07f});
            const float inset = 0.25f * zoom;
            context->DrawRoundedRectangle({{box.left + inset, box.top + inset, box.right - inset, box.bottom - inset}, 14 * zoom - inset, 14 * zoom - inset},
                                          brush.Get(), 0.5f * zoom);
            ensureFonts();
            const std::wstring label = stateButtonText();
            auto body = gfx::layout(stateFont.Get(), stateText(), (MAP - 36) * zoom);
            body->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
            body->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            DWRITE_LINE_METRICS firstLine{};
            UINT32 count = 0;
            body->GetLineMetrics(&firstLine, 1, &count);
            const float halfLeading = (17 * zoom - firstLine.height) / 2;
            body->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, 17 * zoom, firstLine.baseline + halfLeading);
            DWRITE_TEXT_METRICS bodyMetrics{};
            body->GetMetrics(&bodyMetrics);
            const float textHeight = bodyMetrics.lineCount * 17 * zoom;
            const D2D1_RECT_F button = stateButtonRect();
            const float buttonHeight = label.empty() ? 0 : button.bottom - button.top;
            const float total = 18 * zoom + 10 * zoom + textHeight + (label.empty() ? 0 : 10 * zoom + buttonHeight);
            float top = box.top + (side - total) / 2;
            const float centre = (box.left + box.right) / 2;
            const float iconScale = 18 * zoom / 16;
            context->SetTransform(D2D1::Matrix3x2F::Scale(iconScale, iconScale) * D2D1::Matrix3x2F::Translation(centre - 9 * zoom, top) * squareTransform);
            ComPtr<ID2D1StrokeStyle> round;
            gfx::d2d()->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_LINE_JOIN_ROUND), nullptr, 0,
                                          &round);
            brush->SetColor({1, 1, 1, 0.35f});
            context->DrawGeometry(path("state", STATE_ICON), brush.Get(), 1.5f, round.Get());
            context->SetTransform(squareTransform);
            top += 28 * zoom;
            brush->SetColor({1, 1, 1, 0.5f});
            context->DrawTextLayout({box.left + 18 * zoom, top}, body.Get(), brush.Get());
            if (!label.empty()) {
                const float hover = stateHover.value(now);
                const float scale = stateScale.value(now);
                const D2D1_POINT_2F middle{(button.left + button.right) / 2, (button.top + button.bottom) / 2};
                context->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale, middle) * squareTransform);
                brush->SetColor({217 / 255.0f, 217 / 255.0f, 217 / 255.0f, 0.2f + 0.1f * hover});
                context->FillRoundedRectangle({button, 15 * zoom, 15 * zoom}, brush.Get());
                auto text = gfx::layout(stateButtonFont.Get(), label);
                brush->SetColor(D2D1::ColorF(D2D1::ColorF::White));
                context->DrawTextLayout({button.left + 12 * zoom, button.top + 7 * zoom}, text.Get(), brush.Get());
                context->SetTransform(squareTransform);
            }
        }
        if (fading) context->PopLayer();
    }

    context->SetTransform(D2D1::Matrix3x2F::Identity());
    if (!surface.end()) {
        resourceOwner = nullptr;
        static bool retrying = false;
        if (!retrying) {
            retrying = true;
            paint();
            retrying = false;
        }
        return;
    }
    surface.present(handle, windowX, windowY);
}

void Overlay::watchClicks(bool on) {
    if (on && !clickWatch) clickWatch = SetWindowsHookExW(WH_MOUSE_LL, watchOutside, GetModuleHandleW(nullptr), 0);
    if (!on && clickWatch) {
        UnhookWindowsHookEx(clickWatch);
        clickWatch = nullptr;
    }
}

LRESULT CALLBACK Overlay::watchOutside(int code, WPARAM message, LPARAM data) {
    const bool pressed = message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN || message == WM_MBUTTONDOWN || message == WM_XBUTTONDOWN;
    if (code == HC_ACTION && pressed && instance) {
        const auto* info = reinterpret_cast<const MSLLHOOKSTRUCT*>(data);
        HWND target = WindowFromPoint(info->pt);
        if ((target ? GetAncestor(target, GA_ROOT) : nullptr) != instance->handle) PostMessageW(instance->handle, WM_APP + 4, 0, 0);
    }
    return CallNextHookEx(nullptr, code, message, data);
}

LRESULT CALLBACK Overlay::proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (instance && instance->handle == window) return instance->handle_message(message, wparam, lparam);
    return DefWindowProcW(window, message, wparam, lparam);
}

LRESULT Overlay::handle_message(UINT message, WPARAM wparam, LPARAM lparam) {
    const auto point = [&] { return D2D1_POINT_2F{static_cast<float>(GET_X_LPARAM(lparam)), static_cast<float>(GET_Y_LPARAM(lparam))}; };
    const auto box = mapRect();
    switch (message) {
    case WM_TIMER:
        if (wparam == FRAME_TIMER) {
            const double now = nowSeconds();
            const bool mapMoving = map.step(now);
            paint();
            if (!mapMoving && !animating(now) && !dragging) {
                KillTimer(handle, FRAME_TIMER);
                timerOn = false;
            }
        } else if (wparam == CLOCK_TIMER && state == LinkState::Map) {
            if (!timerOn) {
                map.step(nowSeconds());
                paint();
            }
        }
        return 0;
    case WM_APP + 4:
        setRail(false);
        return 0;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_SETCURSOR: {
        if (LOWORD(lparam) != HTCLIENT) break;
        POINT cursor;
        GetCursorPos(&cursor);
        ScreenToClient(handle, &cursor);
        const Hit hit = hitTest(static_cast<float>(cursor.x), static_cast<float>(cursor.y));
        LPCWSTR shape = dragging ? IDC_SIZEALL : (hit == Hit::RailButton || hit == Hit::StateButton) ? IDC_HAND : IDC_ARROW;
        SetCursor(LoadCursorW(nullptr, shape));
        return TRUE;
    }
    case WM_MOUSEMOVE: {
        if (!tracking) {
            TRACKMOUSEEVENT track{sizeof track, TME_LEAVE, handle, 0};
            TrackMouseEvent(&track);
            tracking = true;
        }
        const auto p = point();
        if (dragging) {
            lastPointer = {p.x - box.left, p.y - box.top};
            map.pointerMove(lastPointer.x, lastPointer.y);
            schedule();
            return 0;
        }
        int button = -1;
        const Hit hit = hitTest(p.x, p.y, &button);
        const double now = nowSeconds();
        const int nextHover = hit == Hit::RailButton ? button : -1;
        if (nextHover != hoverButton) {
            if (hoverButton >= 0) buttonHover[hoverButton].set(0, now, 0.15f, ease::standard);
            if (nextHover >= 0) buttonHover[nextHover].set(1, now, 0.15f, ease::standard);
            hoverButton = nextHover;
            schedule();
        }
        const bool overState = hit == Hit::StateButton;
        if (overState != hoverStateButton) {
            hoverStateButton = overState;
            stateHover.set(overState ? 1.0f : 0.0f, now, 0.15f, ease::out);
            schedule();
        }
        return 0;
    }
    case WM_MOUSELEAVE: {
        tracking = false;
        const double now = nowSeconds();
        if (hoverButton >= 0) buttonHover[hoverButton].set(0, now, 0.15f, ease::standard);
        hoverButton = -1;
        if (hoverStateButton) stateHover.set(0, now, 0.15f, ease::out);
        hoverStateButton = false;
        schedule();
        return 0;
    }
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        const auto p = point();
        int button = -1;
        const Hit hit = hitTest(p.x, p.y, &button);
        const double now = nowSeconds();
        SetCapture(handle);
        if (hit == Hit::RailButton) {
            pressedButton = button;
            buttonScale[button].set(0.9f, now, 0.42f, ease::springHigh);
        } else if (hit == Hit::StateButton) {
            pressedStateButton = true;
            stateScale.set(0.96f, now, 0.1f, ease::out);
        } else if (hit == Hit::Map && state == LinkState::Map) {
            dragging = true;
            lastPointer = {p.x - box.left, p.y - box.top};
            map.pointerDown(lastPointer.x, lastPointer.y);
            SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
        }
        schedule();
        return 0;
    }
    case WM_LBUTTONUP: {
        const auto p = point();
        if (dragging) {
            dragging = false;
            map.pointerUp(p.x - box.left, p.y - box.top);
        }
        ReleaseCapture();
        int button = -1;
        const Hit hit = hitTest(p.x, p.y, &button);
        const double now = nowSeconds();
        if (pressedButton >= 0) {
            const int index = pressedButton;
            pressedButton = -1;
            if (railOpen) buttonScale[index].set(1, now, 0.42f, ease::springHigh, (index * 32 + 60) / 1000.0f);
            if (hit == Hit::RailButton && button == index) press(index);
        }
        if (pressedStateButton) {
            pressedStateButton = false;
            stateScale.set(1, now, 0.1f, ease::out);
            if (hit == Hit::StateButton) {
                if (state == LinkState::NoServer) {
                    if (onOpenRust) onOpenRust();
                } else if (state == LinkState::Login) {
                    if (onOpenSettings) onOpenSettings();
                } else if (onSignIn) {
                    onSignIn();
                }
            }
        }
        schedule();
        return 0;
    }
    case WM_MBUTTONDOWN: {
        const auto p = point();
        const Hit hit = hitTest(p.x, p.y);
        if (hit != Hit::None) setRail(!railOpen);
        return 0;
    }
    case WM_RBUTTONUP: {
        const auto p = point();
        const Hit hit = hitTest(p.x, p.y);
        const bool onMap = hit == Hit::Map || hit == Hit::Square || hit == Hit::StateButton;
        if (onMap && !dragging && onOpenSettings) onOpenSettings();
        return 0;
    }
    case WM_MOUSEWHEEL: {
        POINT cursor{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        ScreenToClient(handle, &cursor);
        const float cx = static_cast<float>(cursor.x);
        const float cy = static_cast<float>(cursor.y);
        if (cx >= box.left && cx < box.right && cy >= box.top && cy < box.bottom) {
            const float delta = static_cast<float>(GET_WHEEL_DELTA_WPARAM(wparam));
            map.wheel(static_cast<float>(std::lround(-delta / zoomFactor)));
            schedule();
        }
        return 0;
    }
    case WM_CAPTURECHANGED:
        if (dragging) {
            dragging = false;
            map.pointerUp(lastPointer.x, lastPointer.y);
            schedule();
        }
        return 0;
    case WM_DESTROY:
        watchClicks(false);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(handle, message, wparam, lparam);
}
