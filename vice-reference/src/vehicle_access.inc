// Scarlett 1.0.2.1 vehicle layouts and native call evidence:
// oakboat/gta6master (MIT), src/vehicle_spawn.cpp and src/trainer_features.cpp.
namespace vehicle_access {
constexpr int unavailable = -6;
constexpr int no_tracker = -10;
constexpr int fixed_tracker = -11;
constexpr int tracker_unknown = -12;

bool copy(uintptr_t address, void* output, size_t size) {
    SIZE_T copied = 0;
    return address && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address),
        output, size, &copied) && copied == size;
}
template<class T> bool read(uintptr_t address, T& value) {
    return copy(address, &value, sizeof(value));
}

constexpr uintptr_t guid_offset = 0x2A6520, resolve_offset = 0x7BA630;
constexpr uintptr_t lock_offset = 0xF7490, engine_offset = 0x50572A0, mods_offset = 0x4E681D0;
bool signature(uintptr_t offset, const std::array<uint8_t,12>& expected) {
    std::array<uint8_t,12> actual{};
    return gameBase() && read(reinterpret_cast<uintptr_t>(gameBase())+offset, actual) && actual == expected;
}
uintptr_t base() { return reinterpret_cast<uintptr_t>(gameBase()); }

Entity guid(uintptr_t address) {
    alignas(16) Entity reference{};
    __try {
        reinterpret_cast<void(*)(uintptr_t, Entity*, int)>(base()+guid_offset)(address,&reference,2);
    } __except(EXCEPTION_EXECUTE_HANDLER) { reference={}; }
    return reference;
}
bool resolver_available() {
    return signature(resolve_offset,{0x56,0x48,0x83,0xEC,0x20,0xE8,0x96,0xCC,0xC7,0xFF,0x48,0x85});
}
uintptr_t resolve_checked(Entity vehicle) {
    if (!vehicle.a || vehicle.a==UINT64_MAX) return 0;
    alignas(16) const Entity reference=vehicle;
    __try {
        return reinterpret_cast<uintptr_t(*)(const Entity*)>(base()+resolve_offset)(&reference);
    } __except(EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
uintptr_t component(uint32_t handle, uintptr_t offset) {
    if ((handle & 0x3E0000) != 0x40000) return 0;
    __try {
        return reinterpret_cast<uintptr_t(*)(uint32_t)>(base()+offset)(handle);
    } __except(EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
bool identity(Entity vehicle, uint32_t& handle) {
    const auto address=resolver_available() ? resolve_checked(vehicle) : 0;
    return address && read(address+0x9C,handle) && (handle&0x3E0000)==0x40000;
}

struct Pool {
    uintptr_t storage;
    uint32_t stride,capacity,used,reserved;
    uintptr_t pages;
    uint64_t free_head;
    uintptr_t slots;
    uint32_t required_flags,padding;
};
static_assert(sizeof(Pool)==0x38 && offsetof(Pool,slots)==0x28 && offsetof(Pool,required_flags)==0x30);

// The game marks a slot live only when all bits required by its pool are set.
constexpr bool slot_is_live(uint32_t state, uint32_t required) {
    return (state & required) == required;
}
static_assert(slot_is_live(0xD001FFFF,0x1FFFF));
static_assert(!slot_is_live(0xD001FFFE,0x1FFFF));
bool nearest(Vector3 center, Entity own, Entity& target) {
    if (!signature(guid_offset,{0x41,0x56,0x56,0x57,0x53,0x48,0x83,0xEC,0x38,0xC5,0xF8,0x57}) || !resolver_available())
        return false;
    uintptr_t address=0;
    Pool pool{};
    if (!read(base()+0x0ABBE8C8,address) || !read(address,pool) ||
        pool.stride!=0x100 || !pool.storage || !pool.slots || !pool.capacity ||
        pool.capacity>16384 || pool.required_flags!=0x1FFFF ||
        pool.storage>UINTPTR_MAX-pool.capacity*pool.stride ||
        pool.slots>UINTPTR_MAX-pool.capacity*sizeof(uint32_t)) return false;
    std::vector<uint32_t> slots(pool.capacity);
    if (!copy(pool.slots,slots.data(),slots.size()*sizeof(uint32_t))) return false;
    float closest=50.f*50.f;
    uint32_t selected_index=0;
    const auto failures_at_start=nativeFailureCount();
    for (uint32_t i=0; i<pool.capacity; ++i) {
        if (!slot_is_live(slots[i],pool.required_flags)) continue;
        const auto entry=pool.storage+i*pool.stride;
        uint8_t type=0;
        uint32_t state=0;
        if (!read(entry+0x30,type) || type!=2 ||
            !read(pool.slots+i*sizeof(state),state) || state!=slots[i]) continue;
        const Entity vehicle=guid(entry);
        // A reference can be nonzero even when the slot changed or the game rejected it.
        if (vehicle==own || resolve_checked(vehicle)!=entry ||
            !read(pool.slots+i*sizeof(state),state) || state!=slots[i]) continue;
        const auto pos=ENTITY::GET_ENTITY_COORDS(vehicle,FALSE);
        if (nativeFailureCount()!=failures_at_start) return false;
        const float dx=pos.x-center.x, dy=pos.y-center.y, dz=pos.z-center.z;
        const float distance=dx*dx+dy*dy+dz*dz;
        if (!std::isfinite(distance) || distance>closest) continue;
        const bool seat_free=VEHICLE::IS_VEHICLE_SEAT_FREE(vehicle,-1);
        if (nativeFailureCount()!=failures_at_start) return false;
        if (!seat_free) continue;
        closest=distance;
        selected_index=i;
        target=vehicle;
    }
    uintptr_t latest=0;
    Pool current{};
    if (!read(base()+0x0ABBE8C8,latest) || latest!=address || !read(latest,current) ||
        current.slots!=pool.slots || current.storage!=pool.storage || current.capacity!=pool.capacity ||
        current.required_flags!=pool.required_flags)
        return false;
    uint32_t state=0;
    return !target.valid() || (read(current.slots+selected_index*sizeof(state),state) &&
        state==slots[selected_index] && resolve_checked(target)==current.storage+selected_index*current.stride);
}

struct LockState { uint32_t doors=0,engine=0; };
bool read_lock(Entity vehicle, LockState& state) {
    uint32_t handle=0;
    if (!identity(vehicle,handle) ||
        !signature(lock_offset,{0xB8,0x11,0x05,0x00,0x00,0x48,0x8D,0x15,0x14,0x7F,0xAC,0x0A}) ||
        !signature(engine_offset,{0x89,0xC8,0x25,0x00,0x00,0x3E,0x00,0x3D,0x00,0x00,0x04,0x00})) return false;
    const auto lock=component(handle,lock_offset), engine=component(handle,engine_offset);
    return lock && engine && read(lock+0xF4C,state.doors) && read(engine+0x10,state.engine);
}
bool unlocked(const LockState& state) {
    return state.doors==1 && !(state.engine&0x3000);
}
bool unlock(Entity vehicle) {
    LockState state{};
    if (!read_lock(vehicle,state) || !nativeExists(0xF8A2AA2669087595ull) ||
        ((state.engine&0x2000) && !nativeExists(0xE0EF4FFB6A7C23C7ull)) ||
        ((state.engine&0x1000) && !nativeExists(0xEF7185CF3B34C7C6ull))) return false;
    const auto before=nativeFailureCount();
    if (state.doors!=1) VEHICLE::SET_VEHICLE_DOORS_LOCKED(vehicle,1);
    if (nativeFailureCount()!=before) return false;
    if (state.engine&0x2000) VEHICLE::_0xE0EF4FFB6A7C23C7(vehicle,FALSE);
    if (nativeFailureCount()!=before) return false;
    if (state.engine&0x1000) VEHICLE::_0xEF7185CF3B34C7C6(vehicle,FALSE);
    return nativeFailureCount()==before;
}

int read_tracker(Entity vehicle, uint32_t& part, uint32_t& handle) {
    if (!identity(vehicle,handle) ||
        !signature(mods_offset,{0xB8,0x11,0x05,0x00,0x00,0x48,0x8D,0x15,0xD4,0x71,0xD5,0x05}))
        return unavailable;
    const auto mods=component(handle,mods_offset);
    uintptr_t entries=0;
    uint32_t count=0;
    if (!mods || !read(mods+0x304,count) || count>256 || !read(mods+0x308,entries) ||
        (count && !entries) || entries>UINTPTR_MAX-count*sizeof(uintptr_t)) return unavailable;
    constexpr std::array<uint32_t,4> known{0x8BC8BE8D,0xBCD8A25F,0x3A402C7E,0x6CFDDD3E};
    bool unknown=false;
    for (uint32_t i=0; i<count; ++i) {
        uintptr_t entry=0,definition=0;
        if (!read(entries+i*sizeof(entry),entry) || !entry || !read(entry+0x10,definition)) return unavailable;
        if (!definition) continue;
        uint32_t category=0;
        if (!read(definition+0x0C,category)) return unavailable;
        if (category!=0x8C570222) continue;
        uint32_t id=0;
        uint8_t removable=0;
        if (!read(entry+0x20,id) || !read(entry+0x19,removable)) return unavailable;
        if (std::find(known.begin(),known.end(),id)==known.end()) { unknown=true; continue; }
        part=id;
        return removable==1 ? 1 : fixed_tracker;
    }
    return unknown ? tracker_unknown : no_tracker;
}

// Every fitted item as (slot, item), from the same component list read_tracker walks. Paint and liveries
// are items too (Kerosene research/paint: slots PAINT1 FDB508CB, PAINT2 96853611, PAINT3 5A3D8325, 32A87BF6).
bool read_mod_slots(Entity vehicle, std::vector<std::pair<uint32_t,uint32_t>>& out) {
    out.clear();
    uint32_t handle=0;
    if (!identity(vehicle,handle) ||
        !signature(mods_offset,{0xB8,0x11,0x05,0x00,0x00,0x48,0x8D,0x15,0xD4,0x71,0xD5,0x05}))
        return false;
    const auto mods=component(handle,mods_offset);
    uintptr_t entries=0;
    uint32_t count=0;
    if (!mods || !read(mods+0x304,count) || count>256 || !read(mods+0x308,entries) ||
        (count && !entries) || entries>UINTPTR_MAX-count*sizeof(uintptr_t)) return false;
    for (uint32_t i=0; i<count; ++i) {
        uintptr_t entry=0,definition=0;
        if (!read(entries+i*sizeof(entry),entry) || !entry || !read(entry+0x10,definition)) return false;
        uint32_t slot=0,id=0;
        if (definition && !read(definition+0x0C,slot)) return false;
        if (!read(entry+0x20,id)) return false;
        out.emplace_back(slot,id);
    }
    return true;
}

bool set_run_multiplier(Entity ped, float rate) {
    uint32_t handle=0;
    constexpr uintptr_t comp51_offset=0x04DA6540;
    constexpr std::array<uint8_t,12> comp51_sig{0x89,0xC8,0x25,0x00,0x00,0x3E,0x00,0x3D,0x00,0x00,0x06,0x00};
    if (!identity(ped,handle) || !signature(comp51_offset,comp51_sig)) return false;
    const auto comp=component(handle,comp51_offset);
    if (!comp) return false;
    const float clamped=std::clamp(rate,0.f,2.f);
    SIZE_T written=0;
    return WriteProcessMemory(GetCurrentProcess(),reinterpret_cast<void*>(comp+0x1C0),&clamped,sizeof(clamped),&written) && written==sizeof(clamped);
}
}
