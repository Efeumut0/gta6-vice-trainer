// Damage taken: a share of every hit is given back, or taken once more. How a hit is told apart from a story script
// changing health comes from Senescento's VI - Damage Received Modifier (MIT, licenses/DamageReceivedModifier.txt);
// lowering damage is ours.
namespace damage {
constexpr float shares[] = {1.f, .1f, .25f, .5f, .75f, 1.5f, 2.f, 3.f, 5.f};
static_assert(std::size(shares) == extras::features[extras::DamageTaken].count);
constexpr int armourVital = 1; // -1 means no body armour
// A story scene can knock the player from full health to 1 in one frame and mean them to live.
constexpr float scriptedDrop = 140.f, scriptedLeft = 5.f;
constexpr int quietFrames = 4; // armour and health can drop a frame or two apart

Ped owner{};
float health = 0.f, armour = 0.f, carry = 0.f;
int sinceHit = 0;

bool supported() {
    return haveNatives({0x158C3F087DC97878ull, 0x742054EA53D89812ull, 0x8A0D044446E8FB87ull,
        0xC3357AF4A6E5DEC9ull, 0xD2AD278166CB163Bull, 0x219A3BDC96A283D9ull, 0xB23102F044E65382ull, 0x31DA83C1E4283C8Eull,
        0x27D3446F29D227B9ull, 0x0E3B205C046D5EFDull, 0xA7E3A4AAB81B1688ull, 0xE152AEA6B1DF64D3ull});
}
enum Cause { Unknown, Explosion, Other }; // Unknown: nothing hit the player (scripts, drugs, drowning)
Cause causeOf(Ped p, bool armourHit) {
    if (ENTITY::HAS_ENTITY_BEEN_DAMAGED_BY_ANY_VEHICLE(p)) return Other;
    if (FIRE::IS_EXPLOSION_IN_SPHERE(-1, whereIs(p), 15.f)) return Explosion;
    return armourHit || ENTITY::HAS_ENTITY_BEEN_DAMAGED_BY_ANY_PED(p) || FIRE::IS_ENTITY_ON_FIRE(p) ||
        PED::IS_PED_IN_MELEE_COMBAT(p) || PED::IS_PED_FALLING(p) || PED::IS_PED_RAGDOLL(p) ? Other : Unknown;
}
void tick(Ped p) {
    const int option = activeOptions[DamageTaken];
    if (!option || !p.valid()) { owner = {}; return; }
    const auto failed = nativeFailureCount();
    float hp = static_cast<float>(ENTITY::GET_ENTITY_HEALTH(p)), vest = PED::VI_GET_PED_VITAL(p, armourVital);
    if (nativeFailureCount() != failed || !std::isfinite(vest)) { owner = {}; return; }
    if (p != owner) { // first frame, another character or a respawn: nothing to compare with
        owner = p;
        health = hp;
        armour = vest;
        carry = 0.f;
        sinceHit = 0;
        return;
    }
    const float share = shares[option];
    // Health at 0 is a death, and the game empties the vest with it.
    const bool hurt = hp > 0.f && hp < health, vestHit = hp > 0.f && vest >= 0.f && vest < armour;
    sinceHit = hurt || vestHit ? 0 : (std::min)(sinceHit + 1, quietFrames);
    float change = 0.f; // what health still has to lose (positive) or get back
    if (vestHit) {
        const float extra = (armour - vest) * (share - 1.f), taken = (std::min)(extra, vest);
        change = extra - taken; // more than the vest has left goes to health
        vest -= taken;
        PED::VI_SET_PED_VITAL(p, vest, armourVital);
    }
    if (hurt) {
        const float drop = health - hp;
        const Cause cause = causeOf(p, vestHit);
        const bool scripted = drop >= scriptedDrop && hp <= scriptedLeft && cause != Explosion;
        if (cause != Unknown && !scripted) change += drop * (share - 1.f);
    }
    if (change != 0.f) {
        change += carry;
        const int whole = static_cast<int>(change); // health is a whole number: the rest waits for the next hit
        carry = change - static_cast<float>(whole);
        const float top = (std::max)(health, hp), want = std::clamp(hp - static_cast<float>(whole), 0.f, top);
        if (want != hp) {
            ENTITY::SET_ENTITY_HEALTH(p, static_cast<int>(want), Entity{}, FALSE, FALSE);
            hp = want;
        }
    } else if (hp > health) carry = 0.f; // healed
    health = hp;
    armour = vest;
    // The "damaged by" marks stay until cleared; an old one would make a script's change look like a hit.
    if (sinceHit >= quietFrames) ENTITY::CLEAR_ENTITY_LAST_DAMAGE_ENTITY(p);
}
}
