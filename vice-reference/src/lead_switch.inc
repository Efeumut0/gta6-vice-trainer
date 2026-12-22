// Switching between Jason and Lucia where you stand, and the character fix that brings your own lead back after a
// model change or a stuck switch. Steps and waits follow Riptide's switchLead / recoverStory (MIT): the ped is never
// moved in the same frame as the switch, since that crashed the game. Runs last in the frame and waits frames itself.
namespace lead_switch {
using extension::alive;
constexpr uint64_t kReadyForSwitch = 0x317FC19343F91A7Bull, kDespawnPerschar = 0x093C2D7884DFB077ull;
constexpr uint32_t kLeads[] = {extension::playerLucia, extension::playerJason}; // as currentCharacter() counts them

Ped pedOf(uint32_t who) {
    const Entity record = PERSCHAR::VI_GET_PERSISTENT_CHARACTER(who);
    return record.valid() ? PERSCHAR::_GET_PERSCHAR_PED_INDEX(record) : Ped{};
}
template<class Test> bool waitFor(ULONGLONG ms, Test test) {
    const ULONGLONG until = GetTickCount64() + ms;
    while (!test()) {
        if (GetTickCount64() >= until) return false;
        WAIT(50);
    }
    return true;
}
bool usable(Ped p) { return alive(p) && !ENTITY::IS_ENTITY_DEAD(p); }
// The lead's own ped; one the game has put away is brought into the world from their persistent character.
Ped bring(uint32_t who) {
    if (const Ped now = pedOf(who); usable(now)) return now;
    Entity record = PERSCHAR::VI_GET_PERSISTENT_CHARACTER(who);
    if (!record.valid()) record = PERSCHAR::_CREATE_PERSISTENT_CHARACTER(who);
    if (!record.valid() || !PERSCHAR::_IS_PERSISTENT_CHARACTER_VALID(record)) return {};
    if (PERSCHAR::_IS_PERSISTENT_CHARACTER_DEAD(record)) { PERSCHAR::_REVIVE_PERSCHAR(record); WAIT(200); }
    Ped found{};
    const auto there = [&] { found = PERSCHAR::_GET_PERSCHAR_PED_INDEX(record); return usable(found); };
    PERSCHAR::_FORCE_SPAWN_PERSCHAR(record);
    if (waitFor(5000, there)) return found;
    if (!nativeExists(kDespawnPerschar)) return {};
    vh::invoke<void>(kDespawnPerschar, record);
    waitFor(2000, [&] { return !alive(PERSCHAR::_GET_PERSCHAR_PED_INDEX(record)); });
    PERSCHAR::_FORCE_SPAWN_PERSCHAR(record);
    return waitFor(6000, there) ? found : Ped{};
}
void wake(Ped p) {
    ENTITY::FREEZE_ENTITY_POSITION(p, FALSE);
    ENTITY::SET_ENTITY_COLLISION(p, TRUE, TRUE, FALSE);
    ENTITY::SET_ENTITY_HAS_GRAVITY(p, TRUE);
    ENTITY::SET_ENTITY_INVINCIBLE(p, FALSE);
    if (!ENTITY::IS_ENTITY_VISIBLE(p)) ENTITY::SET_ENTITY_VISIBLE(p, TRUE);
}
void place(Ped p, Vector3 at, float heading) {
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, at, FALSE, FALSE, FALSE, -1.f);
    ENTITY::SET_ENTITY_HEADING(p, heading);
}
// Moves control into `target`, put beside you first, and leaves you on the spot you had.
bool take(Ped from, Ped target) {
    const Vector3 spot = ENTITY::GET_ENTITY_COORDS(from, FALSE);
    const Vector3 side = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(from, {1.5f, 0.f, 0.f, 0.f});
    const float heading = ENTITY::GET_ENTITY_HEADING(from);
    if (!extension::finitePosition(spot) || !extension::finitePosition(side)) return false;
    waitFor(2000, [&] { return !alive(target) || PED::IS_PED_READY_TO_RENDER(target); });
    if (!usable(target)) return false;
    wake(target);
    TASK::CLEAR_PED_TASKS_IMMEDIATELY(target, FALSE, FALSE); // out of whatever they were doing, a car too
    place(target, side, heading);
    WAIT(300);
    waitFor(2000, [&] { return vh::invoke<BOOL>(kReadyForSwitch, target) != FALSE; });
    const auto mine = [&] { return PLAYER::PLAYER_PED_ID() == target; };
    if (!usable(target)) return false;
    vh::invoke<BOOL>(player_model::kChangePlayerToPed, PLAYER::GET_PLAYER_INDEX(), target, BOOL{FALSE}, BOOL{FALSE}, BOOL{FALSE});
    if (!waitFor(2000, mine)) {
        vh::invoke<BOOL>(player_model::kChangePlayerToPed, PLAYER::GET_PLAYER_INDEX(), target, BOOL{TRUE}, BOOL{FALSE}, BOOL{FALSE});
        if (!waitFor(2000, mine)) return false;
    }
    WAIT(150);
    if (alive(from)) {
        const Vector3 aside = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(from, {-3.f, 0.f, 0.f, 0.f});
        if (extension::finitePosition(aside)) place(from, aside, heading);
    }
    place(target, spot, heading);
    waitFor(3000, [] { return !extension::busyScreen(); });
    WAIT(300);
    return true;
}
bool natives() {
    return extension::haveNatives({player_model::kChangePlayerToPed, 0xCFF4391AEED220A9ull, 0x9351E011CE38F58Eull,
        0x88668B8DF3523C56ull, 0x9A7C26AEB0891C98ull, 0x273014C35F437051ull, kReadyForSwitch});
}
int refused(Ped me) {
    if (!natives()) return -6;
    if (!usable(me) || extension::busyScreen()) return -1;
    if (player_model::working.load()) return extras::duplicate_request;
    return extension::onFoot(me) ? 0 : -3;
}
int switchLead(Ped me) {
    if (const int why = refused(me)) return why;
    const int now = extension::currentCharacter();
    if (now < 0 || pedOf(kLeads[now]) != me) return extras::story_only;
    const Ped other = bring(kLeads[1 - now]);
    if (!usable(other)) return -4;
    return take(me, other) ? 1 : -7;
}
int fix(Ped me) {
    if (!natives()) return -6;
    if (!alive(me) || extension::busyScreen()) return -1;
    // Everything the trainer may have left on the body.
    extension::activeOptions[extras::Invisible] = 0;
    extension::activeOptions[extras::HeroFlight] = 0;
    extension::activeOptions[extras::WaterWalk] = 0;
    extension::activeOptions[extras::Noclip] = 0;
    for (const uint32_t who : kLeads) {
        if (pedOf(who) != me) continue;
        wake(me); // you are Jason or Lucia: only stuck, frozen or hidden
        if (extension::onFoot(me)) TASK::CLEAR_PED_TASKS_IMMEDIATELY(me, FALSE, FALSE);
        PED::SET_PED_CAN_RAGDOLL(me, TRUE);
        return 1;
    }
    if (!extension::onFoot(me)) return -3;
    // In another body: your own ped from before the change, else the lead the story is on, else the other one.
    const Ped before = player_model::own;
    Ped target = usable(before) && before != me ? before : Ped{};
    const int current = extension::currentCharacter();
    for (const int i : {current == 0 ? 0 : 1, current == 0 ? 1 : 0})
        if (!usable(target)) target = bring(kLeads[i]);
    if (!usable(target)) return -4;
    if (!take(me, target)) return -7;
    player_model::remove(player_model::made);
    player_model::own = {};
    player_model::currentModel.store(0);
    player_model::swapped.store(0);
    return 1;
}
void tick(Ped me) {
    const int asked = extension::leadRequest.exchange(0);
    if (!asked) return;
    const extras::Id id = asked == 1 ? extras::SwitchLead : extras::CharacterFix;
    const int result = asked == 1 ? switchLead(me) : fix(me);
    extension::completeAction(id, result == 1 ? int(id) + 1 : result);
}
}
