#define VICEHOOK_BUILDING
#include "../vice-reference/sdk/inc/natives.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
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
int rawWheelTake(){const int t=wheelTurned;wheelTurned=0;return t;}
bool rawMouseTake(long& dx,long& dy){dx=mouseDX;dy=mouseDY;mouseDX=mouseDY=0;return dx||dy;}
bool padSticksRaw(float sticks[4]){std::memcpy(sticks,padSticks,sizeof(padSticks));return padConnected;}
void larpMouseSettings(float& sensitivity,bool& invertY){sensitivity=1.f;invertY=false;}
int groundState=-1; // -1: the default answer, 0: no ground yet, 1: ground at groundZ
float groundZ=0.f;
VH_API void nativeInit(uint64_t id){currentId=id;n=0;}
VH_API void nativePush64(uint64_t v){args[n++]=v;}
VH_API BOOL nativeExists(uint64_t id){return id!=badId;}
VH_API void logLine(const char*) {}
VH_API uint64_t* nativeCall(){
    static uint64_t cells[16]{};
    cells[0]=entityAvailable?1:0;cells[1]=0;
    if(currentId==badId)++failures;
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
    case 0x6F9A64F38E2B40A7ull: case 0xAD6886E212DF34E0ull: cells[0]=0; break; // no loading screen or switch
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
namespace vehicle_access {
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
                id==Freecam || id==FreecamPause || id==FreecamTeleport || id==RevealMap || id==DiscoverPlaces) continue;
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
    for (auto id:{Step,Stars,Weather}){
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
    std::printf("%d action and state checks passed\n",checks);
}
