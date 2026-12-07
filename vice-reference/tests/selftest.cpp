// Offline checks, no game code runs:
//   selftest.exe                                   the console's argument parser and the name table
//   selftest.exe <path>\game_scarlett_master.exe   also the native scan against a game dump (maps
//                                                  the exe as an image, binds natives by id as in game)
#include "../src/core.cpp"

namespace {

int g_failed;

void expect(bool ok, const char* what) {
    printf("%s %s\n", ok ? "pass" : "FAIL", what);
    if (!ok) g_failed++;
}

uint64_t f32(float f) {
    uint32_t b;
    memcpy(&b, &f, 4);
    return b;
}

void parserTests() {
    indexTable();
    auto look = [](const std::string& w, char t, uint64_t out[2]) {
        if (w == "me" && t == 'e') return out[0] = 1, out[1] = 2, true;
        if (w == "$1") return out[0] = 7, out[1] = 8, true;
        return false;
    };
    auto cells = [&](const char* params, const char* line, std::vector<uint64_t> want) {
        std::vector<uint64_t> got;
        std::string err;
        bool ok = consoleArgs(params, consoleTokens(line), 1, look, got, err) && got == want;
        expect(ok, line);
    };
    auto fails = [&](const char* params, const char* line) {
        std::vector<uint64_t> got;
        std::string err;
        bool failed = !consoleArgs(params, consoleTokens(line), 1, look, got, err) && !err.empty();
        expect(failed, (std::string(line) + " is refused: " + err).c_str());
    };
    cells("iii", "SET_CLOCK_TIME 12 0 0", {12, 0, 0});
    cells("iii", "SET_CLOCK_TIME(12, 0, 0)", {12, 0, 0});
    cells("i", "X -1", {0xFFFFFFFFull});
    cells("h", "X \"adder\"", {0xB779A091ull});
    cells("h", "X 0xB779A091", {0xB779A091ull});
    cells("h", "X 0x6B13B6B43F959856", {0x6B13B6B43F959856ull});  // a 64-bit model key stays whole
    cells("i", "X 0x6B13B6B43F959856", {0x3F959856ull});
    cells("f", "X 1.5", {f32(1.5f)});
    cells("f", "X 2", {f32(2.f)});
    cells("eb", "X me false", {1, 2, 0});
    cells("eb", "X 0 on", {0, 0, 1});
    cells("e", "X 1f:2a", {0x1f, 0x2a});
    cells("vf", "X 1 2 3 4", {f32(1.f) | f32(2.f) << 32, f32(3.f), f32(4.f)});
    cells("vf", "X $1 2", {7, 8, f32(2.f)});
    cells("a", "X 0x7FFFFFFFFFFFFFFF", {0x7FFFFFFFFFFFFFFFull});
    cells("a", "X 1.5f", {f32(1.5f)});
    fails("ii", "X 1");
    fails("i", "X 1 2");
    fails("f", "X abc");
    fails("v", "X 1 2");
    fails("e", "X somebody");
    uint64_t c[3] = {5, 1, 0xFFFFFFFF};
    expect(formatCells("ibi", c, 3) == "5, true, -1", "formatCells ibi");
    uint64_t key = 0x6B13B6B43F959856ull;
    expect(formatCells("h", &key, 1) == "0x6B13B6B43F959856", "formatCells shows a 64-bit model key whole");
    expect(formatCells("i", c, 3) == "5, 1, 0xFFFFFFFF", "formatCells: cells that don't fit the types show raw");
    auto n = nativeByName("SET_ENTITY_COORDS");
    expect(n && n->id == 0xF9F5FD94F97BC258ull && std::string(n->params) == "evbbbbf", "name table: SET_ENTITY_COORDS");
    expect(cellsOf("v") == 2 && cellsOf("") == 0 && cellsOf("c4") == 4 && cellsOf("i") == 1, "cellsOf");
}

__declspec(noinline) void fakeNative(NativeContext* c) { c->ret[0] = c->args[0] + 1; }

// The tracer's thunk and hook on a stand-in handler: counts, dedups, skips our own calls.
void tracerTests() {
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    g_dir = std::wstring(tmp) + L"vh-tracetest";
    CreateDirectoryW(g_dir.c_str(), nullptr);
    std::wstring log = g_dir + L"\\ViceTrace.log";
    DeleteFileW(log.c_str());
    MH_Initialize();
    g_natives[0x1111] = reinterpret_cast<void*>(&fakeNative);
    expect(traceNatives("0x1111").find("tracing 1 natives") == 0, "trace a native by id");
    void (*volatile call)(NativeContext*) = &fakeNative;
    auto run = [&](uint64_t arg) {
        uint64_t args[1] = {arg}, ret[4] = {};
        NativeContext c{args, ret, 1, 1};
        call(&c);
        return ret[0];
    };
    expect(run(41) == 42 && run(41) == 42 && run(7) == 8, "traced handler still works");
    t_ours = true;
    run(99);
    t_ours = false;
    expect(traceStop().find("stopped tracing 1") == 0, "untrace");
    expect(run(5) == 6, "handler works after untrace");
    std::string text;
    if (FILE* f = _wfopen(log.c_str(), L"r")) {
        char b[512];
        while (fgets(b, sizeof(b), f)) text += b;
        fclose(f);
    }
    auto count = [&](const char* s) {
        size_t n = 0;
        for (size_t at = text.find(s); at != std::string::npos; at = text.find(s, at + 1)) n++;
        return n;
    };
    expect(count("_0x0000000000001111(41) -> 42") == 1, "a call is logged once with its argument and result");
    expect(count("_0x0000000000001111(7) -> 8") == 1, "a different call is logged");
    expect(count("(99)") == 0 && count("(5)") == 0, "our own calls and calls after untrace are not logged");
    expect(count("called 3 times") == 1, "the total counts the game's calls only");
    g_natives.erase(0x1111);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    parserTests();
    tracerTests();
    if (argc >= 2) {
        g_base = reinterpret_cast<uint8_t*>(LoadLibraryExW(argv[1], nullptr, LOAD_LIBRARY_AS_IMAGE_RESOURCE)) - 2;
        if (reinterpret_cast<uintptr_t>(g_base) < 0x1000) { fprintf(stderr, "cannot map %ls\n", argv[1]); return 2; }
        size_t n = scanNatives();
        expect(ntOf(g_base)->FileHeader.TimeDateStamp == kKnownBuild, "supported title build");
        expect(nativeExists(0x92E8F3C3EA28A89Full), "maximum health");
        expect(nativeExists(0x742054EA53D89812ull), "restore health");
        expect(nativeExists(0x158C3F087DC97878ull), "read current health");
        expect(nativeExists(0x76405DE098A97F2Full), "restore stamina");
        expect(nativeExists(0x71D163DA92244226ull), "AUDIO::SKIP_RADIO_FORWARD");
        expect(nativeExists(0x6F049A061F21BC2Dull), "CAM::STOP_GAMEPLAY_CAM_SHAKING");
        expect(nativeExists(0x3D4E6E6637D30DF7ull), "CLOCK::GET_CLOCK_HOURS");
        expect(nativeExists(0x47DC2440B1E9DDCEull), "CLOCK::GET_CLOCK_MINUTES");
        expect(nativeExists(0x6D40C881B2E5A6F3ull), "CLOCK::PAUSE_CLOCK");
        expect(nativeExists(0x04D21127C5AD3A60ull), "CLOCK::SET_CLOCK_TIME");
        expect(nativeExists(0x6C660BB25792A0F9ull), "ENTITY::GET_ENTITY_COORDS");
        expect(nativeExists(0xA44F6468DBED263Full), "ENTITY::GET_ENTITY_FORWARD_VECTOR");
        expect(nativeExists(0x3CD34B701F635079ull), "ENTITY::GET_ENTITY_ROTATION");
        expect(nativeExists(0x5ACC207E04945AEFull), "ENTITY::GET_ENTITY_SPEED");
        expect(nativeExists(0x4F1ED7B7E7660CD7ull), "ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS");
        expect(nativeExists(0xF9F5FD94F97BC258ull), "ENTITY::SET_ENTITY_COORDS");
        expect(nativeExists(0x0121BBE16337CEB2ull), "ENTITY::SET_ENTITY_ROTATION");
        expect(nativeExists(0x91692E90E3664484ull), "ENTITY::SET_ENTITY_VELOCITY");
        expect(nativeExists(0x29CB6E04F1C0B50Dull), "GRAPHICS::CLEAR_TIMECYCLE_MODIFIER");
        expect(nativeExists(0xECE1B51627A201A3ull), "MISC::CLEAR_WEATHER_TYPE_PERSIST");
        expect(nativeExists(0x469B4D7149A5CD26ull), "MISC::SET_GRAVITY_LEVEL");
        expect(nativeExists(0xAF7AB7A9697D509Full), "MISC::SET_TIME_SCALE");
        expect(nativeExists(0x01F6A4A5A6E8B0E5ull), "MISC::SET_WEATHER_TYPE");
        expect(nativeExists(0xE5D157829F6B52FEull), "PED::GET_VEHICLE_PED_IS_USING");
        expect(nativeExists(0xFF5F4068312543A6ull), "PED::IS_PED_JUMPING");
        expect(nativeExists(0x20E10293D13ADD21ull), "PED::SET_PED_DENSITY_MULTIPLIER_THIS_FRAME");
        expect(nativeExists(0x61E3F9C208A4F29Dull), "PED::SET_PED_INTO_VEHICLE");
        expect(nativeExists(0x5AF5C62EF7A407F0ull), "PED::SET_PED_MOVE_RATE_OVERRIDE");
        expect(nativeExists(0x5E3FC76785AA9EBCull), "PED::SET_SCENARIO_PED_DENSITY_MULTIPLIER_THIS_FRAME");
        expect(nativeExists(0x9B2B5774602469A3ull), "PED::VI_GET_PED_VITAL_MAX");
        expect(nativeExists(0xC3357AF4A6E5DEC9ull), "PED::VI_SET_PED_VITAL");
        expect(nativeExists(0x6D738559B1B46693ull), "PLAYER::CLEAR_PLAYER_WANTED_LEVEL");
        expect(nativeExists(0xD0E214F52A3E6759ull), "PLAYER::SET_ALL_RANDOM_PEDS_FLEE_THIS_FRAME");
        expect(nativeExists(0xDA47D31E9BE29968ull), "PLAYER::VI_GET_SECONDARY_PLAYER_PED");
        expect(nativeExists(0x88C97E5E37D82C5Full), "PLAYER::VI_RAISE_PLAYER_WANTED_LEVEL");
        expect(nativeExists(0xC9BAE7E4AD0BA2FCull), "VEHICLE::GET_CLOSEST_VEHICLE");
        expect(nativeExists(0xC729E2B501205689ull), "VEHICLE::SET_PARKED_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME");
        expect(nativeExists(0x6F1E15F3E06E2BBBull), "VEHICLE::SET_RANDOM_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME");
        expect(nativeExists(0x0D73985FAA33551Bull), "VEHICLE::SET_VEHICLE_BODY_HEALTH");
        expect(nativeExists(0x03D84ECC9F9C8B14ull), "VEHICLE::SET_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME");
        expect(nativeExists(0x116EA2F58A73CB9Full), "VEHICLE::SET_VEHICLE_DIRT_LEVEL");
        expect(nativeExists(0xF8A2AA2669087595ull), "VEHICLE::SET_VEHICLE_DOORS_LOCKED");
        expect(nativeExists(0xA4EE0DA55B00329Bull), "VEHICLE::SET_VEHICLE_DOORS_SHUT");
        expect(nativeExists(0x5B98DBEDAAF31C6Dull), "VEHICLE::SET_VEHICLE_DOOR_OPEN");
        expect(nativeExists(0x74B9AB107423A466ull), "VEHICLE::SET_VEHICLE_ENGINE_HEALTH");
        expect(nativeExists(0x3465D18749B305EBull), "VEHICLE::SET_VEHICLE_ENGINE_ON");
        expect(nativeExists(0x562E51A9867EED7Dull), "VEHICLE::SET_VEHICLE_FIXED");
        expect(nativeExists(0x60ED09180606D50Bull), "VEHICLE::SET_VEHICLE_FORWARD_SPEED");
        expect(nativeExists(0x6AD351829D60F5F1ull), "VEHICLE::SET_VEHICLE_LIGHTS");
        expect(nativeExists(0x1C4136B3954D6E71ull), "VEHICLE::SET_VEHICLE_PETROL_TANK_HEALTH");
        expect(nativeExists(0xE96DF8FD94B93678ull), "VEHICLE::SET_VEHICLE_TYRE_FIXED");
        expect(nativeExists(0x338DA2FB7665FB50ull), "WEAPON::_GIVE_WEAPON_COLLECTION_TO_PED");
        expect(nativeExists(0x8A0D044446E8FB87ull), "VI_GET_PED_VITAL");
        expect(nativeExists(0xD1F0E9882BD42914ull), "DOES_ENTITY_EXIST");
        expect(nativeExists(0x53E25C7ADC65CCAEull), "SET_ENTITY_COORDS_NO_OFFSET");
        expect(nativeExists(0x4358CD16B414BD51ull), "GET_PREV_WEATHER_TYPE_HASH_NAME");
        expect(nativeExists(0x09D5557CAEFDE2C9ull), "GET_NEXT_WEATHER_TYPE_HASH_NAME");
        expect(nativeExists(0xF6740262543ACD06ull), "GET_PLAYER_WANTED_LEVEL");
        expect(nativeExists(0x81CC3E91BDEEC47Aull), "GET_VEHICLE_BODY_HEALTH");
        expect(nativeExists(0xBC4DDF7E6F240053ull), "GET_VEHICLE_ENGINE_HEALTH");
        expect(nativeExists(0xAE9F3C41A9C67419ull), "GET_ENTITY_UPRIGHT_VALUE");
        expect(nativeExists(0x0F1DF8CF8EFCEE52ull),"activate vehicle physics");
        expect(nativeExists(0x49EC11AA34BD501Dull),"maximum stamina");
        expect(nativeExists(0x76C5574A88A5E358ull),"current stamina");
        auto rva = [](uint64_t id) {
            auto it = g_natives.find(id);
            return it == g_natives.end() ? 0ull : static_cast<unsigned long long>(static_cast<uint8_t*>(it->second) - g_base);
        };
        printf("build %u, natives %zu, PLAYER_PED_ID +0x%llX, GET_FRAME_COUNT +0x%llX\n",
               ntOf(g_base)->FileHeader.TimeDateStamp, n, rva(kPlayerPedId), rva(kGetFrameCount));
        expect(n == 6820 && rva(kPlayerPedId) == 0x4504480 && rva(kGetFrameCount) == 0x3E85700 &&
                   rva(0xF9F5FD94F97BC258ull) == 0x3C13760,  // SET_ENTITY_COORDS
               "native scan");
    }
    printf(g_failed ? "FAIL (%d)\n" : "PASS\n", g_failed);
    return g_failed ? 1 : 0;
}
