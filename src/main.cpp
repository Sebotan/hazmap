#include "assets.h"
#include "overlay.h"
#include "rustplus.h"
#include "settingsui.h"
#include "traymenu.h"
#include "setup.h"
#include "store.h"

#include <objbase.h>
#include <shellapi.h>
#include <tlhelp32.h>

namespace {

constexpr UINT WM_TRAY = WM_APP + 20;
constexpr UINT WM_RUST = WM_APP + 21;
constexpr UINT WM_ASSETS = WM_APP + 22;
constexpr UINT_PTR RUST_TIMER = 1;
constexpr UINT_PTR FOCUS_TIMER = 2;
constexpr wchar_t RUST_PLUS[] = L"https://app.playrust.com/";
constexpr wchar_t HELP_PAGE[] = L"https://sebotan.github.io/hazmap/";

HINSTANCE module = nullptr;
HWND host = nullptr;
RustPlus rust;
Overlay overlay;
SettingsWindow settings;
TrayMenu trayMenu;
LiveData live;
NOTIFYICONDATAW tray{};
bool loggingOut = false;
bool rustOpen = true;
bool inFront = true;
HWINEVENTHOOK focusWatch = nullptr;

// 0 when rust isnt running
DWORD rustProcess() {
    static DWORD last = 0;
    HANDLE list = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (list == INVALID_HANDLE_VALUE) return last;
    PROCESSENTRY32W entry{sizeof entry};
    last = 0;
    for (BOOL more = Process32FirstW(list, &entry); more && !last; more = Process32NextW(list, &entry)) {
        if (_wcsicmp(entry.szExeFile, L"RustClient.exe") == 0) last = entry.th32ProcessID;
    }
    CloseHandle(list);
    return last;
}

void watchRust();

void CALLBACK focusMoved(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD) {
    watchRust();
    // windows can be mid switch here so look again in a moment
    SetTimer(host, FOCUS_TIMER, 150, nullptr);
}

// our own settings count too so you can still see the map while changing it
void checkFocus(DWORD rustId) {
    HWND front = GetForegroundWindow();
    if (!front) return;
    DWORD owner = 0;
    GetWindowThreadProcessId(front, &owner);
    inFront = settings.isActive() || (rustId && owner == rustId);
}

// with rust on we just hide and go quiet when the game isnt running
void watchRust() {
    const bool waiting = store::get().withRust;
    const bool focus = store::get().focus;
    if (waiting || focus) SetTimer(host, RUST_TIMER, 2000, nullptr);
    else KillTimer(host, RUST_TIMER);
    if (focus && !focusWatch) {
        focusWatch = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, focusMoved, 0, 0, WINEVENT_OUTOFCONTEXT);
    } else if (!focus && focusWatch) {
        UnhookWinEvent(focusWatch);
        focusWatch = nullptr;
    }
    const DWORD rustId = waiting || focus ? rustProcess() : 0;
    const bool open = !waiting || rustId;
    if (focus) checkFocus(rustId);
    if (open != rustOpen) logLine(open ? "rust opened" : "waiting for rust");
    rustOpen = open;
    overlay.hold(!open || (focus && !inFront));
    rust.setPaused(!open);
}

SettingsView settingsView() {
    SettingsView view;
    view.screen = primaryScreen();
    view.square = placeSquare(view.screen);
    view.settings = store::get();
    view.live = live;
    return view;
}

void refreshSettings() {
    if (settings.isOpen()) settings.update(settingsView());
}

void openWeb(const wchar_t* url) {
    ShellExecuteW(nullptr, L"open", url, nullptr, nullptr, SW_SHOWNORMAL);
}

HICON trayIcon() {
    const UINT dpi = GetDpiForWindow(host);
    const Image image = gfx::decode(assets::embedded(dpi >= 144 ? assets::Tray2x : assets::Tray));
    if (image.empty()) return LoadIconW(nullptr, IDI_APPLICATION);
    BITMAPV5HEADER header{};
    header.bV5Size = sizeof header;
    header.bV5Width = image.width;
    header.bV5Height = -image.height;
    header.bV5Planes = 1;
    header.bV5BitCount = 32;
    header.bV5Compression = BI_BITFIELDS;
    header.bV5RedMask = 0x00FF0000;
    header.bV5GreenMask = 0x0000FF00;
    header.bV5BlueMask = 0x000000FF;
    header.bV5AlphaMask = 0xFF000000;
    HDC screen = GetDC(nullptr);
    void* bits = nullptr;
    HBITMAP colour = CreateDIBSection(screen, reinterpret_cast<BITMAPINFO*>(&header), DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screen);
    std::vector<std::uint32_t> straight(image.pixels);
    for (std::uint32_t& pixel : straight) {
        const std::uint32_t alpha = pixel >> 24;
        if (alpha == 0 || alpha == 255) continue;
        const auto channel = [&](int shift) { return std::min(255u, ((pixel >> shift) & 255) * 255 / alpha) << shift; };
        pixel = (alpha << 24) | channel(16) | channel(8) | channel(0);
    }
    std::memcpy(bits, straight.data(), straight.size() * 4);
    HBITMAP mask = CreateBitmap(image.width, image.height, 1, 1, nullptr);
    ICONINFO info{TRUE, 0, 0, mask, colour};
    HICON icon = CreateIconIndirect(&info);
    DeleteObject(mask);
    DeleteObject(colour);
    return icon;
}

void addTray() {
    tray.cbSize = sizeof tray;
    tray.hWnd = host;
    tray.uID = 1;
    tray.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    tray.uCallbackMessage = WM_TRAY;
    tray.hIcon = trayIcon();
    wcscpy_s(tray.szTip, isDev() ? L"Hazmap (dev)" : L"Hazmap");
    Shell_NotifyIconW(NIM_ADD, &tray);
}

void showTrayMenu() {
    if (trayMenu.isOpen()) {
        trayMenu.hide();
        return;
    }
    POINT cursor;
    GetCursorPos(&cursor);
    SetForegroundWindow(host);
    trayMenu.onPick = [](TrayMenu::Item item) {
        if (item == TrayMenu::Settings) settings.open(module, settingsView());
        else PostMessageW(host, WM_CLOSE, 0, 0);
    };
    trayMenu.show(module, cursor);
}

void moveSquare(std::optional<int> size, int x, int y) {
    Settings next = store::get();
    next.x = x;
    next.y = y;
    if (size) next.size = *size;
    store::set(next);
    overlay.place();
    refreshSettings();
}

bool handedOver = false;

// start the installer while we still have focus or uac ends up in the taskbar
void logOut() {
    if (loggingOut) return;
    loggingOut = true;
    std::error_code missing;
    const auto installer = setup::installerPath();
    if (!isDev() && std::filesystem::exists(installer, missing)) {
        AllowSetForegroundWindow(ASFW_ANY);
        handedOver = setup::launch(installer, L"--reset");
    }
    logLine("log out: handing over to the installer");
    DestroyWindow(host);
}

void startOver() {
    setup::wipeUserData();
    if (handedOver) return;
    wchar_t self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    setup::launch(self, L"");
}

void wireSettings() {
    settings.onPosition = [](int x, int y) { moveSquare(std::nullopt, x, y); };
    settings.onSize = [](int size, int x, int y) { moveSquare(size, x, y); };
    settings.onColours = [](Colours colours) {
        Settings next = store::get();
        next.colours = colours;
        store::set(next);
        overlay.coloursChanged();
        refreshSettings();
    };
    settings.onPlayers = [](int percent) {
        Settings next = store::get();
        next.players = percent;
        store::set(next);
        overlay.playersChanged();
        refreshSettings();
    };
    settings.onOption = [](int option) {
        Settings next = store::get();
        if (option == 0) next.withRust = !next.withRust;
        if (option == 1) next.clock = !next.clock;
        if (option == 2) next.playerCount = !next.playerCount;
        if (option == 3) next.focus = !next.focus;
        store::set(next);
        if (option == 0) {
            if (!isDev()) setup::startWithWindows(next.withRust);
            watchRust();
        } else if (option == 3) {
            watchRust();
        } else {
            overlay.badgesChanged();
        }
        refreshSettings();
    };
    settings.onServer = [](const std::string& id) { rust.switchServer(id); };
    settings.onRefresh = [] { rust.refreshServers(); };
    settings.onPair = [] { openWeb(RUST_PLUS); };
    settings.onHelp = [] { openWeb(HELP_PAGE); };
    settings.onSignIn = [] { rust.signIn(); };
    settings.onSignOut = logOut;
    settings.onCancelSignIn = [] { rust.cancelLogin(); };
    overlay.onOpenSettings = [] { settings.open(module, settingsView()); };
    overlay.onSignIn = [] { rust.signIn(); };
    overlay.onOpenRust = [] { openWeb(RUST_PLUS); };
}

LRESULT CALLBACK hostProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    static UINT taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    switch (message) {
    case WM_TRAY:
        if (LOWORD(lparam) == WM_LBUTTONUP || LOWORD(lparam) == WM_RBUTTONUP) showTrayMenu();
        return 0;
    case WM_RUST: {
        const bool wasSignedOut = live.state == LinkState::Login;
        live = rust.snapshot();
        overlay.update(live);
        refreshSettings();
        if (live.state == LinkState::Login && !wasSignedOut && !settings.isOpen()) settings.open(module, settingsView());
        return 0;
    }
    case WM_TIMER:
        if (wparam == FOCUS_TIMER) KillTimer(host, FOCUS_TIMER);
        if (wparam == RUST_TIMER || wparam == FOCUS_TIMER) watchRust();
        return 0;
    case WM_ASSETS:
        assets::install();
        overlay.assetsChanged();
        return 0;
    case WM_DISPLAYCHANGE:
    case WM_DPICHANGED:
    case WM_SETTINGCHANGE:
        overlay.place();
        refreshSettings();
        return 0;
    case WM_DESTROY:
        Shell_NotifyIconW(NIM_DELETE, &tray);
        settings.close();
        PostQuitMessage(0);
        return 0;
    default:
        if (message == taskbarCreated) {
            Shell_NotifyIconW(NIM_ADD, &tray);
            return 0;
        }
        break;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    module = instance;
    int count = 0;
    LPWSTR* args = CommandLineToArgvW(GetCommandLineW(), &count);
    const auto arg = [&](int i) { return std::wstring(i < count ? args[i] : L""); };
    const auto number = [&](int i) { return static_cast<unsigned long long>(std::wcstoull(arg(i).c_str(), nullptr, 10)); };
    for (int i = 1; i < count; ++i) {
        if (std::wstring(args[i]) != L"--after") continue;
        if (HANDLE previous = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(number(i + 1)))) {
            WaitForSingleObject(previous, 15000);
            CloseHandle(previous);
        }
    }
    LocalFree(args);
    HANDLE single = CreateMutexW(nullptr, TRUE, isDev() ? L"Local\\HazmapNativeDev" : L"Local\\HazmapNative");
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    logLine(isDev() ? "hazmap native (dev) starting" : "hazmap native starting");

    WNDCLASSW hostClass{};
    hostClass.lpfnWndProc = hostProc;
    hostClass.hInstance = instance;
    hostClass.lpszClassName = L"HazmapNativeHost";
    RegisterClassW(&hostClass);
    host = CreateWindowExW(WS_EX_TOOLWINDOW, hostClass.lpszClassName, L"Hazmap", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, nullptr);

    assets::install();
    assets::fetch(host, WM_ASSETS);
    wireSettings();
    if (!overlay.create(instance)) {
        logLine("could not create the minimap window");
        return 1;
    }
    addTray();
    if (!isDev()) setup::startWithWindows(store::get().withRust);
    watchRust();
    rust.start(host, WM_RUST);
    if (wcsstr(GetCommandLineW(), L"--settings")) settings.open(module, settingsView());

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    logLine("quit");
    HANDLE stopper = CreateThread(
        nullptr, 0,
        [](void*) -> DWORD {
            rust.stop();
            return 0;
        },
        nullptr, 0, nullptr);
    WaitForSingleObject(stopper, 2000);
    CloseHandle(single);
    if (loggingOut) startOver();
    ExitProcess(0);
}
