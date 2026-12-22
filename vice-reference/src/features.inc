// Ties the newer features into the engine: applyNew() for a menu choice, tickNew() every frame, releaseNew() on unload.
#include "features_common.inc"
#include "features_player.inc"
#include "features_damage.inc"
#include "features_police.inc"
#include "features_powers.inc"
#include "features_vehicle.inc"
#include "features_world.inc"
#include "features_bank.inc"
#include "features_emotes.inc"

// Picked up by player_model, the last step of the frame: they wait for the game.
std::atomic<int> leadRequest{0}; // 1 switch between Jason and Lucia, 2 character fix

// What each row needs from the game; missing means "not available", never a half-working switch.
bool available(Id id) {
    switch (id) {
    case PoliceIgnore: return haveNatives({policeIgnoreNative, 0x8173B594DC070A03ull, 0x9959D871B7A60E03ull});
    case ClearWanted: return haveNatives({0x11DC91E6D75B42D3ull, 0x1D4867B52FB3052Eull});
    case Airstrike: return haveNatives({0xC22B06F181160A27ull, 0xAEF704E212175383ull, 0x6256DACF8290A709ull});
    case Invisible: return haveNatives({0x37B27ED0E86B4B03ull});
    case Breath: return haveNatives({0xD7261ADD945BD73Aull});
    case DamageTaken: return damage::supported();
    case SuperPowers: return haveNatives({0x91692E90E3664484ull, knockedOutNative, 0xB68DFF497791C813ull, 0x8173B594DC070A03ull});
    case HeroFlight: return haveNatives({0x294E68AB82610485ull, 0x53E25C7ADC65CCAEull, 0x0121BBE16337CEB2ull});
    case WaterWalk: return haveNatives({0x5D9D3FC0230C96F5ull, 0x294E68AB82610485ull, 0x53E25C7ADC65CCAEull});
    case VehicleArmour: return haveNatives({0x3BD903475A3C78C9ull, 0xCAEF901A142F5B16ull});
    case EnginePower: return haveNatives({0xAD41E5E73182066Bull});
    case TopSpeed: return haveNatives({0x8B353295CA526C73ull});
    case Cruise: return haveNatives({0x60ED09180606D50Bull, 0x95BE623A0D24F67Eull});
    case Rain: return haveNatives({sky::modifierNative, 0x3AB3C0C80248B363ull, 0x6C1D4C2C58FAC6BDull});
    case Snow: return haveNatives({sky::modifierNative, 0x01F6A4A5A6E8B0E5ull});
    case Wind: return haveNatives({0x23FB56602FF3D27Dull});
    case Lightning: return haveNatives({0xAEF05F7FC9624A4Dull});
    case ClearArea: return haveNatives({0x8173B594DC070A03ull, 0x05DEF27D30079634ull, 0x42E65B68B32C7387ull});
    default: return true;
    }
}
// Success (id + 1), `deferred` when tickNew reports it later, or a negative reason.
int applyNew(Id id, int opt, Ped p) {
    if (!available(id)) return -6;
    switch (id) {
    case ClearWanted: case ClearHeat: return startPoliceJob(id, p);
    case Airstrike: return startStrike(p);
    case Training: return training::start(opt, p);
    case BodyShape: if (const int r = body::apply(opt, p); r != 1) return r; break;
    case IndoorRun: if (opt && !indoor::layout()) return not_supported; break;
    case SwitchLead: case CharacterFix: {
        int none = 0;
        return leadRequest.compare_exchange_strong(none, id == SwitchLead ? 1 : 2) ? deferred : duplicate_request;
    }
    case HeroFlight: if (opt) { if (!onFoot(p)) return -3; heroStart = true; } break;
    case Cruise: if (opt) if (const int r = startCruise(p); r != 1) return r; break;
    case Lightning: MISC::FORCE_LIGHTNING_FLASH(); break;
    case ClearArea: {
        constexpr float radius[] = {30.f, 60.f, 120.f};
        constexpr int hops[] = {4, 10, 20};
        const int gone = sweep(p, radius[opt], hops[opt], true, true);
        note("Clear area: %d gone within %.0f m", gone, radius[opt]);
        if (!gone) return already_done;
        break;
    }
    case Bodyguard: return guards::start(opt);
    case EmoteWheel: if (opt) return dance::start(); emotes::want(false); break;
    case EmoteStop: if (!emotes::stop_dancing()) return already_done; break;
    case EmoteParty: emotes::party(dance::radius[opt]); break;
    case EmoteMusic: emotes::music(dance::volume[opt]); break;
    default: break; // switches and choices the tick follows
    }
    return int(id) + 1;
}
void tickNew(Ped p) {
    static bool started = false; // these two are on from the start
    if (!started) started = activeOptions[CleanSpawned] = activeOptions[VehiclePreview] = 1;
    tickInvisible(p);
    tickBreath(p);
    damage::tick(p);
    training::tick(p);
    body::tick(p);
    indoor::tick(p);
    tickPoliceIgnore(p);
    tickPoliceJob(p);
    tickPowers(p);
    tickHeroFlight(p);
    tickWaterWalk(p);
    tickLaunches();
    tickStrike(p);
    recoil::tick(p);
    tickVehicleFeatures(p);
    tickCruise(p);
    tickTelemetry(p);
    guards::tick(p);
    bank::tick(p);
    dance::tick();
    if (p.valid()) {
        sky::tick();
        tickPopulation(p);
    }
    if (bodyGuard.until && (GetTickCount64() >= bodyGuard.until || bodyGuard.ped != p)) dropGuard();
}
// The trainer is unloading: everything that would stay changed goes back.
void releaseNew(Ped p) {
    for (const Id id : {PoliceIgnore, NoRecoil, Invisible, Breath, SuperPowers, BodyShape, IndoorRun, HeroFlight, WaterWalk,
                        VehicleArmour, EnginePower, TopSpeed, Cruise, Weather, Rain, Snow, Wind, Traffic, Peds, VehiclePreview, DamageTaken, EmoteWheel})
        activeOptions[id] = 0;
    letStarsGo();
    policeJob = {};
    setStarCap(false);
    heat::stop = true;
    tickInvisible(p);
    tickBreath(p);
    tickPoliceIgnore(p);
    body::release();
    indoor::release();
    endFlight(false);
    leaveWater();
    dropGuard();
    recoil::release();
    releaseVehicleFeatures();
    sky::release();
    setTraffic(false);
    guards::dismiss();
    dance::release();
}
