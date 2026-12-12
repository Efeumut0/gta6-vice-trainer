#include <bit>
#include <cstdio>
#include <cstdlib>

#include "../vice-reference/src/vitals.cpp"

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

void WINAPI startVitals(void*) { runVitals(); }
void tick() { SwitchToFiber(vitalsFiber); }
}

uint8_t* gameBase() { return nullptr; }
uint64_t nativeFailureCount() { return 0; }
bool padSticksRaw(float sticks[4]) { for (int i = 0; i < 4; ++i) sticks[i] = 0.f; return false; }
int wheelTurned=0;
int rawWheelTake(){const int t=wheelTurned;wheelTurned=0;return t;}
bool rawMouseTake(long& dx, long& dy) { dx = dy = 0; return false; }
void larpMouseSettings(float& sensitivity, bool& invertY) { sensitivity = 1.f; invertY = false; }
VH_API void logLine(const char*) {}
VH_API void scriptWait(DWORD) { SwitchToFiber(mainFiber); }
VH_API BOOL nativeExists(uint64_t id) { return id!=unavailableNative; }
VH_API BOOL spawnPed(uint64_t model, Vector3, float, Ped* out) { spawnedModel=model; *out={77,0}; return TRUE; }
VH_API void nativeInit(uint64_t id) { nativeId=id; argc=0; }
VH_API void nativePush64(uint64_t arg) { args[argc++]=arg; }
VH_API uint64_t* nativeCall() {
    static uint64_t cells[16]{};
    cells[0]=0;
    cells[1]=0;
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
    case 0x0AB768C90340657Cull: player={args[1],args[2]}; cells[0]=1; break;   // CHANGE_PLAYER_TO_PED
    case 0x066C9A3A33F10EBFull: deletedPed=*reinterpret_cast<Ped*>(args[0]); ++deletes; break;  // DELETE_PED
    }
    return cells;
}

int main() {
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
    tick();
    tick();
    CHECK(playerModelResult()==1 && spawnedModel==0xABCull && player==madePed);
    CHECK(playerModelState(&model)==1 && model==0xABCull && deletes==0);
    CHECK(playerModelSwap(0)==1);
    tick();
    CHECK(playerModelResult()==2 && player==ownPed && deletes==1 && deletedPed==madePed);
    CHECK(playerModelState(&model)==0 && model==0);
    // Already yourself.
    CHECK(playerModelSwap(0)==1);
    tick();
    CHECK(playerModelResult()==-9);
    // The other lead, and back: nothing is removed.
    CHECK(playerModelSwap(1)==1);
    tick();
    CHECK(playerModelResult()==1 && player==partner && playerModelState(&model)==1 && model==0);
    CHECK(playerModelSwap(0)==1);
    tick();
    CHECK(playerModelResult()==2 && player==ownPed && deletes==1);
    // A model while you sit in a vehicle is refused.
    inVehicle=true;
    CHECK(playerModelSwap(0xABCull)==1);
    tick();
    CHECK(playerModelResult()==-3 && player==ownPed);
    inVehicle=false;
    DeleteFiber(vitalsFiber);
    CHECK(ConvertFiberToThread());
    std::puts("Vitals action, availability, weapon query and player model checks passed");
}
