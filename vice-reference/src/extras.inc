#include "../../cheat-source/src/extras_catalog.h"
#include "../../cheat-source/src/emote_pack.h"
#include <array>
#include <cmath>
#include <cctype>
#include <deque>
#include <mutex>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>
#include "vehicle_target.inc"

namespace extension {
using namespace extras;
constexpr int idle = -1;
constexpr ULONGLONG maxQueueAgeMs = 5000;
constexpr size_t maxQueueSize = 32;
constexpr size_t maxResults = 128;
struct QueuedAction {
    int encoded = idle;
    ULONGLONG queuedAt = 0;
};
std::deque<QueuedAction> commandQueue;
std::deque<int> completedActions;
std::mutex commandMutex;
std::atomic<bool> spamProtection{true};

int enqueueAction(int encoded) {
    std::lock_guard<std::mutex> lock(commandMutex);
    if (commandQueue.size() >= maxQueueSize || completedActions.size()+commandQueue.size() >= maxResults-1)
        return queue_full;
    if (spamProtection.load(std::memory_order_relaxed)) {
        for (const auto& entry : commandQueue) {
            if (entry.encoded == encoded) return duplicate_request;
        }
    }
    commandQueue.push_back({encoded, GetTickCount64()});
    return 1;
}
void completeAction(int id,int result) {
    std::lock_guard<std::mutex> lock(commandMutex);
    completedActions.push_back((id+1)*256+128+result);
}
int nextResult(bool tagged) {
    std::lock_guard<std::mutex> lock(commandMutex);
    int value=0;
    if (!completedActions.empty()) {
        value=completedActions.front();
        completedActions.pop_front();
    } else if (!commandQueue.empty() && GetTickCount64()-commandQueue.front().queuedAt>=maxQueueAgeMs) {
        value=(commandQueue.front().encoded/option_slots+1)*256+128-9;
        commandQueue.pop_front();
    }
    return !tagged && value ? value%256-128 : value;
}
QueuedAction takeAction() {
    std::lock_guard<std::mutex> lock(commandMutex);
    if (commandQueue.empty()) return {};
    auto next = commandQueue.front();
    commandQueue.pop_front();
    return next;
}
std::atomic<int> activeOptions[Count]{};
bool lastJump = false;
Ped lastPed{};
Ped runOwner{};
Entity noclipEntity{};
ULONGLONG noclipLastTick = 0;
vehicle_target::Target nitroTarget{};
struct ShotProbe { int handle = 0; uint32_t frames = 0; Ped ped{}; } shotProbe{};
ULONGLONG lastShotProbeAt = 0;
// Rapid fire: when the game last fired one of the player's shots, and when we last added one.
ULONGLONG rapidLastGameShot = 0, rapidLastShot = 0;
Hash rapidBurst = 0; // the weapon the game fired since the fire button went down, 0 once it is up
std::atomic<uint32_t> rapidShots{0};
std::atomic<bool> releaseRun{false};

void releaseNoclip() {
    if (noclipEntity.valid() && ENTITY::DOES_ENTITY_EXIST(noclipEntity)) {
        ENTITY::FREEZE_ENTITY_POSITION(noclipEntity, FALSE);
        ENTITY::SET_ENTITY_COLLISION(noclipEntity, TRUE, TRUE, FALSE);
    }
    noclipEntity = {};
    noclipLastTick = 0;
}

void releaseRunOverride() {
    if(runOwner.valid()) {
        vehicle_access::set_run_multiplier(runOwner,1.f);
        if(ENTITY::DOES_ENTITY_EXIST(runOwner)) PED::SET_PED_MOVE_RATE_OVERRIDE(runOwner,1.f);
    }
    runOwner={};
}
ULONGLONG lastRepair = 0;
constexpr float rates[] = {1.f,1.5f,2.f,3.f};
constexpr float speeds[] = {1.f,.75f,.5f,.25f};
constexpr float densities[] = {1.f,0.f,.25f,.5f,1.5f,2.f};

unsigned gameHash(const char* name) {
    unsigned h=0;
    while (*name) { h+=std::tolower(static_cast<unsigned char>(*name++)); h+=h<<10; h^=h>>6; }
    h+=h<<3; h^=h>>11; return h+(h<<15);
}
void push(Entity e,float forward,float up) {
    Vector3 f=ENTITY::GET_ENTITY_FORWARD_VECTOR(e);
    ENTITY::SET_ENTITY_VELOCITY(e,{f.x*forward,f.y*forward,up,0});
}
void move(Entity e,Vector3 pos) { ENTITY::SET_ENTITY_COORDS(e,pos,FALSE,FALSE,FALSE,FALSE,-1.f); }

// Speeds come from the trainer's settings (extraControl set_speed), in metres per second.
std::atomic<int> noclipSpeed{20}, freecamSpeed{10};
// Keys count only while one of the game's windows is in front (as the ViceHook menu checks):
// typing in another program must not move no clip or the free camera.
bool gameFocused() {
    DWORD pid = 0;
    const HWND front = GetForegroundWindow();
    return front && GetWindowThreadProcessId(front, &pid) && pid == GetCurrentProcessId();
}
bool keyHeld(int vk) { return gameFocused() && (GetAsyncKeyState(vk) & 0x8000) != 0; }
// gta6master: Scarlett's GET_GAMEPLAY_CAM_ROT(2) gives radians (x pitch, z yaw). Should a build answer in
// degrees, values outside the radian range show it and are converted from then on.
bool cameraInDegrees = false;
bool cameraRotation(float& pitch, float& yaw) {
    const Vector3 r = CAM::GET_GAMEPLAY_CAM_ROT(2);
    if (!std::isfinite(r.x) || !std::isfinite(r.z)) return false;
    if (std::fabs(r.x) > 1.7f || std::fabs(r.z) > 6.4f) cameraInDegrees = true;
    const float k = cameraInDegrees ? 0.017453292f : 1.0f;
    pitch = r.x * k;
    yaw = r.z * k;
    return true;
}
// Direction of travel along the camera, as gta6master's noclip_tick computes it.
Vector3 cameraStep(float pitch, float yaw, float forward, float side, float up, float distance) {
    const float length = std::sqrt(forward * forward + side * side + up * up);
    if (length <= 0.f) return {};
    const float s = distance / length;
    return {(-std::sin(yaw) * std::cos(pitch) * forward + std::cos(yaw) * side) * s,
            (std::cos(yaw) * std::cos(pitch) * forward + std::sin(yaw) * side) * s,
            (std::sin(pitch) * forward + up) * s, 0.f};
}

// Free camera: a script camera (CREATE_CAMERA with default_scripted_camera, RENDER_SCRIPT_CAMS) moved by
// the trainer while the player is frozen, as ScriptHook VI's trainer documents it.
constexpr Hash scriptedCamera = 0x019286A9u;
constexpr Hash inputLookLR = 0xA987235Fu, inputLookUD = 0xD2047988u, inputMoveLR = 0x4D8FB4C1u, inputMoveUD = 0xFDA83190u;
constexpr uint64_t camExists = 0x89B028FBEAC52BA8ull, camRendering = 0x3AC92C60BBEA0759ull,
    lookInverted = 0xED7FFEF28849EDACull;
struct FreecamState {
    int cam = 0;
    Vector3 pos{};
    float pitch = 0.f, yaw = 0.f;
    Entity frozen{};
    ULONGLONG last = 0;
    bool rawMouse = false;
    ULONGLONG lastMouse = 0;
    float mouseScale = 1.f;    // LARP's look sensitivity
    bool mouseInvert = false;  // LARP's inverted mouse
    bool padInvert = false;    // the game's inverted look, for the pad read through XInput
    ULONGLONG pauseSample = 0;
    unsigned pauseTimer = 0;
    int retakes = 0;
} freecam;
bool freecamNatives() {
    for (auto id : {0x15B993B9A8320786ull, 0x9EC7FF3778D6A435ull, 0x1B6BD1B0CCD7EE98ull, 0x611B6219061182BEull,
                    0xF52878E69C20597Eull, 0x2802AEBAB1981F49ull, 0xF467A691A6ACDFDFull, 0xA7D6A859FDAD2D4Aull,
                    0x294E68AB82610485ull, 0xACD84A9C13C36472ull})
        if (!nativeExists(id)) return false;
    return true;
}
void releaseFreecam(bool camLeft = true) {
    if (activeOptions[FreecamPause].exchange(0)) MISC::SET_TIME_SCALE(speeds[activeOptions[Slow].load()]);
    if (!freecam.cam) return;
    CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
    if (freecam.frozen.valid() && freecam.frozen != noclipEntity && ENTITY::DOES_ENTITY_EXIST(freecam.frozen))
        ENTITY::FREEZE_ENTITY_POSITION(freecam.frozen, FALSE);
    if (camLeft) CAM::DESTROY_CAM(freecam.cam, FALSE);
    freecam = {};
}

ULONGLONG lastRagdoll = 0;

// Relationship and criminal record: gta6master's player_progress (MIT), same natives and steps.
constexpr uint64_t relationSet = 0xE511D254B392363Dull, relationGrade = 0x3F29BC097139E9E0ull,
    relationGet = 0x90E741FD01D39097ull;
constexpr uint64_t criminalScore = 0x4FA3A918D3A62600ull, criminalLevel = 0x6FD083FFCF8D1155ull,
    criminalState = 0x8E7E5529D775CC9Full, criminalReset = 0xB99BA0E3611EFFBBull,
    criminalTransition = 0x708516B9C4A33070ull;
constexpr uint32_t storyCharacters[] = {0x2FE5AF54u, 0x257E5BACu}; // lucia, jason
constexpr uint32_t playerLucia = 0xD058819Fu, playerJason = 0x072B3FF4u;
constexpr uintptr_t relationshipRva = 0x0A94B7A8; // 1.0.2.1: the object the three relationship workers use
bool readBytes(uintptr_t at, void* out, size_t size) {
    __try { std::memcpy(out, reinterpret_cast<const void*>(at), size); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool writeBytes(uintptr_t at, const void* in, size_t size) {
    __try { std::memcpy(reinterpret_cast<void*>(at), in, size); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
uintptr_t relationshipObject() {
    uintptr_t object = 0;
    return gameBase() && readBytes(reinterpret_cast<uintptr_t>(gameBase()) + relationshipRva, &object, sizeof(object)) ? object : 0;
}
struct RelationshipLimits { int high = 0, low = 0; uint8_t blocked = 0; };
bool readLimits(uintptr_t object, RelationshipLimits& limits) {
    return readBytes(object + 0x188, &limits.high, 4) && readBytes(object + 0x18C, &limits.low, 4) &&
        readBytes(object + 0x191, &limits.blocked, 1);
}
void restoreLimits(uintptr_t object, const RelationshipLimits& limits) {
    writeBytes(object + 0x188, &limits.high, 4);
    writeBytes(object + 0x18C, &limits.low, 4);
    writeBytes(object + 0x191, &limits.blocked, 1);
}
// The story bounds are widened only for the call, then put back; the value set stays.
bool submitRelationship(int points, uintptr_t object) {
    RelationshipLimits saved;
    if (!readLimits(object, saved)) return false;
    const int high = (std::max)(saved.high, points), low = (std::min)(saved.low, points);
    const uint8_t open = 0;
    const auto before = nativeFailureCount();
    bool ok = writeBytes(object + 0x188, &high, 4) && writeBytes(object + 0x18C, &low, 4) &&
        writeBytes(object + 0x191, &open, 1);
    if (ok) vh::invoke<void>(relationSet, points, uint32_t{0});
    restoreLimits(object, saved);
    return ok && nativeFailureCount() == before;
}
bool submitGrade(int grade, uintptr_t object) {
    RelationshipLimits saved;
    if (!readLimits(object, saved)) return false;
    const uint8_t open = 0;
    const auto before = nativeFailureCount();
    const bool ok = writeBytes(object + 0x191, &open, 1);
    if (ok) vh::invoke<void>(relationGrade, grade);
    writeBytes(object + 0x191, &saved.blocked, 1);
    return ok && nativeFailureCount() == before;
}
struct RelationshipRequest { int points = -1; uintptr_t object = 0; ULONGLONG due = 0; } relationRequest;
struct CriminalRequest {
    bool active = false;
    int character = 0, target = 0, steps = 0;
    bool fallback = false;
    ULONGLONG started = 0, due = 0;
} criminalRequest;
int currentCharacter() {
    const auto hash = static_cast<uint32_t>(PLAYER::VI_GET_PLAYER_CHARACTER_HASH(PLAYER::GET_PLAYER_INDEX()));
    return hash == playerLucia ? 0 : hash == playerJason ? 1 : -1;
}
// The game's record values 2, 4, 5 and 7 are the four levels gta6master shows as 0-3.
int criminalLevelOf(int character, int* raw = nullptr) {
    const int actual = vh::invoke<int>(criminalLevel, storyCharacters[character]);
    if (raw) *raw = actual;
    return actual == 2 ? 0 : actual == 4 ? 1 : actual == 5 ? 2 : actual == 7 ? 3 : -1;
}
void repair(::Vehicle v) {
    VEHICLE::SET_VEHICLE_FIXED(v);
    VEHICLE::SET_VEHICLE_ENGINE_HEALTH(v,1000.f);
    VEHICLE::SET_VEHICLE_BODY_HEALTH(v,1000.f);
    VEHICLE::SET_VEHICLE_PETROL_TANK_HEALTH(v,1000.f);
}
constexpr const char* weatherTypes[] = {
    "", "am_highpressure", "am_highpressure_cool", "am_clear", "am_clear_cool", "am_sunny",
    "am_scattered_clouds", "am_clouds", "am_mixed", "am_mixed_heavy", "am_overcast_light",
    "am_overcast_bright", "am_overcast", "am_haze", "am_haze_cool", "am_veryhaze", "am_misty",
    "am_patchymist", "am_fog", "am_veryfoggy", "am_seafog", "am_drizzle", "am_shower", "am_heavyshowera",
    "am_heavyshowerb", "am_rain", "am_heavyrain", "am_convection", "am_thunder", "am_thunder_lightning",
    "am_thunder_storm", "am_tropical_storm", "am_hurricane", "sandstorm"};
static_assert(std::size(weatherTypes)==size_t(features[Weather].count));
bool finitePosition(Vector3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
constexpr int deferred = -8;
int startRevealMap();
int startDiscoverPlaces(Ped p);
int applyNew(Id id, int opt, Ped p); // features.inc
void tickNew(Ped p);
void releaseNew(Ped p);
void setStarCap(bool six);
constexpr float carJumpImpulse = 14.f, carJumpMaxSpeed = 48.f;
struct PendingCheck {
    Id id=Count;
    int option=0;
    Ped player{};
    Entity target{};
    Vector3 destination{};
    ULONGLONG started=0;
    bool retried=false;
    uint32_t vehicle_handle=0;
    int probe=0;
    bool camera_targeted=false;
} pending;
int observeLater(Id id,int option,Ped p,Entity target={},Vector3 dest={}) {
    pending={id,option,p,target,dest,GetTickCount64(),false};
    return deferred;
}
int checkEffect(Ped p) {
    const auto& c=pending;
    const auto now=GetTickCount64();
    if (!p.valid() || p!=c.player) {
        if (c.id==SelectVehicleTarget) vehicle_target::retire(c.probe,now);
        return -1;
    }
    const auto elapsed=now-c.started;
    if (c.id==SelectVehicleTarget) {
        bool waiting=false;
        const int outcome=vehicle_target::poll(c.probe,p,waiting,elapsed<1500);
        if (waiting) {
            if (elapsed<1500) return deferred;
            vehicle_target::retire(c.probe,now);
        }
        if (!waiting && elapsed<1500 && outcome==vehicle_target::no_hit &&
            c.option+1<vehicle_target::sample_count) {
            const int probe=vehicle_target::start_sample(p,c.option+1);
            if (!probe) return -6;
            pending.probe=probe;
            ++pending.option;
            return deferred;
        }
        if (outcome <= 0) vehicle_target::clear(p);
        return outcome>0 ? int(c.id)+1 : outcome;
    }
    if (c.camera_targeted &&
        !vehicle_target::within_reach({c.player,c.target,c.vehicle_handle},p)) return vehicle_target::stale;
    bool matched=false;
    if(c.id==Stars) matched=PLAYER::GET_PLAYER_WANTED_LEVEL(p)==c.option;
    else if (c.id==DisableAlarm) {
        if (!c.camera_targeted && PED::GET_VEHICLE_PED_IS_USING(p,FALSE)!=c.target) return -7;
        matched=!VEHICLE::IS_VEHICLE_ALARM_ACTIVATED(c.target);
    } else if (features[c.id].page==extras::Vehicle) {
        const bool access_check=vehicle_access_enabled &&
            (c.id==Nearest || c.id==Doors || c.id==RemoveTracker);
        if(!access_check && !c.camera_targeted && !ENTITY::DOES_ENTITY_EXIST(c.target))return -7;
        switch(c.id){
        case CarJump: {
            const auto velocity=ENTITY::GET_ENTITY_SPEED_VECTOR(c.target,FALSE);
            if (finitePosition(velocity) && velocity.z>c.destination.z+.5f) return CarJump+1;
            return elapsed>=300 ? -7 : deferred;
        }
        case Repair: {
            const float engine=VEHICLE::GET_VEHICLE_ENGINE_HEALTH(c.target);
            const float body=VEHICLE::GET_VEHICLE_BODY_HEALTH(c.target);
            matched=(engine>=990.f && body>=990.f) || (engine>=0.99f && engine<=1.01f && body>=0.99f && body<=1.01f);
            break;
        }
        case Flip: matched=ENTITY::GET_ENTITY_UPRIGHT_VALUE(c.target)>.85f;break;
        case Stop: matched=ENTITY::GET_ENTITY_SPEED(c.target)<1.f;break;
        case Boost: matched=ENTITY::GET_ENTITY_SPEED(c.target)>c.destination.x+3.f;break;
        case Nearest:
            if (!vehicle_access_enabled) { matched=VEHICLE::GET_PED_IN_VEHICLE_SEAT(c.target,-1)==p; break; }
            [[fallthrough]];
        case Doors: {
            uint32_t handle=0;
            if (!vehicle_access::identity(c.target,handle) || handle!=c.vehicle_handle) return -7;
            vehicle_access::LockState lock{};
            if (!vehicle_access::read_lock(c.target,lock)) return -6;
            if (!vehicle_access::unlocked(lock)) return elapsed>=2000 ? -13 : deferred;
            if (c.id==Doors) { matched=true; break; }
            const auto before=nativeFailureCount();
            const auto driver=VEHICLE::GET_PED_IN_VEHICLE_SEAT(c.target,-1);
            if (nativeFailureCount()!=before) return -6;
            if (driver==p) { matched=true; break; }
            if (!c.retried) {
                if (driver.valid() || !VEHICLE::IS_VEHICLE_SEAT_FREE(c.target,-1)) return -14;
                if (nativeFailureCount()!=before) return -6;
                pending.retried=true;
                pending.started=GetTickCount64();
                PED::SET_PED_INTO_VEHICLE(p,c.target,-1);
                return deferred;
            }
            if (driver.valid()) return -14;
            break;
        }
        case RemoveTracker: {
            if (!c.camera_targeted && PED::GET_VEHICLE_PED_IS_USING(p,FALSE)!=c.target) return -7;
            uint32_t part=0,handle=0;
            const int scan=vehicle_access::read_tracker(c.target,part,handle);
            if (handle!=c.vehicle_handle) return -7;
            if (scan==vehicle_access::no_tracker) { matched=true; break; }
            if (scan!=1) return scan;
            if (part!=static_cast<uint32_t>(c.option)) return -12;
            break;
        }
        default:return -7;
        }
    } else {
        if(!ENTITY::DOES_ENTITY_EXIST(c.target))return -7;
        Vector3 actual=ENTITY::GET_ENTITY_COORDS(c.target,FALSE);
        auto dest=c.destination;
        matched=finitePosition(actual) && std::abs(actual.x-dest.x)<1.5f &&
                std::abs(actual.y-dest.y)<1.5f && std::abs(actual.z-dest.z)<2.5f;
        if(!matched && elapsed>=150 && elapsed<1000 && !c.retried) {
            pending.retried=true;
            ENTITY::SET_ENTITY_COORDS_NO_OFFSET(c.target,dest,FALSE,FALSE,FALSE,-1.f);
        }
    }
    if(matched){
        if(c.id!=RemoveTracker) activeOptions[c.id]=c.option;
        return int(c.id)+1;
    }
    return elapsed>=1500 ? -7 : deferred;
}
// Negative results are shown in the menu. All game calls run on the script fiber.
int apply(Id id,int opt,Ped p) {
    if (id==Nitro && !opt) {
        activeOptions[Nitro]=0;
        nitroTarget={};
        return int(id)+1;
    }
    if (!p.valid() && id != FreecamPause && !(id == Freecam && !opt)) return -1;
    const auto failuresBefore = nativeFailureCount();
    if ((id==ClearVehicleTarget || id==SelectVehicleTarget) && vehicle_target::auto_repair.vehicle.valid()) {
        activeOptions[AutoRepair]=0;
        vehicle_target::auto_repair={};
    }
    if (id==ClearVehicleTarget) {
        vehicle_target::clear(p);
        return int(id)+1;
    }
    if (id==SelectVehicleTarget) {
        const int probe=vehicle_target::start(p);
        if (!probe) return -6;
        observeLater(id,opt,p);
        pending.probe=probe;
        return deferred;
    }
    bool camera_targeted=features[id].page==extras::Vehicle && vehicle_target::explicit_selection;
    ::Vehicle v{};
    if (camera_targeted && !(id==AutoRepair && !opt)) {
        if (!vehicle_target::within_reach(vehicle_target::selected,p)) {
            const ::Vehicle driving=PED::GET_VEHICLE_PED_IS_USING(p,FALSE);
            if (!driving.valid()) return vehicle_target::stale;
            vehicle_target::clear(p);
            camera_targeted=false;
            v=driving;
        } else {
            v=vehicle_target::selected.vehicle;
        }
    } else if (features[id].page==extras::Vehicle || id==Launch || id==Step || id==Partner) {
        v=PED::GET_VEHICLE_PED_IS_USING(p,FALSE);
    }
    const auto observe_vehicle=[&](Entity target,Vector3 dest=Vector3{}) {
        observeLater(id,opt,p,target,dest);
        if (camera_targeted) {
            pending.camera_targeted=true;
            pending.vehicle_handle=vehicle_target::selected.handle;
        }
        return deferred;
    };
    const bool nearby_unlock=vehicle_access_enabled && id==Doors && opt==3;
    if (vehicle_access_enabled && !camera_targeted && (id==Nearest || (nearby_unlock && !v.valid()))) {
        const Vector3 center=ENTITY::GET_ENTITY_COORDS(p,FALSE);
        Entity candidate{};
        if (!finitePosition(center) || !nativeExists(0x355B131B1FAD3E4Eull) ||
            !vehicle_access::nearest(center,v,candidate)) return -6;
        if (!candidate.valid()) return -5;
        v=candidate;
    }
    if (features[id].page==extras::Vehicle && id!=Nearest && id!=AutoRepair && id<PoliceIgnore && !v.valid()) return -2;
    if (vehicle_access_enabled && (id==Nearest || nearby_unlock)) {
        uint32_t handle=0;
        if (!vehicle_access::identity(v,handle)) return -6;
        if (id==Nearest) {
            if (!nativeExists(0x61E3F9C208A4F29Dull) || !nativeExists(0x8F49AC9944BF22DDull) ||
                !nativeExists(0x355B131B1FAD3E4Eull)) return -6;
            const auto driver=VEHICLE::GET_PED_IN_VEHICLE_SEAT(v,-1);
            if (nativeFailureCount()!=failuresBefore) return -6;
            if (driver==p) return int(id)+1;
            if (driver.valid() || !VEHICLE::IS_VEHICLE_SEAT_FREE(v,-1)) return -14;
        }
        if (nativeFailureCount()!=failuresBefore || !vehicle_access::unlock(v)) return -6;
        observe_vehicle(v);
        pending.vehicle_handle=handle;
        return deferred;
    }
    if (id==RemoveTracker) {
        if (!vehicle_access_enabled || !nativeExists(0xBAF45734DD937C4Eull)) return -6;
        uint32_t part=0,handle=0;
        const int scan=vehicle_access::read_tracker(v,part,handle);
        if (scan!=1) return scan;
        _UNNAMED::_0xBAF45734DD937C4E(v,static_cast<int32_t>(part));
        observe_vehicle(v);
        pending.option=static_cast<int32_t>(part);
        pending.vehicle_handle=handle;
        return deferred;
    }
    switch(id) {
    case Jump: lastJump=PED::IS_PED_JUMPING(p); break;
    case Run: if(!opt)releaseRunOverride(); break;
    case Launch: if(v.valid()) return -3; push(p,0,25); break;
    case Step: {Entity e=v.valid()?v:p; auto pos=ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(e,{0,5,0,0});
        auto start=ENTITY::GET_ENTITY_COORDS(e,FALSE);
        if(!finitePosition(start) || std::hypot(pos.x-start.x,pos.y-start.y)<2.f || !finitePosition(pos))return -7;
        move(e,pos);return observeLater(id,opt,p,e,pos);}
    case Partner: case Bring: {
        Ped other=PLAYER::VI_GET_SECONDARY_PLAYER_PED();
        if(!other.valid() || other==p)return -4;
        Entity dest=id==Bring?p:other;
        auto pos=ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(dest,{0,2.5f,0,0});
        if(!std::isfinite(pos.x)||!std::isfinite(pos.y)||!std::isfinite(pos.z)||pos.z < -100 || pos.z>3000)return -4;
        Entity target=id==Bring?other:(v.valid()?v:p);move(target,pos);return observeLater(id,opt,p,target,pos);
    }
    case Repair: repair(v);return observe_vehicle(v);
    case Wash: VEHICLE::SET_VEHICLE_DIRT_LEVEL(v,0.f);break;
    case Tyres: for(int i=0;i<8;++i) VEHICLE::SET_VEHICLE_TYRE_FIXED(v,i);break;
    case Flip: {auto rot=ENTITY::GET_ENTITY_ROTATION(v,2); ENTITY::SET_ENTITY_ROTATION(v,{0,0,rot.z,0},2,TRUE);return observe_vehicle(v);}
    case Boost: {PHYSICS::ACTIVATE_PHYSICS(v);if(nativeFailureCount()!=failuresBefore)return -6;float speed=ENTITY::GET_ENTITY_SPEED(v);VEHICLE::SET_VEHICLE_FORWARD_SPEED(v,speed+15.f,FALSE);
        return observe_vehicle(v,{speed,0,0,0});}
    case Stop: VEHICLE::SET_VEHICLE_FORWARD_SPEED(v,0.f,FALSE);
        ENTITY::SET_ENTITY_VELOCITY(v,{0,0,0,0});return observe_vehicle(v);
    case CarJump: {
        if (!nativeExists(0x95BE623A0D24F67Eull)) return -6;
        auto velocity=ENTITY::GET_ENTITY_SPEED_VECTOR(v,FALSE);
        if (!finitePosition(velocity) || nativeFailureCount()!=failuresBefore) return -6;
        if (velocity.z>=carJumpMaxSpeed-1.f) return jump_speed_limit;
        PHYSICS::ACTIVATE_PHYSICS(v);
        if (nativeFailureCount()!=failuresBefore) return -6;
        const float previous=velocity.z;
        velocity.z=(std::min)(carJumpMaxSpeed,(std::max)(0.f,previous)+carJumpImpulse);
        ENTITY::SET_ENTITY_VELOCITY(v,velocity);
        return observe_vehicle(v,{0,0,previous,0});
    }
    case Doors: if(opt==0){for(int i=0;i<6;++i) VEHICLE::SET_VEHICLE_DOOR_OPEN(v,i,FALSE,FALSE);}
        else if(opt==1) VEHICLE::SET_VEHICLE_DOORS_SHUT(v,FALSE);
        else VEHICLE::SET_VEHICLE_DOORS_LOCKED(v,opt==2?2:1);break;
    case Engine: VEHICLE::SET_VEHICLE_ENGINE_ON(v,opt==0,TRUE,FALSE);break;
    case Headlights: VEHICLE::SET_VEHICLE_LIGHTS(v,opt==0?0:(opt==1?3:1));break;
    case AutoRepair:
        vehicle_target::auto_repair=opt && camera_targeted ? vehicle_target::selected : vehicle_target::Target{};
        break;
    case DisableAlarm:
        if (!nativeExists(0xAF1B44ADE11A2AB3ull) || !nativeExists(0xBADBA0A62170658Bull)) return -6;
        VEHICLE::SET_VEHICLE_ALARM(v,FALSE);
        return observe_vehicle(v);
    case Refuel:
        if (!nativeExists(0x27AF2B2CB362AC7Bull)) return -6;
        vh::invoke<void>(0x27AF2B2CB362AC7Bull, v, 1.0f);
        break;
    case Nitro:
        if (!nativeExists(0xF8D9720AB9633C40ull) || !nativeExists(0xF8608BD96BB7A1E7ull)) return -6;
        vh::invoke<void>(0xF8D9720AB9633C40ull, v, 0x587B20F4u);
        vh::invoke<void>(0xF8608BD96BB7A1E7ull, v, 1.0f);
        if (nativeFailureCount()!=failuresBefore) return -6;
        nitroTarget=camera_targeted ? vehicle_target::selected : vehicle_target::Target{};
        break;
    case Nearest: {
        if (camera_targeted || !nativeExists(0x8F49AC9944BF22DDull) ||
            !nativeExists(0x355B131B1FAD3E4Eull) || !nativeExists(0x61E3F9C208A4F29Dull)) return -6;
        const auto nearby=VEHICLE::GET_CLOSEST_VEHICLE(ENTITY::GET_ENTITY_COORDS(p,FALSE),50.f,0,70);
        if (!nearby.valid()) return -5;
        const auto driver=VEHICLE::GET_PED_IN_VEHICLE_SEAT(nearby,-1);
        if (nativeFailureCount()!=failuresBefore) return -6;
        if (driver==p) return int(id)+1;
        if (driver.valid() || !VEHICLE::IS_VEHICLE_SEAT_FREE(nearby,-1)) return -14;
        if (nativeFailureCount()!=failuresBefore) return -6;
        PED::SET_PED_INTO_VEHICLE(p,nearby,-1);
        return observeLater(id,opt,p,nearby);
    }
    case RemoveTracker: return -6;
    case Kit: {constexpr const char* kits[]={"LOADOUT_CHEAT_BASIC_WEAPONS","LOADOUT_CHEAT_GUNSLINGER_WEAPONS","LOADOUT_CHEAT_HEAVY_WEAPONS","LOADOUT_CHEAT_STEALTH_WEAPONS"};
        WEAPON::_GIVE_WEAPON_COLLECTION_TO_PED(p,gameHash(kits[opt]),gameHash("loadout"));break;}
    case Stars: setStarCap(opt>5); PLAYER::CLEAR_PLAYER_WANTED_LEVEL(p); if(opt) PLAYER::VI_RAISE_PLAYER_WANTED_LEVEL(p,opt);
        return observeLater(id,opt,p);
    case AllVitals: {
        if (!nativeExists(0x9B2B5774602469A3ull) || !nativeExists(0xC3357AF4A6E5DEC9ull) ||
            !nativeExists(0x8A0D044446E8FB87ull)) return -6;
        int restored=0, unverified=0;
        for (int i=0; i<6; ++i) {
            const auto before=nativeFailureCount();
            const float max=PED::VI_GET_PED_VITAL_MAX(p,i);
            if (nativeFailureCount()!=before) { ++unverified; continue; }
            if (!(max>0.f) || !std::isfinite(max)) continue;
            PED::VI_SET_PED_VITAL(p,max,i);
            const float actual=PED::VI_GET_PED_VITAL(p,i);
            if (nativeFailureCount()==before && std::isfinite(actual) && actual>=max*.99f) ++restored;
            else ++unverified;
        }
        if (!restored) return -7;
        return unverified ? partial_vitals : int(id)+1;
    }
    case Clock: {constexpr int hours[]={6,12,19,0}; CLOCK::SET_CLOCK_TIME(hours[opt],0,0,FALSE);break;}
    case ShiftClock: CLOCK::SET_CLOCK_TIME((CLOCK::GET_CLOCK_HOURS()+(opt?23:1))%24,CLOCK::GET_CLOCK_MINUTES(),0,FALSE);break;
    case FreezeClock: CLOCK::PAUSE_CLOCK(opt!=0,FALSE);break;
    case Slow:
        if (!activeOptions[FreecamPause]) MISC::SET_TIME_SCALE(speeds[opt]);
        break;
    case FreecamPause:
        if (!freecam.cam || !activeOptions[Freecam]) return freecam_off;
        if (!nativeExists(0xAF7AB7A9697D509Full)) return -6;
        freecam.pauseSample = 0;
        MISC::SET_TIME_SCALE(opt ? 0.f : speeds[activeOptions[Slow].load()]);
        break;
    case Weather: // held by the tick, together with rain, snow and wind
        if (opt && (!nativeExists(0x01F6A4A5A6E8B0E5ull) || !nativeExists(0x09D5557CAEFDE2C9ull))) return -6;
        break;
    case Gravity: MISC::SET_GRAVITY_LEVEL(opt);break;
    case Traffic: case Peds: case Scatter: break;
    case Radio: AUDIO::SKIP_RADIO_FORWARD();break;
    case Camera: CAM::STOP_GAMEPLAY_CAM_SHAKING(TRUE);break;
    case Effects: GRAPHICS::CLEAR_TIMECYCLE_MODIFIER();break;
    case ExplosiveAmmo:
        if (opt && (!nativeExists(0x32F80E5ECB9E97D7ull) || !nativeExists(0x26A8372BB81C7A4Full) ||
                    !nativeExists(0xF47CF152597E83EEull) || !nativeExists(0x6C660BB25792A0F9ull) ||
                    !nativeExists(0x6256DACF8290A709ull))) return -6;
        break;
    case OneShotKill:
        if (opt && (!nativeExists(0x32F80E5ECB9E97D7ull) || !nativeExists(0x26A8372BB81C7A4Full) ||
                    !nativeExists(0xF47CF152597E83EEull) || !nativeExists(0xD225B15A307E896Eull) ||
                    !nativeExists(0x742054EA53D89812ull))) return -6;
        break;
    case RapidFire:
        if (opt && (!nativeExists(0x389F90D37989AB34ull) || !nativeExists(0x32F80E5ECB9E97D7ull) ||
                    !nativeExists(0x465FE2ABC5781BB4ull) || !nativeExists(0xB41E31626C906982ull) ||
                    !nativeExists(0x26A8372BB81C7A4Full) || !nativeExists(0xF467A691A6ACDFDFull) ||
                    !nativeExists(0xA7D6A859FDAD2D4Aull) || !nativeExists(0x6C660BB25792A0F9ull) ||
                    !nativeExists(0xE2DA35F466854298ull))) return -6;
        break;
    case Noclip:
        if (!opt) {
            releaseNoclip();
            break;
        }
        if (!nativeExists(0x294E68AB82610485ull) || !nativeExists(0xF6BAC47309907DF6ull) ||
            !nativeExists(0x6C660BB25792A0F9ull) || !nativeExists(0xA7D6A859FDAD2D4Aull) ||
            !nativeExists(0xEB31C3C7A18DFDD6ull) || !nativeExists(0x53E25C7ADC65CCAEull)) return -6;
        break;
    case Freecam:
        if (!opt) { releaseFreecam(); break; }
        if (!freecamNatives()) return -6;
        break; // the camera is made on the next tick
    case FreecamTeleport: {
        if (!freecam.cam || !activeOptions[Freecam]) return freecam_off;
        if (!finitePosition(freecam.pos) || !nativeExists(0x53E25C7ADC65CCAEull)) return -6;
        Entity mover = PED::GET_VEHICLE_PED_IS_USING(p, FALSE);
        if (!mover.valid() || !ENTITY::DOES_ENTITY_EXIST(mover)) mover = p;
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(mover, freecam.pos, FALSE, FALSE, FALSE, -1.f);
        break;
    }
    case NoRagdoll:
        if (!nativeExists(0xA95AB1D54ED7C88Full) || !nativeExists(0xE4B883B7859ACA96ull)) return -6;
        PED::SET_PED_CAN_RAGDOLL(p, opt ? FALSE : TRUE);
        // Falling off a bike or flying out through the windscreen is a separate state: 1 never,
        // 0 the game's default (scripthook-vi and ghst-trainer "seatbelt", re-applied the same way).
        PED::SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE(p, opt ? 1 : 0);
        lastRagdoll = GetTickCount64();
        break;
    case Relationship: {
        if (relationRequest.points >= 0) return duplicate_request;
        if (!nativeExists(relationSet) || !nativeExists(relationGrade) || !nativeExists(relationGet)) return -6;
        const uintptr_t object = relationshipObject();
        if (!object) return -6;
        const float now = vh::invoke<float>(relationGet);
        if (!std::isfinite(now)) return -6;
        // Options from lowest to highest: set 0, -25, -10, +10, +25, set 100.
        constexpr int steps[] = {0, -25, -10, 10, 25, 0};
        const int current = static_cast<int>(std::lround(now));
        const int points = opt == 0 ? 0 : opt == 5 ? 100 : std::clamp(current + steps[opt], 0, 100);
        if (!submitRelationship(points, object)) return -6;
        relationRequest = {points, object, GetTickCount64() + 250};
        activeOptions[id] = opt;
        return deferred; // finished by tick once the grade follows
    }
    case CriminalRecord: {
        if (criminalRequest.active) return duplicate_request;
        for (auto native : {criminalScore, criminalLevel, criminalState, criminalReset, criminalTransition})
            if (!nativeExists(native)) return -6;
        const int character = currentCharacter();
        if (character < 0) return -1;
        const int level = criminalLevelOf(character);
        if (level < 0) return -6;
        // Level 0 is the heaviest record and 3 a clean one (fallback scores -85 .. 0), so "Artır"
        // (option 0) moves toward 0 and "Azalt" toward 3.
        const int target = level + (opt ? 1 : -1);
        if (target < 0 || target > 3) return level_limit;
        const auto now = GetTickCount64();
        criminalRequest = {true, character, target, 0, false, now, now};
        activeOptions[id] = opt;
        return deferred;
    }
    case RevealMap: return startRevealMap();
    case DiscoverPlaces: return startDiscoverPlaces(p);
    default:
        if (id<PoliceIgnore) return -6;
        if (const int result=applyNew(id,opt,p); result!=int(id)+1) return result;
        break;
    }
    if(nativeFailureCount()!=failuresBefore)return -6;
    activeOptions[id]=opt;
    return int(id)+1;
}
void tickFreecam(Ped p) {
    if (!activeOptions[Freecam]) { releaseFreecam(); return; }
    // Scene transitions may temporarily remove the player while our camera still exists.
    Entity mover = freecam.frozen;
    if (p.valid()) {
        mover = PED::GET_VEHICLE_PED_IS_USING(p, FALSE);
        if (!mover.valid() || !ENTITY::DOES_ENTITY_EXIST(mover)) mover = p;
    } else if (!freecam.cam) return;
    const auto now = GetTickCount64();
    if (!freecam.cam) {
        const auto before = nativeFailureCount();
        const int cam = CAM::CREATE_CAMERA(scriptedCamera, TRUE);
        float pitch = 0.f, yaw = 0.f;
        const Vector3 pos = CAM::GET_GAMEPLAY_CAM_COORD();
        if (nativeFailureCount() != before || !cam || !finitePosition(pos) || !cameraRotation(pitch, yaw)) {
            if (cam && nativeFailureCount() == before) CAM::DESTROY_CAM(cam, FALSE);
            activeOptions[Freecam] = 0;
            logLine("Free camera: the game made no camera");
            completeAction(Freecam, -6);
            return;
        }
        freecam = {cam, pos, pitch, yaw, mover, now};
        long staleX = 0, staleY = 0;
        rawMouseTake(staleX, staleY); // motion from before the camera was on
        larpMouseSettings(freecam.mouseScale, freecam.mouseInvert);
        freecam.padInvert = nativeExists(lookInverted) && PAD::IS_LOOK_INVERTED();
        if (nativeExists(0x311391AF095691A5ull) && nativeExists(0x77262BD6D89991A6ull)) {
            const float fov = CAM::GET_GAMEPLAY_CAM_FOV();
            if (std::isfinite(fov) && fov > 1.f && fov < 170.f) CAM::SET_CAM_FOV(cam, fov);
        }
        ENTITY::FREEZE_ENTITY_POSITION(mover, TRUE);
        CAM::SET_CAM_ACTIVE(cam, TRUE);
        CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
    } else {
        // A mission or shop cleanup can destroy every script camera, ours too: make a new one in its place.
        if (nativeExists(camExists) && !CAM::DOES_CAM_EXIST(freecam.cam)) {
            const int cam = CAM::CREATE_CAMERA(scriptedCamera, TRUE);
            if (!cam) { activeOptions[Freecam] = 0; releaseFreecam(false); completeAction(Freecam, -6); return; }
            freecam.cam = cam;
            CAM::SET_CAM_ACTIVE(cam, TRUE);
            CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
            logLine("Free camera: the game destroyed the camera, made a new one");
        }
        // A script that turns on a camera of its own (a cutscene, a wardrobe or shop view, a mission scene)
        // takes the screen from the free camera. Take it back while the free camera is on.
        if (nativeExists(camRendering) && !CAM::IS_CAM_RENDERING(freecam.cam)) {
            CAM::SET_CAM_ACTIVE(freecam.cam, TRUE);
            CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
            if (freecam.retakes++ == 0) logLine("Free camera: took the screen back from another camera");

        }
        if (p.valid() && freecam.frozen != mover) {
            // Got in or out of a vehicle: hold the new body instead.
            if (freecam.frozen.valid() && freecam.frozen != noclipEntity && ENTITY::DOES_ENTITY_EXIST(freecam.frozen))
                ENTITY::FREEZE_ENTITY_POSITION(freecam.frozen, FALSE);
            freecam.frozen = mover;
            ENTITY::FREEZE_ENTITY_POSITION(mover, TRUE);
        }
        const float dt = std::clamp(static_cast<float>(now - freecam.last) * 0.001f, 0.001f, 0.2f);
        freecam.last = now;
        // Look. A script that holds the camera still (a wardrobe or shop view, a cutscene, a mission scene,
        // a phone or map screen) blocks the game's look control, and the gameplay camera then turns only
        // inside that script's limits. So the free camera reads the mouse's own motion (what LARP reads
        // before it becomes the look stick) and the pad's sticks through XInput: no script can block those.
        // The game's look control is used only for input neither of them sees (a pad that is not an Xbox
        // pad, say). Only sample gameplay rotation at startup so cutscene pans cannot steer free cam.
        constexpr float turn = 1.5707964f;      // 90 degrees a second at full deflection
        constexpr float mouseTurn = 0.0022f;    // radians a mouse count at LARP sensitivity 1 (about 0.13 degrees)
        const bool focused = gameFocused();
        long mouseX = 0, mouseY = 0;
        if (rawMouseTake(mouseX, mouseY) && focused) {
            freecam.rawMouse = true;
            freecam.lastMouse = now;
            const float k = mouseTurn * freecam.mouseScale;
            freecam.yaw -= static_cast<float>(mouseX) * k;
            freecam.pitch = std::clamp(freecam.pitch + static_cast<float>(freecam.mouseInvert ? mouseY : -mouseY) * k,
                                       -1.55f, 1.55f);
        }
        float sticks[4] = {};
        const bool pad = focused && padSticksRaw(sticks);
        const bool padLook = pad && (sticks[2] != 0.f || sticks[3] != 0.f);
        // LARP's look stick still moves for a moment after the mouse stops; it is the mouse already counted.
        const bool mouseRecent = freecam.rawMouse && now - freecam.lastMouse < 150;
        float lookX = 0.f, lookY = 0.f; // right and down positive, as the game's look control reads
        if (padLook && !mouseRecent) {
            lookX = sticks[2];
            lookY = freecam.padInvert ? sticks[3] : -sticks[3];
        } else if (focused && !freecam.rawMouse && !pad && p.valid() && !freecam.retakes) {
            lookX = PAD::GET_CONTROL_NORMAL(0, inputLookLR);
            lookY = PAD::GET_CONTROL_NORMAL(0, inputLookUD);
        }
        if (std::isfinite(lookX)) freecam.yaw -= lookX * turn * dt;
        if (std::isfinite(lookY)) freecam.pitch = std::clamp(freecam.pitch - lookY * turn * dt, -1.55f, 1.55f);
        float forward = (keyHeld('W') ? 1.0f : 0.0f) - (keyHeld('S') ? 1.0f : 0.0f);
        float side = (keyHeld('D') ? 1.0f : 0.0f) - (keyHeld('A') ? 1.0f : 0.0f);
        const float up = (keyHeld(VK_SPACE) ? 1.0f : 0.0f) - (keyHeld(VK_CONTROL) ? 1.0f : 0.0f);
        const bool padMove = pad && (sticks[0] != 0.f || sticks[1] != 0.f);
        const float padForward = padMove ? sticks[1] : focused ? -PAD::GET_CONTROL_NORMAL(0, inputMoveUD) : 0.f;
        const float padSide = padMove ? sticks[0] : focused ? PAD::GET_CONTROL_NORMAL(0, inputMoveLR) : 0.f;
        if (forward == 0.f && std::isfinite(padForward)) forward = padForward;
        if (side == 0.f && std::isfinite(padSide)) side = padSide;
        const float distance = static_cast<float>(freecamSpeed.load()) * (keyHeld(VK_SHIFT) ? 3.0f : 1.0f) * dt;
        const Vector3 d = cameraStep(freecam.pitch, freecam.yaw, forward, side, up, distance);
        const Vector3 next{freecam.pos.x + d.x, freecam.pos.y + d.y, freecam.pos.z + d.z, 0.f};
        if (finitePosition(next)) freecam.pos = next;
    }
    // Read the camera inputs first. These controls are suppressed for this frame only.
    if (nativeExists(0xF863094301664992ull)) {
        constexpr Hash movement[] = {
            inputMoveLR, inputMoveUD,
            0x8FD015D8u, 0xD27782E3u, 0x7065027Du, 0xB4E465B4u, // up, down, left, right
            0x8FFC75D6u, 0xD9D0E1C0u, 0xDB096B85u, // sprint, jump, duck
        };
        for (Hash control : movement) PAD::DISABLE_CONTROL_ACTION(0, control, FALSE);
    }
    const float k = cameraInDegrees ? 57.29578f : 1.0f;
    if (nativeExists(0xCA838E0E35E4CF5Cull)) CAM::STOP_CAM_POINTING(freecam.cam);
    CAM::SET_CAM_COORD(freecam.cam, freecam.pos, FALSE);
    CAM::SET_CAM_ROT(freecam.cam, Vector3{freecam.pitch * k, 0.f, freecam.yaw * k, 0.f}, 2, FALSE);
}
void tickProgress(Ped) {
    const auto now = GetTickCount64();
    if (relationRequest.points >= 0 && now >= relationRequest.due) {
        const auto request = relationRequest;
        relationRequest = {};
        const int points = request.points;
        const int grade = points < 21 ? 0 : points < 61 ? 1 : points < 86 ? 2 : 3;
        bool ok = relationshipObject() == request.object && submitGrade(grade, request.object);
        if (ok) {
            const float actual = vh::invoke<float>(relationGet);
            ok = std::isfinite(actual) && std::fabs(actual - points) < 0.5f;
        }
        completeAction(Relationship, ok ? Relationship + 1 : -7);
    }
    auto& record = criminalRequest;
    if (!record.active || now < record.due) return;
    int actual = 0;
    const int mapped = criminalLevelOf(record.character, &actual);
    if (mapped == record.target) {
        record.active = false;
        completeAction(CriminalRecord, CriminalRecord + 1);
    } else if (mapped < 0 || record.fallback || now - record.started > 20000) {
        record.active = false;
        char line[128];
        std::snprintf(line, sizeof(line), "Criminal record change unconfirmed: character=%d requested=%d game=%d",
            record.character, record.target, actual);
        logLine(line);
        completeAction(CriminalRecord, -7);
    } else if (record.steps >= 6) {
        constexpr float scores[] = {-85.0f, -56.0f, -26.0f, 0.0f};
        vh::invoke<void>(criminalScore, storyCharacters[record.character], scores[record.target]);
        record.fallback = true;
        record.due = now + 1500;
    } else {
        // The game's own record events, one step at a time, as gta6master sends them.
        if (vh::invoke<int>(criminalState, storyCharacters[record.character]) == 3)
            vh::invoke<void>(criminalReset, storyCharacters[record.character], 0);
        const uint32_t action = mapped < record.target ? 0xA03E7082u : (actual == 4 ? 0x6D9937B9u : 0x5BF31C91u);
        vh::invoke<void>(criminalTransition, storyCharacters[record.character], action, Vector3{});
        ++record.steps;
        record.due = now + 1500;
    }
}
// Teleports through the game's own SET_ENTITY_COORDS_NO_OFFSET (as free cam teleport does). The SDK's
// position write could be put back by the game a moment later, on foot and in a car. A seated player
// is moved with the vehicle, everyone and everything in it.
std::mutex vehicleMoveMutex;
bool vehicleMoveQueued = false;
Vector3 vehicleMoveTarget{};
std::atomic<int> vehicleMoveResult{0}; // 0 nothing to report, 1 moved, -2 no player, -6 native failure
constexpr uint64_t vehicleOnGroundNative = 0xFE1F80AD8D9CCCDAull; // SET_VEHICLE_ON_GROUND_PROPERLY

// Whether the player sits in a vehicle, refreshed every script tick: -1 before the first tick.
// The SDK's on-foot check can pass in a car, which moves only the player and the game puts them back.
std::atomic<int> playerSeated{-1};

void tickVehicleMove(Ped p) {
    if (nativeExists(0xE5D157829F6B52FEull)) {
        const Entity seat = p.valid() ? PED::GET_VEHICLE_PED_IS_USING(p, FALSE) : Entity{};
        playerSeated = seat.valid() && ENTITY::DOES_ENTITY_EXIST(seat) ? 1 : 0;
    }
    Vector3 target{};
    {
        std::lock_guard<std::mutex> lock(vehicleMoveMutex);
        if (!vehicleMoveQueued) return;
        vehicleMoveQueued = false;
        target = vehicleMoveTarget;
    }
    if (!p.valid() || !ENTITY::DOES_ENTITY_EXIST(p)) { vehicleMoveResult = -2; return; }
    if (!nativeExists(0x53E25C7ADC65CCAEull)) { vehicleMoveResult = -6; return; }
    Entity v = PED::GET_VEHICLE_PED_IS_USING(p, FALSE);
    const bool seated = v.valid() && ENTITY::DOES_ENTITY_EXIST(v);
    const Entity mover = seated ? v : p;
    const auto before = nativeFailureCount();
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(mover, target, FALSE, FALSE, FALSE, -1.f);
    ENTITY::SET_ENTITY_VELOCITY(mover, {0, 0, 0, 0});
    if (seated && nativeExists(vehicleOnGroundNative)) vh::invoke<BOOL>(vehicleOnGroundNative, v, BOOL{TRUE}, 0, BOOL{FALSE});
    vehicleMoveResult = nativeFailureCount() == before ? 1 : -6;
}

// Reveal map: Kerosene's Reveal Map (MIT; Kyuhl, pull request #48). The pause map has one fog map,
// 0x36548962 (read from the running 1.0.2.1 game); the reveal native ignores any other hash. Its fog is
// cleared every 25 m over the bounds of the map's places, z 0, a few milliseconds of each script frame.
constexpr Hash fogMap = 0x36548962u;
constexpr uint64_t fowReveal = 0xA99134918CCB7BFDull, fowUpdate = 0x0815AC2C9CD55EF4ull;
constexpr float fowStep = 25.f, mapX0 = -10500.f, mapX1 = 3800.f, mapY0 = -8700.f, mapY1 = 9600.f;
constexpr int fowColumns = int((mapX1 - mapX0) / fowStep) + 1, fowRows = int((mapY1 - mapY0) / fowStep) + 1;
constexpr int fowFrameBudgetMs = 4;
struct RevealJob {
    bool active = false;
    int row = 0, column = 0;
    uint64_t points = 0, frames = 0;
    ULONGLONG started = 0;
} revealJob;
int startRevealMap() {
    if (revealJob.active) return duplicate_request;
    if (!nativeExists(fowReveal) || !nativeExists(fowUpdate)) return -6;
    revealJob = {true, 0, 0, 0, 0, GetTickCount64()};
    return deferred; // finished by tickRevealMap
}
void tickRevealMap() {
    auto& job = revealJob;
    if (!job.active) return;
    LARGE_INTEGER frequency{}, start{}, now{};
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&start);
    const LONGLONG budget = frequency.QuadPart * fowFrameBudgetMs / 1000;
    const auto before = nativeFailureCount();
    ++job.frames;
    for (int sinceCheck = 0; job.row < fowRows;) {
        HUD::SET_MINIMAP_FOW_REVEAL_COORDINATE(
            Vector3{mapX0 + job.column * fowStep, mapY0 + job.row * fowStep, 0.f, 0.f}, fogMap);
        ++job.points;
        if (++job.column == fowColumns) { job.column = 0; ++job.row; }
        if (++sinceCheck < 64) continue;
        sinceCheck = 0;
        if (nativeFailureCount() != before) break;
        QueryPerformanceCounter(&now);
        if (now.QuadPart - start.QuadPart >= budget) break;
    }
    if (nativeFailureCount() == before && job.row < fowRows) return;
    if (nativeFailureCount() == before) MAP::_SET_MINIMAP_FOW_SHOULD_UPDATE(TRUE, fogMap);
    const bool ok = nativeFailureCount() == before;
    job.active = false;
    char line[160];
    std::snprintf(line, sizeof(line), "Reveal map %s: %llu points over %llu frames in %llu ms",
        ok ? "finished" : "failed", static_cast<unsigned long long>(job.points),
        static_cast<unsigned long long>(job.frames), static_cast<unsigned long long>(GetTickCount64() - job.started));
    logLine(line);
    completeAction(RevealMap, ok ? RevealMap + 1 : -6);
}

// Discover places: the game discovers a shop or place once the player is near it, so the player (or the
// vehicle they sit in) is held frozen above each listed place for a couple of script frames, then brought
// back where they started. Frames in which the game timer stands still (pause menu, map) or a loading
// screen or character switch shows don't count, so the tour waits there and goes on afterwards.
struct PlacePoint { float x, y; };
constexpr PlacePoint discoverPlaces[] = {
#include "discover_places.inc"
};
static_assert(sizeof(discoverPlaces) / sizeof(discoverPlaces[0]) == discover_place_count);
constexpr int framesPerPlace = 2;
constexpr float placeHeightAbove = 3.f, placeFallbackHeight = 30.f;
constexpr uint64_t placeNatives[] = {0xE5D157829F6B52FEull, 0x53E25C7ADC65CCAEull, 0x294E68AB82610485ull,
    0x582C0998B0981713ull, 0x12754704D63DB404ull, 0x6C660BB25792A0F9ull};
struct DiscoverJob {
    bool active = false, cancel = false;
    Ped player{};
    Entity mover{};
    Vector3 origin{};
    int index = 0, frames = 0, lastTimer = 0;
    ULONGLONG started = 0;
} discoverJob;
void finishDiscover(int result) {
    auto& job = discoverJob;
    if (job.mover.valid() && ENTITY::DOES_ENTITY_EXIST(job.mover)) {
        ENTITY::FREEZE_ENTITY_POSITION(job.mover, FALSE);
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(job.mover, job.origin, FALSE, FALSE, FALSE, -1.f);
        ENTITY::SET_ENTITY_VELOCITY(job.mover, {});
    }
    char line[160];
    const int visited = (std::min)(discover_place_count, job.index + (job.frames > 0 ? 1 : 0));
    std::snprintf(line, sizeof(line), "Discover places %s: %d of %d places in %llu ms",
        result == DiscoverPlaces + 1 ? "finished" : result == cancelled ? "cancelled" : "stopped",
        visited, discover_place_count, static_cast<unsigned long long>(GetTickCount64() - job.started));
    logLine(line);
    activeOptions[DiscoverPlaces] = 0;
    job = {};
    completeAction(DiscoverPlaces, result);
}
int startDiscoverPlaces(Ped p) {
    auto& job = discoverJob;
    if (job.active) { job.cancel = true; return deferred; } // pressed again while running: cancel
    for (auto native : placeNatives) if (!nativeExists(native)) return -6;
    const Entity seat = PED::GET_VEHICLE_PED_IS_USING(p, FALSE);
    const Entity mover = seat.valid() && ENTITY::DOES_ENTITY_EXIST(seat) ? seat : Entity(p);
    const Vector3 origin = ENTITY::GET_ENTITY_COORDS(mover, FALSE);
    if (!finitePosition(origin)) return -6;
    job = {true, false, p, mover, origin, 0, 0, MISC::GET_GAME_TIMER(), GetTickCount64()};
    activeOptions[DiscoverPlaces] = 1;
    return deferred; // finished by tickDiscoverPlaces
}
void tickDiscoverPlaces(Ped p) {
    auto& job = discoverJob;
    if (!job.active) return;
    if (!p.valid() || p != job.player || !ENTITY::DOES_ENTITY_EXIST(job.mover)) { finishDiscover(-1); return; }
    if (job.cancel) { finishDiscover(cancelled); return; }
    const int timer = MISC::GET_GAME_TIMER();
    const bool running = timer != job.lastTimer;
    job.lastTimer = timer;
    if (!running || (nativeExists(0x6F9A64F38E2B40A7ull) && DLC::GET_IS_LOADING_SCREEN_ACTIVE()) ||
        (nativeExists(0xAD6886E212DF34E0ull) && STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS())) return;
    if (job.frames > 0) {
        if (--job.frames > 0) return;
        ++job.index;
    }
    if (job.index >= discover_place_count) { finishDiscover(DiscoverPlaces + 1); return; }
    const auto& place = discoverPlaces[job.index];
    float ground = PATHFIND::GET_APPROX_HEIGHT_FOR_POINT(place.x, place.y);
    if (!std::isfinite(ground) || ground < -100.f || ground > 1500.f) ground = placeFallbackHeight - placeHeightAbove;
    const auto before = nativeFailureCount();
    ENTITY::FREEZE_ENTITY_POSITION(job.mover, TRUE);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(job.mover, Vector3{place.x, place.y, ground + placeHeightAbove, 0.f},
        FALSE, FALSE, FALSE, -1.f);
    if (nativeFailureCount() != before) { finishDiscover(-6); return; }
    job.frames = framesPerPlace;
    activeOptions[DiscoverPlaces] = job.index + 1;
}

// Place teleport: the search box's places have no height. The player, or the vehicle they sit in, is held
// frozen above the place while the game loads its collision, then set on the ground found under it. Frames
// in which the game timer stands still or a loading screen shows don't count.
constexpr uint64_t placeGroundNative = 0x9CE61954D5D63565ull;    // GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD
constexpr uint64_t placeCollisionNative = 0x9D5FCC36F5C8DF0Eull; // REQUEST_COLLISION_AT_COORD
constexpr uint64_t placeFloorNative = 0xB0D1AE7ACC9AEE5Cull;     // GET_APPROX_FLOOR_FOR_POINT
constexpr int placeSettleFrames = 3, placeWaitFrames = 240;
std::mutex placeMoveMutex;
bool placeMoveQueued = false;
float placeMoveX = 0.f, placeMoveY = 0.f;
std::atomic<int> placeMoveResult{0}; // 0 nothing to report, 1 on the ground, 2 ground not found, -2 no player, -6 native failure, -7 busy
struct PlaceJob {
    bool active = false, seated = false;
    Ped player{};
    Entity mover{};
    float x = 0.f, y = 0.f, hold = 0.f, floor = 0.f;
    int frames = 0, lastTimer = 0;
} placeJob;
bool placeHeightValid(float z) { return std::isfinite(z) && z > -100.f && z < 1500.f; }
void finishPlaceMove(float z, int result) {
    auto& job = placeJob;
    if (ENTITY::DOES_ENTITY_EXIST(job.mover)) {
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(job.mover, Vector3{job.x, job.y, z, 0.f}, FALSE, FALSE, FALSE, -1.f);
        ENTITY::FREEZE_ENTITY_POSITION(job.mover, FALSE);
        ENTITY::SET_ENTITY_VELOCITY(job.mover, {});
        if (job.seated && nativeExists(vehicleOnGroundNative)) vh::invoke<BOOL>(vehicleOnGroundNative, job.mover, BOOL{TRUE}, 0, BOOL{FALSE});
    }
    char line[128];
    std::snprintf(line, sizeof(line), "Place teleport to %.0f, %.0f: %s at z %.1f after %d frames", job.x, job.y,
        result == 1 ? "ground" : "no ground found, estimated height", z, job.frames);
    logLine(line);
    job = {};
    placeMoveResult = result;
}
// The first ground under each probe height, lowest probe first so a street wins over a roof.
bool findPlaceGround(float* ground) {
    auto& job = placeJob;
    const float starts[] = {job.floor + 4.f, job.floor + 15.f, job.hold + 5.f};
    for (float start : starts) {
        if (!placeHeightValid(start)) continue;
        Vector3 probe{job.x, job.y, start, 0.f};
        alignas(16) float z = 0.f;
        alignas(16) Vector3 normal{};
        if (vh::invoke<BOOL>(placeGroundNative, probe, reinterpret_cast<Any>(&z), reinterpret_cast<Any>(&normal)) &&
            placeHeightValid(z) && z <= start) {
            *ground = z;
            return true;
        }
    }
    return false;
}
void tickPlaceMove(Ped p) {
    auto& job = placeJob;
    bool start = false;
    {
        std::lock_guard<std::mutex> lock(placeMoveMutex);
        if (placeMoveQueued) {
            placeMoveQueued = false;
            start = true;
            job.x = placeMoveX;
            job.y = placeMoveY;
        }
    }
    if (start) {
        if (discoverJob.active) { job = {}; placeMoveResult = -7; return; }
        if (job.active && ENTITY::DOES_ENTITY_EXIST(job.mover)) ENTITY::FREEZE_ENTITY_POSITION(job.mover, FALSE);
        if (!p.valid() || !ENTITY::DOES_ENTITY_EXIST(p)) { job = {}; placeMoveResult = -2; return; }
        for (auto native : placeNatives) if (!nativeExists(native)) { job = {}; placeMoveResult = -6; return; }
        if (!nativeExists(placeGroundNative)) { job = {}; placeMoveResult = -6; return; }
        const Entity seat = PED::GET_VEHICLE_PED_IS_USING(p, FALSE);
        job.seated = seat.valid() && ENTITY::DOES_ENTITY_EXIST(seat);
        job.mover = job.seated ? seat : Entity(p);
        job.player = p;
        float height = PATHFIND::GET_APPROX_HEIGHT_FOR_POINT(job.x, job.y);
        if (!placeHeightValid(height)) height = placeFallbackHeight - placeHeightAbove;
        job.hold = height + placeHeightAbove;
        job.floor = nativeExists(placeFloorNative) ? vh::invoke<float>(placeFloorNative, job.x, job.y) : height;
        if (!placeHeightValid(job.floor) || job.floor > height + 1.f) job.floor = height;
        job.frames = 0;
        job.lastTimer = MISC::GET_GAME_TIMER();
        job.active = true;
        const auto before = nativeFailureCount();
        ENTITY::FREEZE_ENTITY_POSITION(job.mover, TRUE);
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(job.mover, Vector3{job.x, job.y, job.hold, 0.f}, FALSE, FALSE, FALSE, -1.f);
        ENTITY::SET_ENTITY_VELOCITY(job.mover, {});
        if (nativeFailureCount() != before) { ENTITY::FREEZE_ENTITY_POSITION(job.mover, FALSE); job = {}; placeMoveResult = -6; return; }
        return;
    }
    if (!job.active) return;
    if (!p.valid() || p != job.player || !ENTITY::DOES_ENTITY_EXIST(job.mover)) { job = {}; placeMoveResult = -2; return; }
    const int timer = MISC::GET_GAME_TIMER();
    const bool running = timer != job.lastTimer;
    job.lastTimer = timer;
    if (!running || (nativeExists(0x6F9A64F38E2B40A7ull) && DLC::GET_IS_LOADING_SCREEN_ACTIVE()) ||
        (nativeExists(0xAD6886E212DF34E0ull) && STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS())) return;
    ++job.frames;
    if (nativeExists(placeCollisionNative)) vh::invoke<void>(placeCollisionNative, Vector3{job.x, job.y, job.floor, 0.f});
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(job.mover, Vector3{job.x, job.y, job.hold, 0.f}, FALSE, FALSE, FALSE, -1.f);
    if (job.frames < placeSettleFrames) return;
    float ground = 0.f;
    if (findPlaceGround(&ground)) { finishPlaceMove(ground + (job.seated ? 0.6f : 1.f), 1); return; }
    if (job.frames >= placeWaitFrames) finishPlaceMove(job.hold, 2);
}

// Rapid fire. The game's own wait between shots is not the limit (clearing the weapon's next-shot time
// changed nothing in game), so while the fire button is held the script fires one more bullet of the
// player's current weapon each tick, from just in front of the player along the camera's aim, with
// SHOOT_SINGLE_BULLET_BETWEEN_COORDS (12 cells: two vectors, damage, a flag, the weapon, the owner,
// a flag, speed, a flag; the layout scripthook-vi's table and ours both give). The owner is the player,
// so hits count as the player's. It fires while the fire button is held and the player is free aiming or
// shooting from a vehicle, or the game fired one of the player's shots in the last 400 ms or since the
// button went down (so a click on the trainer menu or a melee swing fires nothing).
constexpr int rapidDamage = 60;
constexpr ULONGLONG rapidHoldMs = 400, rapidIntervalMs = 45, rapidSeatedShotMs = 150;
constexpr Hash weaponUnarmed = 0xA2719263u;
// INPUT_ATTACK, INPUT_ATTACK2, INPUT_VEH_ATTACK, INPUT_VEH_PASSENGER_ATTACK
constexpr Hash inputAttack = 0x07CE1E61u, inputAttack2 = 0x0283C582u;
constexpr Hash inputVehicleAttack = 0xF4330038u, inputPassengerAttack = 0x27AD4433u;
// The fire button on the mouse or any pad. The game's own controls also cover pads XInput does not list
// (a DualSense the launcher reads itself) and remapped buttons. In a vehicle the right trigger is the
// accelerator, so there it never counts by itself, and the passenger's control only counts for a passenger.
bool fireHeld(bool seated, bool driving) {
    if (!gameFocused()) return false;
    if (keyHeld(VK_LBUTTON)) return true;
    if (!seated && (padTriggersRaw() & 2)) return true;
    if (!nativeExists(0x6A8DA5B50C5DE432ull)) return false;
    if (!seated) return PAD::IS_CONTROL_PRESSED(0, inputAttack) || PAD::IS_CONTROL_PRESSED(0, inputAttack2);
    return PAD::IS_CONTROL_PRESSED(0, inputVehicleAttack) ||
        (!driving && PAD::IS_CONTROL_PRESSED(0, inputPassengerAttack));
}
void tickRapidFire(Ped p) {
    if (!activeOptions[RapidFire] || !p.valid()) { rapidBurst = 0; return; }
    const ULONGLONG now = GetTickCount64();
    const auto before = nativeFailureCount();
    const bool shooting = PED::IS_PED_SHOOTING(p);
    if (shooting) rapidLastGameShot = now;
    const bool seated = PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE);
    bool driving = false;
    if (seated) {
        const auto vehicle = PED::GET_VEHICLE_PED_IS_USING(p, FALSE);
        driving = !vehicle.valid() || VEHICLE::GET_PED_IN_VEHICLE_SEAT(vehicle, -1) == p;
    }
    // Shots still coming from a vehicle mean the button is held, whichever one the pad uses for it.
    const bool held = fireHeld(seated, driving) ||
        (seated && rapidLastGameShot && gameFocused() && now - rapidLastGameShot <= rapidSeatedShotMs);
    if (!held) { rapidBurst = 0; return; }
    Hash weapon = 0;
    if (!WEAPON::GET_CURRENT_PED_WEAPON(p, reinterpret_cast<Any>(&weapon), 0, FALSE) || !weapon ||
        weapon == weaponUnarmed) { rapidBurst = 0; return; }
    if (shooting) rapidBurst = weapon;
    else if (rapidBurst != weapon) rapidBurst = 0;
    if (now - rapidLastShot < rapidIntervalMs) return;
    const bool aiming = seated
        ? nativeExists(0xE4070D404D3F7933ull) && PED::IS_PED_DOING_DRIVEBY(p)
        : PLAYER::IS_PLAYER_FREE_AIMING(PLAYER::GET_PLAYER_INDEX());
    if (!aiming && !rapidBurst && (!rapidLastGameShot || now - rapidLastGameShot > rapidHoldMs)) return;
    const Vector3 cam = CAM::GET_GAMEPLAY_CAM_COORD();
    const Vector3 pedPos = ENTITY::GET_ENTITY_COORDS(p, TRUE);
    float pitch = 0.f, yaw = 0.f;
    if (nativeFailureCount() != before || !cameraRotation(pitch, yaw) || !finitePosition(cam) ||
        !finitePosition(pedPos)) return;
    const float cx = std::cos(pitch);
    const Vector3 dir{-std::sin(yaw) * cx, std::cos(yaw) * cx, std::sin(pitch), 0.f};
    // Start a little past the player's point on the aim line, so the bullet clears the player's body.
    const float pedProj = (pedPos.x - cam.x) * dir.x + (pedPos.y - cam.y) * dir.y + (pedPos.z - cam.z) * dir.z;
    // From a vehicle it also has to clear the bodywork; the game's own bullets cover those first metres.
    const float startDist = seated ? std::clamp(pedProj + 3.0f, 3.0f, 25.0f) : std::clamp(pedProj + 0.8f, 1.0f, 14.0f);
    const Vector3 from{cam.x + dir.x * startDist, cam.y + dir.y * startDist, cam.z + dir.z * startDist, 0.f};
    const Vector3 to{cam.x + dir.x * 300.f, cam.y + dir.y * 300.f, cam.z + dir.z * 300.f, 0.f};
    MISC::SHOOT_SINGLE_BULLET_BETWEEN_COORDS(from, to, rapidDamage, TRUE, weapon, p, FALSE, -1.0f, FALSE);
    if (nativeFailureCount() != before) return;
    rapidLastShot = now;
    rapidShots.fetch_add(1, std::memory_order_relaxed);
}
// In the world: a character, no loading screen, black screen or character switch for three seconds, with the
// game's clock running. The trainer switches the last session's cheats back on only then.
std::atomic<ULONGLONG> worldSince{0}, worldSeen{0};
int worldTimer = 0;
void tickInWorld(Ped p) {
    const bool playing = p.valid() &&
        !(nativeExists(0x6F9A64F38E2B40A7ull) && DLC::GET_IS_LOADING_SCREEN_ACTIVE()) &&
        !(nativeExists(0xAD6886E212DF34E0ull) && STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS()) &&
        !(nativeExists(0x20D007B80AB8D37Full) && CAM::IS_SCREEN_FADED_OUT());
    if (!playing) { worldSince = 0; return; }
    const ULONGLONG now = GetTickCount64();
    const int timer = MISC::GET_GAME_TIMER();
    if (timer != worldTimer) {
        if (!worldSince || now - worldSeen > 1000) worldSince = now;
        worldSeen = now;
    }
    worldTimer = timer;
}
bool inWorld() {
    const ULONGLONG now = GetTickCount64(), since = worldSince, seen = worldSeen;
    return since && now - since >= 3000 && now - seen <= 1000;
}
#include "features.inc"
void tick(Ped p) {
    tickInWorld(p);
    vehicle_target::drain(GetTickCount64());
    tickRapidFire(p);
    tickVehicleMove(p);
    tickRevealMap();
    tickDiscoverPlaces(p);
    tickPlaceMove(p);
    tickNew(p);
    if(releaseRun.exchange(false)){
        {
            std::lock_guard<std::mutex> lock(commandMutex);
            commandQueue.erase(std::remove_if(commandQueue.begin(), commandQueue.end(),
                [](const QueuedAction& q) { return q.encoded / option_slots == Run; }), commandQueue.end());
        }
        activeOptions[Run]=0;
        releaseRunOverride();
        // The trainer is unloading: never leave the view on a script camera.
        activeOptions[Freecam]=0;
        releaseFreecam();
        releaseNew(p);
    }
    if(runOwner.valid() && runOwner!=p)releaseRunOverride();
    if(pending.id!=Count){
        auto before=nativeFailureCount();
        int result=checkEffect(p);
        if(nativeFailureCount()!=before)result=-6;
        if(result!=deferred){
            if (pending.camera_targeted || pending.id==SelectVehicleTarget) vehicle_target::publish(p);
            const auto id=pending.id;
            pending={};
            completeAction(id,result);
        }
    }
    if (const auto queued=pending.id==Count ? takeAction() : QueuedAction{}; queued.encoded!=idle) {
        const auto id=Id(queued.encoded/option_slots);
        const int option=queued.encoded%option_slots;
        auto before=nativeFailureCount();
        int result;
        if(GetTickCount64()-queued.queuedAt>=maxQueueAgeMs) result=-9;
        else if(lastPed.valid() && p!=lastPed && queued.encoded!=Nitro*option_slots && id!=Freecam && id!=FreecamPause) result=-1;
        else result=apply(id,option==toggle_at_execution ? !activeOptions[id].load() : option,p);
        if(nativeFailureCount()!=before && queued.encoded/option_slots!=AllVitals){pending={};result=-6;}
        if(result!=deferred){
            if (vehicle_target::explicit_selection && p.valid() &&
                features[queued.encoded/option_slots].page==extras::Vehicle)
                vehicle_target::publish(p);
            completeAction(id,result);
        }
    }
    static ULONGLONG last_target_refresh=0;
    const auto now=GetTickCount64();
    if (vehicle_target::explicit_selection && now-last_target_refresh>=750) {
        last_target_refresh=now;
        if (vehicle_target::view_requested.exchange(false,std::memory_order_relaxed))
            vehicle_target::publish(p);
    }
    if (nitroTarget.vehicle.valid() && nitroTarget.owner!=p) {
        activeOptions[Nitro]=0;
        nitroTarget={};
    }
    tickFreecam(p);
    if (activeOptions[FreecamPause]) {
        MISC::SET_TIME_SCALE(0.f);
        if (now - freecam.pauseSample >= 2000 && nativeExists(0x582C0998B0981713ull)) {
            const unsigned timer = MISC::GET_GAME_TIMER();
            if (freecam.pauseSample) {
                char line[160]{};
                std::snprintf(line, sizeof(line),
                    "Free camera: wall=%llu ms game=%u ms ped=%d retakes=%d",
                    now - freecam.pauseSample, timer - freecam.pauseTimer, int(p.valid()), freecam.retakes);
                logLine(line);
            }
            freecam.pauseSample = now;
            freecam.pauseTimer = timer;
        }
    } else if (p.valid() && activeOptions[Slow]) MISC::SET_TIME_SCALE(speeds[activeOptions[Slow].load()]);
    if(!p.valid()) {
        lastPed={}; lastJump=false;return;
    }
    if(activeOptions[Jump]) {
        bool jumping=PED::IS_PED_JUMPING(p);
        if(p==lastPed && jumping && !lastJump)push(p,8,16);
        lastJump=jumping;
    }
    lastPed=p;
    tickProgress(p);
    if (activeOptions[NoRagdoll] && GetTickCount64()-lastRagdoll>=750) {
        // gta6master re-applies SET_PED_CAN_RAGDOLL every 750 ms: the game turns it back on.
        lastRagdoll=GetTickCount64();
        PED::SET_PED_CAN_RAGDOLL(p,FALSE);
        PED::SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE(p,1);
    }
    if(int rate=activeOptions[Run]){
        vehicle_access::set_run_multiplier(p,rates[rate]);
        PED::SET_PED_MOVE_RATE_OVERRIDE(p,rates[rate]);
        runOwner=p;
    }

    if(int density=activeOptions[Traffic]){
        VEHICLE::SET_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(densities[density]);
        VEHICLE::SET_RANDOM_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(densities[density]);
        VEHICLE::SET_PARKED_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(densities[density]);
    }
    if(int density=activeOptions[Peds]){
        PED::SET_PED_DENSITY_MULTIPLIER_THIS_FRAME(densities[density]);
        PED::SET_SCENARIO_PED_DENSITY_MULTIPLIER_THIS_FRAME(densities[density]);
    }
    if(activeOptions[Scatter])PLAYER::SET_ALL_RANDOM_PEDS_FLEE_THIS_FRAME(p);
    if(activeOptions[AutoRepair] && GetTickCount64()-lastRepair>=1000){
        lastRepair=GetTickCount64();
        const auto& target=vehicle_target::auto_repair;
        if (target.vehicle.valid()) {
            if (vehicle_target::within_reach(target,p)) repair(target.vehicle);
            else { activeOptions[AutoRepair]=0; vehicle_target::auto_repair={}; }
        } else {
            auto v=PED::GET_VEHICLE_PED_IS_USING(p,FALSE);
            if(v.valid())repair(v);
        }
    }
    static ULONGLONG lastNitro=0;
    if(activeOptions[Nitro] && GetTickCount64()-lastNitro>=500){
        lastNitro=GetTickCount64();
        ::Vehicle v{};
        if (nitroTarget.vehicle.valid()) {
            if (!vehicle_target::within_reach(nitroTarget,p)) {
                activeOptions[Nitro]=0;
                nitroTarget={};
                return;
            }
            v=nitroTarget.vehicle;
        } else {
            v=PED::GET_VEHICLE_PED_IS_USING(p,FALSE);
        }
        if(v.valid() && nativeExists(0xF8608BD96BB7A1E7ull))
            vh::invoke<void>(0xF8608BD96BB7A1E7ull, v, 1.0f);
    }
    if (shotProbe.handle > 0) {
        if ((!activeOptions[ExplosiveAmmo] && !activeOptions[OneShotKill]) || shotProbe.ped != p ||
            !nativeExists(0xAEF704E212175383ull)) {
            shotProbe = {};
        } else {
            BOOL hit = FALSE;
            alignas(16) Vector3 endPos{}, normal{};
            alignas(16) Entity hitEnt{};
            const auto before = nativeFailureCount();
            const auto state = SHAPETEST::GET_SHAPE_TEST_RESULT(shotProbe.handle,
                reinterpret_cast<Any>(&hit), reinterpret_cast<Any>(&endPos),
                reinterpret_cast<Any>(&normal), reinterpret_cast<Any>(&hitEnt), FALSE);
            if (nativeFailureCount() != before) {
                shotProbe = {};
            } else if (state == 2) {
                shotProbe = {};
                if (hit && finitePosition(endPos)) {
                    if (activeOptions[OneShotKill] && hitEnt.valid() && hitEnt != p &&
                        ENTITY::DOES_ENTITY_EXIST(hitEnt) && ENTITY::IS_ENTITY_A_PED(hitEnt)) {
                        ENTITY::SET_ENTITY_HEALTH(hitEnt, 0, p, FALSE, FALSE);
                    }
                    if (activeOptions[ExplosiveAmmo] && nativeExists(0x6256DACF8290A709ull)) {
                        FIRE::ADD_EXPLOSION(endPos, 2, 1.0f, TRUE, FALSE, 0.5f);
                    }
                }
            } else if (++shotProbe.frames >= 8) {
                shotProbe = {};
            }
        }
    }
    if (shotProbe.handle == 0 && (activeOptions[ExplosiveAmmo] || activeOptions[OneShotKill]) &&
        nativeExists(0x32F80E5ECB9E97D7ull) && PED::IS_PED_SHOOTING(p) &&
        GetTickCount64() - lastShotProbeAt >= 80) {
        lastShotProbeAt = GetTickCount64();
        const int player = PLAYER::GET_PLAYER_INDEX();
        alignas(16) Entity target{};
        const bool aimed = nativeExists(0xF47CF152597E83EEull) &&
            PLAYER::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT(player, reinterpret_cast<Any>(&target)) &&
            target.valid() && ENTITY::DOES_ENTITY_EXIST(target) && target != p;
        if (aimed) {
            if (activeOptions[OneShotKill] && ENTITY::IS_ENTITY_A_PED(target)) {
                ENTITY::SET_ENTITY_HEALTH(target, 0, p, FALSE, FALSE);
            }
            if (activeOptions[ExplosiveAmmo] && nativeExists(0x6256DACF8290A709ull)) {
                const Vector3 pos = ENTITY::GET_ENTITY_COORDS(target, TRUE);
                if (finitePosition(pos)) FIRE::ADD_EXPLOSION(pos, 2, 1.0f, TRUE, FALSE, 0.5f);
            }
        } else if (nativeExists(0xF467A691A6ACDFDFull) && nativeExists(0xA7D6A859FDAD2D4Aull) &&
                   nativeExists(0xC22B06F181160A27ull) && nativeExists(0xAEF704E212175383ull)) {
            const auto before = nativeFailureCount();
            const Vector3 cam = CAM::GET_GAMEPLAY_CAM_COORD();
            const Vector3 rot = CAM::GET_GAMEPLAY_CAM_ROT(2);
            const Vector3 pedPos = ENTITY::GET_ENTITY_COORDS(p, TRUE);
            if (nativeFailureCount() == before && finitePosition(cam) && finitePosition(pedPos) &&
                std::isfinite(rot.x) && std::isfinite(rot.z)) {
                // Scarlett gameplay camera rotation is already in radians.
                const float rx = rot.x;
                const float rz = rot.z;
                const float cx = std::cos(rx);
                const Vector3 dir{-std::sin(rz) * cx, std::cos(rz) * cx, std::sin(rx), 0.f};
                const float pedProj = (pedPos.x - cam.x) * dir.x + (pedPos.y - cam.y) * dir.y +
                    (pedPos.z - cam.z) * dir.z;
                const float startDist = std::clamp(pedProj, 1.0f, 12.0f);
                const Vector3 from{cam.x + dir.x * startDist, cam.y + dir.y * startDist, cam.z + dir.z * startDist, 0.f};
                const Vector3 to{cam.x + dir.x * 250.f, cam.y + dir.y * 250.f, cam.z + dir.z * 250.f, 0.f};
                const int probe = SHAPETEST::START_SHAPE_TEST_LOS_PROBE(from, to, -1, p, 0);
                if (nativeFailureCount() == before && probe > 0) {
                    shotProbe = {probe, 0, p};
                }
            }
        }
    }
    if (activeOptions[Noclip]) {
        Entity mover = PED::GET_VEHICLE_PED_IS_USING(p, FALSE);
        if (!mover.valid() || !ENTITY::DOES_ENTITY_EXIST(mover)) mover = p;
        if (noclipEntity != mover) {
            if (noclipEntity.valid()) releaseNoclip();
            noclipEntity = mover;
            ENTITY::FREEZE_ENTITY_POSITION(mover, TRUE);
            ENTITY::SET_ENTITY_COLLISION(mover, FALSE, FALSE, FALSE);
        }
        const ULONGLONG tick_now = GetTickCount64();
        const float dt = noclipLastTick
            ? std::clamp(static_cast<float>(tick_now - noclipLastTick) * 0.001f, 0.001f, 0.2f)
            : std::clamp(MISC::GET_FRAME_TIME(), 0.001f, 0.2f);
        noclipLastTick = tick_now;
        // The free camera takes the movement keys while it is on.
        const float fwd_input = freecam.cam ? 0.0f : (keyHeld('W') ? 1.0f : 0.0f) - (keyHeld('S') ? 1.0f : 0.0f);
        const float strafe_input = freecam.cam ? 0.0f : (keyHeld('D') ? 1.0f : 0.0f) - (keyHeld('A') ? 1.0f : 0.0f);
        const float up_input = freecam.cam ? 0.0f : (keyHeld(VK_SPACE) ? 1.0f : 0.0f) - (keyHeld(VK_CONTROL) ? 1.0f : 0.0f);
        float pitch = 0.f, yaw = 0.f;
        if ((fwd_input != 0.0f || strafe_input != 0.0f || up_input != 0.0f) && cameraRotation(pitch, yaw)) {
            // Along the camera's own angles: the camera-to-player line leaned sideways with the
            // over-the-shoulder offset, which made straight flight drift.
            const float distance = static_cast<float>(noclipSpeed.load()) * (keyHeld(VK_SHIFT) ? 3.0f : 1.0f) * dt;
            const Vector3 pos = ENTITY::GET_ENTITY_COORDS(mover, FALSE);
            const Vector3 d = cameraStep(pitch, yaw, fwd_input, strafe_input, up_input, distance);
            const Vector3 to{pos.x + d.x, pos.y + d.y, pos.z + d.z, 0.f};
            if (finitePosition(pos) && finitePosition(to))
                ENTITY::SET_ENTITY_COORDS_NO_OFFSET(mover, to, FALSE, FALSE, FALSE, -1.f);
        }
    } else if (noclipEntity.valid()) {
        releaseNoclip();
    }
}
}
// Pays `amount` dollars into the bank account; 1 when queued. bankDepositResult reports it once (bank::Outcome), then 0.
extern "C" __declspec(dllexport) int bankDeposit(int64_t amount) {
    using namespace extension;
    if (!ready.load() || amount <= 0 || amount > bank::most) return 0;
    std::lock_guard<std::mutex> lock(bank::mutex);
    if (bank::asked) return 0;
    bank::asked = amount;
    bank::outcome = 0;
    return 1;
}
extern "C" __declspec(dllexport) int bankDepositResult(int64_t* before,int64_t* after) {
    using namespace extension;
    std::lock_guard<std::mutex> lock(bank::mutex);
    const int result = bank::outcome;
    if (result && before && after) { *before = bank::before; *after = bank::after; }
    bank::outcome = 0;
    return result;
}
// The speedometer's numbers (extension::Telemetry, 8 floats) while you are in a vehicle; reading them keeps them coming.
extern "C" __declspec(dllexport) int vehicleTelemetry(float* out,int count) {
    using namespace extension;
    telemetryWanted = out != nullptr;
    const ULONGLONG at = telemetryAt;
    if (!out || count != sizeof(Telemetry) / sizeof(float) || !at || GetTickCount64() - at > 1000) return 0;
    std::lock_guard<std::mutex> lock(telemetryMutex);
    std::memcpy(out, &telemetry, sizeof(telemetry));
    return 1;
}
// Queues a vehicle teleport; 1 when queued. vehicleTeleportResult reports it once, then reads 0.
extern "C" __declspec(dllexport) int vehicleTeleport(float x,float y,float z) {
    using namespace extension;
    if (!ready.load() || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return 0;
    std::lock_guard<std::mutex> lock(vehicleMoveMutex);
    vehicleMoveTarget = {x, y, z};
    vehicleMoveQueued = true;
    vehicleMoveResult = 0;
    return 1;
}
// Queues a teleport to a place with no known height (see tickPlaceMove); 1 when queued.
// placeTeleportResult reports it once, then reads 0.
extern "C" __declspec(dllexport) int placeTeleport(float x,float y) {
    using namespace extension;
    if (!ready.load() || !std::isfinite(x) || !std::isfinite(y)) return 0;
    std::lock_guard<std::mutex> lock(placeMoveMutex);
    placeMoveX = x;
    placeMoveY = y;
    placeMoveQueued = true;
    placeMoveResult = 0;
    return 1;
}
extern "C" __declspec(dllexport) int placeTeleportResult() {
    return extension::placeMoveResult.exchange(0);
}
extern "C" __declspec(dllexport) int playerVehicleState() {
    return extension::playerSeated.load();
}
extern "C" __declspec(dllexport) int vehicleTeleportResult() {
    return extension::vehicleMoveResult.exchange(0);
}
// A word of the emote wheel (emote_text::Id) in the trainer's language.
extern "C" __declspec(dllexport) void emoteText(int id,const char* utf8) { emotes::text(id,utf8); }
// The emote wheel's files: emote_pack::Order in, emote_pack::Status and bytes out.
extern "C" __declspec(dllexport) int emotePack(int order,uint64_t* done,uint64_t* total) { return emotes::pack(order,*done,*total); }
extern "C" __declspec(dllexport) int extraControl(int operation,int id,int option) {
    using namespace extension;
    if(operation==2)return nextResult(false);
    if(operation==tagged_results)return option==1 ? 1 : nextResult(true);
    if(operation==3)return vehicle_target::view(id);
    if(operation==4){ spamProtection.store(id!=0,std::memory_order_relaxed); return 1; }
    if(operation==in_world)return inWorld();
    if(operation==menu_open){ dance::menuSeen=GetTickCount64(); return 1; }
    if(operation==take_wheel){
        // Whole notches only; a smooth wheel's part of a notch waits for the rest. Turned while another
        // window is in front, it does not count.
        static int rest=0;
        const int turned=rawWheelTake();
        if(!gameFocused()){rest=0;return 0;}
        rest+=turned;
        const int notches=rest/WHEEL_DELTA;
        rest-=notches*WHEEL_DELTA;
        return notches;
    }
    if(operation==set_speed){
        if(option<1 || option>200 || (id!=0 && id!=1))return 0;
        (id==0 ? noclipSpeed : freecamSpeed).store(option,std::memory_order_relaxed);
        return 1;
    }
    if(id<0 || id>=Count)return 0;
    if(operation==1)return activeOptions[id];
    if(operation!=0 && operation!=submit_action)return 0;
    const bool toggle=operation==submit_action && option==toggle_at_execution && features[id].toggle;
    const bool cameraControl = activeOptions[Freecam] && (id==FreecamPause || (id==Freecam && (!option || toggle)));
    if ((!ready.load() && !cameraControl && !(id==Nitro && (!option || (toggle && activeOptions[id].load())))) ||
        (!toggle && (option<0 || option>=(std::max)(1,features[id].count))))return 0;
    const int result=enqueueAction(id*option_slots+option);
    return operation==0 ? result==1 : result;
}
