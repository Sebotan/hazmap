#pragma once
#include "gfx.h"

enum class Sprite {
    Tunnel,
    TunnelLink,
    Crate,
    Explosion,
    Cargo,
    Chinook,
    Rotor,
    Vendor,
    Death,
    Pin,
    PinOverlay,
    PinOverlayLeader,
    Circle,
    CircleLeader,
    NoteIcon1,
    Count = NoteIcon1 + 11
};

namespace assets {

enum Resource { Inter = 101, Preview = 102, Monuments = 103, Tray = 104, Tray2x = 105, AppIcon = 106 };

Bytes embedded(int id);
void fetch(HWND notify, UINT message);
void install();
const Image& sprite(Sprite sprite);
const Image& noteIcon(int icon);
std::wstring monumentName(const std::string& token);
int version();

}
