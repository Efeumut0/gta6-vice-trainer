// Playing as another character: a ped of the chosen model is made beside the player (VI_CREATE_PED_ASYNC through
// spawnPed) and the player is moved into it with CHANGE_PLAYER_TO_PED (_0x0AB768C90340657C: player, ped, three
// flags). The ped the player was is kept, so "back" moves into it again and removes the made ped. The other lead is
// VI_GET_SECONDARY_PLAYER_PED. On foot only, never during a character switch, a fade or a cutscene; the model gets
// 5 seconds to load. Runs on the PlayerVitals script fiber (spawnPed waits frames there).
namespace player_model {

constexpr uint64_t kChangePlayerToPed = 0x0AB768C90340657Cull;
constexpr uint64_t kGetPlayerIndex = 0x26A8372BB81C7A4Full;
constexpr uint64_t kIsSwitchInProgress = 0xAD6886E212DF34E0ull;
constexpr uint64_t kCharacterIsSwitching = 0xDDDB538E4C474272ull;
constexpr uint64_t kIsScreenFadedOut = 0x20D007B80AB8D37Full;
constexpr uint64_t kIsCutscenePlaying = 0x5729033625EDA6F2ull;
constexpr uint64_t kIsPedInAnyVehicle = 0xE2DA35F466854298ull;
constexpr uint64_t kIsModelAPed = 0x292E82253C0F6216ull;
constexpr uint64_t kRequestModel = 0x9DB903CF05D701C5ull;
constexpr uint64_t kHasModelLoaded = 0x622A2E49ED7C4747ull;
constexpr uint64_t kSetModelAsNoLongerNeeded = 0xD742B065B5269106ull;
constexpr uint64_t kSetEntityAsMissionEntity = 0xF7D1A79123E63D77ull;
constexpr uint64_t kDeletePed = 0x066C9A3A33F10EBFull;
constexpr uint64_t kReadyToRender = 0x273014C35F437051ull;
constexpr uint64_t kDoesEntityExist = 0xD1F0E9882BD42914ull;
constexpr uint64_t kSecondaryPlayerPed = 0xDA47D31E9BE29968ull;

// Special requests; anything else is a ped model key.
constexpr uint64_t kBack = 0;
constexpr uint64_t kPartner = 1;
constexpr ULONGLONG kLoadTimeoutMs = 5000;

enum Status : int {
    Swapped = 1,
    Returned = 2,
    NotReady = -1,
    Busy = -2,
    InVehicle = -3,
    LoadTimeout = -4,
    NotAPed = -5,
    SpawnFailed = -6,
    ChangeFailed = -7,
    NoTarget = -8,
    AlreadyYourself = -9,
    Unavailable = -10,
};

std::mutex mutex;
bool queued = false;
uint64_t queuedKey = 0;
std::atomic<int> outcome{0};
std::atomic<bool> working{false};
std::atomic<uint64_t> currentModel{0};  // the model of a ped made for the player, 0 when the player is not in one
std::atomic<int> swapped{0};            // 1 while the player is in another ped than their own

Ped own{};       // the ped the player was before the first swap
Ped made{};      // the ped made for the player to play as, if any
uint64_t loading = 0;
ULONGLONG loadingSince = 0;

bool exists(Ped p) { return p.valid() && vh::invoke<BOOL>(kDoesEntityExist, p); }

bool natives_present() {
    for (uint64_t id : {kChangePlayerToPed, kGetPlayerIndex, kRequestModel, kHasModelLoaded, kDoesEntityExist,
                        kDeletePed, kSetEntityAsMissionEntity})
        if (!nativeExists(id)) return false;
    return true;
}

bool flag(uint64_t id) { return nativeExists(id) && vh::invoke<BOOL>(id); }

int blocked(Ped me) {
    if (flag(kIsSwitchInProgress) || flag(kCharacterIsSwitching) || flag(kIsScreenFadedOut) || flag(kIsCutscenePlaying))
        return Busy;
    if (nativeExists(kIsPedInAnyVehicle) && vh::invoke<BOOL>(kIsPedInAnyVehicle, me, BOOL{FALSE}, BOOL{FALSE}, BOOL{FALSE}))
        return InVehicle;
    return 0;
}

void remove(Ped& p) {
    if (exists(p)) {
        vh::invoke<void>(kSetEntityAsMissionEntity, p, BOOL{TRUE}, BOOL{TRUE});
        Ped copy = p;
        vh::invoke<void>(kDeletePed, &copy);
    }
    p = {};
}

// Moves the player into `p`; true when PLAYER_PED_ID is `p` afterwards.
bool become(Ped p) {
    // A ped still loading its look, or moved in the same frame, crashed the game: give it time first (Riptide).
    for (int i = 0; i < 40 && exists(p) && nativeExists(kReadyToRender) && !vh::invoke<BOOL>(kReadyToRender, p); ++i) WAIT(50);
    WAIT(300);
    if (!exists(p)) return false;
    const int player = vh::invoke<int>(kGetPlayerIndex);
    vh::invoke<BOOL>(kChangePlayerToPed, player, p, BOOL{FALSE}, BOOL{FALSE}, BOOL{FALSE});
    for (int i = 0; i < 40 && PLAYER::PLAYER_PED_ID() != p; ++i) WAIT(50);
    return PLAYER::PLAYER_PED_ID() == p;
}

void done(int status) {
    if (loading && nativeExists(kSetModelAsNoLongerNeeded)) vh::invoke<void>(kSetModelAsNoLongerNeeded, loading);
    loading = 0;
    loadingSince = 0;
    working.store(false);
    outcome.store(status);
    char line[96];
    std::snprintf(line, sizeof(line), "Player model: status %d", status);
    logLine(line);
}

// After the player moved from `me` into `now`: keeps `me` as their own the first time and removes a ped made earlier
// that they just left.
void moved(Ped me, Ped now, bool madeNow, uint64_t model) {
    if (!own.valid()) own = me;
    if (made.valid() && made != now) remove(made);
    made = madeNow ? now : Ped{};
    currentModel.store(madeNow ? model : 0);
    swapped.store(now != own ? 1 : 0);
}

void start(Ped me, uint64_t key) {
    if (!natives_present()) return done(Unavailable);
    if (const int why = blocked(me)) return done(why);
    if (key == kBack) {
        if (!own.valid() || me == own) {
            own = {};
            return done(AlreadyYourself);
        }
        if (!exists(own)) {
            own = {};
            swapped.store(0);
            return done(NoTarget);
        }
        if (!become(own)) return done(ChangeFailed);
        remove(made);
        own = {};
        currentModel.store(0);
        swapped.store(0);
        return done(Returned);
    }
    if (key == kPartner) {
        if (!nativeExists(kSecondaryPlayerPed)) return done(Unavailable);
        const Ped other = vh::invoke<Entity>(kSecondaryPlayerPed);
        if (!exists(other) || other == me) return done(NoTarget);
        if (!become(other)) return done(ChangeFailed);
        moved(me, other, false, 0);
        if (other == own) own = {};
        return done(Swapped);
    }
    if (nativeExists(kIsModelAPed) && !vh::invoke<BOOL>(kIsModelAPed, key)) return done(NotAPed);
    loading = key;
    loadingSince = GetTickCount64();
    vh::invoke<void>(kRequestModel, key, BOOL{TRUE});
}

void finishLoad(Ped me) {
    if (!vh::invoke<BOOL>(kHasModelLoaded, loading)) {
        if (GetTickCount64() - loadingSince >= kLoadTimeoutMs) done(LoadTimeout);
        return;
    }
    if (const int why = blocked(me)) return done(why);
    const Vector3 side = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me, {1.5f, 0.f, 0.f, 0.f});
    const float heading = ENTITY::GET_ENTITY_HEADING(me);
    if (!std::isfinite(side.x) || !std::isfinite(side.y) || !std::isfinite(side.z) || !std::isfinite(heading))
        return done(NotReady);
    Ped ped{};
    if (!spawnPed(loading, side, heading, &ped) || !exists(ped)) return done(SpawnFailed);
    // spawnPed waits frames: the player may have changed meanwhile.
    if (PLAYER::PLAYER_PED_ID() != me) {
        remove(ped);
        return done(NotReady);
    }
    if (!become(ped)) {
        remove(ped);
        return done(ChangeFailed);
    }
    moved(me, ped, true, loading);
    done(Swapped);
}

void tick(Ped me) {
    uint64_t key = 0;
    bool take = false;
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (queued && !loading) {
            take = true;
            key = queuedKey;
            queued = false;
        }
    }
    if (own.valid() && me == own) {
        // Back in their own ped some other way (a story switch, a death): nothing to return to, and the ped made
        // for them is left behind.
        remove(made);
        own = {};
        currentModel.store(0);
        swapped.store(0);
    }
    if (take) {
        if (!me.valid()) return done(NotReady);
        start(me, key);
        return;
    }
    if (loading) {
        if (!me.valid()) return done(NotReady);
        finishLoad(me);
    }
}

}  // namespace player_model

// Queues playing as a ped model (a 64-bit model key), the other lead (1), or yourself again (0); 1 when queued.
// playerModelResult reports the outcome once (player_model::Status), then reads 0.
extern "C" __declspec(dllexport) int playerModelSwap(uint64_t key) {
    using namespace player_model;
    if (!ready.load() || working.load()) return 0;
    std::lock_guard<std::mutex> lock(mutex);
    if (queued) return 0;
    queued = true;
    queuedKey = key;
    working.store(true);
    outcome.store(0);
    return 1;
}
extern "C" __declspec(dllexport) int playerModelResult() { return player_model::outcome.exchange(0); }
// 1 while the player is in another ped than their own; *model gets the made ped's model key (0 for the other lead).
extern "C" __declspec(dllexport) int playerModelState(uint64_t* model) {
    if (model) *model = player_model::currentModel.load();
    return player_model::swapped.load() | (player_model::working.load() ? 2 : 0);
}
