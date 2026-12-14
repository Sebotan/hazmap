#pragma once
#include "assets.h"
#include "gfx.h"
#include "rustplus.h"
#include "store.h"

#include <unordered_map>

struct IconPath;

class MapView {
public:
    void resize(float side, float scale);
    void update(const LiveData& data);
    void setColours(Colours colours);
    void setLayers(bool grid, bool labels, bool tunnels);
    void setPlayerScale(float scale) { playerScale = scale; }
    void setBadges(bool clock, bool count) {
        showClock = clock;
        showCount = count;
    }
    bool ready() const { return image != nullptr; }

    void pointerDown(float x, float y);
    void pointerMove(float x, float y);
    void pointerUp(float x, float y);
    void wheel(float deltaY);
    void zoomStep(int direction);
    void follow();
    bool following() const { return followPlayer; }

    bool step(double now);
    void draw(ID2D1DeviceContext* context, double now);
    void drawBadges(ID2D1DeviceContext* context, ID2D1Bitmap* map, const D2D1_MATRIX_3X2_F& origin, double now);
    void forget() { owner = nullptr; }

private:
    float playerScale = 1;
    bool showClock = true;
    bool showCount = true;
    struct Glide {
        float startX, startY, startRotation;
        float targetX, targetY, targetRotation;
        float progress;
    };
    struct Group {
        std::string id;
        float x = 0;
        float y = 0;
        std::vector<const MapMarker*> markers;
    };

    float side = 1;
    float dpr = 1;
    LiveData live;
    std::shared_ptr<const MapImage> image;
    std::uint64_t markersVersion = 0;
    std::vector<Group> groups;

    float mapWidth = 1, mapHeight = 1, mapMargin = 0, mapSize = 1, mapScale = 1;
    float canvasScale = 1, offsetX = 0, offsetY = 0;
    float panX = 0, panY = 0, panOffsetX = 0, panOffsetY = 0;
    float previousPanX = 0, previousPanY = 0, velocityX = 0, velocityY = 0;
    float zoom = 1, targetZoom = 1, zoomOriginX = 0, zoomOriginY = 0, zoomEaseBase = 0.01f;
    bool followPlayer = true;
    bool followZoomLocked = false;
    bool snapPending = true;
    bool pressing = false;
    float downX = 0, downY = 0;
    bool startZoomPending = true;
    double lastStep = 0;
    double lastDraw = 0;

    bool showGrid = true, showLabels = true, showTunnels = true;
    Colours colours = Colours::Auto;
    float night = 0;

    std::unordered_map<std::string, Glide> glides;

    ID2D1DeviceContext* owner = nullptr;
    ComPtr<ID2D1Bitmap> terrain;
    ComPtr<ID2D1Effect> nightFilter;
    ComPtr<ID2D1Bitmap> vignette;
    int spriteVersion = -1;
    std::map<std::string, ComPtr<ID2D1Bitmap>> bitmaps;
    std::map<std::uint64_t, ComPtr<ID2D1Bitmap>> avatars;
    std::map<std::wstring, ComPtr<IDWriteTextLayout>> texts;
    ComPtr<IDWriteTextFormat> monumentFont, gridFont, labelFont, clockFont;
    ComPtr<ID2D1SolidColorBrush> brush;
    ComPtr<ID2D1Effect> blur;
    std::map<std::string, ComPtr<ID2D1PathGeometry>> icons;

    void layoutCanvas();
    float worldToMapX(float x) const;
    float worldToMapY(float y) const;
    float currentPanX() const { return panX + panOffsetX; }
    float currentPanY() const { return panY + panOffsetY; }
    struct Target {
        float x, y, zoom;
        bool found;
    };
    Target targetPosition();
    void snapToPlayer(float dt);
    std::pair<float, float> glide(const std::string& key, float x, float y, float rotation, float dt, float* outRotation = nullptr);
    void rebuildGroups();
    double clockHours(double now) const;
    bool isNightOnServer(double now) const;

    void prepare(ID2D1DeviceContext* context);
    ID2D1Bitmap* sprite(ID2D1DeviceContext* context, Sprite which);
    ID2D1Bitmap* tintedSprite(ID2D1DeviceContext* context, const Image& source, const std::string& key, int colour);
    ID2D1Bitmap* avatar(ID2D1DeviceContext* context, std::uint64_t steamId);
    IDWriteTextLayout* text(IDWriteTextFormat* format, const std::wstring& value, const std::wstring& key);
    ID2D1PathGeometry* icon(const char* key, const char* path);
    void fill(ID2D1DeviceContext* context, const D2D1_RECT_F& rect, D2D1_COLOR_F colour);
    void drawTerrain(ID2D1DeviceContext* context);
    void drawGrid(ID2D1DeviceContext* context);
    void drawMarkers(ID2D1DeviceContext* context, double now, float dt);
    void drawNotes(ID2D1DeviceContext* context, const std::vector<MapNote>& notes, bool leader);
    void drawPill(ID2D1DeviceContext* context, ID2D1Bitmap* map, const D2D1_MATRIX_3X2_F& origin, bool onRight, const std::wstring& label,
                  const std::wstring& extra, const char* key, const IconPath* glyph);
    void drawLabel(ID2D1DeviceContext* context, const std::wstring& label, float x, float y, float padding);
};
