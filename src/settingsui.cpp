#include "settingsui.h"

#include "assets.h"

#include <shellscalingapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>

namespace {

constexpr float WIDTH = 400;
constexpr float CORNER_SNAP = 0.12f;
constexpr float LINE_SNAP = 24;
constexpr double SEND_EVERY = 0.03;
constexpr UINT_PTR FRAME_TIMER = 1;
constexpr UINT_PTR SEND_TIMER = 2;
constexpr float LIST_MAX = 320;
constexpr float ROW = 38;
constexpr float ADD_SECTION = 1 + 10 + 11.5f * 1.35f * 2 + 11;

const D2D1_COLOR_F BASE = gfx::rgba(0, 0, 0);
const D2D1_COLOR_F PANEL = gfx::rgba(0x1d, 0x1f, 0x1f);
const D2D1_COLOR_F LINE = gfx::rgba(0x2a, 0x2d, 0x2d);
const D2D1_COLOR_F LINE2 = gfx::rgba(93, 111, 53, 0.6f);
const D2D1_COLOR_F EDGE = gfx::rgba(0x16, 0x17, 0x17);
const D2D1_COLOR_F TEXT = gfx::rgba(255, 255, 255);
const D2D1_COLOR_F DIM = gfx::rgba(255, 255, 255, 0.5f);
const D2D1_COLOR_F ACCENT = gfx::rgba(0x5d, 0x6f, 0x35);
const D2D1_COLOR_F RED = gfx::rgba(0xff, 0x6b, 0x5e);

constexpr char SUN_DOT[] = "M12 2.5v2M12 19.5v2M2.5 12h2M19.5 12h2M5.3 5.3l1.4 1.4M17.3 17.3l1.4 1.4M5.3 18.7l1.4-1.4M17.3 6.7l1.4-1.4";
constexpr char MOON[] = "M20 14.5A8.5 8.5 0 1 1 9.5 4a7 7 0 0 0 10.5 10.5Z";
constexpr char AUTO_HALF[] = "M12 4a8 8 0 0 1 0 16Z";
constexpr char POWER[] = "M12 3v8M17.7 6.6a8 8 0 1 1-11.4 0";
constexpr char CLOCK[] = "M3 12a9 9 0 1 0 18 0a9 9 0 1 0-18 0M12 7v5l3.5 2";
constexpr char PEOPLE[] = "M16 20v-1.5a4 4 0 0 0-4-4H6a4 4 0 0 0-4 4V20M5 7.5a4 4 0 1 0 8 0a4 4 0 1 0-8 0M22 20v-1.5a4 4 0 0 0-3-3.87M16 3.63a4 4 0 0 1 0 7.75";
constexpr char FOCUS[] = "M3 7.5V5a2 2 0 0 1 2-2h2.5M16.5 3H19a2 2 0 0 1 2 2v2.5M21 16.5V19a2 2 0 0 1-2 2h-2.5M7.5 21H5a2 2 0 0 1-2-2v-2.5M8.5 12a3.5 3.5 0 1 0 7 0a3.5 3.5 0 1 0-7 0";
constexpr char LOGOUT[] = "M10 4H6.5A2.5 2.5 0 0 0 4 6.5v11A2.5 2.5 0 0 0 6.5 20H10M15 8l4 4-4 4M19 12H9.5";
constexpr char CHEVRON[] = "M2.5 4.5 6 8l3.5-3.5";
constexpr char CHECK[] = "M2.5 6.2 5 8.6 9.5 3.6";

SettingsWindow* instance = nullptr;

}

void SettingsWindow::open(HINSTANCE module, const SettingsView& next) {
    if (handle) {
        ShowWindow(handle, SW_SHOW);
        SetForegroundWindow(handle);
        return;
    }
    instance = this;
    view = next;
    static bool registered = false;
    if (!registered) {
        WNDCLASSW windowClass{};
        windowClass.lpfnWndProc = proc;
        windowClass.hInstance = module;
        windowClass.lpszClassName = L"HazmapNativeSettings";
        windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        windowClass.hIcon = LoadIconW(module, MAKEINTRESOURCEW(1));
        RegisterClassW(&windowClass);
        registered = true;
    }
    HMONITOR monitor = MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
    UINT dpiX = 96, dpiY = 96;
    GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY);
    scale = dpiX / 96.0f;
    face = AccountFace::In;
    faceMain.jump(0);
    faceConfirm.jump(1);
    faceOut.jump(1);
    listOpen = false;
    listHeight.jump(0);
    chevron.jump(0);
    note.clear();
    switchingTo.clear();
    syncFromView();
    pageIn.jump(1);
    stepTwo.jump(page == Page::SignIn || page == Page::Waiting ? 1.0f : 0.0f);
    squareX.jump(stateX);
    squareY.jump(stateY);
    previewNight.jump(stateColours == Colours::Night ? 1.0f : 0.0f);
    pill.jump(static_cast<float>(static_cast<int>(stateColours)));
    for (int i = 0; i < 3; ++i) segText[i].jump(i == static_cast<int>(stateColours) ? 1.0f : 0.0f);
    const bool options[] = {view.settings.withRust, view.settings.clock, view.settings.playerCount, view.settings.focus};
    for (int i = 0; i < 4; ++i) optionOn[i].jump(options[i] ? 1.0f : 0.0f);

    MONITORINFO info{sizeof info};
    GetMonitorInfoW(monitor, &info);
    const RECT area = info.rcWork;
    const int startHeight = static_cast<int>(520 * scale);
    windowX = area.left + (area.right - area.left - static_cast<int>(WIDTH * scale)) / 2;
    windowY = area.top + (area.bottom - area.top - startHeight) / 2;
    handle = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_APPWINDOW, L"HazmapNativeSettings", L"Hazmap settings", WS_POPUP | WS_SYSMENU, windowX, windowY,
                             static_cast<int>(WIDTH * scale), startHeight, nullptr, nullptr, module, nullptr);
    layoutWindow();
    paint();
    ShowWindow(handle, SW_SHOW);
    SetForegroundWindow(handle);
    logLine("settings opened");
}

void SettingsWindow::close() {
    if (handle) DestroyWindow(handle);
}

void SettingsWindow::update(const SettingsView& next) {
    if (!handle) return;
    view = next;
    syncFromView();
    layoutWindow();
    schedule();
}

void SettingsWindow::syncFromView() {
    syncPage();
    if (!dragging) {
        stateX = view.square.x;
        stateY = view.square.y;
        if (!sliding) {
            stateSize = view.settings.size;
            statePlayers = view.settings.players;
        }
    }
    const double now = nowSeconds();
    if (stateColours != view.settings.colours) {
        stateColours = view.settings.colours;
        pill.set(static_cast<float>(static_cast<int>(stateColours)), now, 0.28f, ease::bounce);
        previewNight.set(stateColours == Colours::Night ? 1.0f : 0.0f, now, 0.8f, ease::standard);
        for (int i = 0; i < 3; ++i) segText[i].set(i == static_cast<int>(stateColours) ? 1.0f : 0.0f, now, 0.2f, ease::standard);
    }
    const bool options[] = {view.settings.withRust, view.settings.clock, view.settings.playerCount, view.settings.focus};
    for (int i = 0; i < 4; ++i) {
        if ((optionOn[i].target() > 0.5f) != options[i]) optionOn[i].set(options[i] ? 1.0f : 0.0f, now, 0.2f, ease::standard);
    }
    if (!dragging) {
        squareX.jump(stateX);
        squareY.jump(stateY);
    }
    if (face != AccountFace::Confirm) {
        if (view.live.account && !view.live.account->name.empty()) setFace(AccountFace::In);
        else if (view.live.signedOut) setFace(AccountFace::Out);
        else setFace(AccountFace::In);
    }
    if (!switchingTo.empty() && view.live.currentServer == switchingTo) {
        switchingTo.clear();
        note.clear();
    }
    listContent = view.live.servers.size() * ROW + ADD_SECTION;
}

void SettingsWindow::setFace(AccountFace next) {
    if (face == next) return;
    face = next;
    const double now = nowSeconds();
    const auto move = [&](Tween& tween, float target) { tween.set(target, now, 0.22f, ease::bounce); };
    move(faceMain, face == AccountFace::In ? 0.0f : -1.0f);
    move(faceConfirm, face == AccountFace::Confirm ? 0.0f : 1.0f);
    move(faceOut, face == AccountFace::Out ? 0.0f : 1.0f);
    schedule();
}

float SettingsWindow::monitorScale() const {
    return (WIDTH - 2 - 36) / std::max(1, view.screen.width);
}

float SettingsWindow::squareSide() const {
    return stateSize * view.screen.unit;
}

void SettingsWindow::keepInside() {
    const float side = squareSide();
    const float margin = static_cast<float>(view.screen.margin);
    stateX = std::min(std::max(stateX, margin), view.screen.width - side - margin);
    stateY = std::min(std::max(stateY, margin), view.screen.height - side - margin);
}

void SettingsWindow::snapTo(float& x, float& y, std::string& kind) const {
    const float side = squareSide();
    const float margin = static_cast<float>(view.screen.margin);
    const float left = margin, right = view.screen.width - side - margin;
    const float top = margin, bottom = view.screen.height - side - margin;
    const float reach = CORNER_SNAP * view.screen.height;
    const bool nearLeft = std::abs(x - left) < reach, nearRight = std::abs(x - right) < reach;
    const bool nearTop = std::abs(y - top) < reach, nearBottom = std::abs(y - bottom) < reach;
    kind.clear();
    if ((nearLeft || nearRight) && (nearTop || nearBottom)) {
        x = nearLeft ? left : right;
        y = nearTop ? top : bottom;
        kind = "corner";
        return;
    }
    const float lineReach = LINE_SNAP * view.screen.unit;
    const float middleX = (view.screen.width - side) / 2;
    const float middleY = (view.screen.height - side) / 2;
    if (std::abs(x - middleX) < lineReach) {
        x = middleX;
        kind += "v";
    }
    if (std::abs(y - middleY) < lineReach) {
        y = middleY;
        kind += "h";
    }
}

void SettingsWindow::sendPosition(bool immediately) {
    const double now = nowSeconds();
    if (immediately || now - lastSent > SEND_EVERY) {
        sendPending = false;
        lastSent = now;
        KillTimer(handle, SEND_TIMER);
        if (onPosition) onPosition(static_cast<int>(std::lround(stateX)), static_cast<int>(std::lround(stateY)));
    } else if (!sendPending) {
        sendPending = true;
        SetTimer(handle, SEND_TIMER, static_cast<UINT>(SEND_EVERY * 1000), nullptr);
    }
}

void SettingsWindow::layoutWindow() {
    const float monitorHeight = (WIDTH - 38) * view.screen.height / std::max(1, view.screen.width);
    const float list = std::min(listContent, LIST_MAX) * listHeight.value(nowSeconds());
    contentHeight = page != Page::Main ? signInHeight() : 1 + 48 + 2 + 25.8f + 42 + list + 7 + 16.1f + 12 + 25.8f + monitorHeight + 8 + 16.1f + 22 + 25.8f + 24 + 22 + 25.8f + 24 + 22 + 25.8f + 42 + 22 + 34 + 16 + 44 + 1;
    const int width = static_cast<int>(std::lround(WIDTH * scale));
    const int height = static_cast<int>(std::ceil(contentHeight * scale));
    surface.resize(width, height);
}

ID2D1PathGeometry* SettingsWindow::path(const char* key, const char* data) {
    auto found = paths.find(key);
    if (found != paths.end()) return found->second.Get();
    auto created = gfx::svgPath(data);
    paths[key] = created;
    return created.Get();
}

void SettingsWindow::schedule() {
    if (!handle || timerOn) return;
    timerOn = true;
    SetTimer(handle, FRAME_TIMER, 15, nullptr);
}

bool SettingsWindow::animating(double now) const {
    bool moving = listHeight.moving(now) || chevron.moving(now) || squareX.moving(now) || squareY.moving(now) || lift.moving(now) || safeOpacity.moving(now) ||
                  guideV.moving(now) || guideH.moving(now) || previewNight.moving(now) || pill.moving(now) ||
                  faceMain.moving(now) || faceConfirm.moving(now) || faceOut.moving(now) || closeHover.moving(now);
    for (const Tween& tween : segText) moving |= tween.moving(now);
    for (const Tween& tween : optionOn) moving |= tween.moving(now);
    for (const Tween& tween : linkHover) moving |= tween.moving(now);
    for (int i = 0; i < 2; ++i) moving |= thumbRing[i].moving(now) || thumbScale[i].moving(now);
    return moving || page != Page::Main || pageIn.moving(now) || agreeTick.moving(now) || goEnabled.moving(now) || goScale.moving(now);
}

SettingsWindow::Region* SettingsWindow::hitTest(float x, float y) {
    for (auto it = regions.rbegin(); it != regions.rend(); ++it) {
        if (x >= it->rect.left && x < it->rect.right && y >= it->rect.top && y < it->rect.bottom) return &*it;
    }
    return nullptr;
}

void SettingsWindow::paint() {
    if (!handle) return;
    layoutWindow();
    ID2D1DeviceContext* context = surface.begin();
    if (!context) return;
    const double now = nowSeconds();
    if (owner != context) {
        owner = context;
        brush.Reset();
        preview.Reset();
        previewFilter.Reset();
        avatar.Reset();
        avatarFor = nullptr;
        steamFill.Reset();
        rustFill.Reset();
    }
    if (!brush) context->CreateSolidColorBrush(D2D1::ColorF(0, 1), &brush);
    if (!dashed) {
        const float dashes[] = {3, 3};
        gfx::d2d()->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_LINE_JOIN_MITER, 10,
                                                                  D2D1_DASH_STYLE_CUSTOM),
                                      dashes, 2, &dashed);
        gfx::d2d()->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND),
                                      nullptr, 0, &roundStroke);
    }
    if (!preview) {
        preview = gfx::bitmap(context, gfx::decode(assets::embedded(assets::Preview)));
        if (preview) {
            context->CreateEffect(CLSID_D2D1ColorMatrix, &previewFilter);
            previewFilter->SetInput(0, preview.Get());
        }
    }
    const Profile* profile = view.live.account.get();
    if (profile != avatarFor) {
        avatarFor = profile;
        avatar = profile && !profile->avatar.empty() ? gfx::bitmap(context, gfx::circleCrop(gfx::decode(profile->avatar))) : nullptr;
    }
    context->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    context->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale));
    regions.clear();

    const auto colour = [&](D2D1_COLOR_F c) {
        brush->SetColor(c);
        return brush.Get();
    };
    const auto rect = [](float l, float t, float r, float b) { return D2D1_RECT_F{l, t, r, b}; };
    const auto text = [&](const std::wstring& value, float size, DWRITE_FONT_WEIGHT weight, float x, float top, float lineHeight, D2D1_COLOR_F c,
                          float maxWidth = 4096, bool alignRight = false, bool tabular = false) {
        auto format = gfx::font(L"Segoe UI", size, weight);
        auto layout = gfx::layout(format.Get(), value, maxWidth);
        if (maxWidth < 4096) {
            DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            ComPtr<IDWriteInlineObject> ellipsis;
            gfx::dwrite()->CreateEllipsisTrimmingSign(format.Get(), &ellipsis);
            layout->SetTrimming(&trimming, ellipsis.Get());
        }
        if (tabular) {
            ComPtr<IDWriteTypography> typography;
            gfx::dwrite()->CreateTypography(&typography);
            typography->AddFontFeature({DWRITE_FONT_FEATURE_TAG_TABULAR_FIGURES, 1});
            layout->SetTypography(typography.Get(), {0, static_cast<UINT32>(value.size())});
        }
        DWRITE_TEXT_METRICS metrics{};
        layout->GetMetrics(&metrics);
        DWRITE_LINE_METRICS line{};
        UINT32 count = 0;
        layout->GetLineMetrics(&line, 1, &count);
        const float width = std::min(metrics.widthIncludingTrailingWhitespace, maxWidth);
        const float left = alignRight ? x - width : x;
        context->DrawTextLayout({left, top + (lineHeight - line.height) / 2}, layout.Get(), colour(c), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        return width;
    };
    const auto measure = [&](const std::wstring& value, float size, DWRITE_FONT_WEIGHT weight) {
        auto layout = gfx::layout(gfx::font(L"Segoe UI", size, weight).Get(), value);
        DWRITE_TEXT_METRICS metrics{};
        layout->GetMetrics(&metrics);
        return metrics.widthIncludingTrailingWhitespace;
    };
    const auto add = [&](Part part, int index, D2D1_RECT_F r) { regions.push_back({part, index, {r.left * scale, r.top * scale, r.right * scale, r.bottom * scale}}); };
    const auto hovering = [&](Part part, int index = -1) { return hoverPart == part && (index < 0 || hoverIndex == index); };

    context->FillRoundedRectangle({rect(0, 0, WIDTH, contentHeight), 26, 26}, colour(BASE));
    context->DrawRoundedRectangle({rect(0.5f, 0.5f, WIDTH - 0.5f, contentHeight - 0.5f), 25.5f, 25.5f}, colour(EDGE), 1);
    ComPtr<ID2D1RoundedRectangleGeometry> windowShape;
    gfx::d2d()->CreateRoundedRectangleGeometry({rect(1, 1, WIDTH - 1, contentHeight - 1), 25, 25}, &windowShape);
    context->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), windowShape.Get()), nullptr);

    add(Part::Title, -1, rect(0, 0, WIDTH, 49));
    text(L"Hazmap", 13, DWRITE_FONT_WEIGHT_SEMI_BOLD, 21, 1, 48, TEXT);
    const D2D1_POINT_2F closeCentre{WIDTH - 1 - 10 - 15, 25};
    context->FillEllipse(D2D1::Ellipse(closeCentre, 15, 15), colour(hovering(Part::Close) ? LINE : PANEL));
    {
        const float w = measure(L"✕", 11, DWRITE_FONT_WEIGHT_NORMAL);
        text(L"✕", 11, DWRITE_FONT_WEIGHT_NORMAL, closeCentre.x - w / 2, closeCentre.y - 8, 16, TEXT);
    }
    add(Part::Close, -1, rect(closeCentre.x - 15, closeCentre.y - 15, closeCentre.x + 15, closeCentre.y + 15));
    paintStepDots(context, now);

    if (page != Page::Main) {
        paintSignIn(context, now);
    } else {
        const float fade = std::clamp(pageIn.value(now), 0.0f, 1.0f);
        context->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), fade), nullptr);
        const float left = 19;
        const float right = WIDTH - 19;
        float y = 51;
        const auto label = [&](const std::wstring& name, const std::wstring& value) {
            text(name, 12, DWRITE_FONT_WEIGHT_NORMAL, left + 2, y, 16.8f, DIM);
            if (!value.empty()) text(value, 12, DWRITE_FONT_WEIGHT_MEDIUM, right - 2, y, 16.8f, TEXT, 4096, true, true);
            y += 16.8f + 9;
        };

        const auto& servers = view.live.servers;
        const ServerEntry* current = nullptr;
        for (const ServerEntry& server : servers) {
            if (server.id == view.live.currentServer) current = &server;
        }
        label(L"Server", servers.size() > 1 ? std::to_wstring(servers.size()) + L" paired" : L"");
        const float listVisible = std::min(listContent, LIST_MAX) * listHeight.value(now);
        const float serverTop = y;
        context->FillRoundedRectangle({rect(left, y, right, y + 42 + listVisible), 14, 14}, colour(PANEL));
        context->FillEllipse(D2D1::Ellipse({left + 18, y + 21}, 7, 7), colour(gfx::rgba(93, 111, 53, 0.25f)));
        context->FillEllipse(D2D1::Ellipse({left + 18, y + 21}, 4, 4), colour(ACCENT));
        {
            const std::wstring name = current ? widen(current->name) : servers.empty() ? L"No servers paired yet" : widen(servers.front().name);
            const bool none = servers.empty();
            text(name, 13, none ? DWRITE_FONT_WEIGHT_NORMAL : DWRITE_FONT_WEIGHT_MEDIUM, left + 32, y, 42, none ? DIM : TEXT, right - 14 - 12 - 10 - (left + 32));
            const float turn = chevron.value(now) * 180;
            context->SetTransform(D2D1::Matrix3x2F::Rotation(turn, {6, 6}) * D2D1::Matrix3x2F::Translation(right - 14 - 12, y + 15) *
                                  D2D1::Matrix3x2F::Scale(scale, scale));
            context->DrawGeometry(path("chevron", CHEVRON), colour(DIM), 1.6f, roundStroke.Get());
            context->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale));
        }
        add(Part::ServerHead, -1, rect(left, y, right, y + 42));
        if (listVisible > 0.5f) {
            const float listTop = y + 42;
            context->PushAxisAlignedClip(rect(left, listTop, right, listTop + listVisible), D2D1_ANTIALIAS_MODE_ALIASED);
            float rowTop = listTop - listScroll;
            for (size_t i = 0; i < servers.size(); ++i, rowTop += ROW) {
                const bool on = &servers[i] == current;
                const bool hover = hovering(Part::ServerRow, static_cast<int>(i));
                if (hover) context->FillRectangle(rect(left, rowTop, right, rowTop + ROW), colour(gfx::rgba(0x25, 0x28, 0x28)));
                context->FillRectangle(rect(left, rowTop, right, rowTop + 1), colour(LINE));
                if (on) {
                    context->FillEllipse(D2D1::Ellipse({left + 14 + 9, rowTop + 19.5f}, 9, 9), colour(ACCENT));
                    context->SetTransform(D2D1::Matrix3x2F::Scale(11 / 12.0f, 11 / 12.0f) * D2D1::Matrix3x2F::Translation(left + 14 + 3.5f, rowTop + 14) *
                                          D2D1::Matrix3x2F::Scale(scale, scale));
                    context->DrawGeometry(path("check", CHECK), colour(TEXT), 1.8f, roundStroke.Get());
                    context->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale));
                }
                text(widen(servers[i].name), 13, DWRITE_FONT_WEIGHT_NORMAL, left + 14 + 18 + 10, rowTop + 1, ROW - 1,
                     on || hover ? TEXT : gfx::rgba(255, 255, 255, 0.75f), right - 14 - (left + 42));
                add(Part::ServerRow, static_cast<int>(i), rect(left, std::max(rowTop, listTop), right, std::min(rowTop + ROW, listTop + listVisible)));
            }
            context->FillRectangle(rect(left, rowTop, right, rowTop + 1), colour(LINE));
            text(L"Add a server in game:", 11.5f, DWRITE_FONT_WEIGHT_NORMAL, left + 14, rowTop + 11, 15.5f, DIM);
            text(L"Esc → Rust+ → Pair", 11.5f, DWRITE_FONT_WEIGHT_NORMAL, left + 14, rowTop + 11 + 15.5f, 15.5f, DIM);
            const float pairWidth = measure(L"Open Rust+", 11.5f, DWRITE_FONT_WEIGHT_NORMAL) + 20;
            const float pairTop = rowTop + 11 + 15.5f - 11.75f;
            const D2D1_RECT_F pair = rect(right - 14 - pairWidth, pairTop, right - 14, pairTop + 23.5f);
            context->FillRoundedRectangle({pair, 11.75f, 11.75f}, colour(hovering(Part::ServerPair) ? gfx::rgba(0x34, 0x38, 0x38) : LINE));
            text(L"Open Rust+", 11.5f, DWRITE_FONT_WEIGHT_NORMAL, pair.left + 10, pair.top + 4, 15.5f, TEXT);
            add(Part::ServerPair, -1, pair);
            context->PopAxisAlignedClip();
        }
        (void)serverTop;
        y += 42 + listVisible + 7;
        text(note, 11.5f, DWRITE_FONT_WEIGHT_NORMAL, left + 2, y, 16.1f, DIM, right - 60 - (left + 2));
        {
            const float help = linkHover[7].value(now);
            const float helpWidth = text(L"Help?", 11.5f, DWRITE_FONT_WEIGHT_NORMAL, right - 2, y, 16.1f, gfx::mix(DIM, TEXT, help), 4096, true);
            if (help > 0.001f) context->FillRectangle(rect(right - 2 - helpWidth, y + 14.2f, right - 2, y + 15.2f), colour({TEXT.r, TEXT.g, TEXT.b, help * 0.7f}));
            add(Part::Help, -1, rect(right - 2 - helpWidth - 6, y - 3, right + 2, y + 16.1f + 3));
        }
        y += 16.1f + 12;

        label(L"Position", std::to_wstring(view.screen.width) + L" × " + std::to_wstring(view.screen.height));
        const float factor = monitorScale();
        const float monitorWidth = right - left;
        const float monitorHeight = monitorWidth * view.screen.height / std::max(1, view.screen.width);
        const D2D1_RECT_F monitor = rect(left, y, right, y + monitorHeight);
        context->FillRoundedRectangle({monitor, 8, 8}, colour(PANEL));
        ComPtr<ID2D1RoundedRectangleGeometry> monitorShape;
        gfx::d2d()->CreateRoundedRectangleGeometry({monitor, 8, 8}, &monitorShape);
        context->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), monitorShape.Get(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::Matrix3x2F::Scale(scale, scale)),
                           nullptr);
        add(Part::Monitor, -1, monitor);
        {
            const float inset = view.screen.margin * factor;
            const float safeAlpha = safeOpacity.value(now);
            if (safeAlpha > 0.001f) {
                const float radius = std::max(5.0f, 8 - inset);
                context->DrawRoundedRectangle({rect(monitor.left + inset + 0.5f, monitor.top + inset + 0.5f, monitor.right - inset - 0.5f, monitor.bottom - inset - 0.5f),
                                               radius, radius},
                                              colour({LINE2.r, LINE2.g, LINE2.b, LINE2.a * safeAlpha}), 1, dashed.Get());
            }
            const float v = guideV.value(now);
            if (v > 0.001f) {
                const float gx = monitor.left + view.screen.width / 2.0f * factor;
                context->FillRectangle(rect(gx, monitor.top, gx + 1, monitor.bottom), colour({LINE2.r, LINE2.g, LINE2.b, LINE2.a * v}));
            }
            const float h = guideH.value(now);
            if (h > 0.001f) {
                const float gy = monitor.top + view.screen.height / 2.0f * factor;
                context->FillRectangle(rect(monitor.left, gy, monitor.right, gy + 1), colour({LINE2.r, LINE2.g, LINE2.b, LINE2.a * h}));
            }

            const float side = squareSide() * factor;
            const float sx = monitor.left + squareX.value(now) * factor;
            const float sy = monitor.top + squareY.value(now) * factor;
            const float lifted = (lift.value(now) - 1) / 0.06f;
            const float grow = lift.value(now);
            const D2D1_POINT_2F centre{sx + side / 2, sy + side / 2};
            context->SetTransform(D2D1::Matrix3x2F::Scale(grow, grow, centre) * D2D1::Matrix3x2F::Scale(scale, scale));
            const D2D1_RECT_F square = rect(sx, sy, sx + side, sy + side);
            const auto shadow = gfx::bitmap(context, gfx::roundedShadow(side * scale, side * scale, 5 * scale, (10 + 16 * lifted) * scale, 0.45f + 0.15f * lifted));
            if (shadow) {
                const auto size = shadow->GetSize();
                const float mx = (size.width / scale - side) / 2;
                const float offset = 3 + 7 * lifted;
                context->DrawBitmap(shadow.Get(), rect(sx - mx, sy - mx + offset, sx - mx + size.width / scale, sy - mx + offset + size.height / scale));
            }
            const D2D1_COLOR_F ring = gfx::mix(gfx::rgba(255, 255, 255, 0.12f), ACCENT, lifted);
            const float ringWidth = 1 + 0.5f * lifted;
            context->DrawRoundedRectangle({rect(sx - ringWidth / 2, sy - ringWidth / 2, sx + side + ringWidth / 2, sy + side + ringWidth / 2), 5 + ringWidth / 2, 5 + ringWidth / 2},
                                          colour(ring), ringWidth);
            ComPtr<ID2D1RoundedRectangleGeometry> squareShape;
            gfx::d2d()->CreateRoundedRectangleGeometry({square, 5, 5}, &squareShape);
            D2D1_MATRIX_3X2_F squareTransform;
            context->GetTransform(&squareTransform);
            context->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), squareShape.Get(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, squareTransform), nullptr);
            context->FillRectangle(square, colour(gfx::rgba(0x0b, 0x3b, 0x4a)));
            if (preview && previewFilter) {
                const auto size = preview->GetSize();
                const float drawWidth = side * 1.6f;
                const float drawHeight = drawWidth * size.height / size.width;
                const float imageScale = drawWidth / size.width;
                const float night = previewNight.value(now);
                previewFilter->SetValue(D2D1_COLORMATRIX_PROP_COLOR_MATRIX, gfx::nightMatrix(night));
                context->SetTransform(D2D1::Matrix3x2F::Scale(imageScale, imageScale) *
                                      D2D1::Matrix3x2F::Translation(centre.x - drawWidth / 2, centre.y - drawHeight / 2) * squareTransform);
                context->DrawImage(previewFilter.Get(), D2D1_INTERPOLATION_MODE_LINEAR);
                context->SetTransform(squareTransform);
            }
            const float dot = side * 0.18f;
            const D2D1_RECT_F faceBox = rect(centre.x - dot / 2, centre.y - dot / 2, centre.x + dot / 2, centre.y + dot / 2);
            context->FillEllipse(D2D1::Ellipse(centre, dot / 2, dot / 2), colour(gfx::rgba(0x8f, 0xb1, 0xd9)));
            ComPtr<ID2D1EllipseGeometry> faceShape;
            gfx::d2d()->CreateEllipseGeometry(D2D1::Ellipse(centre, dot / 2, dot / 2), &faceShape);
            context->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), faceShape.Get(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, squareTransform), nullptr);
            context->FillEllipse(D2D1::Ellipse({faceBox.left + dot * 0.5f, faceBox.top + dot * 1.1f}, dot * 0.584f, dot * 0.584f), colour(gfx::rgba(0x3f, 0x6f, 0xb6)));
            context->FillEllipse(D2D1::Ellipse({faceBox.left + dot * 0.5f, faceBox.top + dot * 0.38f}, dot * 0.177f, dot * 0.177f), colour(gfx::rgba(0xe9, 0xc2, 0x9a)));
            context->PopLayer();
            context->DrawEllipse(D2D1::Ellipse(centre, dot / 2 - 0.5f, dot / 2 - 0.5f), colour(TEXT), 1);
            context->PopLayer();
            context->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale));
            add(Part::Square, -1, square);
        }
        context->PopLayer();
        y += monitorHeight + 8;
        text(L"Drag the map · snaps to the corners", 11.5f, DWRITE_FONT_WEIGHT_NORMAL, left + 2, y, 16.1f, DIM);
        text(std::to_wstring(static_cast<int>(std::lround(stateX))) + L", " + std::to_wstring(static_cast<int>(std::lround(stateY))), 11.5f, DWRITE_FONT_WEIGHT_NORMAL,
             right - 2, y, 16.1f, DIM, 4096, true);
        y += 16.1f + 22;

        const auto drawSlider = [&](int index, float fraction, bool round) {
            const float middle = y + 12;
            if (round) {
                context->DrawEllipse(D2D1::Ellipse({left + 7, middle}, 3.25f, 3.25f), colour(DIM), 1.5f);
                context->DrawEllipse(D2D1::Ellipse({right - 7, middle}, 6.25f, 6.25f), colour(DIM), 1.5f);
            } else {
                context->DrawRoundedRectangle({rect(left + 3 + 0.75f, middle - 4 + 0.75f, left + 11 - 0.75f, middle + 4 - 0.75f), 3, 3}, colour(DIM), 1.5f);
                context->DrawRoundedRectangle({rect(right - 14 + 0.75f, middle - 7 + 0.75f, right - 0.75f, middle + 7 - 0.75f), 3, 3}, colour(DIM), 1.5f);
            }
            const float trackLeft = left + 14 + 12;
            const float trackRight = right - 14 - 12;
            const float split = trackLeft + (trackRight - trackLeft) * fraction;
            context->FillRoundedRectangle({rect(trackLeft, middle - 3, trackRight, middle + 3), 3, 3}, colour(LINE));
            ComPtr<ID2D1RoundedRectangleGeometry> track;
            gfx::d2d()->CreateRoundedRectangleGeometry({rect(trackLeft, middle - 3, trackRight, middle + 3), 3, 3}, &track);
            context->PushAxisAlignedClip(rect(trackLeft, middle - 3, split, middle + 3), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            context->FillGeometry(track.Get(), colour(ACCENT));
            context->PopAxisAlignedClip();
            const float thumbX = trackLeft + 9 + (trackRight - trackLeft - 18) * fraction;
            const float ringSize = thumbRing[index].value(now);
            const float grow = thumbScale[index].value(now);
            context->SetTransform(D2D1::Matrix3x2F::Scale(grow, grow, {thumbX, middle}) * D2D1::Matrix3x2F::Scale(scale, scale));
            if (ringSize > 0.01f) context->FillEllipse(D2D1::Ellipse({thumbX, middle}, 9 + ringSize, 9 + ringSize), colour(gfx::rgba(93, 111, 53, 0.35f)));
            const auto thumbShadow = gfx::bitmap(context, gfx::roundedShadow(18 * scale, 18 * scale, 9 * scale, 3 * scale, 0.45f));
            if (thumbShadow) {
                const auto size = thumbShadow->GetSize();
                const float m = (size.width / scale - 18) / 2;
                context->DrawBitmap(thumbShadow.Get(), rect(thumbX - 9 - m, middle - 9 - m + 1, thumbX - 9 - m + size.width / scale, middle - 9 - m + 1 + size.height / scale));
            }
            context->FillEllipse(D2D1::Ellipse({thumbX, middle}, 9, 9), colour(TEXT));
            context->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale));
            add(Part::Slider, index, rect(trackLeft, y, trackRight, y + 24));
            y += 24 + 22;
        };

        label(L"Size", std::to_wstring(stateSize) + L" px");
        drawSlider(0, (stateSize - store::SMALLEST_SIZE) / static_cast<float>(store::LARGEST_SIZE - store::SMALLEST_SIZE), false);

        label(L"Player icons", std::to_wstring(statePlayers) + L"%");
        drawSlider(1, (statePlayers - store::SMALLEST_PLAYERS) / static_cast<float>(store::LARGEST_PLAYERS - store::SMALLEST_PLAYERS), true);

        label(L"Colours", L"");
        {
            const D2D1_RECT_F seg = rect(left, y, right, y + 42);
            context->FillRoundedRectangle({seg, 21, 21}, colour(PANEL));
            const float cell = (right - left - 8) / 3;
            const float pillX = left + 4 + cell * pill.value(now);
            context->FillRoundedRectangle({rect(pillX, y + 4, pillX + cell, y + 38), 17, 17}, colour(ACCENT));
            const wchar_t* names[] = {L"Auto", L"Day", L"Night"};
            for (int i = 0; i < 3; ++i) {
                const float cellLeft = left + 4 + cell * i;
                const bool hover = hovering(Part::Colour, i);
                const D2D1_COLOR_F c = gfx::mix(gfx::rgba(255, 255, 255, 0.6f), TEXT, std::max(segText[i].value(now), hover ? 1.0f : 0.0f));
                const float textWidth = measure(names[i], 12.5f, DWRITE_FONT_WEIGHT_MEDIUM);
                const float total = 14 + 6 + textWidth;
                const float startX = cellLeft + (cell - total) / 2;
                const float iconTop = y + 4 + 10;
                context->SetTransform(D2D1::Matrix3x2F::Scale(14 / 24.0f, 14 / 24.0f) * D2D1::Matrix3x2F::Translation(startX, iconTop) * D2D1::Matrix3x2F::Scale(scale, scale));
                if (i == 0) {
                    context->DrawEllipse(D2D1::Ellipse({12, 12}, 8, 8), colour(c), 2);
                    context->FillGeometry(path("auto", AUTO_HALF), colour(c));
                } else if (i == 1) {
                    context->FillEllipse(D2D1::Ellipse({12, 12}, 4, 4), colour(c));
                    context->DrawGeometry(path("sun", SUN_DOT), colour(c), 2, roundStroke.Get());
                } else {
                    context->FillGeometry(path("moon", MOON), colour(c));
                }
                context->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale));
                text(names[i], 12.5f, DWRITE_FONT_WEIGHT_MEDIUM, startX + 20, y + 4, 34, c);
                add(Part::Colour, i, rect(cellLeft, y + 4, cellLeft + cell, y + 38));
            }
        }
        y += 42 + 22;

        {
            const wchar_t* names[] = {L"Open with Rust", L"Clock", L"Player count", L"Focus"};
            const char* keys[] = {"withrust", "clock", "count", "focus"};
            const char* shapes[] = {POWER, CLOCK, PEOPLE, FOCUS};
            int hovered = -1;
            for (int i = 0; i < 4; ++i) {
                if (hovering(Part::Option, i)) hovered = i;
            }
            if (hovered < 0) {
                text(L"Options", 12, DWRITE_FONT_WEIGHT_NORMAL, left + 2, y, 34, DIM);
            } else {
                const float x = left + 2 + text(names[hovered], 12, DWRITE_FONT_WEIGHT_NORMAL, left + 2, y, 34, TEXT) + 6;
                text(optionOn[hovered].target() > 0.5f ? L"On" : L"Off", 12, DWRITE_FONT_WEIGHT_NORMAL, x, y, 34, DIM);
            }
            for (int i = 0; i < 4; ++i) {
                const D2D1_POINT_2F centre{right - 17 - (3 - i) * 40.0f, y + 17};
                const float lit = optionOn[i].value(now);
                const bool hover = hovering(Part::Option, i);
                const D2D1_COLOR_F off = hover ? gfx::rgba(0x25, 0x28, 0x28) : PANEL;
                context->FillEllipse(D2D1::Ellipse(centre, 17, 17), colour(gfx::mix(off, ACCENT, lit)));
                const D2D1_COLOR_F ink = gfx::mix(gfx::rgba(255, 255, 255, hover ? 0.75f : 0.45f), TEXT, lit);
                context->SetTransform(D2D1::Matrix3x2F::Scale(15 / 24.0f, 15 / 24.0f) * D2D1::Matrix3x2F::Translation(centre.x - 7.5f, centre.y - 7.5f) *
                                      D2D1::Matrix3x2F::Scale(scale, scale));
                context->DrawGeometry(path(keys[i], shapes[i]), colour(ink), 2, roundStroke.Get());
                context->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale));
                add(Part::Option, i, rect(centre.x - 17, y, centre.x + 17, y + 34));
            }
        }
        y += 34 + 16;

        {
            const D2D1_RECT_F account = rect(1, y, WIDTH - 1, y + 44);
            context->PushAxisAlignedClip(account, D2D1_ANTIALIAS_MODE_ALIASED);
            const auto link = [&](const std::wstring& value, float rightEdge, D2D1_COLOR_F base, Part part, int slot, float top) {
                const float w = measure(value, 12, DWRITE_FONT_WEIGHT_NORMAL) + 16;
                const D2D1_RECT_F r = rect(rightEdge - w, top + 22 - 12, rightEdge, top + 22 + 12);
                const float hover = linkHover[slot].value(now);
                if (hover > 0.001f) context->FillRoundedRectangle({r, 12, 12}, colour({PANEL.r, PANEL.g, PANEL.b, hover}));
                text(value, 12, DWRITE_FONT_WEIGHT_NORMAL, r.left + 8, r.top, 24, gfx::mix(base, TEXT, hover));
                if (part != Part::None) add(part, -1, r);
                return r.left;
            };
            const float contentRight = WIDTH - 1 - 10;
            const auto faceOpacity = [](float offset) { return std::clamp(1 - std::abs(offset), 0.0f, 1.0f); };

            const float mainOffset = faceMain.value(now);
            if (faceOpacity(mainOffset) > 0.001f) {
                const float top = y + mainOffset * 44;
                context->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), faceOpacity(mainOffset)),
                                   nullptr);
                float x = 19;
                context->FillEllipse(D2D1::Ellipse({x + 9, top + 22}, 9, 9), colour(PANEL));
                if (avatar) context->DrawBitmap(avatar.Get(), rect(x, top + 13, x + 18, top + 31));
                x += 18 + 8;
                const std::wstring name = view.live.account && !view.live.account->name.empty() ? widen(view.live.account->name) : L"Steam account";
                x += text(name, 12, DWRITE_FONT_WEIGHT_NORMAL, x, top, 44, TEXT, 220) + 8;
                text(L"· Steam", 12, DWRITE_FONT_WEIGHT_NORMAL, x, top, 44, DIM);
                const D2D1_POINT_2F centre{contentRight - 15, top + 22};
                const float hover = linkHover[0].value(now);
                if (hover > 0.001f) context->FillEllipse(D2D1::Ellipse(centre, 15, 15), colour(gfx::rgba(255, 107, 94, 0.12f * hover)));
                context->SetTransform(D2D1::Matrix3x2F::Scale(16 / 24.0f, 16 / 24.0f) * D2D1::Matrix3x2F::Translation(centre.x - 8, centre.y - 8) *
                                      D2D1::Matrix3x2F::Scale(scale, scale));
                context->DrawGeometry(path("logout", LOGOUT), colour(RED), 2, roundStroke.Get());
                context->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale));
                if (face == AccountFace::In) add(Part::Logout, -1, rect(centre.x - 15, centre.y - 15, centre.x + 15, centre.y + 15));
                context->PopLayer();
            }
            const float confirmOffset = faceConfirm.value(now);
            if (faceOpacity(confirmOffset) > 0.001f) {
                const float top = y + confirmOffset * 44;
                context->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), faceOpacity(confirmOffset)),
                                   nullptr);
                float x = 19;
                x += text(L"Log out and reset Hazmap?", 12, DWRITE_FONT_WEIGHT_NORMAL, x, top, 44, TEXT) + 8;
                text(L"Setup starts over", 12, DWRITE_FONT_WEIGHT_NORMAL, x, top, 44, DIM);
                const float removeLeft = link(L"Log out", contentRight, RED, face == AccountFace::Confirm ? Part::Remove : Part::None, 2, top);
                link(L"Cancel", removeLeft - 8, DIM, face == AccountFace::Confirm ? Part::Cancel : Part::None, 1, top);
                context->PopLayer();
            }
            const float outOffset = faceOut.value(now);
            if (faceOpacity(outOffset) > 0.001f) {
                const float top = y + outOffset * 44;
                context->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), faceOpacity(outOffset)),
                                   nullptr);
                text(L"No account saved", 12, DWRITE_FONT_WEIGHT_NORMAL, 19, top, 44, DIM);
                link(L"Sign in with Steam", contentRight, DIM, face == AccountFace::Out ? Part::SignIn : Part::None, 3, top);
                context->PopLayer();
            }
            context->PopAxisAlignedClip();
        }
        context->PopLayer();
    }
    context->PopLayer();
    context->SetTransform(D2D1::Matrix3x2F::Identity());
    if (!surface.end()) {
        owner = nullptr;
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

void SettingsWindow::pressed(Part part, int index) {
    const double now = nowSeconds();
    switch (part) {
    case Part::Close:
        close();
        break;
    case Part::ServerHead:
        listOpen = !listOpen;
        listHeight.set(listOpen ? 1.0f : 0.0f, now, 0.3f, ease::slide);
        chevron.set(listOpen ? 1.0f : 0.0f, now, 0.25f, ease::bounce);
        if (listOpen && onRefresh) onRefresh();
        break;
    case Part::ServerRow: {
        listOpen = false;
        listHeight.set(0, now, 0.3f, ease::slide);
        chevron.set(0, now, 0.25f, ease::bounce);
        if (index < 0 || index >= static_cast<int>(view.live.servers.size())) break;
        const ServerEntry& server = view.live.servers[index];
        if (server.id == view.live.currentServer) break;
        switchingTo = server.id;
        view.live.currentServer = server.id;
        note = L"Switching the map to " + widen(server.name) + L"…";
        if (onServer) onServer(server.id);
        break;
    }
    case Part::ServerPair:
        if (onPair) onPair();
        break;
    case Part::Help:
        if (onHelp) onHelp();
        break;
    case Part::Colour: {
        const Colours next = static_cast<Colours>(index);
        if (onColours) onColours(next);
        break;
    }
    case Part::Option:
        if (onOption) onOption(index);
        break;
    case Part::Logout:
        setFace(AccountFace::Confirm);
        break;
    case Part::Cancel:
        setFace(AccountFace::In);
        break;
    case Part::Remove:
        setFace(AccountFace::Out);
        if (onSignOut) onSignOut();
        break;
    case Part::SignIn:
    case Part::OpenAgain:
        if (onSignIn) onSignIn();
        break;
    case Part::Agree:
        agreed = !agreed;
        agreeTick.set(agreed ? 1.0f : 0.0f, now, 0.25f, ease::springHigh);
        goEnabled.set(agreed ? 1.0f : 0.0f, now, 0.2f, ease::standard);
        break;
    case Part::Go:
        if (!agreed) break;
        if (page == Page::Topmost) {
            if (onInstallTopmost) onInstallTopmost();
        } else if (onSignIn) {
            onSignIn();
        }
        break;
    case Part::Skip:
        if (onSkipTopmost) onSkipTopmost();
        break;
    case Part::Continue:
        if (onContinueInstalled) onContinueInstalled();
        break;
    case Part::StopWaiting:
        if (onCancelSignIn) onCancelSignIn();
        break;
    default:
        break;
    }
    schedule();
}

LRESULT CALLBACK SettingsWindow::proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (instance && instance->handle == window) return instance->handle_message(message, wparam, lparam);
    return DefWindowProcW(window, message, wparam, lparam);
}

LRESULT SettingsWindow::handle_message(UINT message, WPARAM wparam, LPARAM lparam) {
    const auto point = [&] { return D2D1_POINT_2F{static_cast<float>(GET_X_LPARAM(lparam)), static_cast<float>(GET_Y_LPARAM(lparam))}; };
    const auto sliderFraction = [&](float x) {
        const float trackLeft = (19 + 14 + 12 + 9) * scale;
        const float trackRight = (WIDTH - 19 - 14 - 12 - 9) * scale;
        return std::clamp((x - trackLeft) / (trackRight - trackLeft), 0.0f, 1.0f);
    };
    const auto sliderValue = [&](float x) {
        return store::cleanSize(static_cast<int>(std::lround(store::SMALLEST_SIZE + sliderFraction(x) * (store::LARGEST_SIZE - store::SMALLEST_SIZE))));
    };
    const auto applyPlayers = [&](float x) {
        const int percent = store::cleanPlayers(static_cast<int>(std::lround(store::SMALLEST_PLAYERS + sliderFraction(x) * (store::LARGEST_PLAYERS - store::SMALLEST_PLAYERS))));
        if (percent == statePlayers) return;
        statePlayers = percent;
        if (onPlayers) onPlayers(statePlayers);
        schedule();
    };

    const auto applySize = [&](int size) {
        if (size == stateSize) return;
        const float oldSide = squareSide();
        const bool onRight = stateX + oldSide / 2 > view.screen.width / 2.0f;
        const bool onBottom = stateY + oldSide / 2 > view.screen.height / 2.0f;
        const float gapRight = view.screen.width - (stateX + oldSide);
        const float gapBottom = view.screen.height - (stateY + oldSide);
        stateSize = size;
        if (onRight) stateX = view.screen.width - squareSide() - gapRight;
        if (onBottom) stateY = view.screen.height - squareSide() - gapBottom;
        keepInside();
        squareX.jump(stateX);
        squareY.jump(stateY);
        if (onSize) onSize(stateSize, static_cast<int>(std::lround(stateX)), static_cast<int>(std::lround(stateY)));
        schedule();
    };
    const auto slideTo = [&](float x) {
        if (slider == 1) applyPlayers(x);
        else applySize(sliderValue(x));
    };
    switch (message) {
    case WM_TIMER:
        if (wparam == FRAME_TIMER) {
            paint();
            if (!animating(nowSeconds()) && !dragging && !sliding) {
                KillTimer(handle, FRAME_TIMER);
                timerOn = false;
            }
        } else if (wparam == SEND_TIMER) {
            sendPosition(true);
        }
        return 0;
    case WM_NCHITTEST: {
        POINT p{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        ScreenToClient(handle, &p);
        Region* region = hitTest(static_cast<float>(p.x), static_cast<float>(p.y));
        if (region && region->part == Part::Title) return HTCAPTION;
        return HTCLIENT;
    }
    case WM_MOVING:
    case WM_MOVE: {
        RECT r;
        GetWindowRect(handle, &r);
        windowX = r.left;
        windowY = r.top;
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (!tracking) {
            TRACKMOUSEEVENT track{sizeof track, TME_LEAVE, handle, 0};
            TrackMouseEvent(&track);
            tracking = true;
        }
        const auto p = point();
        if (dragging) {
            const float factor = monitorScale() * scale;
            float x = dragFromX + (p.x - dragStartX) / factor;
            float yy = dragFromY + (p.y - dragStartY) / factor;
            std::string kind;
            snapTo(x, yy, kind);
            const double now = nowSeconds();
            guideV.set(kind.find('v') != std::string::npos ? 1.0f : 0.0f, now, 0.12f, ease::standard);
            guideH.set(kind.find('h') != std::string::npos ? 1.0f : 0.0f, now, 0.12f, ease::standard);
            if (kind != snapped) snapUntil = now + 0.17;
            snapped = kind;
            stateX = x;
            stateY = yy;
            keepInside();
            if (now < snapUntil) {
                squareX.set(stateX, now, 0.16f, ease::snap);
                squareY.set(stateY, now, 0.16f, ease::snap);
            } else {
                squareX.jump(stateX);
                squareY.jump(stateY);
            }
            sendPosition(false);
            schedule();
            return 0;
        }
        if (sliding) {
            slideTo(p.x);
            return 0;
        }
        Region* region = hitTest(p.x, p.y);
        const Part part = region ? region->part : Part::None;
        const int index = region ? region->index : -1;
        if (part != hoverPart || index != hoverIndex) {
            const double now = nowSeconds();
            const auto linkSlot = [](Part p) { return p == Part::Logout ? 0 : p == Part::Cancel ? 1 : p == Part::Remove ? 2 : p == Part::SignIn ? 3 : p == Part::OpenAgain ? 4 : p == Part::StopWaiting ? 5 : p == Part::Skip ? 6 : p == Part::Help ? 7 : -1; };
            const int before = linkSlot(hoverPart);
            const int after = linkSlot(part);
            if (before >= 0) linkHover[before].set(0, now, 0.15f, ease::standard);
            if (after >= 0) linkHover[after].set(1, now, 0.15f, ease::standard);
            for (int i = 0; i < 2; ++i) {
                const bool was = hoverPart == Part::Slider && hoverIndex == i;
                const bool is = part == Part::Slider && index == i;
                if (was != is) thumbRing[i].set(is ? 5.0f : 0.0f, now, 0.15f, ease::standard);
            }
            hoverPart = part;
            hoverIndex = index;
            schedule();
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        tracking = false;
        if (!dragging && !sliding) {
            const double now = nowSeconds();
            for (Tween& tween : linkHover) tween.set(0, now, 0.15f, ease::standard);
            for (Tween& tween : thumbRing) tween.set(0, now, 0.15f, ease::standard);
            hoverPart = Part::None;
            hoverIndex = -1;
            schedule();
        }
        return 0;
    case WM_SETCURSOR: {
        if (LOWORD(lparam) != HTCLIENT) break;
        LPCWSTR shape = IDC_ARROW;
        if (dragging) shape = IDC_SIZEALL;
        else if (hoverPart == Part::Square) shape = IDC_SIZEALL;
        else if (hoverPart == Part::Go && !agreed) shape = IDC_ARROW;
        else if (hoverPart != Part::None && hoverPart != Part::Title && hoverPart != Part::Monitor && hoverPart != Part::Terms) shape = IDC_HAND;
        SetCursor(LoadCursorW(nullptr, shape));
        return TRUE;
    }
    case WM_LBUTTONDOWN: {
        const auto p = point();
        Region* region = hitTest(p.x, p.y);
        SetCapture(handle);
        if (!region) return 0;
        const double now = nowSeconds();
        if (region->part == Part::Square) {
            dragging = true;
            dragStartX = p.x;
            dragStartY = p.y;
            dragFromX = stateX;
            dragFromY = stateY;
            snapped.clear();
            lift.set(1.06f, now, 0.2f, ease::lift);
            safeOpacity.set(1, now, 0.15f, ease::standard);
            schedule();
        } else if (region->part == Part::Slider) {
            sliding = true;
            slider = region->index == 1 ? 1 : 0;
            thumbRing[slider].set(7, now, 0.15f, ease::standard);
            thumbScale[slider].set(1.08f, now, 0.15f, ease::standard);
            slideTo(p.x);
            schedule();
        } else {
            pressedPart = region->part;
            pressedIndex = region->index;
            if ((pressedPart == Part::Go && agreed) || pressedPart == Part::Continue) {
                goScale.set(0.98f, now, 0.1f, ease::out);
                schedule();
            }
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        const auto p = point();
        const double now = nowSeconds();
        const bool wasDragging = dragging;
        const bool wasSliding = sliding;
        dragging = false;
        sliding = false;
        ReleaseCapture();
        if (wasDragging) {
            lift.set(1, now, 0.2f, ease::lift);
            safeOpacity.set(0, now, 0.15f, ease::standard);
            guideV.set(0, now, 0.12f, ease::standard);
            guideH.set(0, now, 0.12f, ease::standard);
            sendPosition(true);
        }
        if (wasSliding) {
            thumbRing[slider].set(hoverPart == Part::Slider && hoverIndex == slider ? 5.0f : 0.0f, now, 0.15f, ease::standard);
            thumbScale[slider].set(1, now, 0.15f, ease::standard);
        }
        Region* region = hitTest(p.x, p.y);
        if (pressedPart != Part::None && region && region->part == pressedPart && region->index == pressedIndex) pressed(pressedPart, pressedIndex);
        pressedPart = Part::None;
        goScale.set(1, now, 0.1f, ease::out);
        schedule();
        return 0;
    }
    case WM_CAPTURECHANGED:
        if (dragging || sliding) {
            const double now = nowSeconds();
            if (dragging) sendPosition(true);
            dragging = false;
            sliding = false;
            lift.set(1, now, 0.2f, ease::lift);
            safeOpacity.set(0, now, 0.15f, ease::standard);
            guideV.set(0, now, 0.12f, ease::standard);
            guideH.set(0, now, 0.12f, ease::standard);
            for (Tween& tween : thumbScale) tween.set(1, now, 0.15f, ease::standard);
            schedule();
        }
        return 0;
    case WM_MOUSEWHEEL:
        if (page == Page::SignIn || page == Page::Topmost) {
            POINT p{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
            ScreenToClient(handle, &p);
            const float x = p.x / scale, y = p.y / scale;
            if (x >= termsBox.left && x < termsBox.right && y >= termsBox.top && y < termsBox.bottom) {
                termsScroll -= GET_WHEEL_DELTA_WPARAM(wparam) / 120.0f * 40;
                schedule();
            }
            return 0;
        }
        if (listOpen && listContent > LIST_MAX) {
            listScroll = std::clamp(listScroll - GET_WHEEL_DELTA_WPARAM(wparam) / 120.0f * 40, 0.0f, listContent - LIST_MAX);
            schedule();
        }
        return 0;
    case WM_KEYDOWN:
        if (wparam == VK_ESCAPE) close();
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wparam) == WA_INACTIVE && (dragging || sliding)) ReleaseCapture();
        return 0;
    case WM_DESTROY:
        handle = nullptr;
        timerOn = false;
        if (onClosed) onClosed();
        owner = nullptr;
        regions.clear();
        brush.Reset();
        preview.Reset();
        previewFilter.Reset();
        avatar.Reset();
        surface.reset();
        return 0;
    default:
        break;
    }
    return DefWindowProcW(handle, message, wparam, lparam);
}
