// The dances: made from VI Emotes 2.0.1 (scripts/lib/vi_emotes_rdr.luau and JL_FIXED in vi_emotes.luau), MIT: see
// licenses/VIEmotes.txt. Places are metres right / forward of the leader, turns degrees counter-clockwise, times
// seconds. J2L: Jason leads Lucia; L2J the other way round.
// Toony Stride is a dance for one here: the script's queue that walks along behind you was not taken over.
#pragma once
#include <string>
#include <unordered_map>
#include <vector>

namespace vi_cat {

struct GapPoint { float t, fwd, right; };

// Hands (or a hand and a back) that meet: bone a is the leader's, b the partner's.
struct TouchDef {
    const char* bone_a;
    const char* bone_b;
    const char* one_sided = ""; // "a" or "b": only that side reaches
    bool avg_delta = false;
    bool exact_gap = false;
    bool height_only = false;
    float t0 = 0.0f, t1 = 0.0f, t_probe = 0.0f;
    float lead = 0.35f, tail = 0.35f;
    float ez = 0.0f;
    std::vector<GapPoint> gap;
    bool place = false; // a one-sided touch that still decides where the partner stands
    bool nose = false;  // aim at the partner's nose
};

struct GroupRole {
    const char* clip;
    float x = 0.0f, y = 0.0f, yaw = 0.0f;
    float min_dist = 0.0f; // never closer to the leader than this
    std::vector<TouchDef> touch, touch_j2l, touch_l2j;
};

struct ClipPair {
    const char* player = "";
    const char* partner = "";
};

struct EmoteDef {
    std::string id;
    std::string label;
    std::string pose; // the clip
    std::string solo; // the waiting clip of a group dance that needs someone
    float intro_s = 0.0f, loop_s = 0.0f;
    bool loops = true;
    bool walk = false;
    float move_speed = 0.0f;
    bool forward_only = true;
    bool intro_wav = false, loop_wav = false;
    bool is_new = false;
    bool is_experimental = false;
    bool party = true;
    bool has_jl_clips = false;
    ClipPair jl_j2l{}, jl_l2j{};
    std::vector<GroupRole> group;
};

struct JlSpot { float x, y; };

// Where the partner stands when Jason and Lucia do a group dance together.
inline const std::unordered_map<std::string, JlSpot>& jl_fixed_spots() {
    static const std::unordered_map<std::string, JlSpot> spots = {
        {"bearhug:1:L2J", {0.040f, 1.120f}},
        {"bearhug:1:J2L", {0.040f, 1.120f}},
        {"highfive:1:L2J", {0.800f, 1.080f}},
        {"highfive:1:J2L", {0.770f, 1.030f}},
        {"fusionhah:1:L2J", {-1.420f, 0.080f}},
        {"fusionhah:1:J2L", {-1.390f, 0.020f}},
        {"shakesplit:1:L2J", {-0.080f, 1.210f}},
        {"shakesplit:1:J2L", {-0.090f, 1.100f}},
        {"feelit:1:L2J", {0.030f, 1.230f}},
        {"feelit:1:J2L", {0.000f, 1.180f}},
        {"lastforever:1:L2J", {1.470f, 0.000f}},
        {"lastforever:1:J2L", {1.470f, 0.000f}},
        {"nevercantell:1:L2J", {0.000f, 1.130f}},
        {"nevercantell:1:J2L", {0.000f, 1.130f}},
        {"fistbump:1:L2J", {0.026f, 1.433f}},
        {"fistbump:1:J2L", {0.018f, 1.359f}},
        {"boop:1:L2J", {0.036f, 1.013f}},
        {"boop:1:J2L", {-0.028f, 0.975f}},
        {"illegal:1:L2J", {0.019f, 1.390f}},
        {"illegal:1:J2L", {-0.009f, 1.397f}},
        {"bazooka:1:L2J", {-0.800f, -0.003f}},
        {"bazooka:1:J2L", {-0.800f, -0.080f}},
        {"businessupfront:1:L2J", {-0.010f, 1.430f}},
        {"businessupfront:1:J2L", {-0.052f, 1.419f}},
    };
    return spots;
}

// id, name, intro and loop length, loops, walks, walking speed, forward only, has intro and loop music, new, trial
inline EmoteDef dance(const char* id, const char* label, float intro, float loop, bool loops, bool walk, float speed,
                      bool forward_only, bool intro_wav, bool loop_wav, bool is_new, bool trial = false) {
    EmoteDef e;
    e.id = e.pose = id;
    e.label = label;
    e.intro_s = intro;
    e.loop_s = loop;
    e.loops = loops;
    e.walk = walk;
    e.move_speed = speed;
    e.forward_only = forward_only;
    e.intro_wav = intro_wav;
    e.loop_wav = loop_wav;
    e.is_new = is_new;
    e.is_experimental = trial;
    return e;
}

inline std::vector<EmoteDef> build_custom_emotes() {
    std::vector<EmoteDef> v;
    v.reserve(157);
    {
        EmoteDef e = dance("nevercantell", "You Never Can Tell", 0.500f, 18.433f, true, false, 0.000f, true, true, true, true);
        e.party = false;
        e.group.push_back({"nevercantell_j1", 0.000f, 1.150f, 180.0f, 0.000f, {}, {}, {}});
        v.push_back(std::move(e));
    }
    {
        EmoteDef e = dance("gogopowerrangers", "Go Go Power Rangers", 3.700f, 6.667f, true, false, 0.000f, true, true, false, true);
        e.party = false;
        e.group.push_back({"gogopowerrangers_black", 1.350f, -0.950f, 0.0f, 0.000f, {}, {}, {}});
        e.group.push_back({"gogopowerrangers_yellow", -1.350f, -0.950f, 0.0f, 0.000f, {}, {}, {}});
        e.group.push_back({"gogopowerrangers_pink", 0.720f, -1.850f, 0.0f, 0.000f, {}, {}, {}});
        e.group.push_back({"gogopowerrangers_blue", -0.720f, -1.850f, 0.0f, 0.000f, {}, {}, {}});
        v.push_back(std::move(e));
    }
    {
        EmoteDef e = dance("bearhug", "Bear Hug", 4.500f, 4.500f, false, false, 0.000f, true, true, false, true);
        e.party = false;
        e.solo = "bearhug_wait";
        e.has_jl_clips = true;
        e.jl_j2l = {"bearhug_l", "bearhug_j"};
        e.jl_l2j = {"bearhug_j", "bearhug_l"};
        {
        GroupRole r{"bearhug_j1", 0.020f, 1.100f, 180.0f, 0.000f, {}, {}, {}};
        r.touch.push_back({"SKEL_R_Hand", "SKEL_Spine5", "a", true, false, false, 1.200f, 2.760f, 1.750f,
            0.260f, 0.260f, 0.100f, {{1.750f, 0.165f, -0.070f}}});
        r.touch.push_back({"SKEL_L_Hand", "SKEL_Spine3", "a", true, false, false, 1.200f, 2.760f, 1.750f,
            0.260f, 0.260f, 0.055f, {{1.750f, 0.145f, -0.088f}}});
        r.touch.push_back({"SKEL_Spine5", "SKEL_R_Hand", "b", true, false, false, 1.200f, 2.760f, 1.750f,
            0.260f, 0.260f, -0.120f, {{1.750f, 0.140f, -0.072f}}});
        r.touch.push_back({"SKEL_Spine3", "SKEL_L_Hand", "b", true, false, false, 1.200f, 2.760f, 1.750f,
            0.260f, 0.260f, -0.075f, {{1.750f, 0.135f, -0.110f}}});
        r.touch_j2l.push_back({"SKEL_Spine5", "SKEL_R_Hand", "b", true, true, false, 1.200f, 2.760f, 1.750f,
            0.280f, 0.280f, -0.095f, {{1.750f, 0.145f, -0.065f}}});
        r.touch_j2l.push_back({"SKEL_Spine2", "SKEL_L_Hand", "b", true, true, false, 1.200f, 2.760f, 1.750f,
            0.280f, 0.280f, -0.095f, {{1.750f, 0.095f, -0.110f}}});
        r.touch_j2l.push_back({"SKEL_R_Hand", "SKEL_Spine4", "a", true, true, false, 1.200f, 2.760f, 1.750f,
            0.280f, 0.280f, 0.115f, {{1.750f, 0.105f, 0.005f}}});
        r.touch_j2l.push_back({"SKEL_L_Hand", "SKEL_Spine2", "a", true, true, false, 1.200f, 2.760f, 1.750f,
            0.280f, 0.280f, 0.055f, {{1.750f, 0.070f, -0.115f}}});
        r.touch_l2j.push_back({"SKEL_R_Hand", "SKEL_Spine5", "a", true, true, false, 1.200f, 2.760f, 1.750f,
            0.280f, 0.280f, 0.095f, {{1.750f, 0.145f, -0.065f}}});
        r.touch_l2j.push_back({"SKEL_L_Hand", "SKEL_Spine2", "a", true, true, false, 1.200f, 2.760f, 1.750f,
            0.280f, 0.280f, 0.095f, {{1.750f, 0.095f, -0.110f}}});
        r.touch_l2j.push_back({"SKEL_Spine4", "SKEL_R_Hand", "b", true, true, false, 1.200f, 2.760f, 1.750f,
            0.280f, 0.280f, -0.115f, {{1.750f, 0.105f, 0.005f}}});
        r.touch_l2j.push_back({"SKEL_Spine2", "SKEL_L_Hand", "b", true, true, false, 1.200f, 2.760f, 1.750f,
            0.280f, 0.280f, -0.055f, {{1.750f, 0.070f, -0.115f}}});
        e.group.push_back(std::move(r));
        }
        v.push_back(std::move(e));
    }
    {
        EmoteDef e = dance("highfive", "High Five", 1.667f, 1.667f, false, false, 0.000f, true, true, false, true);
        e.party = false;
        e.solo = "highfive_wait";
        {
        GroupRole r{"highfive", 0.750f, 0.700f, 140.0f, 0.000f, {}, {}, {}};
        r.touch.push_back({"SKEL_R_Hand", "SKEL_R_Hand", "", false, false, false, 0.580f, 0.740f, 0.690f,
            0.320f, 0.300f, 0.000f, {{0.690f, -0.050f, -0.014f}}});
        e.group.push_back(std::move(r));
        }
        v.push_back(std::move(e));
    }
    {
        EmoteDef e = dance("fusionhah", "Fusion! Hah!!", 7.400f, 7.400f, false, false, 0.000f, true, true, false, true);
        e.party = false;
        e.solo = "fusionhah_wait";
        {
        GroupRole r{"fusionhah_j1", -1.350f, 0.000f, 0.0f, 0.000f, {}, {}, {}};
        r.touch.push_back({"SKEL_R_Finger13", "SKEL_L_Finger13", "", false, false, false, 4.050f, 5.750f, 4.500f,
            0.400f, 0.300f, 0.000f, {{4.500f, -0.002f, 0.055f}}});
        r.touch.push_back({"SKEL_L_Finger13", "SKEL_R_Finger13", "", false, false, false, 4.050f, 5.750f, 4.500f,
            0.400f, 0.300f, 0.000f, {{4.500f, -0.004f, 0.048f}}});
        e.group.push_back(std::move(r));
        }
        v.push_back(std::move(e));
    }
    {
        EmoteDef e = dance("lastforever", "Last Forever", 0.667f, 11.633f, true, false, 0.000f, true, false, true, true);
        e.party = false;
        e.group.push_back({"lastforever_j1", 1.500f, 0.000f, 0.0f, 0.000f, {}, {}, {}});
        v.push_back(std::move(e));
    }
    {
        EmoteDef e = dance("shakesplit", "Shake & Split", 4.167f, 4.167f, false, false, 0.000f, true, true, false, true);
        e.party = false;
        e.solo = "shakesplit_wait";
        {
        GroupRole r{"shakesplit_j1", 0.000f, 1.100f, 180.0f, 0.000f, {}, {}, {}};
        r.touch.push_back({"SKEL_R_Hand", "SKEL_R_Hand", "", false, false, false, 0.850f, 1.880f, 1.520f,
            0.350f, 0.300f, 0.000f, {{1.520f, -0.009f, 0.092f}}});
        e.group.push_back(std::move(r));
        }
        v.push_back(std::move(e));
    }
    {
        EmoteDef e = dance("feelit", "Feel It", 1.367f, 7.967f, true, false, 0.000f, true, true, true, true);
        e.party = false;
        {
        GroupRole r{"feelit_j1", 0.000f, 1.000f, 180.0f, 0.000f, {}, {}, {}};
        r.touch.push_back({"SKEL_L_Hand", "SKEL_R_Hand", "", false, false, false, 0.900f, 2.950f, 1.800f,
            0.300f, 0.250f, 0.000f, {{1.800f, -0.078f, 0.000f}}});
        r.touch.push_back({"SKEL_R_Hand", "SKEL_L_Hand", "", false, false, false, 0.650f, 3.000f, 1.800f,
            0.300f, 0.250f, 0.000f, {{1.800f, -0.083f, 0.000f}}});
        r.touch.push_back({"SKEL_R_Hand", "SKEL_L_Hand", "", false, false, false, 8.550f, 9.300f, 8.950f,
            0.300f, 0.250f, 0.000f, {{8.950f, -0.083f, 0.000f}}});
        r.touch.push_back({"SKEL_L_Hand", "SKEL_R_Hand", "", false, false, false, 8.950f, 9.300f, 9.200f,
            0.250f, 0.250f, 0.000f, {{9.200f, -0.089f, 0.000f}}});
        e.group.push_back(std::move(r));
        }
        v.push_back(std::move(e));
    }
    {
        EmoteDef e = dance("fistbump", "Fist Bump", 3.667f, 3.667f, false, false, 0.000f, true, true, false, true);
        e.party = false;
        e.solo = "fistbump_wait";
        {
        GroupRole r{"fistbump_j1", 0.040f, 1.400f, 180.0f, 0.000f, {}, {}, {}};
        r.touch.push_back({"SKEL_R_Hand", "SKEL_R_Hand", "", false, false, false, 0.700f, 0.850f, 0.770f,
            0.300f, 0.300f, 0.000f, {{0.770f, -0.210f, 0.096f}}});
        e.group.push_back(std::move(r));
        }
        v.push_back(std::move(e));
    }
    {
        EmoteDef e = dance("boop", "Boop!", 5.733f, 5.733f, false, false, 0.000f, true, true, false, true);
        e.party = false;
        e.solo = "boop_wait";
        {
        GroupRole r{"boop_j1", 0.000f, 1.000f, 180.0f, 0.000f, {}, {}, {}};
        r.touch.push_back({"SKEL_R_Finger13", "SKEL_Head", "a", false, false, false, 2.550f, 2.750f, 2.650f,
            0.350f, 0.300f, -0.004f, {{2.650f, -0.092f, 0.000f}}, true, true});
        e.group.push_back(std::move(r));
        }
        v.push_back(std::move(e));
    }
    {
        EmoteDef e = dance("illegal", "Illegal", 0.000f, 6.767f, true, false, 0.000f, true, false, true, true);
        e.party = false;
        e.solo = "illegal_wait";
        {
        GroupRole r{"illegal_j1", 0.020f, 1.300f, 180.0f, 0.000f, {}, {}, {}};
        r.touch.push_back({"SKEL_R_Hand", "SKEL_R_Hand", "", false, false, false, 0.000f, 6.760f, 3.300f,
            0.300f, 0.300f, 0.000f, {{3.300f, -0.125f, 0.019f}}});
        e.group.push_back(std::move(r));
        }
        v.push_back(std::move(e));
    }
    {
        EmoteDef e = dance("bazooka", "Bazooka", 0.400f, 11.967f, true, false, 0.000f, true, true, true, true);
        e.party = false;
        {
        GroupRole r{"bazooka_j1", -0.820f, 0.000f, 0.0f, 0.800f, {}, {}, {}};
        r.touch.push_back({"SKEL_R_Hand", "SKEL_R_Hand", "", false, false, false, 4.700f, 5.200f, 4.770f,
            0.300f, 0.250f, 0.000f, {{4.770f, 0.020f, -0.015f}, {5.170f, 0.002f, -0.060f}}});
        e.group.push_back(std::move(r));
        }
        v.push_back(std::move(e));
    }
    {
        EmoteDef e = dance("businessupfront", "Business Up Front", 6.333f, 6.333f, false, false, 0.000f, true, true, false, true);
        e.party = false;
        e.solo = "businessupfront_wait";
        {
        GroupRole r{"businessupfront_j1", 0.000f, 1.350f, 180.0f, 0.000f, {}, {}, {}};
        r.touch.push_back({"SKEL_R_Hand", "SKEL_R_Hand", "", false, false, false, 0.600f, 1.250f, 0.950f,
            0.300f, 0.250f, 0.005f, {{0.950f, -0.079f, 0.078f}}});
        e.group.push_back(std::move(r));
        }
        v.push_back(std::move(e));
    }
    v.push_back(dance("toonystride", "Toony Stride", 0.533f, 11.467f, true, true, 1.533f, true, true, true, true));
    v.push_back(dance("hurtknee", "Hurt Knee", 12.400f, 12.400f, false, false, 0.000f, true, true, false, true));
    v.push_back(dance("merehuso", "Me Rehuso", 0.367f, 9.167f, true, false, 0.000f, true, true, true, true));
    v.push_back(dance("cicada", "Cicada", 0.600f, 5.367f, true, false, 0.000f, true, true, true, true));
    v.push_back(dance("spenddat", "Spend Dat", 0.433f, 10.667f, true, false, 0.000f, true, true, true, true));
    v.push_back(dance("shakeit", "Shake It", 0.633f, 12.800f, true, false, 0.000f, true, true, true, true));
    v.push_back(dance("laughitup", "Laugh It Up", 1.667f, 7.467f, true, false, 0.000f, true, true, true, true));
    v.push_back(dance("renegade", "The Renegade", 0.000f, 12.900f, true, false, 0.000f, true, false, true, true));
    v.push_back(dance("sayso", "Say So", 0.000f, 8.600f, true, false, 0.000f, true, false, true, true));
    v.push_back(dance("boneless", "Boneless", 0.000f, 3.200f, true, false, 0.000f, true, false, true, true));
    v.push_back(dance("infinitedab", "Infinite Dab", 0.700f, 1.000f, true, false, 0.000f, true, true, true, true));
    v.push_back(dance("rollie", "Rollie", 0.000f, 13.267f, true, false, 0.000f, true, false, true, true));
    v.push_back(dance("itsdynamite", "It's Dynamite!", 0.000f, 8.433f, true, false, 0.000f, true, false, true, true));
    v.push_back(dance("imdiamond", "I'm Diamond", 0.000f, 8.433f, true, false, 0.000f, true, false, true, true));
    v.push_back(dance("bimbamboom", "Bim Bam Boom", 0.000f, 7.767f, true, false, 0.000f, true, false, true, true));
    v.push_back(dance("officechariot", "Office Chariot", 1.200f, 9.167f, true, true, 0.803f, true, true, true, true, true));
    v.push_back(dance("birdbrain", "BIRDBRAIN", 0.433f, 24.000f, true, false, 0.000f, true, true, true, true));
    v.push_back(dance("mikumiku", "Miku Miku ni Shite Ageru", 0.533f, 12.000f, true, false, 0.000f, true, true, true, true));
    v.push_back(dance("pekorap", "Peko Rap", 2.367f, 8.567f, true, true, 1.218f, true, true, true, true));
    v.push_back(dance("pinkyup", "PINKY UP", 0.633f, 25.267f, true, false, 0.000f, true, true, true, true));
    v.push_back(dance("ishowflip", "IShowFlip", 4.267f, 4.267f, false, false, 0.000f, true, true, false, true));
    v.push_back(dance("redred", "REDRED", 0.433f, 15.867f, true, false, 0.000f, true, true, true, true));
    v.push_back(dance("shediditagain", "SHE DID IT AGAIN", 0.800f, 9.900f, true, false, 0.000f, true, true, true, true));
    v.push_back(dance("shebugging", "She Bugging (Whatchu Gonna Do)", 0.533f, 7.700f, true, false, 0.000f, true, true, true, true));
    v.push_back(dance("musicboxmannequin", "Music Box Mannequin", 1.900f, 11.467f, true, true, 1.000f, true, true, true, true));
    v.push_back(dance("cryforme", "Cry For Me", 0.500f, 15.500f, true, false, 0.000f, true, true, true, true));
    v.push_back(dance("6foot7foot", "6 Foot 7 Foot", 6.100f, 28.567f, true, false, 0.000f, true, true, true, true));
    v.push_back(dance("itsme", "It's Me", 4.500f, 13.067f, true, false, 0.000f, true, true, true, true));
    v.push_back(dance("jump", "Jump", 0.467f, 13.233f, true, false, 0.000f, true, true, true, true));
    v.push_back(dance("fiestaflame", "Fiesta Flame", 5.733f, 5.333f, true, false, 0.000f, true, true, true, false));
    v.push_back(dance("chaostheory", "Assumptions", 0.400f, 2.433f, true, false, 0.000f, true, true, true, false));
    v.push_back(dance("ringer", "Back On 74", 0.000f, 6.567f, true, true, 1.042f, true, false, true, false));
    v.push_back(dance("jellyfrog", "Fishin'", 0.000f, 9.900f, true, true, 1.007f, true, false, true, false));
    v.push_back(dance("technozombie", "Reanimated", 0.000f, 4.800f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("floss", "Floss", 0.000f, 1.600f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("dignified", "What You Want", 0.500f, 16.333f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("shootdance", "Hype", 0.000f, 3.567f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("fazbearband", "The Fazbear Band", 1.667f, 10.000f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("bigguy", "Big Guy", 0.433f, 8.333f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("billybounce", "Billy Bounce", 0.000f, 11.233f, true, true, 1.200f, true, false, true, false));
    v.push_back(dance("gocatgo", "Go Cat Go", 2.633f, 9.600f, true, true, 2.800f, true, true, true, false));
    v.push_back(dance("stayafloat", "Stay Afloat", 0.533f, 11.267f, true, true, 2.099f, true, false, true, false));
    v.push_back(dance("esdeekid", "EsDeeKid", 0.433f, 13.333f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("fireball", "Fireball", 1.067f, 7.800f, true, true, 0.593f, true, true, true, false));
    v.push_back(dance("getgriddy", "Get Griddy", 0.000f, 6.067f, true, true, 2.400f, true, false, true, false));
    v.push_back(dance("orangejustice", "Orange Justice", 0.600f, 6.500f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("dootdoot", "Doot Doot (6 7)", 3.567f, 3.567f, false, false, 0.000f, true, true, false, false));
    v.push_back(dance("electroswing", "Electro Swing", 0.000f, 8.000f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("shimmer", "Shimmer", 0.000f, 7.667f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("defaultdance", "Default Dance", 6.800f, 6.800f, false, false, 0.000f, true, true, false, false));
    v.push_back(dance("mikumikubeam", "Miku Miku Beam", 0.367f, 10.000f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("ninjastyle", "Ninja Style", 0.000f, 7.467f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("scenario", "Scenario", 0.000f, 8.133f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("takethel", "Take The L", 0.000f, 0.800f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("tidy", "Tidy", 0.000f, 7.800f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("electroshuffle", "Electro Shuffle", 0.000f, 8.433f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("themacarena", "The Macarena", 0.000f, 9.300f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("summer", "Summer", 1.000f, 7.500f, true, true, 1.000f, true, true, true, false));
    v.push_back(dance("clickclickflash", "Click Click Flash", 0.700f, 8.700f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("jabbaswitchway", "Jabba Switchway", 2.567f, 7.600f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("dothesplit", "Do the 'Split", 0.000f, 13.233f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("dracula", "Dracula", 1.567f, 8.333f, true, false, 0.000f, true, true, true, false));
    v.push_back(dance("luxefit", "Luxe 'Fit", 4.933f, 8.333f, true, false, 0.000f, true, true, true, false));
    v.push_back(dance("fresh", "Fresh", 0.000f, 5.067f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("freestylin", "Freestylin'", 0.000f, 6.267f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("swolecat", "Swole Cat", 2.067f, 8.000f, true, false, 0.000f, true, true, true, false));
    v.push_back(dance("zany", "Zany", 0.000f, 9.133f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("hangloosecelebration", "Hang Loose Celebration", 0.000f, 9.133f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("crackdown", "Crackdown", 0.000f, 6.667f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("aroundtheworld", "Around the World", 0.500f, 7.933f, true, true, 0.504f, true, true, true, false));
    v.push_back(dance("crabby", "Crabby", 0.000f, 7.633f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("realslimshady", "Real Slim Shady", 0.767f, 9.167f, true, false, 0.000f, true, true, true, false));
    v.push_back(dance("gangnamstyle", "Gangnam Style", 0.000f, 7.233f, true, true, 1.000f, true, false, true, false));
    v.push_back(dance("tothebeat", "To the Beat", 0.633f, 6.967f, true, false, 0.000f, true, true, true, false));
    v.push_back(dance("flamenco", "Flamenco", 1.200f, 9.000f, true, false, 0.000f, true, true, true, false));
    v.push_back(dance("freeflow", "Free Flow", 1.967f, 7.900f, true, false, 0.000f, true, true, true, false));
    v.push_back(dance("rapmonster", "Rap Monster", 1.467f, 23.133f, true, false, 0.000f, true, true, true, false));
    v.push_back(dance("tunaktunaktun", "Tunak Tunak Tun", 0.000f, 6.333f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("midnightsun", "Midnight Sun", 0.467f, 12.700f, true, false, 0.000f, true, true, true, false));
    v.push_back(dance("getoutofyourmind", "Get Out of Your Mind", 0.467f, 8.367f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("groovejam", "Groove Jam", 0.000f, 9.333f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("swipeit", "Swipe It", 0.000f, 3.467f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("breakdown", "Breakdown", 0.000f, 7.267f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("getfunky", "Get Funky", 0.000f, 8.600f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("laidbackshuffle", "Laid Back Shuffle", 0.000f, 8.000f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("dancemonkey", "Dance Monkey", 0.000f, 9.767f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("iliketomoveit", "I Like To Move It", 0.000f, 7.333f, true, true, 0.972f, true, false, true, false));
    v.push_back(dance("youreawinner", "You're a Winner", 0.767f, 3.200f, true, false, 0.000f, true, true, true, false));
    v.push_back(dance("snoopswalk", "Snoop's Walk", 0.667f, 10.433f, true, true, 0.217f, true, true, true, false));
    v.push_back(dance("nevergonna", "Never Gonna", 1.600f, 8.400f, true, false, 0.000f, true, false, true, false));
    {
        EmoteDef e = dance("byebyebye", "Bye Bye Bye", 0.700f, 11.100f, true, false, 0.000f, true, true, true, false);
        e.party = false;
        e.group.push_back({"byebyebye", 1.200f, -0.800f, 0.0f, 0.000f, {}, {}, {}});
        e.group.push_back({"byebyebye", -1.200f, -0.800f, 0.0f, 0.000f, {}, {}, {}});
        e.group.push_back({"byebyebye", 2.400f, -1.600f, 0.0f, 0.000f, {}, {}, {}});
        e.group.push_back({"byebyebye", -2.400f, -1.600f, 0.0f, 0.000f, {}, {}, {}});
        v.push_back(std::move(e));
    }
    v.push_back(dance("pointandstrut", "Point and Strut", 0.467f, 7.367f, true, false, 0.000f, true, true, true, false));
    v.push_back(dance("nosweat", "No Sweat", 0.000f, 1.600f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("lunarparty", "Lunar Party", 0.000f, 7.633f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("distractiondance", "Distraction Dance", 0.000f, 5.500f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("marshwalk", "Marsh Walk", 0.000f, 10.100f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("discosurfcurse", "Disco (Surf Curse)", 0.400f, 11.067f, true, false, 0.000f, true, true, true, false));
    v.push_back(dance("firework", "Firework", 1.000f, 7.733f, true, false, 0.000f, true, true, true, false));
    v.push_back(dance("lildiplodoculus", "Lil' Diplodoculus", 0.500f, 7.733f, true, true, 1.000f, true, false, true, false));
    v.push_back(dance("socialclimber", "Social Climber", 0.633f, 7.400f, true, false, 0.000f, true, true, true, false));
    v.push_back(dance("moongazer", "Moongazer", 0.767f, 11.733f, true, false, 0.000f, true, true, true, false));
    v.push_back(dance("squashstretch", "Squash & Stretch", 0.933f, 13.333f, true, false, 0.000f, true, true, true, false));
    v.push_back(dance("hoopmaster", "Hoop Master", 0.000f, 10.233f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("sadtrombone", "Sad Trombone", 6.767f, 6.767f, false, false, 0.000f, true, true, false, false));
    v.push_back(dance("breakneck", "Breakneck", 0.000f, 8.267f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("stride", "Stride", 0.000f, 16.633f, true, true, 0.859f, true, false, true, false));
    v.push_back(dance("springy", "Springy", 0.000f, 11.967f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("beatzbunny", "BeatzBunny", 0.433f, 11.300f, true, false, 0.000f, true, true, true, false));
    v.push_back(dance("flashbackbreakdown", "Flashback Breakdown", 0.000f, 15.100f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("hipsdontlie", "Hips Don't Lie", 0.533f, 19.200f, true, false, 0.000f, true, true, true, false));
    v.push_back(dance("hotlinebling", "Hotline Bling", 0.500f, 14.200f, true, false, 0.000f, true, true, true, false));
    v.push_back(dance("skastraterrestrial", "Ska-stra-terrestrial", 0.000f, 10.067f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("tacotime", "Taco Time", 0.000f, 6.233f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("stuck", "Stuck", 0.000f, 11.467f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("tvoff", "TV Off", 0.733f, 9.533f, true, true, 1.000f, true, true, true, false));
    v.push_back(dance("skibidi", "Skibidi", 0.967f, 3.667f, true, true, 1.137f, true, true, true, false));
    v.push_back(dance("iamevilhomer", "I Am Evil Homer", 0.533f, 7.133f, true, true, 0.374f, true, true, true, false));
    v.push_back(dance("popularvibe", "Popular Vibe", 0.000f, 4.867f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("crashsvictory", "Crash's Victory", 7.500f, 7.500f, false, false, 0.000f, true, true, false, false));
    v.push_back(dance("thequickstyle", "The Quick Style", 0.000f, 9.167f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("jellyfishjam", "Jellyfish Jam", 0.967f, 7.667f, true, false, 0.000f, true, true, true, false));
    v.push_back(dance("laughofpower", "Laugh of Power", 0.767f, 2.900f, true, false, 0.000f, true, true, true, false));
    v.push_back(dance("nitrofueled", "Nitro Fueled", 4.833f, 8.967f, true, true, 1.884f, true, true, true, false));
    v.push_back(dance("interstellarbass", "Interstellar Bass", 0.000f, 7.467f, true, true, 1.130f, true, false, true, false));
    v.push_back(dance("walkinpretty", "Walkin' Pretty", 0.000f, 5.333f, true, true, 0.573f, true, false, true, false));
    v.push_back(dance("jumparound", "Jump Around", 0.000f, 8.967f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("everybodylovesme", "Everybody Loves Me", 0.000f, 5.667f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("rollervibes", "Roller Vibes", 0.000f, 8.667f, true, true, 2.019f, true, false, true, false));
    v.push_back(dance("freemix", "Freemix", 0.000f, 7.933f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("cheerup", "Cheer Up", 0.000f, 12.667f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("slick", "Slick", 0.000f, 14.167f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("itsgotime", "It's Go Time!", 0.000f, 6.167f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("smoothmoves", "Smooth Moves", 0.000f, 9.600f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("livinglarge", "Living Large", 0.000f, 4.133f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("trueheart", "True Heart", 0.000f, 7.667f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("discofever", "Disco Fever", 0.200f, 8.767f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("squatkick", "Squat Kick", 3.000f, 8.667f, true, false, 0.000f, true, true, true, false));
    v.push_back(dance("therobot", "The Robot", 0.000f, 9.867f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("bestmates", "Best Mates", 0.000f, 0.533f, true, true, 2.000f, true, false, true, false));
    v.push_back(dance("theworm", "The Worm", 2.233f, 0.567f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("phoneitin", "Phone It In", 0.000f, 7.400f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("vibin", "Vibin'", 0.000f, 12.000f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("frightfunk", "Fright Funk", 0.500f, 7.467f, true, false, 0.000f, true, false, true, false));
    v.push_back(dance("boogiebomb", "Boogie Bomb", 0.000f, 7.400f, true, true, 1.000f, true, false, true, false));
    return v;
}

} // namespace vi_cat
