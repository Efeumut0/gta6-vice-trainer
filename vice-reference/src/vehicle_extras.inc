// The vehicles the trainer called: older ones are removed when a new one arrives, and a see-through preview of the
// vehicle selected in the menu.
namespace vehicle_extras {
using extension::alive;

// ---- older called vehicles --------------------------------------------------------------------------------
struct Called { Entity vehicle{}; uint64_t model = 0; int owned = 0; uint32_t population = 0; };
std::vector<Called> called;
// The game keeps one item for each car in your garages (Riptide delivery.cpp): a car saved after it was called shows
// up as one more of its model.
int ownedCount(Ped p, uint64_t model) {
    constexpr uint64_t inventoryOf = 0x5C09919CEC2DCB5Dull, itemCount = 0x0368842118780FA2ull;
    if (!nativeExists(inventoryOf) || !nativeExists(itemCount)) return -1;
    const char* name = nullptr;
    for (const auto& entry : vehicle_spawn::kStaticCatalog)
        if (entry.model == model) { name = entry.internal_name; break; }
    if (!name) return -1;
    const std::string item = std::string("vehiclespec_") + name + "_base_spec_item";
    return vh::invoke<int>(itemCount, vh::invoke<int>(inventoryOf, p), Hash{extension::gameHash(item.c_str())}, BOOL{FALSE});
}
bool occupied(Entity v) {
    for (int seat = -1; seat <= 6; ++seat) if (VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, seat).valid()) return true;
    return false;
}
// Anything that hints the car is yours now keeps it: in doubt it stays.
bool mustStay(Ped p, const Called& c) {
    if (c.vehicle == extension::drivenBy(p) || occupied(c.vehicle)) return true;
    if (INTERIOR::GET_INTERIOR_FROM_ENTITY(c.vehicle)) return true; // parked in a garage
    if (static_cast<uint32_t>(ENTITY::GET_ENTITY_POPULATION_TYPE(c.vehicle)) != c.population) return true;
    const int owned = ownedCount(p, c.model);
    return owned < 0 ? c.owned >= 0 : owned > c.owned;
}
void vehicleArrived(Ped p, Entity v) {
    const uint64_t model = vh::invoke<uint64_t>(vehicle_spawn::kEntityModel, v);
    if (extension::activeOptions[extras::CleanSpawned]) {
        extension::eraseIf(called, [&](const Called& c) {
            if (!alive(c.vehicle)) return true;
            if (c.vehicle == v || mustStay(p, c)) return false;
            extension::deleteThing(c.vehicle);
            return true;
        });
    }
    if (called.size() >= 64) called.erase(called.begin());
    called.push_back({v, model, ownedCount(p, model), static_cast<uint32_t>(ENTITY::GET_ENTITY_POPULATION_TYPE(v))});
}

// ---- preview -------------------------------------------------------------------------------------------------
std::atomic<uint64_t> wantedModel{0};
std::atomic<ULONGLONG> wantedAt{0};
struct Preview {
    Entity vehicle{};
    uint64_t model = 0, loading = 0, failed = 0;
    ULONGLONG since = 0, placeDue = 0, quietUntil = 0;
    float distance = 7.f, turn = 0.f;
} preview;
void removePreview() {
    if (alive(preview.vehicle)) extension::deleteThing(preview.vehicle);
    preview.vehicle = {};
    preview.model = 0;
}
void stopLoading() {
    if (preview.loading) vh::invoke<void>(vehicle_spawn::kSetModelAsNoLongerNeeded, preview.loading);
    preview.loading = 0;
}
bool previewSpot(Ped p, Vector3& at, float& heading) {
    heading = ENTITY::GET_ENTITY_HEADING(p);
    const float away = preview.distance + (extension::onFoot(p) ? 0.f : 3.f);
    const Vector3 me = extension::whereIs(p);
    at = extension::vec(me.x - std::sin(heading) * away, me.y + std::cos(heading) * away, me.z);
    if (!extension::finitePosition(at)) return false;
    alignas(16) float ground = 0.f;
    alignas(16) Vector3 normal{};
    if (vh::invoke<BOOL>(vehicle_spawn::kGetGroundZ, extension::vec(at.x, at.y, at.z + 3.f), reinterpret_cast<Any>(&ground),
                         reinterpret_cast<Any>(&normal)) && std::isfinite(ground) && std::fabs(ground - me.z) < 8.f)
        at.z = ground + .65f;
    heading += 1.5707964f; // side on
    return true;
}
void tick(Ped p) {
    const ULONGLONG now = GetTickCount64();
    const uint64_t wanted = wantedModel;
    const bool show = extension::activeOptions[extras::VehiclePreview] && wanted && now - wantedAt < 700 && p.valid() &&
        !extension::busyScreen() && !vehicle_spawn::g_busy.load() && now >= preview.quietUntil;
    if (vehicle_spawn::g_busy.load()) preview.quietUntil = now + 1500; // the real one is on its way
    if (!show || (preview.vehicle.valid() && (preview.model != wanted || !alive(preview.vehicle)))) removePreview();
    if (!show) { stopLoading(); preview.failed = 0; return; }
    if (!preview.vehicle.valid()) {
        if (wanted == preview.failed) return;
        if (preview.loading != wanted) {
            stopLoading();
            preview.loading = wanted;
            preview.since = now;
            vh::invoke<void>(vehicle_spawn::kRequestModel, wanted, BOOL{TRUE});
            return;
        }
        if (now - preview.since < 250) return; // scrolling past does not make every car
        if (!vh::invoke<BOOL>(vehicle_spawn::kHasModelLoaded, wanted)) {
            if (now - preview.since > 6000) { preview.failed = wanted; stopLoading(); }
            return;
        }
        alignas(16) Vector3 low{}, high{};
        vh::invoke<void>(0x2FAB58182347222Aull, wanted, reinterpret_cast<Any>(&low), reinterpret_cast<Any>(&high));
        const float length = high.y - low.y;
        preview.distance = std::isfinite(length) && length > 1.f && length < 60.f ? (std::max)(6.f, length * .5f + 3.5f) : 7.f;
        Vector3 at{};
        float heading = 0.f;
        Entity made{};
        const bool ok = previewSpot(p, at, heading) && spawnVehicle(wanted, at, heading, &made) && alive(made);
        stopLoading();
        if (!ok) { preview.failed = wanted; return; }
        ENTITY::SET_ENTITY_COLLISION(made, FALSE, FALSE, FALSE);
        ENTITY::FREEZE_ENTITY_POSITION(made, TRUE);
        ENTITY::SET_ENTITY_AS_MISSION_ENTITY(made, TRUE, TRUE);
        ENTITY::SET_ENTITY_INVINCIBLE(made, TRUE);
        ENTITY::SET_ENTITY_ALPHA(made, 175, FALSE);
        VEHICLE::SET_VEHICLE_DOORS_LOCKED(made, 2);
        preview.vehicle = made;
        preview.model = wanted;
        preview.placeDue = 0;
        return;
    }
    if (now < preview.placeDue) return;
    preview.placeDue = now + 60;
    Vector3 at{};
    float heading = 0.f;
    if (!previewSpot(p, at, heading)) return;
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(preview.vehicle, at, FALSE, FALSE, FALSE, -1.f);
    ENTITY::SET_ENTITY_HEADING(preview.vehicle, heading);
}
void release() {
    wantedModel = 0;
    removePreview();
    stopLoading();
}
}
// The menu calls this every frame while a vehicle row is selected; the preview goes when the calls stop.
extern "C" __declspec(dllexport) int vehiclePreview(int category, int index) {
    uint64_t model = 0;
    char unused[4]{};
    if (index < 0 || !vehicle_spawn::info_for(category, index, &model, unused, sizeof(unused), unused, sizeof(unused)) || !model) {
        vehicle_extras::wantedModel = 0;
        return 0;
    }
    vehicle_extras::wantedModel = model;
    vehicle_extras::wantedAt = GetTickCount64();
    return 1;
}
