#pragma once
#include "util.h"

#include <d2d1_3.h>
#include <dwrite_3.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <map>
#include <memory>

using Microsoft::WRL::ComPtr;

struct Image {
    int width = 0;
    int height = 0;
    std::vector<std::uint32_t> pixels;
    bool empty() const { return pixels.empty(); }
};

namespace gfx {

ID2D1Factory1* d2d();
IDWriteFactory5* dwrite();
IWICImagingFactory* wic();

Image decode(const Bytes& data);
Image tinted(const Image& image, D2D1_COLOR_F colour);
Image circleCrop(const Image& image);
ComPtr<ID2D1Bitmap> bitmap(ID2D1RenderTarget* target, const Image& image);
ComPtr<ID2D1PathGeometry> svgPath(const char* data);
Image roundedShadow(float width, float height, float radius, float blur, float opacity);

void addFont(const Bytes& data);
ComPtr<IDWriteTextFormat> font(const wchar_t* family, float size, DWRITE_FONT_WEIGHT weight);
ComPtr<IDWriteTextLayout> layout(IDWriteTextFormat* format, const std::wstring& text, float width = 4096, float height = 4096);

D2D1_COLOR_F rgba(int r, int g, int b, float a = 1);
D2D1_COLOR_F mix(D2D1_COLOR_F a, D2D1_COLOR_F b, float t);
D2D1_MATRIX_5X4_F nightMatrix(float night);

class Surface {
public:
    ~Surface() { release(); }
    bool resize(int width, int height);
    void reset() {
        release();
        pixelWidth = pixelHeight = 0;
    }
    ID2D1DeviceContext* begin();
    bool end();
    void present(HWND window, int x, int y, BYTE alpha = 255);
    int width() const { return pixelWidth; }
    int height() const { return pixelHeight; }

private:
    HDC dc = nullptr;
    HBITMAP dib = nullptr;
    int pixelWidth = 0;
    int pixelHeight = 0;
    ComPtr<ID2D1DCRenderTarget> target;
    ComPtr<ID2D1DeviceContext> context;
    void release();
};

}

class Ease {
public:
    constexpr Ease(float x1, float y1, float x2, float y2) : x1(x1), y1(y1), x2(x2), y2(y2) {}
    float operator()(float t) const;

private:
    float x1, y1, x2, y2;
};

namespace ease {
inline constexpr Ease out{0.22f, 0.9f, 0.28f, 1};
inline constexpr Ease spring{0.34f, 1.45f, 0.5f, 1};
inline constexpr Ease springHigh{0.34f, 1.6f, 0.5f, 1};
inline constexpr Ease linear{0, 0, 1, 1};
inline constexpr Ease standard{0.25f, 0.1f, 0.25f, 1};
inline constexpr Ease bounce{0.3f, 1.2f, 0.5f, 1};
inline constexpr Ease snap{0.3f, 1.3f, 0.5f, 1};
inline constexpr Ease lift{0.3f, 1.4f, 0.5f, 1};
inline constexpr Ease slide{0.3f, 1, 0.5f, 1};
}

class Tween {
public:
    explicit Tween(float value = 0) : from(value), to(value) {}
    void set(float target, double now, float duration, const Ease& curve, float delay = 0);
    void jump(float value);
    float value(double now) const;
    float target() const { return to; }
    bool moving(double now) const { return now < start + delay + duration && from != to; }

private:
    float from;
    float to;
    double start = 0;
    float duration = 0;
    float delay = 0;
    Ease curve = ease::linear;
};
