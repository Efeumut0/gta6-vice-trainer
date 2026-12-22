#include "canvas.h"

#include <windows.h>
#include <d2d1.h>
#include <d2d1helper.h>
#include <dwrite.h>
#include <wincodec.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <unordered_map>
#include <vector>

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "ole32.lib")

namespace canvas {
namespace {

template <class T> void drop(T*& p) {
    if (p) { p->Release(); p = nullptr; }
}

enum Kind { Box, Circle, Picture, Tint, Text };
struct Item {
    Kind kind = Box;
    float x = 0, y = 0, w = 0, h = 0, opacity = 1;
    uint32_t color = 0;
    BoxStyle box;
    TextStyle style;
    std::wstring words;
    Image picture = 0;
    bool operator==(const Item& o) const {
        return kind == o.kind && x == o.x && y == o.y && w == o.w && h == o.h && opacity == o.opacity &&
            color == o.color && picture == o.picture && box.fill == o.box.fill && box.radius == o.box.radius &&
            box.border == o.box.border && box.border_width == o.box.border_width && style.size == o.style.size &&
            style.color == o.style.color && style.font == o.style.font && style.flags == o.style.flags &&
            style.max_width == o.style.max_width && style.max_lines == o.style.max_lines && words == o.words;
    }
};
struct File { std::wstring path; int max_pixels; };

// Script fiber side.
std::vector<Item> g_list;
IDWriteFactory* g_measure = nullptr;
std::unordered_map<std::wstring, float> g_widths;

// Shared.
std::mutex g_lock;
std::vector<Item> g_shown; // under g_lock, like the next two
bool g_changed = false;
std::vector<File> g_files;
std::atomic<bool> g_run{false};
HANDLE g_thread = nullptr, g_wake = nullptr;

std::wstring wide(const std::string& s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring out(size_t((std::max)(n, 0)), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), out.data(), n);
    return out;
}

IDWriteTextFormat* make_format(IDWriteFactory* write, Font font, float pixels) {
    IDWriteTextFormat* format = nullptr;
    const wchar_t* family = font == Condensed ? L"Bahnschrift" : font == Impact ? L"Impact" : L"Segoe UI";
    const auto weight = font == Condensed ? DWRITE_FONT_WEIGHT_BOLD :
        font == Impact ? DWRITE_FONT_WEIGHT_NORMAL : DWRITE_FONT_WEIGHT_SEMI_BOLD;
    const auto stretch = font == Condensed ? DWRITE_FONT_STRETCH_CONDENSED : DWRITE_FONT_STRETCH_NORMAL;
    if (FAILED(write->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, stretch, pixels, L"", &format)))
        return nullptr;
    format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    return format;
}

// The game's window: the largest plain window of this process. The trainer's own overlays are layered.
HWND game_window() {
    struct Best { HWND window = nullptr; long long area = 0; } best;
    EnumWindows([](HWND window, LPARAM data) -> BOOL {
        DWORD process = 0;
        GetWindowThreadProcessId(window, &process);
        if (process != GetCurrentProcessId() || !IsWindowVisible(window) || IsIconic(window) ||
            GetWindow(window, GW_OWNER) || (GetWindowLongPtrW(window, GWL_EXSTYLE) & (WS_EX_LAYERED | WS_EX_TOOLWINDOW)))
            return TRUE;
        RECT area{};
        GetClientRect(window, &area);
        auto& found = *reinterpret_cast<Best*>(data);
        const long long pixels = static_cast<long long>(area.right) * area.bottom;
        if (pixels >= 320 * 200 && pixels > found.area) found = {window, pixels};
        return TRUE;
    }, reinterpret_cast<LPARAM>(&best));
    return best.window;
}

struct Painter {
    ID2D1Factory* factory = nullptr;
    IDWriteFactory* write = nullptr;
    IWICImagingFactory* wic = nullptr;
    ID2D1DCRenderTarget* target = nullptr;
    ID2D1SolidColorBrush* brush = nullptr;
    HDC dc = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ old_bitmap = nullptr;
    int side = 0;
    struct Loaded { ID2D1Bitmap* bitmap = nullptr; bool tried = false; };
    std::vector<Loaded> pictures;

    bool open() {
        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &factory)) ||
            FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&write))) ||
            FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))))
            return false;
        dc = CreateCompatibleDC(nullptr);
        // In software: the game keeps the graphics card for itself.
        const auto properties = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
        if (!dc || FAILED(factory->CreateDCRenderTarget(&properties, &target))) return false;
        target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        return SUCCEEDED(target->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &brush));
    }
    void close() {
        for (auto& picture : pictures) drop(picture.bitmap);
        pictures.clear();
        drop(brush); drop(target); drop(wic); drop(write); drop(factory);
        if (old_bitmap) SelectObject(dc, old_bitmap);
        if (bitmap) DeleteObject(bitmap);
        if (dc) DeleteDC(dc);
        old_bitmap = nullptr; bitmap = nullptr; dc = nullptr; side = 0;
    }
    bool fit(int pixels) {
        if (pixels == side) return true;
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = pixels;
        info.bmiHeader.biHeight = -pixels;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        void* bits = nullptr;
        const HBITMAP made = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!made) return false;
        const HGDIOBJ before = SelectObject(dc, made);
        if (!old_bitmap) old_bitmap = before;
        if (bitmap) DeleteObject(bitmap);
        bitmap = made;
        side = pixels;
        return true;
    }
    ID2D1Bitmap* picture(Image id) {
        if (id <= 0) return nullptr;
        File file;
        {
            std::lock_guard<std::mutex> lock(g_lock);
            if (size_t(id) > g_files.size()) return nullptr;
            file = g_files[size_t(id) - 1];
        }
        if (pictures.size() < size_t(id)) pictures.resize(size_t(id));
        auto& slot = pictures[size_t(id) - 1];
        if (slot.tried) return slot.bitmap;
        slot.tried = true;
        IWICBitmapDecoder* decoder = nullptr;
        IWICBitmapFrameDecode* frame = nullptr;
        IWICBitmapScaler* scaler = nullptr;
        IWICFormatConverter* converter = nullptr;
        UINT w = 0, h = 0;
        if (SUCCEEDED(wic->CreateDecoderFromFilename(file.path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)) &&
            SUCCEEDED(decoder->GetFrame(0, &frame)) && SUCCEEDED(frame->GetSize(&w, &h)) && w && h &&
            w <= 8192 && h <= 8192 && SUCCEEDED(wic->CreateFormatConverter(&converter)) &&
            SUCCEEDED(converter->Initialize(frame, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                                            WICBitmapPaletteTypeMedianCut))) {
            IWICBitmapSource* source = converter;
            const double shrink = double(file.max_pixels) / (std::max)(w, h);
            if (shrink < 1 && SUCCEEDED(wic->CreateBitmapScaler(&scaler)) &&
                SUCCEEDED(scaler->Initialize(converter, (std::max)(1u, UINT(w * shrink + .5)), (std::max)(1u, UINT(h * shrink + .5)),
                                             WICBitmapInterpolationModeFant)))
                source = scaler;
            target->CreateBitmapFromWicBitmap(source, nullptr, &slot.bitmap);
        }
        drop(scaler); drop(converter); drop(frame); drop(decoder);
        return slot.bitmap;
    }
    // Reads one picture that has not been shown yet; false when there is none left.
    bool read_ahead() {
        size_t count;
        {
            std::lock_guard<std::mutex> lock(g_lock);
            count = g_files.size();
        }
        for (size_t i = 0; i < count; ++i)
            if (i >= pictures.size() || !pictures[i].tried) { picture(Image(i) + 1); return true; }
        return false;
    }
    void color(uint32_t c, float opacity = 1) {
        brush->SetColor(D2D1::ColorF(float(c >> 24) / 255, float(c >> 16 & 255) / 255, float(c >> 8 & 255) / 255, float(c & 255) / 255 * opacity));
    }
    void words(const Item& item, float scale) {
        TextStyle style = item.style;
        IDWriteTextLayout* layout = nullptr;
        DWRITE_TEXT_METRICS metrics{};
        // Smaller until it fits its lines.
        for (int attempt = 0; attempt < 5; ++attempt) {
            drop(layout);
            IDWriteTextFormat* format = make_format(write, style.font, style.size * scale);
            if (!format) return;
            const float room = style.max_width > 0 ? style.max_width * scale : 100000.f;
            const HRESULT made = write->CreateTextLayout(item.words.c_str(), UINT32(item.words.size()), format, room, 100000.f, &layout);
            format->Release();
            if (FAILED(made) || !layout) return;
            if (style.max_width <= 0) layout->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            layout->GetMetrics(&metrics);
            if (int(metrics.lineCount) <= (std::max)(1, style.max_lines)) break;
            style.size *= .86f;
        }
        DWRITE_LINE_METRICS line[8]{};
        UINT32 lines = 0;
        layout->GetLineMetrics(line, 8, &lines);
        lines = (std::min)(lines, UINT32(8));
        if (!lines) { layout->Release(); return; }
        // Centred on the capital letters, which are close to 0.72 of the size in these fonts.
        float last = 0;
        for (UINT32 i = 0; i + 1 < lines; ++i) last += line[i].height;
        const float middle = (line[0].baseline - style.size * scale * .72f + last + line[lines - 1].baseline) / 2;
        const D2D1_POINT_2F at{item.x * scale - layout->GetMaxWidth() / 2, item.y * scale - middle};
        if (style.flags & Shadow) {
            const float off = (std::max)(1.f, style.size * scale / 16);
            color(0x000000FF, float(style.color & 255) / 255 * .7f);
            target->DrawTextLayout({at.x + off, at.y + off}, layout, brush);
        }
        color(style.color);
        target->DrawTextLayout(at, layout, brush);
        layout->Release();
    }
    bool paint(const std::vector<Item>& items) {
        const RECT area{0, 0, side, side};
        if (FAILED(target->BindDC(dc, &area))) return false;
        const float scale = float(side) / size;
        target->BeginDraw();
        target->Clear(D2D1::ColorF(0, 0, 0, 0));
        for (const auto& item : items) {
            const D2D1_RECT_F at{item.x * scale, item.y * scale, (item.x + item.w) * scale, (item.y + item.h) * scale};
            switch (item.kind) {
            case Box: {
                const D2D1_ROUNDED_RECT shape{at, item.box.radius * scale, item.box.radius * scale};
                color(item.box.fill);
                target->FillRoundedRectangle(shape, brush);
                if (item.box.border_width > 0 && (item.box.border & 255)) {
                    color(item.box.border);
                    target->DrawRoundedRectangle(shape, brush, (std::max)(1.f, item.box.border_width * scale));
                }
                break;
            }
            case Circle:
                color(item.color);
                target->FillEllipse({{item.x * scale, item.y * scale}, item.w * scale, item.w * scale}, brush);
                break;
            case Picture:
                if (ID2D1Bitmap* shown = picture(item.picture))
                    target->DrawBitmap(shown, at, item.opacity, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
                break;
            case Tint:
                if (ID2D1Bitmap* shape = picture(item.picture)) {
                    color(item.color);
                    target->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED); // FillOpacityMask asks for it
                    target->FillOpacityMask(shape, brush, D2D1_OPACITY_MASK_CONTENT_GRAPHICS, &at);
                    target->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                }
                break;
            case Text: words(item, scale); break;
            }
        }
        return SUCCEEDED(target->EndDraw());
    }
};

DWORD WINAPI canvas_thread(void*) {
    // The game may leave its process unaware of display scaling; pixels here are always real ones.
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&canvas_thread), &self);
    WNDCLASSW type{};
    type.lpfnWndProc = DefWindowProcW;
    type.hInstance = self;
    type.lpszClassName = L"ViceTrainerEmotes";
    RegisterClassW(&type);
    const HWND window = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
        type.lpszClassName, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, self, nullptr);
    Painter painter;
    if (window && painter.open()) {
        std::vector<Item> items;
        HWND game = nullptr;
        bool visible = false;
        while (g_run.load()) {
            bool changed;
            {
                std::lock_guard<std::mutex> lock(g_lock);
                changed = g_changed;
                if (changed) items = g_shown;
                g_changed = false;
            }
            for (MSG message; PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&message);
            const HWND front = GetForegroundWindow();
            if (!items.empty() && (!game || !IsWindow(game) || front != game)) game = game_window();
            RECT area{};
            POINT corner{};
            const bool show = !items.empty() && game && front == game && GetClientRect(game, &area) &&
                ClientToScreen(game, &corner) && area.bottom >= 200 && area.right >= 200;
            if (show) {
                const int side = (std::min)(area.right, area.bottom);
                if (changed || !visible || side != painter.side) {
                    if (painter.fit(side) && painter.paint(items)) {
                        POINT to{corner.x + (area.right - side) / 2, corner.y + (area.bottom - side) / 2}, from{};
                        SIZE extent{side, side};
                        BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
                        UpdateLayeredWindow(window, nullptr, &to, &extent, painter.dc, &from, 0, &blend, ULW_ALPHA);
                    }
                }
                if (!visible) SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
            } else if (visible) {
                ShowWindow(window, SW_HIDE);
            }
            visible = show;
            // Pictures are read one by one while nothing is on screen, so the first wheel opens at once.
            const bool reading = !visible && painter.read_ahead();
            WaitForSingleObject(g_wake, visible ? 50 : reading ? 5 : INFINITE);
        }
    }
    painter.close();
    if (window) DestroyWindow(window);
    UnregisterClassW(type.lpszClassName, self);
    if (com) CoUninitialize();
    return 0;
}

} // namespace

bool start() {
    if (g_thread) return true;
    if (!g_measure && FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                                 reinterpret_cast<IUnknown**>(&g_measure))))
        return false;
    if (!g_wake) g_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    g_run = true;
    g_thread = g_wake ? CreateThread(nullptr, 0, &canvas_thread, nullptr, 0, nullptr) : nullptr;
    return g_thread != nullptr;
}

void stop() {
    if (!g_thread) return;
    g_run = false;
    SetEvent(g_wake);
    WaitForSingleObject(g_thread, INFINITE); // at most one frame or one picture
    CloseHandle(g_thread);
    g_thread = nullptr;
    std::lock_guard<std::mutex> lock(g_lock);
    g_shown.clear();
    g_files.clear();
    g_changed = false;
    g_widths.clear();
}

Image load(const std::wstring& path, int max_pixels) {
    if (path.empty()) return 0;
    std::lock_guard<std::mutex> lock(g_lock);
    g_files.push_back({path, max_pixels});
    SetEvent(g_wake);
    return Image(g_files.size());
}

void begin() { g_list.clear(); }

void box(float x, float y, float w, float h, const BoxStyle& style) {
    Item item;
    item.x = x; item.y = y; item.w = w; item.h = h; item.box = style;
    g_list.push_back(std::move(item));
}
void circle(float cx, float cy, float radius, uint32_t color) {
    Item item;
    item.kind = Circle; item.x = cx; item.y = cy; item.w = radius; item.color = color;
    g_list.push_back(std::move(item));
}
void image(Image picture, float x, float y, float w, float h, float opacity) {
    if (!picture || opacity <= 0) return;
    Item item;
    item.kind = Picture; item.x = x; item.y = y; item.w = w; item.h = h; item.opacity = opacity; item.picture = picture;
    g_list.push_back(std::move(item));
}
void tint(Image picture, float x, float y, float w, float h, uint32_t color) {
    if (!picture || !(color & 255)) return;
    Item item;
    item.kind = Tint; item.x = x; item.y = y; item.w = w; item.h = h; item.color = color; item.picture = picture;
    g_list.push_back(std::move(item));
}
void text(float cx, float cy, const std::string& utf8, const TextStyle& style) {
    Item item;
    item.kind = Text; item.x = cx; item.y = cy; item.style = style; item.words = wide(utf8);
    if (!item.words.empty()) g_list.push_back(std::move(item));
}

float width(const std::string& utf8, const TextStyle& style) {
    if (!g_measure) return 0;
    // Measured once at 100 units and scaled: the wheel's opening changes the size every frame.
    const std::wstring words = wide(utf8), key = std::to_wstring(int(style.font)) + words;
    auto known = g_widths.find(key);
    if (known == g_widths.end()) {
        DWRITE_TEXT_METRICS metrics{};
        if (IDWriteTextFormat* format = make_format(g_measure, style.font, 100)) {
            IDWriteTextLayout* layout = nullptr;
            if (SUCCEEDED(g_measure->CreateTextLayout(words.c_str(), UINT32(words.size()), format, 100000.f, 1000.f, &layout)) && layout) {
                layout->GetMetrics(&metrics);
                layout->Release();
            }
            format->Release();
        }
        if (g_widths.size() > 512) g_widths.clear();
        known = g_widths.emplace(key, metrics.width).first;
    }
    return known->second * style.size / 100;
}

void end() {
    {
        std::lock_guard<std::mutex> lock(g_lock);
        if (g_list == g_shown) return;
        g_shown = g_list;
        g_changed = true;
    }
    SetEvent(g_wake);
}

} // namespace canvas
