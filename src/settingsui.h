#pragma once
#include "gfx.h"
#include "overlay.h"
#include "rustplus.h"
#include "store.h"

#include <functional>

enum class InstallStage { None, Prompt, Working, Done };

struct InstallView {
    InstallStage stage = InstallStage::None;
    int steps = 0;
    bool updating = false;
    bool uninstalling = false;
    std::wstring problem;
};

struct SettingsView {
    Screen screen;
    Placement square;
    Settings settings;
    LiveData live;
    bool offerTopmost = false;
    InstallView install;
};

class SettingsWindow {
public:
    std::function<void(int x, int y)> onPosition;
    std::function<void(int size, int x, int y)> onSize;
    std::function<void(Colours colours)> onColours;
    std::function<void(int percent)> onPlayers;
    std::function<void(int option)> onOption;
    std::function<void(const std::string& id)> onServer;
    std::function<void()> onRefresh;
    std::function<void()> onPair;
    std::function<void()> onHelp;
    std::function<void()> onSignIn;
    std::function<void()> onSignOut;
    std::function<void()> onCancelSignIn;
    std::function<void()> onInstallTopmost;
    std::function<void()> onSkipTopmost;
    std::function<void()> onContinueInstalled;
    std::function<void()> onClosed;

    void open(HINSTANCE instance, const SettingsView& view);
    void update(const SettingsView& view);
    bool isOpen() const { return handle != nullptr; }
    bool isActive() const { return handle && GetForegroundWindow() == handle; }
    HWND window() const { return handle; }
    void close();
    static LRESULT CALLBACK proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);

private:
    enum class Part { None, Close, Title, ServerHead, ServerRow, ServerPair, Monitor, Square, Slider, Colour, Logout, Cancel, Remove, SignIn, Agree, Go, Terms, OpenAgain, StopWaiting, Skip, Continue, Help, Option };
    struct Region {
        Part part;
        int index;
        D2D1_RECT_F rect;
    };
    enum class AccountFace { In, Confirm, Out };
    enum class Page { Main, Topmost, Install, SignIn, Waiting };
    enum class InstallFace { Prompt, Working, Done };

    HWND handle = nullptr;
    gfx::Surface surface;
    SettingsView view;
    float scale = 1;
    int windowX = 0, windowY = 0;
    float contentHeight = 520;
    std::vector<Region> regions;
    Part hoverPart = Part::None;
    int hoverIndex = -1;
    Part pressedPart = Part::None;
    int pressedIndex = -1;
    bool tracking = false;
    bool timerOn = false;
    POINT moveStart{};
    POINT windowStart{};

    float stateX = 24, stateY = 24;
    int stateSize = 300;
    int statePlayers = 100;
    Colours stateColours = Colours::Auto;
    bool listOpen = false;
    Tween listHeight{0};
    Tween chevron{0};
    float listContent = 0;
    float listScroll = 0;
    std::string switchingTo;
    std::wstring note;

    bool dragging = false;
    float dragStartX = 0, dragStartY = 0, dragFromX = 0, dragFromY = 0;
    std::string snapped;
    double snapUntil = 0;
    double lastSent = 0;
    bool sendPending = false;
    Tween squareX{0}, squareY{0};
    Tween lift{1};
    Tween safeOpacity{0}, guideV{0}, guideH{0};
    Tween previewNight{0};
    bool sliding = false;
    int slider = 0;
    std::array<Tween, 2> thumbRing{Tween{0}, Tween{0}}, thumbScale{Tween{1}, Tween{1}};
    Tween pill{0};
    std::array<Tween, 3> segText;
    std::array<Tween, 4> optionOn;
    AccountFace face = AccountFace::In;
    Tween faceMain{0}, faceConfirm{1}, faceOut{1};
    Tween closeHover{0};
    std::array<Tween, 8> linkHover;

    Page page = Page::Main;
    Tween pageIn{1};
    bool agreed = false;
    Tween agreeTick{0};
    Tween goEnabled{0};
    Tween goScale{1};
    float termsScroll = 0;
    float termsContent = 0;
    float termsMax = 176;
    InstallFace installFace = InstallFace::Prompt;
    double workingSince = 0;
    Tween stepTwo{0};
    D2D1_RECT_F termsBox{};
    std::map<std::wstring, ComPtr<IDWriteTextLayout>> paragraphs;
    ComPtr<ID2D1LinearGradientBrush> steamFill;
    ComPtr<ID2D1LinearGradientBrush> rustFill;

    ID2D1DeviceContext* owner = nullptr;
    ComPtr<ID2D1SolidColorBrush> brush;
    ComPtr<ID2D1Bitmap> preview;
    ComPtr<ID2D1Effect> previewFilter;
    ComPtr<ID2D1Bitmap> avatar;
    const Profile* avatarFor = nullptr;
    ComPtr<ID2D1StrokeStyle> dashed;
    ComPtr<ID2D1StrokeStyle> roundStroke;
    std::map<std::string, ComPtr<ID2D1PathGeometry>> paths;

    float monitorScale() const;
    float squareSide() const;
    void keepInside();
    void snapTo(float& x, float& y, std::string& kind) const;
    void sendPosition(bool now);
    void setFace(AccountFace next);
    void syncFromView();

    void syncPage();
    void syncInstall(double now);
    int stepsShown(double now) const;
    float signInHeight();
    float termsHeight(const wchar_t* const* items, int count);
    void paintSignIn(ID2D1DeviceContext* context, double now);
    void paintStepDots(ID2D1DeviceContext* context, double now);
    void paintTopmost(ID2D1DeviceContext* context, const D2D1_MATRIX_3X2_F& base, float y, double now);
    void paintInstall(ID2D1DeviceContext* context, const D2D1_MATRIX_3X2_F& base, float y, double now, float rise);
    void termsBlock(ID2D1DeviceContext* context, const D2D1_MATRIX_3X2_F& base, float& y, const wchar_t* title, const wchar_t* const* items, int count);
    void agreeRow(ID2D1DeviceContext* context, const D2D1_MATRIX_3X2_F& base, float& y, const wchar_t* label, double now);
    void primaryButton(ID2D1DeviceContext* context, const D2D1_MATRIX_3X2_F& base, float y, Part part, const wchar_t* label, int icon, float enabled, double now);
    IDWriteTextLayout* paragraph(const std::wstring& text, float size, DWRITE_FONT_WEIGHT weight, float width, float lineHeight, bool centred);
    void addRegion(Part part, int index, D2D1_RECT_F rect);
    void layoutWindow();
    void paint();
    void schedule();
    bool animating(double now) const;
    ID2D1PathGeometry* path(const char* key, const char* data);
    Region* hitTest(float x, float y);
    void pressed(Part part, int index);
    LRESULT handle_message(UINT message, WPARAM wparam, LPARAM lparam);
};
