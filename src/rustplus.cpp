#include "rustplus.h"

#include "json.h"
#include "signin.h"
#include "store.h"

#include <algorithm>
#include <regex>

namespace {

constexpr char API[] = "https://companion-rust.facepunch.com";
constexpr char RELAY_HOST[] = "companion-rust.facepunch.com";
constexpr char PROTOCOL_VERSION[] = "1796442656035";
constexpr double MARKERS_EVERY = 3;
constexpr double TEAM_EVERY = 30;
constexpr double TIME_EVERY = 67;
constexpr double INFO_EVERY = 30;
constexpr double CALL_TIMEOUT = 15;
constexpr double MAP_TIMEOUT = 60;

const std::regex SERVER_ID("^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$", std::regex::icase);
const std::regex AVATAR("^https://avatars\\.(akamai\\.|cloudflare\\.)?steamstatic\\.com/[\\w-]+\\.(jpg|png)$");

// steam id is in the token head. only kept in memory
std::uint64_t steamIdFromToken(const std::string& token) {
    const std::string head = token.substr(0, token.find('.'));
    std::string text;
    std::uint32_t buffer = 0;
    int bits = 0;
    for (const char c : head) {
        int value;
        if (c >= 'A' && c <= 'Z') value = c - 'A';
        else if (c >= 'a' && c <= 'z') value = c - 'a' + 26;
        else if (c >= '0' && c <= '9') value = c - '0' + 52;
        else if (c == '-' || c == '+') value = 62;
        else if (c == '_' || c == '/') value = 63;
        else break;
        buffer = (buffer << 6) | static_cast<std::uint32_t>(value);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            text.push_back(static_cast<char>((buffer >> bits) & 0xFF));
        }
    }
    const Json id = Json::parse(text)["steamId"];
    const std::string digits = id.isString() ? id.string : "";
    if (digits.size() != 17 || !std::all_of(digits.begin(), digits.end(), [](char c) { return c >= '0' && c <= '9'; })) return 0;
    return std::strtoull(digits.c_str(), nullptr, 10);
}

std::uint64_t longFrom(const Json& value) {
    if (value.isString()) return std::strtoull(value.string.c_str(), nullptr, 10);
    if (value.isNumber()) return static_cast<std::uint64_t>(value.number);
    const auto low = static_cast<std::uint32_t>(static_cast<std::int64_t>(value["low"].numberOr(0)));
    const auto high = static_cast<std::uint32_t>(static_cast<std::int64_t>(value["high"].numberOr(0)));
    return (static_cast<std::uint64_t>(high) << 32) | low;
}

std::string trimmed(const std::string& text, size_t limit) {
    const size_t start = text.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return {};
    const size_t end = text.find_last_not_of(" \t\r\n");
    return text.substr(start, std::min(limit, end - start + 1));
}

std::filesystem::path mapCache(const std::string& key) {
    const auto folder = logFolder() / L"maps";
    std::filesystem::create_directories(folder);
    return folder / (std::to_wstring(std::hash<std::string>{}(key)) + L".bin");
}

}

void RustPlus::start(HWND notify, UINT message) {
    notifyWindow = notify;
    notifyMessage = message;
    worker = std::thread([this] { run(); });
}

void RustPlus::stop() {
    post(Quit);
    cancelSignIn();
    {
        std::lock_guard<std::mutex> guard(callLock);
        socket.close();
    }
    if (worker.joinable()) worker.join();
    if (signInThread.joinable()) signInThread.join();
}

void RustPlus::signIn() {
    AllowSetForegroundWindow(ASFW_ANY);
    {
        std::lock_guard<std::mutex> guard(lock);
        if (live.state == LinkState::Signing) {
            showSignInWindow();
            return;
        }
    }
    post(SignIn);
}

void RustPlus::cancelLogin() {
    cancelSignIn();
}

void RustPlus::signOut() {
    post(SignOut);
}

void RustPlus::switchServer(const std::string& id) {
    {
        std::lock_guard<std::mutex> guard(lock);
        const bool known = std::any_of(live.servers.begin(), live.servers.end(), [&](const ServerEntry& server) { return server.id == id; });
        if (!known || live.currentServer == id) return;
        live.currentServer = id;
    }
    Settings settings = store::get();
    settings.server = id;
    store::set(settings);
    logLine("rust+ switched server");
    notify();
    post(Reconnect);
}

void RustPlus::refreshServers() {
    post(Resync);
}

void RustPlus::setPaused(bool on) {
    {
        std::lock_guard<std::mutex> guard(lock);
        if (paused == on) return;
        paused = on;
        commands |= on ? Pause : Wake;
    }
    wake.notify_all();
    logLine(on ? "rust+ paused, rust is closed" : "rust+ resumed");
}

LiveData RustPlus::snapshot() {
    std::lock_guard<std::mutex> guard(lock);
    notifyQueued = false;
    return live;
}

void RustPlus::notify() {
    if (!notifyQueued.exchange(true)) PostMessageW(notifyWindow, notifyMessage, 0, 0);
}

void RustPlus::post(unsigned command) {
    {
        std::lock_guard<std::mutex> guard(lock);
        commands |= command;
    }
    wake.notify_all();
}

unsigned RustPlus::waitFor(double seconds) {
    std::unique_lock<std::mutex> guard(lock);
    if (seconds > 0) {
        wake.wait_for(guard, std::chrono::duration<double>(std::min(seconds, 3600.0)), [this] { return commands != None; });
    }
    const unsigned taken = commands;
    commands = None;
    return taken;
}

void RustPlus::setState(LinkState state) {
    {
        std::lock_guard<std::mutex> guard(lock);
        if (live.state == state) return;
        live.state = state;
    }
    static const char* names[] = {"loading", "login", "signing", "noserver", "map"};
    logLine(std::string("rust+: ") + names[static_cast<int>(state)]);
    notify();
}

bool RustPlus::syncServers() {
    const HttpResponse response = httpPostJson(std::string(API) + "/api/syncData", "{\"AuthToken\":" + jsonQuote(token) + "}");
    if (response.status == 401 || response.status == 403) {
        logLine("rust+ sign-in expired");
        token.clear();
        vault::clearToken();
        return false;
    }
    if (!response.ok()) {
        logLine("rust+ server list failed: " + std::to_string(response.status));
        return false;
    }
    const Json payload = Json::parse(Json::parse(response.text())["payload"].stringOr("{}"));
    std::vector<ServerEntry> servers;
    for (const Json& item : payload["servers"].items) {
        ServerEntry server;
        server.id = item["id"].stringOr("");
        if (!std::regex_match(server.id, SERVER_ID)) continue;
        server.name = trimmed(item["name"].stringOr(""), 100);
        if (server.name.empty()) server.name = "Unnamed server";
        server.playerId = longFrom(item["playerId"]);
        const Json& playerToken = item["playerToken"];
        server.playerToken = static_cast<std::int32_t>(playerToken.isString() ? std::strtoll(playerToken.string.c_str(), nullptr, 10) : static_cast<long long>(playerToken.numberOr(0)));
        servers.push_back(server);
        if (servers.size() >= 50) break;
    }
    const std::string preferred = store::get().server;
    const std::string remembered = payload["currentServerId"].stringOr("");
    auto has = [&](const std::string& id) {
        return std::any_of(servers.begin(), servers.end(), [&](const ServerEntry& server) { return server.id == id; });
    };
    {
        std::lock_guard<std::mutex> guard(lock);
        if (!has(live.currentServer)) live.currentServer = has(preferred) ? preferred : has(remembered) ? remembered : servers.empty() ? "" : servers.front().id;
        live.servers = std::move(servers);
        live.signedOut = false;
    }
    notify();
    return true;
}

std::shared_ptr<const Profile> RustPlus::fetchProfile(std::uint64_t steamId) {
    const HttpResponse response = httpGet(std::string(API) + "/api/steamProfile?steamIds=" + std::to_string(steamId));
    const Json player = Json::parse(response.text())[0];
    auto profile = std::make_shared<Profile>();
    profile->name = trimmed(player["displayName"].stringOr(""), 64);
    const std::string avatar = player["avatarUrl"].stringOr("");
    if (std::regex_match(avatar, AVATAR)) {
        const HttpResponse image = httpGet(avatar);
        if (image.ok()) profile->avatar = image.body;
    }
    return profile;
}

void RustPlus::loadAccount(std::uint64_t steamId) {
    {
        std::lock_guard<std::mutex> guard(lock);
        if (live.account || !steamId) return;
    }
    auto profile = fetchProfile(steamId);
    if (profile->name.empty()) return;
    {
        std::lock_guard<std::mutex> guard(lock);
        live.account = profile;
        live.players[steamId] = profile;
    }
    logLine("rust+ account loaded");
    notify();
}

void RustPlus::loadPlayerProfiles() {
    std::vector<std::uint64_t> missing;
    {
        std::lock_guard<std::mutex> guard(lock);
        for (const MapMarker& marker : live.markers) {
            if (marker.type == MarkerType::Player && marker.steamId && !live.players.count(marker.steamId)) missing.push_back(marker.steamId);
        }
    }
    for (const std::uint64_t steamId : missing) {
        auto profile = fetchProfile(steamId);
        std::lock_guard<std::mutex> guard(lock);
        live.players[steamId] = profile;
    }
    if (!missing.empty()) notify();
}

bool RustPlus::connect(const ServerEntry& server) {
    const std::string path = "/socket/" + server.id + "?v=" + PROTOCOL_VERSION;
    const std::string headers = "Sec-WebSocket-Protocol: rustplus.auth.v1, " + base64UrlEncode(token) + "\r\nOrigin: https://app.playrust.com\r\n";
    if (reader.joinable()) reader.join();
    if (!socket.connect(RELAY_HOST, INTERNET_DEFAULT_HTTPS_PORT, path, headers)) return false;
    {
        std::lock_guard<std::mutex> guard(callLock);
        socketOpen = true;
        replies.clear();
    }
    reader = std::thread([this] {
        Bytes message;
        while (socket.receive(message)) {
            Response response = decodeMessage(message);
            if (!response.isResponse) continue;
            std::lock_guard<std::mutex> guard(callLock);
            replies[response.seq] = std::move(response);
            callDone.notify_all();
        }
        std::lock_guard<std::mutex> guard(callLock);
        socketOpen = false;
        callDone.notify_all();
    });
    logLine("rust+ connected");
    return true;
}

void RustPlus::disconnect() {
    socket.close();
    if (reader.joinable()) reader.join();
}

std::optional<Response> RustPlus::call(const ServerEntry& server, RequestKind kind, double timeout) {
    std::uint32_t seq;
    {
        std::lock_guard<std::mutex> guard(callLock);
        if (!socketOpen) return std::nullopt;
        seq = nextSeq++;
    }
    if (!socket.send(encodeRequest(seq, server.playerId, server.playerToken, kind))) return std::nullopt;
    std::unique_lock<std::mutex> guard(callLock);
    const bool answered = callDone.wait_for(guard, std::chrono::duration<double>(timeout), [&] { return replies.count(seq) || !socketOpen; });
    if (!answered || !replies.count(seq)) return std::nullopt;
    Response response = std::move(replies[seq]);
    replies.erase(seq);
    if (!response.error.empty()) {
        logLine("rust+ request failed: " + response.error);
        return std::nullopt;
    }
    return response;
}

bool RustPlus::loadMap(const ServerEntry& server) {
    const auto info = call(server, RequestKind::Info, CALL_TIMEOUT);
    if (!info || !info->info) return false;
    const std::string key = info->info->map + "-" + std::to_string(info->info->mapSize) + "-" + std::to_string(info->info->seed) + "-" +
                            std::to_string(info->info->wipeTime);
    {
        std::lock_guard<std::mutex> guard(lock);
        live.info = *info->info;
        if (live.map.key == key && live.map.image) return true;
    }
    MapData map;
    map.key = key;
    map.mapSize = info->info->mapSize;
    Bytes cached = readFile(mapCache(key));
    if (!cached.empty()) {
        auto image = std::make_shared<MapImage>(decodeMap(cached));
        if (image->width > 1 && !image->jpg.empty()) map.image = image;
    }
    if (!map.image) {
        const auto reply = call(server, RequestKind::Map, MAP_TIMEOUT);
        if (!reply || !reply->map) return false;
        writeFile(mapCache(key), reply->mapBytes);
        map.image = std::make_shared<MapImage>(*reply->map);
    }
    std::lock_guard<std::mutex> guard(lock);
    live.map = map;
    live.markers.clear();
    live.markersAt = 0;
    live.time.reset();
    live.team = {};
    return true;
}

unsigned RustPlus::session(const ServerEntry& server) {
    if (!connect(server)) return None;
    unsigned result = None;
    if (loadMap(server)) {
        {
            std::lock_guard<std::mutex> guard(lock);
            live.playerId = server.playerId;
        }
        setState(LinkState::Map);
        double nextMarkers = 0;
        double nextTeam = 0;
        double nextTime = 0;
        double nextInfo = nowSeconds() + INFO_EVERY;
        for (;;) {
            const double now = nowSeconds();
            if (now >= nextInfo) {
                const auto reply = call(server, RequestKind::Info, CALL_TIMEOUT);
                if (!reply) break;
                {
                    std::lock_guard<std::mutex> guard(lock);
                    if (reply->info) live.info = *reply->info;
                }
                notify();
                nextInfo = now + INFO_EVERY;
            }
            if (now >= nextTime) {
                const auto reply = call(server, RequestKind::Time, CALL_TIMEOUT);
                if (!reply) break;
                std::lock_guard<std::mutex> guard(lock);
                live.time = reply->time.value_or(ServerTime{});
                live.timeAt = nowSeconds();
                nextTime = now + TIME_EVERY;
            }
            if (now >= nextTeam) {
                const auto reply = call(server, RequestKind::Team, CALL_TIMEOUT);
                if (!reply) break;
                std::lock_guard<std::mutex> guard(lock);
                live.team = reply->team.value_or(TeamInfo{});
                nextTeam = now + TEAM_EVERY;
            }
            if (now >= nextMarkers) {
                const auto reply = call(server, RequestKind::Markers, CALL_TIMEOUT);
                if (!reply) break;
                {
                    std::lock_guard<std::mutex> guard(lock);
                    live.markers = reply->markers.value_or(std::vector<MapMarker>{});
                    live.markersAt = nowSeconds();
                    ++live.markersVersion;
                }
                notify();
                loadPlayerProfiles();
                nextMarkers = now + MARKERS_EVERY;
            }
            const double next = std::min({nextMarkers, nextTeam, nextTime, nextInfo});
            result = waitFor(next - nowSeconds());
            if (result != None && result != Wake) break;
            result = None;
        }
    }
    disconnect();
    return result;
}

void RustPlus::finishSignIn() {
    const std::string code = signInWithSteam();
    std::string next;
    if (!code.empty()) {
        const HttpResponse response = httpPostJson(std::string(API) + "/login/exchange", "{\"code\":" + jsonQuote(code) + "}");
        next = Json::parse(response.text())["token"].stringOr("");
        if (next.empty()) logLine("rust+ sign-in exchange failed: " + std::to_string(response.status));
    }
    if (!next.empty()) {
        vault::saveToken(next);
        logLine("rust+ signed in");
    }
    {
        std::lock_guard<std::mutex> guard(lock);
        if (!next.empty()) token = next;
        if (live.state == LinkState::Signing) live.state = next.empty() ? LinkState::Login : LinkState::Loading;
        commands |= Resync;
    }
    wake.notify_all();
    notify();
}

void RustPlus::run() {
    token = vault::loadToken();
    unsigned pending = Resync;
    double backoff = 2;
    for (;;) {
        pending |= waitFor(0);
        if (pending & Quit) break;
        if (pending & SignOut) {
            token.clear();
            vault::clearToken();
            {
                std::lock_guard<std::mutex> guard(lock);
                live = LiveData{};
                live.state = LinkState::Login;
                live.signedOut = true;
            }
            logLine("rust+ signed out");
            notify();
        }
        if (pending & SignIn) {
            bool busy;
            {
                std::lock_guard<std::mutex> guard(lock);
                busy = live.state == LinkState::Signing;
                if (!busy) live.state = LinkState::Signing;
            }
            if (!busy) {
                if (signInThread.joinable()) signInThread.join();
                signInThread = std::thread([this] { finishSignIn(); });
                notify();
            }
        }
        const bool resync = pending & Resync;
        pending = None;

        {
            std::unique_lock<std::mutex> guard(lock);
            if (paused) {
                guard.unlock();
                pending = waitFor(3600) | (resync ? Resync : None);
                continue;
            }
        }

        {
            std::unique_lock<std::mutex> guard(lock);
            if (token.empty()) {
                live.signedOut = true;
                if (live.state != LinkState::Signing) live.state = LinkState::Login;
                guard.unlock();
                notify();
                pending = waitFor(3600);
                continue;
            }
        }
        if (resync || [&] {
                std::lock_guard<std::mutex> guard(lock);
                return live.servers.empty();
            }()) {
            if (!syncServers()) {
                if (!token.empty()) pending = waitFor(backoff);
                backoff = std::min(backoff * 2, 30.0);
                continue;
            }
        }
        ServerEntry server;
        {
            std::lock_guard<std::mutex> guard(lock);
            for (const ServerEntry& entry : live.servers) {
                if (entry.id == live.currentServer) server = entry;
            }
        }
        loadAccount(server.playerId ? server.playerId : steamIdFromToken(token));
        if (server.id.empty()) {
            setState(LinkState::NoServer);
            pending = waitFor(60) | Resync;
            continue;
        }
        bool showingOther;
        {
            std::lock_guard<std::mutex> guard(lock);
            showingOther = live.state != LinkState::Map || live.map.key.empty();
        }
        if (showingOther) setState(LinkState::Loading);
        pending = session(server);
        if (pending == None) {
            setState(LinkState::Loading);
            pending = waitFor(backoff);
            backoff = std::min(backoff * 2, 30.0);
        } else {
            backoff = 2;
        }
        if (pending & Reconnect) {
            std::lock_guard<std::mutex> guard(lock);
            live.map = {};
            live.state = LinkState::Loading;
        }
    }
    disconnect();
}
