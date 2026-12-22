// The SDK's in-game menu. Mods add rows (victory_menu_api); the panel, the keys and the status
// line live here. Everything runs on the thread that renders the frame, with the mods' callbacks.
#include "host.h"

#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <list>
#include <string>
#include <vector>
#include "menu_preferences.h"

namespace menu {
namespace {

struct Item {
    void* owner = nullptr;
    std::string owner_name; // upper case, the panel's title while one mod owns every row
    std::string label;
    std::string description;
    std::string binding_id;
    std::string section; // the row's page, shown beside it in search results
    std::string text;      // the row's own text box (callbacks.on_text), kept while the menu runs
    std::string text_hint;
    victory_menu_item callbacks{};
};

struct Info {
    void* owner = nullptr;
    void(VICTORY_MOD_CALL* text)(void* user, char* out, size_t size) = nullptr;
    void* user = nullptr;
};

struct Notice {
    victory_menu_tone tone = VICTORY_MENU_INFO;
    std::string text;
    float left = 0.0f;
};

std::vector<Item> items;
std::vector<Info> infos;
std::vector<Notice> notices;
// The header's search box. While it has focus, typed keys go into the query, not to shortcuts.
std::string search_query;
bool search_focused = false;
float search_blink = 0.0f;
// A row's own text box (victory_menu_item.on_text): the item typed into, or npos.
constexpr size_t no_text_box = static_cast<size_t>(-1);
size_t text_item = no_text_box;
size_t text_candidate = no_text_box; // the selected row when it has a box: what Ctrl+F types into
float text_blink = 0.0f;
// Mods' own search answers (the trainer's places), listed under the matching rows.
struct SearchSource {
    void* owner = nullptr;
    std::string title;
    victory_search_source callbacks{};
};
std::vector<SearchSource> search_sources;
// What the open search list shows: matching rows first, then each source's answers.
struct Suggestion {
    enum Kind { Feature, Answer } kind = Feature;
    size_t item = 0;   // Feature: the row in items
    size_t source = 0; // Answer: the source in search_sources
    victory_search_entry entry{};
};
std::vector<Suggestion> suggestions;
size_t suggestion_selected = 0;
size_t suggestion_first = 0;
int suggestion_scroll = 0;
float suggestion_refresh = 0.0f;
uint32_t suggestion_generation = 0;
constexpr size_t feature_limit = 12;
constexpr int answer_limit = 40;
// While an update downloads, a progress bar and its line sit above the notices.
bool download_active = false;
std::string download_label;
uint64_t download_received = 0;
uint64_t download_total = 0;
struct Progress { void* owner; std::string text; uint64_t done, total; };
std::vector<Progress> progress_bars; // the mods' own, under the update's
uint32_t generation = 0; // bumped whenever items or infos change

void* current_owner = nullptr;
std::string current_name;
bool several_owners = false;

bool open = false;
size_t selected = 0;
size_t list_first = 0;
int pending_scroll = 0;
bool sync_hover_after_scroll = false;
float panel_width_floor = 0.0f; // the panel only grows while it is open

std::string status = "Hazır";
victory_menu_tone status_tone = VICTORY_MENU_INFO;
float status_age = 1.0f;

struct Repeat { float timer{}; int direction{}; };
Repeat horizontal, vertical;
struct Hit {
    float x, y, w, h;
    size_t item;
    enum Kind { Activate, Adjust, Tab, Close, Drag, Search, Suggest, Dropdown, RowText } kind;
    int argument;
    bool contains(float px, float py) const {
        return px >= x && py >= y && px < x+w && py < y+h;
    }
};
std::vector<Hit> targets;
uint32_t hit_generation{}, hit_width{}, hit_height{};
float pointer_x=-1, pointer_y=-1;
float last_pointer_x=-1, last_pointer_y=-1;
// After the menu opens, the row under the pointer is not picked until the pointer moves away
// from where it was first seen. The host also moves the pointer to the middle on opening, and
// the keyboard selection from last time stays.
bool hover_armed=true, center_request=false;
float hover_anchor_x=-1, hover_anchor_y=-1;
bool pointer_click=false, pointer_down=false, pointer_close_only=false;
int wheel_steps=0;
struct PanelPosition {
    float x=0, y=0;
    float grab_x=0, grab_y=0;
    bool placed=false, dragging=false;
} panel_position;
struct PanelBounds {
    float x=0, y=0, w=0, h=0;
    bool contains(float px, float py) const {
        return px >= x && py >= y && px < x+w && py < y+h;
    }
} panel_bounds, dropdown_bounds;
bool game_loaded=false;

using namespace menu_preferences;
Preferences preferences;
bool preferences_loaded=false;
// Read by the Discord presence thread. -1 until the preferences are loaded on the render thread.
std::atomic<int> discord_presence_state{-1};
void publish_preferences() {
    discord_presence_state=preferences.discord_presence ? 1 : 0;
}
std::string capture_binding;
bool capture_armed=false;
std::string installed_version;
std::string installed_transition;
bool update_pending=false;
void (*request_update)()=nullptr;

struct Translation { std::string_view turkish; const char* text; };
constexpr Translation translations[] = {
#include "trainer_english.inc"
};
constexpr Translation portuguese[] = {
#include "trainer_portuguese.inc"
};
constexpr Translation russian[] = {
#include "trainer_russian.inc"
};
// Lower case without Turkish marks, so "isinlan" finds "Işınlan" and "IŞINLAN".
std::wstring search_fold(std::string_view utf8) {
    std::wstring wide;
    const int length=MultiByteToWideChar(CP_UTF8,0,utf8.data(),static_cast<int>(utf8.size()),nullptr,0);
    if(length<=0) return wide;
    wide.resize(static_cast<size_t>(length));
    MultiByteToWideChar(CP_UTF8,0,utf8.data(),static_cast<int>(utf8.size()),wide.data(),length);
    for(auto& ch : wide) {
        switch(ch) {
        case L'I': case 0x130: case 0x131: ch=L'i'; break;
        case 0x15E: case 0x15F: ch=L's'; break;
        case 0x11E: case 0x11F: ch=L'g'; break;
        case 0xDC: case 0xFC: ch=L'u'; break;
        case 0xD6: case 0xF6: ch=L'o'; break;
        case 0xC7: case 0xE7: ch=L'c'; break;
        // Portuguese marks and the Russian Ё, so "nivel" finds "nível" and "еще" finds "ещё".
        case 0xC0: case 0xC1: case 0xC2: case 0xC3: case 0xE0: case 0xE1: case 0xE2: case 0xE3: ch=L'a'; break;
        case 0xC9: case 0xCA: case 0xE9: case 0xEA: ch=L'e'; break;
        case 0xCD: case 0xED: ch=L'i'; break;
        case 0xD3: case 0xD4: case 0xD5: case 0xF3: case 0xF4: case 0xF5: ch=L'o'; break;
        case 0xDA: case 0xFA: ch=L'u'; break;
        case 0x401: case 0x451: ch=0x435; break;
        default: CharLowerBuffW(&ch,1); break;
        }
    }
    return wide;
}

// The menu's icons: SVG path data on a 24 x 24 grid, flattened once into lines.
struct IconPath { const char* name; const char* path; };
constexpr IconPath icon_paths[] = {
#include "menu_icons.inc"
};
struct Icon {
    std::string_view name;
    std::vector<std::vector<float>> lines; // x, y pairs
};
void add_arc(std::vector<float>& line, float x1, float y1, float rx, float ry, float angle, bool large, bool sweep, float x2, float y2) {
    constexpr float pi = 3.14159265f;
    if (rx == 0.0f || ry == 0.0f) { line.insert(line.end(), {x2, y2}); return; }
    rx = std::fabs(rx); ry = std::fabs(ry);
    const float phi = angle * pi / 180.0f, c = std::cos(phi), s = std::sin(phi);
    const float dx = (x1 - x2) / 2, dy = (y1 - y2) / 2;
    const float x1p = c * dx + s * dy, y1p = -s * dx + c * dy;
    const float lambda = x1p * x1p / (rx * rx) + y1p * y1p / (ry * ry);
    if (lambda > 1.0f) { rx *= std::sqrt(lambda); ry *= std::sqrt(lambda); }
    const float num = rx * rx * ry * ry - rx * rx * y1p * y1p - ry * ry * x1p * x1p;
    const float den = rx * rx * y1p * y1p + ry * ry * x1p * x1p;
    float co = den != 0.0f ? std::sqrt((std::max)(0.0f, num / den)) : 0.0f;
    if (large == sweep) co = -co;
    const float cxp = co * rx * y1p / ry, cyp = -co * ry * x1p / rx;
    const float cx = c * cxp - s * cyp + (x1 + x2) / 2, cy = s * cxp + c * cyp + (y1 + y2) / 2;
    const float a1 = std::atan2((y1p - cyp) / ry, (x1p - cxp) / rx);
    float da = std::atan2((-y1p - cyp) / ry, (-x1p - cxp) / rx) - a1;
    if (sweep && da < 0) da += 2 * pi;
    if (!sweep && da > 0) da -= 2 * pi;
    const int steps = (std::max)(2, static_cast<int>(std::fabs(da) / (pi / 12)) + 1);
    for (int k = 1; k <= steps; ++k) {
        const float a = a1 + da * k / steps;
        line.push_back(cx + rx * std::cos(a) * c - ry * std::sin(a) * s);
        line.push_back(cy + rx * std::cos(a) * s + ry * std::sin(a) * c);
    }
}
// Commands M L H V C S Q A Z, upper (absolute) and lower case (relative).
std::vector<std::vector<float>> flatten_path(std::string_view d) {
    std::vector<std::vector<float>> lines;
    std::vector<float> line;
    size_t i = 0;
    char command = 0;
    float x = 0, y = 0, sx = 0, sy = 0, cx2 = 0, cy2 = 0;
    bool smooth = false;
    const auto skip = [&] { while (i < d.size() && (d[i] == ' ' || d[i] == ',')) ++i; };
    const auto number_next = [&] {
        skip();
        return i < d.size() && (std::isdigit(static_cast<unsigned char>(d[i])) || d[i] == '-' || d[i] == '+' || d[i] == '.');
    };
    const auto number = [&] {
        skip();
        const size_t start = i;
        if (i < d.size() && (d[i] == '-' || d[i] == '+')) ++i;
        bool dot = false;
        while (i < d.size() && (std::isdigit(static_cast<unsigned char>(d[i])) || (d[i] == '.' && !dot))) dot |= d[i++] == '.';
        return std::strtof(std::string(d.substr(start, i - start)).c_str(), nullptr);
    };
    const auto flush = [&] { if (line.size() >= 4) lines.push_back(line); line.clear(); };
    const auto to = [&](float px, float py) {
        if (line.empty()) line.insert(line.end(), {x, y});
        line.insert(line.end(), {px, py});
        x = px; y = py;
    };
    while (true) {
        skip();
        if (i >= d.size()) break;
        if (std::isalpha(static_cast<unsigned char>(d[i]))) command = d[i++];
        else if (!command) break;
        const bool relative = std::islower(static_cast<unsigned char>(command)) != 0;
        const char kind = static_cast<char>(std::toupper(static_cast<unsigned char>(command)));
        const float ox = relative ? x : 0.0f, oy = relative ? y : 0.0f;
        if (kind == 'Z') {
            if (!line.empty()) to(sx, sy);
            flush();
            x = sx; y = sy; smooth = false;
            continue;
        }
        if (!number_next()) break;
        switch (kind) {
        case 'M': {
            const float nx = number() + ox, ny = number() + oy;
            flush();
            x = sx = nx; y = sy = ny;
            command = relative ? 'l' : 'L';
            smooth = false;
            break;
        }
        case 'L': { const float nx = number() + ox, ny = number() + oy; to(nx, ny); smooth = false; break; }
        case 'H': to(number() + ox, y); smooth = false; break;
        case 'V': to(x, number() + oy); smooth = false; break;
        case 'C': case 'S': {
            float x1 = smooth ? 2 * x - cx2 : x, y1 = smooth ? 2 * y - cy2 : y;
            if (kind == 'C') { x1 = number() + ox; y1 = number() + oy; }
            const float x2 = number() + ox, y2 = number() + oy, ex = number() + ox, ey = number() + oy;
            const float x0 = x, y0 = y;
            for (int k = 1; k <= 8; ++k) {
                const float t = k / 8.0f, u = 1 - t;
                to(u * u * u * x0 + 3 * u * u * t * x1 + 3 * u * t * t * x2 + t * t * t * ex,
                   u * u * u * y0 + 3 * u * u * t * y1 + 3 * u * t * t * y2 + t * t * t * ey);
            }
            cx2 = x2; cy2 = y2; smooth = true;
            break;
        }
        case 'Q': {
            const float x1 = number() + ox, y1 = number() + oy, ex = number() + ox, ey = number() + oy;
            const float x0 = x, y0 = y;
            for (int k = 1; k <= 8; ++k) {
                const float t = k / 8.0f, u = 1 - t;
                to(u * u * x0 + 2 * u * t * x1 + t * t * ex, u * u * y0 + 2 * u * t * y1 + t * t * ey);
            }
            smooth = false;
            break;
        }
        case 'A': {
            const float rx = number(), ry = number(), angle = number();
            const bool large = number() != 0.0f, sweep = number() != 0.0f;
            const float ex = number() + ox, ey = number() + oy;
            if (line.empty()) line.insert(line.end(), {x, y});
            add_arc(line, x, y, rx, ry, angle, large, sweep, ex, ey);
            x = ex; y = ey; smooth = false;
            break;
        }
        default:
            flush();
            return lines;
        }
    }
    flush();
    return lines;
}
const Icon* find_icon(std::string_view name) {
    static const std::vector<Icon> icons = [] {
        std::vector<Icon> list;
        for (const auto& icon : icon_paths) list.push_back({icon.name, flatten_path(icon.path)});
        return list;
    }();
    const auto it = std::ranges::find(icons, name, &Icon::name);
    return it == icons.end() ? nullptr : &*it;
}
bool can_draw_lines(const victory_mod_frame* frame) {
    return frame->struct_size >= offsetof(victory_mod_frame, draw_polyline) + sizeof(frame->draw_polyline) &&
        frame->draw_polyline;
}
// Draws an icon in a size x size square; false when there is no such icon or the host cannot draw lines.
bool draw_icon(const victory_mod_frame* frame, std::string_view name, float x, float y, float size, uint32_t color) {
    const Icon* icon = find_icon(name);
    if (!icon || !can_draw_lines(frame)) return false;
    const float scale = size / 24.0f;
    const float thickness = (std::max)(1.25f, 1.75f * scale);
    std::vector<float> points;
    for (const auto& line : icon->lines) {
        points.resize(line.size());
        for (size_t k = 0; k < line.size(); k += 2) {
            points[k] = x + line[k] * scale;
            points[k + 1] = y + line[k + 1] * scale;
        }
        frame->draw_polyline(points.data(), static_cast<uint32_t>(points.size() / 2), color, thickness, 0);
    }
    return true;
}

// Keys that type a character: letters, digits, space and the punctuation keys.
bool types_text(unsigned vk) {
    return (vk>='0' && vk<='9') || (vk>='A' && vk<='Z') || vk==VK_SPACE ||
        (vk>=VK_NUMPAD0 && vk<=VK_DIVIDE) || (vk>=VK_OEM_1 && vk<=VK_OEM_3) ||
        (vk>=VK_OEM_4 && vk<=VK_OEM_8) || vk==VK_OEM_102;
}

const char* VICTORY_MOD_CALL translate(const char* text) {
    if(!text || preferences.language==Turkish) return text;
    const auto find=[text](const auto& table)->const char* {
        const auto it=std::ranges::find(table,std::string_view(text),&Translation::turkish);
        return it==std::end(table) ? nullptr : it->text;
    };
    const char* found=preferences.language==Portuguese ? find(portuguese) : preferences.language==Russian ? find(russian) : nullptr;
    if(!found) found=find(translations); // a text without one of its own shows in English
    return found ? found : text;
}

// What the keys pressed this frame type, through the active keyboard layout (Turkish letters too).
std::string typed_text(const victory_mod_frame* frame) {
    if(frame->key_down(VK_CONTROL) || frame->key_down(VK_MENU)) return {};
    BYTE state[256]{};
    if(frame->key_down(VK_SHIFT)) state[VK_SHIFT]=0x80;
    if(GetKeyState(VK_CAPITAL)&1) state[VK_CAPITAL]=0x01;
    const HKL layout=GetKeyboardLayout(GetWindowThreadProcessId(GetForegroundWindow(),nullptr));
    std::string text;
    for(unsigned vk=0x20;vk<0xFF;++vk) {
        if(!types_text(vk) || !frame->key_pressed(vk)) continue;
        wchar_t chars[8]{};
        // Flag 4: leaves the keyboard's dead-key state alone.
        const int count=ToUnicodeEx(vk,MapVirtualKeyExW(vk,MAPVK_VK_TO_VSC,layout),state,chars,8,4,layout);
        for(int i=0;i<count;++i) {
            if(chars[i]<0x20) continue;
            char utf8[8];
            const int bytes=WideCharToMultiByte(CP_UTF8,0,&chars[i],1,utf8,sizeof(utf8),nullptr,nullptr);
            if(bytes>0) text.append(utf8,static_cast<size_t>(bytes));
        }
    }
    return text;
}

bool search_matches(const Item& item,const std::wstring& query) {
    if(item.callbacks.tab_count || (!item.callbacks.on_activate && !item.callbacks.on_adjust)) return false;
    return search_fold(translate(item.label.c_str())).find(query)!=std::wstring::npos ||
        search_fold(item.label).find(query)!=std::wstring::npos;
}
std::string base_key_name(unsigned key) {
    if(!key) return translate("Atanmamış");
    if((key>='A' && key<='Z') || (key>='0' && key<='9')) return std::string(1,static_cast<char>(key));
    if(key>=VK_F1 && key<=VK_F24) return "F"+std::to_string(key-VK_F1+1);
    switch(key) {
    case VK_LEFT: return "←"; case VK_RIGHT: return "→";
    case VK_UP: return "↑"; case VK_DOWN: return "↓";
    case VK_RETURN: return "Enter"; case VK_SHIFT: return "Shift";
    case VK_SPACE: return translate("Boşluk");
    case VK_MBUTTON: return "Mouse 3";
    case VK_XBUTTON1: return "Mouse 4";
    case VK_XBUTTON2: return "Mouse 5";
    case VK_CONTROL: return "Ctrl"; case VK_MENU: return "Alt";
    // Pad buttons (Xbox names; on a PlayStation pad A is cross, B circle, X square, Y triangle).
    case 0xC3: return "Pad A"; case 0xC4: return "Pad B"; case 0xC5: return "Pad X"; case 0xC6: return "Pad Y";
    case 0xC7: return "Pad RB"; case 0xC8: return "Pad LB"; case 0xC9: return "Pad LT"; case 0xCA: return "Pad RT";
    case 0xCB: return "Pad ↑"; case 0xCC: return "Pad ↓"; case 0xCD: return "Pad ←"; case 0xCE: return "Pad →";
    case 0xCF: return "Pad Menu"; case 0xD0: return "Pad View"; case 0xD1: return "Pad L3"; case 0xD2: return "Pad R3";
    }
    // Shortcuts are stored as virtual keys, and a punctuation key's virtual key sits on a
    // different key and character in each keyboard layout (the key that is Ç on a Turkish
    // keyboard is / on a US one). Name it by the character it types in the layout of the window
    // in front, which is the keyboard the player is pressing.
    const HKL layout=GetKeyboardLayout(GetWindowThreadProcessId(GetForegroundWindow(),nullptr));
    if((key>=VK_OEM_1 && key<=VK_OEM_3) || (key>=VK_OEM_4 && key<=VK_OEM_8) || key==VK_OEM_102) {
        BYTE state[256]{};
        wchar_t typed[8]{};
        // Flag 4: leaves the keyboard's dead-key state alone. A dead key (^, ¨) gives -1.
        int count=ToUnicodeEx(key,MapVirtualKeyExW(key,MAPVK_VK_TO_VSC,layout),state,typed,8,4,layout);
        if(count<0) count=1;
        if(count>0 && typed[0]>0x20) {
            typed[1]=0;
            CharUpperBuffW(typed,1);
            char utf8[16]{};
            if(WideCharToMultiByte(CP_UTF8,0,typed,-1,utf8,sizeof(utf8),nullptr,nullptr)) return utf8;
        }
        // A key this layout has no character for (the = key of a US keyboard, VK 187, on a
        // Turkish one): its US name.
        switch(key) {
        case VK_OEM_1: return ";"; case VK_OEM_PLUS: return "="; case VK_OEM_COMMA: return ",";
        case VK_OEM_MINUS: return "-"; case VK_OEM_PERIOD: return "."; case VK_OEM_2: return "/";
        case VK_OEM_3: return "`"; case VK_OEM_4: return "["; case VK_OEM_5: return "\\";
        case VK_OEM_6: return "]"; case VK_OEM_7: return "'"; case VK_OEM_102: return "\\";
        }
    }
    wchar_t wide[64];
    auto code=MapVirtualKeyExW(key,MAPVK_VK_TO_VSC_EX,layout);
    const LONG scan=(code&0xff)<<16 | ((code&0xff00) ? 1<<24 : 0);
    char utf8[128]{};
    if(GetKeyNameTextW(scan,wide,static_cast<int>(std::size(wide))) &&
        WideCharToMultiByte(CP_UTF8,0,wide,-1,utf8,sizeof(utf8),nullptr,nullptr)) return utf8;
    return "VK "+std::to_string(key);
}
std::string key_name(unsigned encoded) {
    if(!encoded) return translate("Atanmamış");
    std::string prefix;
    if(encoded & ModCtrl) prefix += "Ctrl + ";
    if(encoded & ModShift) prefix += "Shift + ";
    if(encoded & ModAlt) prefix += "Alt + ";
    if(const unsigned held=pad_held(encoded)) prefix += base_key_name(held)+" + ";
    return prefix + base_key_name(base_key(encoded));
}
bool key_combo_pressed(const victory_mod_frame* frame, unsigned encoded, bool strict_unmodified) {
    const unsigned vk = base_key(encoded);
    if(const unsigned held=pad_held(encoded)) // the two buttons of a pad combination come in either order
        return (frame->key_pressed(vk) && frame->key_down(held)) || (frame->key_pressed(held) && frame->key_down(vk));
    if(!vk || !frame->key_pressed(vk)) return false;
    if(pad_key(vk)) // the button alone stays quiet while it completes a combination
        for(const auto& [id,other] : preferences.keys)
            if(pad_held(other) && base_key(other)==vk && frame->key_down(pad_held(other))) return false;
    const unsigned want = modifiers(encoded);
    const bool ctrl = frame->key_down(VK_CONTROL) != 0;
    const bool shift = frame->key_down(VK_SHIFT) != 0;
    const bool alt = frame->key_down(VK_MENU) != 0;
    if(want != 0 || strict_unmodified) {
        return ctrl == ((want & ModCtrl) != 0) &&
               shift == ((want & ModShift) != 0) &&
               alt == ((want & ModAlt) != 0);
    }
    return true;
}

constexpr float title_size = 30.0f;
constexpr float info_size = 19.0f;
constexpr float row_size = 24.0f;
constexpr float row_height = 38.0f;
constexpr float description_size = 17.0f;
constexpr float padding = 28.0f;
constexpr float notice_seconds = 6.0f;

uint32_t tone_color(victory_menu_tone tone) {
    return tone == VICTORY_MENU_GOOD ? 0x86EFACFF : (tone == VICTORY_MENU_BAD ? 0xFCA5A5FF : 0xFDE68AFF);
}

void draw_text(const victory_mod_frame* frame, float x, float y, float size, uint32_t color, const char* text) {
    frame->draw_text(x, y, size, color, text);
}

float text_width(const victory_mod_frame* frame, float size, const char* text) {
    float width = 0.0f;
    float height = 0.0f;
    frame->measure_text(size, text, &width, &height);
    return width;
}

// Calls into a mod. A fault drops everything that mod added instead of being hit again.
enum class call { activate, adjust, value, describe, visible, info, find, pick, text };

struct call_arguments {
    int direction = 0;
    int large = 0;
    int repeat = 0;
    char* out = nullptr;
    size_t size = 0;
    const char* text = nullptr; // result of describe
    int visible = 1;            // result of visible
    void(VICTORY_MOD_CALL* info)(void*, char*, size_t) = nullptr;
    const victory_search_source* source = nullptr; // find and pick
    const char* query = nullptr;
    victory_search_entry* entries = nullptr;
    int capacity = 0;
    int found = 0;
    uint32_t id = 0;
};

bool guarded_call(call kind, const victory_menu_item* callbacks, void* user, call_arguments* arguments) {
    __try {
        switch (kind) {
        case call::activate:
            callbacks->on_activate(user);
            break;
        case call::adjust:
            callbacks->on_adjust(user, arguments->direction, arguments->large, arguments->repeat);
            break;
        case call::value:
            callbacks->value(user, arguments->out, arguments->size);
            break;
        case call::describe:
            arguments->text = callbacks->describe(user);
            break;
        case call::visible:
            arguments->visible = callbacks->visible(user);
            break;
        case call::info:
            arguments->info(user, arguments->out, arguments->size);
            break;
        case call::find:
            arguments->found = arguments->source->find(user, arguments->query, arguments->entries, arguments->capacity);
            break;
        case call::pick:
            arguments->source->activate(user, arguments->id);
            break;
        case call::text:
            callbacks->on_text(user, arguments->query);
            break;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* faulted_owner = nullptr;

bool call_mod(void* owner, call kind, const victory_menu_item* callbacks, void* user, call_arguments* arguments) {
    host::enter_mod(owner);
    const bool ok = guarded_call(kind, callbacks, user, arguments);
    host::leave_mod();
    if (!ok) {
        faulted_owner = owner;
        host::fault_mod(owner);
    }
    return ok;
}

void recount_owners() {
    several_owners = std::ranges::any_of(items, [](const Item& item) { return item.owner != items.front().owner; });
}

// Left/Right with hold-to-repeat. Returns the direction; *repeat says whether it is a held key.
int axis_input(const victory_mod_frame* frame, Repeat& state, int negative, int positive, bool* repeat) {
    *repeat = false;
    int direction = 0;
    if (frame->key_pressed(negative)) {
        direction = -1;
    } else if (frame->key_pressed(positive)) {
        direction = 1;
    }
    if (direction != 0) {
        state.direction = direction;
        state.timer = 0.4f;
        return direction;
    }
    const int held = frame->key_down(negative) ? -1 : (frame->key_down(positive) ? 1 : 0);
    if (held == 0 || held != state.direction) {
        state.direction = 0;
        return 0;
    }
    state.timer -= frame->delta_seconds;
    if (state.timer > 0.0f) {
        return 0;
    }
    state.timer = 0.06f;
    *repeat = true;
    return held;
}

void draw_notices(const victory_mod_frame* frame) {
    float y = 24.0f;
    const auto bar = [&](const std::string& text, uint64_t done, uint64_t total) {
        constexpr float bar_width = 360.0f;
        constexpr float bar_height = 10.0f;
        const double fraction = total ? std::min(1.0, static_cast<double>(done) / total) : 0.0;
        frame->draw_rect(24.0f, y, bar_width, bar_height, 0xFFFFFF33);
        if (fraction > 0.0) frame->draw_rect(24.0f, y, static_cast<float>(bar_width * fraction), bar_height, tone_color(VICTORY_MENU_INFO));
        y += bar_height + 10.0f;
        std::string line = text;
        if (total) {
            const int percent = static_cast<int>(fraction * 100.0);
            char progress[96];
            std::snprintf(progress, sizeof(progress), preferences.language!=Turkish ? " · %d%% (%.1f / %.1f MB)" : " · %%%d (%.1f / %.1f MB)",
                percent, done / 1048576.0, total / 1048576.0);
            line += progress;
        }
        draw_text(frame, 24.0f, y, 22.0f, tone_color(VICTORY_MENU_INFO), line.c_str());
        y += 36.0f;
    };
    if (download_active) bar(download_label, download_received, download_total);
    for (const auto& progress : progress_bars) bar(progress.text, progress.done, progress.total);
    for (auto& notice : notices) {
        notice.left -= frame->delta_seconds;
        draw_text(frame, 24.0f, y, 22.0f, notice.tone == VICTORY_MENU_GOOD ? 0x76E6A7FF : tone_color(notice.tone),
            notice.text.c_str());
        y += 30.0f;
    }
    std::erase_if(notices, [](const Notice& notice) { return notice.left <= 0.0f; });
}

struct Row {
    size_t item = 0;
    char value[256]{};
};

// ---- the winter theme: its colours, and a header with a string of lights and light snow ----
bool winter_theme() { return preferences.choice[menu_preferences::Theme]==1; }
// The classic colour's place in the winter theme; the alpha stays.
uint32_t winter_color(uint32_t classic) {
    constexpr uint32_t pairs[][2]={
        {0x101E2A,0x0F1830},{0x183746,0x1B2A4E},{0xFFF1DA,0xF4F9FF},{0x78D5CC,0x9FD4FF},{0xFFAB88,0xFF6468},
        {0x0E2029,0x0B1226},{0x112630,0x111B38},{0x28535E,0x2E4A80},{0x1F4450,0x273F6E},{0x172E39,0x15213F},
        {0x366270,0x3F5F9A},{0x234953,0x28437A},{0x2B5560,0x3A5C94},{0x0D1B24,0x0B1328},{0x2E6470,0x39599A},
        {0x1C3A46,0x1E3158},{0x16303B,0x182849},{0x8FC9C4,0xA9C6E8},{0xF5D7A8,0xFFD9A0}};
    for(const auto& [from,to] : pairs) if((classic>>8)==from) return (to<<8)|(classic&0xFF);
    return classic;
}
double winter_clock=0.0;
// Behind the header's text; no flake crosses `quiet` (the row counter), where it would read as a mark. It moves in whole pixels, 20 times a second, so the external window has
// little to draw again.
void draw_winter_header(const victory_mod_frame* frame,float left,float top,float width,float height,bool spacious,
    const Hit& quiet) {
    winter_clock+=frame->delta_seconds;
    const double now=std::floor(winter_clock*20.0)/20.0;
    const auto chance=[](uint32_t seed) { // 0..1, the same every frame
        seed=(seed^(seed>>15))*0x2C1B3C6Du; seed=(seed^(seed>>12))*0x297A2D39u;
        return static_cast<float>((seed^(seed>>15))&0xFFFF)/65535.f;
    };
    const int flakes=static_cast<int>(width/(spacious ? 15.f : 22.f));
    for(int i=0;i<flakes;++i) {
        const uint32_t seed=0x9E3779B9u*static_cast<uint32_t>(i+1);
        const float size=spacious ? 1.f+std::floor(chance(seed+1)*2.99f) : 1.f+std::floor(chance(seed+1)*1.99f);
        const double speed=6.0+4.0*size+chance(seed+2)*4.0;
        const float fall=static_cast<float>(std::fmod(now*speed+chance(seed+3)*height*7.0,height));
        const float sway=static_cast<float>(std::sin(now*(.5+chance(seed+4)*.6)+chance(seed+5)*6.28))*5.f;
        const float x=std::clamp(std::floor(left+(i+chance(seed+6))*width/flakes+sway),left,left+width-size);
        const float y=(std::min)(std::floor(top+fall),top+height-size);
        const float fade=std::clamp((std::min)(fall/8.f,(height-fall)/8.f),0.f,1.f);
        const auto alpha=static_cast<uint32_t>(fade*(size>2.f ? 215.f : 175.f));
        if(alpha && !quiet.contains(x,y)) frame->draw_rect(x,y,size,size,0xF4F9FF00u|alpha);
    }
    // Snow lying along the bottom edge.
    const float column=3.f;
    for(float at=0;at<width;at+=column) {
        const float lying=1.f+std::round((spacious ? 2.f : .9f)*(1.f+std::sin(at*.11f)*.55f+std::sin(at*.043f+2.f)*.45f));
        frame->draw_rect(left+at,top+height-lying,(std::min)(column,width-at),lying,0xE3EEFBFF);
    }
    // The lights hang from a wire along the top edge, in slow waves of brightness.
    constexpr uint32_t colors[]={0xFF4D4D00,0xFFC94D00,0x4DDB7A00,0x4DA6FF00,0xE07BFF00};
    const float unit=spacious ? 1.f : .6f, spacing=spacious ? 30.f : 26.f;
    const int bulbs=(std::max)(2,static_cast<int>(width/spacing));
    const float gap=width/bulbs;
    constexpr int per_swag=4; // lights between two of the wire's nails
    const auto wire=[&](float at) { // at: in lights from the left
        const float part=std::fmod(at,static_cast<float>(per_swag))/per_swag;
        return top+2.f+4.f*unit*4.f*part*(1.f-part);
    };
    if(can_draw_lines(frame)) {
        std::vector<float> line;
        for(int i=0;i<=bulbs*3;++i) {
            line.push_back(std::clamp(left+i*gap/3.f,left+2.f,left+width-3.f)); // its round ends stay in the panel
            line.push_back(wire(i/3.f));
        }
        frame->draw_polyline(line.data(),static_cast<uint32_t>(line.size()/2),0x2F6B4FFF,1.f,0);
    }
    for(int i=0;i<bulbs;++i) {
        const float x=std::floor(left+(i+.5f)*gap), y=std::floor(wire(i+.5f));
        const float wave=.5f+.5f*static_cast<float>(std::sin(now*2.2-i*1.9));
        const float light=.25f+.75f*wave*wave;
        const uint32_t color=colors[i%std::size(colors)];
        const auto tone=[&](float alpha) { return color|static_cast<uint32_t>(std::lround(alpha*light*255.f)); };
        const float w=spacious ? 5.f : 3.f, h=spacious ? 7.f : 4.f, half=std::floor(w/2.f), cap=spacious ? 2.f : 1.f;
        // Glow, cap, the unlit glass, then its light.
        for(int ring=spacious ? 4 : 2;ring>0;--ring) {
            const float r=ring*1.5f;
            frame->draw_rect(x-half-std::floor(r),y+cap+1.f-std::floor(r*.6f),w+2.f*std::floor(r),h-1.f+std::floor(r*1.6f),tone(.10f));
        }
        frame->draw_rect(x-1.f,y,3.f,cap,0x2F6B4FFF);
        const uint32_t glass=((color>>1)&0x7F7F7F00u)|0xFF;
        frame->draw_rect(x-half,y+cap,w,h-1.f,glass);
        frame->draw_rect(x-half+1.f,y+cap+h-1.f,w-2.f,1.f,glass);
        frame->draw_rect(x-half,y+cap,w,h-1.f,tone(1.f));
        frame->draw_rect(x-half+1.f,y+cap+h-1.f,w-2.f,1.f,tone(1.f));
        if(spacious) frame->draw_rect(x-1.f,y+cap+1.f,1.f,3.f,0xFFFFFF00u|static_cast<uint32_t>(light*190.f));
    }
}
void draw_snowflake(const victory_mod_frame* frame,float cx,float cy,float radius,uint32_t color) {
    for(int arm=0;arm<6;++arm) {
        const float a=arm*1.0471976f+.5235988f;
        const auto point=[&](float r,float turn) { return std::pair{cx+std::cos(a+turn)*r,cy+std::sin(a+turn)*r}; };
        const auto [ex,ey]=point(radius,0.f);
        const auto [mx,my]=point(radius*.52f,0.f);
        const auto [lx,ly]=point(radius*.86f,.36f);
        const auto [rx,ry]=point(radius*.86f,-.36f);
        const float stem[]={cx,cy,ex,ey}, fork[]={lx,ly,mx,my,rx,ry};
        frame->draw_polyline(stem,2,color,radius>12.f ? 2.f : 1.f,0);
        frame->draw_polyline(fork,3,color,1.f,0);
    }
}

void draw_panel(const victory_mod_frame* frame, const std::vector<Row>& rows, const std::vector<std::string>& info_lines,
    const char* description) {
    targets.clear();
    hit_generation=generation; hit_width=frame->width; hit_height=frame->height;
    const char* title = several_owners ? translate("MODLAR") : items.front().owner_name.c_str();
    const float height = static_cast<float>(frame->height);
    const bool portrait = height >= 400.f;
    const float preferredWidth = std::clamp(frame->width * 0.58f, 520.f, 780.f);
    const float widthLimit = portrait ? (std::min)(preferredWidth, (height - 20.f) * .90f) : 480.f;
    const float width = (std::min)(widthLimit,static_cast<float>(frame->width)-20.f);
    if (width < 100.f || height < 100.f || selected >= rows.size()) return;
    const bool spacious = width >= 360.f && height >= 460.f;
    const float pad = spacious ? 22.f : 12.f;
    const float step = spacious ? 35.f : 26.f;
    const float value_size = spacious ? 20.f : 16.f;
    const float name_size = spacious ? 21.f : 17.f;
    const float room = width - 2*pad;
    const bool details = height >= 240.f;
    const size_t info_count = height >= 400.f ? (std::min)(size_t{3}, info_lines.size()) : 0;
    const float header = spacious ? 66.f : 39.f;
    // Kept for the whole page once one of its rows is experimental, so the rows do not jump while selecting.
    const bool warns = std::ranges::any_of(rows,[](const Row& row) { return items[row.item].callbacks.experimental!=0; });
    const float warningSize = spacious ? 24.f : 15.f;
    const float warningHeight = warns ? warningSize+(spacious ? 10.f : 5.f) : 0.f;
    const float footerHeight = (portrait ? 36.f : 21.f) + (details ? 58.f : 0.f) + 19.f*info_count + warningHeight;
    const auto is_strip=[&](size_t i) {
        if(i>=rows.size()) return false;
        const auto& c=items[rows[i].item].callbacks;
        return c.tab_count && c.tab_names && c.active_tab;
    };
    const bool tabs=is_strip(0);
    // A second strip right under the first one (the settings' own sections).
    const bool subtabs=tabs && rows.size()>1 && is_strip(1);
    const size_t begin=tabs ? (subtabs ? 2 : 1) : 0;
    const float stripHeight=spacious ? 39.f : 27.f;
    const float tabsHeight=tabs ? stripHeight*(subtabs ? 2 : 1) : 0.f;
    const float fixed = header + tabsHeight + footerHeight;
    const auto& current = rows[selected];
    const float selected_width = text_width(frame,value_size,current.value);
    std::vector<std::string> lines;
    const float selectedRoom=room-(items[current.item].callbacks.on_adjust ? 54.f : 0.f);
    if (selected>=begin && selected_width > 0 && selected_width + 14 + text_width(frame,name_size,translate(items[current.item].label.c_str())) > selectedRoom) {
        std::string rest = current.value;
        while (!rest.empty()) {
            size_t end=0, space=0;
            while (end < rest.size()) {
                size_t next=end+1;
                while(next<rest.size() && (static_cast<unsigned char>(rest[next])&0xc0)==0x80) ++next;
                if(end && text_width(frame,value_size,rest.substr(0,next).c_str())>selectedRoom) break;
                if(rest[end]==' ') space=end;
                end=next;
            }
            if(end<rest.size() && space) end=space;
            lines.push_back(rest.substr(0,end));
            rest.erase(0,end);
            rest.erase(0,rest.find_first_not_of(' '));
        }
    }
    const float line_height=value_size+5;
    // The selected row's own text box goes under it.
    const bool text_box=selected>=begin && items[current.item].callbacks.on_text!=nullptr;
    const float text_box_height=text_box ? (spacious ? 34.f : 26.f) : 0.f;
    const size_t line_limit=static_cast<size_t>((std::max)(0.f,std::floor((height-fixed-step-12-text_box_height)/line_height)));
    if(lines.size()>line_limit) lines.resize(line_limit);
    const float extra = line_height*lines.size()+text_box_height;
    const size_t capacity = static_cast<size_t>(std::clamp(std::floor((height-fixed-extra-12.f)/step),1.f,12.f));
    const size_t count = (std::min)(capacity, rows.size()-begin);
    const size_t max_first = rows.size() > count ? rows.size() - count : begin;
    list_first = std::clamp(list_first, begin, max_first);
    if (pending_scroll) {
        const ptrdiff_t shifted = static_cast<ptrdiff_t>(list_first) + pending_scroll;
        list_first = static_cast<size_t>(std::clamp<ptrdiff_t>(shifted, static_cast<ptrdiff_t>(begin), static_cast<ptrdiff_t>(max_first)));
        pending_scroll = 0;
        if (count && (selected < list_first || selected >= list_first + count)) {
            selected = std::clamp(selected, list_first, list_first + count - 1);
        }
    } else {
        if (selected >= begin && selected < list_first) list_first = selected;
        if (count && selected >= list_first + count) list_first = selected + 1 - count;
    }
    const size_t first = list_first;
    const float panel_h = (std::min)(height, (std::max)(portrait ? width*1.10f : 0.f, fixed + step * count + extra));
    const float rowGap = count && spacious ? (std::min)(12.f,(panel_h-fixed-extra-count*step)/count) : 0.f;
    const float rowPitch = step + rowGap;
    const float max_x = std::max(0.f,frame->width-width);
    const float max_y = std::max(0.f,height-panel_h);
    const float left = std::floor(panel_position.placed ? std::clamp(panel_position.x,0.f,max_x) : max_x/2.f);
    const float top = std::floor(panel_position.placed ? std::clamp(panel_position.y,0.f,max_y) : max_y/2.f);
    panel_bounds = {left, top, width, panel_h};
    const float x = left + pad, right = left + width - pad;
    auto fit = [&](std::string value, float px, float room) {
        if (text_width(frame, px, value.c_str()) <= room) return value;
        while (!value.empty()) {
            size_t cut = value.size() - 1;
            while (cut && (static_cast<unsigned char>(value[cut]) & 0xc0) == 0x80) --cut;
            value.resize(cut);
            if (text_width(frame, px, (value + "...").c_str()) <= room) return value + "...";
        }
        return std::string{};
    };
    const bool winter=winter_theme();
    const auto tint=[winter](uint32_t classic) { return winter ? winter_color(classic) : classic; };
    const uint32_t surface=tint(0x101E2AFF), headerInk=tint(0x183746FF);
    const uint32_t shell=tint(0xFFF1DAFF), lagoon=tint(0x78D5CCFF), coral=tint(0xFFAB88FF);
    const auto with_opacity=[](uint32_t color,int opacity) {
        const uint32_t alpha=static_cast<uint32_t>(std::lround((color&0xFF)*std::clamp(opacity,0,100)/100.0f));
        return (color&0xFFFFFF00u)|std::clamp(alpha,0u,255u);
    };
    const int opacity=100-std::clamp(preferences.transparency,0,100);
    const uint32_t surfaceBg=with_opacity(surface,opacity);
    const uint32_t headerBg=with_opacity(headerInk,opacity);
    frame->draw_rect(left,top,width,panel_h,surfaceBg);
    frame->draw_rect(left,top,width,header-4,headerBg);
    char index[40];
    std::snprintf(index,sizeof(index),"%zu / %zu",selected+1,rows.size());
    const float iw=text_width(frame,15,index);
    const float unit=spacious ? 3.f : 2.f;
    const float center=x+6*unit, horizon=top+(header-4)/2.f;
    if(winter) draw_winter_header(frame,left,top,width,header-4,spacious,{right-iw-38,horizon-12,iw+44,24,0,Hit::Drag,0});
    constexpr int slices[]={5,9,11,12,11};
    if(winter && can_draw_lines(frame)) draw_snowflake(frame,center,horizon+(spacious ? 3.f : 1.f),spacious ? 15.f : 10.f,shell);
    else for(int i=0;i<5;++i) {
        float length=slices[i]*unit;
        frame->draw_rect(center-length/2,horizon+(i-2)*unit*1.5f,length,unit,i<3?coral:lagoon);
    }
    targets.push_back({left,top,width,header-4,0,Hit::Drag,0});
    targets.push_back({right-22,top,32,header,0,Hit::Close,0});
    draw_text(frame,right-15,horizon-10,18,shell,"×");
    const float titleX=center+8*unit, titleSize=spacious ? 32.f : 21.f;
    // Search box from right after the title to the counter, in the header's own colors.
    const float boxRight=right-iw-44, boxH=spacious ? 30.f : 22.f, searchSize=spacious ? 15.f : 13.f;
    const float boxX=std::floor((std::min)(titleX+text_width(frame,titleSize,title)+18.f,boxRight-(spacious ? 110.f : 96.f)));
    const float boxW=boxRight-boxX, boxY=std::floor(horizon-boxH/2);
    targets.push_back({boxX,boxY,boxW,boxH,0,Hit::Search,0});
    const bool boxHot=search_focused || Hit{boxX,boxY,boxW,boxH,0,Hit::Search,0}.contains(pointer_x,pointer_y);
    frame->draw_rect(boxX,boxY,boxW,boxH,with_opacity(boxHot ? tint(0x0E2029FF) : tint(0x112630FF),opacity));
    frame->draw_rect(boxX,boxY+boxH-(search_focused ? 2.f : 1.f),boxW,search_focused ? 2.f : 1.f,
        search_focused ? lagoon : with_opacity(tint(0x78D5CC66),100));
    // A small lens and handle drawn from rectangles.
    const float lens=spacious ? 9.f : 7.f, lx=boxX+9, ly=std::floor(boxY+(boxH-lens)/2-1);
    const uint32_t iconInk=search_focused || !search_query.empty() ? lagoon : tint(0x78D5CC99);
    frame->draw_rect(lx+1,ly,lens-2,1.5f,iconInk);
    frame->draw_rect(lx+1,ly+lens-1.5f,lens-2,1.5f,iconInk);
    frame->draw_rect(lx,ly+1,1.5f,lens-2,iconInk);
    frame->draw_rect(lx+lens-1.5f,ly+1,1.5f,lens-2,iconInk);
    frame->draw_rect(lx+lens-1,ly+lens-1,2,2,iconInk);
    frame->draw_rect(lx+lens+0.5f,ly+lens+0.5f,2,2,iconInk);
    const float textX=lx+lens+9, textRoom=boxX+boxW-8-textX;
    if(search_query.empty() && !search_focused) {
        draw_text(frame,textX,boxY+(boxH-searchSize)/2-1,searchSize,tint(0x78D5CC99),
            fit(std::string(translate("Özellik veya yer ara"))+"  Ctrl+F",searchSize,textRoom).c_str());
    } else {
        std::string shown=search_query;
        while(!shown.empty() && text_width(frame,searchSize,shown.c_str())>textRoom-4) {
            size_t cut=1;
            while(cut<shown.size() && (static_cast<unsigned char>(shown[cut])&0xc0)==0x80) ++cut;
            shown.erase(0,cut);
        }
        draw_text(frame,textX,boxY+(boxH-searchSize)/2-1,searchSize,shell,shown.c_str());
        search_blink=std::fmod(search_blink+frame->delta_seconds,1.0f);
        if(search_focused && search_blink<0.55f) {
            const float caretX=textX+text_width(frame,searchSize,shown.c_str())+1;
            frame->draw_rect(caretX,boxY+5,1.5f,boxH-10,shell);
        }
    }
    draw_text(frame,titleX,horizon-titleSize/2,titleSize,shell,fit(title,titleSize,boxX-titleX-12).c_str());
    draw_text(frame,right-iw-32,horizon-8,15,lagoon,index);
    float y=top+header;
    for(size_t s=0;s<begin;++s) {
        const auto& strip=items[rows[s].item].callbacks;
        const float inset=s ? 24.f : 5.f; // the second strip sits indented under the first
        const float cell=(width-2*inset)/strip.tab_count;
        for(uint32_t t=0;t<strip.tab_count;++t) {
            const float tx=left+inset+t*cell;
            Hit hit{tx,y,cell,stripHeight,rows[s].item,Hit::Tab,static_cast<int>(t)};
            targets.push_back(hit);
            const bool active=*strip.active_tab==static_cast<int>(t);
            frame->draw_rect(tx,y,cell-2,stripHeight-4,active ? with_opacity(s ? tint(0x1F4450FF) : tint(0x28535EFF),opacity) : (hit.contains(pointer_x,pointer_y) ? headerBg : with_opacity(tint(0x172E39FF),opacity)));
            if(active)frame->draw_rect(tx,y+stripHeight-6,cell-2,2,selected==s ? coral : lagoon);
            float size=spacious ? (s ? 15.f : 16.f) : 13.f;
            const char* name=translate(strip.tab_names[t]);
            const float measured=text_width(frame,size,name);
            if(measured>cell-6)size*= (cell-6)/measured;
            draw_text(frame,tx+(cell-text_width(frame,size,name))/2,y+(stripHeight-4-size)/2,size,active ? shell : lagoon,name);
        }
        y+=stripHeight;
    }
    for(size_t i=first;i<first+count;++i) {
        const bool mark=i==selected;
        Hit rowHit{left+5,y-2,width-10,rowPitch+(mark ? extra : 0),rows[i].item,Hit::Activate,0};
        targets.push_back(rowHit);
        const bool experimental=items[rows[i].item].callbacks.experimental!=0;
        if(!mark && (experimental || rowHit.contains(pointer_x,pointer_y)))
            frame->draw_rect(rowHit.x,rowHit.y,rowHit.w,rowHit.h-1,!experimental ? headerBg :
                with_opacity(rowHit.contains(pointer_x,pointer_y) ? 0x5C3A63FF : 0x43294EFF,opacity));
        if(mark) {
            frame->draw_rect(left+5,y-2,width-10,rowPitch+extra-1,with_opacity(experimental ? 0x74457CFF : tint(0x234953FF),opacity));
            frame->draw_rect(left+5,y-2,3,rowPitch+extra-1,coral);
        }
        const auto label=translate(items[rows[i].item].label.c_str());
        const float label_width=text_width(frame,name_size,label);
        const bool adjustable=items[rows[i].item].callbacks.on_adjust!=nullptr;
        const float rowRoom=room-(adjustable ? 54.f : 0.f);
        const float valueRight=x+rowRoom;
        if(adjustable) {
            for(int dir : {-1,1}) {
                const float bx=right-(dir<0 ? 48.f : 23.f);
                Hit button{bx,y-2,23,rowPitch,rows[i].item,Hit::Adjust,dir};
                targets.push_back(button);
                frame->draw_rect(bx,y,23,rowPitch-5,button.contains(pointer_x,pointer_y) ? with_opacity(tint(0x366270FF),opacity) : headerBg);
                draw_text(frame,bx+6,y+(rowPitch-19)/2,15,lagoon,dir<0 ? "−" : "+");
            }
        }
        const float value_room=rowRoom-(std::min)(label_width,room*.38f)-14;
        const bool stacked=mark && !lines.empty();
        const auto val=stacked ? std::string{} : fit(rows[i].value,value_size,value_room);
        const float vw=text_width(frame,value_size,val.c_str());
        const auto name=fit(label,name_size,vw ? rowRoom-vw-14 : rowRoom);
        draw_text(frame,x,y+rowGap/2,name_size,mark ? shell : 0xDCE8EBFF,name.c_str());
        if(experimental) {
            // The tag goes between the name and the value, where there is room for it.
            const char* tag=translate("DENEYSEL");
            const float tagSize=spacious ? 12.f : 10.f, tagWidth=text_width(frame,tagSize,tag);
            const float tagX=x+text_width(frame,name_size,name.c_str())+10;
            if(tagX+tagWidth<=x+rowRoom-(vw ? vw+14 : 0.f))
                draw_text(frame,tagX,y+rowGap/2+(name_size-tagSize)/2+1,tagSize,0xF0ABFCFF,tag);
        }
        if(!val.empty())draw_text(frame,valueRight-vw,y+rowGap/2,value_size,lagoon,val.c_str());
        if(stacked) {
            for(size_t n=0;n<lines.size();++n) {
                const float lw=text_width(frame,value_size,lines[n].c_str());
                draw_text(frame,valueRight-lw,y+rowGap/2+step+n*line_height,value_size,lagoon,lines[n].c_str());
            }
        }
        if(mark && text_box) {
            const Item& owner_item=items[rows[i].item];
            const bool focused=text_item==rows[i].item;
            const float bx=x+4, bw=right-x-8, bh=text_box_height-8;
            const float by=y+rowGap/2+step+lines.size()*line_height;
            const Hit box{bx,by,bw,bh,rows[i].item,Hit::RowText,0};
            targets.push_back(box);
            const bool hot=focused || box.contains(pointer_x,pointer_y);
            frame->draw_rect(bx,by,bw,bh,with_opacity(hot ? tint(0x0E2029FF) : tint(0x112630FF),(std::max)(opacity,60)));
            frame->draw_rect(bx,by+bh-(focused ? 2.f : 1.f),bw,focused ? 2.f : 1.f,focused ? lagoon : tint(0x78D5CC66));
            const float ts=spacious ? 16.f : 13.f;
            const float tx=bx+10, ty=by+(bh-ts)/2-1;
            if(owner_item.text.empty() && !focused) {
                const char* hint=owner_item.text_hint.empty() ? translate("Ara") : translate(owner_item.text_hint.c_str());
                draw_text(frame,tx,ty,ts,0x9FB4BAFF,fit(std::string(hint)+"  (Ctrl+F)",ts,bw-20).c_str());
            } else {
                std::string shown=owner_item.text;
                while(!shown.empty() && text_width(frame,ts,shown.c_str())>bw-28) {
                    size_t cut=1;
                    while(cut<shown.size() && (static_cast<unsigned char>(shown[cut])&0xc0)==0x80) ++cut;
                    shown.erase(0,cut);
                }
                draw_text(frame,tx,ty,ts,shell,shown.c_str());
                if(focused && text_blink<0.55f)
                    frame->draw_rect(tx+text_width(frame,ts,shown.c_str())+2,ty+1,2,ts,lagoon);
            }
        }
        if(mark) y+=extra;
        y+=rowPitch;
    }
    if(count && count < rows.size()-begin) {
        const float track=count*rowPitch+extra-3;
        const float thumb=track*count/(rows.size()-begin);
        frame->draw_rect(left+width-3,top+header+tabsHeight+(first-begin)*(track-thumb)/(rows.size()-begin-count),2,thumb,lagoon);
    }
    const float footer=top+panel_h-footerHeight;
    frame->draw_rect(left,footer,width,footerHeight,with_opacity(tint(0x172E39FF),opacity));
    y=footer+(portrait ? 8.f : 3.f);
    if(warns) {
        if(selected>=begin && items[current.item].callbacks.experimental) {
            const char* warning=translate("DENEYSEL! ÇALIŞMAYABİLİR");
            const float measured=text_width(frame,warningSize,warning);
            const float size=measured>room ? warningSize*room/measured : warningSize;
            draw_text(frame,x,y,size,0xFF3B30FF,warning);
        }
        y+=warningHeight;
    }
    if(details) {
        std::string rest=description;
        auto firstLine=fit(rest,15,room);
        if(portrait && firstLine!=rest && firstLine.size()>3) {
            size_t split=firstLine.rfind(' ',firstLine.size()-3);
            if(split!=std::string::npos && split>0) {
                draw_text(frame,x,y,15,0xCBD5E1FF,rest.substr(0,split).c_str());
                rest.erase(0,split+1);y+=18;
            }
        }
        draw_text(frame,x,y,15,0xCBD5E1FF,fit(rest,15,room).c_str());y+=20;
    }
    if(status!="Hazır" || !details) {
        draw_text(frame,x,y,14,tone_color(status_tone),fit(translate(status.c_str()),14,room).c_str());y+=18;
    }
    for(size_t i=0;i<info_count;++i){
        draw_text(frame,x,y,14,0xA7B0C0FF,fit(info_lines[i],14,room).c_str());y+=18;
    }
    if(details) {
        const auto shortcut=[&](ControlIndex i){return key_name(preferences.key(i));};
        const auto keys=shortcut(PreviousTab)+"/"+shortcut(NextTab)+" "+translate("Sekme")+"   "+
            shortcut(Up)+"/"+shortcut(Down)+" "+translate("Seç")+"   "+
            shortcut(Left)+"/"+shortcut(Right)+" "+translate("Ayarla")+"   "+shortcut(Activate)+" "+translate("Uygula");
        draw_text(frame,x,top+panel_h-20,14,0xA7B0C0FF,fit(keys,14,room).c_str());
    }
    dropdown_bounds={};
    if(search_query.empty()) return;
    // The search list hangs under the box, over the rows: matching rows with their page on the right,
    // then each source's answers with an icon, the name and a detail line.
    const float ddX=std::floor((std::max)(left+pad,(std::min)(boxX,right-(spacious ? 420.f : 300.f))));
    const float ddW=right-ddX, ddTop=boxY+boxH+4;
    const float ddLimit=top+panel_h-8-ddTop;
    const float headH=spacious ? 28.f : 22.f, featureH=spacious ? 34.f : 26.f, answerH=spacious ? 48.f : 36.f;
    const auto group_start=[&](size_t k) {
        return k==0 || suggestions[k].kind!=suggestions[k-1].kind ||
            (suggestions[k].kind==Suggestion::Answer && suggestions[k].source!=suggestions[k-1].source);
    };
    const auto entry_height=[&](size_t k) {
        return (group_start(k) ? headH : 0.f)+(suggestions[k].kind==Suggestion::Feature ? featureH : answerH);
    };
    const size_t n=suggestions.size();
    const auto last_visible=[&](size_t from) {
        float used=8.f;
        size_t k=from;
        while(k<n && used+entry_height(k)<=ddLimit) used+=entry_height(k++);
        return k>from ? k-1 : from;
    };
    if(n) {
        suggestion_selected=(std::min)(suggestion_selected,n-1);
        size_t last_first=n-1;
        for(float used=8.f;last_first>0 && used+entry_height(last_first)+entry_height(last_first-1)<=ddLimit;--last_first) used+=entry_height(last_first);
        if(suggestion_scroll) {
            const ptrdiff_t moved=static_cast<ptrdiff_t>(suggestion_first)+suggestion_scroll;
            suggestion_first=static_cast<size_t>(std::clamp<ptrdiff_t>(moved,0,static_cast<ptrdiff_t>(last_first)));
            suggestion_selected=std::clamp(suggestion_selected,suggestion_first,last_visible(suggestion_first));
        } else {
            if(suggestion_selected<suggestion_first) suggestion_first=suggestion_selected;
            while(suggestion_first<suggestion_selected && last_visible(suggestion_first)<suggestion_selected) ++suggestion_first;
        }
        suggestion_first=(std::min)(suggestion_first,last_first);
    }
    suggestion_scroll=0;
    const size_t shown_last=n ? last_visible(suggestion_first) : 0;
    float ddH=8.f;
    if(n) for(size_t k=suggestion_first;k<=shown_last;++k) ddH+=entry_height(k);
    else ddH+=featureH;
    ddH=(std::min)(ddH,(std::max)(featureH,ddLimit));
    dropdown_bounds={ddX,ddTop,ddW,ddH};
    targets.push_back({ddX,ddTop,ddW,ddH,0,Hit::Dropdown,0});
    frame->draw_rect(ddX-1,ddTop-1,ddW+2,ddH+2,with_opacity(tint(0x2B5560FF),(std::max)(opacity,90)));
    frame->draw_rect(ddX,ddTop,ddW,ddH,with_opacity(tint(0x0D1B24FF),(std::max)(opacity,94)));
    const float ix=ddX+12, iright=ddX+ddW-12;
    float yy=ddTop+4;
    if(!n) {
        draw_text(frame,ix,yy+(featureH-15)/2,15,tint(0x8FC9C4FF),translate("Sonuç yok"));
        return;
    }
    const float tagSize=spacious ? 13.f : 11.f, labelSize=spacious ? 17.f : 14.f, detailSize=spacious ? 13.f : 11.f;
    for(size_t k=suggestion_first;k<=shown_last;++k) {
        const auto& sug=suggestions[k];
        if(group_start(k)) {
            const char* heading=sug.kind==Suggestion::Feature ? translate("Özellikler") :
                translate(search_sources[sug.source].title.c_str());
            if(k) frame->draw_rect(ddX+8,yy+2,ddW-16,1,tint(0x2B556099));
            draw_text(frame,ix,yy+(headH-tagSize)/2,tagSize,tint(0xFFAB88FF),heading);
            yy+=headH;
        }
        const float rh=sug.kind==Suggestion::Feature ? featureH : answerH;
        const Hit hit{ddX+2,yy,ddW-4,rh,k,Hit::Suggest,0};
        targets.push_back(hit);
        const bool mark=k==suggestion_selected;
        if(mark) {
            frame->draw_rect(ddX+2,yy,ddW-4,rh-2,tint(0x234953FF));
            frame->draw_rect(ddX+2,yy,3,rh-2,coral);
        } else if(hit.contains(pointer_x,pointer_y)) frame->draw_rect(ddX+2,yy,ddW-4,rh-2,tint(0x172E39FF));
        if(sug.kind==Suggestion::Feature) {
            const Item& item=items[sug.item];
            const std::string tag=item.section.empty() ? std::string{} : translate(item.section.c_str());
            const float tw=tag.empty() ? 0.f : text_width(frame,tagSize,tag.c_str())+12.f;
            if(!tag.empty()) {
                const float th=tagSize+6.f, ty=yy+(rh-2-th)/2;
                frame->draw_rect(iright-tw,ty,tw,th,mark ? tint(0x2E6470FF) : tint(0x1C3A46FF));
                draw_text(frame,iright-tw+6.f,ty+2.f,tagSize,mark ? tint(0xF5D7A8FF) : tint(0x8FC9C4FF),tag.c_str());
            }
            draw_text(frame,ix+4,yy+(rh-2-labelSize)/2-1,labelSize,mark ? shell : 0xDCE8EBFF,
                fit(translate(item.label.c_str()),labelSize,iright-tw-14-ix).c_str());
        } else {
            const float iconSize=spacious ? 24.f : 18.f, box=iconSize+10.f;
            const float bx=ix+2, by=yy+(rh-2-box)/2;
            frame->draw_rect(bx,by,box,box,mark ? tint(0x2E6470FF) : tint(0x16303BFF));
            draw_icon(frame,sug.entry.icon,bx+5,by+5,iconSize,mark ? coral : lagoon);
            const float tx=bx+box+10, troom=iright-tx;
            const float gap=(rh-2-labelSize-detailSize-3)/2;
            draw_text(frame,tx,yy+gap-1,labelSize,mark ? shell : 0xDCE8EBFF,fit(sug.entry.label,labelSize,troom).c_str());
            draw_text(frame,tx,yy+gap+labelSize+2,detailSize,mark ? tint(0xF5D7A8FF) : tint(0x8FC9C4FF),fit(sug.entry.detail,detailSize,troom).c_str());
        }
        yy+=rh;
    }
    if(suggestion_first>0 || shown_last+1<n) {
        const float track=ddH-8, thumb=(std::max)(12.f,track*(shown_last+1-suggestion_first)/n);
        frame->draw_rect(ddX+ddW-3,ddTop+4+(track-thumb)*suggestion_first/(std::max<size_t>)(1,n-(shown_last+1-suggestion_first)),2,thumb,lagoon);
    }
}

int VICTORY_MOD_CALL api_add_item(const victory_menu_item* item) {
    constexpr size_t required = offsetof(victory_menu_item, label) + sizeof(item->label);
    if (!item || item->struct_size < required || !item->label || !current_owner) {
        return 0;
    }
    Item added;
    added.owner = current_owner;
    added.label = item->label;
    // Only the part of the struct the mod knows about; later fields stay null.
    std::memcpy(&added.callbacks, item, (std::min)(static_cast<size_t>(item->struct_size), sizeof(added.callbacks)));
    added.description = added.callbacks.description ? added.callbacks.description : "";
    added.binding_id = added.callbacks.binding_id ? added.callbacks.binding_id : "";
    added.section = added.callbacks.section ? added.callbacks.section : "";
    added.text_hint = added.callbacks.text_hint ? added.callbacks.text_hint : "";
    added.callbacks.text_hint = nullptr;
    added.callbacks.section = nullptr;
    added.callbacks.label = nullptr; // the copies above are the ones used
    added.callbacks.description = nullptr;
    added.callbacks.binding_id = nullptr;
    added.owner_name = current_name;
    items.push_back(std::move(added));
    recount_owners();
    ++generation;
    return 1;
}

int VICTORY_MOD_CALL api_add_search_source(const victory_search_source* source) {
    constexpr size_t required = offsetof(victory_search_source, activate) + sizeof(source->activate);
    if (!source || source->struct_size < required || !source->find || !source->activate || !current_owner) {
        return 0;
    }
    SearchSource added;
    added.owner = current_owner;
    added.title = source->title ? source->title : "";
    std::memcpy(&added.callbacks, source, (std::min)(static_cast<size_t>(source->struct_size), sizeof(added.callbacks)));
    added.callbacks.title = nullptr;
    search_sources.push_back(std::move(added));
    ++generation;
    return 1;
}

int VICTORY_MOD_CALL api_add_info(void(VICTORY_MOD_CALL* text)(void* user, char* out, size_t size), void* user) {
    if (!text || !current_owner) {
        return 0;
    }
    infos.push_back({current_owner, text, user});
    ++generation;
    return 1;
}

void VICTORY_MOD_CALL api_set_status(victory_menu_tone tone, const char* text) {
    status = text ? text : "";
    status_tone = tone;
    status_age = 0.0f;
    host::trace("event=status tone=" + std::to_string(tone) + " text=" + status);
    host::log(tone == VICTORY_MENU_BAD ? VICTORY_MOD_LOG_WARNING : VICTORY_MOD_LOG_INFO,
        ((current_name.empty() ? std::string("Menü") : current_name) + ": " + status).c_str());
}

void VICTORY_MOD_CALL api_notify(victory_menu_tone tone, const char* text) {
    notify(tone, text);
}

int VICTORY_MOD_CALL api_is_open() {
    return open ? 1 : 0;
}

struct SettingRow {
    void* owner;
    const int* current_page;
    int settings_page;
    std::string id;
    int section; // -1: the section strip itself, else the settings_sections index
};
// The Settings page is split in two sections, chosen on a strip under the categories.
constexpr const char* settings_sections[]={"Genel ayarlar","Kısayollar"};
enum SettingsSection { GeneralSettings, ShortcutSettings };
int settings_section=GeneralSettings;
std::list<SettingRow> setting_rows;
bool settings_visible() {
    return std::ranges::any_of(setting_rows,[](const SettingRow& row){return *row.current_page==row.settings_page;});
}
int VICTORY_MOD_CALL setting_visible(void* user) {
    const auto& row=*static_cast<SettingRow*>(user);
    return *row.current_page==row.settings_page && (row.section<0 || row.section==settings_section);
}
void VICTORY_MOD_CALL section_adjust(void*,int direction,int,int) {
    constexpr int count=static_cast<int>(std::size(settings_sections));
    settings_section=((settings_section+direction)%count+count)%count;
    capture_binding.clear();
}
void VICTORY_MOD_CALL section_next(void* user) { section_adjust(user,1,0,0); }
bool speed_setting(std::string_view id) { return id=="noclip_speed" || id=="freecam_speed"; }
int& speed_of(Preferences& prefs,std::string_view id) { return id=="noclip_speed" ? prefs.noclip_speed : prefs.freecam_speed; }
void save_preferences(Preferences next) {
    if(save(file(),next)) {
        preferences=std::move(next);
        publish_preferences();
    } else api_set_status(VICTORY_MENU_BAD,translate("Ayarlar kaydedilemedi"));
}
void VICTORY_MOD_CALL setting_activate(void* user) {
    const auto& row=*static_cast<SettingRow*>(user);
    if(const int which=choice_index(row.id); which>=0) {
        auto next=preferences;
        auto& value=next.choice[static_cast<size_t>(which)];
        value=(value+1)%choices[which].count;
        save_preferences(std::move(next));
        return;
    }
    if(row.id=="language") {
        auto next=preferences;
        next.language=(next.language+1)%LanguageCount;
        status="Hazır";
        save_preferences(std::move(next));
    } else if(row.id=="opacity") {
        auto next=preferences;
        next.transparency=next.transparency>=100 ? 0 : next.transparency+10;
        save_preferences(std::move(next));
    } else if(row.id=="close_on_outside") {
        auto next=preferences;
        next.close_on_outside_click=!next.close_on_outside_click;
        save_preferences(std::move(next));
    } else if(row.id=="version_display") {
        auto next=preferences;
        const int mode=(static_cast<int>(next.version_display)+1)%4;
        next.version_display=static_cast<VersionDisplay>(mode);
        save_preferences(std::move(next));
    } else if(row.id=="spam_protection") {
        auto next=preferences;
        next.spam_protection=!next.spam_protection;
        save_preferences(std::move(next));
    } else if(row.id=="discord_presence") {
        auto next=preferences;
        next.discord_presence=!next.discord_presence;
        save_preferences(std::move(next));
    } else if(speed_setting(row.id)) {
        auto next=preferences;
        auto& speed=speed_of(next,row.id);
        speed=speed>=max_speed ? 5 : (std::min)(max_speed,speed+5);
        save_preferences(std::move(next));
    } else if(row.id=="auto_update") {
        auto next=preferences;
        next.auto_update=!next.auto_update;
        save_preferences(std::move(next));
    } else if(row.id=="update") {
        if(request_update) request_update();
    } else if(row.id=="reset") {
        save_preferences(preferences.options_only());
    } else {
        capture_binding=row.id;
        capture_armed=false;
        status="Bir tuşa veya kol düğmesine bas. Esc iptal eder, Backspace veya Delete işlem kısayolunu kaldırır.";
        status_tone=VICTORY_MENU_INFO;
        status_age=0;
    }
}
void VICTORY_MOD_CALL setting_adjust(void* user,int direction,int,int repeat) {
    const auto& row=*static_cast<SettingRow*>(user);
    if(row.id=="opacity") {
        auto next=preferences;
        next.transparency=std::clamp(next.transparency+direction*10,0,100);
        if(next.transparency!=preferences.transparency) save_preferences(std::move(next));
        return;
    }
    if(row.id=="language" || choice_index(row.id)>=0) {
        if(repeat) return;
        auto next=preferences;
        const int which=choice_index(row.id);
        int& value=which<0 ? next.language : next.choice[static_cast<size_t>(which)];
        const int count=which<0 ? static_cast<int>(LanguageCount) : choices[which].count;
        value=(value+(direction<0 ? count-1 : 1))%count;
        if(which<0) status="Hazır";
        save_preferences(std::move(next));
        return;
    }
    if(speed_setting(row.id)) {
        auto next=preferences;
        auto& speed=speed_of(next,row.id);
        // Steps of 5 from 5 up; 1 is the slowest.
        speed=direction>0 ? (speed<5 ? 5 : speed+5) : (speed<=5 ? 1 : speed-5);
        speed=std::clamp(speed,min_speed,max_speed);
        if(speed!=speed_of(preferences,row.id)) save_preferences(std::move(next));
        return;
    }
    if(row.id=="version_display") {
        if(repeat) return;
        auto next=preferences;
        const int step=direction<0 ? 3 : 1;
        next.version_display=static_cast<VersionDisplay>((static_cast<int>(next.version_display)+step)%4);
        save_preferences(std::move(next));
        return;
    }
    if(!repeat) setting_activate(user);
}
void VICTORY_MOD_CALL setting_value(void* user,char* out,size_t n) {
    const auto& row=*static_cast<SettingRow*>(user);
    if(row.id=="language") {
        std::snprintf(out,n,"< %s >",language_names[preferences.language]);
    } else if(const int which=choice_index(row.id); which>=0) {
        std::snprintf(out,n,"< %s >",translate(choices[which].names[preferences.choice[static_cast<size_t>(which)]]));
    } else if(row.id=="opacity") {
        std::snprintf(out,n,"< %d%% >",preferences.transparency);
    } else if(row.id=="close_on_outside") {
        std::snprintf(out,n,"%s",translate(preferences.close_on_outside_click ? "Açık" : "Kapalı"));
    } else if(row.id=="version_display") {
        const char* mode="Sadece açılışta";
        if(preferences.version_display==VersionDisplay::HideVersionAfterLoad) mode="Sürümü açılışta gizle";
        else if(preferences.version_display==VersionDisplay::Always) mode="Her zaman";
        else if(preferences.version_display==VersionDisplay::Off) mode="Kapalı";
        std::snprintf(out,n,"%s",translate(mode));
    } else if(row.id=="spam_protection") {
        std::snprintf(out,n,"%s",translate(preferences.spam_protection ? "Açık" : "Kapalı"));
    } else if(row.id=="discord_presence") {
        std::snprintf(out,n,"%s",translate(preferences.discord_presence ? "Açık" : "Kapalı"));
    } else if(speed_setting(row.id)) {
        std::snprintf(out,n,"< %d m/s >",speed_of(preferences,row.id));
    } else if(row.id=="auto_update") {
        std::snprintf(out,n,"%s",translate(preferences.auto_update ? "Açık" : "Kapalı"));
    } else {
        const auto name=row.id==capture_binding ? std::string(translate("Tuş bekleniyor")) : key_name(preferences.key(row.id));
        std::snprintf(out,n,"%s",name.c_str());
    }
}
void VICTORY_MOD_CALL api_add_settings(const int* current_page,int settings_page) {
    if(!current_owner || !current_page || std::ranges::any_of(setting_rows,[](const SettingRow& row){return row.owner==current_owner;})) return;
    if(!preferences_loaded) { preferences=load(file()); preferences_loaded=true; publish_preferences(); }
    std::vector<std::pair<std::string,std::string>> actions;
    for(const auto& item : items)
        if(item.owner==current_owner && item.callbacks.on_activate && !item.binding_id.empty())
            actions.emplace_back(item.binding_id,item.label);
    int section=GeneralSettings;
    const auto add=[&](const char* label,std::string id,const char* description) {
        setting_rows.push_back({current_owner,current_page,settings_page,std::move(id),section});
        auto& row=setting_rows.back();
        victory_menu_item item{};
        item.struct_size=sizeof(item);
        item.label=label; item.description=description; item.user=&row;
        item.section=settings_sections[section];
        item.visible=setting_visible; item.on_activate=setting_activate;
        if(row.id!="reset" && row.id!="update") item.value=setting_value;
        if(row.id=="language" || row.id=="opacity" || row.id=="close_on_outside" || row.id=="version_display" || row.id=="spam_protection" ||
            row.id=="discord_presence" || row.id=="auto_update" || speed_setting(row.id) || choice_index(row.id)>=0) item.on_adjust=setting_adjust;
        // New in this release. The theme only changes colours.
        item.experimental=(choice_index(row.id)>=0 && row.id!="menu_theme") || row.id=="menu.toggle_pad";
        api_add_item(&item);
    };
    {
        setting_rows.push_back({current_owner,current_page,settings_page,"settings.section",-1});
        victory_menu_item strip{};
        strip.struct_size=sizeof(strip);
        strip.label="Ayar bölümü";
        strip.description="Sağ/sol ile genel ayarlar ve kısayollar arasında geçiş yapar.";
        strip.user=&setting_rows.back();
        strip.visible=setting_visible; strip.on_activate=section_next; strip.on_adjust=section_adjust;
        strip.tab_names=settings_sections;
        strip.tab_count=static_cast<uint32_t>(std::size(settings_sections));
        strip.active_tab=&settings_section;
        api_add_item(&strip);
    }
    add("Dil","language","Menünün dilini seçer.");
    add("Menü saydamlığı","opacity","Menü arka planının saydamlığını ayarlar.");
    add("Dışarı tıklayınca kapat","close_on_outside","Menü dışına tıklandığında trainer penceresini kapatır.");
    add("Sol alt bilgi yazısı","version_display","Menü kapalıyken sol alttaki mod menüsü ve sürüm yazısının görünümünü seçer.");
    add("Spam koruması","spam_protection","Kapalıyken ışınlanma beklemesini ve aynı özelliğin art arda spamlama engelini kaldırır.");
    add("Discord durumu","discord_presence","Discord profilinde Grand Theft Auto VI ve Modded yazısını gösterir.");
    add("No clip hızı","noclip_speed","No clip uçuş hızı. Shift basılıyken üç katına çıkar; açıkken fare tekerleğiyle de değişir.");
    add("Free cam hızı","freecam_speed","Free cam hareket hızı. Shift basılıyken üç katına çıkar; açıkken fare tekerleğiyle de değişir.");
    for(const auto& choice : choices) add(choice.label,choice.id,choice.description);
    if(request_update) {
        add("Otomatik güncelleme","auto_update","Açıkken trainer yeni sürümleri kendisi arar ve indirir. Kapalıyken yalnızca Güncellemeyi indir ile güncellenir.");
        add("Güncellemeyi indir","update","Yeni sürüm varsa indirir. Kurulum oyun kapandıktan sonra yapılır.");
    }
    section=ShortcutSettings;
    add("Tuşları sıfırla","reset","Menü tuşlarını varsayılana döndürür ve işlem kısayollarını kaldırır.");
    for(auto control : controls) add(control.label,control.id,"Seç ve yeni tuşa bas. Ctrl/Shift/Alt ile veya kolda iki düğme birlikte de olur.");
    for(const auto& [id,label] : actions) add(label.c_str(),id,"Seç ve yeni tuşa bas. Kısayol seçili değeri uygular. Ctrl/Shift/Alt ile veya kolda iki düğme birlikte de olur.");
}

void capture_key(const victory_mod_frame* frame) {
    // The frame that opened the capture is skipped (its Enter or click). Waiting for every key to be
    // released instead never ended on machines that report a key as held all the time, so only new
    // presses count: a key already held when the capture opened is not taken.
    static unsigned pad_first=0; // a pad button pressed alone so far: another one while it is held makes a combination
    if(!capture_armed) { capture_armed=true; pad_first=0; return; }
    const auto keep=[](unsigned encoded) {
        auto next=preferences;
        if(!next.set(capture_binding,encoded)) {
            api_set_status(VICTORY_MENU_BAD,translate("Bu tuş zaten atanmış"));
            return;
        }
        capture_binding.clear();
        status="Hazır";
        save_preferences(std::move(next));
    };
    for(unsigned key=PadFirst;key<=PadLast;++key) {
        if(!frame->key_pressed(key)) continue;
        if(pad_first && pad_first!=key && frame->key_down(pad_first)) {
            const unsigned held=std::exchange(pad_first,0u);
            keep(pad_combo(held,key));
            return;
        }
        pad_first=key;
    }
    if(pad_first) {
        if(!frame->key_down(pad_first)) keep(std::exchange(pad_first,0u)); // let go: that button alone
        return;
    }
    for(unsigned key=1;key<255;++key) {
        if(!frame->key_pressed(key)) continue;
        const bool removable = capture_binding.starts_with("action.") || capture_binding=="menu.toggle_pad";
        if(key==VK_ESCAPE) { capture_binding.clear(); status="Hazır"; return; }
        // Shift, Ctrl and Alt start a combination (Ctrl + F3): pressing one first must not end the
        // capture. Only "Büyük adım", a modifier itself by default, takes them alone.
        const bool modifier=key==VK_SHIFT || key==VK_CONTROL || key==VK_MENU;
        if(modifier && capture_binding!="menu.large_step") continue;
        const bool remove=(key==VK_BACK || key==VK_DELETE) && removable;
        if(!remove && !allowed(key)) continue;
        unsigned mods = 0;
        if(frame->key_down(VK_CONTROL)) mods |= ModCtrl;
        if(frame->key_down(VK_SHIFT)) mods |= ModShift;
        if(frame->key_down(VK_MENU)) mods |= ModAlt;
        const unsigned encoded = remove ? 0 : (modifier ? key : (mods | key)); // a lone modifier has no modifier of its own
        keep(encoded);
        return;
    }
}

int VICTORY_MOD_CALL api_spam_protection_enabled() {
    return preferences.spam_protection ? 1 : 0;
}

int VICTORY_MOD_CALL api_setting_number(const char* id) {
    if(!id) return 0;
    if(!preferences_loaded) { preferences=load(file()); preferences_loaded=true; publish_preferences(); }
    if(const int which=choice_index(id); which>=0) return preferences.choice[static_cast<size_t>(which)];
    return speed_setting(id) ? speed_of(preferences,id) : 0;
}

int VICTORY_MOD_CALL api_set_setting_number(const char* id,int value) {
    if(!id || !speed_setting(id)) return 0;
    if(!preferences_loaded) { preferences=load(file()); preferences_loaded=true; publish_preferences(); }
    value=std::clamp(value,menu_preferences::min_speed,menu_preferences::max_speed);
    if(speed_of(preferences,id)!=value) {
        auto next=preferences;
        speed_of(next,id)=value;
        save_preferences(std::move(next));
    }
    return speed_of(preferences,id);
}

void VICTORY_MOD_CALL api_set_progress(const char* text, uint64_t done, uint64_t total) {
    if (!current_owner) return;
    const auto mine = std::ranges::find(progress_bars, current_owner, &Progress::owner);
    if (!text || !*text) {
        if (mine != progress_bars.end()) progress_bars.erase(mine);
    } else if (mine == progress_bars.end()) {
        progress_bars.push_back({current_owner, text, done, total});
    } else {
        mine->text = text;
        mine->done = done;
        mine->total = total;
    }
}

const victory_menu_api menu_api = {
    sizeof(victory_menu_api),
    api_add_item,
    api_add_info,
    api_set_status,
    api_notify,
    api_is_open,
    translate,
    api_add_settings,
    api_spam_protection_enabled,
    api_setting_number,
    api_add_search_source,
    api_set_setting_number,
    api_set_progress,
};

} // namespace

bool discord_presence_enabled() {
    int state=discord_presence_state.load();
    if(state<0) {
        // The trainer has not loaded the settings yet: read the saved choice directly.
        int expected=-1;
        discord_presence_state.compare_exchange_strong(expected,load(file()).discord_presence ? 1 : 0);
        state=discord_presence_state.load();
    }
    return state!=0;
}

void set_current(void* owner, const char* name) {
    current_owner = owner;
    current_name = owner && name ? name : "";
}

void remove_owner(void* owner) {
    text_item=text_candidate=no_text_box; // item indexes move
    std::erase_if(items, [owner](const Item& item) { return item.owner == owner; });
    std::erase_if(setting_rows,[owner](const SettingRow& row){return row.owner==owner;});
    capture_binding.clear();
    std::erase_if(progress_bars, [owner](const Progress& progress) { return progress.owner == owner; });
    std::erase_if(infos, [owner](const Info& info) { return info.owner == owner; });
    std::erase_if(search_sources, [owner](const SearchSource& source) { return source.owner == owner; });
    suggestions.clear();
    if (items.empty()) {
        open = false;
    }
    recount_owners();
    selected = 0;
    ++generation;
}

void notify(victory_menu_tone tone, const char* text) {
    if (!text || !*text) {
        return;
    }
    if (notices.size() >= 6) {
        notices.erase(notices.begin());
    }
    notices.push_back({tone, text, notice_seconds});
}

void configure_updates(const char* version,void (*request)()) {
    installed_version=version ? version : "";
    request_update=request;
}

void update_download(uint64_t received,uint64_t total) {
    download_received=received;
    download_total=total;
}

void show_update(const update_feed::Event& event,bool manual) {
    const std::string route="v"+event.from+" → v"+event.to;
    const std::string target=" · v"+event.to;
    if(event.phase!="downloading") download_active=false;
    if(event.phase=="installed" && event.from!=event.to && event.to==installed_version) {
        update_pending=false;
        installed_transition=route;
        notify(VICTORY_MENU_GOOD,(std::string(translate("Güncelleme kuruldu"))+" · "+route).c_str());
    } else if(event.phase=="available") {
        update_pending=true;
        notify(VICTORY_MENU_INFO,(std::string(translate("Yeni sürüm var"))+target).c_str());
    } else if(event.phase=="downloading") {
        update_pending=true;
        if(!download_active) { download_received=0; download_total=0; }
        download_active=true;
        download_label=std::string(translate("Güncelleme indiriliyor"))+target;
    } else if(event.phase=="downloaded") {
        update_pending=true;
        notify(VICTORY_MENU_GOOD,(std::string(translate("Güncelleme indirildi. Oyun kapanınca kurulacak"))+target).c_str());
    } else if(event.phase=="current" && manual) {
        update_pending=false;
        notify(VICTORY_MENU_GOOD,(std::string(translate("Trainer güncel"))+" · v"+event.from).c_str());
    } else if(event.phase=="failed") {
        update_pending=false;
        notify(VICTORY_MENU_BAD,translate("Güncelleme tamamlanamadı"));
    }
}

void pointer_input(float x, float y, bool click, int wheel, bool down, bool close_only) {
    pointer_x=x; pointer_y=y; pointer_click=click; wheel_steps=wheel; pointer_down=down;
    pointer_close_only=close_only;
}

bool is_open() { return open; }

bool take_center_request() {
    if(!center_request) return false;
    center_request=false;
    hover_anchor_x=hover_anchor_y=-1; // the next position seen is the moved one
    return true;
}
int transparency_percent() { return preferences.transparency; }

bool auto_updates_enabled() {
    if(!preferences_loaded) { preferences=load(file()); preferences_loaded=true; }
    return preferences.auto_update;
}

void frame(const victory_mod_frame* frame) {
    auto clear_status = [] {
        status = "Hazır";
        status_tone = VICTORY_MENU_INFO;
    };
    if (status != "Hazır") {
        status_age += frame->delta_seconds;
        if (status_age >= 6.0f) clear_status();
    }
    draw_notices(frame);
    if (items.empty()) {
        return;
    }
    const bool capturing=!capture_binding.empty();
    if(capturing) capture_key(frame);
    // While the search box has focus, a control on a typing key (Q, E...) types instead.
    const auto pressed=[&](ControlIndex key){
        return !capturing && !(open && (search_focused || text_item!=no_text_box) && types_text(base_key(preferences.key(key)))) &&
            key_combo_pressed(frame,preferences.key(key),false);
    };
    // With the menu open a pad drives it: D-pad moves, A applies, B closes, LT/RT change the page, X is the large
    // step. A button the player gave to something else keeps that job, and RB or LB held leaves the D-pad to combinations.
    const auto pad_free=[&](unsigned vk) {
        return open && !capturing && !frame->key_down(0xC7) && !frame->key_down(0xC8) &&
            std::ranges::none_of(preferences.keys,[vk](const auto& entry){return entry.second==vk;});
    };
    const auto pad_pressed=[&](unsigned vk) { return frame->key_pressed(vk) && pad_free(vk); };
    static Repeat pad_vertical, pad_horizontal;
    const auto axis=[&](Repeat& state,unsigned negative,unsigned positive,bool vertical_axis,bool* repeat) {
        if(const int step=axis_input(frame,state,static_cast<int>(base_key(negative)),static_cast<int>(base_key(positive)),repeat)) return step;
        const unsigned back=vertical_axis ? 0xCBu : 0xCDu, forward=back+1;
        Repeat& pad=vertical_axis ? pad_vertical : pad_horizontal;
        if(!pad_free(back) || !pad_free(forward)) { pad={}; return 0; }
        bool again=false;
        const int step=axis_input(frame,pad,static_cast<int>(back),static_cast<int>(forward),&again);
        if(step) *repeat=again;
        return step;
    };
    bool trace_selection=false;
    auto reset_interaction = [] {
        targets.clear(); horizontal={}; vertical={};
        panel_bounds={};
        panel_width_floor = 0.0f;
        panel_position.dragging=false;
    };
    auto close_panel = [&] {
        open=false;
        capture_binding.clear();
        search_query.clear();
        search_focused=false;
        text_item=no_text_box;
        reset_interaction();
    };
    if (pressed(Toggle) || pressed(TogglePad) || pad_pressed(0xC4) || (!capturing && frame->key_down(VK_CONTROL) && frame->key_pressed(VK_F5))) {
        host::trace(open ? "event=close input=keyboard" : "event=open input=keyboard");
        if(open) {
            close_panel();
            return;
        }
        open=true;
        trace_selection=true;
        reset_interaction();
        hover_armed=false;
        center_request=true;
        hover_anchor_x=hover_anchor_y=-1;
    }
    if(open && !hover_armed && pointer_x>=0 && pointer_y>=0) {
        if(hover_anchor_x<0) { hover_anchor_x=pointer_x; hover_anchor_y=pointer_y; }
        else if(std::fabs(pointer_x-hover_anchor_x)>4.0f || std::fabs(pointer_y-hover_anchor_y)>4.0f) hover_armed=true;
    }
    const bool pointer_matches_layout=hit_generation==generation &&
        frame->width==hit_width && frame->height==hit_height;
    if(open && pointer_click && pointer_matches_layout && !panel_position.dragging && panel_bounds.w>0) {
        const bool close_button=std::ranges::any_of(targets,[](const Hit& hit) {
            return hit.kind==Hit::Close && hit.contains(pointer_x,pointer_y);
        });
        if(close_button || (preferences.close_on_outside_click && !panel_bounds.contains(pointer_x,pointer_y))) {
            host::trace(close_button ? "event=close input=button" : "event=close input=outside_click");
            close_panel();
            return;
        }
    }
    faulted_owner = nullptr;
    if(!capturing && (!open || (!settings_visible() && !search_focused && text_item==no_text_box))) {
        std::vector<std::pair<void*,victory_menu_item>> triggered;
        for(const auto& item : items) {
            if(item.binding_id.empty() || !item.callbacks.on_activate) continue;
            const auto key=preferences.key(item.binding_id);
            if(!key || !key_combo_pressed(frame,key,true)) continue;
            host::trace("event=activate input=shortcut key="+key_name(key)+" binding="+item.binding_id+" label="+translate(item.label.c_str()));
            triggered.emplace_back(item.owner,item.callbacks);
        }
        for(const auto& [owner,callbacks] : triggered) {
            call_mod(owner,call::activate,&callbacks,callbacks.user,nullptr);
            if(faulted_owner) {
                remove_owner(faulted_owner);
                faulted_owner=nullptr;
                break;
            }
        }
    }
    if (!open || !pointer_down) {
        if (panel_position.dragging) host::trace("event=drag_end input=mouse");
        panel_position.dragging=false;
    }
    if (panel_position.dragging) {
        panel_position.x=pointer_x-panel_position.grab_x;
        panel_position.y=pointer_y-panel_position.grab_y;
        panel_position.placed=true;
    }
    if (!open) {
        const bool show_bar=preferences.version_display==VersionDisplay::Always ||
            preferences.version_display==VersionDisplay::HideVersionAfterLoad ||
            (preferences.version_display==VersionDisplay::StartupOnly && !game_loaded);
        if(show_bar) {
            auto shortcut=key_name(preferences.key(Toggle))+"  "+translate("Mod menüsü");
            const bool show_version=!installed_version.empty() &&
                (preferences.version_display==VersionDisplay::Always || !game_loaded);
            if(show_version) shortcut+="  |  "+std::string(translate("Kurulu"))+" v"+installed_version;
            draw_text(frame, 24.0f, static_cast<float>(frame->height) - 36.0f, 18.0f, 0xA7B0C0FF, shortcut.c_str());
        }
        return;
    }

    bool search_changed=false;
    bool text_changed=false;
    text_blink+=frame->delta_seconds;
    if(text_blink>=1.1f) text_blink=0.0f;
    if(!capturing && frame->key_down(VK_CONTROL) && frame->key_pressed('F')) {
        // On a row with a text box of its own, Ctrl+F types into that box; again, into the menu's search.
        if(text_candidate<items.size() && text_item!=text_candidate && !search_focused) {
            text_item=text_candidate;
            text_blink=0.0f;
        } else {
            text_item=no_text_box;
            search_focused=true;
            search_blink=0.0f;
        }
    } else if(!capturing && text_item<items.size() && !search_focused) {
        std::string& text=items[text_item].text;
        if(frame->key_pressed(VK_ESCAPE)) {
            if(text.empty()) text_item=no_text_box;
            else { text.clear(); text_changed=true; }
        } else if(frame->key_pressed(VK_BACK)) {
            if(!text.empty()) {
                size_t cut=text.size()-1;
                while(cut && (static_cast<unsigned char>(text[cut])&0xc0)==0x80) --cut;
                text.resize(cut);
                text_changed=true;
            }
        } else if(const auto typed=typed_text(frame); !typed.empty() && text.size()+typed.size()<=40) {
            text+=typed;
            text_changed=true;
        }
        if(text_changed) text_blink=0.0f;
    } else if(!capturing && search_focused) {
        if(frame->key_pressed(VK_ESCAPE)) {
            if(search_query.empty()) search_focused=false;
            else { search_query.clear(); search_changed=true; }
        } else if(frame->key_pressed(VK_BACK)) {
            if(!search_query.empty()) {
                size_t cut=search_query.size()-1;
                while(cut && (static_cast<unsigned char>(search_query[cut])&0xc0)==0x80) --cut;
                search_query.resize(cut);
                search_changed=true;
            }
        } else if(const auto typed=typed_text(frame); !typed.empty() && search_query.size()+typed.size()<=48) {
            search_query+=typed;
            search_changed=true;
        }
        if(search_changed) search_blink=0.0f;
    }

    faulted_owner = nullptr;
    const uint32_t seen = generation;
    static std::vector<Row> rows;
    auto collect_rows = [&] {
        rows.clear();
        for (size_t i = 0; i < items.size(); ++i) {
            call_arguments arguments;
            if (items[i].callbacks.visible) {
                call_mod(items[i].owner, call::visible, &items[i].callbacks, items[i].callbacks.user, &arguments);
            }
            if (arguments.visible) {
                rows.push_back({i, {}});
            }
        }
        const auto strip=[](const Row& r) { return items[r.item].callbacks.tab_count!=0; };
        const auto tabs=std::find_if(rows.begin(),rows.end(),strip);
        if(tabs!=rows.end()) std::rotate(rows.begin(),tabs,tabs+1);
        if(rows.size()>1) {
            const auto second=std::find_if(rows.begin()+1,rows.end(),strip);
            if(second!=rows.end()) std::rotate(rows.begin()+1,second,second+1);
        }
    };
    collect_rows();
    if(search_focused) text_item=no_text_box;
    // The box typed into belongs to the selected row; it is left when that row goes away.
    if(text_item!=no_text_box && (selected>=rows.size() || rows[selected].item!=text_item)) text_item=no_text_box;
    if(text_changed && text_item<items.size() && !faulted_owner) {
        const Item& typed_item=items[text_item];
        const victory_menu_item callbacks=typed_item.callbacks;
        const std::string text=typed_item.text;
        call_arguments arguments;
        arguments.query=text.c_str();
        host::trace("event=row_text label="+std::string(translate(typed_item.label.c_str()))+" length="+std::to_string(text.size()));
        call_mod(typed_item.owner,call::text,&callbacks,callbacks.user,&arguments);
        if(!faulted_owner && generation==seen) collect_rows();
    }

    // The search list. Rows that are one feature shown on two pages (the home page and its own
    // category) are listed once, as the last one added: the category's.
    const auto build_suggestions=[&] {
        suggestions.clear();
        suggestion_generation=generation;
        suggestion_refresh=1.0f;
        if(search_query.empty()) return;
        const auto query=search_fold(search_query);
        for(size_t i=0;i<items.size();++i) {
            if(!search_matches(items[i],query)) continue;
            const auto& c=items[i].callbacks;
            // A row with a section no tab is named after (a question) is only found while it shows.
            if(!items[i].section.empty() && items[i].binding_id.empty() && c.visible && c.visible!=setting_visible &&
               std::ranges::none_of(items,[&](const Item& strip) {
                   const auto& s=strip.callbacks;
                   for(uint32_t t=0;s.tab_names && t<s.tab_count;++t)
                       if(strip.owner==items[i].owner && s.tab_names[t] && items[i].section==s.tab_names[t]) return true;
                   return false;
               })) {
                call_arguments arguments;
                call_mod(items[i].owner,call::visible,&items[i].callbacks,c.user,&arguments);
                if(faulted_owner) return;
                if(!arguments.visible) continue;
            }
            const auto same=std::ranges::find_if(suggestions,[&](const Suggestion& other) {
                const Item& o=items[other.item];
                return o.owner==items[i].owner && o.label==items[i].label && o.callbacks.on_activate==c.on_activate &&
                    o.callbacks.on_adjust==c.on_adjust && o.callbacks.value==c.value;
            });
            if(same!=suggestions.end()) same->item=i;
            else if(suggestions.size()<feature_limit) suggestions.push_back({Suggestion::Feature,i,0,{}});
        }
        static std::vector<victory_search_entry> found(answer_limit);
        for(size_t source=0;source<search_sources.size() && !faulted_owner;++source) {
            const auto& entry=search_sources[source];
            call_arguments arguments;
            arguments.source=&entry.callbacks;
            arguments.query=search_query.c_str();
            arguments.entries=found.data();
            arguments.capacity=answer_limit;
            if(!call_mod(entry.owner,call::find,nullptr,entry.callbacks.user,&arguments)) break;
            const int count=std::clamp(arguments.found,0,answer_limit);
            for(int k=0;k<count;++k) {
                auto answer=found[static_cast<size_t>(k)];
                answer.label[sizeof(answer.label)-1]=answer.detail[sizeof(answer.detail)-1]=answer.icon[sizeof(answer.icon)-1]='\0';
                suggestions.push_back({Suggestion::Answer,0,source,answer});
            }
        }
    };
    if(search_changed) {
        build_suggestions();
        suggestion_selected=suggestion_first=0;
        suggestion_scroll=0;
        host::trace("event=search results="+std::to_string(suggestions.size()));
    } else if(!search_query.empty() && suggestion_generation!=generation) {
        build_suggestions();
    }
    // Takes the menu to the page that shows a row and selects it there.
    const auto reveal=[&](size_t target) {
        void* const owner=items[target].owner;
        const std::string section=items[target].section;
        const victory_menu_item callbacks=items[target].callbacks;
        const auto healthy=[&] { return !faulted_owner && generation==seen; };
        const auto shown=[&] {
            if(!items[target].callbacks.visible) return true;
            call_arguments arguments;
            call_mod(items[target].owner,call::visible,&items[target].callbacks,items[target].callbacks.user,&arguments);
            return arguments.visible!=0;
        };
        const auto set_tab=[&](size_t strip,int tab) {
            const victory_menu_item c=items[strip].callbacks;
            if(*c.active_tab==tab) return;
            call_arguments arguments;
            arguments.direction=tab-*c.active_tab;
            call_mod(items[strip].owner,call::adjust,&c,c.user,&arguments);
        };
        std::vector<size_t> strips;
        for(size_t i=0;i<items.size();++i) {
            const auto& c=items[i].callbacks;
            if(items[i].owner==owner && c.tab_count && c.tab_names && c.active_tab && c.on_adjust) strips.push_back(i);
        }
        // A settings row: the page strip goes to the settings page and the section strip to its section.
        if(callbacks.visible==setting_visible && callbacks.user) {
            const auto& row=*static_cast<const SettingRow*>(callbacks.user);
            for(size_t strip : strips) if(healthy() && items[strip].callbacks.active_tab==row.current_page) set_tab(strip,row.settings_page);
            if(row.section>=0) settings_section=row.section;
            capture_binding.clear();
        }
        // The tab named like the row's page.
        if(healthy() && !shown() && !section.empty()) {
            for(size_t strip : strips) {
                const auto& c=items[strip].callbacks;
                for(uint32_t t=0;t<c.tab_count && healthy();++t)
                    if(c.tab_names[t] && section==c.tab_names[t]) { set_tab(strip,static_cast<int>(t)); break; }
            }
        }
        // Otherwise each tab in turn until the row shows.
        for(size_t strip : strips) {
            if(!healthy() || shown()) break;
            const auto& c=items[strip].callbacks;
            const int start=*c.active_tab;
            bool found=false;
            for(uint32_t t=0;t<c.tab_count && healthy() && !found;++t) { set_tab(strip,static_cast<int>(t)); found=shown(); }
            if(!found && healthy()) set_tab(strip,start);
        }
        if(!healthy()) return;
        collect_rows();
        size_t on_top=0;
        while(on_top<rows.size() && items[rows[on_top].item].callbacks.tab_count) ++on_top;
        const auto row=std::ranges::find(rows,target,&Row::item);
        selected=row!=rows.end() ? static_cast<size_t>(row-rows.begin()) : (on_top<rows.size() ? on_top : 0);
        list_first=0; pending_scroll=0; sync_hover_after_scroll=false;
        targets.clear();
        clear_status();
    };
    size_t picked=std::string::npos;
    if(!search_query.empty() && !capturing && !faulted_owner) {
        const bool pointer_moved=hover_armed && (pointer_x!=last_pointer_x || pointer_y!=last_pointer_y) && pointer_x>=0 && pointer_y>=0;
        const Hit* under=nullptr;
        if(pointer_matches_layout && !panel_position.dragging && !search_changed) {
            for(auto h=targets.rbegin();h!=targets.rend();++h) if(h->contains(pointer_x,pointer_y)) { under=&*h; break; }
        }
        if(under && (under->kind==Hit::Suggest || under->kind==Hit::Dropdown)) {
            last_pointer_x=pointer_x; last_pointer_y=pointer_y;
            if(under->kind==Hit::Suggest && pointer_moved) suggestion_selected=under->item;
            if(wheel_steps) suggestion_scroll-=wheel_steps;
            if(pointer_click && under->kind==Hit::Suggest && !pointer_close_only) picked=under->item;
            wheel_steps=0;
            pointer_click=false;
        } else if(under && under->kind==Hit::Search && pointer_click) {
            search_focused=true;
            pointer_click=false;
        } else if(pointer_click && !pointer_close_only) {
            // A click anywhere else closes the list and goes on to what is under it.
            search_query.clear();
            search_focused=false;
            suggestions.clear();
        }
        if(!search_query.empty() && picked==std::string::npos) {
            bool held=false;
            const bool typing=search_focused && (types_text(base_key(preferences.key(Up))) || types_text(base_key(preferences.key(Down))));
            const int step=typing ? axis(vertical,VK_UP,VK_DOWN,true,&held) :
                axis(vertical,preferences.key(Up),preferences.key(Down),true,&held);
            if(step && !suggestions.empty()) {
                const size_t n=suggestions.size();
                suggestion_selected=step<0 ? (suggestion_selected==0 ? n-1 : suggestion_selected-1) : (suggestion_selected+1)%n;
            }
            if((frame->key_pressed(VK_RETURN) || pressed(Activate) || pad_pressed(0xC3)) && suggestion_selected<suggestions.size()) picked=suggestion_selected;
        }
        if(!search_query.empty() && picked==std::string::npos) {
            suggestion_refresh-=frame->delta_seconds;
            if(suggestion_refresh<=0.0f) build_suggestions(); // answers that depend on where the player is
        }
    }
    if(picked<suggestions.size() && !faulted_owner) {
        const Suggestion chosen=suggestions[picked];
        search_query.clear();
        search_focused=false;
        suggestions.clear();
        trace_selection=true;
        if(chosen.kind==Suggestion::Answer) {
            const auto& source=search_sources[chosen.source];
            host::trace("event=search_pick source="+source.title+" label="+chosen.entry.label);
            call_arguments arguments;
            arguments.source=&source.callbacks;
            arguments.id=chosen.entry.id;
            call_mod(source.owner,call::pick,nullptr,source.callbacks.user,&arguments);
        } else {
            reveal(chosen.item);
            host::trace("event=search_pick label="+std::string(translate(items[chosen.item].label.c_str()))+
                " found="+std::to_string(selected<rows.size() && rows[selected].item==chosen.item));
        }
        horizontal={}; vertical={};
    }
    if (wheel_steps && panel_bounds.w>0 && panel_bounds.contains(pointer_x,pointer_y))
        host::trace("event=scroll input=mouse direction="+std::string(wheel_steps>0 ? "up" : "down")+
            " ticks="+std::to_string(wheel_steps));
    const int category_step = (pressed(NextTab) || pad_pressed(0xCA)) - (pressed(PreviousTab) || pad_pressed(0xC9));
    if (category_step && !faulted_owner && !rows.empty() &&
        items[rows.front().item].callbacks.tab_count && items[rows.front().item].callbacks.on_adjust) {
        const auto& item = items[rows.front().item];
        const victory_menu_item tabs = item.callbacks;
        call_arguments arguments;
        arguments.direction = category_step;
        host::trace(category_step>0 ? "event=category input=keyboard direction=right" : "event=category input=keyboard direction=left");
        trace_selection=true;
        search_query.clear();
        call_mod(item.owner, call::adjust, &tabs, tabs.user, &arguments);
        selected = 0;
        list_first = 0;
        pending_scroll = 0;
        sync_hover_after_scroll = false;
        targets.clear();
        clear_status();
        if (!faulted_owner && generation == seen) collect_rows();
    } else if (!capturing && !rows.empty() && !faulted_owner && search_query.empty() && picked==std::string::npos) {
        const auto previous_selection = selected;
        selected = (std::min)(selected, rows.size() - 1);
        bool held=false;
        int step=axis(vertical,preferences.key(Up),preferences.key(Down),true,&held);
        bool activate=false;
        int adjust=0;
        const bool pointer_moved = hover_armed && (pointer_x != last_pointer_x || pointer_y != last_pointer_y) &&
            pointer_x >= 0 && pointer_y >= 0;
        last_pointer_x = pointer_x;
        last_pointer_y = pointer_y;
        if(!panel_position.dragging && pointer_matches_layout) {
            bool hit_any=false;
            for(auto h=targets.rbegin();h!=targets.rend();++h) {
                if(!h->contains(pointer_x,pointer_y))continue;
                hit_any=true;
                if(!pointer_click) {
                    if(wheel_steps && panel_bounds.w>0 && panel_bounds.contains(pointer_x,pointer_y)) {
                        pending_scroll = -wheel_steps;
                        sync_hover_after_scroll = true;
                    }
                    if((pointer_moved || sync_hover_after_scroll) && !capturing &&
                       (h->kind==Hit::Activate || h->kind==Hit::Adjust)) {
                        auto row=std::find_if(rows.begin(),rows.end(),[&](const Row& r){return r.item==h->item;});
                        if(row!=rows.end()) selected=static_cast<size_t>(row-rows.begin());
                        sync_hover_after_scroll = false;
                    }
                    break;
                }
                if(pointer_close_only || h->kind==Hit::Close)break;
                if(h->kind==Hit::Search) {
                    step=0;
                    search_focused=true;
                    search_blink=0.0f;
                    text_item=no_text_box;
                    break;
                }
                if(h->kind==Hit::RowText) {
                    auto row=std::find_if(rows.begin(),rows.end(),[&](const Row& r){return r.item==h->item;});
                    step=0;
                    if(row!=rows.end()) {
                        selected=static_cast<size_t>(row-rows.begin());
                        text_item=h->item;
                        search_focused=false;
                        text_blink=0.0f;
                    }
                    break;
                }
                if(h->kind==Hit::Drag) {
                    search_focused=false;
                    step=0;
                    panel_position.grab_x=pointer_x-h->x;
                    panel_position.grab_y=pointer_y-h->y;
                    panel_position.dragging=pointer_down;
                    if(pointer_down) host::trace("event=drag_begin input=mouse");
                    break;
                }
                auto row=std::find_if(rows.begin(),rows.end(),[&](const Row& r){return r.item==h->item;});
                if(row==rows.end())break;
                step=0;
                selected=static_cast<size_t>(row-rows.begin());
                if(h->kind==Hit::Tab){adjust=h->argument-*items[h->item].callbacks.active_tab;list_first=0;search_query.clear();}
                else if(h->kind==Hit::Adjust)adjust=h->argument;
                else activate=true;
                break;
            }
            if(!hit_any && wheel_steps && panel_bounds.w>0 && panel_bounds.contains(pointer_x,pointer_y)) {
                pending_scroll = -wheel_steps;
                sync_hover_after_scroll = true;
            }
            if(sync_hover_after_scroll && !wheel_steps) sync_hover_after_scroll = false;
        }
        if (step<0) {
            selected = selected == 0 ? rows.size() - 1 : selected - 1;
        }
        if (step>0) {
            selected = (selected + 1) % rows.size();
        }
        // A row that only shows text (a question above its answers) is passed over.
        const auto heading=[&](size_t i) {
            const auto& c=items[rows[i].item].callbacks;
            return !c.tab_count && !c.on_activate && !c.on_adjust && !c.on_text && !c.value;
        };
        if (heading(selected)) activate=false;
        for (size_t n=0; n<rows.size() && heading(selected); ++n)
            selected = step<0 ? (selected==0 ? rows.size()-1 : selected-1) : (selected+1)%rows.size();
        if (selected != previous_selection) { clear_status(); text_item=no_text_box; }
        if (step || selected!=previous_selection) {
            trace_selection=true;
            host::trace("event=navigate input="+std::string(step ? "keyboard" : "mouse")+
                " direction="+(step<0 ? "up" : step>0 ? "down" : "select")+
                " from="+std::to_string(previous_selection+1)+" to="+std::to_string(selected+1));
        }
        // Copied: a callback may add rows, which moves the items.
        const auto& selected_item=items[rows[selected].item];
        const victory_menu_item chosen=selected_item.callbacks;
        void* const owner=selected_item.owner;
        bool repeat = false;
        const int keys=axis(horizontal,preferences.key(Left),preferences.key(Right),false,&repeat);
        const int direction=adjust ? adjust : keys;
        const bool activate_selected=activate || pressed(Activate) || pad_pressed(0xC3);
        if(direction || activate_selected) {
            const std::string item=" binding="+selected_item.binding_id+" label="+translate(selected_item.label.c_str());
            if (direction) host::trace("event=adjust input="+std::string(adjust ? "mouse" : "keyboard")+
                " direction="+(direction<0 ? "left" : "right")+" step="+std::to_string(direction)+
                " large="+std::to_string(frame->key_down(preferences.key(LargeStep))!=0)+
                " handled="+std::to_string(chosen.on_adjust!=nullptr)+item);
            if (activate_selected) host::trace("event=activate input="+std::string(activate ? "mouse" : "keyboard")+item);
            trace_selection=true;
        }
        if (direction && chosen.on_adjust) {
            call_arguments arguments;
            arguments.direction = direction;
            arguments.large = frame->key_down(preferences.key(LargeStep)) || (frame->key_down(0xC5) && pad_free(0xC5)) ? 1 : 0;
            arguments.repeat = repeat ? 1 : 0;
            call_mod(owner, call::adjust, &chosen, chosen.user, &arguments);
        }
        if (activate_selected && chosen.on_activate && !faulted_owner) {
            text_item=no_text_box;
            call_mod(owner, call::activate, &chosen, chosen.user, nullptr);
        }
        if(chosen.tab_count && (direction || activate_selected)) {
            targets.clear();
            if (!faulted_owner && generation==seen) collect_rows();
        }
    }

    text_candidate=selected<rows.size() && items[rows[selected].item].callbacks.on_text ? rows[selected].item : no_text_box;
    if(text_item!=no_text_box && text_item!=text_candidate) text_item=no_text_box;

    // Texts, asked after the keys so the frame shows what they changed.
    static std::vector<std::string> info_lines;
    info_lines.clear();
    const char* description = "";
    if (generation == seen && !faulted_owner) {
        for (const auto& info : infos) {
            char line[160] = "";
            call_arguments arguments;
            arguments.out = line;
            arguments.size = sizeof(line);
            arguments.info = info.text;
            if (call_mod(info.owner, call::info, nullptr, info.user, &arguments) && line[0]) {
                line[sizeof(line) - 1] = '\0';
                info_lines.emplace_back(line);
            }
        }
        for (size_t i = 0; i < rows.size(); ++i) {
            const Item& item = items[rows[i].item];
            if (item.callbacks.value) {
                call_arguments arguments;
                arguments.out = rows[i].value;
                arguments.size = sizeof(rows[i].value);
                call_mod(item.owner, call::value, &item.callbacks, item.callbacks.user, &arguments);
                rows[i].value[sizeof(rows[i].value) - 1] = '\0';
            }
            if (i == selected) {
                description = item.description.c_str();
                call_arguments arguments;
                if (item.callbacks.describe &&
                    call_mod(item.owner, call::describe, &item.callbacks, item.callbacks.user, &arguments) &&
                    arguments.text && *arguments.text) {
                    description = arguments.text;
                }
            }
        }
    }
    if (faulted_owner) {
        host::log(VICTORY_MOD_LOG_ERROR, "Bir modun menüsü hata verdi. İlgili satırlar kaldırıldı.");
        remove_owner(faulted_owner);
        return;
    }
    if (generation != seen || rows.empty()) {
        return; // rows changed under us: draw the new set on the next frame
    }
    if (trace_selection && selected<rows.size()) {
        const auto& item=items[rows[selected].item];
        const auto& tabs=items[rows.front().item].callbacks;
        const char* category="";
        if (tabs.active_tab && tabs.tab_names && *tabs.active_tab>=0 && static_cast<uint32_t>(*tabs.active_tab)<tabs.tab_count)
            category=translate(tabs.tab_names[*tabs.active_tab]);
        host::trace("event=selection category="+std::string(category)+" row="+std::to_string(selected+1)+
            " binding="+item.binding_id+" label="+translate(item.label.c_str())+" value="+rows[selected].value);
    }
    draw_panel(frame, rows, info_lines, translate(description));
}

void set_game_loaded(bool loaded) {
    game_loaded = loaded;
}

const victory_menu_api* api() {
    return &menu_api;
}

} // namespace menu
