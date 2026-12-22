// Draws the emote wheel over the game: a click-through window in the middle of the game's own window, painted with
// Direct2D on its own thread. Units: the window's height is 1080, and the canvas is a 1080 x 1080 square.
#pragma once

#include <cstdint>
#include <string>

namespace canvas {

constexpr float size = 1080.0f;

using Image = int; // 0: none
enum Font { Plain, Condensed, Impact };
enum TextFlag { Shadow = 1 };

struct TextStyle {
    float size = 20;
    uint32_t color = 0xFFFFFFFF; // 0xRRGGBBAA
    Font font = Plain;
    int flags = 0;
    float max_width = 0; // breaks the line past this (0: never); text that needs more than max_lines gets smaller
    int max_lines = 1;
};
struct BoxStyle {
    uint32_t fill = 0;
    float radius = 0;
    uint32_t border = 0;
    float border_width = 0;
};

bool start(); // the window and its thread; both stay idle while nothing is drawn
void stop();

// The file is read on the canvas thread. max_pixels: larger pictures are scaled down to this.
Image load(const std::wstring& path, int max_pixels);

void begin();
void box(float x, float y, float w, float h, const BoxStyle& style);
void circle(float cx, float cy, float radius, uint32_t color);
void image(Image picture, float x, float y, float w, float h, float opacity);
void tint(Image picture, float x, float y, float w, float h, uint32_t color); // the picture's shape in one colour
void text(float cx, float cy, const std::string& utf8, const TextStyle& style); // centred both ways
float width(const std::string& utf8, const TextStyle& style);                   // of one line
void end(); // shows the frame; an empty one hides the window

} // namespace canvas
