#include <algorithm>
#include <windows.h>
#include "../sdk-input/src/game/teleport_write.h"
#include "../cheat-source/src/emote_pack.h"
#include "../cheat-source/src/last_cheats.h"
#include <filesystem>
#include <fstream>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <string>
#include <limits>
#include <set>
#include <source_location>
static std::vector<victory_menu_item> rows;
static std::set<std::string> binding_ids;
static const int* settings_page=nullptr;
static victory_menu_api menu{};
static victory_game_api game{};
static victory_wanted_status wanted{};
static victory_wanted_mode mode=VICTORY_WANTED_HIDE_IDENTITY;
static std::string message;
static victory_menu_tone tone;
static victory_game_result wantedResult=VICTORY_GAME_OK;
static uint32_t catalogType = 42;
static const char* catalogName="Shotgun";
static uint32_t hour=23, minute=45;
static victory_vec3 position{1,2,3};
static void require(bool ok,const std::source_location at=std::source_location::current()){
    if(!ok){std::fprintf(stderr,"menu check failed at line %u\n",at.line());std::exit(1);}
}
static auto& find(const char* label){
    for(auto& r:rows)if(!std::strcmp(r.label,label))return r;
    std::exit(2);
}
static void activate(const char* label){auto& r=find(label); r.on_activate(r.user);}
// The emote wheel's files: nothing is downloaded without a second press, and the wheel switches itself on only once
// the player is in the world.
static void check_emote_files(const victory_mod_descriptor& trainer,victory_mod_frame& frame){
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr,path,MAX_PATH);
    const auto stub=LoadLibraryW((std::filesystem::path(path).parent_path()/L"stub"/L"PlayerVitals.dll").c_str());
    require(stub!=nullptr);
    const auto number=[&](const char* name)->int&{return *reinterpret_cast<int*>(GetProcAddress(stub,name));};
    int &status=number("stub_status"),&world=number("stub_world"),&on=number("stub_on");
    int &starts=number("stub_starts"),&cancels=number("stub_cancels"),&submits=number("stub_submits");
    auto& done=*reinterpret_cast<uint64_t*>(GetProcAddress(stub,"stub_done"));
    static std::string bar,notice;
    static uint64_t part;
    menu.set_progress=[](const char* text,uint64_t now,uint64_t){bar=text ? text : "";part=now;};
    menu.notify=[](victory_menu_tone,const char* text){notice=text;};
    const auto press=[]{activate("Dans çarkı");};
    const auto next=[&]{trainer.on_frame(&frame);};
    const auto shown=[&]{char value[64]{};auto& r=find("Dans çarkı");r.value(r.user,value,sizeof(value));return std::string(value);};
    next();
    require(bar.empty() && shown()=="Kapalı");
    press();
    require(!starts && message=="Dans dosyaları yok: GitHub'dan 600 MB inecek. Onaylamak için 6 saniye içinde tekrar bas" && notice==message);
    Sleep(6100); // too late: it asks again
    press(); require(!starts);
    press(); require(starts==1 && !submits);
    done=150ull<<20; next();
    require(bar=="Dans dosyaları iniyor" && part==done && shown()=="25%");
    status=emote_pack::Reconnecting; next();
    require(bar=="Dans dosyaları: bağlantı bekleniyor" && shown()=="Bekliyor");
    press(); require(!cancels);
    press(); require(cancels==1);
    status=emote_pack::Stopped; next();
    require(bar.empty() && shown()=="Kapalı" && notice.starts_with("İndirme durdu"));
    press(); require(starts==1 && message.starts_with("Dans dosyalarının kalan 450 MB'ı inecek"));
    press(); require(starts==2);
    status=emote_pack::Checking; next(); require(bar=="Dans dosyaları denetleniyor");
    status=emote_pack::Unpacking; next(); require(bar=="Dans dosyaları açılıyor");
    number("stub_missing")=0; status=emote_pack::Finished; next();
    require(bar.empty() && notice=="Dans dosyaları kuruldu" && tone==VICTORY_MENU_GOOD);
    for(int i=0;i<5;++i) next();
    require(!submits); // still loading
    world=1; next(); next();
    require(submits==1);
    on=1; press(); require(submits==2 && starts==2); // switching it off asks nothing
    on=0; press(); require(submits==3 && starts==2); // the files are here
    number("stub_missing")=1; status=emote_pack::Idle; done=0;
    press(); press(); status=emote_pack::NoSpace; next();
    require(tone==VICTORY_MENU_BAD && notice=="Dans dosyaları için diskte 1,2 GB boş yer gerekiyor");
    for(int i=0;i<5;++i) next();
    require(submits==3 && bar.empty());
    done=600ull<<20; press(); require(starts==4); // downloaded, the game was closed before it was unpacked
    status=emote_pack::Finished; next(); require(submits==4);
}
static void check_teleport_writes() {
    static std::array<int,3> positions{};
    static int fail_write, unreadable;
    static bool fail_restore, copy_before_failure;
    const auto read=[](uintptr_t i,void* dst,size_t size) {
        if (int(i)==unreadable) return false;
        std::memcpy(dst,&positions[i],size);
        return true;
    };
    const auto write=[](uintptr_t i,const void* src,size_t size) {
        const auto value=*static_cast<const int*>(src);
        if (int(i)==fail_write && value==40) {
            if (copy_before_failure) positions[i]=value;
            return false;
        }
        if (int(i)==fail_write && fail_restore) return false;
        std::memcpy(&positions[i],src,size);
        return true;
    };
    const int target=40;
    const std::array<teleport::teleport_write,3> steps={{{0,&target,sizeof(target)},
        {1,&target,sizeof(target)}, {2,&target,sizeof(target)}}};
    const std::array initial{1,2,3};
    positions=initial;
    fail_write=1;
    unreadable=-1;
    copy_before_failure=true;
    require(teleport::write_teleport_positions(steps,read,write)==VICTORY_GAME_FAILED && positions==initial);
    fail_restore=true;
    require(teleport::write_teleport_positions(steps,read,write)==VICTORY_GAME_PARTIAL &&
        positions==std::array{1,40,3});
    positions=initial;
    copy_before_failure=false;
    require(teleport::write_teleport_positions(steps,read,write)==VICTORY_GAME_FAILED && positions==initial);
    fail_write=-1;
    unreadable=2;
    require(teleport::write_teleport_positions(steps,read,write)==VICTORY_GAME_FAILED && positions==initial);
    unreadable=-1;
    require(teleport::write_teleport_positions(steps,read,write)==VICTORY_GAME_OK &&
        positions==std::array{40,40,40});
}
struct FakeGame final : last_cheats::Port {
    last_cheats::State on{}, file{};
    bool world=false, car=false, police=false, broken=false;
    int applied=0, saves=0, reported=-1;
    last_cheats::State current() override { return on; }
    bool in_world() override { return world; }
    bool seated() override { return car; }
    bool blocked(int slot) override { return police && slot==last_cheats::Wanted; }
    void apply(int slot,int value) override { ++applied; if(!(broken && slot==last_cheats::Jam)) on[slot]=value; }
    bool save(const last_cheats::State& state) override { ++saves; file=state; return true; }
    void finished(int count,int) override { reported=count; }
};
static void check_last_cheats() {
    using namespace last_cheats;
    State last{};
    last[God]=1; last[Run]=2; last[Weather]=11;
    require(read(write(last))==last && active(last)==3);
    require(read("version=1\r\ngod=1\r\nrun=9\nnoclip=1\nweather=x\nammo=-1\nwanted=2")==[]{State s{};s[God]=1;s[Wanted]=2;return s;}());
    require(active(read(""))==0);
    const auto run=[](Session& s,FakeGame& g,float seconds){for(float t=0;t<seconds;t+=.1f)s.tick(.1f,g);};
    { // Yes on the title screen: nothing until the player is in the world, then everything, once.
        Session s; FakeGame g; s.start(last,g.on);
        require(s.phase()==Session::Ask);
        run(s,g,5); require(!g.applied && !g.saves);
        s.answer(true,g.on);
        run(s,g,60); require(!g.applied && !g.saves);
        g.world=true; run(s,g,3);
        require(g.on==last && g.applied==3 && g.reported==3 && s.phase()==Session::Track && !g.saves);
        g.on[God]=0; run(s,g,.5f); require(!g.saves);
        run(s,g,2); require(g.saves==1 && g.file==g.on);
        g.world=false; g.on={}; run(s,g,5); require(g.saves==1); // a loading screen is not the player's choice
    }
    { // No: nothing comes on, and the list stays until something changes.
        Session s; FakeGame g; g.world=true; s.start(last,g.on);
        s.answer(false,g.on); run(s,g,5);
        require(!g.applied && !g.saves);
        g.on[Ammo]=1; run(s,g,2); require(g.saves==1 && g.file==g.on);
    }
    { // Nitro waits for a car, one that never works is given up, the wanted mode waits for the police.
        Session s; FakeGame g; g.world=g.police=g.broken=true;
        State all{}; all[Nitro]=1; all[Jam]=1; all[Wanted]=1; all[God]=1;
        s.start(all,g.on); s.answer(true,g.on);
        run(s,g,12); require(g.reported==-1 && g.on[God] && !g.on[Wanted] && !g.on[Jam]);
        g.police=false; run(s,g,4);
        require(g.on[Wanted]==1 && g.reported==3 && !g.on[Nitro]);
        g.on[Ammo]=1; run(s,g,2); require(g.saves==1 && g.file[Nitro]==1); // still owed
        g.car=true; run(s,g,1); require(g.on[Nitro]==1);
    }
    { // Nothing to offer: no file, or all of it already on.
        Session s; FakeGame g; s.start({},g.on); require(s.phase()==Session::Track);
        s.start(last,last); require(s.phase()==Session::Track);
    }
}
int wmain(int argc,wchar_t** argv){
    check_teleport_writes();
    check_last_cheats();
    // The trainer's files go to a folder of this test's own, never the user's.
    const auto folder=std::filesystem::temp_directory_path()/(L"vice-menu-test-"+std::to_wstring(GetCurrentProcessId()));
    std::filesystem::create_directories(folder/L"GTA6ViceTrainer");
    SetEnvironmentVariableW(L"LOCALAPPDATA",folder.c_str());
    require(argc==2);
    auto dll=LoadLibraryW(argv[1]);require(dll!=nullptr);
    auto query=reinterpret_cast<victory_mod_query_fn>(GetProcAddress(dll,"victory_mod_query"));require(query!=nullptr);
    require(std::strcmp(query()->name,"GTA 6 Vice Trainer")==0);
    victory_mod_host_api host{};host.struct_size=sizeof(host);
    host.game=[]()->const victory_game_api*{return &game;};
    host.menu=[]()->const victory_menu_api*{return &menu;};
    host.log=[](victory_mod_log_level,const char*){};
    static void (*walletLine)(void*,char*,size_t)=nullptr;
    menu.add_info=[](void(*line)(void*,char*,size_t),void*){
        if (!walletLine) walletLine=line;
        return 1;
    };
    menu.add_item=[](const victory_menu_item* r){
        rows.push_back(*r);
        if(r->binding_id) require(binding_ids.insert(r->binding_id).second);
        return 1;
    };
    menu.set_status=[](victory_menu_tone status,const char* msg){tone=status;message=msg;};
    menu.is_open=[](){return 0;};
    game.player_position=[](victory_vec3* v){*v=position;return VICTORY_GAME_OK;};
    game.teleport_player=[](const victory_vec3* v){position=*v;return VICTORY_GAME_OK;};
    game.world_time=[](uint32_t* h,uint32_t* m){*h=hour;if(m)*m=minute;return VICTORY_GAME_OK;};
    game.set_world_time=[](uint32_t h,uint32_t m){hour=h;minute=m;return VICTORY_GAME_OK;};
    game.wanted_mode=[](){return mode;};
    game.set_wanted_mode=[](victory_wanted_mode next){if(wantedResult==VICTORY_GAME_OK)mode=next;return wantedResult;};
    game.wanted_status=[](victory_wanted_status* out){*out=wanted;return VICTORY_GAME_OK;};
    game.available=[](victory_game_feature){return 1;};
    game.weapon_count=[](){return uint32_t{1};};
    game.weapon_info=[](uint32_t,victory_weapon_info* out){
        out->type=catalogType;strcpy_s(out->name,catalogName);return VICTORY_GAME_OK;
    };
    query()->on_load(&host);
    wantedResult=VICTORY_GAME_NOT_READY;
    activate("Aranma modu");
    require(mode==VICTORY_WANTED_HIDE_IDENTITY && tone==VICTORY_MENU_BAD);
    wantedResult=VICTORY_GAME_OK;
    auto& weapon=find("Silah ver");
    char value[128]{};
    for(auto pair: {std::pair{"Shotgun","Av tüfeği"}, {"Deever Tech DSG","Deever Tech DSG"},
                    {"Pipe","Boru"}, {"Model X (Pistol)","Model X (Tabanca)"}}){
        catalogName=pair.first;weapon.value(weapon.user,value,sizeof(value));
        require(std::string(value)=="<  "+std::string(pair.second)+"  (1/1)  >");
    }
    for (auto entry : {std::pair{0xDC972F17u,"Boru anahtarı (A)"},
                       {0x2ADA4BA0u,"Boru anahtarı (B)"}, {0x5DDF8E20u,"Güdümlü roketatar"}}) {
        catalogType = entry.first;
        catalogName = catalogType == 0x5DDF8E20u ? "Silah 5DDF8E20" : "Pipe Wrench";
        weapon.value(weapon.user,value,sizeof(value));
        require(std::string(value) == "<  "+std::string(entry.second)+"  (1/1)  >");
    }
    catalogType=0x63701876u;
    for (const char* placeholder : {"Silah 63701876","Unknown weapon",""}) {
        catalogName=placeholder;
        weapon.value(weapon.user,value,sizeof(value));
        require(std::string(value)=="<  Duke 1922  (1/1)  >");
    }
    for (auto [type,label] : {std::pair{0x3BB4EDF6u,"Çekiç (Hammer Lady)"},
        {0x57DF654Fu,"Kürek (Shovel 02A)"}, {0xCD41EFD4u,"Bel küreği (Spade 02A)"},
        {0x7834603Fu,"Fırlatılabilir eşya (varsayılan)"}, {0xA120AF7Bu,"Gelişmiş dürbün"}}) {
        catalogType=type;
        catalogName="Unknown weapon";
        weapon.value(weapon.user,value,sizeof(value));
        require(std::string(value)=="<  "+std::string(label)+"  (1/1)  >");
    }
    catalogType=0x12345678u;
    catalogName="Silah 12345678";
    weapon.value(weapon.user,value,sizeof(value));
    require(std::string(value)=="<  Adı bilinmeyen silah (12345678)  (1/1)  >");
    catalogName="Shotgun";
    auto& cat=find("Kategori");
    // Movement, Vehicle, Player and World also list their home rows; Player adds the weapon class rows
    // (the model rows need PlayerVitals, which this test has not loaded). The category strip is one of them.
    for(int count:{23,26,40,21}){
        cat.on_activate(cat.user);
        int shown=0;for(const auto& r:rows)if(r.visible && r.visible(r.user))++shown;
        require(shown==count);
    }
    cat.on_activate(cat.user);
    activate("Konumu kaydet");
    position={4,5,6};
    auto& save=find("Konumu kaydet");save.on_adjust(save.user,1,0,0);activate("Konumu kaydet");
    save.on_adjust(save.user,-1,0,0);activate("Kayıtlı konuma git");require(position.z==3);
    activate("Işınlanmayı geri al");require(position.z==6);
    activate("Skyfall");require(position.z==106);
    activate("Işınlanmayı geri al");require(position.z==6);
    activate("Yukarı ışınlan");require(position.z==31);
    position.x=std::numeric_limits<float>::quiet_NaN();
    activate("Konumu kaydet");
    position={4,5,6};
    activate("Kayıtlı konuma git");
    require(position.x==1 && position.z==3);
    activate("Saati ileri veya geri al");require(hour==0 && minute==45);
    activate("Günün vakti");require(hour==6 && minute==0);
    wanted.level=4;wanted.police_engaged=1;activate("Aranma seviyesini ayarla");require(mode==VICTORY_WANTED_NEVER);
    victory_mod_frame frame{};
    query()->on_frame(&frame);require(mode==VICTORY_WANTED_NEVER);
    wanted={};
    query()->on_frame(&frame);require(mode==VICTORY_WANTED_HIDE_IDENTITY && message=="Kovalamaca bitti: 0 yıldız");
    auto& stars=find("Aranma seviyesini ayarla");stars.on_adjust(stars.user,1,0,0);wanted.level=4;
    activate("Aranma seviyesini ayarla");require(mode==VICTORY_WANTED_NEVER);
    wanted={};query()->on_frame(&frame);
    require(mode==VICTORY_WANTED_HIDE_IDENTITY && message.find("1 yıldız istenemedi")!=std::string::npos);
    catalogType = 0x25EAE03C;
    catalogName = "Sticky Bomb";
    weapon.value(weapon.user, value, sizeof(value));
    require(std::string(value) == "<  Yapışkan bomba  (1/1)  >");
    game.give_weapon = [](uint32_t type, uint32_t rounds) {
        require(type == 0x25EAE03C && rounds == 500);
        return VICTORY_GAME_PENDING;
    };
    activate("Silah ver");
    require(message == "Yapışkan bomba veriliyor...");
    game.give_weapon_result=[](uint32_t*) { return VICTORY_GAME_OK; };
    game.weapon_equipped=[](uint32_t type) { require(type==0x25EAE03C); return 0; };
    query()->on_frame(&frame);
    frame.delta_seconds=2.6f;
    query()->on_frame(&frame);
    require(message=="Yapışkan bomba: verme isteği işlendi, kuşanma doğrulanamadı");
    activate("Silah ver");
    require(message=="Yapışkan bomba veriliyor...");
    game.struct_size=sizeof(game);
    static victory_wallet balances{19975,19800,31669};
    game.wallet=[](victory_wallet* out){*out=balances;return VICTORY_GAME_OK;};
    game.add_bank=[](int64_t amount,int64_t* before,int64_t* after){
        *before=balances.accounts;
        *after=balances.accounts+=amount;
        return VICTORY_GAME_OK;
    };
    game.add_cash=[](int64_t amount,int64_t* before,int64_t* after){
        require(amount==25);
        *before=balances.cash;
        *after=balances.cash+=amount;
        return VICTORY_GAME_OK;
    };
    game.add_stash=[](int64_t amount,int64_t* before,int64_t* after){
        require(amount==200);
        *before=balances.bank;
        *after=balances.bank+=amount;
        return VICTORY_GAME_OK;
    };
    // The bank deposit goes through PlayerVitals, which is not loaded here: nothing may change without it.
    activate("Bankaya para ekle");
    require(walletLine && balances.accounts==31669 && tone==VICTORY_MENU_BAD &&
        message=="Bankaya para eklemek için PlayerVitals.dll dosyasını güncelle");
    activate("Para ekle");
    activate("Depoya para ekle");
    require(balances.cash==20000 && balances.bank==20000 && balances.accounts==31669);
    activate("Para ekle");
    require(tone==VICTORY_MENU_INFO);
    walletLine(nullptr,value,sizeof(value));
    require(std::string(value)=="Nakit $20,000     Banka $31,669     Depo $20,000");
    activate("Depoya para ekle");
    require(tone==VICTORY_MENU_INFO);
    const auto readBalances=game.wallet;
    game.wallet=[](victory_wallet*){return VICTORY_GAME_NOT_READY;};
    activate("Para ekle");
    require(tone==VICTORY_MENU_BAD && message=="Bakiye okunamadı. Para eklenmedi.");
    game.wallet=readBalances;
    static std::vector<std::string> item_queries;
    game.find_item=[](const char* name,uint32_t*) {
        item_queries.emplace_back(name);
        return VICTORY_GAME_INVALID_ARGUMENT;
    };
    game.item_count=[]() -> uint32_t { return 2947; };
    game.item_info=[](uint32_t index,victory_weapon_info* out) {
        out->type=index+1;
        strcpy_s(out->name,"Internal catalog entry");
        return VICTORY_GAME_OK;
    };
    auto& supply=find("Eşya ver");
    const auto expect_supply=[&](const char* expected) {
        supply.value(supply.user,value,sizeof(value));
        require(std::string(value)==expected);
    };
    expect_supply("< Sigara >");
    game.give_weapon_result=[](uint32_t*) { return VICTORY_GAME_PENDING; };
    const auto expect_lookup=[&](const char* row, const char* internal, const char* label) {
        item_queries.clear();
        activate(row);
        for (int i=0; i<5; ++i) query()->on_frame(&frame);
        require(!item_queries.empty() && item_queries.front()==internal);
        require(message==std::string(label)+" bu adla katalogda bulunamadı");
    };
    for (auto [label, internal] : {
        std::pair{"Adrenalin","consumable_pocket_bullshark_001"},
        std::pair{"Zombix","consumable_pocket_pills_001"},
        std::pair{"Bandaj","Bandage"},
        std::pair{"Macizo puro","consumable_pocket_cigars_001"},
        std::pair{"Driip vape","consumable_pocket_vape_001"},
        std::pair{"Pure Manifestick","consumable_pocket_manifestick_002"},
        std::pair{"Vitality Manifestick","consumable_pocket_manifestick_001"}
    }) {
        supply.on_adjust(supply.user,1,0,0);
        expect_supply((std::string("< ")+label+" >").c_str());
        expect_lookup("Eşya ver",internal,label);
    }
    supply.on_adjust(supply.user,1,0,0);
    expect_supply("< Sigara >");
    auto& equipment=find("Ekipman ver");
    for (auto [label, internal] : {
        std::pair{"Paraşüt","tool_parachute_backpack"},
        std::pair{"Polis tarayıcı","tool_police_scanner"},
        std::pair{"Key Cloner","tool_key_cloner"}
    }) {
        equipment.value(equipment.user,value,sizeof(value));
        require(std::string(value)==std::string("< ")+label+" >");
        expect_lookup("Ekipman ver",internal,label);
        equipment.on_adjust(equipment.user,1,0,0);
    }
    static int teleports=0;
    game.waypoint=[](victory_vec3* out){*out={100,200,10};return VICTORY_GAME_OK;};
    game.teleport_player=[](const victory_vec3*){++teleports;return VICTORY_GAME_OK;};
    activate("İşaretli noktaya ışınlan");
    require(teleports==1 && message=="Işınlanma gönderildi. Varış kontrol ediliyor");
    activate("İşaretli noktaya ışınlan");
    require(teleports==1);
    position={100,200,10};
    frame.delta_seconds=0.2f;
    query()->on_frame(&frame);
    require(message.find("İşaretli noktaya ulaştın")!=std::string::npos);
    frame.delta_seconds=5.f;
    query()->on_frame(&frame);
    activate("İşaretli noktaya ışınlan");
    require(teleports==1 && message=="Zaten harita işaretinin yakınındasın");
    static victory_game_result teleportResult=VICTORY_GAME_PARTIAL;
    game.teleport_player=[](const victory_vec3* v){position=*v;return teleportResult;};
    activate("Skyfall");
    require(position.z==110 && tone==VICTORY_MENU_BAD &&
        message=="Işınlanma yarıda kaldı. Geri dönüş konumu kaydedildi");
    teleportResult=VICTORY_GAME_OK;
    activate("Işınlanmayı geri al");
    require(position.x==100 && position.y==200 && position.z==10 && tone==VICTORY_MENU_GOOD);

    static int spawnCalls=0;
    static uint32_t requestedModel=0;
    static uint32_t finishedModel=0;
    game.vehicle_model_count=[](){return 2u;};
    game.vehicle_model_info=[](uint32_t i,victory_vehicle_model* out){
        out->model_id=i+101;
        return VICTORY_GAME_OK;
    };
    game.spawn_vehicle=[](uint32_t id){++spawnCalls;requestedModel=id;return VICTORY_GAME_PENDING;};
    game.spawn_vehicle_result=[](uint32_t* id){
        if (!finishedModel) return VICTORY_GAME_PENDING;
        *id=finishedModel;
        return VICTORY_GAME_OK;
    };
    activate("Araç çağır");
    auto& spawn=find("Araç çağır");
    spawn.on_adjust(spawn.user,1,0,0);
    activate("Araç çağır");
    require(spawnCalls==1 && requestedModel==101);
    finishedModel=102;
    query()->on_frame(&frame);
    require(tone==VICTORY_MENU_BAD && message=="Araç çağırma sonucu doğrulanamadı");
    activate("Araç çağır");
    require(spawnCalls==2 && requestedModel==102);
    query()->on_frame(&frame);
    require(tone==VICTORY_MENU_GOOD && message=="Araç önünde oluşturuldu");
    const auto idx_clear=[&](){ for(size_t i=0;i<rows.size();++i) if(std::string(rows[i].label)=="Araç hedefini bırak") return i; return size_t(9999); }();
    const auto idx_cat=[&](){ for(size_t i=0;i<rows.size();++i) if(std::string(rows[i].label)=="Araç sınıfı") return i; return size_t(9999); }();
    const auto idx_spawn=[&](){ for(size_t i=0;i<rows.size();++i) if(std::string(rows[i].label)=="Araç çağır") return i; return size_t(9999); }();
    const auto idx_enter=[&](){ for(size_t i=0;i<rows.size();++i) if(std::string(rows[i].label)=="Çağrılan araca bin") return i; return size_t(9999); }();
    const auto idx_repair=[&](){ for(size_t i=0;i<rows.size();++i) if(std::string(rows[i].label)=="Aracı onar") return i; return size_t(9999); }();
    require(idx_clear+1==idx_cat && idx_cat+1==idx_spawn && idx_spawn+1==idx_enter && idx_enter<idx_repair);

    static int focus=0;
    game.focus_lock_state=[](){return focus;};
    game.set_focus_lock=[](int enabled){focus=enabled;return 1;};
    auto& focus_row=find("Sınırsız odak");
    focus_row.value(focus_row.user,value,sizeof(value));
    require(std::string(value)=="KAPALI");
    activate("Sınırsız odak");
    focus_row.value(focus_row.user,value,sizeof(value));
    require(focus==1 && std::string(value)=="AÇIK");
    activate("Sınırsız odak");
    require(focus==0);
    activate("Odağı yenile");
    require(message=="Odak yenileme bu oturumda hazır değil");
    // Every row has a shortcut id except the category strip and the copies of home rows on their pages.
    const auto copies=std::count_if(rows.begin(),rows.end(),[](const victory_menu_item& r){return !r.binding_id;});
    require(copies==1+3+27); // the strip, the question with its two answers, the copies
    const auto row_count=rows.size();
    const auto shortcut_count=binding_ids.size();
    require(shortcut_count==row_count-copies);
    rows.clear();
    binding_ids.clear();
    menu.struct_size=sizeof(menu);
    menu.add_settings=[](const int* page,int settings){
        require(settings==5);
        settings_page=page;
    };
    menu.translate=[](const char* text)->const char*{
        if(!std::strcmp(text,"Odak yenileme bu oturumda hazır değil")) return "Focus restoration is unavailable in this session.";
        return text;
    };
    query()->on_load(&host);
    require(settings_page && *settings_page==0);
    require(find("Kategori").tab_count==6 && binding_ids.size()==shortcut_count);
    find("Kategori").on_adjust(nullptr,-1,0,0);
    require(*settings_page==5);
    activate("Odağı yenile");
    require(message=="Focus restoration is unavailable in this session.");
    // The last session's cheats: the menu shows only the question until it is answered.
    std::ofstream(folder/L"GTA6ViceTrainer"/L"last_cheats.ini") << "version=1\ngod=1\nrun=2\n";
    static int godCalls=0;
    game.god_mode=[](){return 0;};
    game.set_god_mode=[](int){++godCalls;return VICTORY_GAME_OK;};
    const auto shown=[&]{int n=0;for(const auto& r:rows)n+=!r.visible || r.visible(r.user);return n;};
    for (const char* answer : {"Hayır, hileler kapalı başla","Evet, son hilelerle devam et"}) {
        rows.clear(); binding_ids.clear();
        query()->on_load(&host);
        const int all=shown();
        query()->on_frame(&frame);
        require(shown()==3);
        auto& yes=find("Evet, son hilelerle devam et");
        yes.value(yes.user,value,sizeof(value));
        require(std::string(value)=="2 hile" && std::string(yes.describe(yes.user))=="Ölümsüzlük, Hızlı koşu 2x");
        activate(answer);
        require(shown()==all && *settings_page==0);
        for(int i=0;i<20;++i) query()->on_frame(&frame);
        require(godCalls==0); // not in the world: PlayerVitals is not loaded here
    }
    require(message=="Oyuna girince son hileler kendiliğinden açılacak");
    check_emote_files(*query(),frame);
    query()->on_unload();
    std::error_code cleanup;
    std::filesystem::remove_all(folder,cleanup);
    std::printf("Menu tests passed (%zu action shortcut IDs and six categories)\n",binding_ids.size());
}
