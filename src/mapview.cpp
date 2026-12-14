#include "mapview.h"

#include "assets.h"
#include "icons.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr float PI = 3.14159265358979f;
constexpr float GLIDE_SECONDS = 3;
constexpr float STALE_SECONDS = 10;
constexpr float START_ZOOM = 2.7f;
constexpr float BUTTON_ZOOM = 405.465f;
constexpr float NIGHT_FADE_SECONDS = 2.5f;
constexpr float PLAYER_SCALE = 0.65f;
constexpr float GROUP_DISTANCE = 50;
constexpr float GRID_ALPHA = 0.5f;
const D2D1_COLOR_F NIGHT_LABEL = gfx::rgba(220, 228, 245);
const D2D1_COLOR_F NOTE_COLOURS[] = {gfx::rgba(0xE7, 0xEA, 0x5F), gfx::rgba(0x32, 0x7D, 0xD9), gfx::rgba(0x80, 0xB5, 0x3C),
                                     gfx::rgba(0xC8, 0x3B, 0x3A), gfx::rgba(0xBE, 0x61, 0xCD), gfx::rgba(0x01, 0xFA, 0xCD)};
const wchar_t* GRID_LETTERS[] = {L"A",  L"B",  L"C",  L"D",  L"E",  L"F",  L"G",  L"H",  L"I",  L"J",  L"K",  L"L",  L"M",  L"N",  L"O",  L"P",  L"Q",  L"R",
                                 L"S",  L"T",  L"U",  L"V",  L"W",  L"X",  L"Y",  L"Z",  L"AA", L"AB", L"AC", L"AD", L"AE", L"AF", L"AG", L"AH", L"AI", L"AJ",
                                 L"AK", L"AL", L"AM", L"AN", L"AO", L"AP", L"AQ", L"AR", L"AS", L"AT", L"AU", L"AV", L"AW", L"AX", L"AY", L"AZ"};

D2D1_COLOR_F parseColour(const std::string& text, D2D1_COLOR_F fallback) {
    if (text.size() != 7 || text[0] != '#') return fallback;
    const unsigned long value = std::strtoul(text.c_str() + 1, nullptr, 16);
    return gfx::rgba((value >> 16) & 255, (value >> 8) & 255, value & 255);
}

D2D1_COLOR_F nightColour(D2D1_COLOR_F colour, float night) {
    const D2D1_MATRIX_5X4_F m = gfx::nightMatrix(night);
    return {colour.r * m._11 + colour.g * m._21 + colour.b * m._31, colour.r * m._12 + colour.g * m._22 + colour.b * m._32,
            colour.r * m._13 + colour.g * m._23 + colour.b * m._33, colour.a};
}

struct FontShape {
    float ascent = 0.9f;
    float descent = 0.2f;
};

FontShape shapeOf(IDWriteTextFormat* format) {
    FontShape shape;
    ComPtr<IDWriteFontCollection> collection;
    format->GetFontCollection(&collection);
    if (!collection) gfx::dwrite()->GetSystemFontCollection(&collection);
    wchar_t family[64];
    format->GetFontFamilyName(family, 64);
    UINT32 index = 0;
    BOOL exists = FALSE;
    collection->FindFamilyName(family, &index, &exists);
    if (!exists) return shape;
    ComPtr<IDWriteFontFamily> fontFamily;
    collection->GetFontFamily(index, &fontFamily);
    ComPtr<IDWriteFont> font;
    fontFamily->GetFirstMatchingFont(format->GetFontWeight(), DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &font);
    if (!font) return shape;
    DWRITE_FONT_METRICS metrics{};
    font->GetMetrics(&metrics);
    shape.ascent = metrics.ascent / (float)metrics.designUnitsPerEm;
    shape.descent = metrics.descent / (float)metrics.designUnitsPerEm;
    return shape;
}

enum class Baseline { Top, Middle, Alphabetic };

void drawText(ID2D1DeviceContext* context, IDWriteTextLayout* layout, IDWriteTextFormat* format, float x, float y, bool centered, Baseline baseline,
              ID2D1Brush* brush) {
    if (!layout) return;
    const FontShape shape = shapeOf(format);
    const float size = format->GetFontSize();
    float baselineY = y;
    if (baseline == Baseline::Top) baselineY = y + shape.ascent * size;
    else if (baseline == Baseline::Middle) baselineY = y + (shape.ascent - shape.descent) * size / 2;
    DWRITE_LINE_METRICS line{};
    UINT32 lines = 0;
    layout->GetLineMetrics(&line, 1, &lines);
    DWRITE_TEXT_METRICS metrics{};
    layout->GetMetrics(&metrics);
    const float left = centered ? x - metrics.widthIncludingTrailingWhitespace / 2 : x;
    context->DrawTextLayout({left, baselineY - line.baseline}, layout, brush, D2D1_DRAW_TEXT_OPTIONS_NONE);
}

Image vignetteImage(int side, float sigma) {
    Image image;
    image.width = image.height = side;
    image.pixels.resize((size_t)side * side);
    std::vector<float> axis(side);
    const float scale = 1 / (sigma * std::sqrt(2.0f));
    for (int i = 0; i < side; i++) {
        const float x = i + 0.5f;
        axis[i] = 0.5f * (std::erf(x * scale) - std::erf((x - side) * scale));
    }
    for (int y = 0; y < side; ++y) {
        for (int x = 0; x < side; ++x) {
            const float alpha = 0.5f * (1 - axis[x] * axis[y]);
            const auto a = static_cast<std::uint32_t>(std::lround(alpha * 255));
            const auto c = static_cast<std::uint32_t>(std::lround(alpha * 17));
            image.pixels[(size_t)y * side + x] = (a << 24) | (c << 16) | (c << 8) | c;
        }
    }
    return image;
}

}

void MapView::resize(float newSide, float scale) {
    if (newSide == side && scale == dpr) return;
    side = std::max(1.0f, newSide);
    dpr = scale;
    texts.clear();
    vignette.Reset();
    monumentFont.Reset();
    layoutCanvas();
    snapToPlayer(100);
}

void MapView::update(const LiveData& data) {
    const double previousMarkers = live.markersAt;
    live = data;
    if (data.map.image != image) {
        image = data.map.image;
        terrain.Reset();
        glides.clear();
        if (image) {
            mapWidth = static_cast<float>(std::max<std::uint32_t>(1, image->width));
            mapHeight = static_cast<float>(std::max<std::uint32_t>(1, image->height));
            mapMargin = static_cast<float>(image->oceanMargin);
            mapSize = static_cast<float>(std::max<std::uint32_t>(1, data.map.mapSize));
            zoom = targetZoom = 1;
            panOffsetX = panOffsetY = velocityX = velocityY = 0;
            followPlayer = true;
            followZoomLocked = false;
            snapPending = true;
            startZoomPending = true;
            layoutCanvas();
        }
    }
    if (data.markersVersion != markersVersion) {
        markersVersion = data.markersVersion;
        if (previousMarkers > 0 && data.markersAt - previousMarkers > STALE_SECONDS) glides.clear();
    }
    rebuildGroups();
}

void MapView::setColours(Colours value) {
    colours = value;
}

void MapView::setLayers(bool grid, bool labels, bool tunnels) {
    showGrid = grid;
    showLabels = labels;
    showTunnels = tunnels;
}

void MapView::layoutCanvas() {
    if (!image) return;
    mapScale = mapSize / (std::max(mapWidth, mapHeight) - 2 * mapMargin);
    canvasScale = std::min(side / mapWidth, side / mapHeight);
    offsetX = side / 2 - mapWidth / 2 * canvasScale;
    offsetY = side / 2 - mapHeight / 2 * canvasScale;
}

float MapView::worldToMapX(float x) const {
    return x * ((mapWidth - 2 * mapMargin) / mapSize) + mapMargin;
}

float MapView::worldToMapY(float y) const {
    return mapHeight - (y * ((mapHeight - 2 * mapMargin) / mapSize) + mapMargin);
}

void MapView::rebuildGroups() {
    groups.clear();
    for (const MapMarker& marker : live.markers) {
        if (marker.type != MarkerType::Player) continue;
        Group* best = nullptr;
        float bestDistance = INFINITY;
        for (Group& group : groups) {
            const float distance = std::hypot(marker.x - group.markers.front()->x, marker.y - group.markers.front()->y);
            if (distance < GROUP_DISTANCE && distance < bestDistance) {
                best = &group;
                bestDistance = distance;
            }
        }
        if (best) best->markers.push_back(&marker);
        else groups.push_back({"", 0, 0, {&marker}});
    }
    for (Group& group : groups) {
        for (const MapMarker* marker : group.markers) {
            group.id += std::to_string(marker->id) + "-";
            group.x += marker->x;
            group.y += marker->y;
        }
        group.x /= group.markers.size();
        group.y /= group.markers.size();
    }
}

std::pair<float, float> MapView::glide(const std::string& key, float x, float y, float rotation, float dt, float* outRotation) {
    auto found = glides.find(key);
    if (found == glides.end()) {
        glides[key] = {x, y, rotation, x, y, rotation, 1};
        if (outRotation) *outRotation = rotation;
        return {x, y};
    }
    Glide& state = found->second;
    const auto at = [&](float t, float& gx, float& gy, float& gr) {
        t = std::clamp(t, 0.0f, 1.0f);
        gx = state.startX + (state.targetX - state.startX) * t;
        gy = state.startY + (state.targetY - state.startY) * t;
        gr = state.startRotation + (std::fmod(std::fmod(state.targetRotation - state.startRotation, 360.0f) + 540.0f, 360.0f) - 180) * t;
    };
    if (dt >= 0 && (x != state.targetX || y != state.targetY || rotation != state.targetRotation)) {
        float gx, gy, gr;
        at(state.progress, gx, gy, gr);
        state = {gx, gy, gr, x, y, rotation, 0};
    }
    if (dt > 0) state.progress = std::min(1.0f, state.progress + dt / GLIDE_SECONDS);
    float gx, gy, gr;
    at(state.progress, gx, gy, gr);
    if (outRotation) *outRotation = gr;
    return {gx, gy};
}

MapView::Target MapView::targetPosition() {
    Target target{mapWidth / 2, mapHeight / 2, 1.5f, false};
    if (live.playerId) {
        const MapMarker* self = nullptr;
        for (const MapMarker& marker : live.markers) {
            if (marker.type == MarkerType::Player && marker.steamId == live.playerId) self = &marker;
        }
        const TeamMember* member = nullptr;
        if (self) {
            for (const TeamMember& m : live.team.members) {
                if (m.steamId == live.playerId) member = &m;
            }
        }
        if (self && member && member->isAlive) {
            std::string key = "m" + std::to_string(self->id);
            float x = self->x;
            float y = self->y;
            for (const Group& group : groups) {
                for (const MapMarker* marker : group.markers) {
                    if (marker == self) {
                        key = "g" + group.id;
                        x = group.x;
                        y = group.y;
                    }
                }
            }
            const auto [gx, gy] = glides.count(key) ? glide(key, glides[key].targetX, glides[key].targetY, glides[key].targetRotation, -1) : std::pair{x, y};
            target = {worldToMapX(gx), worldToMapY(gy), 8, true};
        } else {
            for (const MapNote& note : live.team.mapNotes) {
                if (note.type == 0) {
                    target = {worldToMapX(note.x), worldToMapY(note.y), 8, true};
                    break;
                }
            }
        }
    }
    target.zoom = zoom;
    return target;
}

void MapView::snapToPlayer(float dt) {
    if (!followPlayer || !image) return;
    const Target target = targetPosition();
    const float x = -target.x * target.zoom + (side / 2 - offsetX) / canvasScale;
    const float y = -target.y * target.zoom + (side / 2 - offsetY) / canvasScale;
    if (dt >= 100 || snapPending) {
        panX = x;
        panY = y;
        zoom = target.zoom;
        if (target.found) snapPending = false;
    } else {
        const float t = 1 - std::pow(0.01f, dt);
        panX += (x - panX) * t;
        panY += (y - panY) * t;
        zoom += (target.zoom - zoom) * t;
    }
}

void MapView::pointerDown(float x, float y) {
    pressing = true;
    downX = x;
    downY = y;
}

void MapView::pointerMove(float x, float y) {
    if (!pressing) return;
    const float dx = x - downX;
    const float dy = y - downY;
    panOffsetX = dx / canvasScale;
    panOffsetY = dy / canvasScale;
    if (std::hypot(dx, dy) / dpr >= 5) followPlayer = false;
}

void MapView::pointerUp(float x, float y) {
    if (!pressing) return;
    pointerMove(x, y);
    panX += panOffsetX;
    panY += panOffsetY;
    panOffsetX = panOffsetY = 0;
    pressing = false;
}

void MapView::wheel(float deltaY) {
    const float factor = std::exp(-deltaY * 0.001f);
    if (followPlayer) {
        if (!followZoomLocked) {
            targetZoom = zoom;
            followZoomLocked = true;
        }
    } else {
        zoomOriginX = ((side / 2 - offsetX) / canvasScale - currentPanX()) / zoom;
        zoomOriginY = ((side / 2 - offsetY) / canvasScale - currentPanY()) / zoom;
    }
    targetZoom = std::clamp(targetZoom * factor, 1.0f, 10.0f);
    zoomEaseBase = 1e-6f;
}

void MapView::zoomStep(int direction) {
    wheel(direction > 0 ? -BUTTON_ZOOM : BUTTON_ZOOM);
}

void MapView::follow() {
    followPlayer = true;
}

double MapView::clockHours(double now) const {
    if (!live.time) return -1;
    const ServerTime& time = *live.time;
    if (time.dayLengthMinutes <= 0 || time.timeScale <= 0) return time.time;
    const double elapsed = (now - live.timeAt) * (1440 / time.dayLengthMinutes) * time.timeScale / 3600;
    return std::fmod(time.time + elapsed, 24.0);
}

bool MapView::isNightOnServer(double now) const {
    if (!live.time) return false;
    const double hours = clockHours(now);
    return !(hours >= live.time->sunrise && hours < live.time->sunset);
}

bool MapView::step(double now) {
    const float dt = lastStep > 0 ? static_cast<float>(std::min(0.25, now - lastStep)) : 1 / 60.0f;
    lastStep = now;
    bool moving = false;

    const float nightTarget = colours == Colours::Night ? 1.0f : colours == Colours::Day ? 0.0f : isNightOnServer(now) ? 1.0f : 0.0f;
    if (night != nightTarget) {
        night = night < nightTarget ? std::min(nightTarget, night + dt / NIGHT_FADE_SECONDS) : std::max(nightTarget, night - dt / NIGHT_FADE_SECONDS);
        moving = true;
    }
    if (!image) return moving;

    if (startZoomPending) {
        startZoomPending = false;
        wheel(100000);
        wheel(-std::log(START_ZOOM) * 1000);
    }
    if (!followPlayer) followZoomLocked = false;
    if (zoom != targetZoom) {
        if (followPlayer) {
            const Target target = targetPosition();
            zoomOriginX = target.x;
            zoomOriginY = target.y;
        }
        const float before = zoom;
        const float next = before + (targetZoom - before) * (1 - std::pow(zoomEaseBase, dt));
        zoom = std::abs(next - targetZoom) < 0.001f ? targetZoom : next;
        panX += zoomOriginX * (before - zoom);
        panY += zoomOriginY * (before - zoom);
        moving = true;
    }
    if (followPlayer) {
        const float beforeX = panX;
        const float beforeY = panY;
        snapToPlayer(dt);
        if (!followZoomLocked) targetZoom = zoom;
        if (std::abs(panX - beforeX) * canvasScale > 0.01f || std::abs(panY - beforeY) * canvasScale > 0.01f) moving = true;
    } else if (pressing) {
        velocityX = (currentPanX() - previousPanX) / dt;
        velocityY = (currentPanY() - previousPanY) / dt;
        previousPanX = currentPanX();
        previousPanY = currentPanY();
        moving = true;
    } else {
        panX += velocityX * dt;
        panY += velocityY * dt;
        const float decay = std::pow(0.01f, dt);
        velocityX *= decay;
        velocityY *= decay;
        const float right = (side - offsetX) / canvasScale - mapMargin * zoom;
        const float left = -(mapWidth * zoom + offsetX / canvasScale) + mapMargin * zoom;
        const float bottom = (side - offsetY) / canvasScale - mapMargin * zoom;
        const float top = -(mapHeight * zoom + offsetY / canvasScale) + mapMargin * zoom;
        if (panX > right) panX += 4 * (right - panX) * dt;
        else if (panX < left) panX += 4 * (left - panX) * dt;
        if (panY > bottom) panY += 4 * (bottom - panY) * dt;
        else if (panY < top) panY += 4 * (top - panY) * dt;
        const bool outside = panX > right + 0.01f || panX < left - 0.01f || panY > bottom + 0.01f || panY < top - 0.01f;
        if (outside || std::hypot(velocityX, velocityY) * canvasScale > 0.5f) moving = true;
    }
    const bool fresh = live.markersAt > 0 && nowSeconds() - live.markersAt <= STALE_SECONDS;
    if (fresh) {
        for (const auto& [key, state] : glides) {
            if (state.progress < 1) moving = true;
        }
        for (const MapMarker& marker : live.markers) {
            if (marker.type == MarkerType::CH47) moving = true;
        }
    }
    return moving;
}

void MapView::prepare(ID2D1DeviceContext* context) {
    if (owner != context) {
        owner = context;
        terrain.Reset();
        nightFilter.Reset();
        vignette.Reset();
        bitmaps.clear();
        avatars.clear();
        brush.Reset();
        blur.Reset();
    }
    if (spriteVersion != assets::version()) {
        spriteVersion = assets::version();
        bitmaps.clear();
        texts.clear();
        monumentFont.Reset();
    }
    if (!brush) context->CreateSolidColorBrush(D2D1::ColorF(0, 1), &brush);
    if (!monumentFont) {
        monumentFont = gfx::font(L"Permanent Marker", 16 * dpr, DWRITE_FONT_WEIGHT_NORMAL);
        gridFont = gfx::font(L"Arial", 16 * dpr, DWRITE_FONT_WEIGHT_BOLD);
        labelFont = gridFont;
        clockFont = gfx::font(L"Roboto Condensed", 12 * dpr, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    }
    if (!terrain && image) {
        terrain = gfx::bitmap(context, gfx::decode(image->jpg));
        nightFilter.Reset();
    }
    if (terrain && !nightFilter) {
        context->CreateEffect(CLSID_D2D1ColorMatrix, &nightFilter);
        if (nightFilter) nightFilter->SetInput(0, terrain.Get());
    }
    if (!vignette) vignette = gfx::bitmap(context, vignetteImage(static_cast<int>(std::lround(side)), 50 * dpr));
    context->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
}

ID2D1Bitmap* MapView::sprite(ID2D1DeviceContext* context, Sprite which) {
    const std::string key = "s" + std::to_string((int)which);
    auto found = bitmaps.find(key);
    if (found != bitmaps.end()) return found->second.Get();
    auto created = gfx::bitmap(context, assets::sprite(which));
    bitmaps[key] = created;
    return created.Get();
}

ID2D1Bitmap* MapView::tintedSprite(ID2D1DeviceContext* context, const Image& source, const std::string& key, int colour) {
    const std::string id = key + "#" + std::to_string(colour);
    auto found = bitmaps.find(id);
    if (found != bitmaps.end()) return found->second.Get();
    if (source.empty()) return nullptr;
    auto created = gfx::bitmap(context, gfx::tinted(source, NOTE_COLOURS[colour]));
    bitmaps[id] = created;
    return created.Get();
}

ID2D1Bitmap* MapView::avatar(ID2D1DeviceContext* context, std::uint64_t steamId) {
    auto found = avatars.find(steamId);
    if (found != avatars.end()) return found->second.Get();
    const auto profile = live.players.find(steamId);
    if (profile == live.players.end() || !profile->second || profile->second->avatar.empty()) return nullptr;
    auto created = gfx::bitmap(context, gfx::circleCrop(gfx::decode(profile->second->avatar)));
    avatars[steamId] = created;
    return created.Get();
}

IDWriteTextLayout* MapView::text(IDWriteTextFormat* format, const std::wstring& value, const std::wstring& key) {
    const std::wstring id = key + L"|" + value;
    auto found = texts.find(id);
    if (found != texts.end()) return found->second.Get();
    auto created = gfx::layout(format, value);
    if (created && key == L"clock") {
        ComPtr<IDWriteTypography> typography;
        gfx::dwrite()->CreateTypography(&typography);
        typography->AddFontFeature({DWRITE_FONT_FEATURE_TAG_TABULAR_FIGURES, 1});
        created->SetTypography(typography.Get(), {0, static_cast<UINT32>(value.size())});
    }
    texts[id] = created;
    return created.Get();
}

ID2D1PathGeometry* MapView::icon(const char* key, const char* path) {
    auto found = icons.find(key);
    if (found != icons.end()) return found->second.Get();
    auto created = gfx::svgPath(path);
    icons[key] = created;
    return created.Get();
}

void MapView::fill(ID2D1DeviceContext* context, const D2D1_RECT_F& rect, D2D1_COLOR_F colour) {
    brush->SetColor(colour);
    context->FillRectangle(rect, brush.Get());
}

void MapView::drawTerrain(ID2D1DeviceContext* context) {
    if (!terrain) return;
    const D2D1_RECT_F rect{currentPanX(), currentPanY(), currentPanX() + mapWidth * zoom, currentPanY() + mapHeight * zoom};
    if (night <= 0.001f || !nightFilter) {
        context->DrawBitmap(terrain.Get(), rect, 1, D2D1_INTERPOLATION_MODE_LINEAR);
        return;
    }
    nightFilter->SetValue(D2D1_COLORMATRIX_PROP_COLOR_MATRIX, gfx::nightMatrix(night));
    const D2D1_MATRIX_3X2_F before = [&] {
        D2D1_MATRIX_3X2_F m;
        context->GetTransform(&m);
        return m;
    }();
    const float sx = (rect.right - rect.left) / terrain->GetSize().width;
    const float sy = (rect.bottom - rect.top) / terrain->GetSize().height;
    context->SetTransform(D2D1::Matrix3x2F::Scale(sx, sy) * D2D1::Matrix3x2F::Translation(rect.left, rect.top) * before);
    context->DrawImage(nightFilter.Get(), D2D1_INTERPOLATION_MODE_LINEAR);
    context->SetTransform(before);
}

void MapView::drawGrid(ID2D1DeviceContext* context) {
    if (!showGrid || mapWidth <= 1 || mapHeight <= 1 || mapSize <= 1) return;
    const float originX = currentPanX() + mapMargin * zoom;
    const float originY = currentPanY() + mapMargin * zoom;
    const float cellWorld = mapSize / std::floor(mapSize / 1024 * 7);
    const float cell = cellWorld / mapScale;
    const float step = cell * zoom;
    const float left = -offsetX / canvasScale;
    const float top = -offsetY / canvasScale;
    const float firstX = originX + std::floor((left - originX) / step) * step;
    const float firstY = originY + std::floor((top - originY) / step) * step;
    const float right = left + side / canvasScale;
    const float bottom = top + side / canvasScale;
    const D2D1_COLOR_F colour{0, 0, 0, GRID_ALPHA};

    ComPtr<ID2D1PathGeometry> lines;
    gfx::d2d()->CreatePathGeometry(&lines);
    ComPtr<ID2D1GeometrySink> sink;
    lines->Open(&sink);
    for (float x = firstX; x <= right; x += step) {
        sink->BeginFigure({x, top}, D2D1_FIGURE_BEGIN_HOLLOW);
        sink->AddLine({x, bottom});
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
    }
    for (float y = firstY; y <= bottom; y += step) {
        sink->BeginFigure({left, y}, D2D1_FIGURE_BEGIN_HOLLOW);
        sink->AddLine({right, y});
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
    }
    sink->Close();
    brush->SetColor(colour);
    context->DrawGeometry(lines.Get(), brush.Get(), 1 / canvasScale * dpr);

    if (!showLabels || step * canvasScale < 48 * dpr) return;
    const int cells = static_cast<int>(std::ceil(mapSize / mapScale / cell));
    const float inset = 4 / canvasScale * dpr;
    D2D1_MATRIX_3X2_F mapTransform;
    context->GetTransform(&mapTransform);
    context->SetTransform(D2D1::Matrix3x2F::Translation(offsetX, offsetY));
    float y = originY + inset;
    for (int row = 0; row < cells; ++row, y += step) {
        if (y < firstY || y > bottom) continue;
        float x = originX + inset;
        for (int column = 0; column < cells && column < 52; ++column, x += step) {
            if (x < firstX || x > right) continue;
            const std::wstring label = std::wstring(GRID_LETTERS[column]) + std::to_wstring(row);
            drawText(context, text(gridFont.Get(), label, L"grid"), gridFont.Get(), x * canvasScale, y * canvasScale, false, Baseline::Top, brush.Get());
        }
    }
    context->SetTransform(mapTransform);
}

void MapView::drawLabel(ID2D1DeviceContext* context, const std::wstring& label, float x, float y, float padding) {
    IDWriteTextLayout* layout = text(labelFont.Get(), label, L"label");
    if (!layout) return;
    const FontShape shape = shapeOf(labelFont.Get());
    const float size = labelFont->GetFontSize();
    DWRITE_TEXT_METRICS metrics{};
    layout->GetMetrics(&metrics);
    const float ascent = shape.ascent * size;
    const float descent = shape.descent * size;
    const float baseline = y + ascent;
    const float pad = 2 * dpr;
    fill(context, {x - metrics.widthIncludingTrailingWhitespace / 2 - padding, baseline - ascent - pad, x + metrics.widthIncludingTrailingWhitespace / 2 + padding,
                   baseline + descent + pad},
         {0, 0, 0, 0.25f});
    brush->SetColor(D2D1::ColorF(D2D1::ColorF::White));
    drawText(context, layout, labelFont.Get(), x, baseline, true, Baseline::Alphabetic, brush.Get());
}

void MapView::drawNotes(ID2D1DeviceContext* context, const std::vector<MapNote>& notes, bool leader) {
    for (const MapNote& note : notes) {
        const float x = offsetX + (currentPanX() + worldToMapX(note.x) * zoom) * canvasScale;
        const float y = offsetY + (currentPanY() + worldToMapY(note.y) * zoom) * canvasScale;
        if (note.type == 0) {
            if (leader) continue;
            ID2D1Bitmap* pin = sprite(context, Sprite::Death);
            if (!pin) continue;
            const auto size = pin->GetSize();
            const float scale = 48 / size.height * dpr;
            context->DrawBitmap(pin, {x - size.width / 2 * scale, y - size.height * scale, x + size.width / 2 * scale, y}, 1, D2D1_INTERPOLATION_MODE_LINEAR);
            continue;
        }
        if (note.type != 1) continue;
        const float t = 32 * dpr;
        const int colour = std::clamp(note.colourIndex, 0, 5);
        const D2D1_RECT_F box{x - t / 2, y - t, x + t / 2, y};
        bool drawn = false;
        if (note.icon == 0) {
            ID2D1Bitmap* base = tintedSprite(context, assets::sprite(Sprite::Pin), "pin", colour);
            ID2D1Bitmap* overlay = sprite(context, leader ? Sprite::PinOverlayLeader : Sprite::PinOverlay);
            if (base && overlay) {
                context->DrawBitmap(base, box, 1, D2D1_INTERPOLATION_MODE_LINEAR);
                context->DrawBitmap(overlay, box, 1, D2D1_INTERPOLATION_MODE_LINEAR);
                drawn = true;
            }
        } else {
            const int iconIndex = std::clamp(note.icon, 1, 11);
            ID2D1Bitmap* ring = sprite(context, leader ? Sprite::CircleLeader : Sprite::Circle);
            ID2D1Bitmap* glyph = tintedSprite(context, assets::noteIcon(iconIndex), "icon" + std::to_string(iconIndex), colour);
            if (ring && glyph) {
                brush->SetColor(NOTE_COLOURS[colour]);
                context->FillEllipse(D2D1::Ellipse({x, y - t / 2}, t / 2, t / 2), brush.Get());
                context->DrawBitmap(ring, box, 1, D2D1_INTERPOLATION_MODE_LINEAR);
                context->DrawBitmap(glyph, box, 1, D2D1_INTERPOLATION_MODE_LINEAR);
                drawn = true;
            }
        }
        if (drawn && !note.label.empty()) drawLabel(context, widen(note.label), x, y + 2 * dpr, 6 * dpr);
    }
}

void MapView::drawMarkers(ID2D1DeviceContext* context, double now, float dt) {
    const D2D1_MATRIX_3X2_F screen = D2D1::Matrix3x2F::Translation(offsetX, offsetY);
    context->SetTransform(screen);
    const D2D1_COLOR_F labelColour = gfx::mix({0, 0, 0, 1}, NIGHT_LABEL, night);
    for (const Monument& monument : image->monuments) {
        const float x = (currentPanX() + worldToMapX(monument.x) * zoom) * canvasScale;
        const float y = (currentPanY() + worldToMapY(monument.y) * zoom) * canvasScale;
        if (monument.token == "train_tunnel_display_name" || monument.token == "train_tunnel_link_display_name") {
            if (!showTunnels) continue;
            ID2D1Bitmap* glyph = sprite(context, monument.token == "train_tunnel_display_name" ? Sprite::Tunnel : Sprite::TunnelLink);
            const float circle = 32 * dpr;
            const float size = 20 * dpr;
            brush->SetColor(gfx::rgba(0xF7, 0xEB, 0xE1));
            context->FillEllipse(D2D1::Ellipse({x, y}, circle / 2, circle / 2), brush.Get());
            if (glyph) context->DrawBitmap(glyph, {x - size / 2, y - size / 2, x + size / 2, y + size / 2}, 1, D2D1_INTERPOLATION_MODE_LINEAR);
            continue;
        }
        const std::wstring name = monument.isCustomName ? widen(monument.token) : assets::monumentName(monument.token);
        if (name.empty() || name == L"DungeonBase" || name == L"Monument") continue;
        brush->SetColor(labelColour);
        drawText(context, text(monumentFont.Get(), name, L"monument"), monumentFont.Get(), x, y + 2, true, Baseline::Middle, brush.Get());
    }

    const bool fresh = live.markersAt > 0 && nowSeconds() - live.markersAt <= STALE_SECONDS;
    const float mapToScreen = zoom * canvasScale;
    if (fresh) {
        for (const MapMarker& marker : live.markers) {
            if (marker.type == MarkerType::VendingMachine || marker.type == MarkerType::Player) continue;
            float rotation = 0;
            const auto [gx, gy] = glide("m" + std::to_string(marker.id), marker.x, marker.y, marker.rotation, dt, &rotation);
            const D2D1_MATRIX_3X2_F at =
                D2D1::Matrix3x2F::Translation((currentPanX() + worldToMapX(gx) * zoom) * canvasScale, (currentPanY() + worldToMapY(gy) * zoom) * canvasScale) * screen;
            const auto drawCentered = [&](Sprite which, float size) {
                ID2D1Bitmap* bitmap = sprite(context, which);
                if (!bitmap) return;
                context->SetTransform(at);
                context->DrawBitmap(bitmap, {-size / 2, -size / 2, size / 2, size / 2}, 1, D2D1_INTERPOLATION_MODE_LINEAR);
            };
            const auto drawScaled = [&](Sprite which, float height) -> ID2D1Bitmap* {
                ID2D1Bitmap* bitmap = sprite(context, which);
                if (!bitmap) return nullptr;
                const auto size = bitmap->GetSize();
                const float scale = height / size.height;
                context->SetTransform(D2D1::Matrix3x2F::Rotation(-rotation) * D2D1::Matrix3x2F::Scale(scale, scale) *
                                      D2D1::Matrix3x2F::Scale(mapToScreen, mapToScreen) * at);
                context->DrawBitmap(bitmap, {-size.width / 2, -size.height / 2, size.width / 2, size.height / 2}, 1, D2D1_INTERPOLATION_MODE_LINEAR);
                return bitmap;
            };
            switch (marker.type) {
            case MarkerType::Crate: drawCentered(Sprite::Crate, 32 * dpr); break;
            case MarkerType::Explosion: drawCentered(Sprite::Explosion, 32 * dpr); break;
            case MarkerType::CargoShip: drawScaled(Sprite::Cargo, 150); break;
            case MarkerType::TravellingVendor: drawScaled(Sprite::Vendor, 85); break;
            case MarkerType::CH47: {
                ID2D1Bitmap* rotor = sprite(context, Sprite::Rotor);
                if (!rotor || !drawScaled(Sprite::Chinook, 85)) break;
                D2D1_MATRIX_3X2_F body;
                context->GetTransform(&body);
                const float spin = static_cast<float>(std::fmod(0.01 * now * 1000, 2 * PI)) * 180 / PI;
                context->SetTransform(D2D1::Matrix3x2F::Rotation(spin) * D2D1::Matrix3x2F::Translation(0, -32) * body);
                context->DrawBitmap(rotor, {-40, -40, 40, 40}, 1, D2D1_INTERPOLATION_MODE_LINEAR);
                context->SetTransform(D2D1::Matrix3x2F::Rotation(-spin) * D2D1::Matrix3x2F::Translation(0, 32) * body);
                context->DrawBitmap(rotor, {-40, -40, 40, 40}, 1, D2D1_INTERPOLATION_MODE_LINEAR);
                break;
            }
            default: break;
            }
        }
    }

    context->SetTransform(screen);
    if (live.state == LinkState::Map) {
        context->SetTransform(D2D1::Matrix3x2F::Identity());
        drawNotes(context, live.team.mapNotes, false);
        drawNotes(context, live.team.leaderMapNotes, true);
    }

    if (!fresh) return;
    for (const Group& group : groups) {
        const auto [gx, gy] = glide("g" + group.id, group.x, group.y, 0, dt);
        const float x = offsetX + (currentPanX() + worldToMapX(gx) * zoom) * canvasScale;
        const float y = offsetY + (currentPanY() + worldToMapY(gy) * zoom) * canvasScale;
        context->SetTransform(D2D1::Matrix3x2F::Scale(PLAYER_SCALE * playerScale, PLAYER_SCALE * playerScale) * D2D1::Matrix3x2F::Translation(x, y));
        const float size = 32 * dpr;
        const float spacing = 24 * dpr;
        float at = -(size + std::max(0, static_cast<int>(group.markers.size()) - 1) * spacing) / 2 + size / 2;
        for (auto it = group.markers.rbegin(); it != group.markers.rend(); ++it) {
            const MapMarker* marker = *it;
            if (!marker->steamId) continue;
            ID2D1Bitmap* face = avatar(context, marker->steamId);
            if (!face) continue;
            brush->SetColor(D2D1::ColorF(0, 1));
            context->FillEllipse(D2D1::Ellipse({at, 0}, size / 2 + 2, size / 2 + 2), brush.Get());
            context->DrawBitmap(face, {at - size / 2, -size / 2, at + size / 2, size / 2}, 1, D2D1_INTERPOLATION_MODE_LINEAR);
            at += spacing;
        }
    }
}

void MapView::draw(ID2D1DeviceContext* context, double now) {
    prepare(context);
    const float dt = lastDraw > 0 ? static_cast<float>(std::min(0.25, now - lastDraw)) : 0;
    lastDraw = now;
    if (!image) return;
    const D2D1_COLOR_F background = parseColour(image->background, gfx::rgba(0x2A, 0x52, 0x5D));
    context->SetTransform(D2D1::Matrix3x2F::Identity());
    fill(context, {0, 0, side, side}, night > 0.001f ? nightColour(background, night) : background);
    context->SetTransform(D2D1::Matrix3x2F::Scale(canvasScale, canvasScale) * D2D1::Matrix3x2F::Translation(offsetX, offsetY));
    drawTerrain(context);
    drawGrid(context);
    drawMarkers(context, now, dt);
    context->SetTransform(D2D1::Matrix3x2F::Identity());
    if (vignette) context->DrawBitmap(vignette.Get(), {0, 0, side, side});
}

namespace {
constexpr IconPath people{24, 24, "M5 7a4 4 0 1 0 8 0a4 4 0 1 0-8 0ZM1.5 21v-1.5A5.5 5.5 0 0 1 7 14h4a5.5 5.5 0 0 1 5.5 5.5V21ZM14.5 7.5a3 3 0 1 0 6 0a3 3 0 1 0-6 0ZM18 13.2a5 5 0 0 1 4.5 5V21h-4.3v-1.5a7 7 0 0 0-1.6-4.6Z"};
}

void MapView::drawBadges(ID2D1DeviceContext* context, ID2D1Bitmap* map, const D2D1_MATRIX_3X2_F& origin, double now) {
    if (!clockFont) return;
    if (showClock) {
        const double hours = clockHours(now);
        std::wstring label = L"Loading";
        const char* key = nullptr;
        const IconPath* glyph = nullptr;
        if (live.time) {
            if (hours >= 0) {
                const int h = (int)hours;
                const int m = static_cast<int>(60 * (hours - h));
                wchar_t buffer[8];
                swprintf_s(buffer, L"%02d:%02d", h, m);
                label = buffer;
            } else {
                label.clear();
            }
            const bool day = !isNightOnServer(now);
            key = day ? "sun" : "moon";
            glyph = day ? &icons::sun : &icons::moon;
        }
        drawPill(context, map, origin, false, label, L"", key, glyph);
    }
    if (showCount && live.info && live.info->maxPlayers) {
        const std::wstring label = std::to_wstring(live.info->players) + L"/" + std::to_wstring(live.info->maxPlayers);
        const std::wstring queue = live.info->queued ? L"+" + std::to_wstring(live.info->queued) : L"";
        drawPill(context, map, origin, true, label, queue, "people", &people);
    }
}

void MapView::drawPill(ID2D1DeviceContext* context, ID2D1Bitmap* map, const D2D1_MATRIX_3X2_F& origin, bool onRight, const std::wstring& label,
                       const std::wstring& extra, const char* key, const IconPath* glyph) {
    IDWriteTextLayout* layout = text(clockFont.Get(), label, L"clock");
    if (!layout) return;
    IDWriteTextLayout* more = extra.empty() ? nullptr : text(clockFont.Get(), extra, L"clock");
    DWRITE_TEXT_METRICS metrics{};
    layout->GetMetrics(&metrics);
    DWRITE_TEXT_METRICS moreMetrics{};
    if (more) more->GetMetrics(&moreMetrics);
    const float iconSize = 12 * dpr;
    const float gap = 5 * dpr;
    const float extraGap = 4 * dpr;
    const float width = 8 * dpr * 2 + (glyph ? iconSize + gap : 0) + metrics.widthIncludingTrailingWhitespace +
                        (more ? extraGap + moreMetrics.widthIncludingTrailingWhitespace : 0);
    const float height = 22 * dpr;
    const float left = onRight ? side - 7 * dpr - width : 7 * dpr;
    const D2D1_RECT_F box{left, 7 * dpr, left + width, 7 * dpr + height};
    const D2D1_ROUNDED_RECT pill{box, 11 * dpr, 11 * dpr};

    context->SetTransform(origin);
    ComPtr<ID2D1RoundedRectangleGeometry> shape;
    gfx::d2d()->CreateRoundedRectangleGeometry(pill, &shape);
    if (map) {
        if (!blur) context->CreateEffect(CLSID_D2D1GaussianBlur, &blur);
        if (blur) {
            blur->SetInput(0, map);
            blur->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, 10 * dpr / 2);
            blur->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_HARD);
            context->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), shape.Get()), nullptr);
            context->DrawImage(blur.Get());
            context->PopLayer();
        }
    }
    brush->SetColor({0, 0, 0, 0.62f});
    context->FillRoundedRectangle(pill, brush.Get());
    brush->SetColor(D2D1::ColorF(D2D1::ColorF::White));
    float x = box.left + 8 * dpr;
    if (glyph) {
        ID2D1PathGeometry* shapeGlyph = icon(key, glyph->data);
        const float scale = iconSize / std::max(glyph->width, glyph->height);
        const float drawnWidth = glyph->width * scale;
        const float drawnHeight = glyph->height * scale;
        const float iconTop = box.top + (height - iconSize) / 2;
        context->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale) *
                              D2D1::Matrix3x2F::Translation(x + (iconSize - drawnWidth) / 2, iconTop + (iconSize - drawnHeight) / 2) * origin);
        context->FillGeometry(shapeGlyph, brush.Get());
        context->SetTransform(origin);
        x += iconSize + gap;
    }
    DWRITE_LINE_METRICS line{};
    UINT32 lines = 0;
    layout->GetLineMetrics(&line, 1, &lines);
    const float lineBox = 14 * dpr;
    const float textTop = box.top + 4 * dpr + (lineBox - line.height) / 2;
    context->DrawTextLayout({x, textTop}, layout, brush.Get());
    if (more) {
        brush->SetColor({1, 1, 1, 0.6f});
        context->DrawTextLayout({x + metrics.widthIncludingTrailingWhitespace + extraGap, textTop}, more, brush.Get());
    }
}
