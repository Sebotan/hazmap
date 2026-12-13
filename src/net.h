#pragma once
#include "util.h"

#include <winhttp.h>

#include <mutex>
#include <string>

struct HttpResponse {
    int status = 0;
    Bytes body;
    std::string text() const { return std::string(body.begin(), body.end()); }
    bool ok() const { return status >= 200 && status < 300; }
};

HttpResponse httpGet(const std::string& url);
HttpResponse httpPostJson(const std::string& url, const std::string& json);

class WebSocket {
public:
    WebSocket() = default;
    ~WebSocket();
    WebSocket(const WebSocket&) = delete;
    WebSocket& operator=(const WebSocket&) = delete;

    bool connect(const std::string& host, int port, const std::string& path, const std::string& headers);
    bool send(const Bytes& message);
    bool sendText(const std::string& message);
    bool receive(Bytes& message);
    void close();
    bool isOpen() const { return socket != nullptr; }

private:
    HINTERNET session = nullptr;
    HINTERNET connection = nullptr;
    HINTERNET socket = nullptr;
    std::mutex sendLock;
};
