#pragma once
#include <Windows.h>
#include <algorithm>
#include <array>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace menu_preferences {
struct Control { const char* id; const char* label; unsigned key; };
enum ControlIndex { Toggle, PreviousTab, NextTab, Up, Down, Left, Right, Activate, LargeStep, TogglePad };
inline constexpr unsigned PadFirst = 0xC3u, PadLast = 0xD2u; // VK_GAMEPAD_A .. VK_GAMEPAD_RIGHT_THUMBSTICK_BUTTON
// A pad button held while another is pressed (RB + D-pad left) is kept above the keyboard modifiers.
inline constexpr unsigned PadShift = 11u, PadMask = 0xF800u;
inline constexpr bool pad_key(unsigned key) { return key >= PadFirst && key <= PadLast; }
inline constexpr unsigned pad_combo(unsigned held, unsigned key) { return ((held - PadFirst + 1u) << PadShift) | key; }
inline constexpr unsigned pad_held(unsigned encoded) {
    const unsigned index = (encoded & PadMask) >> PadShift;
    return index ? PadFirst + index - 1u : 0u;
}
inline constexpr Control controls[] = {
    {"menu.toggle","Menüyü aç / kapat",VK_F5},
    {"menu.previous_tab","Önceki kategori",'Q'}, {"menu.next_tab","Sonraki kategori",'E'},
    {"menu.up","Yukarı seç",VK_UP}, {"menu.down","Aşağı seç",VK_DOWN},
    {"menu.left","Önceki değer",VK_LEFT}, {"menu.right","Sonraki değer",VK_RIGHT},
    {"menu.activate","Seçili işlemi uygula",VK_RETURN}, {"menu.large_step","Büyük adım",VK_SHIFT},
    {"menu.toggle_pad","Menüyü aç / kapat (kol)",pad_combo(0xC7,0xCD)}, // RB + D-pad left
};
// Settings that are one of a few named values, kept by index.
struct Choice { const char* id; const char* label; const char* description; const char* names[4]; int count; };
enum ChoiceIndex { Speedometer, SpeedometerPlace, TripComputer, Theme, ChoiceCount };
inline constexpr Choice choices[] = {
    {"speedometer","Hız göstergesi","Araç sürerken ekranda hız göstergesi çizer.",{"Kapalı","km/sa","mph"},3},
    {"speedometer_place","Hız göstergesinin yeri","Hız göstergesinin ekrandaki köşesini seçer.",{"Sağ alt","Alt orta","Sol alt","Sağ üst"},4},
    {"trip_computer","Yol bilgisayarı","Hız göstergesinin altına yol, süre, ortalama ve en yüksek hız, yakıt ve motor durumu ekler.",{"Kapalı","Açık"},2},
    {"menu_theme","Menü teması","Menünün renklerini seçer. Kış temasında üst barda yanıp sönen lambalar ve hafif kar olur.",{"Klasik","Kış"},2},
};
static_assert(std::size(choices)==ChoiceCount);
inline int choice_index(std::string_view id) {
    for(int i=0;i<ChoiceCount;++i) if(id==choices[i].id) return i;
    return -1;
}
enum Language : int { Turkish, English, Portuguese, Russian, LanguageCount };
inline constexpr const char* language_codes[]={"tr","en","pt","ru"};
inline constexpr const char* language_names[]={"Türkçe","English","Português","Русский"};

inline constexpr unsigned ModCtrl = 0x100u;
inline constexpr unsigned ModShift = 0x200u;
inline constexpr unsigned ModAlt = 0x400u;
inline constexpr unsigned ModMask = ModCtrl | ModShift | ModAlt;
inline constexpr unsigned base_key(unsigned encoded) { return encoded & 0xFFu; }
inline constexpr unsigned modifiers(unsigned encoded) { return encoded & ModMask; }

inline bool allowed(unsigned encoded) {
    if ((encoded & ~(0xFFu | ModMask | PadMask)) != 0) return false;
    const unsigned key = base_key(encoded);
    if (encoded & PadMask) return !modifiers(encoded) && pad_key(key) && pad_key(pad_held(encoded)) && pad_held(encoded) != key;
    return (key==VK_MBUTTON || key==VK_XBUTTON1 || key==VK_XBUTTON2 || (key>=VK_BACK && key<255)) &&
        key!=VK_ESCAPE && key!=VK_BACK && key!=VK_F9 &&
        key!=VK_LSHIFT && key!=VK_RSHIFT && key!=VK_LCONTROL && key!=VK_RCONTROL &&
        key!=VK_LMENU && key!=VK_RMENU;
}

enum class VersionDisplay : int { StartupOnly = 0, HideVersionAfterLoad = 1, Always = 2, Off = 3 };

struct Preferences {
    int language=English;
    int transparency=0;
    bool close_on_outside_click=true;
    bool spam_protection=true;
    bool discord_presence=true;
    int noclip_speed=20;   // metres per second, Shift triples it
    int freecam_speed=10;
    // Whether the trainer looks for new releases by itself (3 s after start, then every 10 minutes).
    // On unless turned off; "Download update" checks on request either way.
    bool auto_update=true;
    VersionDisplay version_display=VersionDisplay::StartupOnly;
    std::array<int,ChoiceCount> choice{0,0,1,0};
    std::map<std::string,unsigned,std::less<>> keys;

    Preferences() { for (auto control : controls) keys.emplace(control.id,control.key); }
    // Every option, with the keys back at their defaults.
    Preferences options_only() const {
        Preferences result=*this;
        result.keys.clear();
        for (auto control : controls) result.keys.emplace(control.id,control.key);
        return result;
    }
    unsigned key(std::string_view id) const {
        const auto it=keys.find(id);
        return it==keys.end() ? 0 : it->second;
    }
    unsigned key(ControlIndex index) const { return key(controls[index].id); }
    bool set(std::string_view id,unsigned value) {
        for (const auto& [other,key] : keys)
            if (other!=id && value && key==value) return false;
        keys.insert_or_assign(std::string(id),value);
        return true;
    }
};

inline std::filesystem::path file() {
    wchar_t appdata[32768];
    const auto size=GetEnvironmentVariableW(L"LOCALAPPDATA",appdata,static_cast<DWORD>(std::size(appdata)));
    if(!size || size>=std::size(appdata)) return {};
    return std::filesystem::path(appdata)/L"GTA6ViceTrainer"/L"settings.ini";
}

inline constexpr int min_speed=1, max_speed=100;
inline bool parse_int(const std::string& text,int& value) {
    const auto [end,error]=std::from_chars(text.data(),text.data()+text.size(),value);
    return error==std::errc{} && end==text.data()+text.size();
}

inline Preferences load(const std::filesystem::path& path) {
    Preferences prefs;
    std::ifstream input(path);
    std::string line;
    while(std::getline(input,line)) {
        const auto split=line.find('=');
        if(split==std::string::npos) continue;
        const auto id=line.substr(0,split);
        const auto text=line.substr(split+1);
        if(id=="language") {
            for(int i=0;i<LanguageCount;++i) if(text==language_codes[i]) prefs.language=i;
            continue;
        }
        if(const int which=choice_index(id); which>=0) {
            int value=0;
            if(parse_int(text,value) && value>=0 && value<choices[which].count) prefs.choice[static_cast<size_t>(which)]=value;
            continue;
        }
        if(id=="close_on_outside") { prefs.close_on_outside_click=text!="0" && text!="false"; continue; }
        if(id=="spam_protection") { prefs.spam_protection=text!="0" && text!="false"; continue; }
        if(id=="discord_presence") { prefs.discord_presence=text!="0" && text!="false"; continue; }
        if(id=="noclip_speed" || id=="freecam_speed") {
            int value=0;
            if(parse_int(text,value)) (id=="noclip_speed" ? prefs.noclip_speed : prefs.freecam_speed)=std::clamp(value,min_speed,max_speed);
            continue;
        }
        if(id=="auto_update") { prefs.auto_update=text!="0" && text!="false"; continue; }
        if(id=="version_display") {
            if(text=="hint_only") prefs.version_display=VersionDisplay::HideVersionAfterLoad;
            else if(text=="always") prefs.version_display=VersionDisplay::Always;
            else if(text=="off") prefs.version_display=VersionDisplay::Off;
            else prefs.version_display=VersionDisplay::StartupOnly;
            continue;
        }
        if(id=="transparency") {
            int value=0;
            const auto [end,error]=std::from_chars(text.data(),text.data()+text.size(),value);
            if(error==std::errc{} && end==text.data()+text.size()) prefs.transparency=std::clamp(value,0,100);
            continue;
        }
        if(id=="opacity") {
            int value=100;
            const auto [end,error]=std::from_chars(text.data(),text.data()+text.size(),value);
            if(error==std::errc{} && end==text.data()+text.size()) prefs.transparency=std::clamp(100-value,0,100);
            continue;
        }
        if(id.empty() || id.size()>80 || (!prefs.keys.contains(id) && !id.starts_with("action."))) continue;
        unsigned key=0;
        const auto [end,error]=std::from_chars(text.data(),text.data()+text.size(),key);
        if(error==std::errc{} && end==text.data()+text.size() &&
            (allowed(key) || (key==0 && (id.starts_with("action.") || id=="menu.toggle_pad")))) prefs.keys[id]=key;
    }
    std::vector<bool> used(0x10000);
    for(const auto& [id,key] : prefs.keys) {
        if(!key) continue;
        if(key>=used.size() || used[key]) return prefs.options_only();
        used[key]=true;
    }
    return prefs;
}

inline bool save(const std::filesystem::path& path,const Preferences& prefs) {
    if(path.empty()) return false;
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(),error);
    if(error) return false;
    auto temporary=path;
    temporary+=L".tmp";
    std::ofstream output(temporary,std::ios::trunc);
    output << "language=" << language_codes[prefs.language] << '\n';
    for(int i=0;i<ChoiceCount;++i) output << choices[i].id << '=' << prefs.choice[static_cast<size_t>(i)] << '\n';
    output << "transparency=" << prefs.transparency << '\n';
    output << "close_on_outside=" << (prefs.close_on_outside_click ? "1" : "0") << '\n';
    output << "spam_protection=" << (prefs.spam_protection ? "1" : "0") << '\n';
    output << "discord_presence=" << (prefs.discord_presence ? "1" : "0") << '\n';
    output << "noclip_speed=" << prefs.noclip_speed << '\n';
    output << "freecam_speed=" << prefs.freecam_speed << '\n';
    output << "auto_update=" << (prefs.auto_update ? "1" : "0") << '\n';
    output << "version_display=" << (prefs.version_display == VersionDisplay::HideVersionAfterLoad ? "hint_only"
        : (prefs.version_display == VersionDisplay::Always ? "always"
        : (prefs.version_display == VersionDisplay::Off ? "off" : "startup"))) << '\n';
    for(const auto& [id,key] : prefs.keys) output << id << '=' << key << '\n';
    output.close();
    if(output && MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) return true;
    std::filesystem::remove(temporary,error);
    return false;
}
}
