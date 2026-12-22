// Police: ignored, stars and heat cleared, six stars.

constexpr uint64_t policeIgnoreNative = 0x3CDC5451252F7504ull;
Ped ignoredPed{};
ULONGLONG ignoreDue = 0;
// The call takes the player's index on some builds and the ped on others; the wrong form does nothing (Riptide).
void setPoliceIgnore(Ped p, bool on) {
    vh::invoke<void>(policeIgnoreNative, p, BOOL{on});
    vh::invoke<void>(policeIgnoreNative, PLAYER::GET_PLAYER_INDEX(), BOOL{on});
}
void tickPoliceIgnore(Ped p) {
    const bool on = activeOptions[PoliceIgnore] != 0;
    if (ignoredPed.valid() && (!on || ignoredPed != p)) {
        setPoliceIgnore(ignoredPed, false);
        ignoredPed = {};
    }
    if (!on || !p.valid() || GetTickCount64() < ignoreDue) return;
    ignoreDue = GetTickCount64() + 500;
    setPoliceIgnore(p, true);
    ignoredPed = p;
    // Officers already fighting you are told to stop.
    const Hash cop = gameHash("COP");
    for (const Entity& q : lookAround(p, 120.f).peds) {
        if (!PED::IS_PED_IN_COMBAT(q, p) || PED::GET_PED_RELATIONSHIP_GROUP_HASH(q) != cop) continue;
        PED::_REMOVE_TARGET(q, p);
        TASK::CLEAR_PED_TASKS(q, FALSE, FALSE);
    }
}

// Six stars need the game's cap raised first; any lower level puts the usual cap of five back.
bool sixCap = false;
void setStarCap(bool six) {
    if (six == sixCap) return;
    sixCap = six;
    PLAYER::SET_MAX_WANTED_LEVEL(six ? 6 : 5);
    if (six) PLAYER::_SET_MAX_WANTED_LEVEL_2(20000);
}

// ---- heat: what the police know after the stars are gone (Gamen0ut's research in Kerosene, #62) ----
// Each search area is a police record in the game's memory with no fixed address: a tier hash followed by a tag at
// +0xD0. A read-only search below 8 GB runs on its own thread; the writes happen on the script fiber, each one a
// compare-and-swap of the value just checked.
namespace heat {
constexpr uint32_t tiers[] = {0xDCE6E966u, 0xB846A9F9u, 0x79899614u, 0x622EEB4Eu, 0x5D81EFFBu, 0x9326A70Cu};
constexpr uint32_t tierTag = 0x6B1418B5u;
constexpr size_t tierAt = 0xD0, chunkSize = 0x10000, maxRecords = 32;
constexpr uintptr_t scanFrom = 0x10000, scanTo = 0x200000000ull;
std::mutex mutex;
std::vector<uintptr_t> found;
std::atomic<bool> running{false}, stop{false};
bool wanted = false;

bool isTier(uint32_t v) { return std::find(std::begin(tiers), std::end(tiers), v) != std::end(tiers); }
bool isRecord(uintptr_t at, uint32_t& tier) {
    uint32_t head[2]{}, pair[2]{}, tag[2]{};
    if (!readBytes(at, head, 8) || !readBytes(at + 0xC0, pair, 8) || !readBytes(at + tierAt, tag, 8)) return false;
    tier = tag[0];
    return head[1] == 1 && head[0] && head[0] <= 255 && pair[1] && pair[1] <= pair[0] && pair[0] <= 255 &&
        tag[1] == tierTag && isTier(tag[0]);
}
int scanChunk(uintptr_t at, size_t size, uint32_t* hits, int most) {
    int n = 0;
    __try {
        const auto* words = reinterpret_cast<const uint32_t*>(at);
        for (size_t i = 0; i + 1 < size / 4 && n < most; i += 2)
            if (words[i + 1] == tierTag && isTier(words[i])) hits[n++] = static_cast<uint32_t>(i * 4);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    return n;
}
bool swapTier(uintptr_t at, uint32_t was) {
    __try {
        return static_cast<uint32_t>(InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(at), 0, static_cast<LONG>(was))) == was;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// Only pages the game is using are read: touching the others would grow its memory by gigabytes.
void search() {
    constexpr size_t page = 0x1000, batch = 512;
    std::vector<PSAPI_WORKING_SET_EX_INFORMATION> set(batch);
    size_t total = 0;
    for (uintptr_t at = scanFrom; at < scanTo && !stop && total < maxRecords;) {
        MEMORY_BASIC_INFORMATION region{};
        if (!VirtualQuery(reinterpret_cast<const void*>(at), &region, sizeof(region))) break;
        const uintptr_t end = reinterpret_cast<uintptr_t>(region.BaseAddress) + region.RegionSize;
        if (end <= at) break;
        const bool usable = region.State == MEM_COMMIT && region.Type == MEM_PRIVATE &&
            (region.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE)) &&
            !(region.Protect & (PAGE_GUARD | PAGE_NOACCESS | PAGE_WRITECOMBINE | PAGE_NOCACHE));
        for (uintptr_t p = at; usable && p < (std::min)(end, scanTo) && !stop;) {
            const size_t pages = (std::min)(batch, static_cast<size_t>(((std::min)(end, scanTo) - p + page - 1) / page));
            for (size_t i = 0; i < pages; ++i) set[i] = {reinterpret_cast<void*>(p + i * page), {}};
            const bool known = K32QueryWorkingSetEx(GetCurrentProcess(), set.data(), static_cast<DWORD>(pages * sizeof(set[0])));
            for (size_t i = 0; known && i < pages && !stop;) {
                size_t j = i;
                while (j < pages && set[j].VirtualAttributes.Valid && (j - i) * page < chunkSize) ++j;
                if (j == i) { ++i; continue; }
                uint32_t hits[16];
                const int n = scanChunk(p + i * page, (j - i) * page, hits, 16);
                for (int k = 0; k < n; ++k) {
                    const uintptr_t record = p + i * page + hits[k] - tierAt;
                    uint32_t tier = 0;
                    if (hits[k] + i * page + p < scanFrom + tierAt || !isRecord(record, tier)) continue;
                    std::lock_guard<std::mutex> lock(mutex);
                    found.push_back(record);
                    ++total;
                }
                i = j;
            }
            p += pages * page;
        }
        at = end;
    }
}
DWORD WINAPI worker(LPVOID module) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    search();
    running = false;
    FreeLibraryAndExitThread(static_cast<HMODULE>(module), 0);
}
int start() {
    if (running) return search_running;
    HMODULE self = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&worker), &self)) return -6;
    { std::lock_guard<std::mutex> lock(mutex); found.clear(); }
    stop = false;
    running = true;
    if (HANDLE thread = CreateThread(nullptr, 0, worker, self, 0, nullptr)) { CloseHandle(thread); return 1; }
    running = false;
    FreeLibrary(self);
    return -6;
}
// Records cleared since the last call.
int clearFound() {
    std::vector<uintptr_t> take;
    { std::lock_guard<std::mutex> lock(mutex); take.swap(found); }
    int cleared = 0;
    for (const uintptr_t record : take) {
        uint32_t tier = 0;
        if (isRecord(record, tier) && swapTier(record + tierAt, tier)) ++cleared;
    }
    return cleared;
}
}

struct PoliceJob {
    enum Step { Idle, Hold, Watch, Heat } step = Idle;
    Id id = ClearHeat;
    Ped ped{};
    int cap = 5, round = 0, cleared = 0;
    ULONGLONG until = 0;
} policeJob;
void holdStars(Ped p) {
    PLAYER::SET_MAX_WANTED_LEVEL(0);
    PLAYER::_SET_DISABLE_PLAYER_WANTED_LEVEL(p, TRUE);
    PLAYER::CLEAR_PLAYER_WANTED_LEVEL(p);
    policeJob.step = PoliceJob::Hold;
    policeJob.until = GetTickCount64() + 1000;
}
void letStarsGo() {
    if (policeJob.step != PoliceJob::Hold) return;
    // A cap of 0 is the Never wanted mode's own: it stays.
    if (policeJob.cap > 0) {
        PLAYER::_SET_DISABLE_PLAYER_WANTED_LEVEL(policeJob.ped, FALSE);
        PLAYER::SET_MAX_WANTED_LEVEL((std::min)(policeJob.cap, 5));
    }
}
int startPoliceJob(Id id, Ped p) {
    // Clearing the stars clears the heat too: it takes over a heat search that is still going.
    if (id == ClearWanted && policeJob.step == PoliceJob::Heat && policeJob.id == ClearHeat) {
        heat::stop = true;
        heat::clearFound();
        policeJob = {};
        finishLater(ClearHeat, true);
    }
    if (policeJob.step != PoliceJob::Idle) return duplicate_request;
    policeJob = {};
    policeJob.id = id;
    policeJob.ped = p;
    if (id == ClearHeat) {
        const int started = heat::start();
        if (started != 1) return started;
        policeJob.step = PoliceJob::Heat;
        return deferred;
    }
    policeJob.cap = PLAYER::GET_MAX_WANTED_LEVEL();
    sixCap = false;
    holdStars(p);
    return deferred;
}
void tickPoliceJob(Ped p) {
    auto& job = policeJob;
    if (job.step == PoliceJob::Idle) return;
    const ULONGLONG now = GetTickCount64();
    if (p != job.ped) {
        letStarsGo();
        heat::stop = true;
        const Id id = job.id;
        job = {};
        return finishLater(id, false, -1);
    }
    if (job.step == PoliceJob::Hold) {
        PLAYER::CLEAR_PLAYER_WANTED_LEVEL(p);
        if (now < job.until) return;
        letStarsGo();
        job.step = PoliceJob::Watch;
        job.until = now + 1500;
        return;
    }
    if (job.step == PoliceJob::Watch) {
        if (PLAYER::GET_PLAYER_WANTED_LEVEL(p) > 0) {
            if (++job.round < 2) return holdStars(p);
            job = {};
            return finishLater(ClearWanted, false);
        }
        if (now < job.until) return;
        // The stars are gone. The heat is extra: without it the row still did its work.
        if (heat::start() != 1) { job = {}; return finishLater(ClearWanted, true); }
        job.step = PoliceJob::Heat;
        return;
    }
    job.cleared += heat::clearFound();
    if (heat::running) return;
    job.cleared += heat::clearFound();
    const Id id = job.id;
    note("%s: %d police records cleared", id == ClearWanted ? "Clear wanted" : "Clear heat", job.cleared);
    const bool any = job.cleared > 0;
    job = {};
    finishLater(id, any || id == ClearWanted, already_done);
}
