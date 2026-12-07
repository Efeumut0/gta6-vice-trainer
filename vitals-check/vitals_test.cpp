#include <stdexcept>
#include <initializer_list>
#include <cstdio>
#include <cstdlib>
#define CHECK(x) do {if(!(x)){std::printf("Failed on line %d\n",__LINE__);std::exit(2);}}while(0)
#define FALSE 0
struct Entity { int id{}; bool valid()const{return id!=0;} };
using Ped=Entity;
static int health=30,maxHealth=120,stamina=6,player=1, writes=0;
namespace PLAYER {Entity PLAYER_PED_ID(){return {player};}}
namespace ENTITY {int GET_ENTITY_MAX_HEALTH(Entity,int){return maxHealth;} int GET_ENTITY_HEALTH(Entity){return health;} void SET_ENTITY_HEALTH(Entity,int h,Entity,int,int){health=h;}}
namespace PED {void _RESTORE_PED_STAMINA(Entity,float s){stamina=int(s);++writes;}}
static bool nativeExists(unsigned long long){return true;} static int nativeLastFault(){return 0;} static void logLine(const char*){}
struct EndTick{};
#define WAIT(x) throw EndTick{}
#define VICEHOOK_BUILDING
#include <atomic>

// Only the script fiber touches player state. The menu thread queues a single action.
namespace {
std::atomic<int> request{0}, result{0};
std::atomic<bool> ready{false}, endless{false};
}
extern "C" __declspec(dllexport) int vitalsControl(int action) {
    if (action == 0) return ready.load();
    if (action == 4) return endless.load();
    if (action == 5) return result.exchange(0);
    if (action == 6) { endless = false; request = 0; result = 0; return 1; }
    if (action == 3 && endless.load()) { endless = false; return 1; }
    if (!ready.load()) return 0;
    if (action == 3) { endless = true; return 1; }
    int idle = 0;
    return (action == 1 || action == 2) && request.compare_exchange_strong(idle, action);
}
void runVitals() {
    for (auto id : {0x6471F11FF69D8A77ull, 0x92E8F3C3EA28A89Full, 0x742054EA53D89812ull,
                    0x158C3F087DC97878ull, 0x76405DE098A97F2Full}) {
        if (!nativeExists(id)) { logLine("Vitals unavailable: missing game function"); return; }
    }
    bool announced = false;
    for (;;) {
        const Ped ped = PLAYER::PLAYER_PED_ID();
        ready = ped.valid();
        if (ready && !announced) { logLine("Vitals active: local player available"); announced = true; }
        const int action = request.exchange(0);
        if (!ped.valid()) {
            if (action) result = -1;
        } else {
            if (action == 1) {
                const int max = ENTITY::GET_ENTITY_MAX_HEALTH(ped, FALSE);
                if (max > 0 && ENTITY::GET_ENTITY_HEALTH(ped) > 0) {
                    ENTITY::SET_ENTITY_HEALTH(ped, max, Entity{}, FALSE, FALSE);
                    result = ENTITY::GET_ENTITY_HEALTH(ped) >= max ? 1 : -1;
                } else result = -1;
            }
            if (action == 2 || endless.load()) {
                PED::_RESTORE_PED_STAMINA(ped, 100.f);
                if (nativeLastFault()) { endless = false; result = -1; }
                else if (action == 2) result = 2;
            }
        }
        WAIT(0);
    }
}
void tick(){try{runVitals();}catch(EndTick&){}}
int main(){CHECK(!vitalsControl(1));tick();CHECK(vitalsControl(1));tick();CHECK(health==120 && stamina==6 && vitalsControl(5)==1);
health=50;CHECK(vitalsControl(2));tick();CHECK(stamina==100 && health==50 && vitalsControl(5)==2);
CHECK(vitalsControl(3));stamina=20;tick();CHECK(stamina==100 && vitalsControl(4));CHECK(vitalsControl(3));stamina=20;tick();CHECK(stamina==20);
CHECK(vitalsControl(2));player=0;tick();CHECK(vitalsControl(5)==-1 && !vitalsControl(0));puts("Vitals action checks passed");}
