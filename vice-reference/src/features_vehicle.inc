// Vehicle: armour, engine power, top speed, cruise control, and the numbers for the speedometer.

::Vehicle armoured{}, powered{}, tuned{}, cruising{};
ULONGLONG armourDue = 0;
int tunedOption = 0;
float cruiseSpeed = 0.f;
constexpr float enginePowers[] = {1.f, 1.5f, 2.f, 3.f, 5.f, 10.f};
constexpr float topSpeeds[] = {0.f, 25.f, 50.f, 100.f, 200.f}; // percent on top
void setArmour(::Vehicle v, bool on) {
    ENTITY::SET_ENTITY_INVINCIBLE(v, BOOL{on});
    VEHICLE::SET_VEHICLE_CAN_BE_VISIBLY_DAMAGED(v, BOOL{!on});
    VEHICLE::SET_VEHICLE_CAN_BREAK(v, BOOL{!on});
    VEHICLE::SET_VEHICLE_TYRES_CAN_BURST(v, BOOL{!on});
}
void tickVehicleFeatures(Ped p) {
    ::Vehicle v = p.valid() ? drivenBy(p) : ::Vehicle{};
    if (!alive(v)) v = {};
    // A vehicle you leave gets its own values back.
    if (armoured.valid() && (!activeOptions[VehicleArmour] || armoured != v)) {
        if (alive(armoured)) setArmour(armoured, false);
        armoured = {};
    }
    if (activeOptions[VehicleArmour] && v.valid() && (armoured != v || GetTickCount64() >= armourDue)) {
        armourDue = GetTickCount64() + 1000;
        setArmour(v, true);
        armoured = v;
    }
    const int power = activeOptions[EnginePower], speed = activeOptions[TopSpeed];
    if (powered.valid() && (!power || powered != v)) {
        if (alive(powered)) VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(powered, 0.f);
        powered = {};
    }
    if (power && v.valid()) {
        VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(v, enginePowers[power] - 1.f); // lasts one frame
        powered = v;
    }
    if (tuned.valid() && (!speed || tuned != v)) {
        if (alive(tuned)) VEHICLE::MODIFY_VEHICLE_TOP_SPEED(tuned, 0.f);
        tuned = {};
        tunedOption = 0;
    }
    if (speed && v.valid() && (tuned != v || tunedOption != speed)) {
        VEHICLE::MODIFY_VEHICLE_TOP_SPEED(v, topSpeeds[speed]);
        tuned = v;
        tunedOption = speed;
    }
}
int startCruise(Ped p) {
    const ::Vehicle v = drivenBy(p);
    if (!alive(v) || VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, -1) != p) return -2;
    const Vector3 along = ENTITY::GET_ENTITY_SPEED_VECTOR(v, TRUE);
    if (!finitePosition(along) || along.y < 3.f) return drive_first;
    cruising = v;
    cruiseSpeed = along.y;
    return 1;
}
void tickCruise(Ped p) {
    if (!activeOptions[Cruise]) { cruising = {}; return; }
    const auto stop = [] { cruising = {}; cruiseSpeed = 0.f; activeOptions[Cruise] = 0; };
    if (!p.valid() || !alive(cruising) || drivenBy(p) != cruising) return stop();
    const uint8_t triggers = gameFocused() ? padTriggersRaw() : uint8_t{0};
    const bool brake = keyHeld('S') || keyHeld(VK_SPACE) || (triggers & 1) ||
        (gameFocused() && PAD::IS_CONTROL_PRESSED(0, gameHash("INPUT_VEH_BRAKE")));
    if (brake) return stop();
    const Vector3 along = ENTITY::GET_ENTITY_SPEED_VECTOR(cruising, TRUE);
    // A crash or a wall: nothing to hold any more.
    if (!finitePosition(along) || along.y < cruiseSpeed * .35f) return stop();
    if (along.y > cruiseSpeed + .5f) { cruiseSpeed = along.y; return; } // you pressed the gas: the new speed counts
    if (along.y < cruiseSpeed - .15f && VEHICLE::IS_VEHICLE_ON_ALL_WHEELS(cruising))
        VEHICLE::SET_VEHICLE_FORWARD_SPEED(cruising, cruiseSpeed, FALSE);
}
void releaseVehicleFeatures() {
    if (alive(armoured)) setArmour(armoured, false);
    if (alive(powered)) VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(powered, 0.f);
    if (alive(tuned)) VEHICLE::MODIFY_VEHICLE_TOP_SPEED(tuned, 0.f);
    armoured = powered = tuned = cruising = {};
    tunedOption = 0;
}

// ---- speedometer and trip computer ------------------------------------------------------------------
// Read by the menu: speed, top speed so far, average (m/s), distance (m), driving time (s), fuel 0..1 or -1, cruise
// speed or 0, engine health 0..1 or -1.
struct Telemetry { float speed = 0, peak = 0, average = 0, metres = 0, seconds = 0, fuel = -1, cruise = 0, engine = -1; };
std::mutex telemetryMutex;
Telemetry telemetry;
std::atomic<ULONGLONG> telemetryAt{0};
std::atomic<bool> telemetryWanted{false};
void tickTelemetry(Ped p) {
    static ::Vehicle car{};
    static Clock_ clock;
    static Telemetry now;
    static ULONGLONG slow = 0;
    if (!telemetryWanted || !p.valid()) { telemetryAt = 0; return; }
    const ::Vehicle v = drivenBy(p);
    if (!alive(v)) { telemetryAt = 0; clock = {}; return; }
    if (v != car) { car = v; now = {}; clock = {}; slow = 0; }
    const float dt = clock.step(1.f), speed = ENTITY::GET_ENTITY_SPEED(v);
    if (!std::isfinite(speed) || speed < 0.f || speed > 500.f) return;
    now.speed += (speed - now.speed) * (dt > 0.f ? 1.f - std::exp(-dt / .12f) : 1.f);
    now.peak = (std::max)(now.peak, speed);
    now.metres += speed * dt;
    if (speed > .5f) now.seconds += dt;
    now.average = now.seconds > 1.f ? now.metres / now.seconds : speed;
    now.cruise = activeOptions[Cruise] ? cruiseSpeed : 0.f;
    if (GetTickCount64() >= slow) {
        slow = GetTickCount64() + 500;
        constexpr uint64_t fuelNative = 0x9D3825FF88C2ACF0ull;
        now.fuel = -1.f;
        if (nativeExists(fuelNative)) {
            alignas(16) float capacity = 0.f;
            alignas(16) float level = -1.f;
            vh::invoke<void>(fuelNative, v, reinterpret_cast<Any>(&capacity), reinterpret_cast<Any>(&level));
            if (std::isfinite(level) && std::isfinite(capacity) && level >= 0.f && capacity > 0.f)
                now.fuel = std::clamp(level / capacity, 0.f, 1.f);
        }
        const float engine = VEHICLE::GET_VEHICLE_ENGINE_HEALTH(v);
        now.engine = std::isfinite(engine) ? std::clamp(engine <= 1.05f ? engine : engine / 1000.f, 0.f, 1.f) : -1.f;
    }
    std::lock_guard<std::mutex> lock(telemetryMutex);
    telemetry = now;
    telemetryAt = GetTickCount64();
}
