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

// ---- superhero flight ---------------------------------------------------------------------------
// The game's physics carries the body: gravity off and a velocity along the camera. Should this build ignore the
// velocity, the flight moves the frozen body itself, as no clip does (and then stops at the ground, not at walls).
struct Hero {
    bool flying = false, byHand = false, measured = false;
    Ped ped{};
    Vector3 speed{}, last{};
    float asked = 0.f, got = 0.f, heading = 0.f;
    ULONGLONG started = 0, upSince = 0;
    Clock_ clock;
} hero;
std::atomic<bool> heroStart{false};
constexpr float heroCruise = 24.f, heroBoost = 85.f;
bool heroFlying() { return hero.flying; }
void endFlight(bool upright) {
    if (!hero.flying) return;
    if (alive(hero.ped)) {
        if (hero.byHand) ENTITY::FREEZE_ENTITY_POSITION(hero.ped, FALSE);
        ENTITY::SET_ENTITY_HAS_GRAVITY(hero.ped, TRUE);
        ENTITY::SET_ENTITY_ROTATION(hero.ped, vec(0, 0, hero.heading), 2, FALSE);
        if (upright) ENTITY::SET_ENTITY_VELOCITY(hero.ped, vec(0, 0, 0));
        guardFor(hero.ped, upright ? 1500 : 8000); // switched off in the air: the fall does not hurt
    }
    hero = {};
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
        hero.last = whereIs(p);
        hero.heading = ENTITY::GET_ENTITY_HEADING(p);
        ENTITY::SET_ENTITY_HAS_GRAVITY(p, FALSE);
        CAM::SHAKE_GAMEPLAY_CAM(static_cast<int>(gameHash("JOLT_SHAKE")), .3f);
    }
    const float dt = hero.clock.step(.2f);
    guardFor(p, 1000);
    float pitch = 0.f, yaw = 0.f;
    if (!cameraRotation(pitch, yaw)) return;
    const bool taking = now - hero.started < 450; // the first moment goes straight up
    const float up = (in.up ? 1.f : 0.f) - (in.down ? 1.f : 0.f);
    Vector3 want = cameraStep(pitch, yaw, in.forward, in.side, up, in.boost ? heroBoost : heroCruise);
    if (in.forward > .5f && pitch < -.6f) { const float dive = in.boost ? 1.25f : 1.8f; want = vec(want.x * dive, want.y * dive, want.z * dive); }
    if (!taking) {
        const float blend = 1.f - std::exp(-dt * (in.boost ? 1.8f : 3.2f));
        hero.speed = vec(hero.speed.x + (want.x - hero.speed.x) * blend, hero.speed.y + (want.y - hero.speed.y) * blend,
                         hero.speed.z + (want.z - hero.speed.z) * blend);
    }
    const Vector3 at = whereIs(p);
    if (!finitePosition(at)) return;
    const float fast = distance(hero.speed, {}), height = ENTITY::GET_ENTITY_HEIGHT_ABOVE_GROUND(p, FALSE);
    if (!taking && height < 1.7f && hero.speed.z < -1.f) {
        const bool hard = fast > 28.f;
        endFlight(true);
        if (hard) shockwave(p, fast);
        return;
    }
    // Does the body follow the velocity it is given? Measured once, away from the ground.
    if (!hero.byHand && !hero.measured && fast > 6.f && !taking && height > 3.f) {
        hero.asked += fast * dt;
        hero.got += distance(at, hero.last);
        if (hero.asked > 12.f) {
            hero.measured = true;
            if (hero.got < hero.asked * .35f) {
                hero.byHand = true;
                ENTITY::FREEZE_ENTITY_POSITION(p, TRUE);
                logLine("Hero flight: velocity ignored, moving the body itself");
            }
        }
    }
    hero.last = at;
    const float flat = std::hypot(hero.speed.x, hero.speed.y);
    const float turnTo = flat > 3.f ? std::atan2(-hero.speed.x, hero.speed.y) : yaw;
    hero.heading += std::remainder(turnTo - hero.heading, 6.2831853f) * (1.f - std::exp(-dt * 8.f));
    // Upright while hovering, stretched along the way at speed.
    const float lean = std::clamp((fast - 8.f) / 26.f, 0.f, 1.f);
    const float climb = fast > .1f ? std::asin(std::clamp(hero.speed.z / fast, -1.f, 1.f)) : 0.f;
    ENTITY::SET_ENTITY_ROTATION(p, vec(lean * (climb - 1.45f), 0, hero.heading), 2, FALSE);
    if (hero.byHand) {
        float dz = hero.speed.z * dt;
        if (dz < 0.f && height > 0.f) dz = (std::max)(dz, 1.2f - height);
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, vec(at.x + hero.speed.x * dt, at.y + hero.speed.y * dt, at.z + dz), FALSE, FALSE, FALSE, -1.f);
    } else {
        Vector3 give = hero.speed;
        if (fast < 1.5f) give.z += .35f * std::sin(static_cast<float>(now % 100000) * .0022f); // a slow bob
        ENTITY::SET_ENTITY_VELOCITY(p, give);
    }
}

// ---- walking on water -----------------------------------------------------------------------------
// The body is held at the surface and moved by the movement keys: there is no ground under it for the game to use.
struct WaterHold { Ped ped{}; float heading = 0.f; ULONGLONG jumpUntil = 0; } waterHold;
void leaveWater() {
    if (waterHold.ped.valid() && alive(waterHold.ped)) ENTITY::SET_ENTITY_HAS_GRAVITY(waterHold.ped, TRUE);
    waterHold.ped = {};
}
void tickWaterWalk(Ped p) {
    if (!activeOptions[WaterWalk] || !p.valid() || !onFoot(p) || ENTITY::IS_ENTITY_DEAD(p) || busyScreen() ||
        activeOptions[Noclip] || freecam.cam || hero.flying || powers.slam) { leaveWater(); return; }
    if (waterHold.ped.valid() && waterHold.ped != p) leaveWater();
    const Vector3 at = whereIs(p);
    alignas(16) float surface = 0.f;
    if (!finitePosition(at) || !WATER::GET_WATER_HEIGHT_NO_WAVES(vec(at.x, at.y, at.z + 3.f), reinterpret_cast<Any>(&surface)) ||
        !std::isfinite(surface)) { leaveWater(); return; }
    const ULONGLONG now = GetTickCount64();
    const float feet = at.z - 1.f, over = feet - surface;
    const float height = ENTITY::GET_ENTITY_HEIGHT_ABOVE_GROUND(p, FALSE);
    const bool holding = waterHold.ped.valid();
    // From the shore, from swimming or from a fall onto it; not from a dive deep under.
    const bool nearby = holding ? over < 1.2f && over > -2.5f : over < .25f && over > -2.5f;
    if (!nearby || (height > 0.f && height < 1.15f && over > -.9f)) { leaveWater(); return; }
    const MoveInput in = moveInput();
    if (now < waterHold.jumpUntil) return;
    if (in.up && holding && over > -.3f) {
        leaveWater();
        waterHold.jumpUntil = now + 500;
        const Vector3 v = ENTITY::GET_ENTITY_SPEED_VECTOR(p, FALSE);
        ENTITY::SET_ENTITY_VELOCITY(p, vec(v.x, v.y, 6.f));
        return;
    }
    if (!holding) {
        if (PED::IS_PED_SWIMMING(p)) TASK::CLEAR_PED_TASKS_IMMEDIATELY(p, FALSE, FALSE);
        waterHold.ped = p;
        waterHold.heading = ENTITY::GET_ENTITY_HEADING(p);
        ENTITY::SET_ENTITY_HAS_GRAVITY(p, FALSE);
    }
    float pitch = 0.f, yaw = 0.f;
    if (!cameraRotation(pitch, yaw)) return;
    Vector3 go = cameraStep(0.f, yaw, in.forward, in.side, 0.f, 1.f);
    const float pace = in.boost ? 8.f : 4.f;
    if (go.x || go.y) {
        waterHold.heading = std::atan2(-go.x, go.y);
        ENTITY::SET_ENTITY_HEADING(p, waterHold.heading);
    }
    ENTITY::SET_ENTITY_VELOCITY(p, vec(go.x * pace, go.y * pace, std::clamp((.05f - over) * 6.f, -4.f, 6.f)));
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
