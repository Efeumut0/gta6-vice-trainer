#pragma once
// The cheats that were on last time: kept in a small file, offered once when the menu opens, and switched
// back on only while the player is in the world. No Windows or game calls here, so the tests can drive it.
#include "extras_catalog.h"
#include <array>
#include <charconv>
#include <cstddef>
#include <string>
#include <string_view>

namespace last_cheats {
enum Slot { God, Ammo, Jam, Wanted, Stamina, Focus, Jump, Run, NoRagdoll, RapidFire, Explosive, OneShot,
    Nitro, AutoRepair, FreezeClock, Speed, Weather, Gravity, Traffic, Peds, Scatter,
    Invisible, Breath, PoliceIgnore, NoRecoil, IndoorRun, WaterWalk, SuperPowers,
    VehicleArmour, EnginePower, TopSpeed, Rain, Snow, Wind, DamageTaken, SlotCount };
struct Entry { const char* key; const char* label; int extra; int count; }; // extra: extras::Id, or -1
// No clip, free cam and one-off actions are left out: coming back mid-flight or repeating a teleport is not
// what "carry on" means.
inline constexpr Entry entries[] = {
    {"god", "Ölümsüzlük", -1, 2},
    {"ammo", "Sınırsız mermi", -1, 2},
    {"jam", "Diğer silahları etkisiz bırak", -1, 2},
    {"wanted", "Aranma modu", -1, 3},
    {"stamina", "Sınırsız dayanıklılık", -1, 2},
    {"focus", "Sınırsız odak", -1, 2},
    {"jump", nullptr, extras::Jump, 0},
    {"run", nullptr, extras::Run, 0},
    {"no_ragdoll", nullptr, extras::NoRagdoll, 0},
    {"rapid_fire", nullptr, extras::RapidFire, 0},
    {"explosive", nullptr, extras::ExplosiveAmmo, 0},
    {"one_shot", nullptr, extras::OneShotKill, 0},
    {"nitro", nullptr, extras::Nitro, 0},
    {"auto_repair", nullptr, extras::AutoRepair, 0},
    {"freeze_clock", nullptr, extras::FreezeClock, 0},
    {"speed", nullptr, extras::Slow, 0},
    {"weather", nullptr, extras::Weather, 0},
    {"gravity", nullptr, extras::Gravity, 0},
    {"traffic", nullptr, extras::Traffic, 0},
    {"peds", nullptr, extras::Peds, 0},
    {"scatter", nullptr, extras::Scatter, 0},
    {"invisible", nullptr, extras::Invisible, 0},
    {"breath", nullptr, extras::Breath, 0},
    {"police_ignore", nullptr, extras::PoliceIgnore, 0},
    {"no_recoil", nullptr, extras::NoRecoil, 0},
    {"indoor_run", nullptr, extras::IndoorRun, 0},
    {"water_walk", nullptr, extras::WaterWalk, 0},
    {"super_powers", nullptr, extras::SuperPowers, 0},
    {"vehicle_armour", nullptr, extras::VehicleArmour, 0},
    {"engine_power", nullptr, extras::EnginePower, 0},
    {"top_speed", nullptr, extras::TopSpeed, 0},
    {"rain", nullptr, extras::Rain, 0},
    {"snow", nullptr, extras::Snow, 0},
    {"wind", nullptr, extras::Wind, 0},
    {"damage_taken", nullptr, extras::DamageTaken, 0},
};
static_assert(std::size(entries) == SlotCount);

inline const char* label(int slot) {
    const Entry& e = entries[slot];
    return e.extra < 0 ? e.label : extras::features[e.extra].label;
}
inline int choices(int slot) {
    const Entry& e = entries[slot];
    return e.extra < 0 ? e.count : extras::features[e.extra].count;
}

using State = std::array<int, SlotCount>; // 0: off or the game's own
inline int active(const State& state) {
    int n = 0;
    for (int value : state) n += value != 0;
    return n;
}

inline std::string write(const State& state) {
    std::string out = "version=1\n";
    for (int i = 0; i < SlotCount; ++i)
        if (state[i]) out += std::string(entries[i].key) + "=" + std::to_string(state[i]) + "\n";
    return out;
}
// Unknown names and values out of range are skipped, so a file from another version is never misread.
inline State read(std::string_view text) {
    State state{};
    while (!text.empty()) {
        const size_t end = text.find('\n');
        std::string_view line = text.substr(0, end);
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        const size_t split = line.find('=');
        if (split == std::string_view::npos) continue;
        int value = 0;
        const auto number = line.substr(split + 1);
        const auto [stop, error] = std::from_chars(number.data(), number.data() + number.size(), value);
        if (error != std::errc{} || stop != number.data() + number.size()) continue;
        for (int i = 0; i < SlotCount; ++i)
            if (line.substr(0, split) == entries[i].key && value > 0 && value < choices(i)) state[i] = value;
    }
    return state;
}

struct Port {
    virtual ~Port() = default;
    virtual State current() = 0;
    virtual bool in_world() = 0; // playing: no loading screen, fade or character switch
    virtual bool seated() = 0;
    virtual bool blocked(int slot) = 0; // cannot be switched on right now, for a reason that passes
    virtual void apply(int slot, int value) = 0;
    virtual bool save(const State& state) = 0;
    virtual void finished(int on, int asked) = 0;
};

class Session {
public:
    enum Phase { Ask, Restore, Track };

    void start(const State& last, const State& now) {
        saved_ = last;
        bool all_on = true;
        for (int i = 0; i < SlotCount; ++i) all_on &= !last[i] || last[i] == now[i];
        phase_ = active(last) && !all_on ? Ask : Track;
        baseline(now);
    }
    Phase phase() const { return phase_; }
    const State& saved() const { return saved_; }

    void answer(bool yes, const State& now) {
        if (phase_ != Ask) return;
        if (yes) {
            todo_ = saved_;
            tries_ = {};
            wait_ = {};
            waiting_ = 0.f;
            phase_ = Restore;
        } else {
            phase_ = Track;
            baseline(now); // the old list stays until something is switched on or off
        }
    }

    void tick(float delta, Port& port) {
        if (phase_ == Ask) return;
        // Loading, the pause menu and the title screen: nothing is switched on or recorded.
        if (!port.in_world()) return;
        State now = port.current();
        if (phase_ == Restore) {
            waiting_ += delta;
            bool busy = false;
            for (int i = 0; i < SlotCount; ++i) {
                if (i == Nitro || !todo_[i]) continue;
                busy |= attempt(i, delta, now, port);
            }
            if (busy) return;
            now = port.current();
            int on = 0;
            for (int i = 0; i < SlotCount; ++i) on += saved_[i] && (now[i] == saved_[i] || (i == Nitro && todo_[i]));
            port.finished(on, active(saved_));
            phase_ = Track;
            baseline(with_nitro(now));
        }
        // Nitro needs a car: it waits for the first one.
        if (todo_[Nitro] && port.seated()) attempt(Nitro, delta, now, port);
        now = with_nitro(now);
        if (now != seen_) {
            seen_ = now;
            stable_ = 0.f;
        } else if (seen_ != kept_ && (stable_ += delta) >= 1.f) {
            stable_ = 0.f;
            if (port.save(seen_)) kept_ = seen_;
        }
    }

private:
    static constexpr int max_tries = 3;
    static constexpr float try_every = 3.f, block_limit = 30.f;

    // True while this one is still to be settled.
    bool attempt(int slot, float delta, const State& now, Port& port) {
        if (now[slot] == todo_[slot]) { todo_[slot] = 0; return false; }
        wait_[slot] -= delta;
        if (wait_[slot] > 0.f) return true;
        if (port.blocked(slot)) {
            if (waiting_ < block_limit) return true;
            todo_[slot] = 0;
            return false;
        }
        if (tries_[slot] >= max_tries) { todo_[slot] = 0; return false; }
        ++tries_[slot];
        wait_[slot] = try_every;
        port.apply(slot, todo_[slot]);
        return true;
    }
    State with_nitro(State state) const {
        if (todo_[Nitro]) state[Nitro] = todo_[Nitro];
        return state;
    }
    void baseline(const State& now) { seen_ = kept_ = now; stable_ = 0.f; }

    Phase phase_ = Track;
    State saved_{}, todo_{}, seen_{}, kept_{};
    std::array<int, SlotCount> tries_{};
    std::array<float, SlotCount> wait_{};
    float waiting_ = 0.f, stable_ = 0.f;
};
}
