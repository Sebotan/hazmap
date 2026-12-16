#pragma once
#include <optional>
#include <string>

enum class Colours { Auto, Day, Night };

struct Settings {
    std::optional<int> x;
    std::optional<int> y;
    int size = 300;
    int players = 100;
    Colours colours = Colours::Auto;
    std::string server;
    bool grid = true;
    bool gridLabels = true;
    bool tunnels = true;
    bool topmostSkipped = false;
    bool withRust = false;
    bool clock = true;
    bool playerCount = true;
    bool focus = false;
};

namespace store {

constexpr int SMALLEST_SIZE = 200;
constexpr int LARGEST_SIZE = 480;
constexpr int SIZE_STEP = 10;
constexpr int STANDARD_SIZE = 300;
constexpr int SMALLEST_PLAYERS = 50;
constexpr int LARGEST_PLAYERS = 200;
constexpr int PLAYERS_STEP = 10;
constexpr int STANDARD_PLAYERS = 100;

const Settings& get();
void set(const Settings& next);
int cleanSize(int size);
int cleanPlayers(int percent);

}

namespace vault {

void saveToken(const std::string& token);
std::string loadToken();
void clearToken();

}
