// Shared by the feature files below (all inside namespace extension, on the script fiber).
// Memory layouts and several methods come from Riptide / Kerosene (MIT, licenses/Kerosene.txt and
// licenses/Riptide.txt), found on game build 1.0.2.1; every address is checked before use.
constexpr uint64_t knockedOutNative = 0xF5B6A5D706FBD80Full; // TASK_KNOCKED_OUT (ped, float, BOOL permanently)

void note(const char* format, ...) {
    char line[200];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    logLine(line);
}
template<class T, class Test> void eraseIf(std::vector<T>& list, Test test) {
    list.erase(std::remove_if(list.begin(), list.end(), test), list.end());
}
struct Clock_ { // seconds since the last call, bounded
    ULONGLONG last = 0;
    float step(float most = .25f) {
        const ULONGLONG now = GetTickCount64();
        const float dt = last ? static_cast<float>(now - last) * .001f : 0.f;
        last = now;
        return std::clamp(dt, 0.f, most);
    }
};
template<class T> bool peek(uintptr_t at, T& out) { return at >= 0x10000 && readBytes(at, &out, sizeof(out)); }
template<class T> bool poke(uintptr_t at, const T& value) { return at >= 0x10000 && writeBytes(at, &value, sizeof(value)); }
uintptr_t image() { return reinterpret_cast<uintptr_t>(gameBase()); }
// The game's code at this offset is what the feature was written for.
bool codeIs(uintptr_t offset, std::initializer_list<uint8_t> bytes) {
    uint8_t got[24]{};
    if (!image() || bytes.size() > sizeof(got) || !readBytes(image() + offset, got, bytes.size())) return false;
    return std::equal(bytes.begin(), bytes.end(), got);
}
bool haveNatives(std::initializer_list<uint64_t> ids) {
    for (const uint64_t id : ids) if (!nativeExists(id)) return false;
    return true;
}
bool alive(Entity e) { return e.valid() && ENTITY::DOES_ENTITY_EXIST(e); }
Vector3 vec(float x, float y, float z) { Vector3 v{}; v.x = x; v.y = y; v.z = z; return v; }
Vector3 whereIs(Entity e) { return ENTITY::GET_ENTITY_COORDS(e, FALSE); }
float distance(Vector3 a, Vector3 b) {
    const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return std::sqrt(x * x + y * y + z * z);
}
Entity drivenBy(Ped p) { return PED::GET_VEHICLE_PED_IS_USING(p, FALSE); }
bool onFoot(Ped p) { return !PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE); }
bool busyScreen() {
    return STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS() || CAM::IS_SCREEN_FADED_OUT();
}

// GET_PED_NEARBY_PEDS / _VEHICLES write a pointer to the game's own array: a 64-bit count at +0x10 and 16-byte
// entity references from +0x28 (Riptide game.cpp).
void nearbyList(Ped who, bool cars, std::vector<Entity>& out) {
    alignas(16) uint64_t cell[8]{};
    if (cars) PED::GET_PED_NEARBY_VEHICLES(who, reinterpret_cast<Any>(cell));
    else PED::GET_PED_NEARBY_PEDS(who, reinterpret_cast<Any>(cell), -1);
    uint64_t count = 0;
    if (!peek(static_cast<uintptr_t>(cell[0]) + 0x10, count) || !count || count > 512) return;
    std::vector<Entity> found(static_cast<size_t>(count));
    if (!readBytes(static_cast<uintptr_t>(cell[0]) + 0x28, found.data(), found.size() * sizeof(Entity))) return;
    for (const Entity& e : found)
        if (e.valid() && std::find(out.begin(), out.end(), e) == out.end()) out.push_back(e);
}
struct Around { std::vector<Entity> peds, cars; };
// People and cars within `radius` of the player. One list holds about 16, so `hops` more peds' lists are read.
Around lookAround(Ped p, float radius, int hops = 0) {
    Around all;
    const Vector3 centre = whereIs(p);
    if (!finitePosition(centre)) return all;
    const auto keep = [&](std::vector<Entity>& list, bool cars) {
        eraseIf(list, [&](const Entity& e) {
            return e == p || !ENTITY::DOES_ENTITY_EXIST(e) ||
                !(cars ? ENTITY::IS_ENTITY_A_VEHICLE(e) : ENTITY::IS_ENTITY_A_PED(e)) ||
                distance(whereIs(e), centre) > radius;
        });
    };
    nearbyList(p, false, all.peds);
    nearbyList(p, true, all.cars);
    keep(all.peds, false);
    keep(all.cars, true);
    for (size_t i = 0; i < all.peds.size() && hops-- > 0 && all.peds.size() < 300; ++i) {
        const Ped from = all.peds[i];
        nearbyList(from, false, all.peds);
        nearbyList(from, true, all.cars);
        keep(all.peds, false);
        keep(all.cars, true);
    }
    return all;
}

// The player's movement keys and left stick, as forward / side in -1..1.
struct MoveInput { float forward = 0.f, side = 0.f; bool boost = false, up = false, down = false; };
MoveInput moveInput() {
    MoveInput in;
    in.forward = (keyHeld('W') ? 1.f : 0.f) - (keyHeld('S') ? 1.f : 0.f);
    in.side = (keyHeld('D') ? 1.f : 0.f) - (keyHeld('A') ? 1.f : 0.f);
    in.boost = keyHeld(VK_SHIFT);
    in.up = keyHeld(VK_SPACE);
    in.down = keyHeld(VK_CONTROL);
    float sticks[4]{};
    if (gameFocused() && padSticksRaw(sticks)) {
        if (std::fabs(sticks[0]) > .2f) in.side = sticks[0];
        if (std::fabs(sticks[1]) > .2f) in.forward = sticks[1];
        const uint8_t triggers = padTriggersRaw(); // 1 left, 2 right
        in.up |= (triggers & 2) != 0;
        in.down |= (triggers & 1) != 0;
    }
    return in;
}
void finishLater(Id id, bool ok, int why = -7) { completeAction(id, ok ? int(id) + 1 : why); }
