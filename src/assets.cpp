#include "assets.h"

#include "json.h"
#include "net.h"

#include <array>
#include <mutex>
#include <thread>

namespace {

constexpr char STATIC[] = "https://app.playrust.com/static/";
constexpr char MARKER_FONT[] = "8e0809258860386d2a28.ttf";
constexpr char CLOCK_FONT_CSS[] = "https://fonts.googleapis.com/css2?family=Roboto+Condensed:wght@600&display=swap";

constexpr std::array<const char*, static_cast<size_t>(Sprite::Count)> SPRITES = {
    "f338bccd2b5efca5a9cb.png", "d656f78b17f2497b407a.png", "f23c58d5f94f0796109f.png", "8239579acdcf5a150a04.png",
    "fe42251f98a92d38f7ec.png", "9a42e22edc24c59e4212.png", "b40bef2ead3f89febd40.png", "bb50c60d368d3204c127.png",
    "b252bb77086928a00f29.png", "55b25976cb919d97a810.png", "75d616b94f976db51618.png", "4150f0fea133af9bae62.png",
    "72f0f28a9fa6804fe661.png", "3bfe01eb6e6706a79f05.png", "cb88dee53a22863490e8.png", "79ccb036605338a7d411.png",
    "9e6f5d626db7eac4f286.png", "8d7486f7398a0077cac4.png", "19e95ce94412e0b54031.png", "c553cc7c0b80fd964fb9.png",
    "c2ca5afece4ddf8619e1.png", "02373c3ff9d7948cb7fc.png", "3c757da6904eda9de4ed.png", "76cf260331d94fa5dd80.png",
    "fd33a1dd58e00ea1d844.png",
};

std::mutex lock;
std::vector<std::pair<std::string, Bytes>> downloaded;
std::array<Image, static_cast<size_t>(Sprite::Count)> sprites;
std::map<std::string, std::wstring> monuments;
int installed = 0;
const Image none;

std::filesystem::path cacheFile(const std::string& name) {
    const auto folder = logFolder() / L"assets";
    std::filesystem::create_directories(folder);
    return folder / widen(name);
}

Bytes cachedOrFetched(const std::string& name, const std::string& url) {
    Bytes data = readFile(cacheFile(name));
    if (!data.empty()) return data;
    const HttpResponse response = httpGet(url);
    if (!response.ok() || response.body.empty()) return {};
    writeFile(cacheFile(name), response.body);
    return response.body;
}

std::string clockFontUrl() {
    const std::string css = httpGet(CLOCK_FONT_CSS).text();
    size_t block = css.find("/* latin */");
    if (block == std::string::npos) block = 0;
    const size_t start = css.find("url(", block);
    const size_t end = css.find(')', start);
    if (start == std::string::npos || end == std::string::npos) return {};
    return css.substr(start + 4, end - start - 4);
}

}

namespace assets {

Bytes embedded(int id) {
    HRSRC found = FindResourceW(nullptr, MAKEINTRESOURCEW(id), RT_RCDATA);
    if (!found) return {};
    HGLOBAL loaded = LoadResource(nullptr, found);
    const auto* data = static_cast<const std::uint8_t*>(LockResource(loaded));
    return Bytes(data, data + SizeofResource(nullptr, found));
}

void fetch(HWND notify, UINT message) {
    std::thread([notify, message] {
        std::vector<std::pair<std::string, Bytes>> files;
        files.emplace_back("font", cachedOrFetched(MARKER_FONT, std::string(STATIC) + MARKER_FONT));
        Bytes clock = readFile(cacheFile("RobotoCondensed-600.woff2"));
        if (clock.empty()) {
            const std::string url = clockFontUrl();
            if (!url.empty()) clock = cachedOrFetched("RobotoCondensed-600.woff2", url);
        }
        files.emplace_back("font", clock);
        for (size_t i = 0; i < SPRITES.size(); ++i) files.emplace_back(std::to_string(i), cachedOrFetched(SPRITES[i], std::string(STATIC) + SPRITES[i]));
        {
            std::lock_guard<std::mutex> guard(lock);
            downloaded = std::move(files);
        }
        PostMessageW(notify, message, 0, 0);
    }).detach();
}

void install() {
    std::vector<std::pair<std::string, Bytes>> files;
    {
        std::lock_guard<std::mutex> guard(lock);
        files = std::move(downloaded);
    }
    if (installed == 0) {
        gfx::addFont(embedded(Inter));
        const Bytes raw = embedded(Monuments);
        const Json names = Json::parse(std::string(raw.begin(), raw.end()));
        for (const auto& [token, name] : names.fields) monuments[token] = widen(name.stringOr(""));
    }
    for (auto& [name, data] : files) {
        if (data.empty()) continue;
        if (name == "font") gfx::addFont(data);
        else sprites[std::stoul(name)] = gfx::decode(data);
    }
    ++installed;
}

const Image& sprite(Sprite which) {
    return sprites[static_cast<size_t>(which)];
}

const Image& noteIcon(int icon) {
    if (icon < 1 || icon > 11) return none;
    return sprites[static_cast<size_t>(Sprite::NoteIcon1) + icon - 1];
}

std::wstring monumentName(const std::string& token) {
    const auto found = monuments.find(token);
    return found == monuments.end() ? std::wstring() : found->second;
}

int version() {
    return installed;
}

}
