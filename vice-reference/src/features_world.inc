// World: every weather type held in place, rain, snow, wind, lightning, clearing the area, traffic and people,
// bodyguards. Methods from Riptide's weather.cpp and world.cpp (MIT).

// ---- weather ------------------------------------------------------------------------------------------
namespace sky {
constexpr const char* rainNames[] = {"", "w_mod_precip_0", "w_mod_precip_100_drizzle", "w_mod_precip_40_rain",
    "w_mod_precip_100_rain", "w_mod_precip_100_heavyrain"};
constexpr const char* hailName = "w_mod_misc_hail";
struct SnowKind { const char* weather; float level, wind; };
constexpr SnowKind snows[] = {{nullptr, -.01f, -1.f}, {"am_drizzle", .5f, -1.f}, {"am_rain", .8f, -1.f},
    {"am_heavyrain", 1.f, -1.f}, {"am_heavyrain", 1.f, 12.f}};
constexpr float winds[] = {-1.f, 0.f, 3.f, 6.f, 9.f, 12.f};
constexpr uint64_t modifierNative = 0x0B7E27F3006D85F6ull; // timecycle modifier (hash, seconds)
Hash held = 0, original = 0, modifier = 0;
int modifierIndex = -1;
float wind = -1.f, level = -.01f;
ULONGLONG due = 0, modifierDue = 0, tellDue = 0;
int asked[4]{}; // weather, rain, snow, wind

void force(Hash type) {
    MISC::_SET_WEATHER_TYPE_FROZEN(FALSE);
    vh::invoke<void>(0x01F6A4A5A6E8B0E5ull, type, 1, 1, 0, 0.0f, 2, 0);
    MISC::_SET_WEATHER_TYPE_FROZEN(TRUE);
}
void letGo() {
    if (!held) return;
    MISC::_SET_WEATHER_TYPE_FROZEN(FALSE);
    MISC::CLEAR_OVERRIDE_WEATHER();
    MISC::CLEAR_WEATHER_TYPE_PERSIST();
    if (original) vh::invoke<void>(0x01F6A4A5A6E8B0E5ull, original, 1, 0, 0, 0.0f, 0, 0);
    held = original = 0;
}
bool snowCode() {
    static const bool ok = codeIs(0x01F6D020, {0x48, 0x83, 0xEC, 0x28, 0xC5, 0xFA, 0x10, 0x05, 0xDC, 0x93, 0xBD, 0x08});
    return ok;
}
void setLevel(float value) {
    if (value == level || !snowCode()) return;
    if (poke(image() + 0x0AB46408, value)) level = value;
}
void setModifier(Hash wanted) {
    const int now = modifier ? GRAPHICS::GET_TIMECYCLE_MODIFIER_INDEX() : -1;
    if (modifier && modifier != wanted) {
        // Only ours: a mission's own look is left alone.
        if (now == modifierIndex) GRAPHICS::CLEAR_TIMECYCLE_MODIFIER();
        modifier = 0;
        modifierIndex = -1;
    }
    if (!wanted || (modifier == wanted && now == modifierIndex)) return;
    vh::invoke<void>(modifierNative, wanted, 1.0f);
    GRAPHICS::SET_TIMECYCLE_MODIFIER_STRENGTH(1.f);
    modifier = wanted;
    modifierIndex = GRAPHICS::GET_TIMECYCLE_MODIFIER_INDEX();
}
void tick() {
    const int weather = activeOptions[Weather], rain = activeOptions[Rain], snow = activeOptions[Snow];
    const Hash type = snow ? gameHash(snows[snow].weather) : weather ? gameHash(weatherTypes[weather]) : 0;
    const ULONGLONG now = GetTickCount64();
    if (!type) letGo();
    else if (type != held || now >= due) {
        due = now + 500;
        const Hash actual = MISC::GET_NEXT_WEATHER_TYPE_HASH_NAME();
        if (!held) original = actual;
        if (type != held || actual != type) force(type);
        held = type;
    }
    // Two seconds after a change: what the game itself says it has now.
    if (const int wanted[] = {weather, rain, snow, activeOptions[Wind]}; !std::equal(std::begin(wanted), std::end(wanted), asked)) {
        std::copy(std::begin(wanted), std::end(wanted), asked);
        tellDue = now + 2000;
    } else if (tellDue && now >= tellDue) {
        tellDue = 0;
        float snowNow = 0.f;
        if (snowCode()) peek(image() + 0x0AB46408, snowNow);
        note("Weather: asked %08X, the game has %08X then %08X; rain %d, snow %d (level %.2f), wind %.1f, modifier %d of %d",
             type, MISC::GET_PREV_WEATHER_TYPE_HASH_NAME(), MISC::GET_NEXT_WEATHER_TYPE_HASH_NAME(), rain, snow, snowNow,
             MISC::GET_WIND_SPEED(), GRAPHICS::GET_TIMECYCLE_MODIFIER_INDEX(), modifierIndex);
    }
    const float blow = snow && snows[snow].wind >= 0.f && !activeOptions[Wind] ? snows[snow].wind : winds[activeOptions[Wind]];
    if (blow != wind) { MISC::SET_WIND_SPEED(blow); wind = blow; }
    setLevel(snows[snow].level);
    if (!snow && !rain) setModifier(0);
    else if (now >= modifierDue) {
        modifierDue = now + 500;
        setModifier(gameHash(snow ? hailName : rainNames[rain]));
    }
}
void release() {
    letGo();
    if (wind >= 0.f) MISC::SET_WIND_SPEED(-1.f);
    wind = -1.f;
    setLevel(-.01f);
    setModifier(0);
}
}

// ---- clearing people and cars ---------------------------------------------------------------------------
constexpr Hash missionPopulation = 7, deliveryPopulation = 8;
std::vector<Entity> ownThings; // bodyguards and vehicles the trainer made: no sweep takes them
bool isOwnThing(Entity e) { return std::find(ownThings.begin(), ownThings.end(), e) != ownThings.end(); }
void deleteThing(Entity e) {
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE);
    alignas(16) Entity copy = e;
    ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&copy));
}
bool keepThing(Ped p, Entity e) {
    const Hash type = ENTITY::GET_ENTITY_POPULATION_TYPE(e);
    return ownCompany(p, e) || isOwnThing(e) || type == missionPopulation || type == deliveryPopulation ||
        e == PLAYER::GET_PLAYERS_LAST_VEHICLE();
}
int sweep(Ped p, float radius, int hops, bool people, bool cars) {
    const Around nearby = lookAround(p, radius, hops);
    int gone = 0;
    std::vector<Entity> riders;
    for (const Entity& c : nearby.cars) {
        bool keep = keepThing(p, c);
        std::vector<Entity> inside;
        for (int seat = -1; seat <= 6; ++seat) {
            const Entity q = VEHICLE::GET_PED_IN_VEHICLE_SEAT(c, seat);
            if (!q.valid()) continue;
            inside.push_back(q);
            keep |= q == p || PED::IS_PED_A_PLAYER(q) || keepThing(p, q);
        }
        riders.insert(riders.end(), inside.begin(), inside.end());
        if (!cars || keep) continue;
        for (const Entity& q : inside) { deleteThing(q); ++gone; }
        deleteThing(c);
        ++gone;
    }
    if (people)
        for (const Entity& q : nearby.peds) {
            if (std::find(riders.begin(), riders.end(), q) != riders.end() || PED::IS_PED_A_PLAYER(q) || keepThing(p, q) ||
                !onFoot(q)) continue;
            deleteThing(q);
            ++gone;
        }
    return gone;
}

// ---- traffic and people -----------------------------------------------------------------------------------
bool noTraffic = false;
ULONGLONG sweepDue = 0;
void setTraffic(bool none) {
    if (none == noTraffic) return;
    noTraffic = none;
    VEHICLE::SET_RANDOM_TRAINS(BOOL{!none});
    VEHICLE::SET_RANDOM_BOATS(BOOL{!none});
    if (!none) vh::invoke<void>(0xFA3FF61B2CBDA50Cull, 1.0f);
}
void tickPopulation(Ped p) {
    const int traffic = activeOptions[Traffic], people = activeOptions[Peds];
    setTraffic(traffic == 1);
    if (traffic == 1) vh::invoke<void>(0xFA3FF61B2CBDA50Cull, 0.0f); // how far out the game makes cars
    if (people) vh::invoke<void>(0x1DF591DA54F2AAC0ull, densities[people]);
    // What was there before stays until something removes it.
    if ((traffic == 1 || people == 1) && GetTickCount64() >= sweepDue && !busyScreen()) {
        sweepDue = GetTickCount64() + 1000;
        sweep(p, 100.f, 2, people == 1, traffic == 1);
    }
}

// ---- bodyguards --------------------------------------------------------------------------------------------
namespace guards {
constexpr uint64_t model = 0x338C29CB996D7D58ull; // s_m_x_aa_privatesecurityhighend_00
constexpr size_t most = 4;
struct Mate { Ped ped{}; Entity target{}; ULONGLONG due = 0; bool following = false; };
std::vector<Mate> team;
std::atomic<int> request{0}; // 1 call, 2 dismiss
ULONGLONG loadingSince = 0;
void dismiss() {
    for (const Mate& m : team) {
        eraseIf(ownThings, [&](const Entity& o) { return o == m.ped; });
        if (alive(m.ped)) deleteThing(m.ped);
    }
    team.clear();
}
int start(int option) {
    if (option == 0 && team.size() >= most) return already_done;
    if (option == 1 && team.empty()) return already_done;
    if (request.load() || loadingSince) return duplicate_request;
    request = option + 1;
    return deferred;
}
// Last in the frame: making a person waits a few frames.
void create(Ped p) {
    if (const int asked = request.exchange(0)) {
        if (asked == 2) { dismiss(); return finishLater(Bodyguard, true); }
        loadingSince = GetTickCount64();
        vh::invoke<void>(0x9DB903CF05D701C5ull, model, BOOL{TRUE});
    }
    if (!loadingSince) return;
    if (!vh::invoke<BOOL>(0x622A2E49ED7C4747ull, model)) {
        if (GetTickCount64() - loadingSince < 6000) return;
        loadingSince = 0;
        return finishLater(Bodyguard, false);
    }
    loadingSince = 0;
    if (!p.valid() || busyScreen()) return finishLater(Bodyguard, false, -1);
    const float side = team.size() % 2 ? 1.8f : -1.8f;
    const Vector3 at = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(p, vec(side, -1.5f, 0.f));
    Ped made{};
    const bool ok = finitePosition(at) && spawnPed(model, at, ENTITY::GET_ENTITY_HEADING(p), &made) && alive(made);
    vh::invoke<void>(0xD742B065B5269106ull, model);
    if (!ok) return finishLater(Bodyguard, false);
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(made, TRUE, TRUE);
    PED::SET_PED_RELATIONSHIP_GROUP_HASH(made, PED::GET_PED_RELATIONSHIP_GROUP_HASH(p));
    WEAPON::_GIVE_WEAPON_COLLECTION_TO_PED(made, gameHash("LOADOUT_CHEAT_BASIC_WEAPONS"), gameHash("loadout"));
    PED::SET_PED_COMBAT_ATTRIBUTES(made, 46, TRUE); // fights armed people even without a gun
    PED::SET_PED_COMBAT_ATTRIBUTES(made, 5, TRUE);
    ownThings.push_back(made);
    team.push_back({made});
    note("Bodyguard %d: made", int(team.size()));
    finishLater(Bodyguard, true);
}
void tick(Ped p) {
    if (team.empty() || !p.valid()) return;
    const ULONGLONG now = GetTickCount64();
    eraseIf(team, [&](const Mate& m) {
        if (alive(m.ped) && !ENTITY::IS_ENTITY_DEAD(m.ped)) return false;
        eraseIf(ownThings, [&](const Entity& o) { return o == m.ped; });
        return true;
    });
    if (busyScreen()) return;
    static ULONGLONG lookDue = 0;
    static Entity enemy{};
    if (now >= lookDue) {
        lookDue = now + 700;
        enemy = {};
        const Vector3 at = whereIs(p);
        float best = 60.f;
        for (const Entity& q : lookAround(p, 60.f, 2).peds) {
            const float d = distance(whereIs(q), at);
            if (d < best && !isOwnThing(q) && !ENTITY::IS_ENTITY_DEAD(q) && PED::IS_PED_IN_COMBAT(q, p)) { best = d; enemy = q; }
        }
    }
    for (Mate& m : team) {
        if (now < m.due) continue;
        m.due = now + 1200;
        const float away = distance(whereIs(m.ped), whereIs(p));
        if (away > 90.f) { // left behind: beside you again
            const Vector3 at = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(p, vec(-2.f, -3.f, 0.f));
            if (finitePosition(at)) ENTITY::SET_ENTITY_COORDS_NO_OFFSET(m.ped, at, FALSE, FALSE, FALSE, -1.f);
            m.following = false;
            continue;
        }
        if (enemy.valid()) {
            if (m.target != enemy) TASK::TASK_COMBAT_PED(m.ped, enemy, 0, 16, 0, 0);
            m.target = enemy;
            m.following = false;
        } else if (!m.following || m.target.valid()) {
            if (m.target.valid()) TASK::CLEAR_PED_TASKS(m.ped, FALSE, FALSE);
            m.target = {};
            m.following = true;
            TASK::TASK_FOLLOW_TO_OFFSET_OF_ENTITY(m.ped, p, vec(1.5f, -2.f, 0.f), 3.f, -1, 2.5f, TRUE, FALSE, FALSE, FALSE, FALSE);
        }
    }
}
}
