#pragma once
#include "net.h"
#include "proto.h"

#include <atomic>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <thread>

enum class LinkState { Loading, Login, Signing, NoServer, Map };

struct ServerEntry {
    std::string id;
    std::string name;
    std::uint64_t playerId = 0;
    std::int32_t playerToken = 0;
};

struct Profile {
    std::string name;
    Bytes avatar;
};

struct MapData {
    std::string key;
    std::uint32_t mapSize = 0;
    std::shared_ptr<const MapImage> image;
};

struct LiveData {
    LinkState state = LinkState::Loading;
    std::vector<ServerEntry> servers;
    std::string currentServer;
    bool signedOut = false;
    std::shared_ptr<const Profile> account;
    MapData map;
    std::uint64_t playerId = 0;
    std::vector<MapMarker> markers;
    std::uint64_t markersVersion = 0;
    double markersAt = 0;
    std::optional<ServerTime> time;
    double timeAt = 0;
    std::optional<ServerInfo> info;
    TeamInfo team;
    std::map<std::uint64_t, std::shared_ptr<const Profile>> players;
};

class RustPlus {
public:
    void start(HWND notify, UINT message);
    void stop();
    void signIn();
    void signOut();
    void cancelLogin();
    void switchServer(const std::string& id);
    void refreshServers();
    void setPaused(bool on);
    LiveData snapshot();

private:
    enum Command : unsigned { None = 0, Wake = 1, Resync = 2, Reconnect = 4, Quit = 8, SignIn = 16, SignOut = 32, Pause = 64 };

    HWND notifyWindow = nullptr;
    UINT notifyMessage = 0;
    std::atomic<bool> notifyQueued{false};
    std::thread worker;
    std::thread signInThread;
    std::mutex lock;
    std::condition_variable wake;
    unsigned commands = None;
    bool paused = false;
    LiveData live;
    std::string token;

    WebSocket socket;
    std::thread reader;
    std::mutex callLock;
    std::condition_variable callDone;
    std::map<std::uint32_t, Response> replies;
    std::uint32_t nextSeq = 1;
    bool socketOpen = false;

    void run();
    void notify();
    void post(unsigned command);
    unsigned waitFor(double seconds);
    void setState(LinkState state);
    bool syncServers();
    void loadAccount(std::uint64_t steamId);
    std::shared_ptr<const Profile> fetchProfile(std::uint64_t steamId);
    void loadPlayerProfiles();
    bool connect(const ServerEntry& server);
    void disconnect();
    std::optional<Response> call(const ServerEntry& server, RequestKind kind, double timeout);
    bool loadMap(const ServerEntry& server);
    unsigned session(const ServerEntry& server);
    void finishSignIn();
};
