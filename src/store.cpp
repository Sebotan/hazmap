#include "store.h"

#include "json.h"
#include "util.h"

#include <wincrypt.h>
#include <dpapi.h>

#include <algorithm>
#include <cmath>

namespace {

const char* colourName(Colours colours) {
    switch (colours) {
    case Colours::Day: return "day";
    case Colours::Night: return "night";
    default: return "auto";
    }
}

Colours colourFrom(const std::string& name) {
    if (name == "day") return Colours::Day;
    if (name == "night") return Colours::Night;
    return Colours::Auto;
}

std::filesystem::path settingsFile() {
    return dataFolder() / L"settings.json";
}

std::filesystem::path tokenFile() {
    return dataFolder() / L"account.bin";
}

std::optional<int> wholeNumber(const Json& value) {
    if (!value.isNumber() || !std::isfinite(value.number)) return std::nullopt;
    return static_cast<int>(std::lround(value.number));
}

Settings load() {
    const Bytes raw = readFile(settingsFile());
    const Json json = Json::parse(std::string(raw.begin(), raw.end()));
    Settings settings;
    settings.x = wholeNumber(json["x"]);
    settings.y = wholeNumber(json["y"]);
    settings.size = store::cleanSize(wholeNumber(json["size"]).value_or(store::STANDARD_SIZE));
    settings.players = store::cleanPlayers(wholeNumber(json["players"]).value_or(store::STANDARD_PLAYERS));
    settings.colours = colourFrom(json["colours"].stringOr("auto"));
    settings.server = json["server"].stringOr("");
    settings.grid = json["grid"].type != Json::Type::Bool || json["grid"].boolean;
    settings.gridLabels = json["gridLabels"].type != Json::Type::Bool || json["gridLabels"].boolean;
    settings.tunnels = json["tunnels"].type != Json::Type::Bool || json["tunnels"].boolean;
    settings.topmostSkipped = json["topmostSkipped"].type == Json::Type::Bool && json["topmostSkipped"].boolean;
    settings.withRust = json["withRust"].type == Json::Type::Bool && json["withRust"].boolean;
    settings.clock = json["clock"].type != Json::Type::Bool || json["clock"].boolean;
    settings.playerCount = json["playerCount"].type != Json::Type::Bool || json["playerCount"].boolean;
    settings.focus = json["focus"].type == Json::Type::Bool && json["focus"].boolean;
    return settings;
}

void save(const Settings& settings) {
    std::string text = "{\n";
    if (settings.x) text += "  \"x\": " + std::to_string(*settings.x) + ",\n";
    if (settings.y) text += "  \"y\": " + std::to_string(*settings.y) + ",\n";
    text += "  \"size\": " + std::to_string(settings.size) + ",\n";
    text += "  \"players\": " + std::to_string(settings.players) + ",\n";
    text += std::string("  \"colours\": \"") + colourName(settings.colours) + "\",\n";
    text += "  \"server\": " + jsonQuote(settings.server) + ",\n";
    text += std::string("  \"grid\": ") + (settings.grid ? "true" : "false") + ",\n";
    text += std::string("  \"gridLabels\": ") + (settings.gridLabels ? "true" : "false") + ",\n";
    text += std::string("  \"tunnels\": ") + (settings.tunnels ? "true" : "false") + ",\n";
    text += std::string("  \"topmostSkipped\": ") + (settings.topmostSkipped ? "true" : "false") + ",\n";
    text += std::string("  \"withRust\": ") + (settings.withRust ? "true" : "false") + ",\n";
    text += std::string("  \"clock\": ") + (settings.clock ? "true" : "false") + ",\n";
    text += std::string("  \"playerCount\": ") + (settings.playerCount ? "true" : "false") + ",\n";
    text += std::string("  \"focus\": ") + (settings.focus ? "true" : "false") + "\n}\n";
    if (!writeFile(settingsFile(), Bytes(text.begin(), text.end()))) logLine("could not save settings");
}

Settings current = load();

}

namespace store {

int cleanSize(int size) {
    const int stepped = static_cast<int>(std::lround(size / static_cast<double>(SIZE_STEP))) * SIZE_STEP;
    return std::clamp(stepped, SMALLEST_SIZE, LARGEST_SIZE);
}

int cleanPlayers(int percent) {
    const int stepped = static_cast<int>(std::lround(percent / static_cast<double>(PLAYERS_STEP))) * PLAYERS_STEP;
    return std::clamp(stepped, SMALLEST_PLAYERS, LARGEST_PLAYERS);
}

const Settings& get() {
    return current;
}

void set(const Settings& next) {
    current = next;
    current.size = cleanSize(current.size);
    current.players = cleanPlayers(current.players);
    save(current);
}

}

namespace vault {

void saveToken(const std::string& token) {
    DATA_BLOB input{static_cast<DWORD>(token.size()), reinterpret_cast<BYTE*>(const_cast<char*>(token.data()))};
    DATA_BLOB output{};
    if (!CryptProtectData(&input, L"Hazmap", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output)) {
        logLine("could not protect the account");
        return;
    }
    writeFile(tokenFile(), Bytes(output.pbData, output.pbData + output.cbData));
    LocalFree(output.pbData);
}

std::string loadToken() {
    Bytes raw = readFile(tokenFile());
    if (raw.empty()) return {};
    DATA_BLOB input{static_cast<DWORD>(raw.size()), raw.data()};
    DATA_BLOB output{};
    if (!CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output)) return {};
    std::string token(reinterpret_cast<char*>(output.pbData), output.cbData);
    SecureZeroMemory(output.pbData, output.cbData);
    LocalFree(output.pbData);
    return token;
}

void clearToken() {
    std::error_code ignored;
    std::filesystem::remove(tokenFile(), ignored);
}

}
