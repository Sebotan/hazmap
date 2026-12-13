#include "settingsui.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr float WIDTH = 400;
constexpr float PAD = 22;
constexpr float TOP = 1 + 48 + 6;
constexpr float TILE = 64;
constexpr float TERMS_MAX = 176;
constexpr float TOP_TERMS_MAX = 132;
constexpr float ISO = 140;
constexpr float TERMS_TEXT = WIDTH - 2 * PAD - 32 - 16 - 10;
constexpr float SUB_WIDTH = WIDTH - 2 * PAD - 24;
constexpr float CARD_TEXT = WIDTH - 2 * PAD - 28 - 30 - 12;
constexpr float LIST_ROW = 38;
constexpr double STEP_TIME = 0.55;

const D2D1_COLOR_F PANEL = gfx::rgba(0x1d, 0x1f, 0x1f);
const D2D1_COLOR_F LINE = gfx::rgba(0x2a, 0x2d, 0x2d);
const D2D1_COLOR_F TEXT = gfx::rgba(255, 255, 255);
const D2D1_COLOR_F DIM = gfx::rgba(255, 255, 255, 0.5f);
const D2D1_COLOR_F FAINT = gfx::rgba(255, 255, 255, 0.32f);
const D2D1_COLOR_F ACCENT = gfx::rgba(0x5d, 0x6f, 0x35);
const D2D1_COLOR_F ACCENT_HIGH = gfx::rgba(0x6f, 0x84, 0x41);
const D2D1_COLOR_F STEAM_TOP = gfx::rgba(0x2a, 0x47, 0x5e);
const D2D1_COLOR_F STEAM_BOTTOM = gfx::rgba(0x1b, 0x28, 0x38);
const D2D1_COLOR_F PIN = gfx::rgba(0xce, 0x42, 0x2b);
const D2D1_COLOR_F RED = gfx::rgba(255, 107, 94);

constexpr Ease EASE_IN_OUT{0.42f, 0, 0.58f, 1};

constexpr char STEAM[] =
    "M11.979 0C5.678 0 .511 4.86.022 11.037l6.432 2.658c.545-.371 1.203-.59 1.912-.59.063 0 .125.004.188.006l2.861-4.142V8.91c0-2.495 2.028-4.524 "
    "4.524-4.524 2.494 0 4.524 2.031 4.524 4.527s-2.03 4.525-4.524 4.525h-.105l-4.076 2.911c0 .052.004.105.004.159 0 1.875-1.515 3.396-3.39 "
    "3.396-1.635 0-3.016-1.173-3.331-2.727L.436 15.27C1.862 20.307 6.486 24 11.979 24c6.627 0 11.999-5.373 11.999-12S18.605 0 11.979 0zM7.54 "
    "18.21l-1.473-.61c.262.543.714.999 1.314 1.25 1.297.539 2.793-.076 3.332-1.375.263-.63.264-1.319.005-1.949s-.75-1.121-1.377-1.383c-.624-.26-1.29-.249-1.878-.03l1.523.63c.956.4 "
    "1.409 1.5 1.009 2.455-.397.957-1.497 1.41-2.454 1.012H7.54zm11.415-9.303c0-1.662-1.353-3.015-3.015-3.015-1.665 0-3.015 1.353-3.015 3.015 0 "
    "1.665 1.35 3.015 3.015 3.015 1.663 0 3.015-1.35 3.015-3.015zm-5.273-.005c0-1.252 1.013-2.266 2.265-2.266 1.249 0 2.266 1.014 2.266 2.266 0 "
    "1.251-1.017 2.265-2.266 2.265-1.253 0-2.265-1.014-2.265-2.265z";
constexpr char FOLDED_MAP[] = "M3.5 6.2 8.6 4l6.8 2.4 5.1-2.2v13.6l-5.1 2.2-6.8-2.4-5.1 2.2Z";
constexpr char MAP_FOLDS[] = "M8.6 4v13.6M15.4 6.4v5";
constexpr char MAP_PIN[] = "M16.3 9.2a3.3 3.3 0 0 0-3.3 3.3c0 2.5 3.3 5.6 3.3 5.6s3.3-3.1 3.3-5.6a3.3 3.3 0 0 0-3.3-3.3Z";
constexpr char TICK[] = "M2.5 6.2 5 8.6l4.5-5";
constexpr char SPINNER_ARC[] = "M-8.31-8.31A11.75 11.75 0 0 1 8.31-8.31";
constexpr char LAYER_TOP[] = "M12 3 2.5 8 12 13l9.5-5Z";
constexpr char LAYER_LINES[] = "M2.5 12 12 17l9.5-5M2.5 16 12 21l9.5-5";
constexpr char DESKTOP_LAYER[] = "M0 62 86 98 0 134-86 98Z";
constexpr char RUST_LAYER[] = "M0 38 86 74 0 110-86 74Z";
constexpr char HAZMAP_LAYER[] = "M0 8 86 44 0 80-86 44Z";
constexpr char SHIELD[] = "M12 2.5 4.5 5.5v6c0 4.6 3.2 8.3 7.5 10 4.3-1.7 7.5-5.4 7.5-10v-6Z";
constexpr char SHIELD_HALF[] = "M12 2.5v19c4.3-1.7 7.5-5.4 7.5-10v-6Z";

const wchar_t* const TERMS[] = {
    L"Hazmap is a fan-made overlay. It isn't made by, or connected to, Facepunch Studios or Valve.",
    L"You sign in to Rust+, Facepunch's companion service, through Steam's own page. Hazmap never sees your Steam password.",
    L"Hazmap keeps one Rust+ sign-in key on this PC, encrypted so only your Windows account can read it. Your Steam ID is never saved by itself.",
    L"With that key Hazmap reads your paired servers, their maps, the server clock and your team's positions. It talks to Facepunch only.",
    L"Rust+ can change or stop working at any time. Hazmap is provided as is.",
    L"Log out in Settings whenever you like. That deletes the key and everything else Hazmap saved.",
};
const wchar_t* const TOP_TERMS[] = {
    L"Hazmap makes a certificate that exists only on this PC and can only be used to sign apps.",
    L"Windows is told to trust that certificate. Hazmap signs itself with it, then deletes the certificate's secret key, so nothing else can ever be signed with it.",
    L"Hazmap is copied to Program Files and restarts from there.",
    L"Windows asks for permission once. Click Yes on its prompt.",
    L"Each update repeats these steps and asks again.",
    L"Logging out or uninstalling removes the certificate from Windows.",
};
const wchar_t* const STEPS[] = {L"Making a certificate for this PC", L"Signing Hazmap", L"Deleting the secret key", L"Copying to Program Files"};
constexpr wchar_t TERMS_TITLE[] = L"Hazmap user agreement";
constexpr wchar_t TOP_TERMS_TITLE[] = L"About always-on-top";
constexpr wchar_t SIGN_IN_TITLE[] = L"Link Steam to Hazmap";
constexpr wchar_t SIGN_IN_SUB[] = L"Hazmap uses your Rust+ account to show your server's map, your team and the clock.";
constexpr wchar_t WAIT_TITLE[] = L"Finish signing in with Steam";
constexpr wchar_t WAIT_SUB[] = L"This window updates by itself when you're done.";
constexpr wchar_t AGREE[] = L"I've read and agree to the Hazmap user agreement";
constexpr wchar_t TOP_TITLE[] = L"Keep the map above Rust";
constexpr wchar_t TOP_SUB[] = L"Windows lets games cover normal windows. Always-on-top puts Hazmap in the layer Windows keeps for its own tools, so the map never falls behind.";
constexpr wchar_t TOP_AGREE[] = L"I understand and want to install always-on-top";
constexpr wchar_t SKIP_NOTE[] = L"The map may go behind Rust. To bring this screen back, log out in Settings.";
constexpr wchar_t PROMPT_TITLE[] = L"Waiting for Windows";
constexpr wchar_t PROMPT_SUB[] = L"Click Yes on the Windows prompt to continue.";
constexpr wchar_t PROMPT_CARD[] = L"Do you want to allow this app to make changes?";
constexpr wchar_t PROMPT_CARD_SUB[] = L"HazmapInstaller.exe · Verified publisher: Unknown";
constexpr wchar_t WORK_TITLE[] = L"Installing always-on-top";
constexpr wchar_t WORK_SUB[] = L"This takes a few seconds.";
constexpr wchar_t UPDATE_TITLE[] = L"Updating Hazmap";
constexpr wchar_t UPDATE_PROMPT_SUB[] = L"Click Yes on the Windows prompt to update Hazmap.";
constexpr wchar_t UNINSTALL_PROMPT_SUB[] = L"Click Yes on the Windows prompt to remove Hazmap.";
constexpr wchar_t DONE_TITLE[] = L"Always-on-top is on";
constexpr wchar_t DONE_SUB[] = L"Hazmap now stays above Rust. Next, link your Steam account.";

const wchar_t* promptSub(const InstallView& install) {
    if (install.uninstalling) return UNINSTALL_PROMPT_SUB;
    return install.updating ? UPDATE_PROMPT_SUB : PROMPT_SUB;
}

float heightOf(IDWriteTextLayout* layout, float lineHeight) {
    DWRITE_TEXT_METRICS metrics{};
    layout->GetMetrics(&metrics);
    return metrics.lineCount * lineHeight;
}

float widthOf(IDWriteTextLayout* layout) {
    DWRITE_TEXT_METRICS metrics{};
    layout->GetMetrics(&metrics);
    return metrics.widthIncludingTrailingWhitespace;
}

}

IDWriteTextLayout* SettingsWindow::paragraph(const std::wstring& text, float size, DWRITE_FONT_WEIGHT weight, float width, float lineHeight, bool centred) {
    const std::wstring key = text + L"|" + std::to_wstring(size) + L"|" + std::to_wstring(weight) + L"|" + std::to_wstring(width) + (centred ? L"c" : L"l");
    auto found = paragraphs.find(key);
    if (found != paragraphs.end()) return found->second.Get();
    auto layout = gfx::layout(gfx::font(L"Segoe UI", size, weight).Get(), text, width);
    layout->SetWordWrapping(width < 4096 ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
    if (centred) layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    DWRITE_LINE_METRICS first{};
    UINT32 count = 0;
    layout->GetLineMetrics(&first, 1, &count);
    layout->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, lineHeight, first.baseline + (lineHeight - first.height) / 2);
    paragraphs[key] = layout;
    return layout.Get();
}

void SettingsWindow::addRegion(Part part, int index, D2D1_RECT_F r) {
    regions.push_back({part, index, {r.left * scale, r.top * scale, r.right * scale, r.bottom * scale}});
}

void SettingsWindow::syncPage() {
    Page next = Page::Main;
    if (view.install.stage != InstallStage::None) next = Page::Install;
    else if (view.offerTopmost) next = Page::Topmost;
    else if (view.live.state == LinkState::Signing) next = Page::Waiting;
    else if (view.live.state == LinkState::Login) next = Page::SignIn;
    if (next == page) return;
    const double now = nowSeconds();
    if (page == Page::Topmost || next == Page::Topmost) {
        agreed = false;
        agreeTick.jump(0);
        goEnabled.jump(0);
    }
    page = next;
    pageIn.jump(0);
    pageIn.set(1, now, 0.45f, ease::spring);
    stepTwo.set(page == Page::SignIn || page == Page::Waiting ? 1.0f : 0.0f, now, 0.3f, ease::springHigh);
    termsScroll = 0;
    hoverPart = Part::None;
    hoverIndex = -1;
    for (Tween& tween : linkHover) tween.jump(0);
    if (page == Page::Install) {
        installFace = InstallFace::Prompt;
        workingSince = 0;
    }
    if (page == Page::Main) setFace(AccountFace::In);
}

int SettingsWindow::stepsShown(double now) const {
    if (workingSince <= 0) return 0;
    return std::min(view.install.steps, static_cast<int>((now - workingSince) / STEP_TIME));
}

void SettingsWindow::syncInstall(double now) {
    InstallFace next = InstallFace::Prompt;
    if (view.install.stage == InstallStage::Working || view.install.stage == InstallStage::Done) {
        if (workingSince <= 0) workingSince = now;
        next = InstallFace::Working;
        if (view.install.stage == InstallStage::Done && stepsShown(now) >= 4 && now - workingSince >= 4 * STEP_TIME + 0.35) next = InstallFace::Done;
    }
    if (next == installFace) return;
    installFace = next;
    pageIn.jump(0);
    pageIn.set(1, now, 0.45f, ease::spring);
}

float SettingsWindow::termsHeight(const wchar_t* const* items, int count) {
    float height = 14 + 16.8f + 8 + 6;
    for (int i = 0; i < count; ++i) height += heightOf(paragraph(items[i], 12, DWRITE_FONT_WEIGHT_NORMAL, TERMS_TEXT, 16.8f, false), 16.8f) + 8;
    return height;
}

float SettingsWindow::signInHeight() {
    const auto title = [&](const wchar_t* text) { return heightOf(paragraph(text, 17, DWRITE_FONT_WEIGHT_SEMI_BOLD, SUB_WIDTH, 23.8f, true), 23.8f); };
    const auto sub = [&](const wchar_t* text) { return heightOf(paragraph(text, 12.5f, DWRITE_FONT_WEIGHT_NORMAL, SUB_WIDTH, 17.5f, true), 17.5f); };
    if (page == Page::Topmost) {
        termsMax = TOP_TERMS_MAX;
        termsContent = termsHeight(TOP_TERMS, 6);
        float height = TOP + ISO + 12 + title(TOP_TITLE) + 4 + sub(TOP_SUB) + 18 + std::min(termsContent, termsMax) + 14 + 18 + 16 + 44;
        if (!view.install.problem.empty()) height += 10 + heightOf(paragraph(view.install.problem, 12, DWRITE_FONT_WEIGHT_NORMAL, SUB_WIDTH, 16.8f, true), 16.8f);
        return height + 12 + 26 + 2 + heightOf(paragraph(SKIP_NOTE, 11.5f, DWRITE_FONT_WEIGHT_NORMAL, SUB_WIDTH, 16, true), 16) + 22 + 1;
    }
    if (page == Page::Install) {
        syncInstall(nowSeconds());
        if (installFace == InstallFace::Prompt) {
            const float card = 12 + std::max(30.0f, heightOf(paragraph(PROMPT_CARD, 12.5f, DWRITE_FONT_WEIGHT_MEDIUM, CARD_TEXT, 17.5f, false), 17.5f) + 16.8f) + 12;
            return TOP + 10 + 26 + 14 + title(PROMPT_TITLE) + 4 + sub(promptSub(view.install)) + 14 + card + 22 + 1;
        }
        if (installFace == InstallFace::Working) return TOP + 12 + title(view.install.updating ? UPDATE_TITLE : WORK_TITLE) + 4 + sub(WORK_SUB) + 12 + 12 + 4 * LIST_ROW + 22 + 1;
        return TOP + 14 + 52 + 14 + title(DONE_TITLE) + 4 + sub(DONE_SUB) + 16 + 44 + 22 + 1;
    }
    const float top = TOP + 14 + TILE + 18;
    if (page == Page::Waiting) return top + 8 + 4 + 26 + 14 + title(WAIT_TITLE) + 4 + sub(WAIT_SUB) + 16 + 30 + 4 + 22 + 1;
    termsMax = TERMS_MAX;
    termsContent = termsHeight(TERMS, 6);
    return top + title(SIGN_IN_TITLE) + 4 + sub(SIGN_IN_SUB) + 18 + std::min(termsContent, termsMax) + 14 + 18 + 16 + 44 + 22 + 1;
}

void SettingsWindow::paintStepDots(ID2D1DeviceContext* context, double now) {
    if (page == Page::Main) return;
    context->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale));
    const float second = std::clamp(stepTwo.value(now), -0.2f, 1.2f);
    const float firstWidth = 6 + 10 * (1 - second), secondWidth = 6 + 10 * second;
    const float right = WIDTH - 1 - 10 - 30 - 12;
    const float top = 25 - 3;
    brush->SetColor(gfx::mix(LINE, ACCENT_HIGH, std::clamp(second, 0.0f, 1.0f)));
    context->FillRoundedRectangle({{right - secondWidth, top, right, top + 6}, 3, 3}, brush.Get());
    const float firstRight = right - secondWidth - 5;
    brush->SetColor(gfx::mix(LINE, ACCENT_HIGH, std::clamp(1 - second, 0.0f, 1.0f)));
    context->FillRoundedRectangle({{firstRight - firstWidth, top, firstRight, top + 6}, 3, 3}, brush.Get());
}

void SettingsWindow::termsBlock(ID2D1DeviceContext* context, const D2D1_MATRIX_3X2_F& base, float& y, const wchar_t* title, const wchar_t* const* items, int count) {
    const auto draw = [&](IDWriteTextLayout* layout, float x, float top, D2D1_COLOR_F c) {
        brush->SetColor(c);
        context->DrawTextLayout({x, top}, layout, brush.Get());
    };
    const float boxHeight = std::min(termsContent, termsMax);
    termsBox = {PAD, y, WIDTH - PAD, y + boxHeight};
    termsScroll = std::clamp(termsScroll, 0.0f, std::max(0.0f, termsContent - termsMax));
    brush->SetColor(PANEL);
    context->FillRoundedRectangle({termsBox, 14, 14}, brush.Get());
    ComPtr<ID2D1RoundedRectangleGeometry> boxShape;
    gfx::d2d()->CreateRoundedRectangleGeometry({termsBox, 14, 14}, &boxShape);
    context->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), boxShape.Get(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, base), nullptr);
    float line = y + 14 - termsScroll;
    draw(paragraph(title, 12, DWRITE_FONT_WEIGHT_SEMI_BOLD, 4096, 16.8f, false), PAD + 16, line, TEXT);
    line += 16.8f + 8;
    for(int i = 0; i < count; i++) {
        IDWriteTextLayout* marker = paragraph(std::to_wstring(i + 1) + L".", 12, DWRITE_FONT_WEIGHT_NORMAL, 4096, 16.8f, false);
        draw(marker, PAD + 16 + 16 - 4 - widthOf(marker), line, FAINT);
        IDWriteTextLayout* body = paragraph(items[i], 12, DWRITE_FONT_WEIGHT_NORMAL, TERMS_TEXT, 16.8f, false);
        draw(body, PAD + 16 + 16, line, gfx::rgba(255, 255, 255, 0.72f));
        line += heightOf(body, 16.8f) + 8;
    }
    if (termsContent > termsMax) {
        const float track = boxHeight - 6;
        const float thumb = std::max(24.0f, track * termsMax / termsContent);
        const float top = y + 3 + (track - thumb) * termsScroll / (termsContent - termsMax);
        brush->SetColor(LINE);
        context->FillRoundedRectangle({{WIDTH - PAD - 7, top, WIDTH - PAD - 3, top + thumb}, 2, 2}, brush.Get());
    }
    context->PopLayer();
    addRegion(Part::Terms, -1, termsBox);
    y += boxHeight;
}

void SettingsWindow::agreeRow(ID2D1DeviceContext* context, const D2D1_MATRIX_3X2_F& base, float& y, const wchar_t* label, double now) {
    const float tick = agreeTick.value(now);
    const float on = std::clamp(tick, 0.0f, 1.0f);
    const D2D1_RECT_F box{PAD + 2, y, PAD + 2 + 18, y + 18};
    brush->SetColor(gfx::mix(PANEL, ACCENT, on));
    context->FillRoundedRectangle({box, 6, 6}, brush.Get());
    if (tick < 1) {
        brush->SetColor({LINE.r, LINE.g, LINE.b, 1 - on});
        context->DrawRoundedRectangle({{box.left + 0.5f, box.top + 0.5f, box.right - 0.5f, box.bottom - 0.5f}, 5.5f, 5.5f}, brush.Get(), 1);
    }
    if (tick > 0.001f) {
        const float grow = 0.6f + 0.4f * tick;
        context->SetTransform(D2D1::Matrix3x2F::Scale(grow, grow, {6, 6}) * D2D1::Matrix3x2F::Translation(box.left + 3, box.top + 3) * base);
        brush->SetColor({1, 1, 1, on});
        context->DrawGeometry(path("tick", TICK), brush.Get(), 1.8f, roundStroke.Get());
        context->SetTransform(base);
    }
    IDWriteTextLayout* text = paragraph(label, 12.5f, DWRITE_FONT_WEIGHT_NORMAL, 4096, 18, false);
    brush->SetColor(gfx::rgba(255, 255, 255, 0.8f));
    context->DrawTextLayout({box.right + 10, y}, text, brush.Get());
    addRegion(Part::Agree, -1, {box.left - 4, y - 4, box.right + 10 + widthOf(text) + 4, y + 22});
    y += 18;
}

void SettingsWindow::primaryButton(ID2D1DeviceContext* context, const D2D1_MATRIX_3X2_F& base, float y, Part part, const wchar_t* label, int icon, float enabled,
                                   double now) {
    const D2D1_RECT_F button{PAD, y, WIDTH - PAD, y + 44};
    const float press = goScale.value(now);
    context->SetTransform(D2D1::Matrix3x2F::Scale(press, press, {WIDTH / 2, y + 22}) * base);
    context->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), 0.35f + 0.65f * enabled), nullptr);
    if (icon == 0) {
        steamFill->SetStartPoint({WIDTH / 2, button.top});
        steamFill->SetEndPoint({WIDTH / 2, button.bottom});
        context->FillRoundedRectangle({button, 22, 22}, steamFill.Get());
    } else {
        brush->SetColor(hoverPart == part && enabled > 0.5f ? ACCENT_HIGH : ACCENT);
        context->FillRoundedRectangle({button, 22, 22}, brush.Get());
    }
    IDWriteTextLayout* text = paragraph(label, 13, DWRITE_FONT_WEIGHT_SEMI_BOLD, 4096, 44, false);
    const float iconWidth = icon == 2 ? 0.0f : 28.0f;
    const float start = (WIDTH - iconWidth - widthOf(text)) / 2;
    D2D1_MATRIX_3X2_F pressed;
    context->GetTransform(&pressed);
    brush->SetColor(TEXT);
    if (icon == 0) {
        context->SetTransform(D2D1::Matrix3x2F::Scale(18 / 24.0f, 18 / 24.0f) * D2D1::Matrix3x2F::Translation(start, y + 13) * pressed);
        context->FillGeometry(path("steam", STEAM), brush.Get());
    } else if (icon == 1) {
        context->SetTransform(D2D1::Matrix3x2F::Scale(18 / 24.0f, 18 / 24.0f) * D2D1::Matrix3x2F::Translation(start, y + 13) * pressed);
        context->FillGeometry(path("layerTop", LAYER_TOP), brush.Get());
        brush->SetColor(gfx::rgba(255, 255, 255, 0.6f));
        context->DrawGeometry(path("layerLines", LAYER_LINES), brush.Get(), 1.8f, roundStroke.Get());
        brush->SetColor(TEXT);
    }
    context->SetTransform(pressed);
    context->DrawTextLayout({start + iconWidth, y}, text, brush.Get());
    context->PopLayer();
    context->SetTransform(base);
    addRegion(part, -1, button);
}

void SettingsWindow::paintTopmost(ID2D1DeviceContext* context, const D2D1_MATRIX_3X2_F& base, float y, double now) {
    const auto colour = [&](D2D1_COLOR_F c) {
        brush->SetColor(c);
        return brush.Get();
    };
    const auto draw = [&](IDWriteTextLayout* layout, float x, float top, D2D1_COLOR_F c) { context->DrawTextLayout({x, top}, layout, colour(c)); };

    if (!rustFill) {
        const D2D1_GRADIENT_STOP stops[] = {{0, gfx::rgba(0x6b, 0x46, 0x30)}, {1, gfx::rgba(0x2c, 0x1d, 0x17)}};
        ComPtr<ID2D1GradientStopCollection> collection;
        context->CreateGradientStopCollection(stops, 2, &collection);
        context->CreateLinearGradientBrush({{-86, 38}, {86, 110}}, collection.Get(), &rustFill);
    }
    const float bob = 5 * static_cast<float>(1 - std::cos(now * 2 * 3.14159265 / 3)) / 2;
    const D2D1_MATRIX_3X2_F stack = D2D1::Matrix3x2F::Translation(PAD + 150, y) * base;
    context->SetTransform(stack);
    context->FillGeometry(path("desktopLayer", DESKTOP_LAYER), colour(gfx::rgba(0x24, 0x27, 0x2a)));
    context->FillGeometry(path("rustLayer", RUST_LAYER), rustFill.Get());
    const D2D1_MATRIX_3X2_F floating = D2D1::Matrix3x2F::Translation(0, -bob) * stack;
    context->SetTransform(floating);
    context->FillGeometry(path("hazmapLayer", HAZMAP_LAYER), colour(gfx::rgba(0, 0, 0)));
    context->DrawGeometry(path("hazmapLayer", HAZMAP_LAYER), colour(ACCENT_HIGH), 1.5f);
    context->SetTransform(D2D1::Matrix3x2F::Scale(1.15f, 1.15f) * D2D1::Matrix3x2F::Translation(-14, 30) * floating);
    ComPtr<ID2D1StrokeStyle> joined;
    gfx::d2d()->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_LINE_JOIN_ROUND), nullptr, 0, &joined);
    context->DrawGeometry(path("folded", FOLDED_MAP), colour(TEXT), 1.6f, joined.Get());
    context->FillGeometry(path("pin", MAP_PIN), colour(PIN));
    context->DrawGeometry(path("pin", MAP_PIN), colour(gfx::rgba(0, 0, 0)), 1.1f);
    context->SetTransform(base);
    const struct {
        const wchar_t* name;
        float at;
        D2D1_COLOR_F line;
        D2D1_COLOR_F text;
        DWRITE_FONT_WEIGHT weight;
    } labels[] = {
        {L"Hazmap", 44, ACCENT_HIGH, gfx::rgba(0x8f, 0xa8, 0x5a), DWRITE_FONT_WEIGHT_SEMI_BOLD},
        {L"Rust", 74, gfx::rgba(255, 255, 255, 0.25f), gfx::rgba(255, 255, 255, 0.7f), DWRITE_FONT_WEIGHT_NORMAL},
        {L"Desktop", 98, gfx::rgba(255, 255, 255, 0.25f), gfx::rgba(255, 255, 255, 0.45f), DWRITE_FONT_WEIGHT_NORMAL},
    };
    for (const auto& label : labels) {
        context->DrawLine({PAD + 240, y + label.at}, {PAD + 262, y + label.at}, colour(label.line), 1, dashed.Get());
        draw(paragraph(label.name, 11.5f, label.weight, 4096, 16, false), PAD + 268, y + label.at - 8, label.text);
    }
    y += ISO + 12;

    const float subLeft = (WIDTH - SUB_WIDTH) / 2;
    IDWriteTextLayout* title = paragraph(TOP_TITLE, 17, DWRITE_FONT_WEIGHT_SEMI_BOLD, SUB_WIDTH, 23.8f, true);
    draw(title, subLeft, y, TEXT);
    y += heightOf(title, 23.8f) + 4;
    IDWriteTextLayout* sub = paragraph(TOP_SUB, 12.5f, DWRITE_FONT_WEIGHT_NORMAL, SUB_WIDTH, 17.5f, true);
    draw(sub, subLeft, y, DIM);
    y += heightOf(sub, 17.5f) + 18;
    termsBlock(context, base, y, TOP_TERMS_TITLE, TOP_TERMS, 6);
    y += 14;
    agreeRow(context, base, y, TOP_AGREE, now);
    y += 16;
    primaryButton(context, base, y, Part::Go, L"Install always-on-top", 1, goEnabled.value(now), now);
    y += 44;
    if (!view.install.problem.empty()) {
        y += 10;
        IDWriteTextLayout* problem = paragraph(view.install.problem, 12, DWRITE_FONT_WEIGHT_NORMAL, SUB_WIDTH, 16.8f, true);
        draw(problem, subLeft, y, RED);
        y += heightOf(problem, 16.8f);
    }
    y += 12;
    const float hover = linkHover[6].value(now);
    IDWriteTextLayout* skip = paragraph(L"Skip for now", 12.5f, DWRITE_FONT_WEIGHT_NORMAL, 4096, 26, false);
    const float skipWidth = widthOf(skip) + 20;
    const D2D1_RECT_F skipBox{(WIDTH - skipWidth) / 2, y, (WIDTH + skipWidth) / 2, y + 26};
    if (hover > 0.001f) context->FillRoundedRectangle({skipBox, 13, 13}, colour({PANEL.r, PANEL.g, PANEL.b, hover}));
    draw(skip, skipBox.left + 10, y, gfx::mix(DIM, TEXT, hover));
    addRegion(Part::Skip, -1, skipBox);
    y += 26 + 2;
    draw(paragraph(SKIP_NOTE, 11.5f, DWRITE_FONT_WEIGHT_NORMAL, SUB_WIDTH, 16, true), subLeft, y, FAINT);
}

void SettingsWindow::paintInstall(ID2D1DeviceContext* context, const D2D1_MATRIX_3X2_F& base, float y, double now, float rise) {
    const auto colour = [&](D2D1_COLOR_F c) {
        brush->SetColor(c);
        return brush.Get();
    };
    const auto draw = [&](IDWriteTextLayout* layout, float x, float top, D2D1_COLOR_F c) { context->DrawTextLayout({x, top}, layout, colour(c)); };
    const auto spinner = [&](D2D1_POINT_2F middle, float radius, float width, float period) {
        const float size = radius / 11.75f;
        context->DrawEllipse(D2D1::Ellipse(middle, radius, radius), colour(LINE), width);
        const float turn = static_cast<float>(std::fmod(now, period) / period * 360);
        context->SetTransform(D2D1::Matrix3x2F::Scale(size, size) * D2D1::Matrix3x2F::Rotation(turn) * D2D1::Matrix3x2F::Translation(middle.x, middle.y) * base);
        context->DrawGeometry(path("spinner", SPINNER_ARC), colour(ACCENT_HIGH), width / size);
        context->SetTransform(base);
    };
    const float subLeft = (WIDTH - SUB_WIDTH) / 2;
    const auto heading = [&](const wchar_t* titleText, const wchar_t* subText) {
        IDWriteTextLayout* title = paragraph(titleText, 17, DWRITE_FONT_WEIGHT_SEMI_BOLD, SUB_WIDTH, 23.8f, true);
        draw(title, subLeft, y, TEXT);
        y += heightOf(title, 23.8f) + 4;
        IDWriteTextLayout* sub = paragraph(subText, 12.5f, DWRITE_FONT_WEIGHT_NORMAL, SUB_WIDTH, 17.5f, true);
        draw(sub, subLeft, y, DIM);
        y += heightOf(sub, 17.5f);
    };

    if (installFace == InstallFace::Prompt) {
        y += 10;
        spinner({WIDTH / 2, y + 13}, 11.75f, 2.5f, 0.9f);
        y += 26 + 14;
        paragraph(promptSub(view.install), 12.5f, DWRITE_FONT_WEIGHT_NORMAL, SUB_WIDTH, 17.5f, true)->SetFontWeight(DWRITE_FONT_WEIGHT_SEMI_BOLD, {6, 3});
        heading(PROMPT_TITLE, promptSub(view.install));
        y += 14;
        IDWriteTextLayout* question = paragraph(PROMPT_CARD, 12.5f, DWRITE_FONT_WEIGHT_MEDIUM, CARD_TEXT, 17.5f, false);
        const float textHeight = heightOf(question, 17.5f) + 16.8f;
        const float card = 12 + std::max(30.0f, textHeight) + 12;
        context->FillRoundedRectangle({{PAD, y, WIDTH - PAD, y + card}, 14, 14}, colour(PANEL));
        const float middle = y + card / 2;
        context->FillRoundedRectangle({{PAD + 14, middle - 15, PAD + 44, middle + 15}, 9, 9}, colour(gfx::rgba(0x1d, 0x3a, 0x5f)));
        context->SetTransform(D2D1::Matrix3x2F::Scale(0.75f, 0.75f) * D2D1::Matrix3x2F::Translation(PAD + 20, middle - 9) * base);
        context->FillGeometry(path("shield", SHIELD), colour(gfx::rgba(0x3f, 0x8f, 0xf0)));
        context->FillGeometry(path("shieldHalf", SHIELD_HALF), colour(gfx::rgba(0xf2, 0xc9, 0x4c)));
        context->SetTransform(base);
        const float textTop = middle - textHeight / 2;
        draw(question, PAD + 56, textTop, TEXT);
        draw(paragraph(PROMPT_CARD_SUB, 12, DWRITE_FONT_WEIGHT_NORMAL, CARD_TEXT, 16.8f, false), PAD + 56, textTop + heightOf(question, 17.5f),
             gfx::rgba(255, 255, 255, 0.7f));
        return;
    }

    if (installFace == InstallFace::Working) {
        y += 12;
        heading(view.install.updating ? UPDATE_TITLE : WORK_TITLE, WORK_SUB);
        y += 12;
        context->FillRoundedRectangle({{PAD, y, WIDTH - PAD, y + 12 + 4 * LIST_ROW}, 14, 14}, colour(PANEL));
        const int done = stepsShown(now);
        for (int i = 0; i < 4; ++i) {
            const float row = y + 6 + i * LIST_ROW;
            const D2D1_POINT_2F centre{PAD + 14 + 9, row + LIST_ROW / 2};
            D2D1_COLOR_F text = FAINT;
            if (i < done) {
                const float pop = std::clamp(static_cast<float>((now - workingSince - (i + 1) * STEP_TIME) / 0.3), 0.0f, 1.0f);
                context->FillEllipse(D2D1::Ellipse(centre, 9, 9), colour(ACCENT));
                const float grow = (0.5f + 0.5f * ease::springHigh(pop)) * 11 / 12;
                context->SetTransform(D2D1::Matrix3x2F::Scale(grow, grow, {6, 6}) * D2D1::Matrix3x2F::Translation(centre.x - 6, centre.y - 6) * base);
                context->DrawGeometry(path("tick", TICK), colour({1, 1, 1, pop}), 1.8f / grow, roundStroke.Get());
                context->SetTransform(base);
                text = gfx::rgba(255, 255, 255, 0.85f);
            } else if (i == done) {
                spinner(centre, 8, 2, 0.8f);
                text = TEXT;
            } else {
                context->DrawEllipse(D2D1::Ellipse(centre, 8.25f, 8.25f), colour(LINE), 1.5f);
            }
            draw(paragraph(STEPS[i], 12.5f, DWRITE_FONT_WEIGHT_NORMAL, 4096, LIST_ROW, false), PAD + 14 + 18 + 12, row, text);
        }
        return;
    }

    y += 14;
    const float pop = 0.4f + 0.6f * rise;
    const D2D1_POINT_2F centre{WIDTH / 2, y + 26};
    context->SetTransform(D2D1::Matrix3x2F::Scale(pop, pop, centre) * base);
    context->FillEllipse(D2D1::Ellipse(centre, 26, 26), colour(ACCENT));
    context->SetTransform(D2D1::Matrix3x2F::Scale(26 / 12.0f, 26 / 12.0f) * D2D1::Matrix3x2F::Translation(centre.x - 13, centre.y - 13) *
                          D2D1::Matrix3x2F::Scale(pop, pop, centre) * base);
    context->DrawGeometry(path("tick", TICK), colour(TEXT), 1.8f, roundStroke.Get());
    context->SetTransform(base);
    y += 52 + 14;
    heading(DONE_TITLE, DONE_SUB);
    y += 16;
    primaryButton(context, base, y, Part::Continue, L"Continue", 2, 1, now);
}

void SettingsWindow::paintSignIn(ID2D1DeviceContext* context, double now) {
    const float rise = pageIn.value(now);
    const D2D1_MATRIX_3X2_F screen = D2D1::Matrix3x2F::Scale(scale, scale);
    const D2D1_MATRIX_3X2_F base = D2D1::Matrix3x2F::Scale(0.98f + 0.02f * rise, 0.98f + 0.02f * rise, {WIDTH / 2, contentHeight / 2}) *
                                   D2D1::Matrix3x2F::Translation(0, 8 * (1 - rise)) * screen;
    context->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), std::clamp(rise, 0.0f, 1.0f)),
                       nullptr);
    context->SetTransform(base);
    const auto colour = [&](D2D1_COLOR_F c) {
        brush->SetColor(c);
        return brush.Get();
    };
    const auto at = [&](float scaleBy, float x, float y) { context->SetTransform(D2D1::Matrix3x2F::Scale(scaleBy, scaleBy) * D2D1::Matrix3x2F::Translation(x, y) * base); };
    const auto draw = [&](IDWriteTextLayout* layout, float x, float y, D2D1_COLOR_F c) { context->DrawTextLayout({x, y}, layout, colour(c)); };

    if (!steamFill) {
        const D2D1_GRADIENT_STOP stops[] = {{0, STEAM_TOP}, {1, STEAM_BOTTOM}};
        ComPtr<ID2D1GradientStopCollection> collection;
        context->CreateGradientStopCollection(stops, 2, &collection);
        context->CreateLinearGradientBrush({{0, 0}, {0, 1}}, collection.Get(), &steamFill);
    }
    if (page == Page::Topmost || page == Page::Install) {
        if (page == Page::Topmost) paintTopmost(context, base, TOP, now);
        else paintInstall(context, base, TOP, now, rise);
        context->PopLayer();
        return;
    }

    float y = TOP + 14;
    const float dotsWidth = 4 * 3 + 5 * 2;
    const float rowWidth = TILE * 2 + dotsWidth * 2 + 24 + 14 * 4;
    float x = (WIDTH - rowWidth) / 2;
    const D2D1_RECT_F steamTile{x, y, x + TILE, y + TILE};
    {
        const float radians = 160 * 3.14159265f / 180;
        const float dx = std::sin(radians) * TILE / 2, dy = -std::cos(radians) * TILE / 2;
        steamFill->SetStartPoint({x + TILE / 2 - dx, y + TILE / 2 - dy});
        steamFill->SetEndPoint({x + TILE / 2 + dx, y + TILE / 2 + dy});
    }
    context->FillRoundedRectangle({steamTile, 18, 18}, steamFill.Get());
    at(38 / 24.0f, x + 13, y + 13);
    context->FillGeometry(path("steam", STEAM), colour(TEXT));
    context->SetTransform(base);
    x += TILE + 14;
    const auto dots = [&](float left) {
        for (int i = 0; i < 3; ++i) {
            const float phase = static_cast<float>(std::fmod(now + 1.4 - i * 0.15, 1.4) / 1.4);
            float lift = 0;
            if (phase < 0.3f) lift = EASE_IN_OUT(phase / 0.3f);
            else if (phase < 0.6f) lift = 1 - EASE_IN_OUT((phase - 0.3f) / 0.3f);
            context->FillEllipse(D2D1::Ellipse({left + 2 + i * 9.0f, y + TILE / 2 - 2 * lift}, 2, 2), colour(gfx::mix(FAINT, ACCENT_HIGH, lift)));
        }
    };
    dots(x);
    x += dotsWidth + 14;
    context->FillEllipse(D2D1::Ellipse({x + 12, y + TILE / 2}, 12, 12), colour(PANEL));
    {
        IDWriteTextLayout* times = paragraph(L"✕", 11, DWRITE_FONT_WEIGHT_NORMAL, 4096, 16, false);
        draw(times, x + 12 - widthOf(times) / 2, y + TILE / 2 - 8, DIM);
    }
    x += 24 + 14;
    dots(x);
    x += dotsWidth + 14;
    context->FillRoundedRectangle({{x, y, x + TILE, y + TILE}, 18, 18}, colour(PANEL));
    at(38 / 24.0f, x + 13, y + 13);
    ComPtr<ID2D1StrokeStyle> joined;
    gfx::d2d()->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_LINE_JOIN_ROUND), nullptr, 0, &joined);
    context->DrawGeometry(path("folded", FOLDED_MAP), colour(TEXT), 1.6f, joined.Get());
    context->DrawGeometry(path("folds", MAP_FOLDS), colour(gfx::rgba(255, 255, 255, 0.55f)), 1.6f);
    context->FillGeometry(path("pin", MAP_PIN), colour(PIN));
    context->DrawGeometry(path("pin", MAP_PIN), colour(gfx::rgba(0, 0, 0)), 1.1f);
    context->FillEllipse(D2D1::Ellipse({16.3f, 12.5f}, 1.1f, 1.1f), colour(gfx::rgba(0, 0, 0)));
    context->SetTransform(base);
    y += TILE + 18;

    const float subLeft = (WIDTH - SUB_WIDTH) / 2;
    if (page == Page::Waiting) {
        y += 8 + 4;
        const D2D1_POINT_2F middle{WIDTH / 2, y + 13};
        context->DrawEllipse(D2D1::Ellipse(middle, 11.75f, 11.75f), colour(LINE), 2.5f);
        const float turn = static_cast<float>(std::fmod(now, 0.9) / 0.9 * 360);
        context->SetTransform(D2D1::Matrix3x2F::Rotation(turn) * D2D1::Matrix3x2F::Translation(middle.x, middle.y) * base);
        context->DrawGeometry(path("spinner", SPINNER_ARC), colour(ACCENT_HIGH), 2.5f);
        context->SetTransform(base);
        y += 26 + 14;
        IDWriteTextLayout* title = paragraph(WAIT_TITLE, 17, DWRITE_FONT_WEIGHT_SEMI_BOLD, SUB_WIDTH, 23.8f, true);
        draw(title, subLeft, y, TEXT);
        y += heightOf(title, 23.8f) + 4;
        IDWriteTextLayout* sub = paragraph(WAIT_SUB, 12.5f, DWRITE_FONT_WEIGHT_NORMAL, SUB_WIDTH, 17.5f, true);
        draw(sub, subLeft, y, DIM);
        y += heightOf(sub, 17.5f) + 16;
        IDWriteTextLayout* again = paragraph(L"Open it again", 12, DWRITE_FONT_WEIGHT_NORMAL, 4096, 30, false);
        IDWriteTextLayout* stop = paragraph(L"Cancel", 12, DWRITE_FONT_WEIGHT_NORMAL, 4096, 30, false);
        const float againWidth = widthOf(again) + 28, stopWidth = widthOf(stop) + 28;
        float left = (WIDTH - againWidth - stopWidth - 6) / 2;
        const auto ghost = [&](IDWriteTextLayout* label, float width, Part part, int slot) {
            const D2D1_RECT_F r{left, y, left + width, y + 30};
            context->FillRoundedRectangle({r, 15, 15}, colour(gfx::mix(PANEL, LINE, linkHover[slot].value(now))));
            draw(label, left + 14, y, TEXT);
            addRegion(part, -1, {r.left, r.top + 8 * (1 - rise), r.right, r.bottom + 8 * (1 - rise)});
            left += width + 6;
        };
        ghost(again, againWidth, Part::OpenAgain, 4);
        ghost(stop, stopWidth, Part::StopWaiting, 5);
        context->PopLayer();
        return;
    }

    IDWriteTextLayout* title = paragraph(SIGN_IN_TITLE, 17, DWRITE_FONT_WEIGHT_SEMI_BOLD, SUB_WIDTH, 23.8f, true);
    draw(title, subLeft, y, TEXT);
    y += heightOf(title, 23.8f) + 4;
    IDWriteTextLayout* sub = paragraph(SIGN_IN_SUB, 12.5f, DWRITE_FONT_WEIGHT_NORMAL, SUB_WIDTH, 17.5f, true);
    draw(sub, subLeft, y, DIM);
    y += heightOf(sub, 17.5f) + 18;
    termsBlock(context, base, y, TERMS_TITLE, TERMS, 6);
    y += 14;
    agreeRow(context, base, y, AGREE, now);
    y += 16;
    primaryButton(context, base, y, Part::Go, L"Sign in with Steam", 0, goEnabled.value(now), now);
    context->PopLayer();
}
