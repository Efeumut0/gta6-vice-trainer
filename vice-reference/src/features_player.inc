// Player: invisibility, breath, training levels, body shape, running indoors.

// ---- invisibility and breath -----------------------------------------------------------------
Ped hiddenPed{}, breathPed{};
ULONGLONG hiddenDue = 0, breathDue = 0;
constexpr float defaultBreath = 15.f, endlessBreath = 100000.f;
void tickInvisible(Ped p) {
    const bool on = activeOptions[Invisible] != 0;
    if (hiddenPed.valid() && (!on || hiddenPed != p)) {
        if (alive(hiddenPed)) ENTITY::SET_ENTITY_VISIBLE(hiddenPed, TRUE);
        hiddenPed = {};
    }
    if (!on || !p.valid() || GetTickCount64() < hiddenDue) return;
    hiddenDue = GetTickCount64() + 400; // the game shows the ped again after some scenes
    if (ENTITY::IS_ENTITY_VISIBLE(p)) {
        ENTITY::SET_ENTITY_VISIBLE(p, FALSE);
        if (hiddenPed != p) note("Invisible: hidden, the game says %s", ENTITY::IS_ENTITY_VISIBLE(p) ? "still visible" : "not visible");
    }
    hiddenPed = p;
}
void tickBreath(Ped p) {
    const bool on = activeOptions[Breath] != 0;
    if (breathPed.valid() && (!on || breathPed != p)) {
        if (alive(breathPed)) PED::SET_PED_MAX_TIME_UNDERWATER(breathPed, defaultBreath);
        breathPed = {};
    }
    if (!on || !p.valid() || GetTickCount64() < breathDue) return;
    breathDue = GetTickCount64() + 1000;
    PED::SET_PED_MAX_TIME_UNDERWATER(p, endlessBreath);
    breathPed = p;
}

// ---- training levels (Daniel210191's training_data.cpp in Kerosene, #134) --------------------
// The story script keeps each lead's record {level, points, sessions} for strength and cardio and {level, points}
// for focus. It is found through the script memory's own character map and compared before every write.
namespace training {
enum Skill { Strength, Cardio, Focus };
struct Value { int level = 0, points = 0, sessions = 0; };
struct Record {
    uint32_t character;
    int body, weight, weightPoints;
    float weightChange;
    Value strength, cardio;
    int focusLevel, focusPoints, stamp;
};
static_assert(offsetof(Record, strength) == 20 && offsetof(Record, cardio) == 32 && offsetof(Record, focusLevel) == 44);
struct MapHeader { uintptr_t type; uint32_t count, capacity; uintptr_t stride, flags, descriptor; };
struct Entry { uint64_t bucket, key; uintptr_t owner; };
struct Owner { uint8_t head[12]; uint32_t character, index, scope; uint8_t other[56]; uintptr_t physique; };
static_assert(sizeof(MapHeader) == 40 && sizeof(Entry) == 24 && offsetof(Owner, physique) == 0x50);
constexpr uint32_t characters[] = {playerJason, playerLucia}, scopes[] = {0x25350e5cu, 0xb3634b85u};
constexpr int topRegular = 3; // Lucia's strength 4 is a special body, never set
struct Arena {
    uintptr_t base = 0, size = 0, mapType = 0;
    bool holds(uintptr_t p, size_t n) const { return p >= base && n <= size && p - base <= size - n; }
    bool operator==(const Arena& o) const { return base == o.base && size == o.size && mapType == o.mapType; }
} arena;
struct Job {
    bool active = false;
    int option = 0, who = 0;
    uintptr_t offset = 0, record = 0;
    bool twice = false;
    ULONGLONG started = 0;
} job;

Arena currentArena() {
    uintptr_t base = 0, size = 0;
    if (!image() || !peek(image() + 0xabce178, base) || !peek(image() + 0xabce1b0, size) || !base || size < 4096 ||
        size > 64 * 1024 * 1024 || base > UINTPTR_MAX - size) return {};
    for (uintptr_t at = base; at < base + size;) {
        MEMORY_BASIC_INFORMATION region{};
        if (!VirtualQuery(reinterpret_cast<const void*>(at), &region, sizeof(region)) || region.State != MEM_COMMIT ||
            (region.Protect != PAGE_READWRITE && region.Protect != PAGE_WRITECOPY)) return {};
        const uintptr_t next = reinterpret_cast<uintptr_t>(region.BaseAddress) + region.RegionSize;
        if (next <= at) return {};
        at = next;
    }
    return {base, size, image() + 0xabc4750};
}
template<class T> bool load(uintptr_t p, T& out) { return arena.holds(p, sizeof(out)) && readBytes(p, &out, sizeof(out)); }
bool sane(Value v, int top) { return v.level >= 0 && v.level <= top && v.points >= 0 && v.sessions >= 0 && v.sessions <= 3; }
bool readRecord(uintptr_t at, int who, Record& r) {
    const int strongest = who == 1 ? 4 : topRegular;
    return load(at, r) && r.character == characters[who] && sane(r.strength, strongest) && sane(r.cardio, topRegular) &&
        r.weight >= 0 && r.weight <= 3 && r.body >= 0 && r.body <= 4 * strongest + 3 && r.focusLevel >= 0 &&
        r.focusLevel <= topRegular && r.focusPoints >= 0;
}
void inspect(uintptr_t at) {
    MapHeader h{};
    if (!load(at, h) || h.type != arena.mapType || h.stride != sizeof(Entry) || !h.count || h.count > h.capacity ||
        h.capacity > 256 || !arena.holds(at, sizeof(h) + h.capacity * sizeof(Entry))) return;
    for (uint32_t i = 0; i < h.capacity; ++i) {
        Entry e{};
        Owner o{};
        Record r{};
        if (!load(at + sizeof(h) + i * sizeof(e), e) || e.key != characters[job.who] || !load(e.owner, o) ||
            o.character != characters[job.who] || o.index != static_cast<uint32_t>(job.who) || o.scope != scopes[job.who] ||
            !readRecord(o.physique + sizeof(uintptr_t), job.who, r)) continue;
        const uintptr_t found = o.physique + sizeof(uintptr_t);
        if (job.record && job.record != found) job.twice = true; // two answers: write neither
        job.record = found;
    }
}
template<class T> bool replace(uintptr_t at, const T& before, const T& after) {
    T now{};
    return load(at, now) && std::memcmp(&now, &before, sizeof(T)) == 0 && poke(at, after);
}
constexpr uint64_t attributeOwner = 0x0cde8acb5d22736dull, attributeGet = 0x5bea2e0b99571f5aull,
    attributeSet = 0xc9441974e6fa0bd7ull;
void setAttribute(Ped p, int which, int rank) {
    const int id = vh::invoke<int>(attributeOwner, characters[job.who]);
    if (id < 0) return;
    vh::invoke<void>(attributeSet, id, which, rank);
    if (ATTRIBUTE::GET_ATTRIBUTE_RANK(p, which) != rank) ATTRIBUTE::SET_ATTRIBUTE_BASE_RANK(p, which, rank);
}
int attribute(int which) {
    const int id = vh::invoke<int>(attributeOwner, characters[job.who]);
    return id < 0 ? -1 : vh::invoke<int>(attributeGet, id, which);
}
void syncStat(Skill skill, int level) {
    alignas(16) uint32_t id[4] = {0x29bf0deeu, skill == Strength ? 0xba36579au : skill == Cardio ? 0x151fa137u : 0xe391e9e5u,
        scopes[job.who], ~0u};
    const Any key = reinterpret_cast<Any>(id);
    if (STATS::STAT_ID_IS_VALID(key)) STATS::STAT_ID_SET_INT(key, level);
}
// A level set here skips the reward the game hands out with it: +10 to maximum health or stamina a level.
void reward(Ped p, int which, int from, int to) {
    const int steps = (std::min)(to, topRegular) - (std::min)(from, topRegular), old = attribute(which);
    if (steps && old >= 1 && old <= 1000) setAttribute(p, which, std::clamp(old + steps * 10, 1, 1000));
}
bool setLevel(Ped p, Skill skill, int level) {
    Record r{};
    if (!(currentArena() == arena) || !readRecord(job.record, job.who, r)) return false;
    if (skill == Focus) {
        struct Pair { int level, points; };
        const Pair old{r.focusLevel, r.focusPoints}, want{level, 0};
        if (old.level == level) return true;
        if (!replace(job.record + offsetof(Record, focusLevel), old, want)) return false;
    } else {
        const Value old = skill == Strength ? r.strength : r.cardio;
        if (old.level == level) return true;
        if (!replace(job.record + (skill == Strength ? offsetof(Record, strength) : offsetof(Record, cardio)), old, Value{level, 0, 0}))
            return false;
        if (skill == Strength) {
            replace(job.record + offsetof(Record, body), r.body, 4 * level + r.weight);
            constexpr int muscle[] = {40, 60, 80, 90};
            setAttribute(p, 29, job.who == 0 && level == topRegular ? 100 : muscle[level]);
        }
        reward(p, skill == Strength ? 30 : 31, old.level, level);
    }
    syncStat(skill, level);
    return true;
}
void finish(bool ok, int why = -7) { job = {}; finishLater(extras::Training, ok, why); }
int start(int option, Ped) {
    if (job.active) return duplicate_request;
    const int lead = currentCharacter();
    if (lead < 0) return story_only;
    if (!haveNatives({attributeOwner, attributeGet, attributeSet, 0xE368BC003B701E68ull, 0x6A19A1115B220A20ull})) return -6;
    arena = currentArena();
    if (!arena.base) return -6;
    job = {true, option, lead == 1 ? 0 : 1, 0, 0, false, GetTickCount64()};
    return deferred;
}
void tick(Ped p) {
    if (!job.active) return;
    if (!p.valid() || busyScreen() || currentCharacter() != (job.who == 0 ? 1 : 0) || !(currentArena() == arena))
        return finish(false, -1);
    static uintptr_t chunk[0x10000 / sizeof(uintptr_t)];
    for (int part = 0; part < 32 && job.offset < arena.size; ++part) {
        const size_t bytes = (std::min)(sizeof(chunk), static_cast<size_t>(arena.size - job.offset));
        if (!readBytes(arena.base + job.offset, chunk, bytes)) return finish(false, -6);
        for (size_t i = 0; i < bytes / sizeof(uintptr_t); ++i)
            if (chunk[i] == arena.mapType) inspect(arena.base + job.offset + i * sizeof(uintptr_t));
        job.offset += bytes;
    }
    if (job.offset < arena.size) return;
    if (!job.record || job.twice) return finish(false, -6);
    const int level = job.option == 4 ? 0 : topRegular;
    bool ok = true;
    if (job.option == 0 || job.option == 1 || job.option == 4) ok &= setLevel(p, Strength, level);
    if (job.option == 0 || job.option == 2 || job.option == 4) ok &= setLevel(p, Cardio, level);
    if (job.option == 0 || job.option == 3 || job.option == 4) ok &= setLevel(p, Focus, level);
    finish(ok);
}
}

// ---- body shape (Kerosene bodyshape.cpp: the live ped's own body controls, never the save) -----
namespace body {
struct Zone { uint32_t more, less, muscle; float fat, strong; };
constexpr Zone zones[] = {
    {0xFBC18785, 0x47164EB7, 0xF8CA1901, .8f, 1.f},  // chest
    {0xEFC858C0, 0x74A5940E, 0x860A629A, 1.f, .8f},  // belly
    {0xB0C81E7F, 0x9FFEC641, 0x3F088CD7, 1.f, .5f},  // love handles
    {0x0978BF99, 0x596B89F1, 0xFC1AAED3, .8f, .5f},  // hip
    {0xB65F7951, 0x1D70BFC2, 0x2267FEEB, .8f, .6f},  // butt
    {0x525A6395, 0x7636CA63, 0x9E37DC2E, .8f, .9f},  // thigh
    {0x4C92B04A, 0xB3925C52, 0x798AA11F, .6f, .8f},  // calf
    {0x6D8264CA, 0xFB039566, 0xAB82DA7B, .6f, 1.f},  // shoulder
    {0xC8A41369, 0x5A7029E5, 0x37657A6B, .7f, 1.f},  // upper arm
    {0x7E5F130B, 0x49C5AC98, 0x33C4E1EA, .6f, .9f},  // forearm
    {0x722B3991, 0xE79422CF, 0x083E8443, .8f, 1.f},  // back
    {0x334633C1, 0xEFC4DBFF, 0x97D111CF, .6f, .7f},  // neck
    {0, 0, 0xC0FD5915, 0.f, 1.f},                    // biceps
    {0, 0, 0xA981E727, 0.f, 1.f},                    // triceps
};
struct Shape { float fat, muscle; };
constexpr Shape shapes[] = {{0, 0}, {-.7f, 0}, {-.4f, .35f}, {-.2f, .7f}, {-.2f, 1.f}, {.6f, 0}, {1.f, 0}};
struct Written { uint32_t id; float own, want; };
std::vector<Written> written;
Ped owner{};
int shape = 0;
ULONGLONG due = 0;
bool fault = false;

bool supported() {
    static const bool ok = codeIs(0x04D9FA40, {0x48, 0x83, 0xEC, 0x28, 0xE8, 0x17, 0, 0, 0, 0x48, 0x85, 0xC0, 0x74, 0x09, 0x48, 0x8B}) &&
        codeIs(0x04F95310, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x58});
    return ok && !fault;
}
uintptr_t entityOf(uint32_t id) {
    __try { return reinterpret_cast<uintptr_t (*)(uint32_t)>(image() + 0x04D9FA40)(id); }
    __except (EXCEPTION_EXECUTE_HANDLER) { fault = true; return 0; }
}
bool setControl(uintptr_t store, uint32_t id, float value) {
    __try { reinterpret_cast<void (*)(uintptr_t, uint32_t, float)>(image() + 0x04F95310)(store, id, value); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { fault = true; return false; }
}
uintptr_t componentOf(uintptr_t object, uint8_t type) {
    for (int k = 0; k < 6; ++k) {
        uint8_t slot = 0;
        if (!peek(object + 0x18 + size_t(type) * 6 + k, slot)) return 0;
        uintptr_t value = 0;
        if (slot != 0x1E) return peek(object + 0xA0 + size_t(slot) * 8, value) ? value : 0;
    }
    return 0;
}
uintptr_t storeOf(Ped p) {
    const uintptr_t ped = vehicle_access::resolve_checked(p);
    uint32_t id = 0;
    if (!ped || !peek(ped + 0x9C, id) || (id & 0x3E0000) != 0x60000) return 0;
    const uintptr_t entity = entityOf(id);
    uint8_t t1 = 0, t2 = 0, t3 = 0, slot = 0xFF;
    uintptr_t object = 0, holder = 0, store = 0;
    if (!entity || !peek(image() + 0x0ABC3B18, t3) || !peek(image() + 0x099A9FE8, t1) || !peek(image() + 0x0A95DF30, t2)) return 0;
    const uintptr_t first = componentOf(entity, t3);
    if (!first || !peek(first + 8, object) || !object) return 0;
    const uintptr_t second = componentOf(object, t1);
    if (!second || !peek(second + 0x18, holder) || !holder || !peek(holder + 0xC0 + t2, slot) || slot == 0xFF ||
        !peek(holder + 0x10 + size_t(slot) * 8, store)) return 0;
    return store;
}
// The value each asked control has now; false when the list does not look like the game's.
bool values(uintptr_t store, std::vector<std::pair<uint32_t, float>>& out) {
    uintptr_t list = 0, frame = 0;
    uint32_t count = 0;
    if (!store || !peek(store + 0x20, list) || !peek(store + 0x50, count) || !count || count > 50000 ||
        !peek(store + 0x68, frame) || !frame) return false;
    struct Item { uint32_t id, type; uint16_t other, slot; };
    static_assert(sizeof(Item) == 12);
    std::vector<Item> items(count);
    if (!readBytes(list, items.data(), items.size() * sizeof(Item))) return false;
    for (const Item& item : items) {
        float value = 0;
        if (item.type == 0x2DEEFADDu && peek(frame + size_t(item.slot) * 4, value) && std::isfinite(value))
            out.emplace_back(item.id, value);
    }
    return !out.empty();
}
void release() {
    if (!written.empty() && alive(owner))
        if (const uintptr_t store = storeOf(owner))
            for (const Written& w : written) if (!setControl(store, w.id, w.own)) break;
    written.clear();
    owner = {};
    shape = 0;
}
int apply(int option, Ped p) {
    if (!option) { release(); return 1; }
    if (currentCharacter() < 0) return story_only;
    if (!supported()) return not_supported;
    release();
    const uintptr_t store = storeOf(p);
    std::vector<std::pair<uint32_t, float>> now;
    if (!values(store, now)) return -6;
    const auto add = [&](uint32_t id, float extra) {
        if (!id) return;
        const auto at = std::find_if(now.begin(), now.end(), [&](const auto& v) { return v.first == id; });
        if (at == now.end() || extra == 0.f) return;
        written.push_back({id, at->second, std::clamp(at->second + extra, -.5f, 1.5f)});
    };
    for (const Zone& z : zones) {
        const Shape s = shapes[option];
        add(s.fat > 0 ? z.more : z.less, std::fabs(s.fat) * z.fat);
        add(z.muscle, s.muscle * z.strong);
    }
    if (written.empty()) return -6;
    owner = p;
    shape = option;
    for (const Written& w : written) if (!setControl(store, w.id, w.want)) { release(); return -6; }
    due = GetTickCount64() + 300;
    return 1;
}
void tick(Ped p) {
    if (!shape) return;
    // Another ped (a character switch, a respawn): the shape belonged to the old one.
    if (p.valid() && p != owner) { release(); activeOptions[BodyShape] = 0; return; }
    if (!p.valid() || GetTickCount64() < due) return;
    due = GetTickCount64() + 300;
    const uintptr_t store = storeOf(p);
    std::vector<std::pair<uint32_t, float>> now;
    if (!values(store, now)) return;
    for (const Written& w : written) // the game rebuilds the body now and then (clothes, scenes)
        for (const auto& [id, value] : now)
            if (id == w.id && std::fabs(value - w.want) > .01f) { if (!setControl(store, id, w.want)) return; break; }
}
}

// ---- running indoors (Riptide indoor_sprint.inl / indoor_gait.inl) -----------------------------
// Flag 535 asks for the outdoor walking style; indoors the ped also carries a slower speed table, which is swapped
// for the outdoor one of the same ped. Both go back outside, off, dead, in a vehicle and on unload.
namespace indoor {
constexpr int outdoorGait = 535, fullFitness = 505;
struct Bands { float low[4], high[4]; };
Ped held{}, sped{};
Bands before{}, after{};
bool changed = false, fault = false;
ULONGLONG due = 0;
bool good(const Bands& b) {
    for (int i = 0; i < 4; ++i)
        if (!(b.low[i] > 0.f && b.low[i] <= b.high[i] && b.high[i] <= 20.f) ||
            (i && (b.low[i] < b.low[i - 1] || b.high[i] < b.high[i - 1]))) return false;
    return true;
}
bool same(const Bands& a, const Bands& b) {
    for (int i = 0; i < 4; ++i)
        if (!(std::fabs(a.low[i] - b.low[i]) <= .002f && std::fabs(a.high[i] - b.high[i]) <= .002f)) return false;
    return true;
}
bool layout() {
    static const bool ok = codeIs(0x4d9f7c0, {0x89, 0xc8, 0x25, 0, 0, 0x3e, 0, 0x3d, 0, 0, 6, 0}) &&
        codeIs(0x575910, {0x56, 0x57, 0x48, 0x83, 0xec, 0x28, 0x48, 0x8d, 0x7c, 0x24, 0x24, 0x48, 0x89, 0xce, 0x48, 0x89, 0xf9}) &&
        codeIs(0x5759c9, {0x0f, 0xb6, 0x05, 0xf9, 0xb1, 0xa9, 0x07, 0x48, 0x8b, 0x8e, 0x58, 1, 0, 0}) &&
        codeIs(0x5759e1, {0x48, 0x8b, 0x0d, 0xc8, 0xb1, 0xa9, 0x07}) &&
        codeIs(0x2fd13, {0x48, 0x8d, 0x54, 0x24, 0x34, 0x48, 0x8d, 0x8e, 0x38, 0x14, 0, 0}) &&
        codeIs(0x309b8, {0xc4, 0xc2, 0x79, 0x18, 0xd0, 0xc5, 0xf8, 0x5c, 0xc1, 0xc4, 0xe2, 0x79, 0xa8, 0xd1}) &&
        codeIs(0x575a20, {0x56, 0x48, 0x83, 0xec, 0x20, 0x48, 0x89, 0xce, 0x89, 0xd1, 0xe8, 0x11, 0x90, 0x8f, 0x04});
    return ok && !fault;
}
uintptr_t moverOf(uint32_t id) {
    __try { return reinterpret_cast<uintptr_t (*)(uint32_t)>(image() + 0x4d9f7c0)(id); }
    __except (EXCEPTION_EXECUTE_HANDLER) { fault = true; return 0; }
}
uintptr_t resolveTable(uintptr_t model, uint32_t id) {
    __try { return reinterpret_cast<uintptr_t (*)(uintptr_t, uint32_t)>(image() + 0x575910)(model, id); }
    __except (EXCEPTION_EXECUTE_HANDLER) { fault = true; return 0; }
}
uint32_t zoneOf(uint32_t id) {
    uint32_t value = 0;
    __try { reinterpret_cast<void (*)(uint32_t*, uint32_t)>(image() + 0x575a20)(&value, id); }
    __except (EXCEPTION_EXECUTE_HANDLER) { fault = true; return 0; }
    return value;
}
uintptr_t mover(Ped p, uint32_t& id) {
    const uintptr_t ped = layout() ? vehicle_access::resolve_checked(p) : 0;
    uintptr_t back = 0;
    if (!ped || !peek(ped + 0x9c, id) || (id & 0x3e0000) != 0x60000) return 0;
    const uintptr_t m = moverOf(id);
    return m && peek(m + 0x14b0, back) && back == ped ? m : 0;
}
bool readBands(uintptr_t m, Bands& b) { return readBytes(m + 0x1424, b.low, 16) && readBytes(m + 0x1438, b.high, 16); }
bool writeBands(uintptr_t m, const Bands& b) { return writeBytes(m + 0x1424, b.low, 16) && writeBytes(m + 0x1438, b.high, 16); }
bool curve(uintptr_t record, float fitness, Bands& out) {
    if (!record || !(fitness >= 0.f && fitness <= 1.f)) return false;
    for (int i = 0; i < 4; ++i) {
        float a = 0, b = 0;
        if (!peek(record + 0xd0 * i + 0x54, out.low[i]) || !peek(record + 0xd0 * i + 0x84, a) || !peek(record + 0xd0 * i + 0x94, b))
            return false;
        out.high[i] = a + fitness * (b - a);
    }
    return good(out);
}
uintptr_t outdoorTable(uintptr_t model) {
    uint8_t which = 0;
    uintptr_t indices = 0, registry = 0, table = 0;
    uint16_t index = 0xffff;
    if (!model || !peek(image() + 0x8010bc9, which) || !peek(model + 0x158, indices) || !peek(image() + 0x8010bb0, registry) ||
        !peek(indices + 2u * which, index) || index == 0xffff || !peek(registry + 8u * index, table)) return 0;
    return table;
}
void speedUp(Ped p, uintptr_t m, uint32_t id) {
    uint8_t a = 1, b = 1, c = 0;
    int kindA = 0, kindB = 0;
    uintptr_t primary = 0, fallback = 0, chosen = 0;
    float fitness = 1.f;
    if (!peek(m + 0x148c, a) || !peek(m + 0x1476, b) || !peek(m + 0x1474, c) || !peek(m + 0x1434, kindA) ||
        !peek(m + 0x1448, kindB) || a || b || c != 1 || kindA != 4 || kindB != 4) return;
    if (!PED::GET_PED_CONFIG_FLAG(p, fullFitness) && !peek(m + 0x6ea0, fitness)) return;
    peek(m + 0x6300, primary);
    peek(m + 0x2150, fallback);
    peek(m + 0x2a80, chosen);
    if (!chosen && primary) chosen = resolveTable(primary, id);
    if (!chosen && fallback) chosen = resolveTable(fallback, id);
    uintptr_t outside = outdoorTable(primary);
    if (!outside) outside = outdoorTable(fallback);
    Bands now{}, local{}, want{};
    if (fault || !readBands(m, now) || !curve(chosen, fitness, local) || !curve(outside, fitness, want) ||
        !(want.high[3] > local.high[3] + .01f) || same(now, want) || !same(now, local)) return;
    if (writeBands(m, want)) { before = local; after = want; changed = true; sped = p; }
}
void release() {
    if (changed && alive(sped)) {
        uint32_t id = 0;
        Bands now{};
        if (const uintptr_t m = mover(sped, id); m && readBands(m, now) && same(now, after)) writeBands(m, before);
    }
    changed = false;
    sped = {};
    if (held.valid() && alive(held)) PED::SET_PED_CONFIG_FLAG(held, outdoorGait, FALSE);
    held = {};
}
bool slowZone(uint32_t zone) {
    for (const uint32_t z : {0x823aad82u, 0x7748019au, 0xdbe4bf79u, 0xe2906fc5u, 0x216993eau, 0xe9091537u}) if (z == zone) return true;
    return false;
}
void tick(Ped p) {
    const bool on = activeOptions[IndoorRun] && p.valid();
    if ((held.valid() && held != p) || (sped.valid() && sped != p)) release();
    if (!on || !onFoot(p) || ENTITY::IS_ENTITY_DEAD(p) || busyScreen() || activeOptions[Noclip]) {
        if (held.valid() || changed) release();
        return;
    }
    if (GetTickCount64() < due) return;
    due = GetTickCount64() + 60;
    uint32_t id = 0;
    const uintptr_t m = mover(p, id);
    const uint32_t zone = m ? zoneOf(id) : 0;
    constexpr uint32_t robbery = 0xc44a908au; // has its own movement rules
    if (zone == robbery || (!INTERIOR::GET_INTERIOR_FROM_ENTITY(p) && !slowZone(zone))) {
        if (held.valid() || changed) release();
        return;
    }
    if (m) speedUp(p, m, id);
    if (PED::GET_PED_CONFIG_FLAG(p, outdoorGait)) return; // already on: ours, or the game's and not ours to clear
    PED::SET_PED_CONFIG_FLAG(p, outdoorGait, TRUE);
    held = p;
}
}
