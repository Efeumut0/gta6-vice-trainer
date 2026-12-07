#define VICEHOOK_BUILDING
#include "../sdk/inc/natives.h"
#include "core.h"
#include <atomic>
#include <cmath>
#include <algorithm>
#include <array>
#include <vector>

// Only the script fiber touches player state. The menu thread queues a single action.
namespace {
std::atomic<int> request{0}, result{0};
std::atomic<bool> ready{false}, endless{false};
}
#include "vehicle_access.inc"
#include "extras.inc"
#include "restore_stamina.inc"

namespace {
std::atomic<uint32_t> hand_request{}, item_request{};
std::atomic<int> item_result{};
std::atomic<ULONGLONG> item_deadline{}, hand_deadline{};
std::atomic<uint32_t> equipped_query{};
}
extern "C" __declspec(dllexport) int inventoryControl(int action, uint32_t type) {
    if (action==2) {
        if (GetTickCount64()>item_deadline && item_request.exchange(0)) return -1;
        return item_result.exchange(0);
    }
    if (action==3) {
        return type && equipped_query.load()==type ? 1 : 0;
    }
    if (!ready || !type || (action!=0 && action!=1)) return 0;
    if (action==0) {
        hand_deadline=GetTickCount64()+2500;
        hand_request.store(type);
        return 1;
    }
    if (item_request.load()) return 0;
    item_deadline=GetTickCount64()+5000;
    item_result=0;
    uint32_t empty=0;
    return item_request.compare_exchange_strong(empty,type);
}
extern "C" __declspec(dllexport) int vitalsControl(int action) {
    if (action == 0) return ready.load();
    if (action == 4) return endless.load();
    if (action == 5) return result.exchange(0);
    if (action == 6) { extension::releaseRun=true; endless = false; request = 0; result = 0; return 1; }
    if (action == 3 && endless.load()) { endless = false; return 1; }
    if (!ready.load()) return 0;
    if (action == 3) { endless = true; return 1; }
    if (action == 8) return nativeExists(0x8C63A2329E25363Cull) &&
        nativeExists(0xCB46515410D66217ull) && nativeExists(0xA062B76B21937A68ull);
    int idle = 0;
    return (action == 1 || action == 2 || action == 7) && request.compare_exchange_strong(idle, action);
}

namespace {
bool refill_focus(Ped ped) {
    bool increased = false;
    for (int ability : {0, 1}) {
        if (!PLAYER::IS_SPECIAL_ABILITY_ENABLED(ped, ability)) continue;
        const float before = PLAYER::VI_GET_PLAYER_SPECIAL_ABILITY_AMOUNT(ped, ability);
        if (!std::isfinite(before) || before < 0.0f) continue;
        PLAYER::VI_CHARGE_SPECIAL_ABILITY(ped, ability, 1.0f, FALSE, FALSE);
        const float after = PLAYER::VI_GET_PLAYER_SPECIAL_ABILITY_AMOUNT(ped, ability);
        increased |= std::isfinite(after) && after > before;
    }
    return increased;
}
}

void runVitals() {
    for (auto id : {0x6471F11FF69D8A77ull, 0x92E8F3C3EA28A89Full, 0x742054EA53D89812ull,
                    0x158C3F087DC97878ull, 0x76405DE098A97F2Full}) {
        if (!nativeExists(id)) { logLine("Vitals unavailable: missing game function"); return; }
    }
    bool announced = false;
    for (;;) {
        const Ped ped = PLAYER::PLAYER_PED_ID();
        ready = ped.valid();
        if (ready && !announced) { logLine("Vitals active: local player available"); announced = true; }
        const int action = request.exchange(0);
        if (!ped.valid()) {
            if (action) result = action == 7 ? -7 : -1;
        } else {
            if (action == 7) result = vitalsControl(8) && refill_focus(ped) ? 7 : -7;
            if (action == 1) {
                const int max = ENTITY::GET_ENTITY_MAX_HEALTH(ped, FALSE);
                if (max > 0 && ENTITY::GET_ENTITY_HEALTH(ped) > 0) {
                    ENTITY::SET_ENTITY_HEALTH(ped, max, Entity{}, FALSE, FALSE);
                    result = ENTITY::GET_ENTITY_HEALTH(ped) >= max ? 1 : -1;
                } else result = -1;
            }
            if (action == 2 || endless.load()) {
                const bool restored=restoreStamina(ped);
                if (!restored) {
                    endless = false;
                    if (action == 2) result = -1;
                } else if (action == 2) result = 2;
            }
        }
        if (ped.valid() && nativeExists(0x465FE2ABC5781BB4ull)) {
            Hash current=0;
            if (WEAPON::GET_CURRENT_PED_WEAPON(ped,reinterpret_cast<Any>(&current),0,FALSE)) equipped_query=current;
        } else equipped_query=0;
        if (auto type=hand_request.load()) {
            if (GetTickCount64()>hand_deadline || !ped.valid()) {
                hand_request.compare_exchange_strong(type,0);
            } else if (nativeExists(0x770BD74372134FD0ull) && nativeExists(0xAB6883F352096D4Dull) &&
                WEAPON::HAS_PED_GOT_WEAPON(ped,type,0,FALSE)) {
                WEAPON::SET_CURRENT_PED_WEAPON(ped,type,TRUE,0,FALSE,FALSE,4);
                Hash current=0;
                if (!nativeExists(0x465FE2ABC5781BB4ull) ||
                    !WEAPON::GET_CURRENT_PED_WEAPON(ped,reinterpret_cast<Any>(&current),0,FALSE) || current!=type) {
                    WEAPON::SET_CURRENT_PED_WEAPON(ped,type,TRUE,0,FALSE,FALSE,0);
                }
                hand_request.compare_exchange_strong(type,0);
            }
        }
        if (auto type=item_request.exchange(0)) {
            bool increased=false;
            if (GetTickCount64()<=item_deadline && ped.valid() && nativeExists(0xAA86B93EC62DDFCEull) && nativeExists(0xEE189281A02E1E0Full)) {
                const int before=WEAPON::GET_PED_AMMO_BY_TYPE(ped,type);
                if (before>=0 && before<INT_MAX) {
                    for (uint32_t reason : {0xE4DF46D5u, 0u, 0x3B8F078Au}) {
                        WEAPON::SET_PED_AMMO_BY_TYPE(ped,type,before+1,reason);
                        if (WEAPON::GET_PED_AMMO_BY_TYPE(ped,type)>before) { increased=true; break; }
                    }
                }
            }
            item_result=increased ? 1 : -1;
        }
        extension::tick(ped);
        WAIT(0);
    }
}
