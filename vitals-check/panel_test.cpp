#include "menu.cpp"
#include "external_draw.h"
#include <array>
#include <cstdlib>
namespace host {
static std::vector<std::string> trace_lines;
void enter_mod(void*){} void leave_mod(){} void fault_mod(void*) noexcept {} void log(victory_mod_log_level,const char*){}
void trace(std::string_view line) {trace_lines.emplace_back(line);}
}
static float w,h;
static bool selectedVisible=false;
static bool capture=false;
static std::vector<std::string> update_text;
static bool capture_updates=false;
static std::string drawn; static float panelWidth,panelHeight,panelLeft,panelTop;
void bounds(float x,float y,float width,float height){if(x<0||y<0||x+width>w+0.01||y+height>h+0.01) std::exit(3);}
void rect(float x,float y,float width,float height,uint32_t color){if(color==menu::theme_color(0x101E2AFF)){panelWidth=width;panelHeight=height;panelLeft=x;panelTop=y;}bounds(x,y,width,height);}
void measure(float size,const char* s,float* width,float* height){if(width)*width=size*0.55f*strlen(s);if(height)*height=size;}
void text(float x,float y,float size,uint32_t color,const char* s){if(capture_updates)update_text.emplace_back(s);if(capture && color==menu::theme_color(0x78D5CCFF) && size!=15){if(!drawn.empty())drawn+=" ";drawn+=s;}float width;measure(size,s,&width,nullptr);bounds(x,y,width,size);if(s==menu::items[menu::selected].label)selectedVisible=true;}
static int activeTab=0, activations=0, change=0;
static int pressedKey=0, heldKey=0;
static bool revealed() {
    return std::ranges::any_of(host::trace_lines,[](const std::string& line){
        return line.find("event=search_pick")!=line.npos && line.find("found=1")!=line.npos;
    });
}
static void interactions() {
    menu::items.clear();
    menu::set_current(reinterpret_cast<void*>(1),"Menu");
    static const char* names[]={"Ana menü","Hareket","Araç","Oyuncu","Dünya"};
    victory_menu_item tabs{}; tabs.struct_size=sizeof(tabs); tabs.label="Kategori";
    tabs.tab_names=names; tabs.tab_count=5; tabs.active_tab=&activeTab;
    tabs.on_adjust=[](void*,int dir,int,int){activeTab=(activeTab+dir+5)%5;};
    menu::api()->add_item(&tabs);
    victory_menu_item item{}; item.struct_size=sizeof(item); item.label="Option";
    item.on_activate=[](void*){++activations;};
    item.on_adjust=[](void*,int dir,int,int){change+=dir;};
    item.value=[](void*,char* out,size_t size){std::snprintf(out,size,"Value %d",change);};
    for(int i=0;i<20;++i)menu::api()->add_item(&item);
    victory_mod_frame f{}; f.width=1280;f.height=720; w=1280;h=720;
    f.draw_rect=rect; f.draw_text=text; f.measure_text=measure; f.delta_seconds=.1f;
    f.key_pressed=[](uint32_t k){return int(k==pressedKey);};
    f.key_down=[](uint32_t k){return int(k==heldKey);};
    menu::open=true;menu::selected=0;capture=false;
    auto tick=[&]{menu::frame(&f);pressedKey=0;menu::pointer_input(-1,-1,false,0);};
    auto hit=[&](menu::Hit::Kind kind,int arg,int item, int wheel=0) {
        for(const auto& t:menu::targets)if(t.kind==kind && t.argument==arg && int(t.item)==item) {
            menu::pointer_input(t.x+2,t.y+2,true,wheel);return;
        }
        std::exit(9);
    };
    tick();hit(menu::Hit::Tab,4,0);tick();if(activeTab!=4)std::exit(10);
    pressedKey=VK_RIGHT;tick();if(activeTab!=0)std::exit(11);
    hit(menu::Hit::Activate,0,1,-1);tick();if(activations!=1 || menu::selected!=1)std::exit(12);
    hit(menu::Hit::Adjust,1,1);tick();if(change!=1 || activations!=1)std::exit(13);
    if (std::ranges::none_of(host::trace_lines,[](const auto& line){
        return line.find("event=adjust")!=line.npos && line.find("direction=right")!=line.npos &&
            line.find("input=mouse")!=line.npos && line.find("Option")!=line.npos;
    })) std::exit(49);
    if (host::trace_lines.back().find("event=selection")==std::string::npos ||
        host::trace_lines.back().find("value=Value 1")==std::string::npos) std::exit(50);
    hit(menu::Hit::Adjust,-1,1);tick();if(change!=0)std::exit(14);
    pressedKey=heldKey=VK_DOWN;for(int i=0;i<9;++i)tick();
    if(menu::selected<4)std::exit(15);
    size_t last=menu::selected;
    pressedKey=heldKey=VK_UP;for(int i=0;i<6;++i)tick();
    if(menu::selected>=last-1)std::exit(16);
    heldKey=0; tick();
    const size_t first_before=menu::list_first;
    float wheel_x=0, wheel_y=0;
    for(const auto& t:menu::targets)if(t.kind==menu::Hit::Activate){
        wheel_x=t.x+2; wheel_y=t.y+2;
        menu::pointer_input(wheel_x,wheel_y,false,-1);break;
    }
    tick();
    if(menu::list_first!=first_before+1)std::exit(17);
    menu::pointer_input(wheel_x,wheel_y,false,0);
    tick();
    if(menu::selected!=menu::list_first)std::exit(17);
    pressedKey='Q';tick();if(activeTab!=4 || menu::selected!=0)std::exit(19);
    menu::selected=2; pressedKey='E';tick();if(activeTab!=0 || menu::selected!=0)std::exit(20);
    {
        // Reopening keeps the keyboard selection: a pointer resting on another row picks it only
        // after it moves away from where it was first seen.
        menu::selected=3; tick();
        float row_x=-1, row_y=-1;
        for(const auto& t:menu::targets)
            if(t.kind==menu::Hit::Activate && t.item==6){row_x=t.x+2;row_y=t.y+2;break;}
        if(row_x<0)std::exit(70);
        heldKey=VK_CONTROL; pressedKey=VK_F5; tick();
        if(menu::open)std::exit(71);
        heldKey=VK_CONTROL; pressedKey=VK_F5; tick(); heldKey=0;
        if(!menu::open || !menu::take_center_request() || menu::take_center_request())std::exit(72);
        menu::pointer_input(row_x,row_y,false,0); tick();
        if(menu::selected!=3)std::exit(73);
        menu::pointer_input(row_x+2,row_y,false,0); tick();
        if(menu::selected!=3)std::exit(74);
        menu::pointer_input(row_x+2,row_y+6,false,0); tick();
        if(menu::selected==3)std::exit(75);
        menu::selected=0; tick();
    }
    {
        // Search: the list under the box finds a row of another tab, ignoring Turkish marks; Enter
        // takes the menu to that tab with the row selected, and a second Enter runs it. Esc clears the
        // query, then leaves the box.
        static int warps=0;
        victory_menu_item warp{}; warp.struct_size=sizeof(warp); warp.label="Işınlan";
        warp.on_activate=[](void*){++warps;};
        warp.visible=[](void*)->int{return activeTab==3;};
        menu::api()->add_item(&warp);
        tick();
        hit(menu::Hit::Search,0,0);tick();
        if(!menu::search_focused)std::exit(60);
        menu::search_query="ISINLANx";
        pressedKey=VK_BACK;tick();
        if(menu::search_query!="ISINLAN" || menu::suggestions.size()!=1 || menu::suggestions[0].item!=menu::items.size()-1 ||
           menu::dropdown_bounds.w<=0)std::exit(61);
        host::trace_lines.clear();
        pressedKey=VK_RETURN;tick();
        if(warps!=0 || activeTab!=3 || !menu::search_query.empty() || menu::search_focused || !revealed())std::exit(62);
        pressedKey=VK_RETURN;tick();
        if(warps!=1)std::exit(65);
        hit(menu::Hit::Search,0,0);tick();
        menu::search_query="isin";
        pressedKey=VK_ESCAPE;tick();
        if(!menu::search_query.empty() || !menu::search_focused)std::exit(63);
        pressedKey=VK_ESCAPE;tick();
        if(menu::search_focused)std::exit(64);
        activeTab=0;menu::selected=0;tick();
    }
    {
        // A row with a text box of its own: Ctrl+F types into it, Esc empties it, then leaves it; Ctrl+F again
        // goes to the menu's search; a click on the box types into it too.
        static std::string typed;
        static int text_calls=0;
        victory_menu_item boxed{}; boxed.struct_size=sizeof(boxed); boxed.label="Kutulu";
        boxed.on_adjust=[](void*,int,int,int){};
        boxed.on_text=[](void*,const char* t){typed=t;++text_calls;};
        boxed.text_hint="Model ara";
        boxed.visible=[](void*)->int{return activeTab==2;};
        menu::api()->add_item(&boxed);
        const size_t boxed_item=menu::items.size()-1;
        if(!menu::items[boxed_item].callbacks.on_text || menu::items[boxed_item].text_hint!="Model ara" ||
           menu::items[boxed_item].callbacks.text_hint)std::exit(81);
        activeTab=2;tick();
        menu::selected=21; // the category row, the 20 options, then this one (the warp row shows on tab 3 only)
        tick();
        if(menu::text_candidate!=boxed_item || menu::text_item!=menu::no_text_box)std::exit(82);
        heldKey=VK_CONTROL;pressedKey='F';tick();heldKey=0;
        if(menu::text_item!=boxed_item || menu::search_focused)std::exit(83);
        menu::items[boxed_item].text="abcx";pressedKey=VK_BACK;tick();
        if(typed!="abc" || text_calls!=1 || !menu::open)std::exit(84);
        pressedKey=VK_ESCAPE;tick();
        if(!typed.empty() || text_calls!=2 || menu::text_item!=boxed_item || !menu::open)std::exit(85);
        pressedKey=VK_ESCAPE;tick();
        if(menu::text_item!=menu::no_text_box || !menu::open)std::exit(86);
        heldKey=VK_CONTROL;pressedKey='F';tick();pressedKey='F';tick();heldKey=0;
        if(!menu::search_focused || menu::text_item!=menu::no_text_box)std::exit(87);
        pressedKey=VK_ESCAPE;tick();
        if(menu::search_focused)std::exit(88);
        hit(menu::Hit::RowText,0,int(boxed_item));tick();
        if(menu::text_item!=boxed_item)std::exit(89);
        pressedKey=VK_ESCAPE;tick();
        activeTab=0;menu::selected=0;tick();
    }
    hit(menu::Hit::Close,0,0);tick();if(menu::open)std::exit(18);
    pressedKey='E';tick();if(activeTab!=0)std::exit(21);
    pressedKey=VK_F5;tick();
    const float initialX=panelLeft, initialY=panelTop;
    const float draggedY=std::min(initialY+30.f,std::floor(h-panelHeight));
    menu::pointer_input(initialX+35,initialY+15,true,0,true);tick();
    menu::pointer_input(initialX+95,initialY+45,false,0,true);tick();
    if(panelLeft!=initialX+60 || panelTop!=draggedY || activations!=1)std::exit(22);
    menu::pointer_input(initialX+95,initialY+45,false,0,false);tick();
    pressedKey=VK_F5;tick();
    pressedKey=VK_F5;tick();
    if(panelLeft!=initialX+60 || panelTop!=draggedY)std::exit(23);
    menu::pointer_input(panelLeft+35,panelTop+15,true,0,true);tick();
    menu::pointer_input(0,0,false,0,true);tick();
    if(panelLeft!=0 || panelTop!=0)std::exit(24);
    menu::pointer_input(-1,-1,false,0,false);tick();
    menu::pointer_input(200,200,false,0,true);tick();
    if(panelLeft!=0 || panelTop!=0)std::exit(25);
    for(const auto& target:menu::targets) if(target.kind==menu::Hit::Activate) {
        menu::pointer_input(target.x+2,target.y+2,true,0,false,true);
        break;
    }
    tick();if(!menu::open || activations!=1)std::exit(48);
    menu::pointer_input(-8,20,true,0,false,true);tick();
    if(menu::open)std::exit(46);
    pressedKey=VK_F5;tick();
    menu::capture_binding="menu.toggle";
    hit(menu::Hit::Close,0,0);tick();
    if(menu::open || !menu::capture_binding.empty())std::exit(47);
}
// The search list: one feature shown on two pages is listed once and opens on its category page;
// a source's answers come under their own heading with an icon, and a click hands back their id.
static void search_interactions() {
    menu::items.clear();
    menu::search_sources.clear();
    menu::suggestions.clear();
    static int page=0, lines=0, picked=-1, home_runs=0;
    menu::set_current(reinterpret_cast<void*>(3),"Trainer");
    static const char* names[]={"Ana menü","Oyuncu"};
    victory_menu_item tabs{}; tabs.struct_size=sizeof(tabs); tabs.label="Kategori";
    tabs.tab_names=names; tabs.tab_count=2; tabs.active_tab=&page;
    tabs.on_adjust=[](void*,int dir,int,int){page=(page+dir+2)%2;};
    menu::api()->add_item(&tabs);
    const auto run=[](void*){++home_runs;};
    const auto value=[](void*,char* out,size_t size){std::snprintf(out,size,"KAPALI");};
    for(int copy=0;copy<2;++copy) {
        victory_menu_item god{}; god.struct_size=sizeof(god); god.label="Ölümsüzlük";
        god.on_activate=run; god.value=value; god.section=names[copy];
        god.visible=copy ? +[](void*)->int{return page==1;} : +[](void*)->int{return page==0;};
        menu::api()->add_item(&god);
    }
    for(int i=0;i<6;++i) {
        victory_menu_item other{}; other.struct_size=sizeof(other); other.label="Başka";
        other.on_activate=[](void*){};
        menu::api()->add_item(&other);
    }
    victory_search_source source{}; source.struct_size=sizeof(source); source.title="Yerler";
    source.find=[](void*,const char* query,victory_search_entry* out,int capacity)->int{
        if(std::string_view(query)!="gas" || capacity<2) return 0;
        out[0]={}; std::snprintf(out[0].label,sizeof(out[0].label),"Xero Gas Station");
        std::snprintf(out[0].detail,sizeof(out[0].detail),"En yakın · Benzinlik · Ocean Beach · 120 m");
        std::snprintf(out[0].icon,sizeof(out[0].icon),"gas"); out[0].id=7;
        out[1]=out[0]; out[1].id=9; std::snprintf(out[1].icon,sizeof(out[1].icon),"no-such-icon");
        return 2;
    };
    source.activate=[](void*,uint32_t id){picked=int(id);};
    if(!menu::api()->add_search_source(&source)) std::exit(70);
    victory_mod_frame f{}; f.struct_size=sizeof(f); f.width=1280;f.height=720; w=1280;h=720;
    f.draw_rect=rect; f.draw_text=text; f.measure_text=measure; f.delta_seconds=.1f;
    f.draw_polyline=[](const float* xy,uint32_t count,uint32_t,float,int){
        for(uint32_t i=0;i<count;++i) bounds(xy[i*2],xy[i*2+1],0,0);
        ++lines;
    };
    f.key_pressed=[](uint32_t k){return int(k==pressedKey);};
    f.key_down=[](uint32_t k){return int(k==heldKey);};
    menu::open=true;menu::selected=0;menu::search_focused=true;
    auto tick=[&]{menu::frame(&f);pressedKey=0;menu::pointer_input(-1,-1,false,0);};
    tick();
    menu::search_query="olumsuzx";pressedKey=VK_BACK;tick();
    if(menu::suggestions.size()!=1 || menu::items[menu::suggestions[0].item].section!="Oyuncu")std::exit(71);
    host::trace_lines.clear();
    pressedKey=VK_RETURN;tick();
    if(page!=1 || home_runs!=0 || !revealed())std::exit(72);
    menu::search_focused=true;menu::search_query="gasx";pressedKey=VK_BACK;tick();
    if(menu::suggestions.size()!=2 || menu::suggestions[0].kind!=menu::Suggestion::Answer || lines==0)std::exit(73);
    pressedKey=VK_DOWN;tick();
    if(menu::suggestion_selected!=1)std::exit(74);
    const auto second=std::ranges::find_if(menu::targets,[](const menu::Hit& t){return t.kind==menu::Hit::Suggest && t.item==1;});
    if(second==menu::targets.end())std::exit(75);
    menu::pointer_input(second->x+4,second->y+4,true,0);tick();
    if(picked!=9 || !menu::search_query.empty() || menu::dropdown_bounds.w>0)std::exit(76);
    menu::search_focused=true;menu::search_query="zzzx";pressedKey=VK_BACK;tick();
    if(!menu::suggestions.empty())std::exit(77);
    // A click outside the list closes it and goes on to what is under it.
    const auto tab=std::ranges::find_if(menu::targets,[](const menu::Hit& t){return t.kind==menu::Hit::Tab && t.argument==0;});
    if(tab==menu::targets.end())std::exit(78);
    menu::pointer_input(tab->x+4,tab->y+4,true,0);tick();
    if(!menu::search_query.empty() || page!=0)std::exit(79);
    menu::remove_owner(reinterpret_cast<void*>(3));
    if(!menu::search_sources.empty())std::exit(80);
    menu::open=false;
}
static void preferences_interactions() {
    auto fixture=std::filesystem::temp_directory_path()/(L"vice-trainer-panel-"+std::to_wstring(GetCurrentProcessId()));
    wchar_t previous[32768];
    const auto length=GetEnvironmentVariableW(L"LOCALAPPDATA",previous,static_cast<DWORD>(std::size(previous)));
    SetEnvironmentVariableW(L"LOCALAPPDATA",fixture.c_str());

    menu::items.clear();
    menu::settings_section=0;menu::selected=1;
    menu::open=true;
    auto* owner=reinterpret_cast<void*>(2);
    menu::set_current(owner,"Trainer");
    victory_menu_item action{};
    action.struct_size=sizeof(action);
    action.label="Canı doldur";
    action.binding_id="action.heal";
    action.on_activate=[](void*){++activations;};
    action.visible=[](void*){return 0;};
    menu::api()->add_item(&action);
    int page=1;
    menu::api()->add_settings(&page,1);
    if(menu::items.size()!=26) std::exit(26); // the action, 13 general rows, reset, ten controls, its shortcut
    victory_mod_frame f{};
    f.width=1280;f.height=720;w=1280;h=720;
    f.draw_rect=rect; f.draw_text=text; f.measure_text=measure; f.delta_seconds=.1f;
    f.key_pressed=[](uint32_t k){return int(k==pressedKey);};
    f.key_down=[](uint32_t k){return int(k==heldKey);};
    const auto tick=[&](int key=0){pressedKey=key;menu::frame(&f);pressedKey=0;};
    menu::pointer_input(-1,-1,false,0);
    tick();
    menu::selected=1; // row 0 is the General / Shortcuts strip
    if(std::string(menu::api()->translate("Canı doldur"))!="Restore health") std::exit(27);
    // English, Portuguese, Russian, Turkish and round again; left goes the other way.
    for(const char* expected : {"Restaurar vida","Восстановить здоровье","Canı doldur","Restore health"}) {
        tick(VK_RETURN);
        if(std::string(menu::api()->translate("Canı doldur"))!=expected) std::exit(27);
    }
    tick(VK_LEFT);
    if(std::string(menu::api()->translate("Canı doldur"))!="Canı doldur") std::exit(27);
    tick(VK_RIGHT);
    if(menu::preferences.language!=menu_preferences::English) std::exit(27);
    // A text only English has is shown in English, never in Turkish.
    menu::preferences.language=menu_preferences::Russian;
    if(std::string(menu::api()->translate("Bankada para öğesi bulunamadı"))!="No bank money item found") std::exit(110);
    menu::preferences.language=menu_preferences::English;
    // The Discord row opens our invite in the browser, once for presses close together, and says so when it cannot.
    {
        static std::wstring opened; static int opens=0; static bool works=false;
        menu::configure_links([](const wchar_t* address){opened=address;++opens;return works;});
        const auto row=std::ranges::find_if(menu::items,[](const menu::Item& item){return item.label=="Discord sunucusu";});
        if(row==menu::items.end()) std::exit(115);
        char value[256]{}; row->callbacks.value(row->callbacks.user,value,sizeof(value));
        const auto press=[&]{row->callbacks.on_activate(row->callbacks.user);};
        press(); if(opens!=1 || menu::status!="Could not open the browser") std::exit(116);
        works=true; press(); press();
        if(opens!=2 || opened!=L"https://discord.gg/uyMfgJn3vf" || std::string(value)!="discord.gg/uyMfgJn3vf" ||
            menu::status!="Opening the Discord invite in your browser") std::exit(117);
        menu::configure_links(nullptr); menu::status="Hazır";
    }
    // Speedometer, its place and the trip computer: named values, kept through a save.
    menu::settings_section=0;menu::selected=9;
    if(menu::api()->setting_number("speedometer")!=0 || menu::api()->setting_number("trip_computer")!=1) std::exit(111);
    tick(VK_RIGHT);tick(VK_RIGHT);
    if(menu::api()->setting_number("speedometer")!=2 || menu_preferences::load(menu_preferences::file()).choice[menu_preferences::Speedometer]!=2) std::exit(112);
    tick(VK_RIGHT);
    menu::selected=10;tick(VK_LEFT);
    if(menu::api()->setting_number("speedometer")!=0 || menu::api()->setting_number("speedometer_place")!=3) std::exit(113);
    tick(VK_RIGHT);
    // The theme is not a setting; a line 0.17.9 saved for it is passed over.
    if(menu_preferences::choice_index("menu_theme")>=0) std::exit(114);
    {std::ofstream(menu_preferences::file(),std::ios::app)<<"menu_theme=0\n";}
    if(menu_preferences::load(menu_preferences::file()).choice!=menu::preferences.choice) std::exit(114);
    menu::settings_section=0;menu::selected=2;
    tick(VK_RIGHT);
    if(menu::preferences.transparency!=10) std::exit(27);
    menu::selected=7;
    tick(VK_RIGHT);
    if(menu::preferences.noclip_speed!=25 || menu::api()->setting_number("noclip_speed")!=25 ||
       menu_preferences::load(menu_preferences::file()).noclip_speed!=25) std::exit(53);
    menu::selected=8;
    for(int i=0;i<5;++i) tick(VK_LEFT);
    if(menu::preferences.freecam_speed!=1 || menu::api()->setting_number("freecam_speed")!=1) std::exit(54);
    menu::selected=0;
    tick(VK_RIGHT);
    if(menu::settings_section!=1) std::exit(55);

    menu::settings_section=1;menu::selected=12; // Shortcuts: strip, reset, ten controls, then the action.
    tick(VK_RETURN);
    tick();
    tick(VK_F5); // F5 is already assigned to opening the menu.
    if(!menu::open || menu::capture_binding.empty() || menu::preferences.key("action.heal")) std::exit(28);
    tick('K');
    if(menu::preferences.key("action.heal")!='K' || !menu::capture_binding.empty()) std::exit(29);
    tick(VK_F5);
    const int before=activations;
    tick('K');
    if(menu::open || activations!=before+1) std::exit(30);
    const auto saved=menu_preferences::load(menu_preferences::file());
    if(saved.language!=menu_preferences::English || saved.transparency!=10 || saved.key("action.heal")!='K') std::exit(31);

    tick(VK_F5);
    menu::settings_section=1;menu::selected=2;
    tick(VK_RETURN);
    tick();
    tick('P');
    tick('P');
    if(menu::open || menu::preferences.key(menu_preferences::Toggle)!='P') std::exit(32);
    tick('P');
    menu::settings_section=1;menu::selected=12;
    tick(VK_RETURN);
    tick();
    tick(VK_BACK);
    if(menu::preferences.key("action.heal")) std::exit(53);
    tick(VK_RETURN);
    tick();
    tick(VK_XBUTTON1);
    if(menu::preferences.key("action.heal")!=VK_XBUTTON1 || menu::key_name(VK_XBUTTON1)!="Mouse 4") std::exit(54);
    tick(VK_RETURN);
    tick();
    tick(VK_ESCAPE); // Esc only cancels: the shortcut stays
    if(menu::preferences.key("action.heal")!=VK_XBUTTON1 || !menu::capture_binding.empty()) std::exit(48);
    tick(VK_RETURN);
    tick();
    tick(VK_DELETE);
    if(menu::preferences.key("action.heal")) std::exit(49);
    tick(VK_RETURN);
    // A key held while the capture opens does not stall it; the next press is taken.
    heldKey=VK_F3;
    tick();
    pressedKey=0;
    tick(VK_F3);
    heldKey=0;
    if(menu::preferences.key("action.heal")!=VK_F3) std::exit(50);
    tick(VK_RETURN);
    tick();
    heldKey=VK_CONTROL;tick(VK_CONTROL); // Ctrl alone starts a combination, it does not end capture
    pressedKey=0;
    if(menu::capture_binding.empty()) std::exit(51);
    tick(VK_XBUTTON1);
    heldKey=0;
    if(menu::preferences.key("action.heal")!=(menu_preferences::ModCtrl|VK_XBUTTON1)) std::exit(56);
    const auto saved_mouse=menu_preferences::load(menu_preferences::file());
    if(saved_mouse.key("action.heal")!=(menu_preferences::ModCtrl|VK_XBUTTON1)) std::exit(55);
    {
        // Pad: one button is taken when it is let go, two held together make a combination.
        constexpr int A=0xC3,B=0xC4,X=0xC5,Y=0xC6,RB=0xC7,LT=0xC9,RT=0xCA,Up=0xCB,Down=0xCC,Left=0xCD;
        const auto combo=[](unsigned held,unsigned key){return menu_preferences::pad_combo(held,key);};
        tick(VK_RETURN); tick();
        heldKey=Y; tick(Y); if(menu::capture_binding.empty()) std::exit(120);
        heldKey=0; tick(); if(menu::preferences.key("action.heal")!=unsigned(Y)) std::exit(121);
        tick(VK_RETURN); tick();
        heldKey=RB; tick(RB); tick(X);
        heldKey=0; tick();
        if(menu::preferences.key("action.heal")!=combo(RB,X) || !menu::capture_binding.empty()) std::exit(122);
        if(menu::key_name(combo(RB,X))!="Pad RB + Pad X" ||
           menu_preferences::load(menu_preferences::file()).key("action.heal")!=combo(RB,X)) std::exit(123);
        // The open menu follows the pad: D-pad moves, B closes; RB + left on the D-pad opens it.
        menu::settings_section=1;menu::selected=3;
        tick(Down); if(menu::selected!=4) std::exit(124);
        tick(Up); if(menu::selected!=3) std::exit(125);
        tick(B); if(menu::open) std::exit(126);
        tick(Left); if(menu::open) std::exit(127);
        const int runs=activations;
        tick(X); if(activations!=runs) std::exit(128); // X alone is not RB + X
        heldKey=RB; tick(X); if(activations!=runs+1) std::exit(129);
        tick(Left); heldKey=0; if(!menu::open) std::exit(130);
        // A runs the selected row, but not while it is somebody's shortcut.
        menu::settings_section=0;menu::selected=1;
        tick(A); if(menu::preferences.language!=menu_preferences::Portuguese) std::exit(131);
        menu::preferences.language=menu_preferences::English;
        menu::settings_section=1;menu::selected=12;
        tick(VK_RETURN); tick(); heldKey=A; tick(A); heldKey=0; tick();
        const int with_a=activations; menu::settings_section=0;menu::selected=1;
        tick(A); if(menu::preferences.language!=menu_preferences::English || menu::open==false || activations<with_a) std::exit(132);
        tick(LT); tick(RT);
        menu::settings_section=1;menu::selected=12;
        // Back to the binding the rest of these checks use.
        tick(VK_RETURN); tick(); heldKey=VK_CONTROL; tick(VK_XBUTTON1); heldKey=0;
        if(menu::preferences.key("action.heal")!=(menu_preferences::ModCtrl|VK_XBUTTON1)) std::exit(133);
    }

    menu::open=false;
    menu::configure_updates("0.14.2",nullptr);
    if(update_feed::parse("installed|bad|0.14.2") || update_feed::parse("arbitrary|0.14.1|0.14.2")) std::exit(34);
    const auto displayed=[](std::string_view fragment){
        return std::ranges::any_of(update_text,[fragment](const auto& line){return line.find(fragment)!=line.npos;});
    };
    menu::show_update(*update_feed::parse("downloading|0.14.1|0.14.2\r"),true);
    menu::update_download(1048576,4194304);
    capture_updates=true;
    tick();
    capture_updates=false;
    if(!displayed("Downloading update · v0.14.2 · 25% (1.0 / 4.0 MB)")) std::exit(38);
    update_text.clear();
    // A mod's own progress bar goes under the update's, and leaves with the mod.
    static int one,two;
    menu::set_current(&one,"One"); menu::api()->set_progress("First files",1,2); menu::api()->set_progress("First files",3,4);
    menu::set_current(&two,"Two"); menu::api()->set_progress("Second files",1048576,0);
    menu::set_current(nullptr,nullptr); menu::api()->set_progress("Nobody's",1,2);
    capture_updates=true; tick(); capture_updates=false;
    if(!displayed("First files · 75% (0.0 / 0.0 MB)") || !displayed("Second files") || displayed("Nobody's")) std::exit(160);
    menu::set_current(&two,"Two"); menu::api()->set_progress(nullptr,0,0); menu::set_current(nullptr,nullptr);
    menu::remove_owner(&one);
    if(!menu::progress_bars.empty()) std::exit(161);
    update_text.clear();
    menu::show_update(*update_feed::parse("downloaded|0.14.1|0.14.2"),true);
    menu::show_update(*update_feed::parse("installed|0.14.0|0.14.1"),false);
    if(!menu::installed_transition.empty()) std::exit(35);
    menu::show_update(*update_feed::parse("installed|0.14.1|0.14.2"),false);
    capture_updates=true;
    tick();
    capture_updates=false;
    if(displayed("Downloading update") || !displayed("Update downloaded") ||
       !displayed("Update installed · v0.14.1 → v0.14.2") || !displayed("Trainer menu  |  Installed v0.14.2") || !displayed("Our Discord server is open!") || !displayed("Join from Settings") ||
       displayed("Trainer menu  |  v0.14.1 → v0.14.2"))
        std::exit(36);
    // The Discord card holds both of its lines, above the menu hint, in every language.
    for(int language=0;language<4;++language) {
        const auto before=menu::preferences.language;
        menu::preferences.language=static_cast<decltype(menu::preferences.language)>(language);
        static std::vector<std::array<float,4>> boxes, lines; boxes.clear(); lines.clear();
        victory_mod_frame f{}; f.width=1280; f.height=720; f.delta_seconds=1.0f; f.measure_text=measure;
        f.draw_rect=[](float x,float y,float wide,float high,uint32_t){boxes.push_back({x,y,x+wide,y+high});};
        f.draw_text=[](float x,float y,float size,uint32_t,const char* s){float wide;measure(size,s,&wide,nullptr);lines.push_back({x,y,x+wide,y+size});};
        menu::draw_server_note(&f);
        float area=0,right=0,top=720,bottom=0;
        for(size_t i=0;i<boxes.size();++i) {
            const auto& a=boxes[i];
            if(a[0]<24 || a[2]>1280 || a[3]>680 || a[2]<=a[0]) std::exit(163);
            for(size_t k=0;k<i;++k) if(a[0]<boxes[k][2] && boxes[k][0]<a[2] && a[1]<boxes[k][3] && boxes[k][1]<a[3]) std::exit(164);
            area+=(a[2]-a[0])*(a[3]-a[1]); right=(std::max)(right,a[2]); top=(std::min)(top,a[1]); bottom=(std::max)(bottom,a[3]);
        }
        if(area<(right-24)*(bottom-top)*0.98f || lines.size()!=2 || lines[0][3]>lines[1][1]) std::exit(165);
        for(const auto& line:lines) if(line[0]<30 || line[2]>right || line[1]<top || line[3]>bottom) std::exit(166);
        menu::preferences.language=before;
    }
    menu::set_game_loaded(true);
    update_text.clear();
    capture_updates=true;
    tick();
    capture_updates=false;
    if(displayed("Trainer menu") || displayed("Installed v0.14.2") || displayed("Discord server is open")) std::exit(41);
    tick('P');
    menu::settings_section=0;menu::selected=4;
    tick(VK_RIGHT); // HideVersionAfterLoad
    tick('P');
    update_text.clear();
    capture_updates=true;
    tick();
    capture_updates=false;
    if(!displayed("Trainer menu") || displayed("Installed v0.14.2") || displayed("Discord server is open")) std::exit(45);
    tick('P');
    menu::settings_section=0;menu::selected=4;
    tick(VK_RIGHT); // Always
    tick('P');
    update_text.clear();
    capture_updates=true;
    tick();
    capture_updates=false;
    if(!displayed("Trainer menu  |  Installed v0.14.2") || displayed("Discord server is open")) std::exit(42);
    tick('P');
    menu::pointer_input(1270,710,true,0);
    tick();
    menu::pointer_input(-1,-1,false,0);
    if(menu::open) std::exit(43);
    tick('P');
    menu::settings_section=0;menu::selected=3;
    tick(VK_RETURN);
    menu::pointer_input(1270,710,true,0);
    tick();
    menu::pointer_input(-1,-1,false,0);
    if(!menu::open || menu::preferences.close_on_outside_click) std::exit(44);
    menu::settings_section=0;menu::selected=5;
    tick(VK_RETURN);
    if(menu::preferences.spam_protection || menu::api()->spam_protection_enabled()!=0) std::exit(46);
    if(!menu::preferences.discord_presence || !menu::discord_presence_enabled()) std::exit(50);
    menu::settings_section=0;menu::selected=6;
    tick(VK_RETURN);
    if(menu::preferences.discord_presence || menu::discord_presence_enabled() ||
       menu_preferences::load(menu_preferences::file()).discord_presence) std::exit(51);
    menu::settings_section=0;menu::selected=6;
    tick(VK_RIGHT);
    if(!menu::preferences.discord_presence || !menu::discord_presence_enabled() ||
       !menu_preferences::load(menu_preferences::file()).discord_presence) std::exit(52);
    menu::settings_section=1;menu::selected=12;
    tick(VK_RETURN);
    tick();
    heldKey=VK_CONTROL;
    tick('K');
    if(menu::preferences.key("action.heal")!=(menu_preferences::ModCtrl|'K') ||
       menu::key_name(menu::preferences.key("action.heal"))!="Ctrl + K") std::exit(47);
    heldKey=0;
    tick('P');
    const int before_combo=activations;
    tick('K'); // plain K should NOT trigger Ctrl + K
    if(activations!=before_combo) std::exit(48);
    heldKey=VK_CONTROL;
    tick('K');
    heldKey=0;
    if(activations!=before_combo+1) std::exit(49);
    update_text.clear();
    menu::notices.clear();
    menu::show_update(*update_feed::parse("available|0.14.2|0.14.3"),false);
    capture_updates=true;
    tick();
    capture_updates=false;
    if(!displayed("Update available · v0.14.3") || !displayed("Trainer menu  |  Installed v0.14.2") ||
       displayed("v0.14.1 → v0.14.2") || displayed("v0.14.2 → v0.14.3")) std::exit(37);
    // Automatic updates: on unless turned off, and kept through a save and a load.
    auto stored=menu_preferences::load(menu_preferences::file());
    if(!stored.auto_update || !menu::auto_updates_enabled()) std::exit(57);
    // A speed set from outside the menu (the mouse wheel): kept within its limits and saved.
    if(menu::api()->set_setting_number("freecam_speed",500)!=100 || menu::api()->setting_number("freecam_speed")!=100 ||
       menu_preferences::load(menu_preferences::file()).freecam_speed!=100 ||
       menu::api()->set_setting_number("noclip_speed",0)!=1 || menu::api()->set_setting_number("language",3)!=0) std::exit(59);
    stored=menu_preferences::load(menu_preferences::file());
    stored.auto_update=false;
    if(!menu_preferences::save(menu_preferences::file(),stored) ||
       menu_preferences::load(menu_preferences::file()).auto_update) std::exit(58);
    menu::remove_owner(owner);
    const auto path=menu_preferences::file();
    std::filesystem::remove(path);
    std::filesystem::remove(path.parent_path());
    std::filesystem::remove(fixture);
    SetEnvironmentVariableW(L"LOCALAPPDATA",length ? previous : nullptr);
}
// The external window's surface: a see-through panel keeps its alpha, text drawn by GDI on it is
// solid, and nothing drawn stays fully transparent.
void external_compose_checks(){
    namespace ec=external_compose;
    uint32_t px[4];uint8_t cov[4];ec::clear(px,cov,4);
    ec::blend(px[0],cov[0],0x10203080u);           // half see-through panel
    ec::blend(px[1],cov[1],0x10203000u);           // fully see-through: still takes clicks
    ec::blend(px[2],cov[2],0x112630FFu);           // solid panel...
    ec::blend(px[2],cov[2],0xFFFFFF80u);           // ...with a half highlight over it
    uint32_t before[4];for(int i=0;i<4;++i)before[i]=px[i];
    px[0]=0x00F0F0F0u;                             // GDI text over the half panel (high byte cleared)
    ec::mark_gdi(px,cov,before,4);
    const uint8_t c0=cov[0],c1=cov[1],c2=cov[2],c3=cov[3];
    ec::finish(px,cov,4);
    if(c0!=255 || px[0]!=0xFFF0F0F0u) std::exit(90);
    if(c1!=1 || (px[1]>>24)!=1) std::exit(91);
    if(c2!=255 || px[2]!=0xFF889398u) std::exit(92);
    if(c3!=0 || px[3]!=0) std::exit(93);
    uint32_t half=0xFF000000u;uint8_t hc=0;ec::blend(half,hc,0x10203080u);
    ec::finish(&half,&hc,1);
    if(half!=((128u<<24)|(8u<<16)|(16u<<8)|24u)) std::exit(94);
}
// A text-only row (a question) is never the selected one, and clicking it does not press its neighbour.
static void question_checks(){
    menu::items.clear();
    menu::set_current(reinterpret_cast<void*>(1),"Menu");
    static int yes=0,no=0,showing=1;
    victory_menu_item item{}; item.struct_size=sizeof(item);
    item.visible=[](void*){return showing;}; item.section="Question";
    item.label="Question?"; menu::api()->add_item(&item);
    item.label="Yes"; item.on_activate=[](void*){++yes;}; menu::api()->add_item(&item);
    item.label="No"; item.on_activate=[](void*){++no;}; menu::api()->add_item(&item);
    victory_menu_item other{}; other.struct_size=sizeof(other); other.label="Yes too"; other.on_activate=[](void*){};
    menu::api()->add_item(&other);
    victory_mod_frame f{}; f.width=1280;f.height=720; w=1280;h=720;
    f.draw_rect=rect; f.draw_text=text; f.measure_text=measure; f.delta_seconds=.1f;
    f.key_pressed=[](uint32_t k){return int(k==uint32_t(pressedKey));};
    f.key_down=[](uint32_t k){return int(k==uint32_t(heldKey));};
    menu::open=true;menu::selected=0;capture=false;
    auto tick=[&]{menu::frame(&f);pressedKey=0;menu::pointer_input(-1,-1,false,0);};
    tick(); if(menu::selected!=1) std::exit(100);
    pressedKey=VK_RETURN;tick(); if(yes!=1 || no) std::exit(101);
    pressedKey=VK_UP;tick(); if(menu::selected!=3) std::exit(102);
    pressedKey=VK_DOWN;tick(); if(menu::selected!=1) std::exit(103);
    for(const auto& t:menu::targets) if(t.kind==menu::Hit::Activate && t.item==0) {menu::pointer_input(t.x+2,t.y+2,true,0);break;}
    tick(); if(yes!=1 || no) std::exit(104);
    menu::search_query="yes"; tick(); if(menu::suggestions.size()!=2) std::exit(105);
    showing=0; menu::suggestion_refresh=0; tick(); if(menu::suggestions.size()!=1) std::exit(106);
    menu::search_query.clear();
}
// An experimental row: its tag beside the name, and the red warning at the bottom only while it is selected.
static std::vector<std::pair<uint32_t,std::string>> drawn_lines;
static void experimental_checks(){
    menu::items.clear();
    menu::set_current(reinterpret_cast<void*>(1),"Menu");
    victory_menu_item item{}; item.struct_size=sizeof(item); item.on_activate=[](void*){};
    item.label="Old"; menu::api()->add_item(&item);
    item.label="New"; item.experimental=1; menu::api()->add_item(&item);
    victory_mod_frame f{}; f.width=1920;f.height=1080; w=1920;h=1080; f.draw_rect=rect; f.measure_text=measure; f.delta_seconds=.1f;
    f.draw_text=[](float,float,float,uint32_t color,const char* s){drawn_lines.emplace_back(color,s);};
    f.key_pressed=[](uint32_t){return 0;}; f.key_down=[](uint32_t){return 0;};
    const auto count=[&](size_t selected,std::string_view what,uint32_t color){
        menu::open=true;menu::selected=selected;drawn_lines.clear();
        menu::pointer_input(-1,-1,false,0);menu::frame(&f);
        return std::ranges::count_if(drawn_lines,[&](const auto& line){return line.first==color && line.second.find(what)!=line.second.npos;});
    };
    const char* tag=menu::translate("DENEYSEL"); const char* warning=menu::translate("DENEYSEL! ÇALIŞMAYABİLİR");
    if(count(0,tag,0xF0ABFCFF)!=1 || count(0,warning,0xFF3B30FF)!=0) std::exit(140);
    if(count(1,tag,0xF0ABFCFF)!=1 || count(1,warning,0xFF3B30FF)!=1) std::exit(141);
    menu::open=false; menu::items.clear();
}
// The three translated tables: no text twice, and the same number places in the same order as the Turkish text.
static void translation_checks(){
    const auto places=[](std::string_view s){
        std::string out;
        for(size_t i=0;i+1<s.size();++i) if(s[i]=='%') {
            if(s[i+1]=='%') {++i;continue;}
            const size_t end=s.find_first_of("sducfXz",i+1);
            out+=s.substr(i,end==s.npos ? s.npos : end-i+1);
            if(end==s.npos) break;
            i=end;
        }
        return out;
    };
    const auto table=[&](const auto& list,const char* name){
        std::vector<std::string_view> seen;
        for(const auto& t:list) {
            if(places(t.turkish)!=places(t.text)) {std::printf("%s: %s\n",name,t.text);std::exit(150);}
            seen.push_back(t.turkish);
        }
        std::ranges::sort(seen);
        if(std::ranges::adjacent_find(seen)!=seen.end()) {std::printf("%s twice: %s\n",name,std::ranges::adjacent_find(seen)->data());std::exit(151);}
    };
    table(menu::portuguese,"Portuguese"); table(menu::russian,"Russian");
    for(const auto& t:menu::translations) if(places(t.turkish)!=places(t.text)) {std::printf("English: %s\n",t.text);std::exit(152);}
}
// The old theme is only a file; this keeps it building.
namespace menu::old_theme {
#include "themes/classic.inc"
}
// The winter theme on the external window's own renderer: it stays inside the header, and drawing only
// what changed gives the same picture as drawing everything.
static void winter_checks(){
    using namespace external_draw;
    if(menu::old_theme::theme_color(0x101E2AFF)!=0x101E2AFF || menu::theme_color(0x101E2AFF)!=0x0F1830FF) std::exit(161);
    menu::items.clear();
    for(int i=0;i<9;++i){menu::Item item{};item.label="Item "+std::to_string(i);item.owner_name="GTA 6 Vice Trainer";menu::items.push_back(item);}
    std::vector<menu::Row> rows(9);for(size_t i=0;i<rows.size();++i){rows[i].item=i;strcpy_s(rows[i].value,"ON");}
    const auto saved=menu::preferences;
    menu::preferences.transparency=40;
    external_dc=CreateCompatibleDC(nullptr);
    victory_mod_frame f{};f.struct_size=sizeof(f);f.delta_seconds=.05f;
    f.draw_text=external_draw_text;f.draw_rect=external_draw_rect;f.draw_polyline=external_draw_polyline;f.measure_text=external_measure_text;
    for(auto [width,height]:{std::pair{320,200},{864,776},{1920,1080}}) {
        f.width=width;f.height=height;
        ExternalSurface surface;
        const auto draw=[&]{external_commands.clear();menu::draw_panel(&f,rows,{"Wallet"},"Description");
            if(!external_surface_fit(&surface,width,height)) std::exit(160);
            return external_bounds(surface);};
        menu::selected=2;
        const RECT bounds=draw();
        // Nothing drawn hangs out of the panel; a text's box may, by its line spacing.
        std::erase_if(external_commands,[](const ExternalCommand& command){return command.text;});
        const RECT shapes=external_bounds(surface);
        external_commands.resize(1); // the panel's own background
        const RECT panel=external_bounds(surface);
        if(!EqualRect(&shapes,&panel)) std::exit(162);
        draw();
        external_render(surface,bounds); auto last=external_commands;
        const size_t pixels=static_cast<size_t>(width)*height;
        int moved=0;
        for(int i=0;i<60;++i) {
            if(i==30) menu::selected=5;
            draw();
            const RECT area=external_changed(last,bounds);
            if(area.right>area.left) {++moved;external_render(surface,area);}
            if(i!=30 && area.bottom>bounds.top+80) std::exit(163);
            last=external_commands;
            if(i%10 && i!=30) continue;
            const std::vector<uint32_t> partial(surface.pixels,surface.pixels+pixels);
            external_render(surface,bounds);
            if(!std::equal(partial.begin(),partial.end(),surface.pixels)) std::exit(164);
        }
        if(moved<40) std::exit(165);
        SelectObject(external_dc,GetStockObject(BLACK_PEN));
    }
    DeleteDC(external_dc);external_dc=nullptr;
    menu::preferences=saved;menu::selected=0;menu::items.clear();
}
int main(){
winter_checks();puts("Winter theme moves in the header only, and partial drawing matches");
translation_checks();puts("Translated texts keep their number places");
experimental_checks();puts("Experimental rows carry their tag and the red warning");
for(int i=0;i<38;++i){menu::Item item{};item.label="Item "+std::to_string(i);item.owner_name="CHEAT MENU";menu::items.push_back(item);}
std::vector<menu::Row> rows(38);for(size_t i=0;i<rows.size();++i){rows[i].item=i;strcpy_s(rows[i].value,"ON");}
for(auto [width,height]:{std::pair{320,200},{640,360},{864,776},{1280,720},{1920,1080},{2560,1440}}){
w=width;h=height;victory_mod_frame f{};f.width=width;f.height=height;f.draw_rect=rect;f.draw_text=text;f.measure_text=measure;
for(int i=0;i<76;++i){menu::selected=i<38?i:75-i;selectedVisible=false;menu::draw_panel(&f,rows,{"Wallet","Position"},"Description");if(!selectedVisible)return 4;}}
rows.resize(1);menu::selected=0;
menu::items[0].label="Give selected weapon";
const char* value="< Deever Tech DSG with extended magazine (114/115) >";
strcpy_s(rows[0].value,value);capture=true;
for(auto [width,height]:{std::pair{320,200},{640,360},{864,776},{1280,720},{1920,1080},{2560,1440}}){
    w=width;h=height;victory_mod_frame f{};f.width=width;f.height=height;f.draw_rect=rect;f.draw_text=text;f.measure_text=measure;
    drawn.clear();menu::draw_panel(&f,rows,{},"");
    if(drawn!=value || (width>=864 && panelHeight<=panelWidth))return 5;
    if(width==864 && panelWidth!=520)return 6;
    if(width==1280 && (panelWidth<629 || panelWidth>631))return 7;
    if(width>=1920 && panelWidth!=780)return 8;
}
question_checks();puts("A question row is passed over, hidden rows stay out of search");
interactions();puts("Tabs, arrows, row actions, wheel, close, drag and reopen passed");
search_interactions();puts("Search list, duplicate rows, page reveal, place answers and icons passed");
preferences_interactions();puts("Language, shortcut capture, duplicate prevention, remapping and persistence passed");
puts("Update notices and installed version transition passed");
external_compose_checks();puts("See-through panel with solid text passed");
puts("456 panel selections and six full-length selected values passed");}
