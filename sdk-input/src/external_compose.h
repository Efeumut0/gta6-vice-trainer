// Per-pixel alpha for the external window's menu surface.
//
// The surface is a 32-bit DIB. While the frame is drawn its low 24 bits hold the colour,
// premultiplied by the coverage kept in a separate plane (0 nothing, 255 opaque); the high byte
// is kept at 0xFF so pixels GDI writes (text and icon lines, which zero the high byte) can be
// told apart. finish() then packs premultiplied BGRA for UpdateLayeredWindow.
//
// A rectangle blends its colour over what is there with its own alpha, so a see-through panel
// stays see-through while the text drawn on it stays solid.
#pragma once

#include <cstddef>
#include <cstdint>

namespace external_compose {

constexpr uint32_t untouched = 0xFF000000u;

// Before a frame: nothing drawn.
inline void clear(uint32_t* pixels, uint8_t* coverage, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        pixels[i] = untouched;
        coverage[i] = 0;
    }
}

// A rectangle's pixel: colour 0xRRGGBBAA blended over the pixel. A fully transparent rectangle
// still takes the pointer (coverage 1), so the gaps of a 100% see-through panel do not let clicks
// through to the game.
inline void blend(uint32_t& pixel, uint8_t& coverage, uint32_t color) {
    const uint32_t alpha = color & 0xFF;
    const uint32_t red = (color >> 24) & 0xFF;
    const uint32_t green = (color >> 16) & 0xFF;
    const uint32_t blue = (color >> 8) & 0xFF;
    const uint32_t keep = 255 - alpha;
    const uint32_t b = (blue * alpha + (pixel & 0xFF) * keep + 127) / 255;
    const uint32_t g = (green * alpha + ((pixel >> 8) & 0xFF) * keep + 127) / 255;
    const uint32_t r = (red * alpha + ((pixel >> 16) & 0xFF) * keep + 127) / 255;
    uint32_t a = alpha + (coverage * keep + 127) / 255;
    if (a == 0) a = 1;
    pixel = untouched | b | (g << 8) | (r << 16);
    coverage = static_cast<uint8_t>(a);
}

// After a GDI call over [first, first + count): a pixel it changed is solid now. GDI blends its
// antialiased edges into the colour that was there, which is already premultiplied, so the
// colour stays as GDI left it.
inline void mark_gdi(uint32_t* pixels, uint8_t* coverage, const uint32_t* before, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        if (pixels[i] != before[i]) {
            coverage[i] = 255;
            pixels[i] |= untouched;
        }
    }
}

// After the frame: premultiplied BGRA.
inline void finish(uint32_t* pixels, const uint8_t* coverage, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        const uint32_t a = coverage[i];
        if (a == 0) {
            pixels[i] = 0;
            continue;
        }
        uint32_t b = pixels[i] & 0xFF, g = (pixels[i] >> 8) & 0xFF, r = (pixels[i] >> 16) & 0xFF;
        if (b > a) b = a;
        if (g > a) g = a;
        if (r > a) r = a;
        pixels[i] = (a << 24) | (r << 16) | (g << 8) | b;
    }
}

} // namespace external_compose
