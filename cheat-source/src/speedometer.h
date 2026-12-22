#pragma once
// The speedometer and trip computer drawn over the game while driving. Drawing only: mod.cpp reads the numbers.
#include <victory_mod_sdk.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace speedometer {
// As PlayerVitals' vehicleTelemetry gives them: metres and seconds, fuel and engine 0 to 1 (-1 unknown).
struct Reading { float speed = 0, peak = 0, average = 0, metres = 0, seconds = 0, fuel = -1, cruise = 0, engine = -1; };
struct Labels { const char* distance; const char* time; const char* average; const char* peak; const char* fuel; const char* engine; };
enum Place { BottomRight, BottomCentre, BottomLeft, TopRight };

inline void draw(const victory_mod_frame* frame, const Reading& r, bool miles, int place, bool trip, const Labels& labels) {
    constexpr uint32_t back = 0x0B1722C8, strip = 0x78D5CCFF, faint = 0xFFFFFF26, tick = 0xFFFFFF80,
        ink = 0xFFFFFFFF, soft = 0xB9CBD0FF, lagoon = 0x78D5CCFF, coral = 0xFFAB88FF, red = 0xFF5A4FFF;
    const float s = std::clamp(static_cast<float>(frame->height) / 1080.f, .6f, 2.5f);
    const float dial = 188 * s, side = trip ? 196 * s : 0.f, w = dial + side, h = 188 * s, margin = 34 * s;
    const float width = static_cast<float>(frame->width), height = static_cast<float>(frame->height);
    const float x = place == BottomLeft ? margin : place == BottomCentre ? (width - w) / 2 : width - w - margin;
    const float y = place == TopRight ? margin : height - h - margin;
    const float per = miles ? 2.2369363f : 3.6f;
    const char* unit = miles ? "mph" : "km/h";
    frame->draw_rect(x, y, w, h, back);
    frame->draw_rect(x, y, w, 2 * s, strip);

    const auto text = [&](float tx, float ty, float size, uint32_t color, const char* value, float align) {
        float tw = 0, th = 0;
        frame->measure_text(size, value, &tw, &th);
        frame->draw_text(tx - tw * align, ty, size, color, value);
    };
    // The dial: 270 degrees, open at the bottom. Its end grows in steps when the car beats it.
    const float step = miles ? 20.f : 40.f;
    float end = miles ? 160.f : 240.f;
    while (r.peak * per > end) end += step;
    const float cx = x + dial / 2, cy = y + 97 * s, radius = 74 * s;
    const auto arc = [&](float from, float to, float at, uint32_t color, float thickness) {
        if (to - from < .004f) return;
        std::vector<float> points;
        const int parts = (std::max)(2, static_cast<int>(std::ceil((to - from) * 48)));
        for (int i = 0; i <= parts; ++i) {
            const float a = (135.f + 270.f * (from + (to - from) * static_cast<float>(i) / static_cast<float>(parts))) * .01745329f;
            points.insert(points.end(), {cx + std::cos(a) * at, cy + std::sin(a) * at});
        }
        frame->draw_polyline(points.data(), static_cast<uint32_t>(points.size() / 2), color, thickness, 0);
    };
    const bool lines = frame->struct_size >= offsetof(victory_mod_frame, draw_polyline) + sizeof(frame->draw_polyline) && frame->draw_polyline;
    const float shown = r.speed * per, part = std::clamp(shown / end, 0.f, 1.f);
    if (lines) {
        arc(0, 1, radius, faint, 9 * s);
        arc(0, part, radius, part > .85f ? coral : lagoon, 9 * s);
        const int marks = static_cast<int>(end / step + .5f);
        for (int i = 0; i <= marks; ++i) {
            const float a = (135.f + 270.f * static_cast<float>(i) / static_cast<float>(marks)) * .01745329f;
            const float line[4] = {cx + std::cos(a) * (radius - 9 * s), cy + std::sin(a) * (radius - 9 * s),
                                   cx + std::cos(a) * (radius - 15 * s), cy + std::sin(a) * (radius - 15 * s)};
            frame->draw_polyline(line, 2, tick, 2 * s, 0);
        }
        const float top = std::clamp(r.peak * per / end, 0.f, 1.f);
        if (top > part + .01f) arc((std::max)(0.f, top - .008f), top, radius, coral, 9 * s);
    } else {
        frame->draw_rect(x + 14 * s, y + h - 40 * s, dial - 28 * s, 7 * s, faint);
        frame->draw_rect(x + 14 * s, y + h - 40 * s, (dial - 28 * s) * part, 7 * s, lagoon);
    }
    char value[48];
    std::snprintf(value, sizeof(value), "%d", static_cast<int>(shown + .5f));
    text(cx, cy - 34 * s, 50 * s, ink, value, .5f);
    text(cx, cy + 20 * s, 17 * s, soft, unit, .5f);
    if (r.cruise > 0) {
        std::snprintf(value, sizeof(value), "%d", static_cast<int>(r.cruise * per + .5f));
        float tw = 0, th = 0;
        frame->measure_text(17 * s, value, &tw, &th);
        frame->draw_rect(cx - tw / 2 - 9 * s, cy + 48 * s, tw + 18 * s, 23 * s, coral);
        text(cx, cy + 49 * s, 17 * s, 0x0B1722FF, value, .5f);
    }
    if (!trip) return;

    const float left = x + dial + 2 * s, right = x + w - 16 * s;
    frame->draw_rect(left - 6 * s, y + 18 * s, 1, h - 36 * s, faint);
    float ty = y + 16 * s;
    const auto row = [&](const char* label, const char* what) {
        text(left + 6 * s, ty, 16 * s, soft, label, 0);
        text(right, ty, 16 * s, ink, what, 1);
        ty += 24 * s;
    };
    std::snprintf(value, sizeof(value), "%.1f %s", r.metres / (miles ? 1609.344f : 1000.f), miles ? "mi" : "km");
    row(labels.distance, value);
    const int seconds = static_cast<int>(r.seconds);
    if (seconds >= 3600) std::snprintf(value, sizeof(value), "%d:%02d:%02d", seconds / 3600, seconds / 60 % 60, seconds % 60);
    else std::snprintf(value, sizeof(value), "%d:%02d", seconds / 60, seconds % 60);
    row(labels.time, value);
    std::snprintf(value, sizeof(value), "%d %s", static_cast<int>(r.average * per + .5f), unit);
    row(labels.average, value);
    std::snprintf(value, sizeof(value), "%d %s", static_cast<int>(r.peak * per + .5f), unit);
    row(labels.peak, value);
    ty += 4 * s;
    const auto bar = [&](const char* label, float fraction) {
        if (fraction < 0) { row(label, "-"); return; }
        std::snprintf(value, sizeof(value), "%d%%", static_cast<int>(fraction * 100 + .5f));
        text(left + 6 * s, ty, 14 * s, soft, label, 0);
        text(right, ty, 14 * s, ink, value, 1);
        const float bw = right - left - 6 * s;
        frame->draw_rect(left + 6 * s, ty + 20 * s, bw, 5 * s, faint);
        frame->draw_rect(left + 6 * s, ty + 20 * s, bw * std::clamp(fraction, 0.f, 1.f), 5 * s, fraction < .2f ? red : lagoon);
        ty += 31 * s;
    };
    bar(labels.fuel, r.fuel);
    bar(labels.engine, r.engine);
}
}
