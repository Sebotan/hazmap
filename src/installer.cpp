#include "settingsui.h"
#include "setup.h"

#include <objbase.h>
#include <shellapi.h>

#include <thread>

namespace {

constexpr UINT WM_SETUP = WM_APP + 23;
constexpr UINT WM_RESET_DONE = WM_APP + 24;
constexpr UINT WM_UNINSTALL_DONE = WM_APP + 25;

HINSTANCE module = nullptr;
HWND host = nullptr;
SettingsWindow window;
InstallView install;
bool leaving = false;

SettingsView view() {
    SettingsView next;
    next.screen = primaryScreen();
    next.square = placeSquare(next.screen);
    next.offerTopmost = true;
    next.install = install;
    next.live.state = LinkState::Login;
    return next;
}

void refresh() {
    if (window.isOpen()) window.update(view());
}

void openHazmap(const std::filesystem::path& hazmap) {
    if (!setup::launch(hazmap, L"")) {
        install = {};
        install.problem = L"Hazmap was installed but couldn't be opened. Open it from the Start menu.";
        refresh();
        return;
    }
    leaving = true;
    DestroyWindow(host);
}

void progress(WPARAM step, LPARAM code) {
    switch (step) {
    case setup::CertificateMade:
    case setup::Signed:
    case setup::KeyDeleted:
    case setup::Copied:
        install.stage = InstallStage::Working;
        install.steps = std::max(install.steps, static_cast<int>(step));
        break;
    case setup::Installed:
        setup::finishInstall(setup::topExe());
        if (install.updating) {
            logLine("always-on-top updated");
            openHazmap(setup::topExe());
            return;
        }
        install.stage = InstallStage::Done;
        install.steps = 4;
        logLine("always-on-top installed");
        break;
    case setup::InstallDeclined:
        if (install.updating && !setup::installedHazmap().empty()) {
            logLine("update: permission not given, opening the installed Hazmap");
            openHazmap(setup::installedHazmap());
            return;
        }
        install = {};
        install.problem = L"Windows permission wasn't given, so nothing was installed.";
        logLine("always-on-top: permission not given");
        break;
    case setup::InstallFailed:
        install = {};
        install.problem = L"Couldn't install: " + setup::describe(code);
        logLine("always-on-top failed: " + narrow(setup::describe(code)));
        break;
    default:
        return;
    }
    refresh();
}

void wire() {
    window.onInstallTopmost = [] {
        if (install.stage != InstallStage::None) return;
        setup::closeRunningHazmap();
        install = {};
        install.stage = InstallStage::Prompt;
        refresh();
        setup::bringToFront(window.window());
        setup::startInstall(host, WM_SETUP, window.window());
    };
    window.onSkipTopmost = [] {
        if (install.stage != InstallStage::None) return;
        setup::closeRunningHazmap();
        const HRESULT result = setup::installPlain();
        if (FAILED(result)) {
            install = {};
            install.problem = L"Couldn't install: " + setup::describe(result);
            logLine("plain install failed: " + narrow(setup::describe(result)));
            refresh();
            return;
        }
        setup::finishInstall(setup::plainExe());
        openHazmap(setup::plainExe());
    };
    window.onContinueInstalled = [] { openHazmap(setup::topExe()); };
    window.onClosed = [] {
        if (!leaving) DestroyWindow(host);
    };
}

LRESULT CALLBACK hostProc(HWND handle, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_SETUP:
        progress(wparam, lparam);
        return 0;
    case WM_RESET_DONE: {
        const auto result = static_cast<HRESULT>(lparam);
        install = {};
        if (result == HRESULT_FROM_WIN32(ERROR_CANCELLED)) install.problem = L"Windows permission wasn't given, so always-on-top is still installed.";
        else if (FAILED(result)) install.problem = L"Couldn't remove always-on-top: " + setup::describe(result);
        refresh();
        return 0;
    }
    case WM_UNINSTALL_DONE: {
        const auto result = static_cast<HRESULT>(lparam);
        leaving = true;
        if (SUCCEEDED(result)) {
            window.close();
            ExitProcess(setup::uninstall());
        }
        const std::wstring why = result == HRESULT_FROM_WIN32(ERROR_CANCELLED)
                                     ? L"Windows permission wasn't given, so nothing was removed. Uninstall again to try again."
                                     : L"Couldn't remove Hazmap: " + setup::describe(result);
        MessageBoxW(window.window(), why.c_str(), L"Hazmap", MB_OK | MB_ICONINFORMATION);
        DestroyWindow(host);
        return 0;
    }
    case WM_DESTROY:
        leaving = true;
        window.close();
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(handle, message, wparam, lparam);
    }
}

}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    module = instance;
    setLogName(L"installer.log");
    int count = 0;
    LPWSTR* args = CommandLineToArgvW(GetCommandLineW(), &count);
    const auto arg = [&](int i) { return std::wstring(i < count ? args[i] : L""); };
    const auto number = [&](int i) { return static_cast<unsigned long long>(std::wcstoull(arg(i).c_str(), nullptr, 10)); };
    bool reset = false;
    bool removing = false;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    for (int i = 1; i < count; ++i) {
        const std::wstring flag = args[i];
        if (flag == L"--machine-install") return setup::machineInstall(reinterpret_cast<HWND>(number(i + 1)), static_cast<UINT>(number(i + 2)));
        if (flag == L"--machine-reset") return setup::machineReset();
        if (flag == L"--uninstall") removing = true;
        if (flag == L"--test-sign") return setup::testSign(arg(i + 1));
        if (flag == L"--reset") reset = true;
        if (flag == L"--after") {
            if (HANDLE previous = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(number(i + 1)))) {
                WaitForSingleObject(previous, 15000);
                CloseHandle(previous);
            }
        }
    }
    LocalFree(args);
    if (removing && !setup::alwaysOnTopInstalled()) return setup::uninstall();

    HANDLE single = CreateMutexW(nullptr, TRUE, L"Local\\HazmapInstaller");
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    logLine(removing ? "installer starting (uninstall)" : reset ? "installer starting (reset)" : "installer starting");

    bool update = false;
    if (!reset && !removing) {
        if (const auto hazmap = setup::installedHazmap(); !hazmap.empty()) {
            if (setup::installedIsCurrent()) {
                setup::launch(hazmap, L"");
                CloseHandle(single);
                return 0;
            }
            if (hazmap == setup::plainExe()) {
                logLine("updating Hazmap");
                setup::closeRunningHazmap();
                const HRESULT result = setup::installPlain();
                if (SUCCEEDED(result)) setup::finishInstall(hazmap);
                else logLine("update failed: " + narrow(setup::describe(result)));
                setup::launch(hazmap, L"");
                CloseHandle(single);
                return 0;
            }
            logLine("updating always-on-top Hazmap");
            update = true;
        }
    }

    WNDCLASSW hostClass{};
    hostClass.lpfnWndProc = hostProc;
    hostClass.hInstance = instance;
    hostClass.lpszClassName = L"HazmapInstallerHost";
    RegisterClassW(&hostClass);
    host = CreateWindowExW(WS_EX_TOOLWINDOW, hostClass.lpszClassName, L"Hazmap installer", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, nullptr);
    wire();
    if (reset || update || removing) install.stage = InstallStage::Prompt;
    install.updating = update;
    install.uninstalling = removing;
    window.open(module, view());
    if (update) {
        setup::bringToFront(window.window());
        setup::startInstall(host, WM_SETUP, window.window());
    }
    if (removing) {
        const HWND owner = window.window();
        setup::bringToFront(owner);
        std::thread([owner] {
            const HRESULT result = setup::removeAlwaysOnTop(owner);
            PostMessageW(host, WM_UNINSTALL_DONE, 0, static_cast<LPARAM>(result));
        }).detach();
    }
    if (reset) {
        const HWND owner = window.window();
        setup::bringToFront(owner);
        std::thread([owner] {
            CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            const HRESULT result = setup::resetAll(owner);
            PostMessageW(host, WM_RESET_DONE, 0, static_cast<LPARAM>(result));
            CoUninitialize();
        }).detach();
    }

    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    logLine("installer closing");
    CloseHandle(single);
    return 0;
}
