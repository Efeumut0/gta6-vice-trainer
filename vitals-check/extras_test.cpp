#define VICEHOOK_BUILDING
#include "../vice-reference/sdk/inc/natives.h"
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
VH_API void nativeInit(uint64_t id){currentId=id;n=0;}
VH_API void nativePush64(uint64_t v){args[n++]=v;}
VH_API BOOL nativeExists(uint64_t id){return id!=badId;}
VH_API void logLine(const char*) {}
VH_API uint64_t* nativeCall(){
    static uint64_t cells[16]{};
    cells[0]=entityAvailable?1:0;cells[1]=0;
    if(currentId==badId)++failures;
    switch(currentId){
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
    case 0xF9F5FD94F97BC258ull: case 0x53E25C7ADC65CCAEull:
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
#define GetTickCount64() testMillis
#include "../vice-reference/src/extras.inc"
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
                id==Freecam || id==FreecamTeleport) continue;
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
    // Free cam: teleporting needs the camera; the camera goes away when it is turned off.
    check(extraControl(submit_action,FreecamTeleport,0)==1,FreecamTeleport,0);
    extension::tick(player);
    check(extraControl(tagged_results,0,0)==(FreecamTeleport+1)*256+128+freecam_off,FreecamTeleport,0);
    check(extraControl(submit_action,Freecam,1)==1,Freecam,1);
    extension::tick(player);extension::tick(player);
    check(extraControl(tagged_results,0,0)==(Freecam+1)*256+128+Freecam+1 && extension::freecam.cam!=0,Freecam,1);
    check(extraControl(submit_action,FreecamTeleport,0)==1,FreecamTeleport,1);
    extension::tick(player);
    check(extraControl(tagged_results,0,0)==(FreecamTeleport+1)*256+128+FreecamTeleport+1,FreecamTeleport,1);
    check(extraControl(submit_action,Freecam,0)==1,Freecam,0);
    extension::tick(player);
    check(extraControl(tagged_results,0,0)==(Freecam+1)*256+128+Freecam+1 && extension::freecam.cam==0,Freecam,0);
    check(extraControl(set_speed,0,40)==1 && extension::noclipSpeed==40 && extraControl(set_speed,1,0)==0,Noclip,0);
    ready=false;check(!extraControl(0,Clock,0),Clock,0);
    std::printf("%d action and state checks passed\n",checks);
}
