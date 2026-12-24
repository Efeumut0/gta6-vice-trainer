#include "menu.cpp"
#include "../cheat-source/src/extras_catalog.h"
#include "../cheat-source/src/places_catalog.h"
#include "../cheat-source/src/speedometer.h"
#include "external_draw.h"
#include <chrono>
#include <fstream>
namespace host {
void enter_mod(void*){} void leave_mod(){} void fault_mod(void*) noexcept {}
void log(victory_mod_log_level,const char*){} void trace(std::string_view){}
}
HDC dc;
std::wstring wide(const char* t){
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,t,-1,nullptr,0);
    if(!n)std::exit(2);
    std::wstring out(n,L' ');MultiByteToWideChar(CP_UTF8,0,t,-1,out.data(),n);out.pop_back();return out;
}
HFONT font(float size){return CreateFontW(-int(size),0,0,0,size>=26?FW_SEMIBOLD:FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,ANTIALIASED_QUALITY,DEFAULT_PITCH,size>=26?L"Bahnschrift":L"Segoe UI");}
COLORREF color(uint32_t c){return RGB(c>>24,(c>>16)&255,(c>>8)&255);}
void measure(float size,const char* t,float* w,float* h){
    auto f=font(size);auto old=SelectObject(dc,f);auto u=wide(t);SIZE extent{};
    GetTextExtentPoint32W(dc,u.data(),int(u.size()),&extent);*w=float(extent.cx);*h=float(extent.cy);SelectObject(dc,old);DeleteObject(f);
}
void draw(float x,float y,float size,uint32_t c,const char* t){
    auto f=font(size);auto old=SelectObject(dc,f);SetTextColor(dc,color(c));auto u=wide(t);
    TextOutW(dc,int(std::lround(x)),int(std::lround(y)),u.data(),int(u.size()));SelectObject(dc,old);DeleteObject(f);
}
void rect(float x,float y,float w,float h,uint32_t c){
    RECT r{LONG(floor(x)),LONG(floor(y)),LONG(ceil(x+w)),LONG(ceil(y+h))};auto brush=CreateSolidBrush(color(c));FillRect(dc,&r,brush);DeleteObject(brush);
}
void poly(const float* xy,uint32_t count,uint32_t c,float thickness,int closed){
    LOGBRUSH brush{BS_SOLID,color(c),0};
    auto pen=ExtCreatePen(PS_GEOMETRIC|PS_SOLID|PS_ENDCAP_ROUND|PS_JOIN_ROUND,DWORD(std::max(1L,std::lround(thickness))),&brush,0,nullptr);
    auto old=SelectObject(dc,pen);std::vector<POINT> points;
    for(uint32_t i=0;i<count;++i)points.push_back({LONG(std::lround(xy[i*2])),LONG(std::lround(xy[i*2+1]))});
    if(closed)points.push_back(points.front());
    Polyline(dc,points.data(),int(points.size()));SelectObject(dc,old);DeleteObject(pen);
}
void save(const char* path,const BITMAPINFO& image,void* bits,int width,int height){
    GdiFlush();BITMAPFILEHEADER header{};header.bfType=0x4d42;header.bfOffBits=sizeof(header)+sizeof(BITMAPINFOHEADER);header.bfSize=header.bfOffBits+width*height*4;
    std::ofstream out(path,std::ios::binary);out.write((char*)&header,sizeof(header));out.write((char*)&image.bmiHeader,sizeof(BITMAPINFOHEADER));out.write((char*)bits,width*height*4);
}
int main(){
    constexpr int width=880,height=610;
    BITMAPINFO image{};image.bmiHeader={sizeof(BITMAPINFOHEADER),width,-height,1,32,BI_RGB};
    void* bits=nullptr;dc=CreateCompatibleDC(nullptr);auto dib=CreateDIBSection(dc,&image,DIB_RGB_COLORS,&bits,nullptr,0);SelectObject(dc,dib);SetBkMode(dc,TRANSPARENT);
    rect(0,0,width,height,0x273644ff);
    std::vector<menu::Row> rows;
    auto row=[&](const char* label,const char* value){menu::Item item{};item.label=label;item.owner_name="GTA 6 Vice Trainer";menu::Row r{};r.item=rows.size();strcpy_s(r.value,value);menu::items.push_back(item);rows.push_back(r);};
    row("Kategori","< Hareket >");for(const auto& e:extras::features)if(e.page==extras::Movement)row(e.label,e.count?e.choices[1]:"");
    victory_mod_frame frame{};frame.width=width;frame.height=height;frame.draw_text=draw;frame.draw_rect=rect;frame.measure_text=measure;
    menu::selected=1;menu::draw_panel(&frame,rows,{"Nakit $240     Banka $1,500","Konum  134.0, 218.5, 12.0"},extras::features[0].description);
    save("work/menu-preview.bmp",image,bits,width,height);
    // The search list: a feature with its page, then places with their role icons.
    rect(0,0,width,height,0x273644ff);
    frame.struct_size=sizeof(frame);frame.draw_polyline=poly;
    menu::items[1].section="Hareket";
    menu::search_query="market";
    menu::search_sources.push_back({nullptr,"Yerler",{}});
    menu::suggestions.push_back({menu::Suggestion::Feature,1,0,{}});
    int shown=0;
    for(const auto& place:places::list){
        const auto& role=places::roles[place.role];
        if(std::string_view(role.icon)!="cart" || shown==6) continue;
        menu::Suggestion answer{menu::Suggestion::Answer,0,0,{}};
        std::snprintf(answer.entry.label,sizeof(answer.entry.label),"%s",place.name);
        std::snprintf(answer.entry.detail,sizeof(answer.entry.detail),"%s%s · %s · %d m",shown ? "" : "En yakın · ",role.label,place.district,180+shown*230);
        std::snprintf(answer.entry.icon,sizeof(answer.entry.icon),"%s",role.icon);
        menu::suggestions.push_back(answer);++shown;
    }
    menu::suggestion_selected=1;
    menu::selected=1;menu::draw_panel(&frame,rows,{"Nakit $240     Banka $1,500","Konum  134.0, 218.5, 12.0"},extras::features[0].description);
    save("work/menu-search-preview.bmp",image,bits,width,height);
    // The speedometer: each corner, with and without the trip computer.
    rect(0,0,width,height,0x4A5F52ff);
    frame.height=1080;
    { auto shot=frame; shot.width=width; shot.height=height;
      const speedometer::Labels labels{"Yol","Süre","Ortalama","En yüksek","Yakıt","Motor"};
      const speedometer::Reading r{38.f,52.f,24.f,12480.f,731.f,.62f,27.8f,.14f};
      speedometer::draw(&shot,r,false,speedometer::BottomRight,true,labels);
      speedometer::draw(&shot,r,true,speedometer::TopRight,false,labels); }
    frame.height=height;
    save("work/speedometer-preview.bmp",image,bits,width,height);
    // Every icon, as the list draws them.
    rect(0,0,width,height,0x101E2Aff);
    int k=0;
    for(const auto& icon:menu::icon_paths){
        const float x=20+float(k%10)*86, y=20+float(k/10)*86;
        menu::draw_icon(&frame,icon.name,x+22,y+4,40,0x78D5CCFF);
        menu::draw_icon(&frame,icon.name,x+4,y+50,20,0x78D5CCFF);
        draw(x+28,y+52,13,0xFFF1DAFF,icon.name);++k;
    }
    save("work/menu-icons-preview.bmp",image,bits,width,height);
    // The winter theme through the external window's own renderer, half a second apart, over a plain scene.
    {
        using namespace external_draw;
        external_dc=CreateCompatibleDC(nullptr);
        menu::search_query.clear();menu::suggestions.clear();
        victory_mod_frame f{};f.struct_size=sizeof(f);f.width=1920;f.height=1080;f.delta_seconds=.05f;
        f.draw_text=external_draw_text;f.draw_rect=external_draw_rect;f.draw_polyline=external_draw_polyline;f.measure_text=external_measure_text;
        static const char* names[]={"Ana menü","Hareket","Araç","Oyuncu","Dünya","Ayarlar"}; static int tab=1;
        menu::items[0].callbacks.tab_names=names;menu::items[0].callbacks.tab_count=6;menu::items[0].callbacks.active_tab=&tab;
        ExternalSurface surface;std::vector<ExternalCommand> last;
        std::vector<uint32_t> strip;int strip_w=0; // sixty headers under each other, 0.05 s apart
        double whole=0,part=0;int parts=0;
        for(int i=0;i<200;++i){
            external_commands.clear();menu::selected=2;
            menu::draw_panel(&f,rows,{"Nakit $240     Banka $1,500"},extras::features[0].description);
            external_surface_fit(&surface,1920,1080);
            const RECT b=external_bounds(surface);
            const auto timed=[&](const RECT& area){const auto t=std::chrono::steady_clock::now();external_render(surface,area);
                return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count();};
            if(i>100){const RECT area=external_changed(last,b);if(area.right>area.left){part+=timed(area);++parts;}}
            whole+=timed(b);last=external_commands;
            if(i>=100 && i<160){
                strip_w=b.right-b.left;
                for(int y=b.top;y<b.top+110;++y)strip.insert(strip.end(),surface.pixels+size_t(y)*1920+b.left,surface.pixels+size_t(y)*1920+b.right);
            }
            if(i==100 || i==110 || i==120){
                const int w=b.right-b.left,h=b.bottom-b.top;
                std::vector<uint32_t> shot(size_t(w)*h);
                for(int y=0;y<h;++y)for(int x=0;x<w;++x)shot[size_t(y)*w+x]=surface.pixels[size_t(y+b.top)*1920+x+b.left];
                BITMAPINFO small=image;small.bmiHeader.biWidth=w;small.bmiHeader.biHeight=-h;
                save(("work/menu-winter-"+std::to_string(i)+".bmp").c_str(),small,shot.data(),w,h);
            }
        }
        // The line at the bottom left while the game loads: each language, the glow at its weakest and strongest.
        {
            constexpr int w=1000,h=60;std::vector<uint32_t> shots;
            for(int i=0;i<8;++i){
                menu::preferences.language=static_cast<decltype(menu::preferences.language)>(i/2);
                external_commands.clear();f.delta_seconds=.8f;
                const std::string hint="F5  "+std::string(menu::translate("Mod menüsü"))+"  |  "+menu::translate("Kurulu")+" v0.18.2";
                menu::draw_text(&f,24,1044,18,0xA7B0C0FF,hint.c_str());
                menu::draw_server_note(&f,24+menu::text_width(&f,18,hint.c_str())+20);
                external_surface_fit(&surface,1920,1080);external_render(surface,RECT{0,0,1920,1080});
                for(int y=1080-h;y<1080;++y)shots.insert(shots.end(),surface.pixels+size_t(y)*1920,surface.pixels+size_t(y)*1920+w);
            }
            BITMAPINFO hints=image;hints.bmiHeader.biWidth=w;hints.bmiHeader.biHeight=-h*8;
            save("work/startup-line-preview.bmp",hints,shots.data(),w,h*8);
        }
        BITMAPINFO film=image;film.bmiHeader.biWidth=strip_w;film.bmiHeader.biHeight=-6600;
        save("work/menu-winter-strip.bmp",film,strip.data(),strip_w,6600);
        std::printf("winter theme: whole panel %.2f ms, what changed %.2f ms\n",whole/200,part/(std::max)(parts,1));
    }
}
