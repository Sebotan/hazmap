#include "util.h"

#include <shlobj.h>

#include <chrono>
#include <cstdio>
#include <fstream>
#include <mutex>

namespace {

std::filesystem::path knownFolder(REFKNOWNFOLDERID id) {
    PWSTR raw = nullptr;
    std::filesystem::path path;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &raw))) path = raw;
    CoTaskMemFree(raw);
    return path;
}

std::mutex logLock;
const wchar_t* logName = nullptr;

}

std::wstring widen(const std::string& text) {
    if (text.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring result(size, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), size);
    return result;
}

std::string narrow(const std::wstring& text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string result(size, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), size, nullptr, nullptr);
    return result;
}

std::filesystem::path appFolder() {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    return std::filesystem::path(path).parent_path();
}

bool isDev() {
    static const bool dev = std::wstring(GetCommandLineW()).find(L"--dev") != std::wstring::npos;
    return dev;
}

std::filesystem::path dataFolder() {
    auto folder = knownFolder(FOLDERID_RoamingAppData) / (isDev() ? L"hazmap-native-dev" : L"Hazmap Native");
    wchar_t custom[MAX_PATH] = {};
    if (isDev() && GetEnvironmentVariableW(L"HAZMAP_DATA", custom, MAX_PATH)) folder = custom;
    return folder;
}

std::filesystem::path logFolder() {
    const auto folder = knownFolder(FOLDERID_LocalAppData) / L"Hazmap Native";
    std::filesystem::create_directories(folder);
    return folder;
}

void setLogName(const wchar_t* name) {
    logName = name;
}

void logLine(const std::string& message) {
    static const auto file = logFolder() / (logName ? logName : isDev() ? L"hazmap-dev.log" : L"hazmap.log");
    static bool cleared = false;
    std::lock_guard<std::mutex> lock(logLock);
    std::ofstream out(file, cleared ? std::ios::app : std::ios::trunc);
    cleared = true;
    SYSTEMTIME time;
    GetLocalTime(&time);
    char stamp[32];
    std::snprintf(stamp, sizeof stamp, "%02u:%02u:%02u.%03u ", time.wHour, time.wMinute, time.wSecond, time.wMilliseconds);
    out << stamp << message << '\n';
}

Bytes readFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return Bytes(std::istreambuf_iterator<char>(in), {});
}

bool writeFile(const std::filesystem::path& path, const Bytes& data) {
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    return static_cast<bool>(out);
}

std::string base64Encode(const Bytes& data) {
    static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((data.size() + 2) / 3 * 4);
    for (size_t i = 0; i < data.size(); i += 3) {
        const std::uint32_t chunk = (data[i] << 16) | (i + 1 < data.size() ? data[i + 1] << 8 : 0) | (i + 2 < data.size() ? data[i + 2] : 0);
        out += alphabet[(chunk >> 18) & 63];
        out += alphabet[(chunk >> 12) & 63];
        out += i + 1 < data.size() ? alphabet[(chunk >> 6) & 63] : '=';
        out += i + 2 < data.size() ? alphabet[chunk & 63] : '=';
    }
    return out;
}

std::string base64UrlEncode(const std::string& text) {
    std::string out = base64Encode(Bytes(text.begin(), text.end()));
    for (char& c : out) {
        if (c == '+') c = '-';
        else if (c == '/') c = '_';
    }
    while (!out.empty() && out.back() == '=') out.pop_back();
    return out;
}

std::string urlEncode(const std::string& text) {
    static const char hex[] = "0123456789ABCDEF";
    std::string out;
    for (const unsigned char c : text) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out += static_cast<char>(c);
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

double nowSeconds() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}
