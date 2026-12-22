// After VI Emotes' wheel (kerosene_addon/src/wheel_hud.cpp), MIT: see licenses/VIEmotes.txt. Kept: its look, the
// controls it holds back and the pad's control hashes. Changed here: drawn on canvas.h, words from the trainer,
// keys read only while the game is in front, pages on LT/RT (RB + D-pad left opens the trainer's menu), and none of
// its SDL reads, input hooks or classic wheel.
#include "wheel_hud.hpp"
#include "canvas.h"
#include "emote_runtime.hpp"
#include "platform.h"
#include "vi_natives.hpp"
#include "../src/core.h"

#include <windows.h>
#include <xinput.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace vi_wheel {
namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr int kSlots = 8;
constexpr float kSlotAngle = 2.0f * kPi / kSlots;
constexpr int kWheelKey = 'B';
constexpr double kPadHold = 0.16; // seconds on D-pad left

// Held back while the wheel is open and until its keys are let go. Never movement.
constexpr uint32_t kHeldBack[] = {
    0xAC4BD4F1u, // weapon wheel
    0x9469BE68u, // draw / holster weapon
    0xD0842EDFu, // next weapon
    0xF78D7337u, // previous weapon
    0x889A626Fu, // vehicle weapon
    0xDE794E3Eu, // cover
    0xCEE12B50u, // special ability
    0xE30CD707u, // reload
    0xB2F377E8u, // melee
    0xCEFD9220u, // enter vehicle
    0x07CE1E61u, // attack
    0xF84FA74Fu, // aim
    0xF8982F00u, // lock-on
    0xD9D0E1C0u, // jump
    0x8FFC75D6u, // sprint
    0x06052D11u, // dive
    0x972F8D1Eu, // character wheel
    0x4CF871D0u, // phone
    0x0F39B3D4u, // radar mode
    0xE8342FF2u, // multiplayer info
    0x580C4473u, // HUD special
    0x7DCA9C75u, // talk
    0xB73BCA77u, // context
    0xF19BE385u, // context secondary
    0xF6BB7378u, // interact
    0x424BD2D2u, // interact alt
    0x22E0F7E7u, // radio
    0x9785CE13u, // radio alt
    0x9959A6F0u, // look behind
};
constexpr uint32_t kCamera[] = {0xA987235Fu, 0xD2047988u}; // look left/right and up/down, only while it is open

// The pad through the game itself, for pads Windows does not show as an Xbox pad.
constexpr uint32_t kBtnDLeft[] = {0xAD7FCC5Bu, 0x1AF81D9Eu, 0xA65EBAB4u};
constexpr uint32_t kBtnA[]     = {0x43DBF61Fu, 0x37933367u, 0xC7B5340Au};
constexpr uint32_t kBtnB[]     = {0x308588E6u, 0x22A3B800u, 0x156F7119u};
constexpr uint32_t kBtnX[]     = {0xFBD7B3E6u, 0xA4DB0458u, 0x6DB8C62Fu};
constexpr uint32_t kBtnY[]     = {0xD596CFB0u, 0x771D6E13u, 0x7C0162C0u};
constexpr uint32_t kBtnLB[]    = {0xCBD5B26Eu, 0xE624C062u, 0xE885EF16u};
constexpr uint32_t kBtnRB[]    = {0x110AD1D2u, 0x91E9231Cu, 0x17BEC168u};
constexpr uint32_t kTrigLT[]   = {0xF84FA74Fu, 0x26E9DC00u, 0x2B314A1Eu, 0x51104035u};
constexpr uint32_t kTrigRT[]   = {0x07CE1E61u, 0x8CC9CD42u, 0x26E9CD17u, 0x6FED71BCu};
constexpr uint32_t kAxisRX[]   = {0xA6B769E9u, 0x3D23549Au, 0xA987235Fu};
constexpr uint32_t kAxisRY[]   = {0x27A5EBC0u, 0xEB4130DFu, 0xD2047988u};

template <size_t N> bool any_pressed(const uint32_t (&controls)[N])
{
    for (const uint32_t c : controls)
        if (vi_nat::is_control_pressed(c)) return true;
    return false;
}
template <size_t N> bool any_pulled(const uint32_t (&controls)[N])
{
    for (const uint32_t c : controls)
        if (vi_nat::is_control_pressed(c) || vi_nat::get_control_unbound_normal(c) > 0.45f) return true;
    return false;
}
template <size_t N> float axis(const uint32_t (&controls)[N])
{
    float best = 0.0f;
    for (const uint32_t c : controls) {
        float v = vi_nat::get_control_normal(c);
        if (!(std::fabs(v) >= 0.01f)) v = vi_nat::get_control_unbound_normal(c);
        if (std::fabs(v) > std::fabs(best)) best = v;
    }
    return best;
}

struct Pad {
    bool dleft = false, shoulder = false;
    bool a = false, b = false, x = false, y = false, lt = false, rt = false;
    float rx = 0.0f, ry = 0.0f;
};

// A launcher turns keys into pad input for the game, so what the game reports is the pad's only while no key is down.
bool keyboard_in_use()
{
    for (int vk = 1; vk < 0xFF; ++vk)
        if (!(vk >= 0xC3 && vk <= 0xDA) && platform::key(vk)) return true; // those are pad codes
    return false;
}

Pad read_pad(bool all)
{
    Pad pad;
    float sticks[4];
    if (padSticksRaw(sticks)) {
        const WORD w = padButtonsRaw();
        const uint8_t triggers = padTriggersRaw();
        pad.dleft = (w & XINPUT_GAMEPAD_DPAD_LEFT) != 0;
        pad.shoulder = (w & (XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_RIGHT_SHOULDER)) != 0;
        pad.a = (w & XINPUT_GAMEPAD_A) != 0;
        pad.b = (w & XINPUT_GAMEPAD_B) != 0;
        pad.x = (w & XINPUT_GAMEPAD_X) != 0;
        pad.y = (w & XINPUT_GAMEPAD_Y) != 0;
        pad.lt = (triggers & 1) != 0;
        pad.rt = (triggers & 2) != 0;
        pad.rx = sticks[2];
        pad.ry = sticks[3];
        return pad;
    }
    pad.dleft = any_pressed(kBtnDLeft);
    if ((!pad.dleft && !all) || keyboard_in_use()) return {};
    pad.shoulder = any_pressed(kBtnLB) || any_pressed(kBtnRB);
    if (!all) return pad;
    pad.a = any_pressed(kBtnA);
    pad.b = any_pressed(kBtnB);
    pad.x = any_pressed(kBtnX);
    pad.y = any_pressed(kBtnY);
    pad.lt = any_pulled(kTrigLT);
    pad.rt = any_pulled(kTrigRT);
    pad.rx = axis(kAxisRX);
    pad.ry = -axis(kAxisRY);
    return pad;
}

// ---- state ----
canvas::Image g_vignette = 0, g_base = 0, g_glow = 0, g_wedge[kSlots]{}, g_arc[kSlots]{};
std::vector<canvas::Image> g_icons; // by catalog index

bool g_open = false;
bool g_by_key = false, g_by_pad = false; // what is held to keep it open
bool g_settle = false;                   // closed, but its keys are not let go yet
bool g_combo = false;                    // D-pad left came with a shoulder button: another menu's shortcut
double g_pad_time = 0.0, g_settle_time = 0.0, g_mouse_time = 0.0;
Pad g_pad_before{};
bool g_key_before[256]{};
int g_page = 0;
int g_slot = -1, g_slot_before = -1;
int g_page_dir = 1;
float g_open_t = 0.0f, g_seg_t = 1.0f, g_page_t = 1.0f, g_slot_a[kSlots]{};

constexpr int kKeys[] = {kWheelKey, '0', '1', '2', '3', '4', '5', '6', '7', '8', 'Y', 'R',
                         VK_OEM_COMMA, VK_OEM_PERIOD, VK_PRIOR, VK_NEXT, VK_LBUTTON, VK_RBUTTON};
bool pressed(int vk) { return platform::key(vk) && !g_key_before[vk]; }
void remember_keys()
{
    for (const int vk : kKeys) g_key_before[vk] = platform::key(vk);
}

int emotes_on_page()
{
    const auto& pages = vi_rt::wheel_pages();
    return g_page < static_cast<int>(pages.size()) ? static_cast<int>(pages[static_cast<size_t>(g_page)].emote_indices.size()) : 0;
}

void open_wheel(const Pad& pad)
{
    if (g_open || vi_rt::is_wheel_blocked()) return;
    g_open = true;
    g_settle = false;
    g_slot = g_slot_before = -1;
    g_seg_t = 0.0f;
    g_page_t = 1.0f;
    std::fill(std::begin(g_slot_a), std::end(g_slot_a), 0.0f);
    g_pad_before = pad; // a button already down does nothing
    g_mouse_time = 0.0;
    platform::mouse_reset();
    vi_rt::play_ui_sfx("open");
}

void close_wheel(bool pick)
{
    if (!g_open) return;
    g_open = g_by_key = g_by_pad = false;
    g_settle = true;
    g_settle_time = 0.25;
    if (pick && g_slot >= 0 && g_slot < emotes_on_page()) {
        vi_rt::play_ui_sfx("select");
        vi_rt::play_emote(vi_rt::wheel_pages()[static_cast<size_t>(g_page)].emote_indices[static_cast<size_t>(g_slot)]);
        return;
    }
    vi_rt::play_ui_sfx("close");
}

void turn_page(int by)
{
    const int count = static_cast<int>(vi_rt::wheel_pages().size());
    if (count <= 1 || !by) return;
    g_page = ((g_page + by) % count + count) % count;
    g_page_t = g_seg_t = 0.0f;
    g_page_dir = by > 0 ? 1 : -1;
    if (g_slot >= emotes_on_page()) g_slot = -1;
    vi_rt::play_ui_sfx("tick");
}

void point_at(float right, float up)
{
    float angle = std::atan2(right, up); // 0 at the top, clockwise
    if (angle < 0.0f) angle += 2.0f * kPi;
    const int slot = static_cast<int>((angle + kSlotAngle / 2) / kSlotAngle) % kSlots;
    if (slot == g_slot || slot >= emotes_on_page()) return;
    g_slot = slot;
    vi_rt::play_ui_sfx("tick");
}

// ---- drawing ----
uint32_t rgba(float r, float g, float b, float a)
{
    const auto c = [](float v) { return static_cast<uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
    return c(r) << 24 | c(g) << 16 | c(b) << 8 | c(a);
}
float ease_out(float t)
{
    const float u = 1.0f - std::clamp(t, 0.0f, 1.0f);
    return 1.0f - u * u * u;
}
float ease_out_back(float t)
{
    constexpr float c = 1.45f;
    const float u = std::clamp(t, 0.0f, 1.0f) - 1.0f;
    return 1.0f + (c + 1.0f) * u * u * u + c * u * u;
}
std::string words(emote_text::Id id) { return platform::text(id); }
std::string words(emote_text::Id id, size_t people)
{
    std::string text = platform::text(id);
    if (const size_t at = text.find("%d"); at != std::string::npos) text.replace(at, 2, std::to_string(people));
    return text;
}
std::string upper(std::string s) // emote names are plain English
{
    for (char& c : s)
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
    return s;
}

struct Look { uint32_t back, front, border = 0; };
void pill(float cx, float cy, const std::string& text, float size, const Look& look, float pad_x, float pad_y, float radius)
{
    canvas::TextStyle style;
    style.size = size;
    style.color = look.front;
    style.font = canvas::Condensed;
    const float w = canvas::width(text, style) + pad_x * 2.0f, h = size * 1.2f + pad_y * 2.0f;
    canvas::box(cx - w / 2, cy - h / 2, w, h, {look.back, radius, look.border, look.border ? 1.2f : 0.0f});
    canvas::text(cx, cy, text, style);
}

void draw_wheel()
{
    const auto& pages = vi_rt::wheel_pages();
    const auto& cat = vi_rt::catalog();
    const float all = std::clamp(g_open ? ease_out(g_open_t) : g_open_t, 0.0f, 1.0f);
    const float page_e = ease_out(g_page_t);
    const float slide = (1.0f - page_e) * 30.0f * static_cast<float>(g_page_dir);
    const float page_a = all * (0.15f + 0.85f * page_e);
    constexpr float full = canvas::size * 0.68f;
    const float size = full * (0.86f + 0.14f * (g_open ? ease_out_back(g_open_t) : 0.94f + 0.06f * g_open_t));
    const float sc = size / 1024.0f;
    constexpr float cx = canvas::size / 2, cy = canvas::size / 2;
    const float x0 = cx - size / 2, y0 = cy - size / 2;

    canvas::image(g_vignette, cx - size * 0.72f, cy - size * 0.72f, size * 1.44f, size * 1.44f, 0.88f * all);
    if (g_base) canvas::image(g_base, x0, y0, size, size, all);
    else canvas::circle(cx, cy, size * 0.45f, rgba(0.05f, 0.06f, 0.09f, 0.82f * all));
    if (g_slot >= 0) {
        const float seg = 0.20f + 0.80f * ease_out(g_seg_t);
        canvas::image(g_wedge[g_slot], x0, y0, size, size, all * (0.45f + 0.55f * seg));
        canvas::image(g_arc[g_slot], x0, y0, size, size, all * seg);
    }

    const uint32_t dark = rgba(0.05f, 0.06f, 0.10f, page_a);
    for (int i = 0; i < emotes_on_page(); ++i) {
        const int index = pages[static_cast<size_t>(g_page)].emote_indices[static_cast<size_t>(i)];
        const auto& e = cat[static_cast<size_t>(index)];
        const float angle = static_cast<float>(i) * kSlotAngle, ea = g_slot_a[i];
        const float ix = cx + std::sin(angle) * size * 0.354f + slide, iy = cy - std::cos(angle) * size * 0.354f;
        const float icon = 156.0f * sc * (0.94f + 0.15f * ea), ia = page_a * (0.68f + 0.32f * ea);
        if (ea > 0.02f) {
            float r = 1.0f, g = 1.0f, b = 1.0f;
            if (!e.group.empty()) { r = 0.25f; g = 0.78f; }
            else if (e.is_experimental) { g = 0.52f; b = 0.15f; }
            else if (e.walk) { r = 0.28f; g = 0.95f; b = 0.62f; }
            else if (e.is_new) { g = 0.86f; b = 0.20f; }
            const float gs = icon * 1.42f;
            canvas::tint(g_glow, ix - gs / 2, iy - gs / 2, gs, gs, rgba(r, g, b, 0.45f * ea * page_a));
        }
        if (const canvas::Image picture = g_icons[static_cast<size_t>(index)]) {
            canvas::image(picture, ix - icon / 2, iy - icon / 2, icon, icon, ia);
        } else {
            canvas::TextStyle style{22.0f * sc, rgba(1, 1, 1, ia), canvas::Condensed, canvas::Shadow, 148.0f * sc, 2};
            canvas::text(ix, iy, upper(e.label), style);
        }
        if (e.is_experimental)
            pill(ix, iy - icon / 2, words(emote_text::TryBadge), 18.0f * sc, {rgba(1.0f, 0.46f, 0.12f, page_a * 0.96f), dark}, 7.0f * sc, 1.5f * sc, 5.0f * sc);
        else if (e.is_new)
            pill(ix, iy - icon / 2, words(emote_text::NewBadge), 18.0f * sc, {rgba(1.0f, 0.84f, 0.12f, page_a * 0.96f), dark}, 7.0f * sc, 1.5f * sc, 5.0f * sc);
        if (!e.group.empty())
            pill(ix, iy + icon / 2, words(emote_text::PlayersBadge, e.group.size() + 1), 18.0f * sc, {rgba(0.10f, 0.62f, 1.0f, page_a * 0.94f), rgba(1, 1, 1, page_a)}, 7.0f * sc, 1.5f * sc, 5.0f * sc);
        else if (e.walk)
            pill(ix, iy + icon / 2, words(emote_text::WalkBadge), 18.0f * sc, {rgba(0.12f, 0.82f, 0.48f, page_a * 0.92f), dark}, 7.0f * sc, 1.5f * sc, 5.0f * sc);

        const float ka = angle + 0.24f;
        const bool sel = g_slot == i;
        pill(cx + std::sin(ka) * size * 0.4125f + slide * 0.35f, cy - std::cos(ka) * size * 0.4125f, std::to_string(i + 1), 18.0f * sc,
             sel ? Look{rgba(1, 1, 1, all * 0.96f), rgba(0.05f, 0.06f, 0.10f, all)}
                 : Look{rgba(0.05f, 0.06f, 0.10f, all * 0.62f), rgba(0.88f, 0.90f, 0.96f, all), rgba(1, 1, 1, 0.16f * all)},
             6.0f * sc, 1.0f * sc, 5.0f * sc);
    }

    // Title and pages, above the wheel.
    const float top = cy - full * 0.535f;
    const std::string title = words(emote_text::PageTitle) + "  " + std::to_string(g_page + 1) + " / " + std::to_string(pages.size());
    pill(cx + slide * 0.5f, top, title, 26.0f * sc, {rgba(0.05f, 0.07f, 0.12f, 0.80f * all), rgba(1, 1, 1, page_a), rgba(1, 1, 1, 0.22f * all)},
         36.0f * sc, 8.0f * sc, 24.0f * sc);
    if (pages.size() > 1) {
        const int dots = static_cast<int>(pages.size());
        const float gap = 6.0f * sc, idle = 6.0f * sc, wide = 20.0f * sc, h = 5.5f * sc;
        float x = cx - (static_cast<float>(dots - 1) * (idle + gap) + wide) / 2;
        for (int d = 0; d < dots; ++d) {
            const float w = d == g_page ? wide : idle;
            canvas::box(x, top + 34.0f * sc, w, h, {d == g_page ? rgba(1, 1, 1, all * 0.96f) : rgba(0.72f, 0.78f, 0.90f, all * 0.36f), h / 2});
            x += w + gap;
        }
    }

    // The picked emote, in the middle.
    const vi_cat::EmoteDef* e = g_slot >= 0 && g_slot < emotes_on_page()
        ? &cat[static_cast<size_t>(pages[static_cast<size_t>(g_page)].emote_indices[static_cast<size_t>(g_slot)])] : nullptr;
    canvas::TextStyle name{38.0f * sc, rgba(1, 1, 1, all * (e ? 1.0f : 0.55f)), canvas::Impact, canvas::Shadow, 300.0f * sc, 2};
    canvas::text(cx, cy - 18.0f * sc, e ? upper(e->label) : words(emote_text::PickOne), name);
    if (e) {
        const auto tag = [&](const std::string& text, uint32_t back, uint32_t front) {
            pill(cx, cy + 44.0f * sc, text, 19.0f * sc, {back, front}, 12.0f * sc, 3.0f * sc, 8.0f * sc);
        };
        const uint32_t ink = rgba(0.05f, 0.06f, 0.10f, all);
        if (!e->group.empty()) tag(words(emote_text::GroupTag, e->group.size() + 1), rgba(0.08f, 0.56f, 0.96f, 0.92f * all), rgba(1, 1, 1, all));
        else if (e->is_experimental) tag(words(emote_text::PropTag), rgba(0.98f, 0.44f, 0.12f, 0.92f * all), ink);
        else if (e->walk) tag(words(emote_text::WalkTag), rgba(0.12f, 0.80f, 0.48f, 0.92f * all), ink);
        else if (e->is_new) tag(words(emote_text::NewTag), rgba(1.0f, 0.84f, 0.12f, 0.94f * all), ink);
        else tag(words(e->loops ? emote_text::LoopTag : emote_text::OnceTag), rgba(1, 1, 1, 0.16f * all), rgba(0.92f, 0.95f, 1.0f, 0.92f * all));
    }

    // Keys, below the wheel.
    const float bottom = cy + full * 0.545f;
    const uint32_t line = rgba(1, 1, 1, 0.15f * all);
    pill(cx, bottom, words(emote_text::KeysLine), 21.0f * sc, {rgba(0.04f, 0.06f, 0.11f, 0.76f * all), rgba(0.90f, 0.93f, 0.99f, all), line}, 16.0f * sc, 6.0f * sc, 10.0f * sc);
    const bool party = vi_rt::is_party_on();
    pill(cx, bottom + 44.0f * sc, words(party ? emote_text::PartyOnLine : emote_text::PartyLine), 21.0f * sc,
         party ? Look{rgba(0.08f, 0.36f, 0.58f, 0.82f * all), rgba(0.70f, 0.94f, 1.0f, all), line}
               : Look{rgba(0.04f, 0.06f, 0.11f, 0.78f * all), rgba(0.98f, 0.88f, 0.54f, all), line},
         16.0f * sc, 6.0f * sc, 10.0f * sc);
}

void draw()
{
    canvas::begin();
    const auto& toast = vi_rt::toast();
    if (!toast.text.empty() && vi_rt::clock_now() < toast.until_t) {
        const float a = std::clamp(static_cast<float>(toast.until_t - vi_rt::clock_now()) / 0.35f, 0.0f, 1.0f);
        pill(canvas::size / 2, 62.0f, toast.text, 22.0f, {rgba(0.04f, 0.07f, 0.13f, 0.88f * a), rgba(0.95f, 0.97f, 1.0f, a), rgba(0.30f, 0.78f, 1.0f, 0.45f * a)},
             20.0f, 8.0f, 12.0f);
    }
    if (g_open || g_open_t > 0.005f) draw_wheel();
    canvas::end();
}

void read_open_wheel(const Pad& pad, double dt)
{
    for (const uint32_t control : kHeldBack) vi_nat::disable_control(control);
    for (const uint32_t control : kCamera) vi_nat::disable_control(control);

    const platform::Mouse mouse = platform::mouse();
    g_mouse_time = mouse.moved ? 0.3 : g_mouse_time - dt;
    if (g_mouse_time > 0.0) {
        if (mouse.x * mouse.x + mouse.y * mouse.y > 1.0f) point_at(mouse.x, mouse.y);
    } else if (pad.rx * pad.rx + pad.ry * pad.ry > 0.36f) { // far out: a stick springing back must not pick the other side
        point_at(pad.rx, pad.ry);
    }

    const Pad& was = g_pad_before;
    turn_page((pressed(VK_OEM_PERIOD) || pressed(VK_NEXT) || (pad.rt && !was.rt)) - (pressed(VK_OEM_COMMA) || pressed(VK_PRIOR) || (pad.lt && !was.lt)) - mouse.notches);

    for (int i = 0; i < kSlots; ++i)
        if (pressed('1' + i)) {
            if (i >= emotes_on_page()) return;
            g_slot = i;
            return close_wheel(true);
        }
    if (pressed(VK_LBUTTON) || (pad.a && !was.a)) return close_wheel(true);
    if (pressed('0') || pressed(VK_RBUTTON) || (pad.b && !was.b)) return close_wheel(false);
    if (pressed('R') || (pad.x && !was.x)) {
        vi_rt::reset_unstuck();
        return close_wheel(false);
    }
    if (pressed('Y') || (pad.y && !was.y)) vi_rt::toggle_party_mode();
}

} // namespace

void init()
{
    const std::wstring dir = vi_rt::paths().ui_dir + L"fn\\";
    constexpr int whole = 1024;
    g_vignette = canvas::load(dir + L"fn_vignette.png", whole / 2);
    g_base = canvas::load(dir + L"fn_wheel_base.png", whole);
    g_glow = canvas::load(dir + L"fn_glow.png", 256);
    for (int i = 0; i < kSlots; ++i) {
        g_wedge[i] = canvas::load(dir + L"fn_sel_" + std::to_wstring(i) + L".png", whole);
        g_arc[i] = canvas::load(dir + L"fn_arc_" + std::to_wstring(i) + L".png", whole);
    }
    if (GetFileAttributesW((dir + L"fn_wheel_base.png").c_str()) == INVALID_FILE_ATTRIBUTES) g_base = 0;
    g_icons.clear();
    for (size_t i = 0; i < vi_rt::catalog().size(); ++i)
        g_icons.push_back(canvas::load(vi_rt::emote_icon_path(static_cast<int>(i)), 200));
    g_page = 0;
    g_open_t = 0.0f;
    remember_keys();
}

void shutdown()
{
    g_open = g_by_key = g_by_pad = g_settle = false;
    g_open_t = 0.0f;
    canvas::begin();
    canvas::end();
}

bool is_open() { return g_open; }
void close() { close_wheel(false); }

void tick(double dt, bool busy)
{
    const Pad pad = read_pad(g_open || g_settle);
    const bool key = platform::key(kWheelKey);
    if (g_open && (busy || vi_rt::is_in_pause_grace() || vi_rt::is_wheel_blocked())) close_wheel(false);

    if (g_open) {
        read_open_wheel(pad, dt);
        if (g_open && ((g_by_key && !key) || (g_by_pad && !pad.dleft))) close_wheel(true); // let go: play it
    } else if (g_settle) {
        // Until every button of the wheel is let go, they stay out of the game.
        g_settle_time -= dt;
        for (const uint32_t control : kHeldBack) vi_nat::disable_control(control);
        g_settle = g_settle_time > 0.0 || key || pad.dleft || pad.a || pad.b || pad.x || pad.y || platform::key(VK_LBUTTON) || platform::key(VK_RBUTTON);
    } else if (!busy && !vi_rt::is_in_pause_grace()) {
        if (pad.dleft) {
            g_combo = g_combo || pad.shoulder;
            g_pad_time += dt;
        } else {
            g_combo = false;
            g_pad_time = 0.0;
        }
        if (key && !g_key_before[kWheelKey]) {
            open_wheel(pad);
            g_by_key = g_open;
        } else if (!g_combo && g_pad_time >= kPadHold && g_pad_time - dt < kPadHold) { // once per press
            open_wheel(pad);
            g_by_pad = g_open;
        }
    }
    g_pad_before = pad;
    remember_keys();

    const float step = static_cast<float>(std::clamp(dt, 0.0, 0.05));
    g_open_t = g_open ? std::min(1.0f, g_open_t + step / 0.25f) : std::max(0.0f, g_open_t - step / 0.05f);
    g_seg_t = g_slot != g_slot_before ? 0.0f : std::min(1.0f, g_seg_t + step / 0.15f);
    g_slot_before = g_slot;
    g_page_t = std::min(1.0f, g_page_t + step / 0.15f);
    for (int i = 0; i < kSlots; ++i)
        g_slot_a[i] = g_slot == i ? std::min(1.0f, g_slot_a[i] + step / 0.15f) : std::max(0.0f, g_slot_a[i] - step / 0.12f);
    draw();
}

void get_move_input(bool& forward, bool& other)
{
    float sticks[4]{};
    padSticksRaw(sticks);
    forward = platform::key('W') || sticks[0] * sticks[0] + sticks[1] * sticks[1] > 0.25f;
    other = platform::key('A') || platform::key('S') || platform::key('D') || platform::key(VK_SPACE);
}

} // namespace vi_wheel
