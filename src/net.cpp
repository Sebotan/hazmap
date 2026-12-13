#include "net.h"

namespace {

constexpr wchar_t USER_AGENT[] = L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/140.0.0.0 Safari/537.36";

struct Handle {
    HINTERNET value = nullptr;
    ~Handle() {
        if (value) WinHttpCloseHandle(value);
    }
};

struct ParsedUrl {
    std::wstring host;
    std::wstring path;
    INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT;
    bool secure = true;
};

bool parseUrl(const std::string& url, ParsedUrl& out) {
    const std::wstring wide = widen(url);
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof parts;
    wchar_t host[256];
    wchar_t path[4096];
    parts.lpszHostName = host;
    parts.dwHostNameLength = 256;
    parts.lpszUrlPath = path;
    parts.dwUrlPathLength = 4096;
    parts.dwExtraInfoLength = 1;
    if (!WinHttpCrackUrl(wide.c_str(), 0, 0, &parts)) return false;
    out.host.assign(host, parts.dwHostNameLength);
    out.path.assign(path, parts.dwUrlPathLength);
    if (parts.lpszExtraInfo) out.path.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
    out.port = parts.nPort;
    out.secure = parts.nScheme == INTERNET_SCHEME_HTTPS;
    return true;
}

HttpResponse request(const std::string& method, const std::string& url, const std::string& body, const std::wstring& headers) {
    HttpResponse response;
    ParsedUrl parsed;
    if (!parseUrl(url, parsed)) return response;
    Handle session{WinHttpOpen(USER_AGENT, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!session.value) return response;
    WinHttpSetTimeouts(session.value, 8000, 8000, 10000, 15000);
    Handle connection{WinHttpConnect(session.value, parsed.host.c_str(), parsed.port, 0)};
    if (!connection.value) return response;
    const std::wstring verb = widen(method);
    Handle call{WinHttpOpenRequest(connection.value, verb.c_str(), parsed.path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                   WINHTTP_DEFAULT_ACCEPT_TYPES, parsed.secure ? WINHTTP_FLAG_SECURE : 0)};
    if (!call.value) return response;
    DWORD decompression = WINHTTP_DECOMPRESSION_FLAG_ALL;
    WinHttpSetOption(call.value, WINHTTP_OPTION_DECOMPRESSION, &decompression, sizeof decompression);
    DWORD noCookies = WINHTTP_DISABLE_COOKIES;
    WinHttpSetOption(call.value, WINHTTP_OPTION_DISABLE_FEATURE, &noCookies, sizeof noCookies);
    const BOOL sent = WinHttpSendRequest(call.value, headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str(),
                                         headers.empty() ? 0 : static_cast<DWORD>(-1L),
                                         body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(body.data()),
                                         static_cast<DWORD>(body.size()), static_cast<DWORD>(body.size()), 0);
    if (!sent || !WinHttpReceiveResponse(call.value, nullptr)) return response;
    DWORD status = 0;
    DWORD size = sizeof status;
    WinHttpQueryHeaders(call.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX);
    response.status = static_cast<int>(status);
    for (;;) {
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(call.value, &available) || available == 0) break;
        const size_t offset = response.body.size();
        response.body.resize(offset + available);
        DWORD read = 0;
        if (!WinHttpReadData(call.value, response.body.data() + offset, available, &read)) break;
        response.body.resize(offset + read);
    }
    return response;
}

}

HttpResponse httpGet(const std::string& url) {
    return request("GET", url, {}, {});
}

HttpResponse httpPostJson(const std::string& url, const std::string& json) {
    return request("POST", url, json, L"Content-Type: application/json\r\nAccept: application/json\r\n");
}

WebSocket::~WebSocket() {
    close();
}

bool WebSocket::connect(const std::string& host, int port, const std::string& path, const std::string& headers) {
    close();
    session = WinHttpOpen(USER_AGENT, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) return false;
    WinHttpSetTimeouts(session, 8000, 8000, 10000, 0);
    const std::wstring wideHost = widen(host);
    const bool secure = port == INTERNET_DEFAULT_HTTPS_PORT;
    connection = WinHttpConnect(session, wideHost.c_str(), static_cast<INTERNET_PORT>(port), 0);
    if (!connection) return close(), false;
    const std::wstring widePath = widen(path);
    Handle call{WinHttpOpenRequest(connection, L"GET", widePath.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, secure ? WINHTTP_FLAG_SECURE : 0)};
    if (!call.value) return close(), false;
    if (!WinHttpSetOption(call.value, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0)) return close(), false;
    const std::wstring wideHeaders = widen(headers);
    if (!WinHttpSendRequest(call.value, wideHeaders.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : wideHeaders.c_str(), wideHeaders.empty() ? 0 : static_cast<DWORD>(-1L),
                            WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) return close(), false;
    if (!WinHttpReceiveResponse(call.value, nullptr)) return close(), false;
    DWORD status = 0;
    DWORD size = sizeof status;
    WinHttpQueryHeaders(call.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX);
    if (status != 101) {
        logLine("websocket refused: " + std::to_string(status));
        return close(), false;
    }
    socket = WinHttpWebSocketCompleteUpgrade(call.value, 0);
    if (!socket) return close(), false;
    return true;
}

bool WebSocket::send(const Bytes& message) {
    std::lock_guard<std::mutex> lock(sendLock);
    if (!socket) return false;
    return WinHttpWebSocketSend(socket, WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE, const_cast<std::uint8_t*>(message.data()),
                                static_cast<DWORD>(message.size())) == NO_ERROR;
}

bool WebSocket::sendText(const std::string& message) {
    std::lock_guard<std::mutex> lock(sendLock);
    if (!socket) return false;
    return WinHttpWebSocketSend(socket, WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE, const_cast<char*>(message.data()),
                                static_cast<DWORD>(message.size())) == NO_ERROR;
}

bool WebSocket::receive(Bytes& message) {
    message.clear();
    std::uint8_t buffer[16384];
    for (;;) {
        if (!socket) return false;
        DWORD read = 0;
        WINHTTP_WEB_SOCKET_BUFFER_TYPE type{};
        if (WinHttpWebSocketReceive(socket, buffer, sizeof buffer, &read, &type) != NO_ERROR) return false;
        if (type == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) return false;
        message.insert(message.end(), buffer, buffer + read);
        if (type == WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE || type == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE) return true;
    }
}

void WebSocket::close() {
    if (socket) {
        WinHttpWebSocketClose(socket, WINHTTP_WEB_SOCKET_SUCCESS_CLOSE_STATUS, nullptr, 0);
        WinHttpCloseHandle(socket);
        socket = nullptr;
    }
    if (connection) WinHttpCloseHandle(connection);
    if (session) WinHttpCloseHandle(session);
    connection = nullptr;
    session = nullptr;
}
