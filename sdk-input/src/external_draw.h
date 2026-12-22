// The external window's drawing: a frame is a list of commands, rendered into a 32-bit surface with
// per-pixel alpha (external_compose.h). Used from the window's own thread only.
#pragma once

#include "external_compose.h"

#include <victory_mod_sdk.h>

#include <Windows.h>

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace external_draw {

struct ExternalCommand {
    bool text = false;
    bool line = false; // points hold x, y pairs; width is the thickness, height 1 when closed
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
    float size = 0.0f;
    uint32_t color = 0;
    std::wstring string;
    std::vector<POINT> points;
};

inline std::vector<ExternalCommand> external_commands;
inline HDC external_dc = nullptr;
inline std::vector<std::pair<int, HFONT>> external_fonts;

inline HFONT external_font(float size) {
    const int height = std::max(8, static_cast<int>(std::lround(size)));
    for (const auto& [known, font] : external_fonts) {
        if (known == height) {
            return font;
        }
    }
    HFONT font = CreateFontW(-height, 0, 0, 0, height >= 26 ? FW_SEMIBOLD : FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, height >= 26 ? L"Bahnschrift" : L"Segoe UI");
    external_fonts.emplace_back(height, font);
    return font;
}

inline std::wstring external_widen(const char* utf8) {
    const int length = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, nullptr, 0);
    if (length <= 1) {
        return {};
    }
    std::wstring wide(static_cast<size_t>(length - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, wide.data(), length);
    return wide;
}

inline void VICTORY_MOD_CALL external_draw_text(float x, float y, float size, uint32_t color, const char* text) {
    if (!text || !*text) {
        return;
    }
    ExternalCommand command;
    command.text = true;
    command.x = x;
    command.y = y;
    command.size = size;
    command.color = color;
    command.string = external_widen(text);
    external_commands.push_back(std::move(command));
}

inline void VICTORY_MOD_CALL external_draw_rect(float x, float y, float width, float height, uint32_t color) {
    if (width <= 0.0f || height <= 0.0f) {
        return;
    }
    ExternalCommand command;
    command.x = x;
    command.y = y;
    command.width = width;
    command.height = height;
    command.color = color;
    external_commands.push_back(std::move(command));
}

inline void VICTORY_MOD_CALL external_draw_polyline(const float* xy, uint32_t count, uint32_t color, float thickness, int closed) {
    if (!xy || count < 2 || count > 4096 || !(thickness > 0.0f)) {
        return;
    }
    ExternalCommand command;
    command.line = true;
    command.width = thickness;
    command.height = closed ? 1.0f : 0.0f;
    command.color = color;
    command.points.reserve(count + 1);
    for (uint32_t i = 0; i < count; ++i) {
        if (!std::isfinite(xy[i * 2]) || !std::isfinite(xy[i * 2 + 1])) return;
        command.points.push_back({static_cast<LONG>(std::lround(xy[i * 2])), static_cast<LONG>(std::lround(xy[i * 2 + 1]))});
    }
    if (closed) command.points.push_back(command.points.front());
    external_commands.push_back(std::move(command));
}

inline SIZE external_text_size(float size, const std::wstring& text) {
    SIZE extent{};
    if (external_dc && !text.empty()) {
        SelectObject(external_dc, external_font(size));
        GetTextExtentPoint32W(external_dc, text.c_str(), static_cast<int>(text.size()), &extent);
    }
    return extent;
}

inline void VICTORY_MOD_CALL external_measure_text(float size, const char* text, float* width, float* height) {
    SIZE extent{};
    if (text) {
        extent = external_text_size(size, external_widen(text));
    }
    if (width) {
        *width = static_cast<float>(extent.cx);
    }
    if (height) {
        *height = static_cast<float>(extent.cy);
    }
}

struct ExternalSurface {
    HBITMAP bitmap = nullptr;
    uint32_t* pixels = nullptr;
    std::vector<uint8_t> coverage; // external_compose: how solid each pixel is
    int width = 0;
    int height = 0;
};

inline bool external_surface_fit(ExternalSurface* surface, int width, int height) {
    if (surface->bitmap && surface->width == width && surface->height == height) {
        return true;
    }
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height; // top-down
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(external_dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bitmap || !bits) {
        return false;
    }
    SelectObject(external_dc, bitmap);
    if (surface->bitmap) {
        DeleteObject(surface->bitmap);
    }
    surface->bitmap = bitmap;
    surface->pixels = static_cast<uint32_t*>(bits);
    surface->coverage.assign(static_cast<size_t>(width) * static_cast<size_t>(height), 0);
    surface->width = width;
    surface->height = height;
    return true;
}

// What the commands cover, clipped to the surface. Empty when they draw nothing in it.
inline RECT external_bounds(const ExternalSurface& surface) {
    RECT bounds{surface.width, surface.height, 0, 0};
    for (const auto& command : external_commands) {
        RECT box{};
        box.left = static_cast<LONG>(std::floor(command.x));
        box.top = static_cast<LONG>(std::floor(command.y));
        if (command.line) {
            const LONG pad = static_cast<LONG>(std::ceil(command.width)) + 1;
            box = {LONG_MAX, LONG_MAX, LONG_MIN, LONG_MIN};
            for (const POINT& point : command.points) {
                box.left = std::min(box.left, point.x - pad);
                box.top = std::min(box.top, point.y - pad);
                box.right = std::max(box.right, point.x + pad);
                box.bottom = std::max(box.bottom, point.y + pad);
            }
        } else if (command.text) {
            const SIZE extent = external_text_size(command.size, command.string);
            box.right = box.left + extent.cx + 2;
            box.bottom = box.top + extent.cy + 2;
        } else {
            box.right = static_cast<LONG>(std::ceil(command.x + command.width));
            box.bottom = static_cast<LONG>(std::ceil(command.y + command.height));
        }
        bounds.left = std::min(bounds.left, box.left);
        bounds.top = std::min(bounds.top, box.top);
        bounds.right = std::max(bounds.right, box.right);
        bounds.bottom = std::max(bounds.bottom, box.bottom);
    }
    bounds.left = std::clamp<LONG>(bounds.left, 0, surface.width);
    bounds.top = std::clamp<LONG>(bounds.top, 0, surface.height);
    bounds.right = std::clamp<LONG>(bounds.right, 0, surface.width);
    bounds.bottom = std::clamp<LONG>(bounds.bottom, 0, surface.height);
    return bounds;
}

// Everything a command may touch, with room for the outline of its text and the ends of its lines.
inline RECT external_reach(const ExternalCommand& command) {
    if (command.line) {
        const LONG pad = static_cast<LONG>(std::ceil(command.width)) + 2;
        RECT box{LONG_MAX, LONG_MAX, LONG_MIN, LONG_MIN};
        for (const POINT& point : command.points) {
            box.left = std::min(box.left, point.x - pad);
            box.top = std::min(box.top, point.y - pad);
            box.right = std::max(box.right, point.x + pad);
            box.bottom = std::max(box.bottom, point.y + pad);
        }
        return box;
    }
    const LONG x = static_cast<LONG>(std::floor(command.x)), y = static_cast<LONG>(std::floor(command.y));
    if (command.text) {
        const SIZE extent = external_text_size(command.size, command.string);
        return {x - 3, y - 3, x + extent.cx + 6, y + extent.cy + 6};
    }
    return {x, y, static_cast<LONG>(std::ceil(command.x + command.width)), static_cast<LONG>(std::ceil(command.y + command.height))};
}

inline bool external_same(const ExternalCommand& a, const ExternalCommand& b) {
    return a.text == b.text && a.line == b.line && a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height &&
        a.size == b.size && a.color == b.color && a.string == b.string &&
        std::ranges::equal(a.points, b.points, [](const POINT& p, const POINT& q) { return p.x == q.x && p.y == q.y; });
}

// The part of bounds that has to be drawn again after `before`; empty when nothing changed. The
// commands that are the same at both ends of the two lists keep their order, so pixels none of the
// others reach stay as they are. The winter theme moves all the time, in the header only.
inline RECT external_changed(const std::vector<ExternalCommand>& before, const RECT& bounds) {
    const auto& now = external_commands;
    const size_t shorter = std::min(before.size(), now.size());
    size_t head = 0, tail = 0;
    while (head < shorter && external_same(before[head], now[head])) ++head;
    while (tail < shorter - head && external_same(before[before.size() - 1 - tail], now[now.size() - 1 - tail])) ++tail;
    RECT area{bounds.right, bounds.bottom, bounds.left, bounds.top};
    const auto add = [&](const std::vector<ExternalCommand>& list) {
        for (size_t i = head; i + tail < list.size(); ++i) {
            const RECT box = external_reach(list[i]);
            area.left = std::min(area.left, box.left);
            area.top = std::min(area.top, box.top);
            area.right = std::max(area.right, box.right);
            area.bottom = std::max(area.bottom, box.bottom);
        }
    };
    add(before);
    add(now);
    area.left = std::max(area.left, bounds.left);
    area.top = std::max(area.top, bounds.top);
    area.right = std::min(area.right, bounds.right);
    area.bottom = std::min(area.bottom, bounds.bottom);
    if (area.right <= area.left || area.bottom <= area.top) return {};
    return area;
}

// Draws the frame's commands into bounds as premultiplied BGRA (external_compose.h). Rectangles
// keep their alpha, so the panel can be see-through while its text and icons stay solid. bounds may be
// a part of what is on the surface: nothing outside it is touched.
inline void external_render(ExternalSurface& surface, const RECT& bounds) {
    GdiFlush();
    const size_t stride = static_cast<size_t>(surface.width);
    const LONG span = bounds.right - bounds.left;
    for (LONG y = bounds.top; y < bounds.bottom; ++y) {
        const size_t at = static_cast<size_t>(y) * stride + static_cast<size_t>(bounds.left);
        external_compose::clear(surface.pixels + at, surface.coverage.data() + at, static_cast<size_t>(span));
    }
    SetBkMode(external_dc, TRANSPARENT);
    const HRGN clip = CreateRectRgnIndirect(&bounds);
    SelectClipRgn(external_dc, clip);
    DeleteObject(clip);
    std::vector<uint32_t> before;
    // Runs one GDI call and marks the pixels it changed inside box as solid.
    const auto gdi = [&](RECT box, const auto& draw) {
        box.left = std::clamp(box.left, bounds.left, bounds.right);
        box.right = std::clamp(box.right, bounds.left, bounds.right);
        box.top = std::clamp(box.top, bounds.top, bounds.bottom);
        box.bottom = std::clamp(box.bottom, bounds.top, bounds.bottom);
        if (box.right <= box.left || box.bottom <= box.top) {
            return;
        }
        const size_t width = static_cast<size_t>(box.right - box.left);
        before.resize(width * static_cast<size_t>(box.bottom - box.top));
        for (LONG y = box.top; y < box.bottom; ++y) {
            const uint32_t* row = surface.pixels + static_cast<size_t>(y) * stride + static_cast<size_t>(box.left);
            std::copy(row, row + width, before.data() + static_cast<size_t>(y - box.top) * width);
        }
        draw();
        GdiFlush();
        for (LONG y = box.top; y < box.bottom; ++y) {
            const size_t at = static_cast<size_t>(y) * stride + static_cast<size_t>(box.left);
            external_compose::mark_gdi(surface.pixels + at, surface.coverage.data() + at,
                before.data() + static_cast<size_t>(y - box.top) * width, width);
        }
    };
    for (const auto& command : external_commands) {
        const uint32_t red = (command.color >> 24) & 0xff;
        const uint32_t green = (command.color >> 16) & 0xff;
        const uint32_t blue = (command.color >> 8) & 0xff;
        const uint32_t alpha = command.color & 0xff;
        if (command.line) {
            if (alpha < 24 || command.points.empty()) {
                continue;
            }
            LOGBRUSH brush{BS_SOLID, RGB(red, green, blue), 0};
            HPEN pen = ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_ROUND | PS_JOIN_ROUND,
                static_cast<DWORD>(std::max(1L, std::lround(command.width))), &brush, 0, nullptr);
            if (!pen) {
                continue;
            }
            const LONG pad = static_cast<LONG>(std::ceil(command.width)) + 2;
            RECT box{LONG_MAX, LONG_MAX, LONG_MIN, LONG_MIN};
            for (const POINT& point : command.points) {
                box.left = std::min(box.left, point.x - pad);
                box.top = std::min(box.top, point.y - pad);
                box.right = std::max(box.right, point.x + pad);
                box.bottom = std::max(box.bottom, point.y + pad);
            }
            HGDIOBJ old = SelectObject(external_dc, pen);
            gdi(box, [&] {
                Polyline(external_dc, command.points.data(), static_cast<int>(command.points.size()));
            });
            SelectObject(external_dc, old);
            DeleteObject(pen);
            continue;
        }
        if (command.text) {
            if (alpha < 24) {
                continue;
            }
            SelectObject(external_dc, external_font(command.size));
            const int x = static_cast<int>(std::lround(command.x));
            const int y = static_cast<int>(std::lround(command.y));
            const int length = static_cast<int>(command.string.size());
            SIZE extent{};
            GetTextExtentPoint32W(external_dc, command.string.c_str(), length, &extent);
            // A dark outline under the letters: over a see-through panel the antialiased edges
            // of thin text would otherwise wash out against a bright scene. Over the solid panel
            // it is the panel's own colour and does not show.
            gdi(RECT{x - 3, y - 3, x + extent.cx + 5, y + extent.cy + 5}, [&] {
                SetTextColor(external_dc, RGB(0x06, 0x0C, 0x10));
                for (int dx = -1; dx <= 1; ++dx)
                    for (int dy = -1; dy <= 1; ++dy)
                        if (dx || dy) TextOutW(external_dc, x + dx, y + dy, command.string.c_str(), length);
                SetTextColor(external_dc, RGB(red, green, blue));
                TextOutW(external_dc, x, y, command.string.c_str(), length);
            });
            continue;
        }
        GdiFlush();
        const LONG left = std::clamp<LONG>(static_cast<LONG>(std::floor(command.x)), bounds.left, bounds.right);
        const LONG top = std::clamp<LONG>(static_cast<LONG>(std::floor(command.y)), bounds.top, bounds.bottom);
        const LONG right = std::clamp<LONG>(static_cast<LONG>(std::ceil(command.x + command.width)), bounds.left, bounds.right);
        const LONG bottom = std::clamp<LONG>(static_cast<LONG>(std::ceil(command.y + command.height)), bounds.top, bounds.bottom);
        for (LONG y = top; y < bottom; ++y) {
            const size_t at = static_cast<size_t>(y) * stride;
            for (LONG x = left; x < right; ++x) {
                external_compose::blend(surface.pixels[at + static_cast<size_t>(x)], surface.coverage[at + static_cast<size_t>(x)],
                    command.color);
            }
        }
    }
    for (LONG y = bounds.top; y < bounds.bottom; ++y) {
        const size_t at = static_cast<size_t>(y) * stride + static_cast<size_t>(bounds.left);
        external_compose::finish(surface.pixels + at, surface.coverage.data() + at, static_cast<size_t>(span));
    }
    GdiFlush();
    SelectClipRgn(external_dc, nullptr);
}

} // namespace external_draw
