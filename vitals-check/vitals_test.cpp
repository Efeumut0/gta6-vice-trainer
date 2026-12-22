#include <bit>
#include <cstdio>
#include <algorithm>
#include <cstdlib>
#include <vector>

#include "../vice-reference/src/vitals.cpp"
#include "emotes_stub.h"

#define CHECK(x) do { if (!(x)) { std::printf("Failed on line %d\n", __LINE__); std::exit(2); } } while (0)

namespace {
void* mainFiber;
void* vitalsFiber;
uint64_t unavailableNative;
uint64_t nativeId;
uint64_t args[32];
int argc;
int health=30;
float stamina=6.f;
Ped player{1,0};
Hash heldWeapon=42;
bool weaponQueryWorks=true;
int clockWrites;
Ped partner{5,0};
Ped deletedPed{};
int deletes=0;
bool inVehicle=false;
uint64_t spawnedModel=0;
// Called vehicles: what the game says about each one.
bool carTest=false;
int ownedCars=0;
Entity drivenCar{}, occupiedCar{}, garageCar{}, keptCar{};
std::vector<uint64_t> deletedCars;

void WINAPI startVitals(void*) { runVitals(); }
void tick() { SwitchToFiber(vitalsFiber); }
void settle() { for (int i=0; i<12; ++i) tick(); } // a character change waits a few frames for the new ped
}

uint8_t* gameBase() { return nullptr; }
uint64_t nativeFailureCount() { return 0; }
bool padSticksRaw(float sticks[4]) { for (int i = 0; i < 4; ++i) sticks[i] = 0.f; return false; }
uint8_t padTriggersRaw() { return 0; }
int wheelTurned=0;
int rawWheelTake(){const int t=wheelTurned;wheelTurned=0;return t;}
bool rawMouseTake(long& dx, long& dy) { dx = dy = 0; return false; }
void larpMouseSettings(float& sensitivity, bool& invertY) { sensitivity = 1.f; invertY = false; }
VH_API void logLine(const char*) {}
VH_API void scriptWait(DWORD) { SwitchToFiber(mainFiber); }
VH_API BOOL nativeExists(uint64_t id) { return id!=unavailableNative; }
VH_API BOOL spawnPed(uint64_t model, Vector3, float, Ped* out) { spawnedModel=model; *out={77,0}; return TRUE; }
VH_API BOOL spawnVehicle(uint64_t, Vector3, float, Vehicle* out) { *out={88,0}; return TRUE; }
VH_API void nativeInit(uint64_t id) { nativeId=id; argc=0; }
VH_API void nativePush64(uint64_t arg) { args[argc++]=arg; }
VH_API uint64_t* nativeCall() {
    static uint64_t cells[16]{};
    cells[0]=0;
    cells[1]=0;
    if (carTest) switch (nativeId) {
    case 0x5C09919CEC2DCB5Dull: cells[0]=1; return cells;                                  // the player's inventory
    case 0x0368842118780FA2ull: cells[0]=uint64_t(ownedCars); return cells;                // cars of this model you own
    case 0x6DEF2C9A2589560Cull: cells[0]=vehicle_spawn::kStaticCatalog[0].model; return cells;
    case 0xE5D157829F6B52FEull: cells[0]=drivenCar.a; return cells;
    case 0x8F49AC9944BF22DDull: cells[0]=occupiedCar.a && args[0]==occupiedCar.a && int(args[2])==0 ? 9 : 0; return cells;
    case 0xA89B909E4BE89767ull: cells[0]=garageCar.a && args[0]==garageCar.a; return cells;
    case 0x492847A4521D779Dull: cells[0]=keptCar.a && args[0]==keptCar.a ? 3 : 7; return cells;
    case 0x42E65B68B32C7387ull: deletedCars.push_back(reinterpret_cast<Entity*>(args[0])->a); return cells;
    }
    switch (nativeId) {
    case 0x6471F11FF69D8A77ull: cells[0]=player.a; break;
    case 0x92E8F3C3EA28A89Full: cells[0]=120; break;
    case 0x158C3F087DC97878ull: cells[0]=health; break;
    case 0x742054EA53D89812ull: health=static_cast<int>(args[2]); break;
    case 0x49EC11AA34BD501Dull: cells[0]=std::bit_cast<uint32_t>(100.f); break;
    case 0x76C5574A88A5E358ull: cells[0]=std::bit_cast<uint32_t>(stamina); break;
    case 0x76405DE098A97F2Full: stamina=std::bit_cast<float>(static_cast<uint32_t>(args[2])); break;
    case 0x465FE2ABC5781BB4ull:
        // A failed query may still touch the out parameter.
        *reinterpret_cast<Hash*>(args[2])=heldWeapon;
        cells[0]=weaponQueryWorks;
        break;
    case 0x04D21127C5AD3A60ull: ++clockWrites; break;
    case 0xD1F0E9882BD42914ull: cells[0]=args[0]!=0; break;                 // DOES_ENTITY_EXIST
    case 0x622A2E49ED7C4747ull: case 0x292E82253C0F6216ull: cells[0]=1; break;  // model loaded, model is a ped
    case 0xE2DA35F466854298ull: cells[0]=inVehicle; break;                  // IS_PED_IN_ANY_VEHICLE
    case 0xDA47D31E9BE29968ull: cells[0]=partner.a; break;                  // VI_GET_SECONDARY_PLAYER_PED
    case 0x273014C35F437051ull: cells[0]=1; break;                          // the new ped is ready to draw
    case 0x0AB768C90340657Cull: player={args[1],args[2]}; cells[0]=1; break;   // CHANGE_PLAYER_TO_PED
    case 0x066C9A3A33F10EBFull: deletedPed=*reinterpret_cast<Ped*>(args[0]); ++deletes; break;  // DELETE_PED
    }
    return cells;
}

// A new vehicle removes the ones called before it, never one that is in use or that became the player's own.
void calledVehicles() {
    using namespace vehicle_extras;
    carTest=true;
    const Ped me{1,0};
    const auto arrive=[&](uint64_t id){deletedCars.clear();vehicleArrived(me,Entity{id,0});};
    const auto went=[](std::vector<uint64_t> want){return deletedCars==want;};
    extension::activeOptions[extras::CleanSpawned]=1;
    called.clear();
    arrive(101); CHECK(went({}));
    arrive(102); CHECK(went({101}));
    drivenCar={102,0}; arrive(103); CHECK(went({}));
    drivenCar={}; arrive(104); CHECK(went({102,103}));
    occupiedCar={104,0}; arrive(105); CHECK(went({}));
    occupiedCar={}; garageCar={104,0}; arrive(106); CHECK(went({105}));
    garageCar={}; keptCar={106,0}; arrive(107); CHECK(went({104}));
    keptCar={}; called.clear();
    // Saved as the player's own after it was called: one more of its model is owned now, so it stays for good.
    arrive(111); ownedCars=1; arrive(112); CHECK(went({}));
    arrive(113); CHECK(went({112}));
    CHECK(std::ranges::any_of(called,[](const Called& c){return c.vehicle.a==111;}));
    ownedCars=-1; arrive(114); CHECK(went({})); // the game cannot say: in doubt they stay
    ownedCars=0; called.clear();
    extension::activeOptions[extras::CleanSpawned]=0;
    arrive(121); arrive(122); CHECK(went({}));
    called.clear();
    carTest=false;
}

int main() {
    calledVehicles();
    mainFiber=ConvertThreadToFiber(nullptr);
    CHECK(mainFiber);
    vitalsFiber=CreateFiber(0,startVitals,nullptr);
    CHECK(vitalsFiber);
    CHECK(!vitalsControl(1));
    tick();
    CHECK(vitalsControl(1));
    tick();
    CHECK(health==120 && stamina==6.f && vitalsControl(5)==1);
    health=50;
    CHECK(vitalsControl(2));
    tick();
    CHECK(stamina==100.f && health==50 && vitalsControl(5)==2);
    CHECK(vitalsControl(3));
    stamina=20.f;
    tick();
    CHECK(stamina==100.f && vitalsControl(4));
    CHECK(vitalsControl(3));
    stamina=20.f;
    tick();
    CHECK(stamina==20.f);

    CHECK(inventoryControl(3,heldWeapon)==1);
    weaponQueryWorks=false;
    tick();
    CHECK(inventoryControl(3,heldWeapon)==0);
    player={2,0};
    tick();
    CHECK(inventoryControl(3,heldWeapon)==0);

    CHECK(vitalsControl(2));
    player={};
    tick();
    CHECK(vitalsControl(5)==-1 && !vitalsControl(0));
    DeleteFiber(vitalsFiber);

    unavailableNative=0x158C3F087DC97878ull;
    player={1,0};
    vitalsFiber=CreateFiber(0,startVitals,nullptr);
    CHECK(vitalsFiber);
    tick();
    CHECK(vitalsControl(0) && !vitalsControl(1) && vitalsControl(2));
    CHECK(extraControl(0,extras::Clock,0)==1);
    tick();
    CHECK(extraControl(2,0,0)==extras::Clock+1 && clockWrites==1);

    // Playing as a ped model, then yourself again: the made ped is removed once you leave it.
    uint64_t model=0;
    const Ped madePed{77,0}, ownPed{1,0};
    CHECK(playerModelSwap(0xABCull)==1 && playerModelSwap(0xABCull)==0);
    settle();
    CHECK(playerModelResult()==1 && spawnedModel==0xABCull && player==madePed);
    CHECK(playerModelState(&model)==1 && model==0xABCull && deletes==0);
    CHECK(playerModelSwap(0)==1);
    settle();
    CHECK(playerModelResult()==2 && player==ownPed && deletes==1 && deletedPed==madePed);
    CHECK(playerModelState(&model)==0 && model==0);
    // Already yourself.
    CHECK(playerModelSwap(0)==1);
    settle();
    CHECK(playerModelResult()==-9);
    // The other lead, and back: nothing is removed.
    CHECK(playerModelSwap(1)==1);
    settle();
    CHECK(playerModelResult()==1 && player==partner && playerModelState(&model)==1 && model==0);
    CHECK(playerModelSwap(0)==1);
    settle();
    CHECK(playerModelResult()==2 && player==ownPed && deletes==1);
    // A model while you sit in a vehicle is refused.
    inVehicle=true;
    CHECK(playerModelSwap(0xABCull)==1);
    settle();
    CHECK(playerModelResult()==-3 && player==ownPed);
    inVehicle=false;
    DeleteFiber(vitalsFiber);
    CHECK(ConvertFiberToThread());
    std::puts("Vitals action, availability, weapon query and player model checks passed");
}
