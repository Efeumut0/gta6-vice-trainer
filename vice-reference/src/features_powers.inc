// Powers and weapons: throwing punches, ground slam, shockwave, superhero flight, walking on water, airstrike,
// no recoil.

// ---- safe from falls while a power moves you ------------------------------------------------------
struct Guard { Ped ped{}; ULONGLONG until = 0; } bodyGuard;
void guardFor(Ped p, ULONGLONG ms) {
    if (!bodyGuard.until || bodyGuard.ped != p) {
        ENTITY::SET_ENTITY_INVINCIBLE(p, TRUE);
        PED::SET_PED_CAN_RAGDOLL(p, FALSE);
    }
    bodyGuard = {p, (std::max)(bodyGuard.until, GetTickCount64() + ms)};
}
void dropGuard() {
    if (!bodyGuard.until) return;
    if (alive(bodyGuard.ped)) {
        ENTITY::SET_ENTITY_INVINCIBLE(bodyGuard.ped, FALSE);
        if (!activeOptions[NoRagdoll]) PED::SET_PED_CAN_RAGDOLL(bodyGuard.ped, TRUE);
    }
    bodyGuard = {};
}

// ---- throwing people and cars -------------------------------------------------------------------
// What the powers did, for the log: the menu only knows that the switch was turned.
struct { int swings = 0, people = 0, cars = 0, thrown = 0, waves = 0; } powerCount;
struct Launch { Entity target{}; Vector3 speed{}; bool person = false; int given = 0; ULONGLONG until = 0; };
std::vector<Launch> launches;
void launch(Entity e, Vector3 speed) {
    if (!alive(e) || launches.size() >= 48) return;
    for (const Launch& l : launches) if (l.target == e) return;
    const bool person = ENTITY::IS_ENTITY_A_PED(e);
    if (person) {
        if (!onFoot(e)) return;
        PED::SET_PED_CAN_RAGDOLL(e, TRUE);
        if (!ENTITY::IS_ENTITY_DEAD(e) && PED::IS_PED_HUMAN(e)) {
            // A locked-on fist fight holds them on their feet until its move ends: that is cleared first.
            TASK::CLEAR_PED_TASKS_IMMEDIATELY(e, FALSE, FALSE);
            vh::invoke<void>(knockedOutNative, e, 1.0f, BOOL{FALSE});
        }
    } else {
        ENTITY::SET_ENTITY_DYNAMIC(e, TRUE);
        PHYSICS::ACTIVATE_PHYSICS(e);
    }
    ++(person ? powerCount.people : powerCount.cars);
    launches.push_back({e, speed, person, 0, GetTickCount64() + 700});
}
void tickLaunches() {
    const ULONGLONG now = GetTickCount64();
    eraseIf(launches, [&](Launch& l) {
        if (now > l.until || l.given >= 3 || !alive(l.target)) return true;
        // A person flies once they are limp; before that the velocity would be lost.
        if (l.person && !PED::IS_PED_RAGDOLL(l.target) && !ENTITY::IS_ENTITY_DEAD(l.target)) return false;
        if (!l.person) PHYSICS::ACTIVATE_PHYSICS(l.target);
        ENTITY::SET_ENTITY_VELOCITY(l.target, l.speed);
        if (!l.given) ++powerCount.thrown;
        ++l.given;
        return false;
    });
}
bool ownCompany(Ped p, Entity e) { // the other lead and the cars you use
    return e == PLAYER::VI_GET_SECONDARY_PLAYER_PED() || e == drivenBy(p);
}
void shockwave(Ped p, float speed) {
    const Vector3 at = whereIs(p);
    if (!finitePosition(at)) return;
    ++powerCount.waves;
    const float k = std::clamp(speed / 30.f, .5f, 2.f), radius = 7.f + 8.f * k, force = 15.f * k;
    const auto hit = [&](Entity e) {
        if (ownCompany(p, e)) return;
        const Vector3 to = whereIs(e);
        const float x = to.x - at.x, y = to.y - at.y, flat = std::hypot(x, y);
        if (flat > radius || std::fabs(to.z - at.z) > 6.f) return;
        const float f = force * std::clamp(1.15f - flat / radius, .3f, 1.f);
        launch(e, flat > .01f ? vec(x / flat * f, y / flat * f, f * .5f) : vec(0, f, f * .5f));
    };
    const Around nearby = lookAround(p, radius + 4.f, 4);
    for (const Entity& e : nearby.peds) hit(e);
    for (const Entity& e : nearby.cars) hit(e);
    // Sound and light only: no damage, well under the ground.
    FIRE::ADD_EXPLOSION(vec(at.x, at.y, at.z - 2.5f), 3, 0.f, TRUE, TRUE, 0.f);
    CAM::SHAKE_GAMEPLAY_CAM(static_cast<int>(gameHash("JOLT_SHAKE")), std::clamp(.6f * k, .3f, 2.f));
}

struct Powers {
    bool attackWas = false, falling = false, slam = false;
    ULONGLONG swingAt = 0, checkAt = 0;
    float topFall = 0.f, startZ = 0.f;
} powers;
constexpr Hash weaponFists = 0x5595784Fu;
bool barehanded(Ped p) {
    Hash weapon = 0;
    WEAPON::GET_CURRENT_PED_WEAPON(p, reinterpret_cast<Any>(&weapon), 0, FALSE);
    return !weapon || weapon == weaponUnarmed || weapon == weaponFists;
}
void punch(Ped p) {
    ++powerCount.swings;
    const Vector3 at = whereIs(p), facing = ENTITY::GET_ENTITY_FORWARD_VECTOR(p);
    const Around nearby = lookAround(p, 5.f);
    const auto inFront = [&](Entity e, float reach) {
        const Vector3 to = whereIs(e);
        const float x = to.x - at.x, y = to.y - at.y, flat = std::hypot(x, y);
        return flat < reach && std::fabs(to.z - at.z) < 2.5f && x * facing.x + y * facing.y > .3f * flat;
    };
    for (const Entity& q : nearby.peds)
        if (!ownCompany(p, q) && inFront(q, 2.3f)) launch(q, vec(facing.x * 22.f, facing.y * 22.f, 8.f));
    Entity car{};
    float best = 4.2f;
    for (const Entity& c : nearby.cars) {
        const float d = distance(whereIs(c), at);
        if (d < best && !ownCompany(p, c) && inFront(c, 4.2f)) { best = d; car = c; }
    }
    if (car.valid()) launch(car, vec(facing.x * 15.f, facing.y * 15.f, 5.f));
}
bool heroFlying();
void tickPowers(Ped p) {
    static bool was = false;
    if (const bool on = activeOptions[SuperPowers] != 0; on != was) {
        was = on;
        if (!on) note("Super powers: %d swings, %d people and %d cars picked, %d thrown, %d shockwaves",
                      powerCount.swings, powerCount.people, powerCount.cars, powerCount.thrown, powerCount.waves);
        powerCount = {};
    }
    if (!activeOptions[SuperPowers] || !p.valid() || !onFoot(p) || ENTITY::IS_ENTITY_DEAD(p) || busyScreen() ||
        activeOptions[Noclip] || freecam.cam) { powers = {}; return; }
    const ULONGLONG now = GetTickCount64();
    const bool attack = fireHeld(false, false), pressed = attack && !powers.attackWas;
    powers.attackWas = attack;
    if (heroFlying()) { powers.falling = powers.slam = false; return; }
    const Vector3 speed = ENTITY::GET_ENTITY_SPEED_VECTOR(p, FALSE);
    const bool air = ENTITY::IS_ENTITY_IN_AIR(p);
    if (air && !ENTITY::IS_ENTITY_IN_WATER(p)) {
        const float z = whereIs(p).z;
        if (!powers.falling) { powers.falling = true; powers.topFall = 0.f; powers.startZ = z; }
        powers.startZ = (std::max)(powers.startZ, z);
        if (finitePosition(speed)) powers.topFall = (std::max)(powers.topFall, -speed.z);
        if (powers.topFall > 6.f) guardFor(p, 1500);
        if (pressed && !powers.slam && barehanded(p) && ENTITY::GET_ENTITY_HEIGHT_ABOVE_GROUND(p, FALSE) > 2.2f)
            powers.slam = true;
        if (powers.slam) {
            guardFor(p, 1500);
            ENTITY::SET_ENTITY_VELOCITY(p, vec(speed.x * .5f, speed.y * .5f, -45.f));
        }
        return;
    }
    if (powers.falling) {
        const float drop = powers.startZ - whereIs(p).z;
        if (!ENTITY::IS_ENTITY_IN_WATER(p) && (powers.slam || (powers.topFall > 9.f && drop > 5.f))) {
            guardFor(p, 1200);
            shockwave(p, powers.slam ? (std::max)(35.f, powers.topFall) : powers.topFall);
        }
        powers.falling = powers.slam = false;
    }
    if (pressed && barehanded(p)) powers.swingAt = now + 220; // about when the fist arrives
    if (powers.swingAt && now >= powers.swingAt) { powers.swingAt = 0; punch(p); }
    // Any hit the game itself counted in a fist fight (a combo, a kick, the melee button).
    if (now >= powers.checkAt && PED::IS_PED_IN_MELEE_COMBAT(p)) {
        powers.checkAt = now + 120;
        const Vector3 at = whereIs(p);
        for (const Entity& q : lookAround(p, 3.5f).peds) {
            if (ownCompany(p, q) || !ENTITY::HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY(q, p, TRUE, FALSE)) continue;
            ENTITY::CLEAR_ENTITY_LAST_DAMAGE_ENTITY(q);
            const Vector3 to = whereIs(q);
            const float x = to.x - at.x, y = to.y - at.y, flat = (std::max)(.1f, std::hypot(x, y));
            launch(q, vec(x / flat * 22.f, y / flat * 22.f, 8.f));
        }
    }
}

// ---- moving the body itself -----------------------------------------------------------------------
// On foot the game's animation overwrites any velocity a frame later, so flight and walking on water hold the body
// still and move it themselves, as no clip does. Walls and the ground are felt with rays (Riptide's rfly.cpp).
constexpr float rootHeight = 1.f; // from the feet to the point the game calls the body's position
struct Ray { bool hit = false; Vector3 at{}, normal{}; };
bool raysWork() { return haveNatives({0x5CE1AA79C886F927ull, 0xAEF704E212175383ull}); }
Ray castRay(Vector3 from, Vector3 to, Entity ignore) {
    Ray ray;
    if (!raysWork()) return ray;
    const int probe = SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE(from, to, 1 | 16, ignore, 7);
    if (probe <= 0) return ray;
    alignas(16) uint64_t hit[2]{}, what[2]{};
    alignas(16) Vector3 at{}, normal{};
    const auto state = SHAPETEST::GET_SHAPE_TEST_RESULT(probe, reinterpret_cast<Any>(hit), reinterpret_cast<Any>(&at),
        reinterpret_cast<Any>(&normal), reinterpret_cast<Any>(what), FALSE);
    if (state == 2 && (hit[0] & 0xFF) && finitePosition(at) && finitePosition(normal)) ray = {true, at, normal};
    return ray;
}
constexpr float noFloor = -100000.f;
// Ground, roof or floor under `at`, looked for from `above` over it.
float floorUnder(Ped p, Vector3 at, float above) {
    const Ray down = castRay(vec(at.x, at.y, at.z + above), vec(at.x, at.y, at.z - 400.f), p);
    return down.hit ? down.at.z : noFloor;
}
bool waterAt(Vector3 at, float& surface) {
    alignas(16) float height[4]{};
    const Vector3 from = vec(at.x, at.y, at.z + 3.f);
    if (!WATER::GET_WATER_HEIGHT_NO_WAVES(from, reinterpret_cast<Any>(height)) &&
        !(nativeExists(0xD77EC09603574DC0ull) && WATER::GET_WATER_HEIGHT(from, reinterpret_cast<Any>(height)))) return false;
    surface = height[0];
    return std::isfinite(surface);
}
// Where a step from `at` ends: stopped at walls and carried on along them. `speed` loses what went into the wall.
Vector3 slide(Ped p, Vector3 at, Vector3 step, Vector3* speed = nullptr) {
    constexpr float room = .55f;
    for (int turn = 0; turn < 2; ++turn) {
        const float length = distance(step, {});
        if (length < 1e-4f) break;
        const Vector3 way = vec(step.x / length, step.y / length, step.z / length);
        float free = length;
        Vector3 wall{};
        for (const float height : {-.7f, 0.f, .7f}) {
            const Vector3 from = vec(at.x, at.y, at.z + height);
            const float reach = length + room;
            const Ray ray = castRay(from, vec(from.x + way.x * reach, from.y + way.y * reach, from.z + way.z * reach), p);
            if (!ray.hit || ray.normal.z > .6f) continue; // ground is the caller's
            const float open = (std::max)(0.f, distance(ray.at, from) - room);
            if (open < free) { free = open; wall = ray.normal; }
        }
        at = vec(at.x + way.x * free, at.y + way.y * free, at.z + way.z * free);
        const float size = distance(wall, {});
        if (free >= length || size < .5f) break;
        wall = vec(wall.x / size, wall.y / size, wall.z / size);
        const auto along = [&](Vector3 v) {
            const float into = v.x * wall.x + v.y * wall.y + v.z * wall.z;
            return into < 0.f ? vec(v.x - wall.x * into, v.y - wall.y * into, v.z - wall.z * into) : v;
        };
        step = along(vec(way.x * (length - free), way.y * (length - free), way.z * (length - free)));
        if (speed) *speed = along(*speed);
    }
    return at;
}
void holdBody(Ped p) {
    TASK::CLEAR_PED_TASKS_IMMEDIATELY(p, FALSE, FALSE);
    ENTITY::FREEZE_ENTITY_POSITION(p, TRUE);
}
void setBody(Ped p, Vector3 at) {
    ENTITY::FREEZE_ENTITY_POSITION(p, TRUE); // the game can let go of it
    if (finitePosition(at)) ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, at, FALSE, FALSE, FALSE, 0.f);
}

// ---- superhero flight ---------------------------------------------------------------------------
struct Hero {
    bool flying = false;
    Ped ped{};
    Vector3 speed{}, from{};
    float heading = 0.f, top = 0.f, metres = 0.f; // top, metres and held (a wall in the way) are for the log
    int held = 0, frames = 0;
    ULONGLONG started = 0, upSince = 0;
    Clock_ clock;
} hero;
std::atomic<bool> heroStart{false};
constexpr float heroCruise = 24.f, heroBoost = 85.f;
bool heroFlying() { return hero.flying; }
void endFlight(bool landed) {
    if (!hero.flying) return;
    const Hero was = hero;
    hero = {};
    if (!alive(was.ped)) return;
    const Vector3 at = whereIs(was.ped);
    ENTITY::SET_ENTITY_ROTATION(was.ped, vec(0, 0, was.heading), 2, FALSE);
    ENTITY::FREEZE_ENTITY_POSITION(was.ped, FALSE);
    if (!landed) ENTITY::SET_ENTITY_VELOCITY(was.ped, was.speed);
    guardFor(was.ped, landed ? 1500 : 8000); // switched off in the air: the fall does not hurt
    if (landed) activeOptions[HeroFlight] = 0; // the next press takes off again
    note("Hero flight: %s after %.1f s, %.0f m flown, %.0f m from the start, %.0f m/s at most, held by walls %d of %d frames",
         landed ? "landed" : "ended", static_cast<float>(GetTickCount64() - was.started) * .001f, was.metres,
         distance(at, was.from), was.top, was.held, was.frames);
}
void tickHeroFlight(Ped p) {
    const bool on = activeOptions[HeroFlight] && p.valid() && !activeOptions[Noclip] && !freecam.cam && onFoot(p) &&
        !ENTITY::IS_ENTITY_DEAD(p) && !busyScreen();
    if (!on || (hero.flying && hero.ped != p)) {
        endFlight(false);
        if (!activeOptions[HeroFlight]) heroStart = false;
        return;
    }
    const ULONGLONG now = GetTickCount64();
    MoveInput in = moveInput();
    if (gameFocused() && PAD::IS_CONTROL_PRESSED(0, gameHash("INPUT_JUMP"))) in.up = true;
    if (!hero.flying) {
        // Off the ground: when switched on, and later by holding jump in the air.
        if (!in.up || !ENTITY::IS_ENTITY_IN_AIR(p)) hero.upSince = 0;
        else if (!hero.upSince) hero.upSince = now;
        const bool start = heroStart.exchange(false);
        if (!start && !(hero.upSince && now - hero.upSince >= 200)) return;
        hero = {};
        hero.flying = true;
        hero.ped = p;
        hero.started = now;
        hero.speed = vec(0, 0, start ? 9.f : 12.f);
        hero.from = whereIs(p);
        hero.heading = ENTITY::GET_ENTITY_HEADING(p);
        holdBody(p);
        CAM::SHAKE_GAMEPLAY_CAM(static_cast<int>(gameHash("JOLT_SHAKE")), .3f);
        note("Hero flight: up from %.1f %.1f %.1f, rays %d", hero.from.x, hero.from.y,
              hero.from.z, int(raysWork()));
    }
    const float dt = hero.clock.step(.1f);
    guardFor(p, 1000);
    float pitch = 0.f, yaw = 0.f;
    const Vector3 at = whereIs(p);
    if (!cameraRotation(pitch, yaw) || !finitePosition(at)) return;
    const bool taking = now - hero.started < 450; // the first moment goes straight up
    const float up = (in.up ? 1.f : 0.f) - (in.down ? 1.f : 0.f);
    Vector3 want = cameraStep(pitch, yaw, in.forward, in.side, up, in.boost ? heroBoost : heroCruise);
    if (in.forward > .5f && pitch < -.6f) { const float dive = in.boost ? 1.25f : 1.8f; want = vec(want.x * dive, want.y * dive, want.z * dive); }
    if (!taking) {
        const float blend = 1.f - std::exp(-dt * (in.boost ? 1.8f : 3.2f));
        hero.speed = vec(hero.speed.x + (want.x - hero.speed.x) * blend, hero.speed.y + (want.y - hero.speed.y) * blend,
                         hero.speed.z + (want.z - hero.speed.z) * blend);
    }
    const float fast = distance(hero.speed, {});
    Vector3 to = slide(p, at, vec(hero.speed.x * dt, hero.speed.y * dt, hero.speed.z * dt), &hero.speed);
    const float moved = distance(to, at);
    hero.top = (std::max)(hero.top, fast);
    hero.metres += moved;
    ++hero.frames;
    hero.held += moved < fast * dt * .5f;
    // The ground may rise under a level flight; looked for from as high as a steep slope could lift it.
    float floor = floorUnder(p, vec(to.x, to.y, (std::max)(at.z, to.z)), .9f + std::hypot(to.x - at.x, to.y - at.y) * 1.4f);
    if (float surface = 0.f; waterAt(to, surface) && surface < at.z + .5f) floor = (std::max)(floor, surface);
    if (to.z < floor + rootHeight) {
        to.z = floor + rootHeight;
        if (!taking && hero.speed.z < -1.f) {
            setBody(p, to);
            endFlight(true);
            if (fast > 28.f) shockwave(p, fast);
            return;
        }
        hero.speed.z = (std::max)(hero.speed.z, 0.f);
    }
    if (fast < 1.5f && !taking) to.z += .25f * dt * std::cos(static_cast<float>(now % 100000) * .0022f); // a slow bob
    const float flat = std::hypot(hero.speed.x, hero.speed.y);
    const float turnTo = flat > 3.f ? std::atan2(-hero.speed.x, hero.speed.y) : yaw;
    hero.heading += std::remainder(turnTo - hero.heading, 6.2831853f) * (1.f - std::exp(-dt * 8.f));
    // Upright while hovering, stretched along the way at speed.
    const float lean = taking ? 0.f : std::clamp((fast - 8.f) / 26.f, 0.f, 1.f);
    const float climb = fast > .1f ? std::asin(std::clamp(hero.speed.z / fast, -1.f, 1.f)) : 0.f;
    setBody(p, to);
    ENTITY::SET_ENTITY_ROTATION(p, vec(lean * (climb - 1.45f), 0, hero.heading), 2, FALSE);
}

// ---- walking on water -----------------------------------------------------------------------------
struct WaterHold {
    Ped ped{};
    float heading = 0.f, rise = 0.f, surface = 0.f; // rise: how fast a jump goes up, m/s
    bool jumping = false, guessed = false;          // guessed: the game gave no height for this water
    Clock_ clock;
} waterHold;
ULONGLONG waterTold = 0;
void leaveWater() {
    if (!waterHold.ped.valid()) return;
    if (alive(waterHold.ped)) ENTITY::FREEZE_ENTITY_POSITION(waterHold.ped, FALSE);
    waterHold = {};
}
void tickWaterWalk(Ped p) {
    if (!activeOptions[WaterWalk] || !p.valid() || !onFoot(p) || ENTITY::IS_ENTITY_DEAD(p) || busyScreen() ||
        activeOptions[Noclip] || freecam.cam || hero.flying || powers.slam) { leaveWater(); return; }
    if (waterHold.ped.valid() && waterHold.ped != p) leaveWater();
    const bool holding = waterHold.ped.valid();
    const Vector3 at = whereIs(p);
    if (!finitePosition(at)) { leaveWater(); return; }
    const bool swimming = !holding && PED::IS_PED_SWIMMING(p);
    float surface = 0.f;
    bool guessed = false;
    if (!waterAt(at, surface)) {
        // No answer although you are in it: a swimmer's own height tells where the surface is.
        if (holding && waterHold.guessed) surface = waterHold.surface;
        else if (swimming) surface = at.z + .3f;
        else { leaveWater(); return; }
        guessed = true;
    }
    const float over = at.z - rootHeight - surface; // the feet above the water
    // From the shore, from swimming or from a fall onto it; not from a dive deep under, not from a boat's deck.
    if (over < -2.5f || over > (holding ? 4.f : .25f) ||
        !(holding || swimming || ENTITY::IS_ENTITY_IN_WATER(p) || ENTITY::IS_ENTITY_IN_AIR(p))) {
        leaveWater();
        if (swimming && GetTickCount64() - waterTold > 10000) {
            waterTold = GetTickCount64();
            note("Water walk: swimming at %.2f, the water at %.2f is too far", at.z, surface);
        }
        return;
    }
    const float bottom = floorUnder(p, at, .5f);
    if (bottom > surface - .35f && over < .5f) { leaveWater(); return; } // the shore, a pier, a boat ramp
    if (!holding) {
        waterHold = {};
        waterHold.ped = p;
        waterHold.heading = ENTITY::GET_ENTITY_HEADING(p);
        waterHold.clock.step();
        holdBody(p);
        note("Water walk: standing at %.1f %.1f, water %.2f%s, body %.2f, bottom %.1f", at.x,
              at.y, surface, guessed ? " (guessed)" : "", at.z, bottom);
    }
    waterHold.surface = surface;
    waterHold.guessed = guessed;
    const float dt = waterHold.clock.step(.1f);
    const MoveInput in = moveInput();
    if (in.up && !waterHold.jumping && over > -.1f) { waterHold.jumping = true; waterHold.rise = 5.5f; }
    float pitch = 0.f, yaw = 0.f;
    if (!cameraRotation(pitch, yaw)) return;
    const Vector3 go = cameraStep(0.f, yaw, in.forward, in.side, 0.f, (in.boost ? 9.f : 4.f) * dt);
    if (go.x || go.y) waterHold.heading = std::atan2(-go.x, go.y);
    Vector3 to = slide(p, at, go);
    if (waterHold.jumping) {
        waterHold.rise -= 14.f * dt;
        to.z = at.z + waterHold.rise * dt;
        if (to.z <= surface + rootHeight) { to.z = surface + rootHeight; waterHold.jumping = false; }
    } else {
        to.z = at.z + std::clamp(surface + rootHeight - at.z, -4.f * dt, 6.f * dt);
    }
    setBody(p, to);
    ENTITY::SET_ENTITY_ROTATION(p, vec(0, 0, waterHold.heading), 2, FALSE);
}

// ---- airstrike --------------------------------------------------------------------------------------
struct Strike { bool active = false; int step = 0, probe = 0, waits = 0; Ped ped{}; Vector3 at{}; ULONGLONG started = 0; } strike;
int startStrike(Ped p) {
    if (strike.active) return duplicate_request;
    float pitch = 0.f, yaw = 0.f;
    const Vector3 cam = CAM::GET_GAMEPLAY_CAM_COORD();
    if (!finitePosition(cam) || !cameraRotation(pitch, yaw)) return -6;
    const Vector3 nearby = cameraStep(pitch, yaw, 1.f, 0.f, 0.f, 4.f), ahead = cameraStep(pitch, yaw, 1.f, 0.f, 0.f, 400.f);
    const int probe = SHAPETEST::START_SHAPE_TEST_LOS_PROBE(vec(cam.x + nearby.x, cam.y + nearby.y, cam.z + nearby.z),
        vec(cam.x + ahead.x, cam.y + ahead.y, cam.z + ahead.z), -1, p, 0);
    if (probe <= 0) return -6;
    strike = {true, 0, probe, 0, p, {}, GetTickCount64()};
    return deferred;
}
void tickStrike(Ped p) {
    if (!strike.active) return;
    if (!p.valid() || p != strike.ped) { strike = {}; return finishLater(Airstrike, false, -1); }
    const ULONGLONG now = GetTickCount64();
    if (strike.step == 0) {
        BOOL hit = FALSE;
        alignas(16) Vector3 end{}, normal{};
        alignas(16) Entity what{};
        const int state = SHAPETEST::GET_SHAPE_TEST_RESULT(strike.probe, reinterpret_cast<Any>(&hit),
            reinterpret_cast<Any>(&end), reinterpret_cast<Any>(&normal), reinterpret_cast<Any>(&what), FALSE);
        if (state != 2) {
            if (++strike.waits < 20) return;
            strike = {};
            return finishLater(Airstrike, false);
        }
        if (!hit || !finitePosition(end)) { strike = {}; return finishLater(Airstrike, false, no_strike_target); }
        if (distance(end, whereIs(p)) < 18.f) { strike = {}; return finishLater(Airstrike, false, strike_too_close); }
        strike.at = end;
        note("Airstrike: %.0f m away", distance(end, whereIs(p)));
        strike.step = 1;
        strike.started = now;
        return;
    }
    const auto ring = [&](int count, float radius, float size) {
        for (int i = 0; i < count; ++i) {
            const float a = 6.2831853f * static_cast<float>(i) / static_cast<float>(count);
            FIRE::ADD_EXPLOSION(vec(strike.at.x + std::cos(a) * radius, strike.at.y + std::sin(a) * radius, strike.at.z + .3f),
                4, size, TRUE, FALSE, .6f);
        }
    };
    const ULONGLONG elapsed = now - strike.started;
    if (strike.step <= 3 && elapsed >= static_cast<ULONGLONG>(strike.step - 1) * 300) {
        MISC::_FORCE_LIGHTNING_FLASH_AT_COORDS(strike.at);
        ++strike.step;
    } else if (strike.step == 4 && elapsed >= 900) {
        FIRE::ADD_EXPLOSION(vec(strike.at.x, strike.at.y, strike.at.z + .5f), 7, 3.f, TRUE, FALSE, 1.5f);
        ++strike.step;
    } else if (strike.step == 5 && elapsed >= 1150) {
        ring(8, 7.f, 1.2f);
        ++strike.step;
    } else if (strike.step == 6 && elapsed >= 1450) {
        ring(12, 14.f, 1.f);
        strike = {};
        finishLater(Airstrike, true);
    }
}

// ---- no recoil, no spread (Gamen0ut's research in Kerosene, #242) -------------------------------------
namespace recoil {
struct Kept { uintptr_t at; float was[8]; int count; };
std::vector<Kept> kept;
bool fault = false;
ULONGLONG due = 0;
uintptr_t definition(uint32_t weapon) {
    __try { return reinterpret_cast<uintptr_t (*)(uint32_t)>(image() + 0x0081790)(weapon); }
    __except (EXCEPTION_EXECUTE_HANDLER) { fault = true; return 0; }
}
uintptr_t ownerOf(uint32_t id) {
    __try {
        const uintptr_t object = reinterpret_cast<uintptr_t (*)(uint32_t)>(image() + 0x4F3A1D0)(id);
        return object < 0x10000 ? 0 : reinterpret_cast<uintptr_t (*)(uintptr_t, uint32_t)>(image() + 0x50975B0)(object + 0x1410, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) { fault = true; return 0; }
}
void zero(uintptr_t at, int count) {
    for (const Kept& k : kept) if (k.at == at) return;
    Kept k{at, {}, count};
    const float none[8]{};
    if (!readBytes(at, k.was, count * sizeof(float))) return;
    for (int i = 0; i < count; ++i) if (!std::isfinite(k.was[i])) return;
    if (writeBytes(at, none, count * sizeof(float))) kept.push_back(k);
}
void release() {
    for (const Kept& k : kept) writeBytes(k.at, k.was, k.count * sizeof(float));
    kept.clear();
}
void tick(Ped p) {
    if (!activeOptions[NoRecoil]) { if (!kept.empty()) release(); return; }
    if (!p.valid() || fault || GetTickCount64() < due) return;
    due = GetTickCount64() + 250;
    Hash weapon = 0;
    if (!WEAPON::GET_CURRENT_PED_WEAPON(p, reinterpret_cast<Any>(&weapon), 0, FALSE) || !weapon ||
        weapon == weaponUnarmed || weapon == weaponFists) return;
    uintptr_t data = 0, stats = 0;
    const uintptr_t def = definition(weapon);
    if (def && peek(def + 0x28, data) && peek(data + 0x68, stats) && stats >= 0x10000) {
        zero(stats + 0x24, 1); // how far each bullet strays
        zero(stats + 0x50, 1); // how wide the crosshair opens
    }
    const uintptr_t ped = vehicle_access::resolve_checked(p);
    uint32_t id = 0, count = 0;
    uintptr_t holder = 0;
    if (!ped || !peek(ped + 0x9C, id) || (id & 0x3E0000) != 0x60000) return;
    const uintptr_t owner = ownerOf(id);
    if (!owner || !peek(owner + 0xBB0, holder) || !peek(holder + 0x28, count)) return;
    for (uint32_t k = 0; k < (std::min)(count, 8u); ++k) {
        uintptr_t state = 0, pattern = 0, entries = 0;
        uint16_t n = 0;
        if (!peek(holder + 0x10 + k * 8, state) || !peek(state, pattern) || !peek(pattern + 0x30, entries) ||
            !peek(pattern + 0x38, n)) continue;
        for (uint16_t i = 0; i < (std::min)(n, uint16_t{16}); ++i) {
            uintptr_t list = 0;
            uint16_t m = 0;
            if (!peek(entries + i * 0x18 + 8, list) || !peek(entries + i * 0x18 + 0x10, m)) continue;
            for (uint16_t j = 0; j < (std::min)(m, uint16_t{16}); ++j) {
                uintptr_t box = 0, type = 0;
                if (peek(list + j * 8, box) && peek(box, type) && type == image() + 0x63E5680) zero(box + 0x10, 8);
            }
        }
    }
}
}
