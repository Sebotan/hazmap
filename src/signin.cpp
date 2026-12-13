#include "signin.h"

#include "json.h"
#include "net.h"
#include "util.h"

#include <atomic>
#include <thread>

namespace {

constexpr char LOGIN_URL[] = "https://companion-rust.facepunch.com/login-direct?returnUrl=https%3A%2F%2Fapp.playrust.com%2F";
constexpr char DONE_PAGE[] =
    "<!DOCTYPE html><html><head><title>Hazmap</title></head>"
    "<body style=\"margin:0;height:100vh;display:grid;place-items:center;background:#000;color:#fff;font:600 14px 'Segoe UI',sans-serif\">"
    "Signed in. You can close this window.</body></html>";

std::atomic<HANDLE> activeJob{nullptr};
std::atomic<bool> cancelled{false};

std::wstring edgePath() {
    wchar_t path[MAX_PATH];
    DWORD size = sizeof path;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\msedge.exe", nullptr, RRF_RT_REG_SZ, nullptr, path, &size) ==
        ERROR_SUCCESS) {
        return path;
    }
    for (const auto* folder : {L"C:\\Program Files (x86)\\Microsoft\\Edge\\Application\\msedge.exe", L"C:\\Program Files\\Microsoft\\Edge\\Application\\msedge.exe"}) {
        if (std::filesystem::exists(folder)) return folder;
    }
    return {};
}

std::filesystem::path freshProfile() {
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator(logFolder(), error)) {
        if (entry.is_directory() && entry.path().filename().wstring().rfind(L"signin-", 0) == 0) std::filesystem::remove_all(entry.path(), error);
    }
    const auto folder = logFolder() / (L"signin-" + std::to_wstring(GetTickCount64()));
    std::filesystem::create_directories(folder);
    return folder;
}

void removeProfile(const std::filesystem::path& folder) {
    for (int attempt = 0; attempt < 20; ++attempt) {
        std::error_code error;
        std::filesystem::remove_all(folder, error);
        if (!error) return;
        Sleep(250);
    }
    logLine("could not remove the sign-in profile");
}

HANDLE launchEdge(const std::filesystem::path& profile) {
    const std::wstring edge = edgePath();
    if (edge.empty()) {
        logLine("sign-in: Microsoft Edge not found");
        return nullptr;
    }
    RECT area{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
    const int width = 520;
    const int height = 820;
    const int x = area.left + (area.right - area.left - width) / 2;
    const int y = area.top + (area.bottom - area.top - height) / 2;
    std::wstring command = L"\"" + edge + L"\" --user-data-dir=\"" + profile.wstring() +
                           L"\" --remote-debugging-port=0 --remote-allow-origins=http://127.0.0.1 --no-first-run --no-default-browser-check"
                           L" --disable-sync --disable-features=msEdgeSidebarV2,msHubApps --app=about:blank --window-size=" +
                           std::to_wstring(width) + L"," + std::to_wstring(height) + L" --window-position=" + std::to_wstring(x) + L"," + std::to_wstring(y);
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits);
    STARTUPINFOW startup{sizeof startup};
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr, nullptr, &startup, &process)) {
        logLine("sign-in: could not start Edge");
        CloseHandle(job);
        return nullptr;
    }
    AssignProcessToJobObject(job, process.hProcess);
    ResumeThread(process.hThread);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return job;
}

bool readDevToolsPort(const std::filesystem::path& profile, int& port) {
    for (int attempt = 0; attempt < 100 && !cancelled; ++attempt) {
        const Bytes raw = readFile(profile / L"DevToolsActivePort");
        const std::string text(raw.begin(), raw.end());
        if (!text.empty() && text.find('\n') != std::string::npos) {
            port = std::atoi(text.c_str());
            return port > 0;
        }
        Sleep(150);
    }
    return false;
}

std::string pageSocketPath(int port) {
    for (int attempt = 0; attempt < 40 && !cancelled; ++attempt) {
        const HttpResponse response = httpGet("http://127.0.0.1:" + std::to_string(port) + "/json/list");
        const Json pages = Json::parse(response.text());
        for (const Json& page : pages.items) {
            if (page["type"].stringOr("") != "page") continue;
            const std::string url = page["webSocketDebuggerUrl"].stringOr("");
            const size_t path = url.find("/devtools/");
            if (path != std::string::npos) return url.substr(path);
        }
        Sleep(150);
    }
    return {};
}

std::string codeFrom(const std::string& fragment) {
    const size_t start = fragment.find("code=");
    if (start == std::string::npos) return {};
    const size_t end = fragment.find('&', start);
    return fragment.substr(start + 5, end == std::string::npos ? std::string::npos : end - start - 5);
}

std::string waitForCode(WebSocket& socket) {
    socket.sendText(R"({"id":1,"method":"Fetch.enable","params":{"patterns":[{"urlPattern":"https://app.playrust.com/*","requestStage":"Request"}]}})");
    socket.sendText(std::string(R"({"id":2,"method":"Page.navigate","params":{"url":")") + LOGIN_URL + "\"}}");
    socket.sendText(R"({"id":5,"method":"Page.bringToFront"})");
    Bytes message;
    while (!cancelled && socket.receive(message)) {
        const Json event = Json::parse(std::string(message.begin(), message.end()));
        if (event["method"].stringOr("") != "Fetch.requestPaused") continue;
        const Json& params = event["params"];
        const std::string id = jsonQuote(params["requestId"].stringOr(""));
        const std::string code = codeFrom(params["request"]["urlFragment"].stringOr(""));
        if (code.empty()) {
            socket.sendText(R"({"id":3,"method":"Fetch.continueRequest","params":{"requestId":)" + id + "}}");
            continue;
        }
        const std::string body = base64Encode(Bytes(DONE_PAGE, DONE_PAGE + sizeof DONE_PAGE - 1));
        socket.sendText(R"({"id":4,"method":"Fetch.fulfillRequest","params":{"requestId":)" + id +
                        R"(,"responseCode":200,"responseHeaders":[{"name":"Content-Type","value":"text/html; charset=utf-8"}],"body":")" + body + "\"}}");
        return code;
    }
    return {};
}

}

std::string signInWithSteam() {
    cancelled = false;
    const auto profile = freshProfile();
    HANDLE job = launchEdge(profile);
    if (!job) {
        removeProfile(profile);
        return {};
    }
    activeJob = job;
    std::string code;
    int port = 0;
    if (readDevToolsPort(profile, port)) {
        const std::string path = pageSocketPath(port);
        WebSocket socket;
        if (!path.empty() && socket.connect("127.0.0.1", port, path, {})) code = waitForCode(socket);
        if (!code.empty()) Sleep(1200);
        socket.close();
    } else {
        logLine("sign-in: Edge did not open a debugging port");
    }
    activeJob = nullptr;
    CloseHandle(job);
    removeProfile(profile);
    logLine(code.empty() ? "sign-in: window closed" : "sign-in: got a code");
    return code;
}

void showSignInWindow() {
    HANDLE job = activeJob.load();
    if (!job) return;
    EnumWindows(
        [](HWND window, LPARAM data) -> BOOL {
            if (!IsWindowVisible(window) || GetWindow(window, GW_OWNER)) return TRUE;
            DWORD id = 0;
            GetWindowThreadProcessId(window, &id);
            HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id);
            if (!process) return TRUE;
            BOOL inside = FALSE;
            IsProcessInJob(process, reinterpret_cast<HANDLE>(data), &inside);
            CloseHandle(process);
            if (!inside) return TRUE;
            if (IsIconic(window)) ShowWindow(window, SW_RESTORE);
            SetForegroundWindow(window);
            return FALSE;
        },
        reinterpret_cast<LPARAM>(job));
}

void cancelSignIn() {
    cancelled = true;
    if (HANDLE job = activeJob.load()) TerminateJobObject(job, 0);
}
