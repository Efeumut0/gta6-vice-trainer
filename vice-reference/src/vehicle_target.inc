// Camera probe ABI checked against Scarlett 1.0.2.1 NativeDB and GHST's look probe.
namespace vehicle_target {
constexpr int no_hit=-15, stale=-16;
constexpr float range=30.f, reach=45.f;
// Degrees from the screen center, tried in order.
constexpr float samples[][2]={{0,0},{-4,0},{0,-3},{0,3},{4,0}};
constexpr int sample_count=static_cast<int>(std::size(samples));
Vector3 eye{}, rotation{};
struct Target {
    Ped owner{};
    Entity vehicle{};
    uint32_t handle=0;
};
Target selected;
Target auto_repair;
bool explicit_selection=false;
int retired_probe=0;
uint64_t retired_at=0;
std::atomic<bool> view_requested=false;
std::array<int,6> published{};
std::mutex view_mutex;

bool same(const Target& target, Ped ped) {
    uint32_t handle=0;
    return target.owner==ped && vehicle_access::identity(target.vehicle,handle) && handle==target.handle;
}

bool within_reach(const Target& target, Ped ped) {
    if (!same(target,ped)) return false;
    const auto before=nativeFailureCount();
    const auto from=ENTITY::GET_ENTITY_COORDS(ped,FALSE);
    const auto to=ENTITY::GET_ENTITY_COORDS(target.vehicle,FALSE);
    const auto dx=to.x-from.x,dy=to.y-from.y,dz=to.z-from.z;
    const float distance=dx*dx+dy*dy+dz*dz;
    return before==nativeFailureCount() && std::isfinite(distance) && distance<=reach*reach;
}

void publish(Ped ped) {
    // Mode, model, door lock, active alarm, tracker, ignition lock.
    std::array<int,6> view{explicit_selection ? 2 : 0,0,-1,-1,-1,-1};
    if (explicit_selection && within_reach(selected,ped)) {
        view[0]=1;
        view[1]=static_cast<int>(ENTITY::GET_ENTITY_MODEL(selected.vehicle));
        vehicle_access::LockState lock{};
        if (vehicle_access::read_lock(selected.vehicle,lock)) {
            view[2]=lock.doors!=1;
            view[5]=(lock.engine&0x3000)!=0;
        }
        if (nativeExists(0xBADBA0A62170658Bull)) {
            const auto before=nativeFailureCount();
            const bool active=VEHICLE::IS_VEHICLE_ALARM_ACTIVATED(selected.vehicle);
            if (before==nativeFailureCount()) view[3]=active;
        }
        uint32_t part=0,handle=0;
        const int tracker=vehicle_access::read_tracker(selected.vehicle,part,handle);
        if (tracker==1 || tracker==vehicle_access::fixed_tracker) view[4]=1;
        else if (tracker==vehicle_access::no_tracker) view[4]=0;
    }
    std::lock_guard<std::mutex> lock(view_mutex);
    published=view;
}

int view(int field) {
    view_requested.store(true,std::memory_order_relaxed);
    std::lock_guard<std::mutex> lock(view_mutex);
    return field>=0 && static_cast<size_t>(field)<published.size() ? published[field] : 0;
}

void clear(Ped ped) {
    selected={};
    explicit_selection=false;
    publish(ped);
}

int start_sample(Ped ped,int sample) {
    constexpr float radians=0.017453292519943295f;
    const float pitch=(rotation.x+samples[sample][0])*radians;
    const float yaw=(rotation.z+samples[sample][1])*radians;
    const float horizontal=range*std::cos(pitch);
    const Vector3 end{eye.x-horizontal*std::sin(yaw),eye.y+horizontal*std::cos(yaw),
        eye.z+range*std::sin(pitch),0};
    // Include world geometry so foreground walls and objects obstruct the selection.
    const int probe=SHAPETEST::START_SHAPE_TEST_LOS_PROBE(eye,end,-1,ped,0);
    return probe>0 ? probe : 0;
}

int start(Ped ped) {
    selected={};
    explicit_selection=true;
    publish(ped);
    if (retired_probe || !nativeExists(0x13D4BE90ACAD1FDAull) || !nativeExists(0x7A22D9359FD97A42ull) ||
        !nativeExists(0xC22B06F181160A27ull) || !nativeExists(0xAEF704E212175383ull)) return 0;
    const auto before=nativeFailureCount();
    eye=CAM::GET_FINAL_RENDERED_CAM_COORD();
    rotation=CAM::GET_FINAL_RENDERED_CAM_ROT(2);
    if (nativeFailureCount()!=before || !std::isfinite(eye.x) || !std::isfinite(eye.y) ||
        !std::isfinite(eye.z) || !std::isfinite(rotation.x) || !std::isfinite(rotation.z)) return 0;
    return start_sample(ped,0);
}

int poll(int probe, Ped ped, bool& waiting, bool accept_hit) {
    // These native outputs use one 32-bit BOOL and three 16-byte storage slots.
    BOOL hit=FALSE;
    alignas(16) Vector3 position{},normal{};
    alignas(16) Entity vehicle{};
    const auto before=nativeFailureCount();
    const auto state=SHAPETEST::GET_SHAPE_TEST_RESULT(probe,reinterpret_cast<Any>(&hit),
        reinterpret_cast<Any>(&position),reinterpret_cast<Any>(&normal),reinterpret_cast<Any>(&vehicle),FALSE);
    waiting=state==1 && nativeFailureCount()==before;
    if (nativeFailureCount()!=before) return vehicle_access::unavailable;
    uint32_t id=0;
    if (!accept_hit || waiting) return no_hit;
    const bool found=state==2 && hit && vehicle_access::identity(vehicle,id);
    char message[128];
    std::snprintf(message,sizeof(message),"Vehicle target probe: state=%u hit=%d entity=%d vehicle=%d",
        static_cast<unsigned>(state),hit!=0,vehicle.valid(),found);
    logLine(message);
    if (!found) return no_hit;
    Target candidate{ped,vehicle,id};
    if (!within_reach(candidate,ped)) return stale;
    selected=candidate;
    return 1;
}

void retire(int probe,uint64_t now) {
    retired_probe=probe;
    retired_at=now;
}

void drain(uint64_t now) {
    if (!retired_probe) return;
    bool waiting=false;
    poll(retired_probe,{},waiting,false);
    if (!waiting || now-retired_at>=1500) retired_probe=0;
}
}
