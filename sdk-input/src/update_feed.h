#pragma once
#include <optional>
#include <string>
#include <string_view>

namespace update_feed {

struct Event {
    std::string phase;
    std::string from;
    std::string to;
};

inline bool version(std::string_view text) {
    if(text.empty() || text.size()>24) return false;
    int separators=0;
    bool digit=false;
    for(char ch : text) {
        if(ch=='.' && digit) { ++separators; digit=false; }
        else if(ch>='0' && ch<='9') digit=true;
        else return false;
    }
    return digit && separators==2;
}

inline std::optional<Event> parse(std::string_view line) {
    if(line.ends_with('\r')) line.remove_suffix(1);
    const auto first=line.find('|');
    const auto second=first==line.npos ? line.npos : line.find('|',first+1);
    if(second==line.npos) return std::nullopt;
    const auto phase=line.substr(0,first);
    const auto from=line.substr(first+1,second-first-1);
    const auto to=line.substr(second+1);
    if(phase!="available" && phase!="downloading" && phase!="downloaded" &&
       phase!="installed" && phase!="current" && phase!="failed") return std::nullopt;
    if(phase!="failed" && (!version(from) || !version(to))) return std::nullopt;
    return Event{std::string(phase),std::string(from),std::string(to)};
}

}
