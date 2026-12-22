#define VICEHOOK_BUILDING
#include "../vice-reference/sdk/inc/natives.h"
#include <algorithm>
#include <atomic>
#include <windows.h>
#include <psapi.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <vector>
#include "emotes_stub.h"
std::atomic<bool> ready{true};
uint64_t currentId, failures, badId;
bool entityAvailable=true;
uint64_t nativeFailureCount(){return failures;}
// The relationship object: a pointer at gameBase()+0x0A94B7A8 to fields at 0x188, 0x18C and 0x191.
alignas(16) uint8_t relationshipObjectBytes[0x200]{};
float relationshipValue=40.f;
int relationshipGradeSet=-1;
int criminalRaw=2, criminalTransitions=0;
int ragdollAllowed=-1, knockOff=-1;
uint8_t* gameBase(){
    static uint8_t* image=[]{
        auto* bytes=new uint8_t[0x0A94B7A8+8]{};
        const uintptr_t object=reinterpret_cast<uintptr_t>(relationshipObjectBytes);
        std::memcpy(bytes+0x0A94B7A8,&object,sizeof(object));
        return bytes;
    }();
    return image;
}

uint64_t args[32], xyz[2], weather, stars;
int n;
int wakes=0, boosts=0, restoredPlayer=0;
uint64_t maxStamina=0x42c80000,currentStamina=0x41000000;
bool awake=false;
Entity occupied{1,0};
Entity rayTarget{2,0}, alarmWrite{}, seatWrite{}, trackerWrite{};
Entity driver{1,0}, nitroWrite{};
bool ignoreSeatWrites=false;
int nitroFills=0, vitalWrites=0, failedVital=-1;
bool alarmActive=true;
int rayState=2;
bool missNextRay=false, currentRayMisses=false;

bool ignoreWrites=false;
uint64_t speedBits=0;
Vector3 vehicleVelocity{};
uint64_t fogReveals=0, fogUpdates=0, fogWrongMap=0;
float fogMaxX=-1e9f, fogMaxY=-1e9f;
int gameTimer=0, placeMoves=0, frozenNow=0;
bool timerStopped=false;
int camRendering=1, camExistsAnswer=1, renderOn=0, camsMade=0;
unsigned blockedMovement=0;
float controlLook=0.f, camYaw=0.f, camPitch=0.f, timeScale=1.f;
long mouseDX=0, mouseDY=0;
float padSticks[4]{};
bool padConnected=false;
int wheelTurned=0;
// Rapid fire: answers only while rapidTest is on, so the other checks keep theirs.
bool rapidTest=false, shootingNow=false, seatedNow=false, aimingNow=false, driveByNow=false;
int bullets=0;
uint8_t padTriggers=0;
uint32_t controlPressed=0, weaponInHand=0x11111111u;
Vector3 bulletFrom{};
uint8_t padTriggersRaw(){return padTriggers;}
uint64_t loadingScreen=0, fadedOut=0;
int rawWheelTake(){const int t=wheelTurned;wheelTurned=0;return t;}
bool rawMouseTake(long& dx,long& dy){dx=mouseDX;dy=mouseDY;mouseDX=mouseDY=0;return dx||dy;}
bool padSticksRaw(float sticks[4]){std::memcpy(sticks,padSticks,sizeof(padSticks));return padConnected;}
void larpMouseSettings(float& sensitivity,bool& invertY){sensitivity=1.f;invertY=false;}
int groundState=-1; // -1: the default answer, 0: no ground yet, 1: ground at groundZ
float groundZ=0.f;
// The newer features' small world: only while newTest is on. Every call is noted; people and cars live in `things`.
struct Thing { Vector3 at{}; bool car=false, dead=false, gone=false, gravity=true, safe=false, hidden=false, frozen=false; Vector3 speed{}; int launched=0; uint64_t population=0; Entity driver{}; };
bool newTest=false;
std::map<uint64_t,Thing> things;
std::map<uint64_t,uint64_t> answers;        // what a call returns, when it matters
std::map<uint64_t,std::vector<uint64_t>> lastArgs;
std::map<uint64_t,int> calls;
float healthNow=100.f, vestNow=-1.f;
bool overWater=false, playerInAir=false; float waterLevel=0.f, heightNow=0.f;
float floorLevel=0.f, wallAt=1e6f; bool swimmingNow=false; Vector3 rayFrom{}, rayTo{}; // flat ground, a wall across the way north
Vector3 strikeEnd{}; bool strikeHit=true;
struct NearList { uint64_t head[2]{}; uint64_t count=0; uint64_t other[2]{}; Entity items[16]{}; } nearPeds, nearCars;
static_assert(offsetof(NearList,items)==0x28);
template<class T> uint64_t bits(T v){uint64_t out=0;std::memcpy(&out,&v,sizeof(v));return out;}
bool newNative(uint64_t* cells);
VH_API void nativeInit(uint64_t id){currentId=id;n=0;}
VH_API void nativePush64(uint64_t v){args[n++]=v;}
VH_API BOOL nativeExists(uint64_t id){return id!=badId;}
VH_API void logLine(const char*) {}
VH_API BOOL spawnPed(uint64_t, Vector3 at, float, Ped* out);
VH_API uint64_t* nativeCall(){
    static uint64_t cells[16]{};
    cells[0]=entityAvailable?1:0;cells[1]=0;
    if(currentId==badId)++failures;
    if(newTest && newNative(cells)) return cells;
    if(rapidTest) switch(currentId){
    case 0x32F80E5ECB9E97D7ull: cells[0]=shootingNow; return cells;
    case 0xE2DA35F466854298ull: cells[0]=seatedNow; return cells;
    case 0xB41E31626C906982ull: cells[0]=aimingNow; return cells;
    case 0xE4070D404D3F7933ull: cells[0]=driveByNow; return cells;
    case 0x6A8DA5B50C5DE432ull: cells[0]=controlPressed && uint32_t(args[1])==controlPressed; return cells;
    case 0x465FE2ABC5781BB4ull: *reinterpret_cast<uint32_t*>(args[2])=weaponInHand; cells[0]=1; return cells;
    case 0x389F90D37989AB34ull: ++bullets; std::memcpy(&bulletFrom,args,sizeof(bulletFrom)); return cells;
    }
    switch(currentId){
    case 0xA99134918CCB7BFDull: {
        ++fogReveals;
        if (args[2]!=0x36548962u) ++fogWrongMap;
        Vector3 at;std::memcpy(&at,args,sizeof(at));
        fogMaxX=(std::max)(fogMaxX,at.x);fogMaxY=(std::max)(fogMaxY,at.y);
        break;
    }
    case 0x0815AC2C9CD55EF4ull: ++fogUpdates; if (args[1]!=0x36548962u) ++fogWrongMap; break;
    case 0xE5D157829F6B52FEull: cells[0]=entityAvailable ? occupied.a : 0; break;
    case 0x13D4BE90ACAD1FDAull: case 0x7A22D9359FD97A42ull: cells[0]=0; break;
    case 0xC22B06F181160A27ull:
        currentRayMisses=missNextRay;
        missNextRay=false;
        cells[0]=7;
        break;
    case 0xAEF704E212175383ull:
        cells[0]=rayState;
        if (rayState==2) {
            const auto hit=currentRayMisses ? Entity{} : rayTarget;
            *reinterpret_cast<BOOL*>(args[1])=hit.valid();
            *reinterpret_cast<Entity*>(args[4])=hit;
        }
        break;
    case 0xAF1B44ADE11A2AB3ull:
        alarmWrite={args[0],args[1]};
        if (!ignoreWrites) alarmActive=args[2]!=0;
        break;
    case 0xBADBA0A62170658Bull: cells[0]=alarmActive; break;
    case 0x61E3F9C208A4F29Dull:
        seatWrite={args[2],args[3]};
        if (!ignoreWrites && !ignoreSeatWrites) {occupied=seatWrite;driver={args[0],args[1]};}
        break;
    case 0x8F49AC9944BF22DDull:
        cells[0]=Entity{args[0],args[1]}==occupied ? driver.a : 0;
        break;
    case 0x355B131B1FAD3E4Eull:
        cells[0]=entityAvailable && (Entity{args[0],args[1]}!=occupied || !driver.valid());
        break;
    case 0xF8608BD96BB7A1E7ull:
        nitroWrite={args[0],args[1]}; ++nitroFills;
        break;
    case 0xBAF45734DD937C4Eull: trackerWrite={args[0],args[1]}; break;
    case 0x81CC3E91BDEEC47Aull: case 0xBC4DDF7E6F240053ull: cells[0]=0x447a0000;break;
    case 0xAE9F3C41A9C67419ull: cells[0]=0x3f800000;break;
    case 0x0F1DF8CF8EFCEE52ull: awake=true;++wakes;break;
    case 0x60ED09180606D50Bull: if(args[2] && awake)++boosts;if(!ignoreWrites && (!args[2] || awake))speedBits=args[2];break;
    case 0x5AF5C62EF7A407F0ull: if(args[2]==0x3f800000)restoredPlayer=int(args[0]);break;
    case 0x49EC11AA34BD501Dull:cells[0]=maxStamina;break;
    case 0x76C5574A88A5E358ull:cells[0]=currentStamina;break;
    case 0x76405DE098A97F2Full:if(!ignoreWrites)currentStamina=maxStamina;break;
    case 0x5ACC207E04945AEFull: cells[0]=speedBits;break;
    case 0x95BE623A0D24F67Eull: std::memcpy(cells,&vehicleVelocity,sizeof(vehicleVelocity));break;
    case 0x91692E90E3664484ull: if (!ignoreWrites) std::memcpy(&vehicleVelocity,args+2,sizeof(vehicleVelocity));break;

    case 0x90E741FD01D39097ull: std::memcpy(cells,&relationshipValue,sizeof(float));break;
    case 0xE511D254B392363Dull:
        // The game keeps a value only inside the bounds and while unblocked.
        if (!relationshipObjectBytes[0x191] && int(args[0])<=*reinterpret_cast<int*>(relationshipObjectBytes+0x188) &&
            int(args[0])>=*reinterpret_cast<int*>(relationshipObjectBytes+0x18C)) relationshipValue=float(int(args[0]));
        break;
    case 0x3F29BC097139E9E0ull: relationshipGradeSet=int(args[0]);break;
    case 0xA95AB1D54ED7C88Full: ragdollAllowed=int(args[2]);break; // ped (two cells), toggle
    case 0xE4B883B7859ACA96ull: knockOff=int(args[2]);break;
    case 0x6BB683FC651CCE47ull: cells[0]=0xD058819Fu;break;
    case 0x6FD083FFCF8D1155ull: cells[0]=uint64_t(criminalRaw);break;
    case 0x8E7E5529D775CC9Full: cells[0]=0;break;
    case 0x708516B9C4A33070ull:
        ++criminalTransitions;
        if (!ignoreWrites) criminalRaw=uint32_t(args[1])==0xA03E7082u ? (criminalRaw==2?4:criminalRaw==4?5:7) :
            (criminalRaw==7?5:criminalRaw==5?4:2);
        break;
    case 0xDA47D31E9BE29968ull: cells[0]=entityAvailable?3:0;break;
    case 0x6C660BB25792A0F9ull: std::memcpy(cells,xyz,sizeof(xyz));break;
    case 0x4F1ED7B7E7660CD7ull:{
        Vector3 v;std::memcpy(&v,xyz,sizeof(v));v.y+=5;std::memcpy(cells,&v,sizeof(v));break;
    }
    case 0x582C0998B0981713ull: if(!timerStopped)++gameTimer; cells[0]=uint64_t(gameTimer); break;
    case 0x294E68AB82610485ull: frozenNow=int(args[2]); break;
    case 0x3AC92C60BBEA0759ull: cells[0]=uint64_t(camRendering); break; // IS_CAM_RENDERING
    case 0x89B028FBEAC52BA8ull: cells[0]=uint64_t(camExistsAnswer); break; // DOES_CAM_EXIST
    case 0x1B6BD1B0CCD7EE98ull: if(args[0]) ++renderOn; break; // RENDER_SCRIPT_CAMS
    case 0x15B993B9A8320786ull: ++camsMade; cells[0]=uint64_t(camsMade); break; // CREATE_CAMERA
    case 0xED7FFEF28849EDACull: cells[0]=0; break; // IS_LOOK_INVERTED
    case 0xACD84A9C13C36472ull: // GET_CONTROL_NORMAL: look as set (a script blocking it reads 0), no move
        std::memcpy(cells,&controlLook,sizeof(float));
        if(args[1]!=0xA987235Fu && args[1]!=0xD2047988u) cells[0]=0;
        break;
    case 0xF863094301664992ull:
        if(args[0]==0 && args[1]==0x4D8FB4C1u) blockedMovement|=1;
        if(args[0]==0 && args[1]==0xFDA83190u) blockedMovement|=2;
        break;
    case 0xAF7AB7A9697D509Full: std::memcpy(&timeScale, args, sizeof(timeScale)); break;
    case 0xA7D6A859FDAD2D4Aull: {Vector3 r{camPitch,0.f,camYaw,0.f};std::memcpy(cells,&r,sizeof(r));break;} // GET_GAMEPLAY_CAM_ROT
    case 0x9CE61954D5D63565ull: // GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD: the height goes to the next to last argument
        if(groundState>=0) cells[0]=uint64_t(groundState);
        if(groundState==1) std::memcpy(reinterpret_cast<void*>(args[n-2]),&groundZ,sizeof(groundZ));
        break;
    case 0x6F9A64F38E2B40A7ull: cells[0]=loadingScreen; break;
    case 0x20D007B80AB8D37Full: cells[0]=fadedOut; break;
    case 0xAD6886E212DF34E0ull: cells[0]=0; break; // no character switch
    case 0xF9F5FD94F97BC258ull: case 0x53E25C7ADC65CCAEull:
        if(currentId==0x53E25C7ADC65CCAEull)++placeMoves;
        if(!ignoreWrites)std::memcpy(xyz,args+2,sizeof(xyz));break;
    case 0x6D738559B1B46693ull: if(!ignoreWrites)stars=0;break;
    case 0x88C97E5E37D82C5Full: if(!ignoreWrites)stars=args[2];break;
    case 0xF6740262543ACD06ull: cells[0]=stars;break;
    case 0x01F6A4A5A6E8B0E5ull: if(!ignoreWrites)weather=args[0];break;
    case 0x09D5557CAEFDE2C9ull: cells[0]=weather;break;
    case 0x9B2B5774602469A3ull: cells[0]=0x42c80000;break;
    case 0x8A0D044446E8FB87ull: cells[0]=int(args[2])==failedVital ? 0 : 0x42c80000;break;
    case 0xC3357AF4A6E5DEC9ull: ++vitalWrites;break;
    }
    return cells;
}
// Stands in for the game: true when the call is answered here.
bool newNative(uint64_t* cells){
    ++calls[currentId];
    lastArgs[currentId].assign(args,args+n);
    const auto thing=[&]()->Thing*{const auto at=things.find(args[0]);return at==things.end()?nullptr:&at->second;};
    cells[0]=cells[1]=0;
    if(const auto a=answers.find(currentId);a!=answers.end()){cells[0]=a->second;return true;}
    Thing* t=thing();
    switch(currentId){
    case 0xD1F0E9882BD42914ull: cells[0]=t && !t->gone; return true; // DOES_ENTITY_EXIST
    case 0xD225B15A307E896Eull: cells[0]=t && !t->car; return true; // IS_ENTITY_A_PED
    case 0xA03313B33C26950Bull: cells[0]=t && t->car; return true;
    case 0x18AFB44582A4E077ull: cells[0]=t && t->dead; return true;
    case 0x492847A4521D779Dull: cells[0]=t?t->population:0; return true;
    case 0x6C660BB25792A0F9ull: if(t)std::memcpy(cells,&t->at,sizeof(t->at)); return true;
    case 0x91692E90E3664484ull: if(t){std::memcpy(&t->speed,args+2,sizeof(t->speed));++t->launched;} return true;
    case 0x95BE623A0D24F67Eull: if(t)std::memcpy(cells,&t->speed,sizeof(t->speed)); return true;
    case 0x5EF7C058F31248D7ull: if(t)t->gravity=args[2]!=0; return true;
    case 0x294E68AB82610485ull: if(t)t->frozen=args[2]!=0; return true;
    case 0x53E25C7ADC65CCAEull: if(t)std::memcpy(&t->at,args+2,sizeof(t->at)); return true;
    case 0xED6A4B3D621CD89Cull: cells[0]=swimmingNow; return true;
    case 0x5CE1AA79C886F927ull: std::memcpy(&rayFrom,args,sizeof(rayFrom)); std::memcpy(&rayTo,args+2,sizeof(rayTo)); cells[0]=11; return true;
    case 0x3BD903475A3C78C9ull: if(t)t->safe=args[2]!=0; return true;
    case 0x37B27ED0E86B4B03ull: if(t)t->hidden=args[2]==0; return true;
    case 0x805BFB3500369134ull: cells[0]=t && !t->hidden; return true;
    case 0x42E65B68B32C7387ull: things[reinterpret_cast<Entity*>(args[0])->a].gone=true; return true; // DELETE_ENTITY
    case 0x8173B594DC070A03ull: case 0x05DEF27D30079634ull: {
        NearList& list=currentId==0x8173B594DC070A03ull?nearPeds:nearCars;
        list.count=0;
        for(const auto& [id,other]:things)
            if(id!=args[0] && !other.gone && other.car==(&list==&nearCars) && list.count<16) list.items[list.count++]={id,0};
        *reinterpret_cast<uint64_t*>(args[2])=reinterpret_cast<uint64_t>(&list);
        return true;
    }
    case 0x8F49AC9944BF22DDull: if(t && int(args[2])==-1){cells[0]=t->driver.a;cells[1]=t->driver.b;} return true;
    case 0xE5D157829F6B52FEull: for(const auto& [id,c]:things)if(c.car && !c.gone && c.driver.a==args[0])cells[0]=id; return true;
    case 0xE2DA35F466854298ull: for(const auto& [id,c]:things)if(c.car && !c.gone && c.driver.a==args[0])cells[0]=1; return true;
    case 0xB68DFF497791C813ull: cells[0]=playerInAir; return true;
    case 0x5F709C16F2C4A451ull: cells[0]=bits(heightNow); return true;
    case 0x158C3F087DC97878ull: cells[0]=uint64_t(int(healthNow)); return true;
    case 0x742054EA53D89812ull: healthNow=float(int(args[2])); return true;
    case 0x8A0D044446E8FB87ull: cells[0]=bits(int(args[2])==1?vestNow:100.f); return true;
    case 0xC3357AF4A6E5DEC9ull: if(int(args[3])==1)std::memcpy(&vestNow,args+2,sizeof(vestNow)); return true;
    case 0xA44F6468DBED263Full: {const Vector3 v{0,1,0};std::memcpy(cells,&v,sizeof(v));return true;} // facing north
    case 0x566D8862467FF9E2ull: case 0xA7E3A4AAB81B1688ull: cells[0]=1; return true; // human, limp
    case 0x5D9D3FC0230C96F5ull: if(overWater)*reinterpret_cast<float*>(args[2])=waterLevel; cells[0]=overWater; return true;
    case 0x465FE2ABC5781BB4ull: *reinterpret_cast<uint32_t*>(args[2])=0xA2719263u; cells[0]=1; return true;
    case 0x60ED09180606D50Bull: if(t)t->speed.y=[]{float s;std::memcpy(&s,args+2,4);return s;}(); return true;
    case 0xC22B06F181160A27ull: cells[0]=9; return true;
    case 0xAEF704E212175383ull:
        if(args[0]==11) {
            const bool down=rayFrom.z>floorLevel && rayTo.z<=floorLevel, wall=rayFrom.y<wallAt && rayTo.y>=wallAt;
            const Vector3 at=down?Vector3{rayFrom.x,rayFrom.y,floorLevel}:Vector3{rayFrom.x,wallAt,rayFrom.z}, normal=down?Vector3{0,0,1}:Vector3{0,-1,0};
            *reinterpret_cast<uint64_t*>(args[1])=down||wall;
            std::memcpy(reinterpret_cast<void*>(args[2]),&at,sizeof(at)); std::memcpy(reinterpret_cast<void*>(args[3]),&normal,sizeof(normal));
            cells[0]=2; return true;
        }
        *reinterpret_cast<BOOL*>(args[1])=strikeHit; std::memcpy(reinterpret_cast<void*>(args[2]),&strikeEnd,sizeof(strikeEnd));
        cells[0]=2; return true;
    case 0xF6740262543ACD06ull: cells[0]=stars; return true;
    case 0x6D738559B1B46693ull: stars=0; return true;
    case 0x88C97E5E37D82C5Full: stars=args[2]; return true;
    case 0x01F6A4A5A6E8B0E5ull: weather=args[0]; return true;
    case 0x09D5557CAEFDE2C9ull: cells[0]=weather; return true;
    case 0xA7D6A859FDAD2D4Aull: {const Vector3 r{camPitch,0.f,camYaw,0.f};std::memcpy(cells,&r,sizeof(r));return true;}
    }
    return true; // everything else reads 0
}
VH_API BOOL spawnPed(uint64_t, Vector3 at, float, Ped* out){
    const uint64_t id=500+things.size();
    things[id]={at}; *out={id,0};
    return TRUE;
}
namespace vehicle_access {
uintptr_t resolve_checked(Entity) { return 0; } // no memory behind the test's entities
constexpr int unavailable=-6, no_tracker=-10, fixed_tracker=-11;
struct LockState { uint32_t doors=2, engine=0x2000; };
Entity unlockWrite{};
Entity nearby{3,0};
uint32_t targetGeneration=0;
bool identity(Entity vehicle,uint32_t& handle) {
    if (!vehicle.valid()) return false;
    handle=static_cast<uint32_t>(vehicle.a)+targetGeneration;
    return true;
}
bool nearest(Vector3,Entity,Entity& target) {
    if (entityAvailable) target=nearby;
    return true;
}
bool read_lock(Entity vehicle,LockState& lock) {
    if (vehicle==unlockWrite && !ignoreWrites) lock={1,0};
    return true;
}
bool unlocked(const LockState& lock) {return lock.doors==1 && !(lock.engine&0x3000);}
bool unlock(Entity vehicle) {unlockWrite=vehicle; return true;}
bool set_run_multiplier(Entity,float) {return false;}
int read_tracker(Entity vehicle,uint32_t& part,uint32_t& handle) {
    if (!identity(vehicle,handle)) return unavailable;
    part=42;
    return trackerWrite==vehicle ? no_tracker : 1;
}
}
static ULONGLONG testMillis=10000;
// The free camera reads input only while one of the game's windows is in front: a window of this process.
static HWND testWindow(){
    static HWND window=CreateWindowExW(0,L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);
    return window;
}
#define GetTickCount64() testMillis
#define GetForegroundWindow() testWindow()
static int heldKey = 0;
#define GetAsyncKeyState(vk) ((vk) == heldKey ? 0x8000 : 0)
#include "../vice-reference/src/extras.inc"
#undef GetAsyncKeyState
#undef GetForegroundWindow
#undef GetTickCount64
#include "../vice-reference/src/restore_stamina.inc"
int checks;
void check(bool condition,int id,int choice){
    ++checks;
    if(!condition){std::fprintf(stderr,"Failed at id %d choice %d\n",id,choice);std::exit(1);}
}
int main(){
    using namespace extras;
    Ped player{1,0};
    for(int id=0;id<Count;++id){
        int total=(std::max)(features[id].count,1);
        for(int opt=0;opt<total;++opt){
            if (id==SelectVehicleTarget || id==Nearest || id==Relationship || id==CriminalRecord ||
                id==Freecam || id==FreecamPause || id==FreecamTeleport || id==RevealMap || id==DiscoverPlaces ||
                id>=PoliceIgnore) continue; // the newer ones have their own checks at the end
            entityAvailable=id!=Launch;
            check(extraControl(0,id,opt)==1,id,opt);
            check(extraControl(0,id,opt)==0,id,opt);
            extension::tick(player);
            extension::tick(player);
            check(extraControl(2,0,0)==id+1,id,opt);
            check(extraControl(1,id,0)==opt,id,opt);
            check(extraControl(2,0,0)==0,id,opt);
        }
        check(!extraControl(0,id,total),id,total);
    }
    entityAvailable=false;
    check(extension::apply(Repair,0,player)==-2,Repair,0);
    check(extension::apply(Partner,0,player)==-4,Partner,0);
    check(extension::apply(Nearest,0,player)==-5,Nearest,0);
    check(extension::apply(Clock,0,{})==-1,Clock,0);
    entityAvailable=true;
    VEHICLE::SET_VEHICLE_FIXED(player);badId=currentId;
    check((extension::tick(player), extraControl(0,Repair,0) && (extension::tick(player),extraControl(2,0,0)==-6)),Repair,0);
    badId=0;
    check(extension::apply(Scatter,0,player)>0,Scatter,0);
    ignoreWrites=true;
    for (auto id:{Step,Stars}){
        check(extraControl(0,id,id==Step?0:1)==1,id,1);
        extension::tick(player);
        check(extraControl(2,0,0)==0,id,1);
        extension::pending.started-=1600;
        extension::tick(player);
        check(extraControl(2,0,0)==-7,id,1);
    }
    check(extraControl(0,Run,2)==1,Run,2);
    testMillis+=6000;
    check(extraControl(2,0,0)==-9,Run,2);
    extension::tick(player);
    check(extraControl(1,Run,0)!=2,Run,2);
    check(extraControl(0,Run,2)==1,Run,2);
    extension::tick(Ped{17,0});
    check(extraControl(2,0,0)==-1,Run,2);
    check(wakes>=2 && boosts>=1,Boost,1);
    check(restoredPlayer==1 && extension::runOwner.a==17,Run,2);
    extension::releaseRun=true;extension::tick(Ped{17,0});
    check(restoredPlayer==17 && extraControl(1,Run,0)==0,Run,0);
    check(!restoreStamina(player),AllVitals,1);
    ignoreWrites=false;check(restoreStamina(player),AllVitals,2);
    maxStamina=0xbf800000;check(!restoreStamina(player),AllVitals,3);
    auto run = [&](Id id,int option,int ticks) {
        check(extraControl(0,id,option)==1,id,option);
        while (ticks--) extension::tick(player);
        return extraControl(2,0,0);
    };
    const Entity chosen{2,0};
    extension::tick(player);
    occupied={1,0};
    rayTarget=chosen;
    alarmActive=true;
    vehicle_access::unlockWrite={};
    trackerWrite={};
    missNextRay=true;
    check(run(SelectVehicleTarget,0,3)==SelectVehicleTarget+1,SelectVehicleTarget,0);
    check(extraControl(3,0,0)==1,SelectVehicleTarget,0);
    check(run(DisableAlarm,0,2)==DisableAlarm+1 && alarmWrite==chosen && !alarmActive,DisableAlarm,0);
    alarmActive=true;
    ignoreWrites=true;
    check(run(DisableAlarm,0,2)==0,DisableAlarm,0);
    testMillis+=1500;
    extension::tick(player);
    check(extraControl(2,0,0)==-7 && alarmActive,DisableAlarm,0);
    ignoreWrites=false;
    check(run(Doors,3,2)==Doors+1 && vehicle_access::unlockWrite==chosen,Doors,3);
    check(run(RemoveTracker,0,2)==RemoveTracker+1 && trackerWrite==chosen,RemoveTracker,0);
    check(run(Nearest,0,3)==Nearest+1 && seatWrite==chosen,Nearest,0);
    driver={};
    ignoreSeatWrites=true;
    check(run(Nearest,0,3)==0,Nearest,1);
    testMillis+=1600;
    extension::tick(player);
    check(extraControl(2,0,0)==-7,Nearest,1);
    ignoreSeatWrites=false;
    check(run(Nearest,0,3)==Nearest+1 && driver==player,Nearest,1);
    occupied={1,0};
    check(run(Nitro,1,1)==Nitro+1 && nitroWrite==chosen,Nitro,1);
    const int fills=nitroFills;
    testMillis+=600;
    extension::tick(player);
    check(nitroFills==fills+1 && nitroWrite==chosen,Nitro,2);
    ++vehicle_access::targetGeneration;
    check(run(Nitro,0,1)==Nitro+1 && extraControl(1,Nitro,0)==0,Nitro,0);
    --vehicle_access::targetGeneration;
    check(run(Nitro,1,1)==Nitro+1,Nitro,3);
    const int beforeLoss=nitroFills;
    ++vehicle_access::targetGeneration;
    testMillis+=600;
    extension::tick(player);
    check(extraControl(1,Nitro,0)==0 && nitroFills==beforeLoss,Nitro,3);
    --vehicle_access::targetGeneration;
    failedVital=1;
    vitalWrites=0;
    check(run(AllVitals,0,1)==partial_vitals && vitalWrites==6,AllVitals,4);
    failedVital=-1;
    occupied={1,0};
    seatWrite={};
    check(run(Nearest,0,1)==0,Nearest,0);
    ++vehicle_access::targetGeneration;
    extension::tick(player);
    check(extraControl(2,0,0)==vehicle_target::stale && !seatWrite.valid(),Nearest,0);
    occupied={};
    alarmWrite={};
    check(run(DisableAlarm,0,1)==vehicle_target::stale && !alarmWrite.valid(),DisableAlarm,0);
    occupied={1,0};
    rayTarget={};
    check(run(SelectVehicleTarget,0,1+vehicle_target::sample_count)==vehicle_target::no_hit,SelectVehicleTarget,0);
    check(run(DisableAlarm,0,2)==DisableAlarm+1 && alarmWrite==occupied,DisableAlarm,0);
    occupied={};
    check(run(ClearVehicleTarget,0,1)==ClearVehicleTarget+1,ClearVehicleTarget,0);
    check(run(Nearest,0,3)==Nearest+1 && seatWrite==vehicle_access::nearby,Nearest,0);
    vehicleVelocity={3,4,20,0};
    check(extraControl(4,0,0)==1 && extraControl(submit_action,CarJump,0)==1 &&
        extraControl(submit_action,CarJump,0)==1 && extraControl(submit_action,Clock,0)==1,CarJump,0);
    extension::tick(player);
    check(vehicleVelocity.x==3 && vehicleVelocity.y==4 && vehicleVelocity.z==34,CarJump,0);
    check(extraControl(tagged_results,0,0)==0,CarJump,1);
    extension::tick(player);
    check(vehicleVelocity.z==48,CarJump,1);
    extension::tick(player);
    const auto jump_result=(CarJump+1)*256+128+CarJump+1;
    check(extraControl(tagged_results,0,0)==jump_result,CarJump,2);
    check(extraControl(tagged_results,0,0)==jump_result,CarJump,3);
    check(extraControl(tagged_results,0,0)==(Clock+1)*256+128+Clock+1,Clock,0);
    check(extraControl(submit_action,CarJump,0)==1,CarJump,4);
    extension::tick(player);
    check(extraControl(2,0,0)==jump_speed_limit,CarJump,4);
    vehicleVelocity={3,4,0,0};
    ignoreWrites=true;
    check(extraControl(submit_action,CarJump,0)==1,CarJump,5);
    extension::tick(player);
    testMillis+=350;
    extension::tick(player);
    check(extraControl(2,0,0)==-7,CarJump,5);
    ignoreWrites=false;
    check(extraControl(4,1,0)==1 && extraControl(submit_action,Scatter,toggle_at_execution)==1 &&
        extraControl(submit_action,Scatter,toggle_at_execution)==duplicate_request,Scatter,1);
    check(extraControl(4,0,0)==1 && extraControl(submit_action,Scatter,toggle_at_execution)==1,Scatter,2);
    const int scatter_before=extraControl(1,Scatter,0);
    extension::tick(player);
    check(extraControl(1,Scatter,0)==!scatter_before && extraControl(2,0,0)==Scatter+1,Scatter,3);
    extension::tick(player);
    check(extraControl(1,Scatter,0)==scatter_before && extraControl(2,0,0)==Scatter+1,Scatter,4);
    for (size_t i=0; i<extension::maxQueueSize; ++i)
        check(extraControl(submit_action,Clock,0)==1,Clock,1);
    check(extraControl(submit_action,Clock,0)==queue_full,Clock,2);
    testMillis+=6000;
    for (size_t i=0; i<extension::maxQueueSize; ++i)
        check(extraControl(tagged_results,0,0)==(Clock+1)*256+128-9,Clock,3);
    check(extraControl(tagged_results,0,0)==0,Clock,4);
    ignoreWrites=false;
    // Relationship: the bounds are widened for the call and put back; the grade follows 250 ms later.
    *reinterpret_cast<int*>(relationshipObjectBytes+0x188)=50;
    *reinterpret_cast<int*>(relationshipObjectBytes+0x18C)=0;
    relationshipObjectBytes[0x191]=1;
    check(extraControl(submit_action,Relationship,5)==1,Relationship,5);
    extension::tick(player);
    check(extraControl(tagged_results,0,0)==0 && relationshipValue==100.f,Relationship,5);
    check(*reinterpret_cast<int*>(relationshipObjectBytes+0x188)==50 && relationshipObjectBytes[0x191]==1,Relationship,5);
    testMillis+=300;
    extension::tick(player);
    check(extraControl(tagged_results,0,0)==(Relationship+1)*256+128+Relationship+1 && relationshipGradeSet==3,Relationship,5);
    check(extraControl(submit_action,Relationship,2)==1,Relationship,2);
    extension::tick(player);testMillis+=300;extension::tick(player);
    check(extraControl(tagged_results,0,0)==(Relationship+1)*256+128+Relationship+1 && relationshipValue==90.f,Relationship,2);
    // The options run from lowest to highest: 0 sets zero, then -25, -10, +10, +25.
    check(extraControl(submit_action,Relationship,3)==1,Relationship,3);
    extension::tick(player);testMillis+=300;extension::tick(player);
    check(extraControl(tagged_results,0,0)==(Relationship+1)*256+128+Relationship+1 && relationshipValue==100.f,Relationship,3);
    check(extraControl(submit_action,Relationship,1)==1,Relationship,1);
    extension::tick(player);testMillis+=300;extension::tick(player);
    check(extraControl(tagged_results,0,0)==(Relationship+1)*256+128+Relationship+1 && relationshipValue==75.f,Relationship,1);
    check(extraControl(submit_action,Relationship,0)==1,Relationship,0);
    extension::tick(player);testMillis+=300;extension::tick(player);
    check(extraControl(tagged_results,0,0)==(Relationship+1)*256+128+Relationship+1 && relationshipValue==0.f,Relationship,0);
    // Criminal record: one game event per step until the level reads back.
    // Level 0 (game value 2) is the heaviest record: "Azalt" (1) moves toward a clean record,
    // "Artır" (0) cannot go past the heaviest.
    criminalRaw=2;
    check(extraControl(submit_action,CriminalRecord,1)==1,CriminalRecord,1);
    extension::tick(player);
    check(extraControl(tagged_results,0,0)==0 && criminalRaw==4,CriminalRecord,1);
    testMillis+=1600;
    extension::tick(player);
    check(extraControl(tagged_results,0,0)==(CriminalRecord+1)*256+128+CriminalRecord+1,CriminalRecord,1);
    criminalRaw=2;
    check(extraControl(submit_action,CriminalRecord,0)==1,CriminalRecord,0);
    extension::tick(player);
    check(extraControl(tagged_results,0,0)==(CriminalRecord+1)*256+128+level_limit,CriminalRecord,0);
    // "Artır" from a clean record (game value 7) steps toward a heavier one.
    criminalRaw=7;
    check(extraControl(submit_action,CriminalRecord,0)==1,CriminalRecord,0);
    extension::tick(player);
    check(extraControl(tagged_results,0,0)==0 && criminalRaw==5,CriminalRecord,0);
    testMillis+=1600;
    extension::tick(player);
    check(extraControl(tagged_results,0,0)==(CriminalRecord+1)*256+128+CriminalRecord+1,CriminalRecord,0);
    // No ragdoll also keeps the player in the vehicle (1 = never knocked off), and both come back on off.
    check(extraControl(submit_action,NoRagdoll,1)==1,NoRagdoll,1);
    extension::tick(player);
    check(ragdollAllowed==0 && knockOff==1,NoRagdoll,1);
    ragdollAllowed=knockOff=-1;
    testMillis+=800;
    extension::tick(player);
    check(ragdollAllowed==0 && knockOff==1,NoRagdoll,1);
    check(extraControl(submit_action,NoRagdoll,0)==1,NoRagdoll,0);
    extension::tick(player);
    check(ragdollAllowed==1 && knockOff==0,NoRagdoll,0);
    while(extraControl(tagged_results,0,0)!=0){}
    check(extension::apply(FreecamPause,1,player)==freecam_off,FreecamPause,0);
    // Free cam: teleporting needs the camera; the camera goes away when it is turned off.
    check(extraControl(submit_action,FreecamTeleport,0)==1,FreecamTeleport,0);
    extension::tick(player);
    check(extraControl(tagged_results,0,0)==(FreecamTeleport+1)*256+128+freecam_off,FreecamTeleport,0);
    check(extraControl(submit_action,Freecam,1)==1,Freecam,1);
    extension::tick(player);extension::tick(player);
    check(extraControl(tagged_results,0,0)==(Freecam+1)*256+128+Freecam+1 && extension::freecam.cam!=0,Freecam,1);
    {
        // A script holding the camera (a wardrobe, a cutscene): the look control reads 0 and the gameplay
        // camera stays inside its limits, but the mouse's own motion still turns the free camera.
        using extension::freecam;
        controlLook=0.f;
        testMillis+=16;extension::tick(player);
        float yaw=freecam.yaw;
        check(extension::apply(Slow,2,player)==Slow+1,Slow,2);
        check(extension::apply(FreecamPause,1,player)==FreecamPause+1,FreecamPause,1);
        const float initialPitch=freecam.pitch;
        camYaw=1.2f;camPitch=-0.3f;testMillis+=16;extension::tick(player);
        check(freecam.yaw==yaw && freecam.pitch==initialPitch,Freecam,11);
        check(timeScale==0.f,FreecamPause,2);
        camPitch=0.f;
        const Vector3 beforeMove=freecam.pos;
        blockedMovement=0;
        heldKey='W';
        testMillis+=100;extension::tick(player);
        heldKey=0;
        check(blockedMovement==3,Freecam,12);
        check(timeScale==0.f && (freecam.pos.x!=beforeMove.x || freecam.pos.y!=beforeMove.y),FreecamPause,6);
        mouseDX=100;testMillis+=16;extension::tick(player);
        check(std::fabs(freecam.yaw-(yaw-0.22f))<1e-4f && freecam.rawMouse,Freecam,2);
        mouseDY=-50;yaw=freecam.yaw;const float pitch=freecam.pitch;testMillis+=16;extension::tick(player);
        check(freecam.yaw==yaw && std::fabs(freecam.pitch-(pitch+0.11f))<1e-4f,Freecam,3);
        // Once the mouse is seen, the gameplay camera turning (LARP still steers it) is not counted again.
        camYaw=1.f;yaw=freecam.yaw;testMillis+=200;extension::tick(player);
        check(freecam.yaw==yaw,Freecam,4);
        // Just after the mouse moved, the look control (LARP's stick from that same mouse) is not added.
        mouseDX=10;testMillis+=16;extension::tick(player);
        yaw=freecam.yaw;controlLook=1.f;testMillis+=16;extension::tick(player);
        check(freecam.yaw==yaw,Freecam,5);
        // A scene can keep injecting look input well after the last raw mouse event.
        testMillis+=200;yaw=freecam.yaw;extension::tick(player);
        check(freecam.yaw==yaw,Freecam,6);
        // An Xbox pad's right stick turns it even when the look control is blocked, in place of the control.
        controlLook=0.f;padConnected=true;padSticks[2]=0.5f;
        yaw=freecam.yaw;testMillis+=100;extension::tick(player);
        check(std::fabs(freecam.yaw-(yaw-1.5707964f*0.1f*0.5f))<1e-4f,Freecam,7);
        padConnected=false;padSticks[2]=0.f;
        // Another camera takes the screen: the free camera takes it back, on every contested frame.
        camRendering=0;int before=renderOn;testMillis+=300;extension::tick(player);
        check(renderOn==before+1,Freecam,8);
        testMillis+=16;extension::tick(player);
        check(renderOn==before+2,Freecam,9);
        testMillis+=16;
        extension::tick(Ped{});
        check(renderOn==before+3 && extension::activeOptions[FreecamPause] && timeScale==0.f,FreecamPause,7);
        check(extension::apply(FreecamPause,0,Ped{})==FreecamPause+1 && timeScale==0.5f,FreecamPause,8);
        check(extension::apply(FreecamPause,1,Ped{})==FreecamPause+1,FreecamPause,9);
        camRendering=1;
        // A cleanup destroys every script camera: a new one takes its place.
        camExistsAnswer=0;before=camsMade;const int oldCam=freecam.cam;testMillis+=16;extension::tick(player);
        camExistsAnswer=1;
        check(camsMade==before+1 && freecam.cam!=oldCam && freecam.cam!=0 && extension::activeOptions[Freecam]==1,Freecam,10);
        camYaw=0.f;
        check(extension::apply(FreecamPause,0,player)==FreecamPause+1 && timeScale==0.5f,FreecamPause,3);
        check(extension::apply(FreecamPause,1,player)==FreecamPause+1,FreecamPause,4);
    }
    check(extraControl(submit_action,FreecamTeleport,0)==1,FreecamTeleport,1);
    extension::tick(player);
    check(extraControl(tagged_results,0,0)==(FreecamTeleport+1)*256+128+FreecamTeleport+1,FreecamTeleport,1);
    blockedMovement=0;
    check(extraControl(submit_action,Freecam,0)==1,Freecam,0);
    extension::tick(player);
    check(extraControl(tagged_results,0,0)==(Freecam+1)*256+128+Freecam+1 && extension::freecam.cam==0,Freecam,0);
    check(blockedMovement==0,Freecam,13);
    check(!extension::activeOptions[FreecamPause] && timeScale==0.5f,FreecamPause,5);
    check(extraControl(set_speed,0,40)==1 && extension::noclipSpeed==40 && extraControl(set_speed,1,0)==0,Noclip,0);
    // Mouse wheel: whole notches, a smooth wheel's part of a notch kept for the next call.
    wheelTurned=360;check(extraControl(take_wheel,0,0)==3,Noclip,1);
    wheelTurned=-60;check(extraControl(take_wheel,0,0)==0,Noclip,2);
    wheelTurned=-60;check(extraControl(take_wheel,0,0)==-1,Noclip,3);
    ready=false;check(!extraControl(0,Clock,0),Clock,0);
    // Reveal map: every 25 m point of the bounds with the one fog map, then a single update.
    ready=true;
    check(extraControl(submit_action,RevealMap,0)==1,RevealMap,0);
    int revealResult=0;
    for (int frame=0; frame<100000 && !revealResult; ++frame) {
        extension::tick(player);
        revealResult=extraControl(2,0,0);
    }
    check(revealResult==RevealMap+1,RevealMap,revealResult);
    check(fogReveals==733ull*573ull && fogUpdates==1 && !fogWrongMap,RevealMap,1);
    check(fogMaxX==3800.f && fogMaxY==9600.f,RevealMap,2);
    // Discover places: two running frames a place, standing still while the game timer does, a second
    // press cancels, and the player goes back to the start either way.
    auto tourResult=[&](int frames){
        for (int frame=0; frame<frames; ++frame) {
            extension::tick(player);
            if (const int r=extraControl(2,0,0)) return r;
        }
        return 0;
    };
    const Vector3 home{12.f,34.f,5.f,0.f};
    std::memcpy(xyz,&home,sizeof(home));
    check(extraControl(submit_action,DiscoverPlaces,0)==1 && !tourResult(7),DiscoverPlaces,0);
    check(extraControl(1,DiscoverPlaces,0)==3 && frozenNow==1,DiscoverPlaces,extraControl(1,DiscoverPlaces,0));
    timerStopped=true;
    const int movesBefore=placeMoves;
    check(!tourResult(20) && placeMoves==movesBefore && extraControl(1,DiscoverPlaces,0)==3,DiscoverPlaces,1);
    timerStopped=false;
    check(extraControl(submit_action,DiscoverPlaces,0)==1,DiscoverPlaces,2);
    check(tourResult(3)==cancelled && frozenNow==0 && extraControl(1,DiscoverPlaces,0)==0,DiscoverPlaces,3);
    Vector3 back;std::memcpy(&back,xyz,sizeof(back));
    check(back.x==home.x && back.y==home.y && back.z==home.z,DiscoverPlaces,4);
    placeMoves=0;
    check(extraControl(submit_action,DiscoverPlaces,0)==1,DiscoverPlaces,5);
    const int tour=tourResult(4*discover_place_count);
    std::memcpy(&back,xyz,sizeof(back));
    check(tour==DiscoverPlaces+1 && placeMoves==discover_place_count+1 && frozenNow==0,DiscoverPlaces,tour);
    check(back.x==home.x && back.y==home.y && back.z==home.z,DiscoverPlaces,6);
    // Place teleport: held frozen above the place until its ground shows, then set just above that
    // ground; with no ground by the end of the wait, left at the held height.
    groundState=0;
    check(placeTeleport(100.f,200.f)==1,DiscoverPlaces,7);
    for(int frame=0;frame<10;++frame) extension::tick(player);
    Vector3 held;std::memcpy(&held,xyz,sizeof(held));
    check(placeTeleportResult()==0 && frozenNow==1 && held.x==100.f && held.y==200.f,DiscoverPlaces,8);
    groundState=1; groundZ=2.f; // under the first probe, which starts 4 m above the floor
    extension::tick(player);
    std::memcpy(&held,xyz,sizeof(held));
    check(placeTeleportResult()==1 && frozenNow==0 && held.z>2.5f && held.z<3.1f,DiscoverPlaces,9);
    groundState=0;
    check(placeTeleport(-50.f,60.f)==1,DiscoverPlaces,10);
    for(int frame=0;frame<300;++frame) extension::tick(player);
    std::memcpy(&held,xyz,sizeof(held));
    check(placeTeleportResult()==2 && frozenNow==0 && held.x==-50.f && held.y==60.f,DiscoverPlaces,11);
    groundState=-1;

    // Rapid fire: one bullet a tick while the fire button is held, on foot and in a vehicle, mouse or pad.
    for(int id=0;id<Count;++id) extension::activeOptions[id]=0;
    extension::activeOptions[RapidFire]=1;
    rapidTest=true;
    int step=0;
    const auto fired=[&](int ticks){
        const int before=bullets;
        for(int i=0;i<ticks;++i){testMillis+=60;extension::tick(player);}
        return bullets-before;
    };
    const auto rest=[&]{ // everything let go, and the last shot long past
        heldKey=0;padTriggers=0;controlPressed=0;shootingNow=aimingNow=driveByNow=seatedNow=false;
        testMillis+=5000;extension::tick(player);
    };
    const auto expect=[&](int got,int want){++step;check(got==want,RapidFire,step*100+got);};
    rest();
    heldKey=VK_LBUTTON;                  expect(fired(3),0);  // 1: held, but no gun fired and not aiming
    aimingNow=true;                      expect(fired(3),3);  // 2: mouse, aiming
    rest(); padTriggers=2;               expect(fired(3),0);  // 3: pad trigger alone
    aimingNow=true;                      expect(fired(3),3);  // 4: pad, aiming
    rest(); padTriggers=1;aimingNow=true;expect(fired(3),0);  // 5: the left trigger is not fire
    rest(); controlPressed=0x07CE1E61u;aimingNow=true; expect(fired(3),3); // 6: a pad only the game sees
    rest(); padTriggers=2;shootingNow=true;fired(1);shootingNow=false;
                                         expect(fired(20),20); // 7: one semi-automatic shot, then held
    padTriggers=0;                       expect(fired(3),0);  // 8: let go
    padTriggers=2;                       expect(fired(20)>7,0); // 9: a new press needs a new shot
    rest(); weaponInHand=0xA2719263u;padTriggers=2;aimingNow=true; expect(fired(3),0); // 10: unarmed
    weaponInHand=0x11111111u;
    const Entity seat=driver;
    driver=player;
    rest(); seatedNow=true;padTriggers=2;driveByNow=true; expect(fired(3),0); // 11: driving, only the accelerator
    controlPressed=0x07CE1E61u;          expect(fired(3),0);  // 12: the on-foot control is the accelerator too
    controlPressed=0x27AD4433u;          expect(fired(3),0);  // 13: the passenger's control does not count
    controlPressed=0xF4330038u;          expect(fired(3),3);  // 14: the vehicle's fire control
    rest(); seatedNow=true;heldKey=VK_LBUTTON; expect(fired(3),0); // 15: mouse held, no gun out
    driveByNow=true;                     expect(fired(3),3);  // 16: mouse, shooting from the car
    rest(); seatedNow=true;shootingNow=true; expect(fired(3),3); // 17: an unknown button, but shots keep coming
    shootingNow=false;testMillis+=200;   expect(fired(3),0);  // 18: and stop
    driver={9,0};
    rest(); seatedNow=true;driveByNow=true;controlPressed=0x27AD4433u; expect(fired(3),3); // 19: as a passenger
    driver=seat;
    rest(); aimingNow=true;heldKey=VK_LBUTTON;fired(1);
    const float onFoot=std::fabs(bulletFrom.y);
    rest(); seatedNow=driveByNow=true;heldKey=VK_LBUTTON;fired(1);
    expect(std::fabs(bulletFrom.y)>onFoot+1.5f,1);             // 20: it starts clear of the car
    rest(); extension::activeOptions[RapidFire]=0;aimingNow=true;heldKey=VK_LBUTTON; expect(fired(3),0); // 21
    rest(); rapidTest=false;

    // In the world: only after three seconds of play, and not while loading, faded or paused.
    const auto world=[]{return extraControl(in_world,0,0);};
    loadingScreen=1; fired(100);         expect(world(),0);   // 22
    loadingScreen=0; fired(20);          expect(world(),0);   // 23: just loaded
    fired(40);                           expect(world(),1);   // 24
    fadedOut=1; fired(1);                expect(world(),0);   // 25
    fadedOut=0; fired(60);               expect(world(),1);   // 26
    testMillis+=1500;                    expect(world(),0);   // 27: no ticks, as on the title screen
    fired(60);                           expect(world(),1);   // 28
    timerStopped=true; fired(30);        expect(world(),0);   // 29: the pause menu
    timerStopped=false; fired(60);       expect(world(),1);   // 30
    player={}; fired(1);                 expect(world(),0);   // 31: no character

    // The newer features.
    player={1,0};
    // On from the start: older called cars are cleaned up and the vehicle preview shows.
    check(extraControl(1,CleanSpawned,0)==0 && extraControl(1,VehiclePreview,0)==0,CleanSpawned,0); // cleared for rapid fire above
    for(int id=0;id<Count;++id) extension::activeOptions[id]=0;
    extension::activeOptions[NoRagdoll]=0;
    while(extraControl(tagged_results,0,0)!=0){}
    newTest=true;
    things.clear(); things[1]={};
    answers[0xDA47D31E9BE29968ull]=0;
    camPitch=camYaw=0.f;
    const auto pass=[&](int ticks,int ms=60){for(int i=0;i<ticks;++i){testMillis+=ms;extension::tick(player);}};
    const auto ask=[&](Id id,int option,int ticks=1){
        while(extraControl(2,0,0)!=0){}
        check(extraControl(0,id,option)==1,id,option);
        pass(ticks);
        return extraControl(2,0,0);
    };
    const auto last=[&](uint64_t native,size_t arg){const auto& a=lastArgs[native];return a.size()>arg?a[arg]:~0ull;};
    const auto number=[](uint64_t v){float x;std::memcpy(&x,&v,4);return x;};
    const auto toggled=[&](Id id,int option){check(ask(id,option,2)==id+1 && extraControl(1,id,0)==option,id,option);};

    // Police ignore: on for the player, off again in both forms.
    toggled(PoliceIgnore,1); check(last(0x3CDC5451252F7504ull,1)==1,PoliceIgnore,10);
    toggled(PoliceIgnore,0); check(last(0x3CDC5451252F7504ull,1)==0,PoliceIgnore,11);
    // Clearing the stars holds the cap at zero, then gives the old cap back.
    stars=3; answers[0x1D4867B52FB3052Eull]=5;
    check(ask(ClearWanted,0)==0 && last(0x11DC91E6D75B42D3ull,0)==0 && stars==0,ClearWanted,0);
    pass(20); check(last(0x11DC91E6D75B42D3ull,0)==5,ClearWanted,1);
    check(extraControl(0,ClearHeat,0)==1,ClearHeat,0); pass(1);
    check(extraControl(2,0,0)==duplicate_request,ClearHeat,1);
    int cleared=0;
    for(int i=0;i<3000 && !cleared;++i){Sleep(i>40?10:0);pass(1);cleared=extraControl(2,0,0);}
    check(cleared==ClearWanted+1,ClearWanted,cleared);
    // Clearing the stars takes over a heat search instead of waiting for it.
    answers[0x1D4867B52FB3052Eull]=5; stars=2;
    check(extraControl(0,ClearHeat,0)==1,ClearHeat,2); pass(1); check(extraControl(0,ClearWanted,0)==1,ClearWanted,4); pass(1);
    check(extraControl(2,0,0)==ClearHeat+1 && stars==0,ClearHeat,3);
    cleared=0;
    for(int i=0;i<3000 && !cleared;++i){Sleep(i>60?10:0);pass(1);cleared=extraControl(2,0,0);}
    check(cleared==ClearWanted+1,ClearWanted,5);
    // A player who never wanted stars keeps the cap of zero.
    answers[0x1D4867B52FB3052Eull]=0;
    check(ask(ClearWanted,0,25)==0 && last(0x11DC91E6D75B42D3ull,0)==0,ClearWanted,3);
    for(int i=0;i<3000 && extraControl(2,0,0)==0;++i){Sleep(5);pass(1);}
    // Six stars need the game's cap raised; five put it back.
    check(ask(Stars,6,2)==Stars+1 && last(0x11DC91E6D75B42D3ull,0)==6 && stars==6,Stars,6);
    check(ask(Stars,5,2)==Stars+1 && last(0x11DC91E6D75B42D3ull,0)==5 && stars==5,Stars,5);
    stars=0;
    // Invisible: hidden, and shown again on another character and when switched off.
    toggled(Invisible,1); check(things[1].hidden,Invisible,10);
    things[2]={}; player={2,0}; pass(10); check(!things[1].hidden && things[2].hidden,Invisible,11);
    toggled(Invisible,0); check(!things[2].hidden,Invisible,12);
    things.erase(2); player={1,0}; pass(1); while(extraControl(2,0,0)!=0){}
    toggled(Breath,1); check(number(last(0xD7261ADD945BD73Aull,2))==100000.f,Breath,10);
    toggled(Breath,0); check(number(last(0xD7261ADD945BD73Aull,2))==15.f,Breath,11);

    // Damage taken: a share of each hit comes back or is taken again; what no hit caused is left alone.
    constexpr uint64_t byPed=0xD2AD278166CB163Bull, byCar=0x219A3BDC96A283D9ull, burning=0x31DA83C1E4283C8Eull, bang=0x27D3446F29D227B9ull;
    answers[0xA7E3A4AAB81B1688ull]=0;
    const auto hit=[&](float health,float vest,uint64_t cause){
        if(cause) answers[cause]=1;
        healthNow=health; vestNow=vest; pass(1);
        if(cause) answers[cause]=0;
    };
    healthNow=100; vestNow=-1;
    toggled(DamageTaken,3); pass(1);
    hit(80,-1,byPed); check(healthNow==90,DamageTaken,1);
    hit(70,-1,byCar); check(healthNow==80,DamageTaken,2);
    hit(60,-1,0); check(healthNow==60,DamageTaken,3);             // a script, a pill, drowning
    hit(59,-1,burning); check(healthNow==59,DamageTaken,4);        // half a point waits for the next one
    hit(58,-1,burning); check(healthNow==59,DamageTaken,5);
    hit(0,-1,byPed); check(healthNow==0,DamageTaken,6);            // dead stays dead
    healthNow=200; pass(1); hit(1,-1,byPed); check(healthNow==1,DamageTaken,7); // a story knock-down
    healthNow=201; pass(1); hit(1,-1,bang); check(healthNow==101,DamageTaken,8);
    healthNow=100; vestNow=50; pass(1); hit(100,30,byPed); check(vestNow==40 && healthNow==100,DamageTaken,9);
    toggled(DamageTaken,7); pass(1);                               // three times
    hit(90,40,byPed); check(healthNow==70 && vestNow==40,DamageTaken,10);
    hit(70,30,0); check(healthNow==70 && vestNow==10,DamageTaken,11);
    hit(70,5,0); check(healthNow==65 && vestNow==0,DamageTaken,12); // the vest runs out: the rest hits health
    hit(30,0,byPed); check(healthNow==0,DamageTaken,13);
    healthNow=100; vestNow=-1; pass(1);
    things[2]={}; player={2,0}; healthNow=50; pass(1); check(healthNow==50,DamageTaken,14); // the other lead's own health
    things.erase(2); player={1,0}; pass(1);
    calls[0xB23102F044E65382ull]=0; pass(3); check(!calls[0xB23102F044E65382ull],DamageTaken,15);
    pass(3); check(calls[0xB23102F044E65382ull]>0,DamageTaken,16);
    toggled(DamageTaken,0); healthNow=100; pass(1); hit(80,-1,byPed); check(healthNow==80,DamageTaken,17);
    healthNow=100; answers.erase(0xA7E3A4AAB81B1688ull);

    // Super powers: the punch throws the person in front, not the one behind nor the other lead.
    things[10]={{0,1.5f,0}}; things[11]={{0,-1.5f,0}}; things[12]={{.5f,1.5f,0}};
    answers[0xDA47D31E9BE29968ull]=12;
    toggled(SuperPowers,1);
    heldKey=VK_LBUTTON; pass(8); heldKey=0; pass(2);
    check(things[10].launched==3 && things[10].speed.y>20.f,SuperPowers,10);
    check(!things[11].launched && !things[12].launched,SuperPowers,11);
    // A fall from high up ends in a shockwave around the player and never hurts.
    things[10].launched=0; things[1].at.z=30.f; playerInAir=true; heightNow=30.f; things[1].speed={0,0,-20.f};
    pass(3); check(things[1].safe,SuperPowers,12);
    things[1].at.z=0.f; playerInAir=false; heightNow=1.f; things[1].speed={};
    pass(6); check(things[10].launched==3 && things[11].launched==3 && things[11].speed.y<0 && !things[12].launched,SuperPowers,13);
    pass(40); check(!things[1].safe,SuperPowers,14);
    toggled(SuperPowers,0);
    things.erase(10); things.erase(11); things.erase(12); answers[0xDA47D31E9BE29968ull]=0;

    // Hero flight, from the ground: the body itself is moved (a velocity on foot does nothing), along the camera, stops
    // at a wall, and lands. Nothing here moves by its velocity.
    Thing& me=things[1];
    me.at={0,0,1.f}; me.speed={}; floorLevel=0.f; wallAt=1e6f;
    toggled(HeroFlight,1); check(me.frozen,HeroFlight,10);
    pass(40); check(me.at.z>3.5f && me.at.z<9.f && me.frozen,HeroFlight,11);
    const float up=me.at.z;
    heldKey='W'; pass(60); check(me.at.y>10.f && std::fabs(me.at.z-up)<2.f,HeroFlight,12);
    wallAt=me.at.y+5.f; pass(60); check(me.at.y<=wallAt-.5f && me.at.y>wallAt-1.f,HeroFlight,13);
    heldKey=0; wallAt=1e6f; pass(60);
    floorLevel=me.at.z+2.f; pass(1); check(std::fabs(me.at.z-(floorLevel-2.f))<.1f,HeroFlight,14); floorLevel=0.f; // under a roof: not up onto it
    heldKey=VK_CONTROL; pass(200); heldKey=0; check(!me.frozen && me.at.z==1.f && !extraControl(1,HeroFlight,0),HeroFlight,15); // landed: off, so one press flies again
    toggled(HeroFlight,1); pass(40); toggled(HeroFlight,0);
    check(!me.frozen && me.safe && me.at.z>3.5f,HeroFlight,16); // off in the air: falls unhurt
    pass(600); check(!me.safe,HeroFlight,17);
    // Walking on water: lifted out of a swim, moved by the keys, a jump, and let go at the shore and when off.
    playerInAir=false; swimmingNow=true; overWater=true; waterLevel=10.f; floorLevel=0.f; me.at={0,0,9.7f}; me.speed={};
    toggled(WaterWalk,1); check(me.frozen,WaterWalk,10); swimmingNow=false;
    pass(30); check(std::fabs(me.at.z-11.f)<.01f && me.at.y==0.f,WaterWalk,11);
    heldKey='W'; pass(60); heldKey=0; check(me.at.y>2.f && std::fabs(me.at.z-11.f)<.01f,WaterWalk,12);
    heldKey=VK_SPACE; pass(6); heldKey=0; check(me.at.z>11.4f && me.frozen,WaterWalk,13);
    pass(120); check(std::fabs(me.at.z-11.f)<.01f,WaterWalk,14);
    floorLevel=9.8f; pass(1); check(!me.frozen,WaterWalk,15);      // shallow: the ground carries you
    pass(5); check(!me.frozen,WaterWalk,16);
    floorLevel=0.f; pass(1); check(!me.frozen,WaterWalk,17);       // a boat's deck: neither in the water nor in the air
    me.at.z=9.7f; overWater=false; swimmingNow=true; pass(1); swimmingNow=false; pass(30); // no height from the game
    check(me.frozen && std::fabs(me.at.z-11.f)<.01f,WaterWalk,18);
    toggled(WaterWalk,0); check(!me.frozen,WaterWalk,19);
    overWater=false; me.at={}; me.speed={};

    // Airstrike: not on top of you, not into the sky, and 21 explosions on the spot.
    constexpr uint64_t explosion=0x6256DACF8290A709ull;
    strikeEnd={0,5.f,0}; check(ask(Airstrike,0,3)==strike_too_close,Airstrike,0);
    strikeHit=false; check(ask(Airstrike,0,3)==no_strike_target,Airstrike,1);
    strikeHit=true; strikeEnd={0,60.f,0}; calls[explosion]=0;
    check(ask(Airstrike,0,40)==Airstrike+1 && calls[explosion]==21,Airstrike,calls[explosion]);

    // The vehicle you drive: armour and tuning follow you and leave the car as it was.
    check(ask(Cruise,1)==-2,Cruise,0);
    things[20]={}; things[20].car=true; things[20].driver=player; things[20].at={0,1,0};
    things[21]=things[20]; things[21].driver={}; things[21].at={3,0,0};
    toggled(VehicleArmour,1); check(things[20].safe && !things[21].safe,VehicleArmour,10);
    toggled(EnginePower,2); check(number(last(0xAD41E5E73182066Bull,2))==1.f,EnginePower,2);
    toggled(TopSpeed,3); check(number(last(0x8B353295CA526C73ull,2))==100.f,TopSpeed,3);
    things[20].driver={}; things[21].driver=player; pass(1);
    check(!things[20].safe && things[21].safe,VehicleArmour,11);
    toggled(VehicleArmour,0); check(!things[21].safe,VehicleArmour,12);
    toggled(EnginePower,0); check(number(last(0xAD41E5E73182066Bull,2))==0.f,EnginePower,0);
    toggled(TopSpeed,0); check(number(last(0x8B353295CA526C73ull,2))==0.f,TopSpeed,0);
    check(ask(Cruise,1)==drive_first,Cruise,1);
    things[21].speed={0,20.f,0}; answers[0xD69AB11FF2A2EE6Aull]=1;
    toggled(Cruise,1); things[21].speed.y=18.f; pass(1); check(things[21].speed.y==20.f,Cruise,2);
    float dash[8]{};
    answers[0x5ACC207E04945AEFull]=bits(20.f); vehicleTelemetry(dash,8); pass(40);
    check(vehicleTelemetry(dash,8)==1 && std::fabs(dash[0]-20.f)<.5f && dash[6]==20.f && dash[3]>30.f,Cruise,3);
    check(vehicleTelemetry(dash,7)==0,Cruise,4);
    heldKey='S'; pass(1); heldKey=0; check(extraControl(1,Cruise,0)==0,Cruise,5);
    answers.erase(0x5ACC207E04945AEFull);

    // Weather: held against the game's own change, and given back.
    weather=777;
    toggled(Weather,5); const uint64_t sunny=weather; check(sunny!=777,Weather,5);
    weather=555; pass(12); check(weather==sunny,Weather,10);
    toggled(Weather,0); check(weather==777,Weather,0);
    toggled(Wind,5); check(number(last(0x23FB56602FF3D27Dull,0))==12.f,Wind,5);
    toggled(Wind,0); check(number(last(0x23FB56602FF3D27Dull,0))==-1.f,Wind,0);
    toggled(Rain,3); check(calls[0x0B7E27F3006D85F6ull]>0,Rain,3); toggled(Rain,0);
    toggled(Lightning,0); check(calls[0xAEF05F7FC9624A4Dull]==1,Lightning,0);

    // Clearing the area: people and cars go; you, your car, its passengers and mission characters stay.
    things[30]={{5,0,0}}; things[31]={{6,0,0}}; things[31].population=7; things[32]={{200,0,0}};
    things[33]={{8,0,0}}; things[33].car=true; things[33].driver={34,0}; things[34]={{8,0,0}};
    check(ask(ClearArea,0)==ClearArea+1,ClearArea,0);
    check(things[30].gone && things[33].gone && things[34].gone && things[20].gone,ClearArea,1);
    check(!things[1].gone && !things[21].gone && !things[31].gone && !things[32].gone,ClearArea,2);
    check(ask(ClearArea,0)==already_done,ClearArea,3);

    // Bodyguards: four at most, no sweep takes them, and all of them go when dismissed.
    answers[0x622A2E49ED7C4747ull]=1;
    const auto guard=[&](int option){
        while(extraControl(2,0,0)!=0){}
        check(extraControl(0,Bodyguard,option)==1,Bodyguard,option);
        pass(1); extension::guards::create(player); // the last step of the engine's frame
        return extraControl(2,0,0);
    };
    check(guard(1)==already_done,Bodyguard,10);
    for(int i=0;i<4;++i) check(guard(0)==Bodyguard+1 && extension::guards::team.size()==size_t(i+1),Bodyguard,11);
    check(guard(0)==already_done,Bodyguard,12);
    check(ask(ClearArea,0)==already_done,Bodyguard,13);
    std::vector<uint64_t> team; for(const auto& m:extension::guards::team) team.push_back(m.ped.a);
    things[team[0]].dead=true; pass(1); check(extension::guards::team.size()==3,Bodyguard,14);
    check(guard(1)==Bodyguard+1 && extension::guards::team.empty(),Bodyguard,15);
    for(size_t i=1;i<team.size();++i) check(things[team[i]].gone,Bodyguard,16);

    // What needs the game's own code says so instead of touching memory.
    check(ask(IndoorRun,1)==not_supported,IndoorRun,1);
    for(int i=1;i<features[BodyShape].count;++i) check(ask(BodyShape,i)<0,BodyShape,i);
    for(int i=0;i<features[Training].count;++i) check(ask(Training,i)<0,Training,i);
    check(bankDeposit(0)==0 && bankDeposit(2000000001LL)==0 && bankDeposit(500)==1 && bankDeposit(500)==0,ClearArea,20);
    pass(1); int64_t was=1,is=1;
    check(bankDepositResult(&was,&is)==-6 && bankDepositResult(&was,&is)==0 && bankDeposit(500)==1,ClearArea,21);
    pass(1); bankDepositResult(&was,&is);

    // The emote wheel loads in the background: the answer comes when it is there, or says what is missing.
    using emotes::State;
    emote_stub::missing=State::NoFiles; check(ask(EmoteWheel,1)==emote_files_missing && !extraControl(1,EmoteWheel,0),EmoteWheel,1);
    emote_stub::missing=State::BadFiles; check(ask(EmoteWheel,1)==emote_files_bad,EmoteWheel,18);
    emote_stub::missing=State::OtherMod; check(ask(EmoteWheel,1)==emote_other_mod && emote_stub::now==State::Off,EmoteWheel,2);
    emote_stub::missing=State::Off;
    check(ask(EmoteWheel,1,3)==0 && emote_stub::now==State::Loading && !extraControl(1,EmoteWheel,0),EmoteWheel,3);
    check(extraControl(submit_action,EmoteWheel,toggle_at_execution)==1,EmoteWheel,4); pass(1);
    check(extraControl(2,0,0)==duplicate_request,EmoteWheel,5);
    emote_stub::now=State::On; pass(1);
    check(extraControl(2,0,0)==EmoteWheel+1 && extraControl(1,EmoteWheel,0)==1,EmoteWheel,6);
    check(emote_stub::frame.in_world && !emote_stub::frame.busy,EmoteWheel,7);
    check(extraControl(menu_open,0,0)==1,EmoteWheel,8); pass(1); check(emote_stub::frame.busy,EmoteWheel,9);
    pass(6); check(!emote_stub::frame.busy,EmoteWheel,10);
    answers[0x20D007B80AB8D37Full]=1; pass(1); check(!emote_stub::frame.in_world,EmoteWheel,11); answers.erase(0x20D007B80AB8D37Full);
    answers[0x582C0998B0981713ull]=1u<<30; pass(1); answers.erase(0x582C0998B0981713ull);
    check(emote_stub::frame.in_world,EmoteWheel,12);
    check(ask(EmoteStop,0)==already_done,EmoteStop,1);
    emote_stub::dancing=true; check(ask(EmoteStop,0)==EmoteStop+1 && !emote_stub::dancing,EmoteStop,2);
    check(ask(EmoteParty,2)==EmoteParty+1 && emote_stub::metres==50,EmoteParty,2);
    check(ask(EmoteMusic,2)==EmoteMusic+1 && emote_stub::volume==0.f,EmoteMusic,2);
    toggled(EmoteWheel,0); check(emote_stub::now==State::Off,EmoteWheel,13);
    check(ask(EmoteWheel,1)==0,EmoteWheel,14); emote_stub::now=State::Failed; pass(1);
    check(extraControl(2,0,0)==not_supported && !extraControl(1,EmoteWheel,0),EmoteWheel,15);
    ask(EmoteWheel,1); emote_stub::now=State::On; pass(1); while(extraControl(2,0,0)!=0){}
    emoteText(0,"DANCES"); check(emote_stub::words=="DANCES",EmoteWheel,16);
    uint64_t done=0,total=0;
    check(emotePack(emote_pack::Start,&done,&total)==emote_pack::Downloading && emote_stub::order==emote_pack::Start && done==1 && total==2,EmoteWheel,17);

    // Unloading puts everything back.
    for(const Id id:{Invisible,Breath,VehicleArmour,EnginePower,TopSpeed,PoliceIgnore}) toggled(id,1);
    toggled(Weather,4);
    extension::releaseRun=true; pass(1);
    check(emote_stub::now==State::Off && emote_stub::metres==0 && emote_stub::order==emote_pack::Cancel,EmoteWheel,20);
    check(!things[1].hidden && !things[21].safe && weather==777,Count,1);
    check(last(0x3CDC5451252F7504ull,1)==0 && number(last(0xD7261ADD945BD73Aull,2))==15.f,Count,2);
    for(const Id id:{Invisible,Breath,VehicleArmour,EnginePower,TopSpeed,PoliceIgnore,Weather}) check(extraControl(1,id,0)==0,id,99);
    std::printf("%d action and state checks passed\n",checks);
}
