#include "gfx.h"

#include <shlwapi.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace {

struct Factories {
    ComPtr<ID2D1Factory1> d2d;
    ComPtr<IDWriteFactory5> dwrite;
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IDWriteInMemoryFontFileLoader> fontLoader;
    std::vector<ComPtr<IDWriteFontFile>> fontFiles;
    ComPtr<IDWriteFontCollection1> fonts;

    Factories() {
        D2D1_FACTORY_OPTIONS options{};
        D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), &options, &d2d);
        DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory5), reinterpret_cast<IUnknown**>(dwrite.GetAddressOf()));
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
        if (dwrite) {
            dwrite->CreateInMemoryFontFileLoader(&fontLoader);
            dwrite->RegisterFontFileLoader(fontLoader.Get());
        }
    }
};

Factories& factories() {
    static Factories instance;
    return instance;
}

class PathParser {
public:
    explicit PathParser(const char* data) : at(data) {}

    void build(ID2D1GeometrySink* sink) {
        char command = 0;
        D2D1_POINT_2F current{0, 0};
        D2D1_POINT_2F start{0, 0};
        D2D1_POINT_2F lastControl{0, 0};
        char lastCommand = 0;
        bool open = false;
        auto begin = [&](D2D1_POINT_2F point) {
            if (open) sink->EndFigure(D2D1_FIGURE_END_OPEN);
            sink->BeginFigure(point, D2D1_FIGURE_BEGIN_FILLED);
            open = true;
            start = point;
        };
        for(;;) {
            skip();
            if (!*at) break;
            if (std::isalpha(static_cast<unsigned char>(*at))) command = *at++;
            else if (!command) break;
            const bool relative = std::islower(static_cast<unsigned char>(command));
            const D2D1_POINT_2F base = relative ? current : D2D1_POINT_2F{0, 0};
            switch (std::toupper(static_cast<unsigned char>(command))) {
            case 'M': {
                D2D1_POINT_2F point{base.x + number(), base.y + number()};
                begin(point);
                current = point;
                command = relative ? 'l' : 'L';
                break;
            }
            case 'L': {
                D2D1_POINT_2F point{base.x + number(), base.y + number()};
                sink->AddLine(point);
                current = point;
                break;
            }
            case 'H':
                current.x = (relative ? current.x : 0) + number();
                sink->AddLine(current);
                break;
            case 'V':
                current.y = (relative ? current.y : 0) + number();
                sink->AddLine(current);
                break;
            case 'C': {
                D2D1_POINT_2F a{base.x + number(), base.y + number()};
                D2D1_POINT_2F b{base.x + number(), base.y + number()};
                D2D1_POINT_2F end{base.x + number(), base.y + number()};
                sink->AddBezier({a, b, end});
                lastControl = b;
                current = end;
                break;
            }
            case 'S': {
                const bool smooth = std::strchr("CcSs", lastCommand) != nullptr;
                D2D1_POINT_2F a = smooth ? D2D1_POINT_2F{2 * current.x - lastControl.x, 2 * current.y - lastControl.y} : current;
                D2D1_POINT_2F b{base.x + number(), base.y + number()};
                D2D1_POINT_2F end{base.x + number(), base.y + number()};
                sink->AddBezier({a, b, end});
                lastControl = b;
                current = end;
                break;
            }
            case 'Q': {
                D2D1_POINT_2F a{base.x + number(), base.y + number()};
                D2D1_POINT_2F end{base.x + number(), base.y + number()};
                sink->AddQuadraticBezier({a, end});
                lastControl = a;
                current = end;
                break;
            }
            case 'T': {
                const bool smooth = std::strchr("QqTt", lastCommand) != nullptr;
                D2D1_POINT_2F a = smooth ? D2D1_POINT_2F{2 * current.x - lastControl.x, 2 * current.y - lastControl.y} : current;
                D2D1_POINT_2F end{base.x + number(), base.y + number()};
                sink->AddQuadraticBezier({a, end});
                lastControl = a;
                current = end;
                break;
            }
            case 'A': {
                const float rx = number();
                const float ry = number();
                const float rotation = number();
                const bool large = flag();
                const bool sweep = flag();
                D2D1_POINT_2F end{base.x + number(), base.y + number()};
                sink->AddArc({end, {std::abs(rx), std::abs(ry)}, rotation, sweep ? D2D1_SWEEP_DIRECTION_CLOCKWISE : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE,
                              large ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL});
                current = end;
                break;
            }
            case 'Z':
                if (open) sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                open = false;
                current = start;
                break;
            default:
                return;
            }
            lastCommand = command;
            if (std::toupper(static_cast<unsigned char>(command)) == 'Z') command = 0;
        }
        if (open) sink->EndFigure(D2D1_FIGURE_END_OPEN);
    }

private:
    const char* at;

    void skip() {
        while (*at && (std::isspace(static_cast<unsigned char>(*at)) || *at == ',')) ++at;
    }

    float number() {
        skip();
        char* end = nullptr;
        const float value = std::strtof(at, &end);
        if (end == at) {
            ++at;
            return 0;
        }
        at = end;
        return value;
    }

    bool flag() {
        skip();
        const bool value = *at == '1';
        if (*at) ++at;
        return value;
    }
};

void gaussianBlur(std::vector<float>& values, int width, int height, float sigma) {
    if (sigma <= 0.01f) return;
    const int radius = static_cast<int>(std::ceil(sigma * 3));
    std::vector<float> kernel(radius * 2 + 1);
    float sum = 0;
    for(int i = -radius; i <= radius; ++i) sum += kernel[i + radius] = std::exp(-(i * i) / (2 * sigma * sigma));
    for(float& k : kernel) k /= sum;
    std::vector<float> temp(values.size());
    for(int y = 0; y < height; ++y) {
        for(int x = 0; x < width; ++x) {
            float total = 0;
            for(int i = -radius; i <= radius; ++i) {
                const int sx = std::clamp(x + i, 0, width - 1);
                total += values[y * width + sx] * kernel[i + radius];
            }
            temp[y * width + x] = total;
        }
    }
    for(int y = 0; y < height; ++y) {
        for(int x = 0; x < width; ++x) {
            float total = 0;
            for(int i = -radius; i <= radius; ++i) {
                const int sy = std::clamp(y + i, 0, height - 1);
                total += temp[sy * width + x] * kernel[i + radius];
            }
            values[y * width + x] = total;
        }
    }
}

void rebuildFonts() {
    auto& f = factories();
    ComPtr<IDWriteFontSetBuilder1> builder;
    if (FAILED(f.dwrite->CreateFontSetBuilder(&builder))) return;
    for(const auto& file : f.fontFiles) builder->AddFontFile(file.Get());
    ComPtr<IDWriteFontSet> set;
    if (FAILED(builder->CreateFontSet(&set))) return;
    f.fonts.Reset();
    f.dwrite->CreateFontCollectionFromFontSet(set.Get(), &f.fonts);
}

bool hasFamily(const wchar_t* family) {
    auto& f = factories();
    if (!f.fonts) return false;
    UINT32 index = 0;
    BOOL exists = FALSE;
    f.fonts->FindFamilyName(family, &index, &exists);
    return exists != FALSE;
}

}

namespace gfx {

ID2D1Factory1* d2d() {
    return factories().d2d.Get();
}

IDWriteFactory5* dwrite() {
    return factories().dwrite.Get();
}

IWICImagingFactory* wic() {
    return factories().wic.Get();
}

Image decode(const Bytes& data) {
    Image image;
    if (data.empty() || !wic()) return image;
    ComPtr<IStream> stream;
    stream.Attach(SHCreateMemStream(data.data(), static_cast<UINT>(data.size())));
    if (!stream) return image;
    ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(wic()->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder))) return image;
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, &frame))) return image;
    ComPtr<IWICFormatConverter> converter;
    wic()->CreateFormatConverter(&converter);
    if (FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) return image;
    UINT width = 0;
    UINT height = 0;
    converter->GetSize(&width, &height);
    image.width = (int)width;
    image.height = (int)height;
    image.pixels.resize((size_t)width * height);
    if (FAILED(converter->CopyPixels(nullptr, width * 4, width * height * 4, reinterpret_cast<BYTE*>(image.pixels.data())))) image = {};
    return image;
}

Image tinted(const Image& image, D2D1_COLOR_F colour) {
    Image result = image;
    for(std::uint32_t& pixel : result.pixels) {
        const float alpha = (pixel >> 24) / 255.0f;
        const auto channel = [&](float value) { return static_cast<std::uint32_t>(std::lround(value * alpha * 255)); };
        pixel = (pixel & 0xFF000000u) | (channel(colour.r) << 16) | (channel(colour.g) << 8) | channel(colour.b);
    }
    return result;
}

Image circleCrop(const Image& image) {
    Image result = image;
    const float cx = image.width / 2.0f;
    const float cy = image.height / 2.0f;
    const float radius = std::min(cx, cy);
    for(int y = 0; y < image.height; ++y) {
        for(int x = 0; x < image.width; ++x) {
            const float distance = std::hypot(x + 0.5f - cx, y + 0.5f - cy);
            const float coverage = std::clamp(radius - distance + 0.5f, 0.0f, 1.0f);
            std::uint32_t& pixel = result.pixels[(size_t)y * image.width + x];
            const auto scale = [&](std::uint32_t value) { return static_cast<std::uint32_t>(std::lround(value * coverage)); };
            pixel = (scale(pixel >> 24) << 24) | (scale((pixel >> 16) & 255) << 16) | (scale((pixel >> 8) & 255) << 8) | scale(pixel & 255);
        }
    }
    return result;
}

ComPtr<ID2D1Bitmap> bitmap(ID2D1RenderTarget* target, const Image& image) {
    ComPtr<ID2D1Bitmap> result;
    if (image.empty()) return result;
    const auto props = D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    target->CreateBitmap(D2D1::SizeU(image.width, image.height), image.pixels.data(), image.width * 4, props, &result);
    return result;
}

ComPtr<ID2D1PathGeometry> svgPath(const char* data) {
    ComPtr<ID2D1PathGeometry> geometry;
    d2d()->CreatePathGeometry(&geometry);
    ComPtr<ID2D1GeometrySink> sink;
    geometry->Open(&sink);
    sink->SetFillMode(D2D1_FILL_MODE_WINDING);
    PathParser(data).build(sink.Get());
    sink->Close();
    return geometry;
}

Image roundedShadow(float width, float height, float radius, float blur, float opacity) {
    const float sigma = blur / 2;
    const int margin = static_cast<int>(std::ceil(sigma * 3)) + 1;
    Image image;
    image.width = static_cast<int>(std::ceil(width)) + margin * 2;
    image.height = static_cast<int>(std::ceil(height)) + margin * 2;
    std::vector<float> mask((size_t)image.width * image.height);
    for(int y = 0; y < image.height; ++y) {
        for(int x = 0; x < image.width; ++x) {
            const float px = x + 0.5f - margin - width / 2;
            const float py = y + 0.5f - margin - height / 2;
            const float qx = std::abs(px) - width / 2 + radius;
            const float qy = std::abs(py) - height / 2 + radius;
            const float outside = std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f) - radius;
            mask[(size_t)y * image.width + x] = std::clamp(0.5f - outside, 0.0f, 1.0f);
        }
    }
    gaussianBlur(mask, image.width, image.height, sigma);
    image.pixels.resize(mask.size());
    for(size_t i = 0; i < mask.size(); ++i) image.pixels[i] = static_cast<std::uint32_t>(std::lround(std::clamp(mask[i] * opacity, 0.0f, 1.0f) * 255)) << 24;
    return image;
}

void addFont(const Bytes& data) {
    auto& f = factories();
    if (data.size() < 4 || !f.fontLoader) return;
    Bytes raw = data;
    const std::string magic(data.begin(), data.begin() + 4);
    if (magic == "wOF2" || magic == "wOFF") {
        ComPtr<IDWriteFontFileStream> stream;
        const auto type = magic == "wOF2" ? DWRITE_CONTAINER_TYPE_WOFF2 : DWRITE_CONTAINER_TYPE_WOFF;
        if (FAILED(f.dwrite->UnpackFontFile(type, data.data(), static_cast<UINT32>(data.size()), &stream))) return;
        UINT64 size = 0;
        stream->GetFileSize(&size);
        const void* start = nullptr;
        void* context = nullptr;
        if (FAILED(stream->ReadFileFragment(&start, 0, size, &context))) return;
        raw.assign(static_cast<const std::uint8_t*>(start), static_cast<const std::uint8_t*>(start) + size);
        stream->ReleaseFileFragment(context);
    }
    ComPtr<IDWriteFontFile> file;
    if (FAILED(f.fontLoader->CreateInMemoryFontFileReference(f.dwrite.Get(), raw.data(), static_cast<UINT32>(raw.size()), nullptr, &file))) return;
    f.fontFiles.push_back(file);
    rebuildFonts();
}

ComPtr<IDWriteTextFormat> font(const wchar_t* family, float size, DWRITE_FONT_WEIGHT weight) {
    ComPtr<IDWriteTextFormat> format;
    IDWriteFontCollection* collection = hasFamily(family) ? factories().fonts.Get() : nullptr;
    dwrite()->CreateTextFormat(family, collection, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", &format);
    if (format) format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    return format;
}

ComPtr<IDWriteTextLayout> layout(IDWriteTextFormat* format, const std::wstring& text, float width, float height) {
    ComPtr<IDWriteTextLayout> result;
    dwrite()->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format, width, height, &result);
    return result;
}

D2D1_COLOR_F rgba(int r, int g, int b, float a) {
    return {r / 255.0f, g / 255.0f, b / 255.0f, a};
}

D2D1_COLOR_F mix(D2D1_COLOR_F a, D2D1_COLOR_F b, float t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}

D2D1_MATRIX_5X4_F nightMatrix(float night) {
    const D2D1_COLOR_F tint = rgba(125, 140, 200);
    const float b = 1 - 0.15f * night;
    const float s = 1 - 0.7f * night;
    const float m[3][3] = {{0.213f + 0.787f * s, 0.715f - 0.715f * s, 0.072f - 0.072f * s},
                           {0.213f - 0.213f * s, 0.715f + 0.285f * s, 0.072f - 0.072f * s},
                           {0.213f - 0.213f * s, 0.715f - 0.715f * s, 0.072f + 0.928f * s}};
    const float multiply[3] = {1 - night + night * tint.r, 1 - night + night * tint.g, 1 - night + night * tint.b};
    D2D1_MATRIX_5X4_F result{};
    float* out = &result._11;
    for(int input = 0; input < 3; ++input) {
        for(int output = 0; output < 3; ++output) out[input * 4 + output] = m[output][input] * b * multiply[output];
    }
    result._44 = 1;
    return result;
}

void Surface::release() {
    context.Reset();
    target.Reset();
    if (dc) DeleteDC(dc);
    if (dib) DeleteObject(dib);
    dc = nullptr;
    dib = nullptr;
}

bool Surface::resize(int width, int height) {
    width = std::max(1, width);
    height = std::max(1, height);
    if (width == pixelWidth && height == pixelHeight && dc) return true;
    if (dc) DeleteDC(dc);
    if (dib) DeleteObject(dib);
    dc = nullptr;
    dib = nullptr;
    pixelWidth = width;
    pixelHeight = height;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof info.bmiHeader;
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    HDC screen = GetDC(nullptr);
    dc = CreateCompatibleDC(screen);
    ReleaseDC(nullptr, screen);
    void* bits = nullptr;
    dib = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    SelectObject(dc, dib);
    return dib != nullptr;
}

ID2D1DeviceContext* Surface::begin() {
    if (!dc) return nullptr;
    if (!target) {
        const auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                                                             D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
        if (FAILED(d2d()->CreateDCRenderTarget(&props, &target))) return nullptr;
        target.As(&context);
        if (!context) return nullptr;
    }
    const RECT rect{0, 0, pixelWidth, pixelHeight};
    target->BindDC(dc, &rect);
    context->BeginDraw();
    context->SetTransform(D2D1::Matrix3x2F::Identity());
    context->Clear(D2D1::ColorF(0, 0));
    return context.Get();
}

bool Surface::end() {
    if (!context) return false;
    const HRESULT result = context->EndDraw();
    if (result == D2DERR_RECREATE_TARGET) {
        context.Reset();
        target.Reset();
    }
    return SUCCEEDED(result);
}

void Surface::present(HWND window, int x, int y, BYTE alpha) {
    if (!dc) return;
    POINT destination{x, y};
    SIZE size{pixelWidth, pixelHeight};
    POINT origin{0, 0};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, alpha, AC_SRC_ALPHA};
    UpdateLayeredWindow(window, nullptr, &destination, &size, dc, &origin, 0, &blend, ULW_ALPHA);
}

}

float Ease::operator()(float t) const {
    if (t <= 0) return 0;
    if (t >= 1) return 1;
    const auto curve = [](float a, float b, float s) {
        const float u = 1 - s;
        return 3 * u * u * s * a + 3 * u * s * s * b + s * s * s;
    };
    float low = 0;
    float high = 1;
    float s = t;
    for(int i = 0; i < 24; ++i) {
        s = (low + high) / 2;
        if (curve(x1, x2, s) < t) low = s;
        else high = s;
    }
    return curve(y1, y2, s);
}

void Tween::set(float target, double now, float length, const Ease& easing, float wait) {
    if (target == to && moving(now)) return;
    from = value(now);
    to = target;
    start = now;
    duration = length;
    delay = wait;
    curve = easing;
    if (length <= 0 && wait <= 0) from = to;
}

void Tween::jump(float target) {
    from = to = target;
    duration = 0;
    delay = 0;
}

float Tween::value(double now) const {
    if (from == to || duration <= 0) return now >= start + delay ? to : from;
    const double t = (now - start - delay) / duration;
    if (t <= 0) return from;
    if (t >= 1) return to;
    return from + (to - from) * curve((float)t);
}
