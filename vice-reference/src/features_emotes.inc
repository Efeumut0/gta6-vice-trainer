// The emote wheel's rows; the wheel itself is in ../emotes.
namespace dance {
constexpr int radius[] = {0, 25, 50, 100};
constexpr float volume[] = {1.f, .4f, 0.f};
bool loading = false;
std::atomic<ULONGLONG> menuSeen{0}; // when the trainer last said its menu is open

int why(emotes::State state) {
    return state == emotes::State::NoFiles ? emote_files_missing : state == emotes::State::BadFiles ? emote_files_bad : state == emotes::State::OtherMod ? emote_other_mod : not_supported;
}
int start() {
    if (loading) return duplicate_request;
    if (emotes::state() == emotes::State::On) return EmoteWheel + 1;
    if (const auto missing = emotes::check(); missing != emotes::State::Off) return why(missing);
    emotes::want(true);
    loading = true;
    return deferred;
}
void tick() {
    const ULONGLONG menu = menuSeen;
    emotes::Frame frame;
    frame.in_world = worldSince != 0;
    frame.busy = (menu && GetTickCount64() - menu < 250) || activeOptions[Noclip] || activeOptions[Freecam] || heroFlying();
    emotes::frame(frame);
    const auto state = emotes::state();
    if (!loading || state == emotes::State::Loading) return;
    loading = false;
    activeOptions[EmoteWheel] = state == emotes::State::On;
    completeAction(EmoteWheel, state == emotes::State::On ? EmoteWheel + 1 : why(state));
}
void release() {
    emotes::want(false);
    emotes::party(0);
    uint64_t done, total;
    emotes::pack(emote_pack::Cancel, done, total);
    loading = false;
    menuSeen = 0;
}
}
