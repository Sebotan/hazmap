#include "proto.h"

#include <cstring>

void ProtoWriter::raw(std::uint64_t value) {
    while (value >= 0x80) {
        data.push_back(static_cast<std::uint8_t>(value | 0x80));
        value >>= 7;
    }
    data.push_back((std::uint8_t)value);
}

void ProtoWriter::varint(std::uint32_t field, std::uint64_t value) {
    raw(static_cast<std::uint64_t>(field) << 3);
    raw(value);
}

void ProtoWriter::message(std::uint32_t field, const Bytes& body) {
    raw((static_cast<std::uint64_t>(field) << 3) | 2);
    raw(body.size());
    data.insert(data.end(), body.begin(), body.end());
}

bool ProtoReader::readVarint(std::uint64_t& out) {
    out = 0;
    for(int shift = 0; shift < 64 && at < end; shift += 7) {
        const std::uint8_t byte = *at++;
        out |= static_cast<std::uint64_t>(byte & 0x7F) << shift;
        if (!(byte & 0x80)) return true;
    }
    return false;
}

bool ProtoReader::next() {
    if (at >= end) return false;
    std::uint64_t key = 0;
    if (!readVarint(key)) return false;
    currentField = static_cast<std::uint32_t>(key >> 3);
    wireType = static_cast<std::uint32_t>(key & 7);
    switch (wireType) {
    case 0:
        return readVarint(varintValue);
    case 1:
        if (end - at < 8) return false;
        at += 8;
        return true;
    case 2: {
        std::uint64_t length = 0;
        if (!readVarint(length) || static_cast<std::uint64_t>(end - at) < length) return false;
        lengthStart = at;
        lengthSize = (size_t)length;
        at += length;
        return true;
    }
    case 5:
        if (end - at < 4) return false;
        std::memcpy(&fixedValue, at, 4);
        at += 4;
        return true;
    default:
        return false;
    }
}

float ProtoReader::fixed32Float() const {
    float value;
    std::memcpy(&value, &fixedValue, 4);
    return value;
}

Bytes encodeRequest(std::uint32_t seq, std::uint64_t playerId, std::int32_t playerToken, RequestKind kind) {
    ProtoWriter writer;
    writer.varint(1, seq);
    writer.varint(2, playerId);
    writer.varint(3, static_cast<std::uint64_t>(static_cast<std::int64_t>(playerToken)));
    writer.message((std::uint32_t)kind, {});
    return writer.bytes();
}

namespace {

ServerInfo readInfo(ProtoReader reader) {
    ServerInfo info;
    while (reader.next()) {
        switch (reader.field()) {
        case 1: info.name = reader.string(); break;
        case 4: info.map = reader.string(); break;
        case 5: info.mapSize = static_cast<std::uint32_t>(reader.varint()); break;
        case 6: info.wipeTime = static_cast<std::uint32_t>(reader.varint()); break;
        case 7: info.players = static_cast<std::uint32_t>(reader.varint()); break;
        case 8: info.maxPlayers = static_cast<std::uint32_t>(reader.varint()); break;
        case 9: info.queued = static_cast<std::uint32_t>(reader.varint()); break;
        case 10: info.seed = static_cast<std::uint32_t>(reader.varint()); break;
        }
    }
    return info;
}

ServerTime readTime(ProtoReader reader) {
    ServerTime time;
    while (reader.next()) {
        switch (reader.field()) {
        case 1: time.dayLengthMinutes = reader.fixed32Float(); break;
        case 2: time.timeScale = reader.fixed32Float(); break;
        case 3: time.sunrise = reader.fixed32Float(); break;
        case 4: time.sunset = reader.fixed32Float(); break;
        case 5: time.time = reader.fixed32Float(); break;
        }
    }
    return time;
}

Monument readMonument(ProtoReader reader) {
    Monument monument;
    while (reader.next()) {
        switch (reader.field()) {
        case 1: monument.token = reader.string(); break;
        case 2: monument.x = reader.fixed32Float(); break;
        case 3: monument.y = reader.fixed32Float(); break;
        case 4: monument.isCustomName = reader.varint() != 0; break;
        }
    }
    return monument;
}

MapImage readMap(ProtoReader reader) {
    MapImage map;
    while (reader.next()) {
        switch (reader.field()) {
        case 1: map.width = static_cast<std::uint32_t>(reader.varint()); break;
        case 2: map.height = static_cast<std::uint32_t>(reader.varint()); break;
        case 3: map.jpg = reader.bytes(); break;
        case 4: map.oceanMargin = static_cast<std::int32_t>(reader.varint()); break;
        case 5: map.monuments.push_back(readMonument(reader.sub())); break;
        case 6: map.background = reader.string(); break;
        }
    }
    return map;
}

TeamMember readMember(ProtoReader reader) {
    TeamMember member;
    while (reader.next()) {
        switch (reader.field()) {
        case 1: member.steamId = reader.varint(); break;
        case 2: member.name = reader.string(); break;
        case 3: member.x = reader.fixed32Float(); break;
        case 4: member.y = reader.fixed32Float(); break;
        case 5: member.isOnline = reader.varint() != 0; break;
        case 7: member.isAlive = reader.varint() != 0; break;
        }
    }
    return member;
}

MapNote readNote(ProtoReader reader) {
    MapNote note;
    while (reader.next()) {
        switch (reader.field()) {
        case 2: note.type = static_cast<int>(reader.varint()); break;
        case 3: note.x = reader.fixed32Float(); break;
        case 4: note.y = reader.fixed32Float(); break;
        case 5: note.icon = static_cast<int>(reader.varint()); break;
        case 6: note.colourIndex = static_cast<int>(reader.varint()); break;
        case 7: note.label = reader.string(); break;
        }
    }
    return note;
}

TeamInfo readTeam(ProtoReader reader) {
    TeamInfo team;
    while (reader.next()) {
        switch (reader.field()) {
        case 1: team.leaderSteamId = reader.varint(); break;
        case 2: team.members.push_back(readMember(reader.sub())); break;
        case 3: team.mapNotes.push_back(readNote(reader.sub())); break;
        case 4: team.leaderMapNotes.push_back(readNote(reader.sub())); break;
        }
    }
    return team;
}

MapMarker readMarker(ProtoReader reader) {
    MapMarker marker;
    while (reader.next()) {
        switch (reader.field()) {
        case 1: marker.id = static_cast<std::uint32_t>(reader.varint()); break;
        case 2: marker.type = static_cast<MarkerType>(reader.varint()); break;
        case 3: marker.x = reader.fixed32Float(); break;
        case 4: marker.y = reader.fixed32Float(); break;
        case 5: marker.steamId = reader.varint(); break;
        case 6: marker.rotation = reader.fixed32Float(); break;
        case 7: marker.radius = reader.fixed32Float(); break;
        case 11: marker.name = reader.string(); break;
        }
    }
    return marker;
}

std::vector<MapMarker> readMarkers(ProtoReader reader) {
    std::vector<MapMarker> markers;
    while (reader.next()) {
        if (reader.field() == 1) markers.push_back(readMarker(reader.sub()));
    }
    return markers;
}

std::string readError(ProtoReader reader) {
    while (reader.next()) {
        if (reader.field() == 1) return reader.string();
    }
    return "error";
}

void readResponse(ProtoReader reader, Response& response) {
    response.isResponse = true;
    while (reader.next()) {
        switch (reader.field()) {
        case 1: response.seq = static_cast<std::uint32_t>(reader.varint()); break;
        case 5: response.error = readError(reader.sub()); break;
        case 6: response.info = readInfo(reader.sub()); break;
        case 7: response.time = readTime(reader.sub()); break;
        case 8:
            response.mapBytes = reader.bytes();
            response.map = readMap(reader.sub());
            break;
        case 9: response.team = readTeam(reader.sub()); break;
        case 13: response.markers = readMarkers(reader.sub()); break;
        }
    }
}

}

Response decodeMessage(const Bytes& data) {
    Response response;
    ProtoReader reader(data);
    while (reader.next()) {
        if (reader.field() == 1) readResponse(reader.sub(), response);
    }
    return response;
}

MapImage decodeMap(const Bytes& data) {
    return readMap(ProtoReader(data));
}
