// The cheat menu: rows in the SDK's menu (F5), each calling the SDK's game API. Nothing here knows
// a title address; the bindings, the hooks and the menu panel itself live in gta6-mod-sdk.
#include <Windows.h>
#include <victory_mod_sdk.h>

#include "vehicle_names.h"
#include "weapon_catalog_names.h"
#include "weapon_classes.h"
#include "weapon_info.h"
#include "extras_catalog.h"
#include "emote_pack.h"
#include "emote_texts.h"
#include "last_cheats.h"
#include "places_catalog.h"
#include "ped_catalog.h"
#include "speedometer.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace {

constexpr const char* mod_version = TRAINER_VERSION;

const victory_mod_host_api* host_api = nullptr;
const victory_game_api* game = nullptr;
const victory_menu_api* menu = nullptr;
bool settings_available=false;
const char* local_text(const char* text) {
    if(!text || !menu || menu->struct_size<offsetof(victory_menu_api,translate)+sizeof(menu->translate) || !menu->translate)
        return text;
    return menu->translate(text);
}

const char* local_arg(const char* text) { return local_text(text); }
template<class T> T local_arg(T value) { return value; }

template<class... Args>
void local_format(char* out,size_t size,const char* format,Args... args) {
    std::snprintf(out,size,local_text(format),local_arg(args)...);
}

constexpr float teleport_height = 1.0f; // above the ground under the waypoint
constexpr int money_step_small = 1000;
constexpr int money_step_large = 100000;
constexpr int money_amount_max = 1000000000;
constexpr int bank_limit = 2000000000;
constexpr int cash_limit = 20000;
constexpr int stash_limit = 20000;
constexpr uint32_t weapon_rounds = 500; // given with each weapon

int world_hour = 12;
bool world_hour_read = false;
int money_amount = 10000;
int bank_amount = 10000;
int stash_amount = 10000;
uint32_t selected_weapon = 0;

// What the two lines under the title show, refreshed twice a second while the menu is open.
float info_timer = 0.0f;
victory_wallet wallet{};
victory_game_result wallet_result = VICTORY_GAME_NO_PLAYER;
victory_vec3 player_position{};
bool player_position_valid = false;

// A weapon give in flight, then the wait to see the weapon equipped.
bool weapon_give_pending = false;
float weapon_check_timer = 0.0f;
victory_weapon_info weapon_checked{};

// The vehicle models that can be spawned right now, named and sorted.
struct spawnable_model {
    uint32_t id;
    const char* name; // nullptr when the title has no display name for it
};
std::array<spawnable_model, 96> models{};
size_t model_count = 0;
size_t selected_model = 0;
float models_timer = 0.0f;
bool spawn_pending = false;
uint32_t spawn_pending_model = 0;
bool spawn_vitals_pending = false;
int spawn_category = 0;
int spawn_item_index = 0;
bool spawn_enter_vehicle = true;
int current_page = extras::Home;

template<class... Args>
void set_status(victory_menu_tone tone, const char* format,Args... args) {
    char text[200];
    local_format(text,sizeof(text),format,args...);
    menu->set_status(tone, text);
}

// The same, and on the screen when the menu is closed.
template<class... Args>
void announce(victory_menu_tone tone, const char* format, Args... args) {
    char text[200];
    local_format(text, sizeof(text), format, args...);
    menu->set_status(tone, text);
    if (!menu->is_open()) menu->notify(tone, text);
}

// "$1,234,567" (or "-$1,234").
void format_money(char* out, size_t size, int64_t value) {
    char digits[32];
    const bool negative = value < 0;
    const uint64_t magnitude = negative ? 0ULL - static_cast<uint64_t>(value) : static_cast<uint64_t>(value);
    local_format(digits, sizeof(digits), "%llu", static_cast<unsigned long long>(magnitude));
    const size_t length = std::strlen(digits);
    char grouped[48];
    size_t cursor = 0;
    for (size_t i = 0; i < length; ++i) {
        if (i != 0 && (length - i) % 3 == 0) {
            grouped[cursor++] = ',';
        }
        grouped[cursor++] = digits[i];
    }
    grouped[cursor] = '\0';
    local_format(out, size, "%s$%s", negative ? "-" : "", grouped);
}

bool locked(victory_game_feature feature, char* out, size_t size) {
    if (game->available(feature)) {
        return false;
    }
    local_format(out, size, "KİLİTLİ");
    return true;
}

void refresh_info() {
    wallet_result = game->wallet(&wallet);
    player_position_valid = game->player_position(&player_position) == VICTORY_GAME_OK;
}

// ---------------------------------------------------------------------------
// Info lines
// ---------------------------------------------------------------------------

void VICTORY_MOD_CALL wallet_line(void*, char* out, size_t size) {
    if (wallet_result != VICTORY_GAME_OK) {
        local_format(out, size, "Cüzdan: %s",
            wallet_result == VICTORY_GAME_NO_PLAYER ? "karakter henüz hazır değil" : "kilitli");
        return;
    }
    char cash[48];
    char bank[48];
    format_money(cash, sizeof(cash), wallet.cash);
    char stash[48];
    format_money(bank, sizeof(bank), wallet.accounts);
    format_money(stash, sizeof(stash), wallet.bank);
    local_format(out, size, "Nakit %s     Banka %s     Depo %s", cash, bank, stash);
}

void VICTORY_MOD_CALL position_line(void*, char* out, size_t size) {
    if (player_position_valid) {
        local_format(out, size, "Konum  %.1f, %.1f, %.1f", player_position.x, player_position.y, player_position.z);
    } else {
        local_format(out, size, "Konum  --");
    }
}

void VICTORY_MOD_CALL vehicle_stats_line(void*, char* out, size_t size) {
    auto module = GetModuleHandleW(L"PlayerVitals.dll");
    using Fn = int(*)(int*, int*);
    const auto fn = module ? reinterpret_cast<Fn>(GetProcAddress(module, "vehicleSpawnStats")) : nullptr;
    int max_kmh = 0;
    int body_pct = -1;
    if (!fn || !fn(&max_kmh, &body_pct)) {
        if (size) out[0] = '\0';
        return;
    }
    if (max_kmh > 0 && body_pct >= 0) {
        local_format(out, size, "Maks. hız %d km/sa     Gövde %%%d", max_kmh, body_pct);
    } else if (max_kmh > 0) {
        local_format(out, size, "Maks. hız %d km/sa", max_kmh);
    } else if (body_pct >= 0) {
        local_format(out, size, "Gövde %%%d", body_pct);
    } else if (size) {
        out[0] = '\0';
    }
}

// ---------------------------------------------------------------------------
// Teleport
// ---------------------------------------------------------------------------

victory_vec3 previous_spot{};
bool previous_spot_valid = false;
std::array<victory_vec3, 3> saved_spots{};
std::array<bool, 3> saved_spot_valid{};
int slot = 0;

bool valid_position(const victory_vec3& position) {
    return std::isfinite(position.x) && std::isfinite(position.y) && std::isfinite(position.z);
}

constexpr float waypoint_retry_delay = 1.5f;
constexpr float waypoint_confirm_timeout = 1.5f;
float waypoint_retry_remaining = 0.0f;
float waypoint_confirm_remaining = 0.0f;
victory_vec3 waypoint_target{};
victory_vec3 waypoint_origin{};

float horizontal_distance(const victory_vec3& a, const victory_vec3& b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}

// Teleports go through PlayerVitals (the game's own coords native), which sticks where the SDK's position
// write could snap back; a seated player goes with the vehicle, passengers and cargo. The SDK write is the
// fallback when PlayerVitals is missing.
template <typename Fn>
Fn vitals_export(const char* name) {
    HMODULE m = GetModuleHandleW(L"PlayerVitals.dll");
    return m ? reinterpret_cast<Fn>(GetProcAddress(m, name)) : nullptr;
}
bool queue_vehicle_teleport(const victory_vec3& target) {
    static auto fn = vitals_export<int (*)(float, float, float)>("vehicleTeleport");
    return fn && fn(target.x, target.y, target.z) == 1;
}
bool player_seated() {
    static auto fn = vitals_export<int (*)()>("playerVehicleState");
    return fn && fn() == 1;
}
int vehicle_teleport_result() {
    static auto fn = vitals_export<int (*)()>("vehicleTeleportResult");
    return fn ? fn() : 0;
}

void update_waypoint_teleport(float delta) {
    waypoint_retry_remaining = (std::max)(0.0f, waypoint_retry_remaining - delta);
    if (waypoint_confirm_remaining <= 0.0f) return;
    if (const int moved = vehicle_teleport_result(); moved < 0) {
        waypoint_confirm_remaining = 0.0f;
        set_status(VICTORY_MENU_BAD, moved == -2 ? "Karakter hazır değil" : "Işınlanma yapılamadı");
        return;
    }

    waypoint_confirm_remaining -= delta;
    victory_vec3 actual{};
    if (game->player_position(&actual) == VICTORY_GAME_OK && valid_position(actual) &&
        horizontal_distance(actual, waypoint_target) <= 2.0f) {
        waypoint_confirm_remaining = 0.0f;
        set_status(VICTORY_MENU_GOOD, "İşaretli noktaya ulaştın (%.0f m)",
            horizontal_distance(waypoint_target, waypoint_origin));
    } else if (waypoint_confirm_remaining <= 0.0f) {
        set_status(VICTORY_MENU_BAD, "Varış doğrulanamadı. Bölgenin yüklenmesini bekle");
    }
}

bool spam_protection_on() {
    if (!menu || menu->struct_size < offsetof(victory_menu_api, spam_protection_enabled) + sizeof(menu->spam_protection_enabled) ||
        !menu->spam_protection_enabled) {
        return true;
    }
    return menu->spam_protection_enabled() != 0;
}

void VICTORY_MOD_CALL teleport_activate(void*) {
    if (spam_protection_on() && (waypoint_confirm_remaining > 0.0f || waypoint_retry_remaining > 0.0f)) {
        set_status(VICTORY_MENU_INFO, "Işınlanma sonrası yükleme için bekle");
        return;
    }
    victory_vec3 target{};
    switch (game->waypoint(&target)) {
    case VICTORY_GAME_OK:
        break;
    case VICTORY_GAME_NO_WAYPOINT:
        set_status(VICTORY_MENU_BAD, "Önce haritada bir nokta işaretle");
        return;
    case VICTORY_GAME_UNAVAILABLE:
        set_status(VICTORY_MENU_BAD, "Bu oyun sürümünde ışınlanma kullanılamıyor");
        return;
    default:
        set_status(VICTORY_MENU_BAD, "Harita işareti okunamadi");
        return;
    }
    if (!valid_position(target)) {
        set_status(VICTORY_MENU_BAD,"İşaretli noktanın konumu alınamadı");
        return;
    }
    target.z += teleport_height;
    victory_vec3 from{};
    if (game->player_position(&from) != VICTORY_GAME_OK || !valid_position(from)) {
        set_status(VICTORY_MENU_BAD, "Karakterin konumu okunamadı");
        return;
    }
    if (horizontal_distance(from, target) <= 2.0f) {
        set_status(VICTORY_MENU_INFO, "Zaten harita işaretinin yakınındasın");
        return;
    }
    if (queue_vehicle_teleport(target)) {
        previous_spot = from;
        previous_spot_valid = true;
        waypoint_target = target;
        waypoint_origin = from;
        waypoint_confirm_remaining = waypoint_confirm_timeout;
        waypoint_retry_remaining = waypoint_retry_delay;
        set_status(VICTORY_MENU_INFO, player_seated() ? "Araçla ışınlanma gönderildi. Varış kontrol ediliyor" :
            "Işınlanma gönderildi. Varış kontrol ediliyor");
        return;
    }
    switch (game->teleport_player(&target)) {
    case VICTORY_GAME_OK:
        previous_spot = from;
        previous_spot_valid = true;
        waypoint_target = target;
        waypoint_origin = from;
        waypoint_confirm_remaining = waypoint_confirm_timeout;
        waypoint_retry_remaining = waypoint_retry_delay;
        set_status(VICTORY_MENU_INFO, "Işınlanma gönderildi. Varış kontrol ediliyor");
        break;
    case VICTORY_GAME_PARTIAL:
        previous_spot = from;
        previous_spot_valid = true;
        waypoint_retry_remaining = waypoint_retry_delay;
        set_status(VICTORY_MENU_BAD, "Işınlanma yarıda kaldı. Geri dönüş konumu kaydedildi");
        break;
    case VICTORY_GAME_NO_PLAYER:
        set_status(VICTORY_MENU_BAD, "Karakter hazır değil. Önce hikâye moduna gir");
        break;
    case VICTORY_GAME_NOT_ON_FOOT:
        if (queue_vehicle_teleport(target)) {
            previous_spot = from;
            previous_spot_valid = true;
            waypoint_target = target;
            waypoint_origin = from;
            waypoint_confirm_remaining = waypoint_confirm_timeout;
            waypoint_retry_remaining = waypoint_retry_delay;
            set_status(VICTORY_MENU_INFO, "Araçla ışınlanma gönderildi. Varış kontrol ediliyor");
            break;
        }
        set_status(VICTORY_MENU_BAD, "Işınlanmak için araçtan in veya animasyonun bitmesini bekle");
        break;
    case VICTORY_GAME_OUT_OF_WORLD:
        set_status(VICTORY_MENU_BAD, "İşaretli nokta haritanin dışında");
        break;
    default:
        set_status(VICTORY_MENU_BAD, "Karakter taşınamadı");
        break;
    }
}

void VICTORY_MOD_CALL teleport_value(void*, char* out, size_t size) {
    locked(VICTORY_GAME_FEATURE_PLAYER, out, size);
}

// ---------------------------------------------------------------------------
// God mode, unlimited ammo and jam their guns
// ---------------------------------------------------------------------------

void VICTORY_MOD_CALL god_activate(void*) {
    const bool on = !game->god_mode();
    if (game->set_god_mode(on) != VICTORY_GAME_OK) {
        set_status(VICTORY_MENU_BAD, "Ölümsüzlük bu oyun sürümünde kullanılamıyor (6AF783D4)");
        return;
    }
    victory_counters counters{};
    game->god_mode_counters(&counters);
    set_status(on ? VICTORY_MENU_GOOD : VICTORY_MENU_INFO, "Ölümsüzlük %s (engellenen darbe: %u/%u)", on ? "AÇIK" : "KAPALI",
        counters.acted, counters.seen);
}

void VICTORY_MOD_CALL god_value(void*, char* out, size_t size) {
    if (locked(VICTORY_GAME_FEATURE_GOD_MODE, out, size)) {
        return;
    }
    if (game->god_mode()) {
        victory_counters counters{};
        game->god_mode_counters(&counters);
        local_format(out, size, "AÇIK  (%u/%u engellendi)", counters.acted, counters.seen);
    } else {
        local_format(out, size, "KAPALI");
    }
}

void VICTORY_MOD_CALL ammo_activate(void*) {
    const bool on = !game->unlimited_ammo();
    if (game->set_unlimited_ammo(on) != VICTORY_GAME_OK) {
        set_status(VICTORY_MENU_BAD, "Sınırsız mermi bu oyun sürümünde kullanılamıyor (6AF783D4)");
        return;
    }
    set_status(VICTORY_MENU_GOOD, on ? "Sınırsız mermi açık. Silahlarının mermisi azalmıyor" : "Sınırsız mermi kapalı");
}

// The jam calls came after the first hosts: an older host has no such members.
bool jam_supported() {
    return VICTORY_GAME_API_HAS(game, jam_guns_counters);
}

void VICTORY_MOD_CALL jam_activate(void*) {
    if (!jam_supported()) {
        set_status(VICTORY_MENU_BAD, "Diğer silahları etkisiz bırakmak için gta6-mod-sdk.dll dosyasını güncelle");
        return;
    }
    const bool on = !game->jam_guns();
    if (game->set_jam_guns(on) != VICTORY_GAME_OK) {
        set_status(VICTORY_MENU_BAD, "Diğer silahları etkisiz bırakma bu sürümde kullanılamıyor (6AF783D4)");
        return;
    }
    set_status(VICTORY_MENU_GOOD, on ? "Diğer karakterlerin silahları mermisiz kalıyor" : "Diğer karakterlerin silahları normale döndü");
}

void VICTORY_MOD_CALL jam_value(void*, char* out, size_t size) {
    if (!jam_supported()) {
        local_format(out, size, "YENİ SDK GEREKLİ");
        return;
    }
    if (locked(VICTORY_GAME_FEATURE_UNLIMITED_AMMO, out, size)) {
        return;
    }
    if (game->jam_guns()) {
        victory_counters counters{};
        game->jam_guns_counters(&counters);
        local_format(out, size, "AÇIK  (%u/%u boşaltıldı)", counters.acted, counters.seen);
    } else {
        local_format(out, size, "KAPALI");
    }
}

void VICTORY_MOD_CALL ammo_value(void*, char* out, size_t size) {
    if (locked(VICTORY_GAME_FEATURE_UNLIMITED_AMMO, out, size)) {
        return;
    }
    if (game->unlimited_ammo()) {
        victory_counters counters{};
        game->unlimited_ammo_counters(&counters);
        local_format(out, size, "AÇIK  (%u/%u korundu)", counters.acted, counters.seen);
    } else {
        local_format(out, size, "KAPALI");
    }
}

// ---------------------------------------------------------------------------
// Wanted: one setting out of three
// ---------------------------------------------------------------------------

constexpr const char* wanted_descriptions[3] = {
    "Polis normal şekilde davranır.",
    "Polis seni görürse yıldız verebilir ve silahını bildirebilir. Yüzünü ve kıyafetini tanıyamaz.",
    "Suçlar kaydedilmez, kovalamaca biter. Seni gören polis bir yanıp sönen yıldız verebilir. Riskli bölgeler kalır.",
};

// Hide Clothes and Face only keeps the police from learning who the player is; it cannot make them
// forget. So while they are after the player, or know them here, it is skipped and the step goes
// on to the next setting in the direction asked for: Never wanted (which ends the chase, and
// leaves the title's heat zone behind) or back to Normal.
void set_wanted(victory_wanted_mode wanted, int direction) {
    if (!game->available(VICTORY_GAME_FEATURE_WANTED)) {
        set_status(VICTORY_MENU_BAD, "Aranma ayarı bu oyun sürümünde kullanılamıyor (6AF783D4)");
        return;
    }
    victory_wanted_status wanted_status{};
    const bool status_ok = game->wanted_status(&wanted_status) == VICTORY_GAME_OK;
    bool skipped = false;
    if (wanted == VICTORY_WANTED_HIDE_IDENTITY && (!status_ok || wanted_status.police_engaged)) {
        skipped = true;
        wanted = direction < 0 ? VICTORY_WANTED_NORMAL : VICTORY_WANTED_NEVER;
    }
    if (wanted == game->wanted_mode()) {
        if (skipped) {
            set_status(VICTORY_MENU_BAD,
                "Polis peşinde veya seni burada tanıyor. Kimliğini gizleyemezsin");
        }
        return;
    }
    const auto result=game->set_wanted_mode(wanted);
    if (result!=VICTORY_GAME_OK) {
        set_status(VICTORY_MENU_BAD, result==VICTORY_GAME_UNAVAILABLE ?
            "Aranma ayarı bu oyun sürümünde kullanılamıyor (6AF783D4)" :
            "Aranma modu değiştirilemedi");
        return;
    }
    switch (wanted) {
    case VICTORY_WANTED_NORMAL:
        set_status(VICTORY_MENU_GOOD, "Aranma: Normal");
        break;
    case VICTORY_WANTED_HIDE_IDENTITY:
        set_status(VICTORY_MENU_GOOD, "Aranma: Kimlik gizli. Polis yüzünü ve kıyafetini tanıyamaz");
        break;
    case VICTORY_WANTED_NEVER:
        set_status(VICTORY_MENU_GOOD, skipped
            ? "Aranma kapalı. Polis seni tanıdığı için kimlik gizleme atlandı"
            : "Aranma kapalı. Suçların kayda geçmez");
        break;
    }
}

// Left/Right stop at the ends; Enter goes round.
void step_wanted(int direction, bool wrap) {
    int next = static_cast<int>(game->wanted_mode()) + (direction < 0 ? -1 : 1);
    if (wrap) {
        next = (next + 3) % 3;
    } else if (next < 0 || next > 2) {
        return;
    }
    set_wanted(static_cast<victory_wanted_mode>(next), direction);
}

void VICTORY_MOD_CALL wanted_activate(void*) {
    step_wanted(1, true);
}

void VICTORY_MOD_CALL wanted_adjust(void*, int direction, int, int repeat) {
    if (!repeat) { // one step for each press; holding the key does not spin through
        step_wanted(direction, true);
    }
}

void VICTORY_MOD_CALL wanted_value(void*, char* out, size_t size) {
    if (locked(VICTORY_GAME_FEATURE_WANTED, out, size)) {
        return;
    }
    victory_wanted_status wanted_status{};
    const bool readable = game->wanted_status(&wanted_status) == VICTORY_GAME_OK;
    switch (game->wanted_mode()) {
    case VICTORY_WANTED_NEVER:
        local_format(out, size, "< Aranma kapalı (%u suç, %u kovalamaca önlendi) >", wanted_status.crimes_dropped,
            wanted_status.chases_ended);
        break;
    case VICTORY_WANTED_HIDE_IDENTITY:
        local_format(out, size, "< Kimlik gizli (%u kayıt silindi) >", wanted_status.identity_wipes);
        break;
    default:
        if (!readable) {
            local_format(out, size, "< Normal >");
        } else {
            local_format(out, size, wanted_status.police_engaged ? "< Normal (seviye %d, polis peşinde) >"
                                                                 : "< Normal (seviye %d) >", wanted_status.level);
        }
        break;
    }
}

const char* VICTORY_MOD_CALL wanted_describe(void*) {
    return wanted_descriptions[std::clamp(static_cast<int>(game->wanted_mode()), 0, 2)];
}

// ---------------------------------------------------------------------------
// Money
// ---------------------------------------------------------------------------

int remaining_to_limit(int64_t current, int limit) {
    if (wallet_result != VICTORY_GAME_OK) {
        return limit;
    }
    return static_cast<int>(std::clamp<int64_t>(static_cast<int64_t>(limit) - current, 0, limit));
}

int clamped_limited_amount(int selected, int max_add) {
    const int min_add = (std::min)(money_step_small, max_add);
    return std::clamp(selected, min_add, max_add);
}

bool refresh_money_balance() {
    wallet_result = game->wallet(&wallet);
    if (wallet_result == VICTORY_GAME_OK) return true;
    set_status(VICTORY_MENU_BAD, "Bakiye okunamadı. Para eklenmedi.");
    return false;
}

void VICTORY_MOD_CALL money_activate(void*) {
    if (!refresh_money_balance()) return;
    const int amount = clamped_limited_amount(money_amount, remaining_to_limit(wallet.cash, cash_limit));
    if (amount <= 0) {
        set_status(VICTORY_MENU_INFO, "Nakit zaten üst sınırda");
        refresh_info();
        return;
    }
    int64_t before = 0;
    int64_t after = 0;
    switch (game->add_cash(amount, &before, &after)) {
    case VICTORY_GAME_PARTIAL:
        set_status(VICTORY_MENU_BAD, "İşlem doğrulanamadı. Tekrar denemeden önce bakiyeyi kontrol et.");
        break;
    case VICTORY_GAME_OK: {
        char before_text[48];
        char after_text[48];
        format_money(before_text, sizeof(before_text), before);
        format_money(after_text, sizeof(after_text), after);
        // The HUD counter itself only redraws on a real transaction.
        set_status(VICTORY_MENU_GOOD, "Nakit %s -> %s (ekrandaki tutar sonraki alışverişte güncellenir)", before_text,
            after_text);
        break;
    }
    case VICTORY_GAME_UNAVAILABLE:
        set_status(VICTORY_MENU_BAD, "Cüzdan bu oyun sürümünde kullanılamıyor (6AF783D4)");
        break;
    case VICTORY_GAME_NO_PLAYER:
        set_status(VICTORY_MENU_BAD, "Para eklemek için hikâye moduna gir");
        break;
    case VICTORY_GAME_NOT_READY:
        set_status(VICTORY_MENU_BAD, "Envanter henüz hazır değil. Biraz sonra tekrar dene");
        break;
    case VICTORY_GAME_NO_CASH_ITEM:
        set_status(VICTORY_MENU_BAD, "Cüzdanda nakit bulunamadı. Önce biraz para kazan veya yerden al");
        break;
    case VICTORY_GAME_AT_LIMIT:
        set_status(VICTORY_MENU_INFO, "Nakit zaten üst sınırda");
        break;
    case VICTORY_GAME_FAULT:
        set_status(VICTORY_MENU_BAD, "Cüzdan hatası. Ayrıntılar gta6-mod-sdk.log dosyasında");
        break;
    default:
        set_status(VICTORY_MENU_BAD, "Nakit değiştirilemedi. Ayrıntılar gta6-mod-sdk.log dosyasında");
        break;
    }
    refresh_info();
}

void VICTORY_MOD_CALL money_adjust(void*, int direction, int large, int) {
    const int step = large ? money_step_large : money_step_small;
    const int max_add = remaining_to_limit(wallet.cash, cash_limit);
    money_amount = clamped_limited_amount(clamped_limited_amount(money_amount, max_add) + direction * step, max_add);
}

void VICTORY_MOD_CALL money_value(void*, char* out, size_t size) {
    if (locked(VICTORY_GAME_FEATURE_WALLET, out, size)) {
        return;
    }
    char money[48];
    format_money(money, sizeof(money), clamped_limited_amount(money_amount, remaining_to_limit(wallet.cash, cash_limit)));
    local_format(out, size, "<  %s  >", money);
}

// A deposit through the game's own transaction (PlayerVitals), so the money can be spent, withdrawn and transferred.
// Writing the balance, as add_bank does, only changed what the game shows.
bool bank_pending = false;
int bank_max_add() {
    return (std::min)(money_amount_max, remaining_to_limit(wallet.accounts, bank_limit));
}
void VICTORY_MOD_CALL bank_activate(void*) {
    static auto deposit = vitals_export<int (*)(int64_t)>("bankDeposit");
    if (!deposit) deposit = vitals_export<int (*)(int64_t)>("bankDeposit");
    if (!deposit) {
        set_status(VICTORY_MENU_BAD, "Bankaya para eklemek için PlayerVitals.dll dosyasını güncelle");
        return;
    }
    if (bank_pending) {
        set_status(VICTORY_MENU_INFO, "Önceki işlem sürüyor");
        return;
    }
    if (!refresh_money_balance()) return;
    const int amount = clamped_limited_amount(bank_amount, bank_max_add());
    if (amount <= 0) {
        set_status(VICTORY_MENU_INFO, "Banka bakiyesi zaten üst sınırda");
        refresh_info();
        return;
    }
    if (deposit(amount) != 1) {
        set_status(VICTORY_MENU_BAD, "Para eklemek için hikâye moduna gir");
        return;
    }
    bank_pending = true;
    set_status(VICTORY_MENU_INFO, "Para bankaya yatırılıyor...");
}
void update_bank() {
    if (!bank_pending) return;
    static auto result = vitals_export<int (*)(int64_t*, int64_t*)>("bankDepositResult");
    int64_t before = 0, after = 0;
    const int done = result ? result(&before, &after) : -6;
    if (!done) return;
    bank_pending = false;
    if (done == 1) {
        char before_text[48];
        char after_text[48];
        format_money(before_text, sizeof(before_text), before);
        format_money(after_text, sizeof(after_text), after);
        set_status(VICTORY_MENU_GOOD, "Banka %s -> %s", before_text, after_text);
    } else if (done == -4) {
        set_status(VICTORY_MENU_INFO, "Hesap şimdilik dolu. Oyunun hesap sınırı hikâyede ilerledikçe artar");
    } else if (done == -7) {
        set_status(VICTORY_MENU_INFO, "Banka bakiyesi zaten üst sınırda");
    } else {
        set_status(VICTORY_MENU_BAD, done == -1 ? "Envanter henüz hazır değil. Biraz sonra tekrar dene" :
            done == -2 ? "Oyun ödemeyi kabul etmedi" :
            done == -5 ? "İşlem doğrulanamadı. Tekrar denemeden önce bakiyeyi kontrol et." :
            done == -6 ? "Cüzdan bu oyun sürümünde kullanılamıyor (6AF783D4)" :
            "Banka hatası. Bu oturumda tekrar deneme");
    }
    refresh_info();
}

void VICTORY_MOD_CALL bank_adjust(void*, int direction, int large, int) {
    const int step = large ? money_step_large : money_step_small;
    const int max_add = bank_max_add();
    bank_amount = clamped_limited_amount(clamped_limited_amount(bank_amount, max_add) + direction * step, max_add);
}

void VICTORY_MOD_CALL bank_value(void*, char* out, size_t size) {
    if (locked(VICTORY_GAME_FEATURE_WALLET, out, size)) {
        return;
    }
    char money[48];
    format_money(money, sizeof(money), clamped_limited_amount(bank_amount, bank_max_add()));
    local_format(out, size, "<  %s  >", money);
}

void VICTORY_MOD_CALL stash_activate(void*) {
    if (!VICTORY_GAME_API_HAS(game, add_stash) || !game->add_stash) {
        set_status(VICTORY_MENU_BAD, "Depoya para eklemek için gta6-mod-sdk.dll dosyasını güncelle");
        return;
    }
    if (!refresh_money_balance()) return;
    const int amount = clamped_limited_amount(stash_amount, remaining_to_limit(wallet.bank, stash_limit));
    if (amount <= 0) {
        set_status(VICTORY_MENU_INFO, "Depo bakiyesi zaten üst sınırda");
        refresh_info();
        return;
    }
    int64_t before = 0;
    int64_t after = 0;
    switch (game->add_stash(amount, &before, &after)) {
    case VICTORY_GAME_PARTIAL:
        set_status(VICTORY_MENU_BAD, "İşlem doğrulanamadı. Tekrar denemeden önce bakiyeyi kontrol et.");
        break;
    case VICTORY_GAME_OK: {
        char before_text[48];
        char after_text[48];
        format_money(before_text, sizeof(before_text), before);
        format_money(after_text, sizeof(after_text), after);
        set_status(VICTORY_MENU_GOOD, "Depo %s -> %s (ekrandaki tutar sonraki işlemde güncellenir)", before_text,
            after_text);
        break;
    }
    case VICTORY_GAME_UNAVAILABLE:
        set_status(VICTORY_MENU_BAD, "Cüzdan bu oyun sürümünde kullanılamıyor (6AF783D4)");
        break;
    case VICTORY_GAME_NO_PLAYER:
        set_status(VICTORY_MENU_BAD, "Para eklemek için hikâye moduna gir");
        break;
    case VICTORY_GAME_NOT_READY:
        set_status(VICTORY_MENU_BAD, "Envanter henüz hazır değil. Biraz sonra tekrar dene");
        break;
    case VICTORY_GAME_NO_CASH_ITEM:
        set_status(VICTORY_MENU_BAD, "Depoda para öğesi bulunamadı");
        break;
    case VICTORY_GAME_AT_LIMIT:
        set_status(VICTORY_MENU_INFO, "Depo bakiyesi zaten üst sınırda");
        break;
    case VICTORY_GAME_FAULT:
        set_status(VICTORY_MENU_BAD, "Depo hatası. Ayrıntılar gta6-mod-sdk.log dosyasında");
        break;
    default:
        set_status(VICTORY_MENU_BAD, "Depo bakiyesi değiştirilemedi. Ayrıntılar gta6-mod-sdk.log dosyasında");
        break;
    }
    refresh_info();
}

void VICTORY_MOD_CALL stash_adjust(void*, int direction, int large, int) {
    const int step = large ? money_step_large : money_step_small;
    const int max_add = remaining_to_limit(wallet.bank, stash_limit);
    stash_amount = clamped_limited_amount(clamped_limited_amount(stash_amount, max_add) + direction * step, max_add);
}

void VICTORY_MOD_CALL stash_value(void*, char* out, size_t size) {
    if (locked(VICTORY_GAME_FEATURE_WALLET, out, size)) {
        return;
    }
    char money[48];
    format_money(money, sizeof(money), clamped_limited_amount(stash_amount, remaining_to_limit(wallet.bank, stash_limit)));
    local_format(out, size, "<  %s  >", money);
}

// ---------------------------------------------------------------------------
// Weapons
// ---------------------------------------------------------------------------

// Translate generic catalog terms for display only. Keep the model and its game ID intact.
std::string weapon_display_name(const victory_weapon_info& weapon) {
    // Some catalog entries share a label or lack a localized game string.
    // Match the weapon type so changing the catalog order does not change its name.
    switch (weapon.type) {
    case 0xDC972F17: return "Boru anahtarı (A)";
    case 0x2ADA4BA0: return "Boru anahtarı (B)";
    case 0xE107D85A: return "Boru anahtarı";
    case 0xF59F9D17: return "Çatal çekiç (01A)";
    case 0x573FE73A: return "Çatal çekiç (03A)";
    case 0xDFD9E0BA: return "Çekiç";
    case 0xC2D160A6: return "Alet çekici (03A)";
    case 0x6531E559: return "Somun anahtarı (A)";
    case 0x535741A4: return "Somun anahtarı (B)";
    case 0x673FE88A: return "Golf sopası";
    case 0x0208AC5F: return "Golf sopası (driver)";
    case 0x2B14D923: return "Golf sopası (demir)";
    case 0x1D1EABBB: return "Golf sopası (pata)";
    case 0x74FBF8D2: return "Mini golf patası";
    case 0x6D3C24F6: return "Golf sopası (wedge)";
    case 0xF575FF13: return "Sustalı (standart)";
    case 0xA13BCF8E: return "Taarruz tüfeği (hikâye sürümü)";
    case 0x7F0243FE: return "Tabanca (hikâye sürümü)";
    case 0xE33BF980: return "Pompalı tüfek (hikâye sürümü)";
    case 0x5DDF8E20: return "Güdümlü roketatar";
    }
    const char* raw = weapon.name;
    struct Term { const char* source; const char* display; };
    static constexpr Term terms[] = {
        {"Heavy Pistol","Ağır tabanca"},{"Combat Pistol","Muharebe tabancası"},
        {"Pistol","Tabanca"},{"Pistolet","Tabanca"},{"Revolver","Altıpatlar"},
        {"Assault Rifle","Piyade tüfeği"},{"Sniper Rifle","Keskin nişancı tüfeği"},
        {"Carbine Rifle","Karabina"},{"Pump Shotgun","Pompalı tüfek"},
        {"Sawed-Off Shotgun","Kesik namlulu tüfek"},{"Shotgun","Av tüfeği"},
        {"Submachine Gun","Hafif makineli silah"},{"Machine Gun","Makineli tüfek"},
        {"Rifle","Tüfek"},{"Knife","Bıçak"},{"Couteau","Bıçak"},{"Machete","Pala"},
        {"Baseball Bat","Beyzbol sopası"},{"Crowbar","Levye"},{"Hammer","Çekiç"},
        {"Flashlight","El feneri"},{"Grenade","El bombası"},{"Smoke Grenade","Sis bombası"},
        {"Tear Gas","Göz yaşartıcı gaz"},{"Molotov Cocktail","Molotof kokteyli"},
        {"Pipe","Boru"},{"Pipe Wrench","Boru anahtarı"},{"Wrench","Somun anahtarı"},
        {"Aluminum Bat","Alüminyum sopa"},{"Cleaver","Satır"},{"Combat Knife","Muharebe bıçağı"},
        {"Hunting Knife","Av bıçağı"},{"Diving Knife","Dalış bıçağı"},{"EDC Knife","Gündelik bıçak"},
        {"Bushcraft Knife","Kamp bıçağı"},{"Survival Knife","Hayatta kalma bıçağı"},
        {"Switchblade","Sustalı"},{"Brass Knuckles","Muşta"},{"Mallet","Tokmak"},
        {"Pool Cue","Bilardo ıstakası"},{"Spade","Kürek"},{"Club Hammer","Balyoz"},
        {"Torque Wrench","Tork anahtarı"},{"Metal Detector","Metal dedektörü"},
        {"Sticky Bomb","Yapışkan bomba"},{"Flash Grenade","Flaş bombası"},
        {"Frag Grenade","Parça tesirli el bombası"},{"Molotov","Molotof"},
        {"Unarmed","Silahsız"},{"Hammer (Hammer Lady)","Çekiç (Hammer Lady)"},
        {"Shovel (02A)","Kürek (Shovel 02A)"},{"Spade (02A)","Bel küreği (Spade 02A)"},
        {"Throwable item (default)","Fırlatılabilir eşya (varsayılan)"},
        {"High-tech binoculars","Gelişmiş dürbün"}
    };
    if (!weapon_names::usable(raw)) {
        raw=weapon_names::find(weapon.type);
        if (!raw) {
            char id[9]{};
            std::snprintf(id,sizeof(id),"%08X",weapon.type);
            return std::string(local_text("Adı bilinmeyen silah"))+" ("+id+")";
        }
    }
    std::string name(raw);
    for (const auto& term : terms)
        if (_stricmp(raw,term.source)==0) return local_text(term.display);
    // Parentheses in a catalog name can describe the weapon after its proper name.
    auto start=name.rfind(" (");
    if(start!=std::string::npos && name.back()==')') {
        auto kind=name.substr(start+2,name.size()-start-3);
        for(const auto& term : terms)
            if(_stricmp(kind.c_str(),term.source)==0)
                return name.substr(0,start)+" ("+local_text(term.display)+")";
    }
    return name;
}

void give_weapon_at(uint32_t index) {
    if (!game->available(VICTORY_GAME_FEATURE_WEAPONS)) {
        set_status(VICTORY_MENU_BAD, "Silah verme bu oyun sürümünde kullanılamıyor (6AF783D4)");
        return;
    }
    if (weapon_give_pending || weapon_check_timer > 0.0f) {
        set_status(VICTORY_MENU_INFO, "Önceki silah işlemi sürüyor");
        return;
    }
    victory_weapon_info weapon{};
    if (game->weapon_info(index, &weapon) != VICTORY_GAME_OK) {
        set_status(VICTORY_MENU_INFO, "Silah listesi oyuna girince yüklenir");
        return;
    }
    if (game->give_weapon(weapon.type, weapon_rounds) != VICTORY_GAME_PENDING) {
        set_status(VICTORY_MENU_BAD, "%s şu anda verilemiyor", weapon_display_name(weapon).c_str());
        return;
    }
    weapon_checked = weapon;
    weapon_give_pending = true;
    weapon_check_timer = 0.0f;
    set_status(VICTORY_MENU_INFO, "%s veriliyor...", weapon_display_name(weapon).c_str());
}

void VICTORY_MOD_CALL weapon_adjust(void*, int direction, int large, int) {
    const uint32_t count = game->weapon_count();
    if (!count) {
        return;
    }
    const uint32_t step = (std::min)(large ? 10u : 1u, count);
    selected_weapon = (selected_weapon % count + count + (direction > 0 ? step : count - step)) % count;
}

void VICTORY_MOD_CALL weapon_value(void*, char* out, size_t size) {
    if (locked(VICTORY_GAME_FEATURE_WEAPONS, out, size)) {
        return;
    }
    const uint32_t count = game->weapon_count();
    victory_weapon_info weapon{};
    if (!count || game->weapon_info(selected_weapon % count, &weapon) != VICTORY_GAME_OK) {
        local_format(out, size, "yükleniyor...");
        return;
    }
    local_format(out, size, "<  %s  (%u/%u)  >", weapon_display_name(weapon).c_str(), selected_weapon % count + 1, count);
}
void VICTORY_MOD_CALL weapon_activate(void*) { give_weapon_at(selected_weapon); }

// What the game's catalog says about the selected weapon: class, maker, calibre and firing mode.
const char* weapon_facts(uint32_t type) {
    static char text[256];
    const auto* info = weapon_info::find(type);
    if (!info) return nullptr;
    text[0] = 0;
    for (const char* part : {info->cls, info->maker, info->caliber, info->fire}) {
        if (!*part) continue;
        const size_t used = std::strlen(text);
        std::snprintf(text + used, sizeof(text) - used, "%s%s", used ? "  |  " : "", local_text(part));
    }
    return text[0] ? text : nullptr;
}
const char* VICTORY_MOD_CALL weapon_describe(void*) {
    const uint32_t count = game->weapon_count();
    victory_weapon_info weapon{};
    return count && game->weapon_info(selected_weapon % count, &weapon) == VICTORY_GAME_OK ? weapon_facts(weapon.type) : nullptr;
}

// The Player page lists weapons by class (gta6master's classes); the home page keeps the whole list.
int weapon_class = 0;
uint32_t class_weapon = 0; // position inside the chosen class
std::vector<uint32_t> class_members(int cls) {
    std::vector<uint32_t> members;
    const uint32_t count = game->weapon_count();
    for (uint32_t i = 0; i < count; ++i) {
        victory_weapon_info weapon{};
        if (game->weapon_info(i, &weapon) == VICTORY_GAME_OK && weapon_classes::of(weapon.type) == cls) members.push_back(i);
    }
    return members;
}
void VICTORY_MOD_CALL weapon_class_adjust(void*, int direction, int, int) {
    constexpr int classes = static_cast<int>(std::size(weapon_classes::names));
    // Classes the game's list has nothing for are skipped.
    for (int tries = 0; tries < classes; ++tries) {
        weapon_class = (weapon_class + (direction > 0 ? 1 : classes - 1)) % classes;
        if (!class_members(weapon_class).empty()) break;
    }
    class_weapon = 0;
}
void VICTORY_MOD_CALL weapon_class_value(void*, char* out, size_t size) {
    if (locked(VICTORY_GAME_FEATURE_WEAPONS, out, size)) return;
    local_format(out, size, "<  %s  (%u)  >", weapon_classes::names[weapon_class],
        static_cast<unsigned>(class_members(weapon_class).size()));
}
void VICTORY_MOD_CALL class_weapon_activate(void*) {
    const auto members = class_members(weapon_class);
    if (members.empty()) { set_status(VICTORY_MENU_INFO, "Bu sınıfta silah yok"); return; }
    give_weapon_at(members[class_weapon % members.size()]);
}
void VICTORY_MOD_CALL class_weapon_adjust(void*, int direction, int large, int) {
    const auto count = static_cast<uint32_t>(class_members(weapon_class).size());
    if (!count) return;
    const uint32_t step = (std::min)(large ? 10u : 1u, count);
    class_weapon = (class_weapon % count + count + (direction > 0 ? step : count - step)) % count;
}
void VICTORY_MOD_CALL class_weapon_value(void*, char* out, size_t size) {
    if (locked(VICTORY_GAME_FEATURE_WEAPONS, out, size)) return;
    const auto members = class_members(weapon_class);
    victory_weapon_info weapon{};
    if (members.empty() || game->weapon_info(members[class_weapon % members.size()], &weapon) != VICTORY_GAME_OK) {
        local_format(out, size, game->weapon_count() ? "yok" : "yükleniyor...");
        return;
    }
    local_format(out, size, "<  %s  (%u/%u)  >", weapon_display_name(weapon).c_str(),
        static_cast<unsigned>(class_weapon % members.size() + 1), static_cast<unsigned>(members.size()));
}

const char* VICTORY_MOD_CALL class_weapon_describe(void*) {
    const auto members = class_members(weapon_class);
    victory_weapon_info weapon{};
    return !members.empty() && game->weapon_info(members[class_weapon % members.size()], &weapon) == VICTORY_GAME_OK
        ? weapon_facts(weapon.type) : nullptr;
}

// The give runs on the game's next update; the game then equips through a deferred transaction.
int inventory_control(int operation,uint32_t type=0) {
    auto module=GetModuleHandleW(L"PlayerVitals.dll");
    using Fn=int(*)(int,uint32_t);
    const auto fn=module ? reinterpret_cast<Fn>(GetProcAddress(module,"inventoryControl")) : nullptr;
    return fn ? fn(operation,type) : 0;
}
struct Supply { const char* label; const char* lookup[4]; };
constexpr Supply supplies[] = {
    {"Sigara", {"consumable_pocket_cigarettes_001","Cigarettes","Cigarette","Sigara"}},
    {"Adrenalin", {"consumable_pocket_bullshark_001","Adrenaline","Adrenalin"}},
    {"Zombix", {"consumable_pocket_pills_001","Zombix","Painkillers","Ağrı kesici"}},
    {"Bandaj", {"Bandage","Bandaj"}},
    {"Macizo puro", {"consumable_pocket_cigars_001","Macizo Cigar","Macizo puro"}},
    {"Driip vape", {"consumable_pocket_vape_001","Driip Vape"}},
    {"Pure Manifestick", {"consumable_pocket_manifestick_002","Pure Manifestick"}},
    {"Vitality Manifestick", {"consumable_pocket_manifestick_001","Vitality Manifestick"}},
};
constexpr Supply equipment[] = {
    {"Paraşüt", {"tool_parachute_backpack","Parachute","Paraşüt"}},
    {"Polis tarayıcı", {"tool_police_scanner","Police Scanner","Polis tarayıcı"}},
    {"Key Cloner", {"tool_key_cloner","Key Cloner"}},
};
template<auto& list> int supply_index=0;
const Supply* pending_supply=nullptr;
size_t supply_query=0;
bool supply_submitted=false;
bool supply_sdk_pending=false;
uint32_t supply_type=0;
int supply_before_count=-1;
float supply_check_timer=0.0f;
template<auto& list>
void VICTORY_MOD_CALL supply_adjust(void*,int direction,int,int) {
    constexpr int count=static_cast<int>(std::size(list));
    auto& index=supply_index<list>;
    index=(index+direction%count+count)%count;
}
template<auto& list>
void VICTORY_MOD_CALL supply_value(void*,char* out,size_t n) {
    local_format(out,n,"< %s >",local_text(list[supply_index<list>].label));
}
template<auto& list>
void VICTORY_MOD_CALL supply_activate(void*) {
    if (pending_supply) { set_status(VICTORY_MENU_INFO,"Önceki eşya işlemi sürüyor"); return; }
    if (!VICTORY_GAME_API_HAS(game,find_item) || !game->find_item) {
        set_status(VICTORY_MENU_BAD,"Bu SDK eşya kataloğunu desteklemiyor");return;
    }
    pending_supply=&list[supply_index<list>];
    supply_query=0;
    supply_submitted=false;
    supply_sdk_pending=false;
    supply_type=0;
    supply_before_count=-1;
    supply_check_timer=0.0f;
    set_status(VICTORY_MENU_INFO,"%s katalogda aranıyor",local_text(pending_supply->label));
}
void update_supply(float delta) {
    if (!pending_supply) return;
    const char* label=local_text(pending_supply->label);
    if(supply_sdk_pending) {
        const auto result=game->give_item_result(nullptr);
        if(result==VICTORY_GAME_PENDING) return;
        supply_sdk_pending=false;
        if(result==VICTORY_GAME_OK) {
            supply_submitted=true;
            supply_check_timer=1.5f;
            set_status(VICTORY_MENU_INFO,"%s envantere ekleniyor...",label);
            return;
        }
        inventory_control(4,0);
        set_status(VICTORY_MENU_BAD,"%s envantere eklenemedi",label);
    } else if(supply_submitted) {
        if(supply_check_timer>0.0f) {
            const int current=inventory_control(4,supply_type);
            if(supply_before_count<0 && current>=0) supply_before_count=current;
            if(supply_before_count>=0 && current>supply_before_count) {
                inventory_control(4,0);
                set_status(VICTORY_MENU_GOOD,"%s envantere eklendi (+1)",label);
                pending_supply=nullptr;
                return;
            }
            supply_check_timer-=delta;
            if(supply_check_timer>0.0f) return;
            inventory_control(4,0);
            if(supply_before_count>=0 && inventory_control(1,supply_type)) {
                supply_check_timer=0.0f;
                return;
            }
            set_status(supply_before_count<0 ? VICTORY_MENU_GOOD : VICTORY_MENU_INFO,
                supply_before_count<0 ? "%s envantere eklendi (+1)" : "%s: miktar artışı doğrulanamadı",label);
            pending_supply=nullptr;
            return;
        }
        const int result=inventory_control(2);
        if (!result)return;
        set_status(result>0 ? VICTORY_MENU_GOOD : VICTORY_MENU_INFO,
            result>0 ? "%s envantere eklendi (+1)" : "%s: miktar artışı doğrulanamadı",label);
    } else {
        const auto& lookup=pending_supply->lookup;
        uint32_t type=0;
        const auto result=game->find_item(lookup[supply_query],&type);
        if(result==VICTORY_GAME_PENDING)return;
        if(result==VICTORY_GAME_INVALID_ARGUMENT && supply_query+1<std::size(lookup) && lookup[supply_query+1]) {
            ++supply_query;
            return;
        }
        if(result==VICTORY_GAME_OK) {
            if(VICTORY_GAME_API_HAS(game,give_item) && game->give_item && game->give_item_result) {
                supply_type=type;
                supply_before_count=inventory_control(4,type);
                if(game->give_item(type,1)==VICTORY_GAME_PENDING) {
                    supply_sdk_pending=true;
                    set_status(VICTORY_MENU_INFO,"%s envantere ekleniyor...",label);
                    return;
                }
                inventory_control(4,0);
            }
            if(inventory_control(1,type)) {
                supply_submitted=true;
                set_status(VICTORY_MENU_INFO,"%s envantere ekleniyor...",label);
                return;
            }
        }
        set_status(VICTORY_MENU_INFO,result==VICTORY_GAME_INVALID_ARGUMENT ?
            "%s bu adla katalogda bulunamadı" : "%s: karakter veya katalog hazır değil",label);
    }
    pending_supply=nullptr;
}
bool hand_attempted=false;
void update_weapon_give(float delta) {
    if (weapon_give_pending) {
        const victory_game_result result = game->give_weapon_result(nullptr);
        if (result == VICTORY_GAME_PENDING) {
            return;
        }
        weapon_give_pending = false;
        if (result == VICTORY_GAME_OK) {
            weapon_check_timer = 2.5f;
            hand_attempted=false;
            inventory_control(0,weapon_checked.type);
            set_status(VICTORY_MENU_INFO, "%s: kuşanma kontrol ediliyor...", weapon_display_name(weapon_checked).c_str());
        } else if (result == VICTORY_GAME_NO_PLAYER) {
            set_status(VICTORY_MENU_BAD, "Karakter henüz hazır değil");
        } else if (result == VICTORY_GAME_REFUSED) {
            set_status(VICTORY_MENU_BAD, "%s: oyun bu silahı vermedi", weapon_display_name(weapon_checked).c_str());
        } else {
            set_status(VICTORY_MENU_BAD, "%s verilirken hata oluştu. Silah verme kapatıldı (gta6-mod-sdk.log)",
                weapon_display_name(weapon_checked).c_str());
        }
        return;
    }
    if (weapon_check_timer <= 0.0f) {
        return;
    }
    const int sdk_equipped = game->weapon_equipped(weapon_checked.type);
    const bool equipped = sdk_equipped == 1 || inventory_control(3, weapon_checked.type) == 1;
    weapon_check_timer -= delta;
    if (!hand_attempted && !equipped && weapon_check_timer<=1.4f) {
        hand_attempted=true;
        inventory_control(0,weapon_checked.type);
    }
    if (equipped) {
        weapon_check_timer = 0.0f;
        set_status(VICTORY_MENU_GOOD, "%s kuşanıldı", weapon_display_name(weapon_checked).c_str());
    } else if (weapon_check_timer <= 0.0f) {
        set_status(VICTORY_MENU_INFO, "%s: verme isteği işlendi, kuşanma doğrulanamadı",
            weapon_display_name(weapon_checked).c_str());
    }
}

// ---------------------------------------------------------------------------
// Vehicles (the row is hidden while the SDK keeps spawning switched off)
// ---------------------------------------------------------------------------

const char* vehicle_display_name(uint32_t hash) {
    const vehicle_name* begin = std::begin(vehicle_names);
    const vehicle_name* end = std::end(vehicle_names);
    const vehicle_name* it = std::lower_bound(begin, end, hash,
        [](const vehicle_name& entry, uint32_t key) { return entry.hash < key; });
    return it != end && it->hash == hash ? it->text : nullptr;
}

// Named vehicles alphabetically first, then the unnamed ones by model id.
void refresh_models() {
    const uint32_t previous_id = model_count ? models[selected_model].id : 0;
    size_t count = 0;
    const uint32_t available = game->vehicle_model_count();
    for (uint32_t i = 0; i < available && count < models.size(); ++i) {
        victory_vehicle_model model{};
        if (game->vehicle_model_info(i, &model) == VICTORY_GAME_OK) {
            models[count++] = {model.model_id, vehicle_display_name(model.name_hash)};
        }
    }
    std::sort(models.begin(), models.begin() + static_cast<ptrdiff_t>(count),
        [](const spawnable_model& a, const spawnable_model& b) {
            if ((a.name != nullptr) != (b.name != nullptr)) {
                return a.name != nullptr;
            }
            if (a.name && b.name) {
                return _stricmp(a.name, b.name) < 0;
            }
            return (a.id & 0x3FFFFF) < (b.id & 0x3FFFFF);
        });
    model_count = count;
    selected_model = 0;
    for (size_t i = 0; i < count; ++i) {
        if (models[i].id == previous_id) {
            selected_model = i;
        }
    }
}

int vehicle_spawn_control(int op, int arg1 = 0, int arg2 = 0) {
    auto module = GetModuleHandleW(L"PlayerVitals.dll");
    using Fn = int(*)(int, int, int);
    const auto fn = module ? reinterpret_cast<Fn>(GetProcAddress(module, "vehicleSpawnControl")) : nullptr;
    return fn ? fn(op, arg1, arg2) : 0;
}

int vehicle_spawn_info(int category, int index, uint64_t* model, char* display, int display_cap,
                       char* internal_name, int internal_cap) {
    auto module = GetModuleHandleW(L"PlayerVitals.dll");
    using Fn = int(*)(int, int, uint64_t*, char*, int, char*, int);
    const auto fn = module ? reinterpret_cast<Fn>(GetProcAddress(module, "vehicleSpawnInfo")) : nullptr;
    return fn ? fn(category, index, model, display, display_cap, internal_name, internal_cap) : 0;
}

bool vehicle_spawn_vitals_ready() {
    return vehicle_spawn_control(1, 0, 0) > 0 && vehicle_spawn_control(5, 0, 0) > 0;
}

int VICTORY_MOD_CALL spawn_category_visible(void*) {
    return current_page == extras::Vehicle && vehicle_spawn_vitals_ready();
}

void VICTORY_MOD_CALL spawn_category_adjust(void*, int direction, int, int) {
    const int cats = vehicle_spawn_control(5, 0, 0);
    if (cats <= 0) return;
    spawn_category = (spawn_category % cats + cats + (direction > 0 ? 1 : cats - 1)) % cats;
    spawn_item_index = 0;
}

void VICTORY_MOD_CALL spawn_category_value(void*, char* out, size_t size) {
    const int cats = vehicle_spawn_control(5, 0, 0);
    if (cats <= 0) {
        local_format(out, size, "hazır değil");
        return;
    }
    const int cat = (spawn_category % cats + cats) % cats;
    char name[96]{};
    if (!vehicle_spawn_info(-1, cat, nullptr, name, static_cast<int>(sizeof(name)), nullptr, 0)) {
        local_format(out, size, "hazır değil");
        return;
    }
    local_format(out, size, "<  %s  (%d/%d)  >", local_text(name), cat + 1, cats);
}

int VICTORY_MOD_CALL spawn_visible(void*) {
    return current_page == extras::Vehicle &&
        (vehicle_spawn_vitals_ready() || game->available(VICTORY_GAME_FEATURE_VEHICLES));
}

int VICTORY_MOD_CALL spawn_enter_visible(void*) {
    return current_page == extras::Vehicle && vehicle_spawn_vitals_ready();
}

void VICTORY_MOD_CALL spawn_enter_activate(void*) {
    spawn_enter_vehicle = !spawn_enter_vehicle;
    set_status(VICTORY_MENU_INFO, spawn_enter_vehicle
        ? "Çağrılan araca otomatik binilecek"
        : "Araç kilidi açık olarak yanına bırakılacak");
}

void VICTORY_MOD_CALL spawn_enter_value(void*, char* out, size_t size) {
    local_format(out, size, "%s", local_text(spawn_enter_vehicle ? "AÇIK" : "KAPALI"));
}

int extra_control(int operation, int id=0, int option=0);
// The menu asks for a description only while its row is selected and the menu is open, so this keeps the
// see-through preview of that car alive; it goes when the calls stop.
void preview_vehicle(int index) {
    static int (*preview)(int, int) = nullptr;
    if (!preview) preview = vitals_export<int (*)(int, int)>("vehiclePreview");
    if (preview) preview(spawn_category, index);
}

const char* VICTORY_MOD_CALL spawn_describe(void*) {
    if (vehicle_spawn_vitals_ready()) {
        const int count = vehicle_spawn_control(1, spawn_category, 0);
        if (count > 0) {
            const int idx = (spawn_item_index % count + count) % count;
            if (extra_control(1, extras::VehiclePreview)) preview_vehicle(idx);
            const int kmh = vehicle_spawn_control(7, spawn_category, idx);
            if (kmh > 0) {
                static char desc_buf[200];
                local_format(desc_buf, sizeof(desc_buf),
                    "Seçili aracı önünde oluşturur (Shift: 10 atla) | Maks. hız: ~%d km/sa", kmh);
                return desc_buf;
            }
        }
        return local_text("Seçili aracı önünde oluşturur. Shift ile listede onar onar ilerlersin.");
    }
    return local_text("Seçtiğin aracı yanında oluşturur.");
}

void VICTORY_MOD_CALL spawn_activate(void*) {
    if (vehicle_spawn_vitals_ready()) {
        if (spawn_vitals_pending || vehicle_spawn_control(4, 0, 0)) {
            set_status(VICTORY_MENU_INFO, "Önceki işlem sürüyor");
            return;
        }
        if (!vehicle_spawn_control(0, 0, 0)) {
            set_status(VICTORY_MENU_BAD, "Araç çağırma kullanılamıyor");
            return;
        }
        const int count = vehicle_spawn_control(1, spawn_category, 0);
        if (count <= 0) {
            set_status(VICTORY_MENU_BAD, "Bu sınıfta araç modeli bulunamadı");
            return;
        }
        const int idx = (spawn_item_index % count + count) % count;
        char name[128]{};
        vehicle_spawn_info(spawn_category, idx, nullptr, name, static_cast<int>(sizeof(name)), nullptr, 0);
        const int encoded = (idx & 0xFFFF) | (spawn_enter_vehicle ? 0x10000 : 0);
        const int queued = vehicle_spawn_control(2, spawn_category, encoded);
        if (queued < 0) {
            set_status(VICTORY_MENU_INFO, "Önceki işlem sürüyor");
            return;
        }
        if (queued == 0) {
            set_status(VICTORY_MENU_BAD, "Araç çağırma kullanılamıyor");
            return;
        }
        spawn_vitals_pending = true;
        set_status(VICTORY_MENU_INFO, "%s çağrılıyor...", name[0] ? local_text(name) : local_text("Araç"));
        return;
    }
    if (spawn_pending) {
        set_status(VICTORY_MENU_INFO, "Önceki işlem sürüyor");
        return;
    }
    if (!model_count) refresh_models();
    if (!model_count) {
        set_status(VICTORY_MENU_BAD, "Henüz araç modeli yok. Oyunun park halinde bir araç yerleştirmesini bekle");
        return;
    }
    const spawnable_model& model = models[selected_model];
    if (game->spawn_vehicle(model.id) != VICTORY_GAME_PENDING) {
        set_status(VICTORY_MENU_BAD, "Araç çağırma kullanılamıyor");
        return;
    }
    spawn_pending = true;
    spawn_pending_model = model.id;
    if (model.name) {
        set_status(VICTORY_MENU_INFO, "%s çağrılıyor...", model.name);
    } else {
        set_status(VICTORY_MENU_INFO, "%u numaralı model çağrılıyor...", model.id & 0x3FFFFF);
    }
}

void VICTORY_MOD_CALL spawn_adjust(void*, int direction, int large, int) {
    if (vehicle_spawn_vitals_ready()) {
        const int count = vehicle_spawn_control(1, spawn_category, 0);
        if (count <= 0) return;
        const int step = (std::min)(large ? 10 : 1, count);
        spawn_item_index = (spawn_item_index % count + count + (direction > 0 ? step : count - step)) % count;
        return;
    }
    if (model_count) {
        selected_model = (selected_model + model_count + (direction > 0 ? 1 : model_count - 1)) % model_count;
    }
}

void VICTORY_MOD_CALL spawn_value(void*, char* out, size_t size) {
    if (vehicle_spawn_vitals_ready()) {
        const int count = vehicle_spawn_control(1, spawn_category, 0);
        if (count <= 0) {
            local_format(out, size, "model yüklenmedi");
            return;
        }
        const int idx = (spawn_item_index % count + count) % count;
        char name[128]{};
        if (!vehicle_spawn_info(spawn_category, idx, nullptr, name, static_cast<int>(sizeof(name)), nullptr, 0)) {
            local_format(out, size, "model yüklenmedi");
            return;
        }
        local_format(out, size, "<  %s  (%d/%d)  >", local_text(name), idx + 1, count);
        return;
    }
    if (!model_count) {
        local_format(out, size, "model yüklenmedi");
        return;
    }
    const spawnable_model& model = models[selected_model];
    if (model.name) {
        local_format(out, size, "<  %s  (%zu/%zu)  >", model.name, selected_model + 1, model_count);
    } else {
        local_format(out, size, "<  model %u  (%zu/%zu)  >", model.id & 0x3FFFFF, selected_model + 1, model_count);
    }
}

void update_spawn() {
    if (spawn_vitals_pending) {
        const int done = vehicle_spawn_control(3, 0, 0);
        if (done == 0) {
            if (!vehicle_spawn_control(4, 0, 0)) {
                return;
            }
            return;
        }
        spawn_vitals_pending = false;
        switch (done) {
        case 1:
            set_status(VICTORY_MENU_GOOD, "Araç önünde oluşturuldu (kilidi açıldı)");
            break;
        case 2:
            set_status(VICTORY_MENU_GOOD, "Araç oluşturuldu ve sürücü koltuğuna geçildi");
            break;
        case -1:
            set_status(VICTORY_MENU_BAD, "Araç çağırmak için karakterin hazır olmasını bekle");
            break;
        case -2:
            set_status(VICTORY_MENU_BAD, "Kopyalanacak mevcut veya yakında araç bulunamadı");
            break;
        case -3:
            set_status(VICTORY_MENU_BAD, "Bu araç modeli bu oyun oturumunda kullanılamıyor");
            break;
        case -4:
            set_status(VICTORY_MENU_BAD, "Araç modeli yüklenirken zaman aşımı oluştu");
            break;
        case -5:
            set_status(VICTORY_MENU_BAD, "Oyun aracı reddetti. Başka bir model seç");
            break;
        case -7:
            set_status(VICTORY_MENU_INFO, "Araç oluşturuldu ancak sürücü koltuğuna geçiş doğrulanamadı");
            break;
        case -8:
            set_status(VICTORY_MENU_BAD, "Bu oturumda özel araç görünümü uygulanamıyor");
            break;
        case -9:
            set_status(VICTORY_MENU_BAD, "Hellfire oluşturuldu ancak Devil's Rope görünümü doğrulanamadı");
            break;
        default:
            set_status(VICTORY_MENU_BAD, "Araç çağrılamadı. Tekrar dene veya başka model seç (gta6-mod-sdk.log)");
            break;
        }
        return;
    }
    if (!spawn_pending) {
        return;
    }
    uint32_t model_id=0;
    const victory_game_result result = game->spawn_vehicle_result(&model_id);
    if (result == VICTORY_GAME_PENDING) {
        return;
    }
    spawn_pending = false;
    if (model_id!=spawn_pending_model) {
        set_status(VICTORY_MENU_BAD, "Araç çağırma sonucu doğrulanamadı");
        return;
    }
    switch (result) {
    case VICTORY_GAME_OK:
        set_status(VICTORY_MENU_GOOD, "Araç önünde oluşturuldu");
        break;
    case VICTORY_GAME_NO_SPACE:
        set_status(VICTORY_MENU_BAD, "Önceki araçlar yeri kapatıyor. Biraz ilerleyip tekrar dene");
        break;
    case VICTORY_GAME_NOT_READY:
        set_status(VICTORY_MENU_BAD, "Oyunun park halinde bir araç yerleştirmesini bekle");
        break;
    case VICTORY_GAME_INVALID_ARGUMENT:
        set_status(VICTORY_MENU_BAD, "Bu modelin verisi artık yok. Başka bir model seç");
        break;
    case VICTORY_GAME_REFUSED:
        set_status(VICTORY_MENU_BAD, "Oyun aracı reddetti. Başka bir model seç");
        break;
    case VICTORY_GAME_NO_PLAYER:
        set_status(VICTORY_MENU_BAD, "Araç çağırmak için karakterin hazır olmasını bekle");
        break;
    default:
        set_status(VICTORY_MENU_BAD, "Araç çağrılamadı. Tekrar dene veya başka model seç (gta6-mod-sdk.log)");
        break;
    }
}

// ---------------------------------------------------------------------------
// Time of day
// ---------------------------------------------------------------------------

void VICTORY_MOD_CALL time_activate(void*) {
    switch (game->set_world_time(static_cast<uint32_t>(world_hour), 0)) {
    case VICTORY_GAME_OK:
        set_status(VICTORY_MENU_GOOD, "Saat %02d:00 olarak ayarlandı", world_hour);
        break;
    case VICTORY_GAME_UNAVAILABLE:
        set_status(VICTORY_MENU_BAD, "Oyun saati henüz hazır değil");
        break;
    default:
        set_status(VICTORY_MENU_BAD, "Oyun saatine erişilemedi");
        break;
    }
}

void VICTORY_MOD_CALL time_adjust(void*, int direction, int, int) {
    world_hour = (world_hour + direction + 24) % 24;
}

void VICTORY_MOD_CALL time_value(void*, char* out, size_t size) {
    if (!locked(VICTORY_GAME_FEATURE_WORLD_CLOCK, out, size)) {
        local_format(out, size, "<  %02d:00  >", world_hour);
    }
}

// ---------------------------------------------------------------------------
// Callbacks
// ---------------------------------------------------------------------------

struct row {
    const char* label;
    const char* description;
    void(VICTORY_MOD_CALL* on_activate)(void*);
    void(VICTORY_MOD_CALL* on_adjust)(void*, int, int, int);
    void(VICTORY_MOD_CALL* value)(void*, char*, size_t);
    const char*(VICTORY_MOD_CALL* describe)(void*);
    int(VICTORY_MOD_CALL* visible)(void*);
};

// The Darner-loaded companion lives for the process lifetime.
int vitals(int action) {
    using Control = int (*)(int);
    static Control control = nullptr;
    if (!control) {
        HMODULE module = GetModuleHandleW(L"PlayerVitals.dll");
        if (module) control = reinterpret_cast<Control>(GetProcAddress(module, "vitalsControl"));
    }
    return control ? control(action) : 0;
}

void request_vital(int action) {
    if (!vitals(action)) set_status(VICTORY_MENU_BAD, "Karakter hazır değil veya önceki işlem sürüyor");
    else if (action == 3) set_status(VICTORY_MENU_GOOD, "Sınırsız dayanıklılık %s", vitals(4) ? "açık" : "kapalı");
    else set_status(VICTORY_MENU_INFO, "İstek gönderildi");
}
void VICTORY_MOD_CALL heal_player(void*) { request_vital(1); }
void VICTORY_MOD_CALL restore_stamina(void*) { request_vital(2); }
void VICTORY_MOD_CALL toggle_stamina(void*) { request_vital(3); }
void VICTORY_MOD_CALL stamina_value(void*, char* out, size_t size) {
    local_format(out, size, "%s", vitals(4) ? "AÇIK" : (vitals(0) ? "KAPALI" : "BEKLE"));
}

void VICTORY_MOD_CALL refill_focus(void*) {
    if (!vitals(8)) {
        set_status(VICTORY_MENU_INFO, "Odak yenileme bu oturumda hazır değil");
        return;
    }
    request_vital(7);
}

int focus_lock_state() {
    return VICTORY_GAME_API_HAS(game,focus_lock_state) && game->focus_lock_state ? game->focus_lock_state() : -1;
}

void VICTORY_MOD_CALL toggle_focus_lock(void*) {
    const int state = focus_lock_state();
    if (state < 0 || !game->set_focus_lock || !game->set_focus_lock(!state)) {
        set_status(VICTORY_MENU_BAD, "Odak göstergesi bu sürümde doğrulanamadı");
        return;
    }
    set_status(VICTORY_MENU_GOOD, "Sınırsız odak %s", state ? "kapalı" : "açık");
}

void VICTORY_MOD_CALL focus_lock_value(void*, char* out, size_t size) {
    const int state = focus_lock_state();
    local_format(out, size, "%s", state<0 ? "KİLİTLİ" : (state ? "AÇIK" : "KAPALI"));
}

void VICTORY_MOD_CALL select_slot(void*, int direction, int, int) { slot = (slot + direction + 3) % 3; }
void VICTORY_MOD_CALL slot_name(void*, char* out, size_t n) {
    local_format(out, n, "%d / 3 - %s", slot+1, saved_spot_valid[slot] ? "kayıtlı" : "boş");
}
void VICTORY_MOD_CALL save_spot(void*) {
    victory_vec3 here{};
    if (game->player_position(&here) != VICTORY_GAME_OK || !valid_position(here)) { set_status(VICTORY_MENU_BAD,"Karakter hazır değil"); return; }
    saved_spots[slot] = here; saved_spot_valid[slot] = true;
    set_status(VICTORY_MENU_GOOD,"Konum bu oturum için %d numaralı yuvaya kaydedildi", slot+1);
}
void move_to(victory_vec3 target) {
    victory_vec3 here{};
    if (!valid_position(target) || game->player_position(&here) != VICTORY_GAME_OK || !valid_position(here)) {
        set_status(VICTORY_MENU_BAD,"Işınlanamadın. Yaya durumdayken tekrar dene");
        return;
    }
    if (queue_vehicle_teleport(target)) {
        previous_spot = here; previous_spot_valid = true;
        waypoint_target = target; waypoint_origin = here;
        waypoint_confirm_remaining = waypoint_confirm_timeout;
        set_status(VICTORY_MENU_INFO, player_seated() ? "Araçla ışınlanma gönderildi. Varış kontrol ediliyor" :
            "Işınlanma gönderildi. Varış kontrol ediliyor");
        return;
    }
    const auto result=game->teleport_player(&target);
    if (result!=VICTORY_GAME_OK && result!=VICTORY_GAME_PARTIAL) {
        set_status(VICTORY_MENU_BAD,"Işınlanamadın. Yaya durumdayken tekrar dene");
        return;
    }
    waypoint_confirm_remaining=0.0f;
    previous_spot = here; previous_spot_valid = true;
    if (result==VICTORY_GAME_PARTIAL) {
        set_status(VICTORY_MENU_BAD,"Işınlanma yarıda kaldı. Geri dönüş konumu kaydedildi");
        return;
    }
    set_status(VICTORY_MENU_GOOD,"Işınlandın");
}
void VICTORY_MOD_CALL return_to_slot(void*) {
    if (saved_spot_valid[slot]) move_to(saved_spots[slot]); else set_status(VICTORY_MENU_BAD,"Kayıt yuvası boş");
}
void VICTORY_MOD_CALL undo_teleport(void*) {
    if (previous_spot_valid) move_to(previous_spot); else set_status(VICTORY_MENU_BAD,"Geri alınacak ışınlanma yok");
}
void VICTORY_MOD_CALL skyfall(void*) {
    victory_vec3 here{};
    if (game->player_position(&here) != VICTORY_GAME_OK || !valid_position(here)) {set_status(VICTORY_MENU_BAD,"Karakter hazır değil");return;}
    here.z += 100.f; move_to(here);
}

// ---------------------------------------------------------------------------
// Places in the menu's search box: the map's shops and places under their own names, nearest first,
// each with its role (gas station, gun shop...) and that role's icon. Choosing one teleports there,
// in the vehicle when seated; PlayerVitals finds the ground once the place has loaded.
// ---------------------------------------------------------------------------

// Lower-case ASCII for matching: Turkish and other Latin letters lose their marks, apostrophes go,
// other punctuation becomes a space.
std::string fold_text(std::string_view utf8) {
    std::string out;
    for (size_t i = 0; i < utf8.size();) {
        const auto lead = static_cast<unsigned char>(utf8[i]);
        uint32_t code = lead;
        size_t length = 1;
        if (lead >= 0xF0) length = 4; else if (lead >= 0xE0) length = 3; else if (lead >= 0xC0) length = 2;
        if (length > 1) {
            code = lead & (0xFF >> (length + 1));
            for (size_t k = 1; k < length && i + k < utf8.size(); ++k) code = code << 6 | (static_cast<unsigned char>(utf8[i + k]) & 0x3F);
        }
        i += length;
        char c = ' ';
        if (code < 0x80) {
            if (std::isalnum(static_cast<int>(code))) c = static_cast<char>(std::tolower(static_cast<int>(code)));
            else if (code == '\'') continue;
        } else if (code == 0x2019) {
            continue;
        } else if (code == 0x130 || code == 0x131 || (code >= 0xCC && code <= 0xCF) || (code >= 0xEC && code <= 0xEF)) c = 'i';
        else if (code == 0x15E || code == 0x15F) c = 's';
        else if (code == 0x11E || code == 0x11F) c = 'g';
        else if (code == 0xC7 || code == 0xE7) c = 'c';
        else if ((code >= 0xC0 && code <= 0xC5) || (code >= 0xE0 && code <= 0xE5)) c = 'a';
        else if ((code >= 0xC8 && code <= 0xCB) || (code >= 0xE8 && code <= 0xEB)) c = 'e';
        else if ((code >= 0xD2 && code <= 0xD6) || (code >= 0xF2 && code <= 0xF6)) c = 'o';
        else if ((code >= 0xD9 && code <= 0xDC) || (code >= 0xF9 && code <= 0xFC)) c = 'u';
        else if (code == 0xD1 || code == 0xF1) c = 'n';
        if (c == ' ' && (out.empty() || out.back() == ' ')) continue;
        out.push_back(c);
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

// Whether token starts a word of text (anywhere in it for tokens of four letters or more); whole: the
// token is the entire word.
bool word_match(const std::string& text, const std::string& token, bool whole) {
    for (size_t at = text.find(token); at != std::string::npos; at = text.find(token, at + 1)) {
        const bool starts = at == 0 || text[at - 1] == ' ';
        const size_t end = at + token.size();
        const bool ends = end == text.size() || text[end] == ' ';
        if (whole ? starts && ends : starts || token.size() >= 4) return true;
    }
    return false;
}

constexpr uint32_t place_count = static_cast<uint32_t>(std::size(places::list));
std::vector<std::string> place_text; // folded name, district, role label and role words of each place

void copy_text(char* out, size_t size, std::string_view text) {
    size_t length = (std::min)(text.size(), size - 1);
    while (length && length < text.size() && (static_cast<unsigned char>(text[length]) & 0xC0) == 0x80) --length;
    std::memcpy(out, text.data(), length);
    out[length] = '\0';
}

int VICTORY_MOD_CALL place_find(void*, const char* query, victory_search_entry* out, int capacity) {
    if (!query || !out || capacity <= 0) return 0;
    std::vector<std::string> tokens;
    const std::string folded = fold_text(query);
    for (size_t at = 0; at < folded.size();) {
        const size_t end = (std::min)(folded.find(' ', at), folded.size());
        if (end > at) tokens.push_back(folded.substr(at, end - at));
        at = end + 1;
    }
    if (tokens.empty()) return 0;
    if (place_text.empty()) {
        place_text.reserve(place_count);
        for (const auto& place : places::list) {
            const auto& role = places::roles[place.role];
            place_text.push_back(fold_text(std::string(place.name) + " " + place.district + " " + role.label + " " + role.words));
        }
    }
    victory_vec3 here{};
    const bool located = game->player_position(&here) == VICTORY_GAME_OK && valid_position(here);
    struct Found { uint32_t index; int tier; float distance; };
    std::vector<Found> found;
    for (uint32_t i = 0; i < place_count; ++i) {
        bool all = true, whole = true;
        for (const auto& token : tokens) {
            if (!word_match(place_text[i], token, false)) { all = false; break; }
            whole = whole && word_match(place_text[i], token, true);
        }
        if (all) found.push_back({i, whole ? 0 : 1,
            located ? std::hypot(places::list[i].x - here.x, places::list[i].y - here.y) : 0.0f});
    }
    const size_t count = (std::min)(found.size(), static_cast<size_t>(capacity));
    std::partial_sort(found.begin(), found.begin() + static_cast<ptrdiff_t>(count), found.end(), [](const Found& a, const Found& b) {
        return a.tier != b.tier ? a.tier < b.tier : a.distance != b.distance ? a.distance < b.distance : a.index < b.index;
    });
    for (size_t k = 0; k < count; ++k) {
        const auto& place = places::list[found[k].index];
        const auto& role = places::roles[place.role];
        auto& entry = out[k];
        entry = {};
        entry.id = found[k].index;
        copy_text(entry.label, sizeof(entry.label), place.name);
        copy_text(entry.icon, sizeof(entry.icon), role.icon);
        std::string detail;
        if (k == 0 && located) detail = std::string(local_text("En yakın")) + " · ";
        detail += std::string(local_text(role.label)) + " · " + place.district;
        if (located) {
            char distance[32];
            const float metres = found[k].distance;
            if (metres < 1000.0f) std::snprintf(distance, sizeof(distance), " · %.0f m", metres);
            else std::snprintf(distance, sizeof(distance), " · %.1f km", metres / 1000.0f);
            detail += distance;
        }
        copy_text(entry.detail, sizeof(entry.detail), detail);
    }
    return static_cast<int>(count);
}

constexpr uint32_t no_place = UINT32_MAX;
uint32_t place_pending = no_place;
float place_wait = 0.0f;

void VICTORY_MOD_CALL place_pick(void*, uint32_t id) {
    if (id >= place_count) return;
    const auto& place = places::list[id];
    if (spam_protection_on() && (place_pending != no_place || waypoint_confirm_remaining > 0.0f)) {
        set_status(VICTORY_MENU_INFO, "Işınlanma sonrası yükleme için bekle");
        return;
    }
    victory_vec3 here{};
    if (game->player_position(&here) != VICTORY_GAME_OK || !valid_position(here)) {
        set_status(VICTORY_MENU_BAD, "Karakter hazır değil");
        return;
    }
    static auto teleport = vitals_export<int (*)(float, float)>("placeTeleport");
    if (!teleport) {
        set_status(VICTORY_MENU_BAD, "Yerlere ışınlanmak için PlayerVitals.dll gerekiyor");
        return;
    }
    if (teleport(place.x, place.y) != 1) {
        set_status(VICTORY_MENU_BAD, "Işınlanma yapılamadı");
        return;
    }
    previous_spot = here;
    previous_spot_valid = true;
    place_pending = id;
    place_wait = 30.0f;
    set_status(VICTORY_MENU_INFO, player_seated() ? "%s konumuna araçla ışınlanılıyor" : "%s konumuna ışınlanılıyor", place.name);
}

void update_place_teleport(float delta) {
    if (place_pending == no_place) return;
    static auto result_of = vitals_export<int (*)()>("placeTeleportResult");
    const int result = result_of ? result_of() : -6;
    const char* name = places::list[place_pending].name;
    if (result == 0) {
        place_wait -= delta;
        if (place_wait <= 0.0f) {
            place_pending = no_place;
            set_status(VICTORY_MENU_BAD, "Işınlanma tamamlanamadı. Oyun duraklatılmış olabilir");
        }
        return;
    }
    place_pending = no_place;
    switch (result) {
    case 1: set_status(VICTORY_MENU_GOOD, "%s konumuna ışınlandın", name); break;
    case 2: set_status(VICTORY_MENU_GOOD, "%s konumuna ışınlandın. Zemin bulunamadı, yükseklik tahmini", name); break;
    case -2: set_status(VICTORY_MENU_BAD, "Karakter hazır değil"); break;
    case -7: set_status(VICTORY_MENU_BAD, "Yerler keşfedilirken ışınlanılamaz"); break;
    default: set_status(VICTORY_MENU_BAD, "Işınlanma yapılamadı"); break;
    }
}
void VICTORY_MOD_CALL extra_apply(void* u);
void VICTORY_MOD_CALL extra_value(void* u,char* out,size_t n);
struct ExtraRow { int id; int choice; };
extern std::array<ExtraRow, extras::Count> extra_rows;
template <extras::Id Id>
void VICTORY_MOD_CALL extra_row_apply(void*) { extra_apply(&extra_rows[Id]); }
template <extras::Id Id>
void VICTORY_MOD_CALL extra_row_value(void*, char* out, size_t n) { extra_value(&extra_rows[Id], out, n); }

constexpr row rows[] = {
    {"Canı doldur", "Oynadığın karakterin canını doldurur.", heal_player, nullptr, nullptr, nullptr, nullptr},
    {"Dayanıklılığı yenile", "Dayanıklılığı bir kez doldurur.", restore_stamina, nullptr, nullptr, nullptr, nullptr},
    {"Odağı yenile", "Etkin odak yeteneğini şarj etmeyi dener.", refill_focus, nullptr, nullptr, nullptr, nullptr},
    {"Sınırsız odak", "Odak göstergesinin azalmasını engeller.", toggle_focus_lock, nullptr, focus_lock_value, nullptr, nullptr},
    {"Sınırsız dayanıklılık", "Kapatana kadar dayanıklılığı dolu tutar.", toggle_stamina, nullptr, stamina_value, nullptr, nullptr},
    {"İşaretli noktaya ışınlan", "Haritada işaretlediğin noktaya gider. Araçtaysan araç, içindekiler ve eşyalarla birlikte gider.", teleport_activate, nullptr,
        teleport_value, nullptr, nullptr},
    {"Ölümsüzlük", "Hasar almazsın. Bindiğin araç hasar alabilir.", god_activate, nullptr, god_value,
        nullptr, nullptr},
    {"Sınırsız mermi", "Yalnızca senin silahlarının mermisi azalmaz.", ammo_activate, nullptr,
        ammo_value, nullptr, nullptr},
    {"Hızlı atış", extras::features[extras::RapidFire].description,
        extra_row_apply<extras::RapidFire>, nullptr, extra_row_value<extras::RapidFire>, nullptr, nullptr},
    {"Diğer silahları etkisiz bırak",
        "Diğer karakterlerin silahları bir atıştan sonra boşalır. Şarjör değiştirseler de ateş edemezler.",
        jam_activate, nullptr, jam_value, nullptr, nullptr},
    {"Patlayıcı mermiler", "Nişan alınan hedefe veya vurulan noktaya ateş edildiğinde patlama oluşturur.",
        extra_row_apply<extras::ExplosiveAmmo>, nullptr, extra_row_value<extras::ExplosiveAmmo>, nullptr, nullptr},
    {"Tek atışta öldürme", "Nişan alınan karakterleri tek atışta öldürür.",
        extra_row_apply<extras::OneShotKill>, nullptr, extra_row_value<extras::OneShotKill>, nullptr, nullptr},
    {extras::features[extras::NoRecoil].label, extras::features[extras::NoRecoil].description,
        extra_row_apply<extras::NoRecoil>, nullptr, extra_row_value<extras::NoRecoil>, nullptr, nullptr},
    {"Aranma modu", wanted_descriptions[0], wanted_activate, wanted_adjust, wanted_value, wanted_describe, nullptr},
    {extras::features[extras::PoliceIgnore].label, extras::features[extras::PoliceIgnore].description,
        extra_row_apply<extras::PoliceIgnore>, nullptr, extra_row_value<extras::PoliceIgnore>, nullptr, nullptr},
    {extras::features[extras::ClearWanted].label, extras::features[extras::ClearWanted].description,
        extra_row_apply<extras::ClearWanted>, nullptr, extra_row_value<extras::ClearWanted>, nullptr, nullptr},
    {extras::features[extras::ClearHeat].label, extras::features[extras::ClearHeat].description,
        extra_row_apply<extras::ClearHeat>, nullptr, extra_row_value<extras::ClearHeat>, nullptr, nullptr},
    {"Para ekle", "Seçtiğin tutarı nakde ekler. Görevler aşırı yüksek tutarları reddedebilir.", money_activate,
        money_adjust, money_value, nullptr, nullptr},
    {"Bankaya para ekle", "Seçtiğin tutarı banka hesabına ekler.", bank_activate,
        bank_adjust, bank_value, nullptr, nullptr},
    {"Depoya para ekle", "Seçtiğin tutarı ev içi depoya (stash) ekler.", stash_activate,
        stash_adjust, stash_value, nullptr, nullptr},
    {"Silah ver", "Seçtiğin silahı verir. Shift ile listede onar onar ilerlersin.", weapon_activate,
        weapon_adjust, weapon_value, weapon_describe, nullptr},
    {"Eşya ver", "Seçili eşyadan bir adet envantere eklemeyi dener.", supply_activate<supplies>, supply_adjust<supplies>, supply_value<supplies>, nullptr, nullptr},
    {"Ekipman ver", "Seçili ekipmanı envantere eklemeyi dener.", supply_activate<equipment>, supply_adjust<equipment>, supply_value<equipment>, nullptr, nullptr},
    {"Konumu kaydet", "Sağ/sol ile yuva seç. Enter ile konumu bu oturum için kaydet.", save_spot, select_slot, slot_name, nullptr, nullptr},
    {"Kayıtlı konuma git", "Yaya durumdayken seçili yuvadaki konuma gider.", return_to_slot, select_slot, slot_name, nullptr, nullptr},
    {"Işınlanmayı geri al", "Harita işareti, kayıtlı konum veya Skyfall ile taşınmadan önceki yerine döner.", undo_teleport, nullptr, nullptr, nullptr, nullptr},
    {"Skyfall", "Yaya durumdayken 100 metreden düşersin. Düşme hasarı geçerlidir.", skyfall, nullptr, nullptr, nullptr, nullptr},
    {"Saati ayarla", "Oyun saatini seçtiğin saate getirir.", time_activate, time_adjust, time_value, nullptr, nullptr},
};

constexpr const char* page_names[] = {"Ana menü", "Hareket", "Araç", "Oyuncu", "Dünya", "Ayarlar"};
constexpr const char* home_binding_ids[]={
    "action.heal","action.restore_stamina","action.refill_focus","action.focus_lock","action.stamina_lock",
    "action.waypoint","action.god","action.ammo","action.rapid_fire","action.jam","action.explosive_ammo","action.one_shot_kill",
    "action.no_recoil","action.wanted_mode","action.police_ignore","action.clear_wanted","action.clear_heat",
    "action.money","action.bank","action.stash",
    "action.give_weapon","action.give_item","action.give_equipment","action.save_position",
    "action.load_position","action.undo_teleport","action.skyfall","action.set_time",
};
static_assert(std::size(home_binding_ids)==std::size(rows));
// The page each home row also shows on (the home page keeps all of them). -1: home only; the whole
// weapon list is replaced there by the class rows.
constexpr int home_row_pages[]={
    extras::Player,extras::Player,extras::Player,extras::Player,extras::Player,
    extras::Movement,extras::Player,extras::Player,extras::Player,extras::Player,extras::Player,extras::Player,
    extras::Player,extras::Player,extras::Player,extras::Player,extras::Player,
    extras::Player,extras::Player,extras::Player,
    -1,extras::Player,extras::Player,extras::Movement,
    extras::Movement,extras::Movement,extras::Movement,extras::World,
};
static_assert(std::size(home_row_pages)==std::size(rows));
// Home rows that belong to a new, experimental feature.
constexpr bool home_row_experimental(size_t index) {
    const std::string_view id=home_binding_ids[index];
    return id=="action.no_recoil" || id=="action.police_ignore" || id=="action.clear_wanted" || id=="action.clear_heat";
}
struct CategoryRow { const row* entry; int page; };
std::array<CategoryRow,std::size(rows)> category_rows{};
int VICTORY_MOD_CALL category_visible(void* u){
    const auto& c=*static_cast<CategoryRow*>(u);
    return current_page==c.page && (!c.entry->visible || c.entry->visible(nullptr));
}
int VICTORY_MOD_CALL player_page_visible(void*){ return current_page==extras::Player; }

// Player > Model: play as another character. A ped of the chosen model is made beside you and you take it over
// (PlayerVitals playerModelSwap); "Kendime dön" takes your own ped back. The row's own text box filters every
// category; the list is not a search source, so the header search never shows the 1000+ models.
int ped_category = 0;   // 0: every category, then ped_catalog::kCategoryNames
int ped_index = 0;      // in the current list
std::string ped_filter; // typed into the Model row's text box
bool ped_swap_pending = false;
float ped_swap_wait = 0.0f;

int ped_swap(uint64_t key) {
    static auto fn = vitals_export<int (*)(uint64_t)>("playerModelSwap");
    return fn ? fn(key) : -1;
}
int ped_swap_result() {
    static auto fn = vitals_export<int (*)()>("playerModelResult");
    return fn ? fn() : 0;
}
int ped_swap_state(uint64_t* model) {
    static auto fn = vitals_export<int (*)(uint64_t*)>("playerModelState");
    if (model) *model = 0;
    return fn ? fn(model) : 0;
}
bool ped_swap_available() { return vitals_export<int (*)(uint64_t)>("playerModelSwap") != nullptr; }

char ascii_lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

// Every word of the filter (spaces apart; '_' counts as a space) is in the model name.
bool ped_matches(const char* name, const std::string& filter) {
    std::string hay(name);
    for (char& c : hay) c = c == '_' ? ' ' : ascii_lower(c);
    size_t at = 0;
    while (at < filter.size()) {
        while (at < filter.size() && (filter[at] == ' ' || filter[at] == '_')) ++at;
        size_t end = at;
        while (end < filter.size() && filter[end] != ' ' && filter[end] != '_') ++end;
        if (end > at) {
            std::string word = filter.substr(at, end - at);
            for (char& c : word) c = ascii_lower(c);
            if (hay.find(word) == std::string::npos) return false;
        }
        at = end;
    }
    return true;
}

bool ped_filter_active() {
    for (char c : ped_filter) if (c != ' ' && c != '_') return true;
    return false;
}

// The models the Model row steps through now: the filter's matches across every category, or the category's.
const std::vector<int>& ped_list() {
    static std::vector<int> list;
    static std::string built_filter = "\x01";
    static int built_category = -1;
    if (built_filter == ped_filter && built_category == ped_category) return list;
    built_filter = ped_filter;
    built_category = ped_category;
    list.clear();
    const bool filtering = ped_filter_active();
    for (int i = 0; i < ped_catalog::kModelCount; ++i) {
        const auto& m = ped_catalog::kModels[i];
        if (filtering ? ped_matches(m.name, ped_filter) : (ped_category == 0 || m.category + 1 == ped_category))
            list.push_back(i);
    }
    return list;
}

const ped_catalog::Model* ped_selected(int* position = nullptr, int* count = nullptr) {
    const auto& list = ped_list();
    const int n = static_cast<int>(list.size());
    if (count) *count = n;
    if (!n) return nullptr;
    ped_index = (ped_index % n + n) % n;
    if (position) *position = ped_index;
    return &ped_catalog::kModels[list[ped_index]];
}

// "a_f_m_aa_corporate_formal" reads "a f m aa corporate formal" in the row.
void ped_display(const char* name, char* out, size_t size) {
    size_t i = 0;
    for (; name[i] && i + 1 < size; ++i) out[i] = name[i] == '_' ? ' ' : name[i];
    out[i] = 0;
}

const char* ped_category_name(int category) {
    return category <= 0 ? local_text("Tümü") : local_text(ped_catalog::kCategoryNames[category - 1]);
}

int VICTORY_MOD_CALL ped_rows_visible(void*) { return current_page == extras::Player && ped_swap_available(); }
int VICTORY_MOD_CALL ped_back_visible(void*) {
    return current_page == extras::Player && ped_swap_available() && (ped_swap_state(nullptr) & 1);
}

void VICTORY_MOD_CALL ped_category_adjust(void*, int direction, int, int) {
    const int count = ped_catalog::kCategoryCount + 1;
    ped_category = (ped_category + count + (direction > 0 ? 1 : count - 1)) % count;
    ped_index = 0;
}

void VICTORY_MOD_CALL ped_category_value(void*, char* out, size_t size) {
    if (ped_filter_active()) {
        local_format(out, size, "arama: %s", ped_filter.c_str());
        return;
    }
    local_format(out, size, "<  %s  (%d/%d)  >", ped_category_name(ped_category), ped_category + 1,
                 ped_catalog::kCategoryCount + 1);
}

void VICTORY_MOD_CALL ped_adjust(void*, int direction, int large, int) {
    int count = 0;
    if (!ped_selected(nullptr, &count)) return;
    const int step = (std::min)(large ? 10 : 1, count);
    ped_index = (ped_index % count + count + (direction > 0 ? step : count - step)) % count;
}

void VICTORY_MOD_CALL ped_value(void*, char* out, size_t size) {
    const auto* model = ped_selected();
    if (!model) {
        local_format(out, size, "eşleşen model yok");
        return;
    }
    char name[96];
    ped_display(model->name, name, sizeof(name));
    std::snprintf(out, size, "<  %s  >", name);
}

const char* VICTORY_MOD_CALL ped_describe(void*) {
    static char text[220];
    int position = 0, count = 0;
    const auto* model = ped_selected(&position, &count);
    if (!model) {
        local_format(text, sizeof(text), "Aramaya uyan model yok. Esc ile aramayı temizle.");
        return text;
    }
    local_format(text, sizeof(text), "%s · %d/%d · Enter ile bu karaktere geçersin. Yaya iken çalışır.",
                 local_text(ped_catalog::kCategoryNames[model->category]), position + 1, count);
    return text;
}

void VICTORY_MOD_CALL ped_text(void*, const char* utf8) {
    ped_filter = utf8 ? utf8 : "";
    ped_index = 0;
}

void ped_start(uint64_t key, const char* what) {
    if (ped_swap_pending) {
        set_status(VICTORY_MENU_INFO, "Önceki işlem sürüyor");
        return;
    }
    const int queued = ped_swap(key);
    if (queued < 0) {
        set_status(VICTORY_MENU_BAD, "Karakter değiştirme için PlayerVitals.dll gerekiyor");
        return;
    }
    if (!queued) {
        set_status(VICTORY_MENU_INFO, "Karakter hazır değil veya önceki işlem sürüyor");
        return;
    }
    ped_swap_pending = true;
    ped_swap_wait = 0.0f;
    set_status(VICTORY_MENU_INFO, "%s", what);
}

void VICTORY_MOD_CALL ped_activate(void*) {
    const auto* model = ped_selected();
    if (!model) {
        set_status(VICTORY_MENU_BAD, "Aramaya uyan model yok");
        return;
    }
    ped_start(model->key, "Karakter yükleniyor...");
}

void VICTORY_MOD_CALL ped_back_activate(void*) { ped_start(0, "Kendi karakterine dönülüyor..."); }

void poll_ped_swap(float delta) {
    if (!ped_swap_pending) return;
    ped_swap_wait += delta;
    const int done = ped_swap_result();
    if (!done) {
        if (ped_swap_wait > 15.0f) {
            ped_swap_pending = false;
            set_status(VICTORY_MENU_BAD, "Karakter değişimi yanıt vermedi");
        }
        return;
    }
    ped_swap_pending = false;
    switch (done) {
    case 1: set_status(VICTORY_MENU_GOOD, "Karakter değiştirildi"); break;
    case 2: set_status(VICTORY_MENU_GOOD, "Kendi karakterine dönüldü"); break;
    case -2: set_status(VICTORY_MENU_BAD, "Ara sahne, karartma veya karakter geçişi sırasında olmaz"); break;
    case -3: set_status(VICTORY_MENU_BAD, "Önce araçtan in"); break;
    case -4: set_status(VICTORY_MENU_BAD, "Model 5 saniyede yüklenmedi"); break;
    case -5: set_status(VICTORY_MENU_BAD, "Bu model bir karakter değil"); break;
    case -6: set_status(VICTORY_MENU_BAD, "Karakter oluşturulamadı"); break;
    case -7: set_status(VICTORY_MENU_BAD, "Oyun karakter değişimini kabul etmedi"); break;
    case -8: set_status(VICTORY_MENU_BAD, "Kendi karakterin artık yok"); break;
    case -9: set_status(VICTORY_MENU_INFO, "Zaten kendi karakterindesin"); break;
    case -10: set_status(VICTORY_MENU_BAD, "Bu oyun sürümünde karakter değişimi yok"); break;
    default: set_status(VICTORY_MENU_BAD, "Karakter değiştirilemedi"); break;
    }
}

std::array<ExtraRow, extras::Count> extra_rows{};
int pending_extra = -1;
int extra_control(int operation, int id, int option) {
    using Control = int (*)(int,int,int);
    static Control control = nullptr;
    if (!control) {
        HMODULE m = GetModuleHandleW(L"PlayerVitals.dll");
        if (m) control = reinterpret_cast<Control>(GetProcAddress(m,"extraControl"));
    }
    return control ? control(operation,id,option) : 0;
}
int submit_extra(int action,int option,bool toggle=false) {
    if (extra_control(extras::tagged_results,0,1)==1)
        return extra_control(extras::submit_action,action,toggle ? extras::toggle_at_execution : option);
    const int result=extra_control(0,action,option);
    if(result) pending_extra=action;
    return result;
}
void VICTORY_MOD_CALL page_adjust(void*,int direction,int,int) {
    const int pages=settings_available ? extras::PageCount : extras::Settings;
    current_page = (current_page + direction + pages) % pages;
}
void VICTORY_MOD_CALL page_next(void*) { page_adjust(nullptr,1,0,0); }
void VICTORY_MOD_CALL page_value(void*,char* out,size_t n){ local_format(out,n,"< %s >",page_names[current_page]); }
int VICTORY_MOD_CALL main_visible(void* u){
    const auto* entry=static_cast<const row*>(u);
    return current_page==extras::Home && (!entry->visible || entry->visible(nullptr));
}
struct WantedReset {
    int target = -1;
    victory_wanted_mode previous = VICTORY_WANTED_NORMAL;
    ULONGLONG started = 0;
} wanted_reset;
bool finish_wanted_reset() {
    if (wanted_reset.target < 0) return true;
    const bool owned = game->wanted_mode() == VICTORY_WANTED_NEVER;
    bool restored = owned && game->set_wanted_mode(wanted_reset.previous) == VICTORY_GAME_OK;
    wanted_reset = {};
    return restored;
}
void update_wanted_reset() {
    if (wanted_reset.target < 0) return;
    if (game->wanted_mode() != VICTORY_WANTED_NEVER) {
        wanted_reset = {};
        set_status(VICTORY_MENU_INFO,"Aranma modu değişti. İşlem iptal edildi");
        return;
    }
    victory_wanted_status status{};
    if (game->wanted_status(&status) == VICTORY_GAME_OK && !status.police_engaged && status.level==0 && status.score==0) {
        int target=wanted_reset.target;
        if (!finish_wanted_reset()) {set_status(VICTORY_MENU_BAD,"Önceki aranma modu geri yüklenemedi");return;}
        if (target==0) {set_status(VICTORY_MENU_GOOD,"Kovalamaca bitti: 0 yıldız");return;}
        if (submit_extra(extras::Stars,target)!=1)
            set_status(VICTORY_MENU_BAD,"Kovalamaca bitti ancak %d yıldız istenemedi",target);
    } else if (GetTickCount64()-wanted_reset.started >= 10000) {
        bool restored=finish_wanted_reset();
        set_status(VICTORY_MENU_BAD,restored ? "Kovalamaca oyunda hâlâ sürüyor" : "Önceki aranma modu geri yüklenemedi");
    }
}
// Clearing the map fog cannot be undone (the save keeps it), so it runs on a second press within 4 seconds.
// A running place tour is cancelled the same way, on its own row.
constexpr ULONGLONG reveal_confirm_ms = 4000;
ULONGLONG reveal_confirm_until = 0, discover_cancel_until = 0;
bool discover_running() { return extra_control(1, extras::DiscoverPlaces) > 0; }

// The emote wheel's files are not part of the trainer. The first time it is switched on, a second press fetches them;
// a press while they are on their way stops that the same way. The wheel then switches itself on.
constexpr ULONGLONG emote_confirm_ms = 6000;
ULONGLONG emote_confirm_until = 0;
bool emote_wheel_wanted = false;
int emote_files(emote_pack::Order order, uint64_t& done, uint64_t& total) {
    static int (*ask)(int, uint64_t*, uint64_t*) = nullptr;
    if (!ask) ask = vitals_export<int (*)(int, uint64_t*, uint64_t*)>("emotePack");
    done = total = 0;
    return ask ? ask(order, &done, &total) : emote_pack::Idle;
}
// True when the press was about the files and the wheel stays as it is.
bool emote_files_press() {
    uint64_t done = 0, total = 0;
    const ULONGLONG now = GetTickCount64();
    const bool again = now < emote_confirm_until;
    emote_confirm_until = 0;
    if (emote_pack::running(emote_files(emote_pack::Watch, done, total))) {
        if (again) {
            emote_files(emote_pack::Cancel, done, total);
            announce(VICTORY_MENU_INFO, "İndirme durduruluyor");
        } else {
            emote_confirm_until = now + emote_confirm_ms;
            announce(VICTORY_MENU_INFO, "Dans dosyaları iniyor. Durdurmak için 6 saniye içinde tekrar bas");
        }
        return true;
    }
    if (extra_control(1, extras::EmoteWheel) || emote_files(emote_pack::Look, done, total) != emote_pack::Missing) return false;
    if (again || done == total) { // all here but not unpacked yet: nothing to agree to
        emote_files(emote_pack::Start, done, total);
        emote_wheel_wanted = true;
        announce(VICTORY_MENU_INFO, "Dans dosyaları iniyor. Oynamaya devam edebilirsin");
    } else {
        emote_confirm_until = now + emote_confirm_ms;
        announce(VICTORY_MENU_INFO, done ? "Dans dosyalarının kalan %d MB'ı inecek. Onaylamak için 6 saniye içinde tekrar bas" :
            "Dans dosyaları yok: GitHub'dan %d MB inecek. Onaylamak için 6 saniye içinde tekrar bas",
            static_cast<int>((total - done) / 1048576));
    }
    return true;
}
const char* emote_files_step(int status) {
    return status == emote_pack::Reconnecting ? "Dans dosyaları: bağlantı bekleniyor" :
        status == emote_pack::Checking ? "Dans dosyaları denetleniyor" :
        status == emote_pack::Unpacking ? "Dans dosyaları açılıyor" : "Dans dosyaları iniyor";
}
void update_emote_files() {
    static int last = emote_pack::Idle;
    uint64_t done = 0, total = 0;
    const int status = emote_files(emote_pack::Watch, done, total);
    if (menu->struct_size >= offsetof(victory_menu_api, set_progress) + sizeof(menu->set_progress) && menu->set_progress &&
        (emote_pack::running(status) || emote_pack::running(last)))
        menu->set_progress(emote_pack::running(status) ? local_text(emote_files_step(status)) : nullptr, done, total);
    if (status != std::exchange(last, status) && !emote_pack::running(status) && status != emote_pack::Idle) {
        const auto tone = status == emote_pack::Finished ? VICTORY_MENU_GOOD :
            status == emote_pack::Stopped ? VICTORY_MENU_INFO : VICTORY_MENU_BAD;
        announce(tone,
            status == emote_pack::Finished ? "Dans dosyaları kuruldu" :
            status == emote_pack::Stopped ? "İndirme durdu. Dans çarkını açınca kaldığı yerden devam eder" :
            status == emote_pack::NoNetwork ? "Dans dosyaları inmedi: bağlantı yok. Tekrar açınca kaldığı yerden devam eder" :
            status == emote_pack::WrongFile ? "Dans dosyaları inmedi: GitHub'daki dosya beklenen dosya değil" :
            status == emote_pack::Damaged ? "Dans dosyaları iki kez bozuk indi. Daha sonra tekrar dene" :
            status == emote_pack::NoSpace ? "Dans dosyaları için diskte 1,2 GB boş yer gerekiyor" :
            status == emote_pack::NoWrite ? "Dans dosyaları mods klasörüne yazılamadı" : "Dans dosyaları kurulamadı");
        if (status != emote_pack::Finished) emote_wheel_wanted = false;
    }
    // On its own only once the player is in the world, like every other cheat.
    if (emote_wheel_wanted && status == emote_pack::Finished && extra_control(extras::in_world) == 1) {
        emote_wheel_wanted = false;
        if (!extra_control(1, extras::EmoteWheel)) submit_extra(extras::EmoteWheel, 1);
    }
}
void VICTORY_MOD_CALL extra_apply(void* u) {
    auto& state=*static_cast<ExtraRow*>(u);
    if(state.id==extras::Stars && wanted_reset.target>=0) { set_status(VICTORY_MENU_INFO,"Önceki işlem sürüyor"); return; }
    if (state.id == extras::EmoteWheel && emote_files_press()) return;
    if (state.id == extras::RevealMap) {
        const ULONGLONG now = GetTickCount64();
        if (now >= reveal_confirm_until) {
            reveal_confirm_until = now + reveal_confirm_ms;
            set_status(VICTORY_MENU_INFO, "Sisi kaldırmak geri alınamaz. Onaylamak için 4 saniye içinde tekrar bas");
            return;
        }
        reveal_confirm_until = 0;
    }
    if (state.id == extras::DiscoverPlaces && discover_running()) {
        const ULONGLONG now = GetTickCount64();
        if (now >= discover_cancel_until) {
            discover_cancel_until = now + reveal_confirm_ms;
            set_status(VICTORY_MENU_INFO, "Keşfi iptal etmek için 4 saniye içinde tekrar bas");
            return;
        }
        discover_cancel_until = 0;
        if (submit_extra(state.id, 0) == 1) set_status(VICTORY_MENU_INFO, "Keşif iptal ediliyor");
        else set_status(VICTORY_MENU_BAD, "Keşif iptal edilemedi");
        return;
    }
    const auto& spec=extras::features[state.id];
    int option=spec.toggle ? !extra_control(1,state.id) : state.choice;
    if (state.id == extras::Launch) {
        victory_vec3 target{};
        if (game->player_position(&target) != VICTORY_GAME_OK || !std::isfinite(target.z)) {
            set_status(VICTORY_MENU_BAD, "Karakterin konumu alınamadı");
            return;
        }
        target.z += 25.f;
        move_to(target);
        return;
    }
    if (state.id == extras::Clock || state.id == extras::ShiftClock) {
        uint32_t hour = 0, minute = 0;
        if (game->world_time(&hour, &minute) != VICTORY_GAME_OK || hour > 23 || minute > 59) {
            set_status(VICTORY_MENU_BAD, "Oyun saatine erişilemiyor");
            return;
        }
        constexpr uint32_t presets[] = {6, 12, 19, 0};
        if (state.id == extras::Clock) { hour = presets[option]; minute = 0; }
        else hour = (hour + (option ? 23 : 1)) % 24;
        uint32_t actual = 24;
        if (game->set_world_time(hour, minute) == VICTORY_GAME_OK &&
            game->world_time(&actual, nullptr) == VICTORY_GAME_OK && actual == hour) {
            world_hour = static_cast<int>(hour);
            set_status(VICTORY_MENU_GOOD, "Saat %02u:%02u olarak ayarlandı", hour, minute);
        } else set_status(VICTORY_MENU_BAD, "Saat değişikliği doğrulanamadı");
        return;
    }
    if (state.id == extras::Stars && option && game->wanted_mode() == VICTORY_WANTED_NEVER) {
        set_status(VICTORY_MENU_BAD, "Önce aranma modunu Normal olarak ayarla");
        return;
    }
    if (state.id == extras::Stars) {
        victory_wanted_status status{};
        if (game->wanted_status(&status)!=VICTORY_GAME_OK) {
            set_status(VICTORY_MENU_BAD,"Aranma seviyesi alınamadı");return;
        }
        if (status.level>option || (!option && (status.police_engaged || status.score))) {
            auto previous=game->wanted_mode();
            if(game->set_wanted_mode(VICTORY_WANTED_NEVER)!=VICTORY_GAME_OK){
                set_status(VICTORY_MENU_BAD,"Kovalamaca sonlandırılamadı");return;
            }
            wanted_reset={option,previous,GetTickCount64()};
            set_status(VICTORY_MENU_INFO,"%d yıldız ayarlanmadan önce kovalamaca bitiriliyor",option);
            return;
        }
        if(status.level==option){set_status(VICTORY_MENU_INFO,"Zaten %d yıldız var",option);return;}
    }
    const int accepted=submit_extra(state.id,option,spec.toggle);
    if(accepted!=1) {
        set_status(accepted==extras::duplicate_request ? VICTORY_MENU_INFO : VICTORY_MENU_BAD,
            accepted==extras::duplicate_request ? "Aynı komut zaten sırada" :
            accepted==extras::queue_full ? "Komut kuyruğu dolu. Bekleyen isteklerin bitmesini bekle" :
            "Hikâye karakterinin ve oyuncu modülünün hazır olmasını bekle");
        return;
    }
    if (state.id == extras::RevealMap) { set_status(VICTORY_MENU_INFO, "Harita sisi kaldırılıyor. Birkaç saniye sürebilir"); return; }
    if (state.id == extras::DiscoverPlaces) { set_status(VICTORY_MENU_INFO, "Yerler keşfediliyor. Bitince başladığın yere döneceksin"); return; }
    const bool show_choice=spec.count && !spec.toggle;
    set_status(VICTORY_MENU_INFO,"%s için istek gönderildi%s%s", spec.label, show_choice ? " - " : "", show_choice ? spec.choices[option] : "");
}
void VICTORY_MOD_CALL extra_adjust(void* u,int dir,int,int) {
    auto& state=*static_cast<ExtraRow*>(u);
    const auto& spec=extras::features[state.id];
    if(!spec.toggle && spec.count>1) state.choice=(state.choice+dir+spec.count)%spec.count;
}
void VICTORY_MOD_CALL extra_value(void* u,char* out,size_t n) {
    auto& state=*static_cast<ExtraRow*>(u);
    const auto& spec=extras::features[state.id];
    if (state.id==extras::SelectVehicleTarget) {
        const int mode=extra_control(3,0);
        const auto model=static_cast<uint32_t>(extra_control(3,1));
        const char* name=mode==1 ? vehicle_display_name(model) : nullptr;
        if (name) local_format(out,n,"%s",name);
        else if (mode==1 && model) local_format(out,n,"Araç %08X",model);
        else local_format(out,n,"%s",mode==2 ? "Hedef yok" : "Otomatik");
        return;
    }
    if (state.id==extras::DiscoverPlaces) {
        const int done=extra_control(1,state.id);
        if (done>0) local_format(out,n,"%d / %d",done,extras::discover_place_count);
        return;
    }
    if (state.id==extras::EmoteWheel) {
        uint64_t done=0,total=0;
        const int status=emote_files(emote_pack::Watch,done,total);
        if (emote_pack::running(status)) {
            local_format(out,n,status==emote_pack::Reconnecting ? "Bekliyor" : "%d%%",total ? static_cast<int>(done*100/total) : 0);
            return;
        }
    }
    if(spec.count)local_format(out,n,spec.toggle ? "%s" : "< %s >",spec.choices[spec.toggle ? !!extra_control(1,state.id) : state.choice]);
}
const char* VICTORY_MOD_CALL vehicle_target_description(void*) {
    const int mode=extra_control(3,0);
    if (mode==0) return "Aracı ekranın ortasına al, ardından bu satırı uygula.";
    if (mode!=1) return "Geçerli hedef yok. Tekrar seç veya hedefi bırak.";
    static char description[192];
    const int lock=extra_control(3,2), alarm=extra_control(3,3), tracker=extra_control(3,4);
    const int ignition=extra_control(3,5);
    local_format(description,sizeof(description),"Kapı %s   Marş %s   Alarm %s   Takip %s",
        lock<0 ? "belirsiz" : (lock ? "kilitli" : "açık"),
        ignition<0 ? "belirsiz" : (ignition ? "kilitli" : "açık"),
        alarm<0 ? "belirsiz" : (alarm ? "çalıyor" : "sessiz"),
        tracker<0 ? "belirsiz" : (tracker ? "var" : "yok"));
    return description;
}

int VICTORY_MOD_CALL extra_visible(void* u) {
    return extras::features[static_cast<ExtraRow*>(u)->id].page==current_page;
}
// ---------------------------------------------------------------------------
// Carry on with the last session's cheats
// ---------------------------------------------------------------------------
last_cheats::Session last_session;
bool last_session_started = false;
constexpr int question_page = -1; // current_page while the question is up: no category's rows show

std::filesystem::path last_cheats_file() {
    wchar_t folder[32768];
    const DWORD size = GetEnvironmentVariableW(L"LOCALAPPDATA", folder, static_cast<DWORD>(std::size(folder)));
    if (!size || size >= std::size(folder)) return {};
    return std::filesystem::path(folder) / L"GTA6ViceTrainer" / L"last_cheats.ini";
}

struct LastCheatsPort final : last_cheats::Port {
    last_cheats::State current() override {
        using namespace last_cheats;
        State state{};
        state[God] = game->god_mode && game->god_mode();
        state[Ammo] = game->unlimited_ammo && game->unlimited_ammo();
        state[Jam] = jam_supported() && game->jam_guns && game->jam_guns();
        // Setting the stars borrows Never wanted for a moment.
        state[Wanted] = wanted_reset.target >= 0 ? wanted_reset.previous : game->wanted_mode ? game->wanted_mode() : 0;
        state[Stamina] = vitals(4) != 0;
        state[Focus] = focus_lock_state() > 0;
        for (int i = 0; i < SlotCount; ++i)
            if (entries[i].extra >= 0) state[i] = extra_control(1, entries[i].extra);
        return state;
    }
    bool in_world() override { return extra_control(extras::in_world) == 1; }
    bool seated() override { return player_seated(); }
    bool blocked(int which) override {
        if (which != last_cheats::Wanted) return false;
        victory_wanted_status status{};
        return wanted_reset.target >= 0 || (game->wanted_mode() == VICTORY_WANTED_NORMAL &&
            last_session.saved()[which] == VICTORY_WANTED_HIDE_IDENTITY &&
            (game->wanted_status(&status) != VICTORY_GAME_OK || status.police_engaged));
    }
    void apply(int which, int value) override {
        using namespace last_cheats;
        switch (which) {
        case God: if (game->set_god_mode) game->set_god_mode(1); return;
        case Ammo: if (game->set_unlimited_ammo) game->set_unlimited_ammo(1); return;
        case Jam: if (jam_supported()) game->set_jam_guns(1); return;
        case Wanted: if (game->set_wanted_mode) game->set_wanted_mode(static_cast<victory_wanted_mode>(value)); return;
        case Stamina: if (!vitals(4)) vitals(3); return;
        case Focus: if (focus_lock_state() == 0 && game->set_focus_lock) game->set_focus_lock(1); return;
        default: break;
        }
        const int id = entries[which].extra;
        if (!extras::features[id].toggle) extra_rows[id].choice = value;
        submit_extra(id, value);
    }
    bool save(const last_cheats::State& state) override {
        const auto path = last_cheats_file();
        if (path.empty()) return false;
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        auto temporary = path;
        temporary += L".tmp";
        std::ofstream output(temporary, std::ios::trunc | std::ios::binary);
        output << last_cheats::write(state);
        output.close();
        if (output && MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
        std::filesystem::remove(temporary, error);
        return false;
    }
    void finished(int on, int asked) override {
        char text[160];
        local_format(text, sizeof(text), on == asked ? "Son hileler açıldı (%d/%d)" :
            "Son hilelerin bir kısmı açılamadı (%d/%d açık)", on, asked);
        const auto tone = on == asked ? VICTORY_MENU_GOOD : VICTORY_MENU_BAD;
        menu->set_status(tone, text);
        if (menu->notify && !menu->is_open()) menu->notify(tone, text);
    }
} last_cheats_port;

bool question_open() { return last_session_started && last_session.phase() == last_cheats::Session::Ask; }
int VICTORY_MOD_CALL question_visible(void*) { return question_open(); }
int VICTORY_MOD_CALL category_strip_visible(void*) { return current_page != question_page; }
void answer_question(bool yes) {
    if (!question_open()) return;
    last_session.answer(yes, last_cheats_port.current());
    if (current_page == question_page) current_page = extras::Home;
    if (!yes) set_status(VICTORY_MENU_INFO, "Hileler kapalı başladı");
    else if (last_cheats_port.in_world()) set_status(VICTORY_MENU_INFO, "Son hileler açılıyor...");
    else set_status(VICTORY_MENU_INFO, "Oyuna girince son hileler kendiliğinden açılacak");
}
void VICTORY_MOD_CALL answer_yes(void*) { answer_question(true); }
void VICTORY_MOD_CALL answer_no(void*) { answer_question(false); }
void VICTORY_MOD_CALL question_count(void*, char* out, size_t size) {
    local_format(out, size, "%d hile", last_cheats::active(last_session.saved()));
}
// The cheats a yes brings back, by name.
const char* VICTORY_MOD_CALL question_describe(void*) {
    static std::string text;
    text.clear();
    const auto& saved = last_session.saved();
    for (int i = 0; i < last_cheats::SlotCount; ++i) {
        if (!saved[i]) continue;
        if (!text.empty()) text += ", ";
        text += local_text(last_cheats::label(i));
        const int extra = last_cheats::entries[i].extra;
        if (extra >= 0 && !extras::features[extra].toggle)
            text += std::string(" ") + local_text(extras::features[extra].choices[saved[i]]);
    }
    return text.c_str();
}
void update_last_session(float delta) {
    if (!last_session_started) {
        last_session_started = true;
        std::string text;
        if (const auto path = last_cheats_file(); !path.empty()) {
            std::ifstream input(path, std::ios::binary);
            text.assign(std::istreambuf_iterator<char>(input), {});
        }
        last_session.start(last_cheats::read(text), last_cheats_port.current());
        if (question_open()) current_page = question_page;
    }
    last_session.tick(delta, last_cheats_port);
}

void update_extra_result() {
    const bool tagged=extra_control(extras::tagged_results,0,1)==1;
    const int reply=extra_control(tagged ? extras::tagged_results : 2);
    if(!reply) return;
    const int action=tagged ? reply/256-1 : std::exchange(pending_extra,-1);
    const int result=tagged ? reply%256-128 : reply;
    if (result==extras::Nearest+1) {
        set_status(VICTORY_MENU_GOOD,"Sürücü koltuğuna bindin");
        return;
    }
    if (result==extras::SelectVehicleTarget+1 || result==extras::ClearVehicleTarget+1) {
        set_status(VICTORY_MENU_GOOD,result==extras::SelectVehicleTarget+1 ?
            "Araç hedefi seçildi" : "Araç hedefi bırakıldı");
        return;
    }
    if (result==extras::DisableAlarm+1) {
        set_status(VICTORY_MENU_GOOD,"Araç alarmı şu anda çalmıyor");
        return;
    }
    if (result==extras::RemoveTracker+1) {
        set_status(VICTORY_MENU_GOOD,"Takip cihazı kaldırıldı");
        return;
    }
    if(result==extras::CarJump+1) {
        set_status(VICTORY_MENU_GOOD,"Aracın yukarı hızı arttı");
        return;
    }
    if(action==extras::CarJump && result==extras::jump_speed_limit) {
        set_status(VICTORY_MENU_INFO,"Araç zıplama hızı sınırında");
        return;
    }
    if(result==extras::FreecamTeleport+1){set_status(VICTORY_MENU_GOOD,"Free cam konumuna ışınlandın");return;}
    if(result==extras::EmoteWheel+1){
        if(extra_control(1,extras::EmoteWheel))set_status(VICTORY_MENU_GOOD,"Dans çarkı hazır: B veya sol yön tuşunu basılı tut");
        else set_status(VICTORY_MENU_INFO,"Dans çarkı kapandı");
        return;
    }
    if(result==extras::Relationship+1){set_status(VICTORY_MENU_GOOD,"İlişki puanı değişti");return;}
    if(result==extras::CriminalRecord+1){set_status(VICTORY_MENU_GOOD,"Suç sicili seviyesi değişti");return;}
    if(result==extras::DiscoverPlaces+1){set_status(VICTORY_MENU_GOOD,"Tüm yerler gezildi, başladığın yere döndün");return;}
    if(action==extras::DiscoverPlaces && result==extras::cancelled){set_status(VICTORY_MENU_INFO,"Keşif iptal edildi, başladığın yere döndün");return;}
    if(result==extras::RevealMap+1){set_status(VICTORY_MENU_GOOD,"Harita sisinin tamamı kaldırıldı");return;}
    if(result>0 && result<=extras::Count){set_status(VICTORY_MENU_INFO,"%s: komut işlendi",extras::features[result-1].label);return;}
    if (action==extras::RemoveTracker && result==-10) {
        set_status(VICTORY_MENU_INFO,"Araçta takip cihazı bulunamadı");
        return;
    }
    if (result==extras::partial_vitals && action==extras::AllVitals) {
        set_status(VICTORY_MENU_INFO,"Bazı değerler dolduruldu. Diğerleri doğrulanamadı");
        return;
    }
    const char* why=result==-2?"Önce bir araca bin":result==-3?"Önce araçtan in":result==-4?"Diğer ana karaktere ulaşılamıyor":
        result==-9?"Oyun beklenirken isteğin süresi doldu":result==-7?"Değişiklik oyunda doğrulanamadı":
        result==-5?(extras::vehicle_access_enabled ? "50 metre içinde sürücü koltuğu boş araç bulunamadı" : "Yakında araç yok"):result==-11?"Bu takip cihazı sökülemiyor":
        result==-12?"Takip cihazının türü doğrulanamadı":result==-13?"Kapı veya motor kilidi açılamadı":
        result==-15?"Kameranın önünde doğrudan görünen araç bulunamadı":
        result==-16?"Araç hedefi artık geçerli değil. Tekrar seç veya hedefi bırak":
        result==-14?"Sürücü koltuğu artık boş değil":
        result==extras::freecam_off?"Önce free cam'i aç":result==extras::level_limit?"Suç sicili zaten sınırda (0-3)":
        result==extras::relationship_locked?"İlişki puanı şu anda değiştirilemiyor":
        result==extras::not_supported?"Bu oyun sürümünde desteklenmiyor":
        result==extras::already_done?"Zaten istediğin durumda":
        result==extras::story_only?"Bunun için Jason veya Lucia olmalısın":
        result==extras::search_running?"Önceki işlem hâlâ sürüyor":
        result==extras::no_strike_target?"Kameranın baktığı yerde hedef bulunamadı":
        result==extras::strike_too_close?"Hedef sana çok yakın. Daha uzağa bak":
        result==extras::drive_first?"Önce sürmeye başla":
        result==extras::emote_files_missing?"Dans dosyaları yok. Dans çarkını tekrar aç":
        result==extras::emote_files_bad?"Dans dosyaları okunamadı. mods klasöründeki VIEmotes klasörünü sil, dans çarkını tekrar aç":
        result==extras::emote_other_mod?"VI Emotes modu ayrıca yüklü. İkisi birlikte çalışmaz, önce onu kaldır":
        result==extras::duplicate_request?"Önceki istek hâlâ sürüyor":result==-1?"Karakter hazır değil":"Bu işlem şu anda kullanılamıyor";
    if (tagged && action==extras::ClearHeat && result==extras::already_done) {
        set_status(VICTORY_MENU_INFO,"Polisin elinde silinecek bilgi yok");
        return;
    }
    if (tagged && action>=0 && action<extras::Count)
        set_status(result==extras::already_done?VICTORY_MENU_INFO:VICTORY_MENU_BAD,"%s: %s",extras::features[action].label,why);
    else set_status(VICTORY_MENU_BAD,"%s",why);
}

void VICTORY_MOD_CALL on_load(const victory_mod_host_api* host) {
    host_api = host;
    game = victory_mod_game(host);
    menu = victory_mod_menu(host);
    if (!game || !menu) {
        host->log(VICTORY_MOD_LOG_ERROR,
            "GTA 6 Vice Trainer için gta6-mod-sdk.dll dosyasını güncelle");
        return;
    }
    settings_available=menu->struct_size>=offsetof(victory_menu_api,add_settings)+sizeof(menu->add_settings) && menu->add_settings;
    current_page=extras::Home;
    menu->add_info(wallet_line, nullptr);
    menu->add_info(position_line, nullptr);
    menu->add_info(vehicle_stats_line, nullptr);
    victory_menu_item section{};
    section.struct_size=sizeof(section); section.label="Kategori";
    section.description="Sağ/sol ile kategori değiştir. Enter sonraki kategoriyi açar.";
    section.on_activate=page_next; section.on_adjust=page_adjust; section.value=page_value;
    section.tab_names=page_names;
    section.tab_count=settings_available ? extras::PageCount : extras::Settings;
    section.active_tab=&current_page;
    section.visible=category_strip_visible;
    menu->add_item(&section);
    // Shown instead of every other row until it is answered (see update_last_session).
    last_session_started=false;
    victory_menu_item question{};
    question.struct_size=sizeof(question);
    question.visible=question_visible;
    question.section="Son hileler"; // no category: search finds these only while they show
    question.label="En son açık olan hilelerle devam edilsin mi?";
    menu->add_item(&question);
    question.describe=question_describe;
    question.label="Evet, son hilelerle devam et";
    question.on_activate=answer_yes; question.value=question_count;
    menu->add_item(&question);
    question.label="Hayır, hileler kapalı başla";
    question.on_activate=answer_no; question.value=nullptr; question.describe=nullptr;
    question.description="Hiçbir hile açılmaz. İstediklerini menüden açabilirsin.";
    menu->add_item(&question);
    for (const row& entry : rows) {
        victory_menu_item item{};
        item.struct_size = sizeof(item);
        item.label = entry.label;
        item.description = entry.description;
        item.on_activate = entry.on_activate;
        item.on_adjust = entry.on_adjust;
        item.value = entry.value;
        item.describe = entry.describe;
        item.visible = main_visible;
        item.section = page_names[extras::Home];
        item.user = const_cast<row*>(&entry);
        item.binding_id=home_binding_ids[&entry-rows];
        item.experimental=home_row_experimental(&entry-rows);
        menu->add_item(&item);
    }
    // The same rows on their own pages, sharing the home row's state and shortcut.
    for (const row& entry : rows) {
        const size_t index=&entry-rows;
        if (home_row_pages[index]<0) continue;
        category_rows[index]={&entry,home_row_pages[index]};
        victory_menu_item item{};
        item.struct_size = sizeof(item);
        item.label = entry.label;
        item.description = entry.description;
        item.on_activate = entry.on_activate;
        item.on_adjust = entry.on_adjust;
        item.value = entry.value;
        item.describe = entry.describe;
        item.visible = category_visible;
        item.section = page_names[home_row_pages[index]];
        item.user = &category_rows[index];
        item.experimental=home_row_experimental(index);
        menu->add_item(&item);
        if (entry.on_activate==stash_activate) { // after the stash row: weapons by class
            victory_menu_item cls{}; cls.struct_size=sizeof(cls);
            cls.label="Silah sınıfı";
            cls.description="Verilecek silah listesini sınıfa göre filtreler.";
            cls.on_adjust=weapon_class_adjust; cls.value=weapon_class_value; cls.visible=player_page_visible;
            cls.binding_id="action.weapon_class"; cls.section=page_names[extras::Player];
            menu->add_item(&cls);
            victory_menu_item give{}; give.struct_size=sizeof(give);
            give.label="Silah ver";
            give.description="Seçili sınıftaki silahı verir. Shift ile listede onar onar ilerlersin.";
            give.on_activate=class_weapon_activate; give.on_adjust=class_weapon_adjust; give.value=class_weapon_value;
            give.describe=class_weapon_describe;
            give.visible=player_page_visible;
            give.binding_id="action.give_class_weapon"; give.section=page_names[extras::Player];
            menu->add_item(&give);
        }
    }
    for(int order=0;order<extras::Count;++order) {
        // The two vehicle target rows come first; the rest keep their catalog order.
        const int rest=order-2;
        const int i=order<2 ? extras::SelectVehicleTarget+order :
            rest<extras::SelectVehicleTarget ? rest : rest+2;
        if (!extras::vehicle_access_enabled && i==extras::RemoveTracker) continue;
        bool startsAtNormal = i==extras::Run || i==extras::Weather || i==extras::Slow || i==extras::Gravity ||
            i==extras::Traffic || i==extras::Peds || i==extras::EnginePower || i==extras::TopSpeed ||
            i==extras::Rain || i==extras::Snow || i==extras::Wind || i==extras::BodyShape;
        auto& state=extra_rows[i];state={i,startsAtNormal ? 1 : 0};
        const auto& spec=extras::features[i];
        if (spec.page == extras::Home) continue;
        victory_menu_item item{};item.struct_size=sizeof(item);
        item.label=spec.label;item.description=spec.description;item.user=&state;
        item.section=page_names[spec.page];
        item.visible=extra_visible;item.on_activate=extra_apply;item.on_adjust=(!spec.toggle && spec.count>1) ? extra_adjust : nullptr;item.value=extra_value;
        const auto binding="action.extra."+std::to_string(i);
        item.binding_id=binding.c_str();
        if (i==extras::SelectVehicleTarget) item.describe=vehicle_target_description;
        item.experimental=spec.experimental;
        menu->add_item(&item);
        if (i==extras::ClearVehicleTarget) {
            victory_menu_item cat_item{}; cat_item.struct_size = sizeof(cat_item);
            cat_item.label = "Araç sınıfı";
            cat_item.description = "Çağrılacak araç listesini kategoriye göre filtreler.";
            cat_item.on_adjust = spawn_category_adjust;
            cat_item.value = spawn_category_value;
            cat_item.visible = spawn_category_visible;
            cat_item.binding_id = "action.vehicle_spawn_category";
            cat_item.section = page_names[extras::Vehicle];
            menu->add_item(&cat_item);

            victory_menu_item spawn_item{}; spawn_item.struct_size = sizeof(spawn_item);
            spawn_item.label = "Araç çağır";
            spawn_item.description = "Seçili aracı önünde oluşturur. Shift ile listede onar onar ilerlersin.";
            spawn_item.on_activate = spawn_activate;
            spawn_item.on_adjust = spawn_adjust;
            spawn_item.value = spawn_value;
            spawn_item.describe = spawn_describe;
            spawn_item.visible = spawn_visible;
            spawn_item.binding_id = "action.spawn_vehicle";
            spawn_item.section = page_names[extras::Vehicle];
            menu->add_item(&spawn_item);

            victory_menu_item enter_item{}; enter_item.struct_size = sizeof(enter_item);
            enter_item.label = "Çağrılan araca bin";
            enter_item.description = "Araç oluşturulduğunda sürücü koltuğuna otomatik geçer.";
            enter_item.on_activate = spawn_enter_activate;
            enter_item.value = spawn_enter_value;
            enter_item.visible = spawn_enter_visible;
            enter_item.binding_id = "action.vehicle_spawn_enter";
            enter_item.section = page_names[extras::Vehicle];
            menu->add_item(&enter_item);
        }
    }
    if(settings_available) menu->add_settings(&current_page,extras::Settings);
    if (menu->struct_size >= offsetof(victory_menu_api, add_search_source) + sizeof(menu->add_search_source) &&
        menu->add_search_source) {
        victory_search_source source{};
        source.struct_size = sizeof(source);
        source.title = "Yerler";
        source.find = place_find;
        source.activate = place_pick;
        menu->add_search_source(&source);
    }
    char line[96];
    local_format(line, sizeof(line), "GTA 6 Vice Trainer %s yüklendi. F5 ile aç veya kapat", mod_version);
    host->log(VICTORY_MOD_LOG_INFO, line);
}

// The speedometer, when the settings turn it on. The numbers change ten times a second: the overlay repaints
// whenever what is drawn changes.
int number_setting(const char* id) {
    return menu->struct_size >= offsetof(victory_menu_api, setting_number) + sizeof(menu->setting_number) && menu->setting_number
        ? menu->setting_number(id) : 0;
}
void draw_speedometer(const victory_mod_frame* frame) {
    using Telemetry = int (*)(float*, int);
    static Telemetry telemetry = nullptr;
    if (!telemetry) telemetry = vitals_export<Telemetry>("vehicleTelemetry");
    if (!telemetry) return;
    static bool reading = false;
    const int unit = number_setting("speedometer");
    if (!unit) {
        if (reading) telemetry(nullptr, 0);
        reading = false;
        return;
    }
    reading = true;
    static speedometer::Reading shown;
    static ULONGLONG next = 0;
    float now[8]{};
    if (telemetry(now, 8) != 1) { next = 0; return; }
    if (GetTickCount64() >= next) {
        next = GetTickCount64() + 100;
        shown = {now[0], now[1], now[2], now[3], now[4], now[5], now[6], now[7]};
    }
    speedometer::draw(frame, shown, unit == 2, number_setting("speedometer_place"), number_setting("trip_computer") != 0,
        {local_text("Yol"), local_text("Süre"), local_text("Ortalama"), local_text("En yüksek"), local_text("Yakıt"), local_text("Motor")});
}

// The emote wheel is drawn by PlayerVitals: it gets its words here, again whenever the language changes.
void update_emote_texts() {
    static void (*send)(int, const char*) = nullptr;
    static std::string sent;
    if (!send) send = vitals_export<void (*)(int, const char*)>("emoteText");
    if (!send || sent == local_text(emote_text::source[emote_text::PageTitle])) return;
    sent = local_text(emote_text::source[emote_text::PageTitle]);
    for (int i = 0; i < emote_text::Count; ++i) send(i, local_text(emote_text::source[i]));
}

void VICTORY_MOD_CALL on_frame(const victory_mod_frame* frame) {
    if (!game || !menu) {
        frame->draw_text(24.0f, 24.0f, 20.0f, 0xFF7A7AFF, local_text("GTA 6 Vice Trainer için daha yeni bir SDK gerekiyor"));
        return;
    }
    const float delta = frame->delta_seconds;
    if (const int done = vitals(5)) {
        set_status(done < 0 ? VICTORY_MENU_BAD : VICTORY_MENU_GOOD,
            done == 7 ? "Odak arttı" : done == -7 ? "Odak artışı doğrulanamadı. Yeteneğin hikâyede açık olması gerekiyor" :
            done == 1 ? "Can dolduruldu" : done == 2 ? "Dayanıklılık yenilendi" : "İşlem bu karaktere uygulanamadı");
    }
    static int last_spam_protection = -1;
    const int current_spam_protection = spam_protection_on() ? 1 : 0;
    if (current_spam_protection != last_spam_protection && extra_control(4, current_spam_protection)) {
        last_spam_protection = current_spam_protection;
    }
    // No clip and free cam speeds from the General settings.
    if (menu->struct_size >= offsetof(victory_menu_api, setting_number) + sizeof(menu->setting_number) && menu->setting_number) {
        static int sent[2] = {-1, -1};
        const char* ids[2] = {"noclip_speed", "freecam_speed"};
        for (int i = 0; i < 2; ++i) {
            const int speed = menu->setting_number(ids[i]);
            if (speed > 0 && speed != sent[i] && extra_control(extras::set_speed, i, speed)) sent[i] = speed;
        }
        // The mouse wheel changes the speed of free cam or no clip, whichever is on (free cam first),
        // while the menu is closed: one a notch below 10 m/s, then steps of 5.
        const int notches = extra_control(extras::take_wheel);
        const int which = extra_control(1, extras::Freecam) ? 1 : extra_control(1, extras::Noclip) ? 0 : -1;
        if (notches && which >= 0 && !menu->is_open() &&
            menu->struct_size >= offsetof(victory_menu_api, set_setting_number) + sizeof(menu->set_setting_number) &&
            menu->set_setting_number) {
            int speed = menu->setting_number(ids[which]);
            for (int k = 0; k < std::abs(notches); ++k)
                speed = notches > 0 ? (speed < 10 ? speed + 1 : speed / 5 * 5 + 5)
                                    : (speed <= 10 ? speed - 1 : (speed - 1) / 5 * 5);
            speed = menu->set_setting_number(ids[which], speed);
            if (speed > 0) {
                char text[120];
                local_format(text, sizeof(text), which ? "Free cam hızı: %d m/sn" : "No clip hızı: %d m/sn", speed);
                menu->notify(VICTORY_MENU_INFO, text);
            }
        }
    }
    if (menu->is_open()) extra_control(extras::menu_open);
    update_emote_texts();
    update_extra_result();
    update_emote_files();
    update_last_session(delta);
    update_wanted_reset();
    update_weapon_give(delta);
    update_bank();
    update_waypoint_teleport(delta);
    update_place_teleport(delta);
    update_supply(delta);
    update_spawn();
    if (!world_hour_read) { // start the Set time row at the game's own hour
        uint32_t hour = 0;
        if (game->world_time(&hour, nullptr) == VICTORY_GAME_OK && hour < 24) {
            world_hour = static_cast<int>(hour);
            world_hour_read = true;
        }
    }
    draw_speedometer(frame);
    if (!menu->is_open()) {
        info_timer = 0.0f;
        return;
    }
    info_timer -= delta;
    if (info_timer <= 0.0f) {
        info_timer = 0.5f;
        refresh_info();
    }
    if (game->available(VICTORY_GAME_FEATURE_VEHICLES)) {
        models_timer -= delta;
        if (models_timer <= 0.0f) {
            models_timer = 2.0f;
            refresh_models();
        }
    }
}

void VICTORY_MOD_CALL on_unload() {
    if (focus_lock_state() > 0 && game->set_focus_lock) game->set_focus_lock(0);
    if(game)finish_wanted_reset();
    vitals(6);
    if (host_api) {
        host_api->log(VICTORY_MOD_LOG_INFO, "GTA 6 Vice Trainer kapatıldı");
    }
    host_api = nullptr;
}

const victory_mod_descriptor descriptor = {
    sizeof(victory_mod_descriptor),
    VICTORY_MOD_SDK_ABI_VERSION,
    "GTA 6 Vice Trainer",
    mod_version,
    on_load,
    on_frame,
    on_unload,
};

} // namespace

VICTORY_MOD_EXPORT const victory_mod_descriptor* VICTORY_MOD_CALL victory_mod_query() {
    return &descriptor;
}
