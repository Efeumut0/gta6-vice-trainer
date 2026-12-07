#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <mutex>

using BOOL = int;
using Any = uintptr_t;
constexpr BOOL FALSE = 0;
struct Entity {
    int id = 0;
    bool valid() const { return id!=0; }
    bool operator==(const Entity&) const = default;
};
using Ped = Entity;
struct Vector3 { float x, y, z, padding; };

int state = 1, hit_vehicle = 2, valid_vehicle = 2, vehicle_handle = 42;
float vehicle_distance = 12;
Vector3 last_endpoint{};
bool nativeExists(uint64_t) { return true; }
uint64_t nativeFailureCount() { return 0; }
void logLine(const char*) {}

namespace CAM {
Vector3 GET_FINAL_RENDERED_CAM_COORD() { return {}; }
Vector3 GET_FINAL_RENDERED_CAM_ROT(int) { return {}; }
}
namespace ENTITY {
Vector3 GET_ENTITY_COORDS(Entity e, BOOL) { return {0, e.id==1 ? 0 : vehicle_distance, 0, 0}; }
int GET_ENTITY_MODEL(Entity e) { return e.id * 100; }
}
namespace VEHICLE {
bool IS_VEHICLE_ALARM_ACTIVATED(Entity) { return true; }
}
namespace SHAPETEST {
int START_SHAPE_TEST_LOS_PROBE(Vector3, Vector3 end, int, Ped excluded, int) {
    last_endpoint=end;
    return end.y>29 && excluded.id==1 ? 7 : 0;
}
int GET_SHAPE_TEST_RESULT(int, Any hit, Any, Any, Any entity, BOOL) {
    *reinterpret_cast<BOOL*>(hit) = hit_vehicle != 0;
    *reinterpret_cast<Entity*>(entity) = {hit_vehicle};
    return state;
}
}
namespace vehicle_access {
constexpr int unavailable=-6, fixed_tracker=-11, no_tracker=-10;
struct LockState { int doors=1, engine=1; };
bool identity(Entity e, uint32_t& handle) {
    if (e.id!=valid_vehicle) return false;
    handle=vehicle_handle;
    return true;
}
bool read_lock(Entity, LockState& lock) { lock={1,0x2000}; return true; }
bool unlocked(const LockState& lock) { return lock.doors==1 && lock.engine==1; }
int read_tracker(Entity, uint32_t&, uint32_t&) { return fixed_tracker; }
}
#include "../vice-reference/src/vehicle_target.inc"

void check(bool okay, const char* name) {
    if (!okay) { std::cerr << name << '\n'; std::exit(1); }
}

int main() {
    using namespace vehicle_target;
    const Ped player{1};
    const int probe=start(player);
    check(probe==7, "camera direction and excluded player");
    check(last_endpoint.y==30 && last_endpoint.z==0, "center has no offset");
    check(start_sample(player,1)==7 && last_endpoint.z<0, "lower edge search");
    bool waiting=false;
    check(poll(probe,player,waiting,true)==no_hit && waiting, "pending probe");
    state=2;
    check(poll(probe,player,waiting,true)==1 && !waiting, "vehicle hit");
    publish(player);
    check(view(0)==1 && view(1)==200, "visible target");
    check(view(2)==0 && view(5)==1, "separate door and ignition status");
    check(view(3)==1 && view(4)==1, "alarm activity and tracker");
    check(!within_reach(selected,Ped{3}), "character changed");
    vehicle_distance=46;
    check(!within_reach(selected,player), "out of range");
    vehicle_distance=12;
    vehicle_handle=43;
    check(!within_reach(selected,player), "identity changed");
    check(start(player)==7, "start replacement probe");
    hit_vehicle=4;
    check(poll(probe,player,waiting,true)==no_hit, "foreground object rejected");
    check(view(0)==2 && !within_reach(selected,player), "no fallback after rejected target");
    state=1;
    check(start(player)==7, "start probe before timeout");
    poll(probe,player,waiting,false);
    retire(probe,1500);
    check(waiting && start(player)==0, "do not overlap a timed-out pending probe");
    drain(2999);
    check(start(player)==0, "allow a retired result time to arrive");
    drain(3000);
    check(start(player)==7, "expired driver request cannot block selection permanently");
    retire(probe,3001);
    state=2;
    drain(3002);
    check(start(player)==7, "replacement allowed after draining probe");
    clear(player);
    check(view(0)==0, "clears explicit selection");
    std::cout << "Vehicle target checks passed\n";
}
