#pragma once
#include <windows.h>

#include <filesystem>
#include <string>

namespace setup {

enum Progress : WPARAM {
    CertificateMade = 1,
    Signed = 2,
    KeyDeleted = 3,
    Copied = 4,
    Installed = 10,
    InstallDeclined = 11,
    InstallFailed = 12,
};

bool alwaysOnTop();
std::wstring describe(LPARAM code);
bool launch(const std::filesystem::path& exe, const std::wstring& extra);
void wipeUserData();
void startWithWindows(bool on);
std::filesystem::path installerPath();

std::filesystem::path topExe();
std::filesystem::path plainExe();
std::filesystem::path installedHazmap();
bool installedIsCurrent();
void closeRunningHazmap();
void startInstall(HWND notify, UINT message, HWND owner);
void bringToFront(HWND window);
HRESULT installPlain();
void finishInstall(const std::filesystem::path& hazmap);
HRESULT resetAll(HWND owner);
bool alwaysOnTopInstalled();
HRESULT removeAlwaysOnTop(HWND owner);
int uninstall();

int machineInstall(HWND window, UINT message);
int machineReset();
int testSign(const std::filesystem::path& file);

}
