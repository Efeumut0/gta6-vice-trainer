// Paying into the BuckMe bank account as the game does it: a deposit transaction on the character's own inventory.
// Writing the account's number (what the menu did before) only changes what is shown; while that and the real balance
// differ the game refuses every bank transaction until a reload. Method and addresses: realKarasu's #98 and Storm's
// #125 in Kerosene (MIT), carried in Riptide's wallet.cpp.
namespace bank {
constexpr uint32_t money = 0x7C407083u, account = 0x545AA73Au, reason = 0xBC9403C8u;
constexpr int64_t most = 2000000000LL;
enum Outcome : int { Paid = 1, NotReady = -1, Refused = -2, Fault = -3, Full = -4, Unconfirmed = -5, Unsupported = -6, AtLimit = -7 };
struct Purse { uintptr_t inventory = 0, storage = 0, query = 0; uint32_t id = 0; };
constexpr uint32_t slotSize = 0x38;
#pragma warning(push)
#pragma warning(disable : 4324) // aligned on purpose
struct alignas(16) Slots { uint32_t capacity = 4, count = 0; uint8_t* data = nullptr; uint8_t own[4 * slotSize]{}; };
#pragma warning(pop)
static_assert(offsetof(Slots, data) == 8 && offsetof(Slots, own) == 16);

template<class T> T at(uintptr_t rva) { return reinterpret_cast<T>(image() + rva); }
bool supported() {
    static const bool ok = codeIs(0x00B7C910, {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05, 0x1D, 0xA5, 0xFD, 0x09, 0x48}) &&
        codeIs(0x00129270, {0x48, 0x89, 0xD0, 0x48, 0x85, 0xD2, 0x74, 0x0A, 0x89, 0xCA, 0x48, 0x89}) &&
        codeIs(0x03338D40, {0x56, 0x48, 0x8B, 0x05, 0x58, 0xE8, 0x87, 0x07, 0x48, 0x85, 0xC0, 0x74}) &&
        codeIs(0x050AB0D0, {0x48, 0x83, 0xEC, 0x28, 0xE8, 0x17, 0x00, 0x00, 0x00, 0x48, 0x85, 0xC0}) &&
        codeIs(0x02EC2410, {0x48, 0x83, 0xEC, 0x28, 0x89, 0xD0, 0x48, 0x8D, 0x54, 0x24, 0x27, 0x44}) &&
        codeIs(0x008F8C70, {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81}) &&
        codeIs(0x02EBA520, {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0x48}) &&
        codeIs(0x015A4F20, {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0x18, 0x02, 0x00, 0x00}) &&
        codeIs(0x00BFE920, {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48}) &&
        codeIs(0x00DAABA0, {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xD6, 0x49, 0x8B}) &&
        codeIs(0x04D9C130, {0xE9, 0x1B, 0x00, 0x00, 0x00, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC});
    return ok;
}
bool balance(int64_t* out) {
    __try { *out = at<int64_t (*)()>(0x00B7C910)(); return *out >= 0 && *out <= 1000000000000LL; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool findPurse(Purse* out) {
    __try {
        const uintptr_t info = *at<const uintptr_t*>(0x0AB56E38);
        const uint32_t handle = info ? *reinterpret_cast<const uint32_t*>(info + 0x9C) : 0;
        const uintptr_t inventory = handle ? at<uintptr_t (*)(uint32_t)>(0x050AB0D0)(handle) : 0;
        if (!inventory) return false;
        out->inventory = inventory;
        out->id = *reinterpret_cast<const uint32_t*>(inventory + 0x0C);
        out->storage = *reinterpret_cast<const uintptr_t*>(inventory + 0x10);
        out->query = *reinterpret_cast<const uintptr_t*>(inventory + 0x198);
        return out->query != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
int pay(const Purse& p, int64_t amount) {
    __try {
        if (!at<uint32_t (*)(uint32_t, uint64_t)>(0x00129270)(p.id, p.storage)) return NotReady;
        void* definition = at<void* (*)(uint32_t)>(0x03338D40)(account);
        if (!definition) return Refused;
        const uint32_t none = *at<const uint32_t*>(0x0AB3CD80);
        uint32_t transaction = none;
        uintptr_t tx = at<uintptr_t (*)(uintptr_t, uint32_t, uint8_t, uint32_t)>(0x02EC2410)(p.query, reason, 0, 0);
        if (!tx) return Refused;
        Slots slots;
        slots.data = slots.own;
        // Each place the account can take money, and how much fits there.
        const bool found = at<uint8_t (*)(uintptr_t, uint32_t, int64_t, Slots*, void*, void*)>(0x008F8C70)(
            p.query, money, amount, &slots, definition, nullptr) != 0;
        int64_t fits = 0;
        for (uint32_t k = 0; found && slots.data && k < slots.count && k < 64; ++k) {
            const uint8_t* slot = slots.data + k * slotSize;
            const uint32_t slotId = *reinterpret_cast<const uint32_t*>(slot + 0x30);
            const int64_t part = *reinterpret_cast<const int64_t*>(slot + 0x20);
            if (!slotId || !*reinterpret_cast<const uint64_t*>(slot) || !*reinterpret_cast<const uint64_t*>(slot + 8) || part <= 0) continue;
            alignas(16) uint8_t change[0x200] = {};
            alignas(16) uint8_t id[16];
            std::memcpy(id, at<const void*>(0x0ABB6900), sizeof(id));
            at<void (*)(void*, uint32_t, int64_t, const uint8_t*, uint32_t, uint8_t, uint32_t, const uint8_t*, uint64_t, uint8_t)>(0x02EBA520)(
                change, money, part, slot, slotId, 0, reason, id, 0, 1);
            at<void (*)(uintptr_t, void*, uint8_t)>(0x015A4F20)(tx, change, 0);
            at<void (*)(void*)>(0x00BFE920)(change);
            fits += part;
        }
        if (*reinterpret_cast<const uint32_t*>(tx + 0x16C)) at<void (*)(uintptr_t, uint32_t*, uintptr_t*)>(0x00DAABA0)(p.query, &transaction, &tx);
        else (*reinterpret_cast<void (***)(uintptr_t, uint32_t)>(tx))[3](tx, 1);
        if (slots.data && slots.data != slots.own) at<void (*)(void*)>(0x04D9C130)(slots.data);
        if (transaction != none) return Paid;
        return found && slots.count && !fits ? Full : Refused;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return Fault; }
}

std::mutex mutex;
int64_t asked = 0, before = 0, after = 0;
bool waiting = false, faulted = false;
int outcome = 0;
ULONGLONG since = 0;
void done(int result) {
    char line[128];
    std::snprintf(line, sizeof(line), "Bank deposit: result %d, balance %lld -> %lld", result, before, after);
    logLine(line);
    std::lock_guard<std::mutex> lock(mutex);
    waiting = false;
    asked = 0;
    outcome = result;
}
// One deposit at a time: the game books it on its own time, so the balance is watched for up to four seconds.
void tick(Ped p) {
    int64_t amount = 0;
    {
        std::lock_guard<std::mutex> lock(mutex);
        amount = asked;
    }
    if (!amount) return;
    int64_t now = 0;
    if (!p.valid()) return done(NotReady);
    if (waiting) {
        if (!balance(&now)) return done(Fault);
        if (now > before) { after = now; return done(Paid); }
        if (GetTickCount64() - since > 4000) done(Unconfirmed);
        return;
    }
    before = after = 0;
    if (faulted || !supported()) return done(Unsupported);
    if (currentCharacter() < 0 || busyScreen()) return done(NotReady);
    Purse purse;
    if (!findPurse(&purse)) return done(NotReady);
    if (!balance(&before)) return done(Fault);
    after = before;
    if (before >= most) return done(AtLimit);
    const int result = pay(purse, (std::min)(amount, most - before));
    if (result == Fault) faulted = true;
    if (result != Paid) return done(result);
    since = GetTickCount64();
    std::lock_guard<std::mutex> lock(mutex);
    waiting = true;
}
}
