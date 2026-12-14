#pragma once
#include "util.h"

#include <optional>
#include <string>
#include <vector>

class ProtoWriter {
public:
    void varint(std::uint32_t field, std::uint64_t value);
    void message(std::uint32_t field, const Bytes& body);
    const Bytes& bytes() const { return data; }

private:
    Bytes data;
    void raw(std::uint64_t value);
};

class ProtoReader {
public:
    ProtoReader(const std::uint8_t* data, size_t size) : at(data), end(data + size) {}
    explicit ProtoReader(const Bytes& data) : ProtoReader(data.data(), data.size()) {}

    bool next();
    std::uint32_t field() const { return currentField; }
    std::uint64_t varint() const { return varintValue; }
    float fixed32Float() const;
    ProtoReader sub() const { return ProtoReader(lengthStart, lengthSize); }
    std::string string() const { return std::string(reinterpret_cast<const char*>(lengthStart), lengthSize); }
    Bytes bytes() const { return Bytes(lengthStart, lengthStart + lengthSize); }

private:
    const std::uint8_t* at;
    const std::uint8_t* end;
    std::uint32_t currentField = 0;
    std::uint32_t wireType = 0;
    std::uint64_t varintValue = 0;
    std::uint32_t fixedValue = 0;
    const std::uint8_t* lengthStart = nullptr;
    size_t lengthSize = 0;
    bool readVarint(std::uint64_t& out);
};

enum class MarkerType { Undefined, Player, Explosion, VendingMachine, CH47, CargoShip, Crate, GenericRadius, PatrolHelicopter, TravellingVendor };

struct MapMarker {
    std::uint32_t id = 0;
    MarkerType type = MarkerType::Undefined;
    float x = 0;
    float y = 0;
    std::uint64_t steamId = 0;
    float rotation = 0;
    float radius = 0;
    std::string name;
};

struct Monument {
    std::string token;
    float x = 0;
    float y = 0;
    bool isCustomName = false;
};

struct MapImage {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    Bytes jpg;
    std::int32_t oceanMargin = 0;
    std::vector<Monument> monuments;
    std::string background;
};

struct ServerTime {
    float dayLengthMinutes = 0;
    float timeScale = 0;
    float sunrise = 0;
    float sunset = 0;
    float time = 0;
};

struct ServerInfo {
    std::string name;
    std::string map;
    std::uint32_t mapSize = 0;
    std::uint32_t seed = 0;
    std::uint32_t wipeTime = 0;
    std::uint32_t players = 0;
    std::uint32_t maxPlayers = 0;
    std::uint32_t queued = 0;
};

enum class NoteType { Death = 0, PointOfInterest = 1 };

struct TeamMember {
    std::uint64_t steamId = 0;
    std::string name;
    float x = 0;
    float y = 0;
    bool isOnline = false;
    bool isAlive = false;
};

struct MapNote {
    int type = 0;
    float x = 0;
    float y = 0;
    int icon = 0;
    int colourIndex = 0;
    std::string label;
};

struct TeamInfo {
    std::uint64_t leaderSteamId = 0;
    std::vector<TeamMember> members;
    std::vector<MapNote> mapNotes;
    std::vector<MapNote> leaderMapNotes;
};

enum class RequestKind { Info = 8, Time = 9, Map = 10, Team = 11, Markers = 18 };

struct Response {
    std::uint32_t seq = 0;
    bool isResponse = false;
    std::string error;
    std::optional<ServerInfo> info;
    std::optional<ServerTime> time;
    std::optional<MapImage> map;
    Bytes mapBytes;
    std::optional<TeamInfo> team;
    std::optional<std::vector<MapMarker>> markers;
};

Bytes encodeRequest(std::uint32_t seq, std::uint64_t playerId, std::int32_t playerToken, RequestKind kind);
Response decodeMessage(const Bytes& data);
MapImage decodeMap(const Bytes& data);
