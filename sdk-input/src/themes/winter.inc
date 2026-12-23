// The menu's theme: winter colours, and a header with a string of lights and light snow.
// Included by menu.cpp. classic.inc beside it defines the same three functions.

// menu.cpp names the classic colours; this is each one's place in the theme. The alpha stays.
uint32_t theme_color(uint32_t classic) {
    constexpr uint32_t pairs[][2]={
        {0x101E2A,0x0F1830},{0x183746,0x1B2A4E},{0xFFF1DA,0xF4F9FF},{0x78D5CC,0x9FD4FF},{0xFFAB88,0xFF6468},
        {0x0E2029,0x0B1226},{0x112630,0x111B38},{0x28535E,0x2E4A80},{0x1F4450,0x273F6E},{0x172E39,0x15213F},
        {0x366270,0x3F5F9A},{0x234953,0x28437A},{0x2B5560,0x3A5C94},{0x0D1B24,0x0B1328},{0x2E6470,0x39599A},
        {0x1C3A46,0x1E3158},{0x16303B,0x182849},{0x8FC9C4,0xA9C6E8},{0xF5D7A8,0xFFD9A0}};
    for(const auto& [from,to] : pairs) if((classic>>8)==from) return (to<<8)|(classic&0xFF);
    return classic;
}
double winter_clock=0.0;
// Behind the header's text; no flake crosses `quiet` (the row counter), where it would read as a mark.
// It moves in whole pixels, 20 times a second, so the external window has little to draw again.
void draw_theme_header(const victory_mod_frame* frame,float left,float top,float width,float height,bool spacious,
    const Hit& quiet) {
    winter_clock+=frame->delta_seconds;
    const double now=std::floor(winter_clock*20.0)/20.0;
    const auto chance=[](uint32_t seed) { // 0..1, the same every frame
        seed=(seed^(seed>>15))*0x2C1B3C6Du; seed=(seed^(seed>>12))*0x297A2D39u;
        return static_cast<float>((seed^(seed>>15))&0xFFFF)/65535.f;
    };
    const int flakes=static_cast<int>(width/(spacious ? 15.f : 22.f));
    for(int i=0;i<flakes;++i) {
        const uint32_t seed=0x9E3779B9u*static_cast<uint32_t>(i+1);
        const float size=spacious ? 1.f+std::floor(chance(seed+1)*2.99f) : 1.f+std::floor(chance(seed+1)*1.99f);
        const double speed=6.0+4.0*size+chance(seed+2)*4.0;
        const float fall=static_cast<float>(std::fmod(now*speed+chance(seed+3)*height*7.0,height));
        const float sway=static_cast<float>(std::sin(now*(.5+chance(seed+4)*.6)+chance(seed+5)*6.28))*5.f;
        const float x=std::clamp(std::floor(left+(i+chance(seed+6))*width/flakes+sway),left,left+width-size);
        const float y=(std::min)(std::floor(top+fall),top+height-size);
        const float fade=std::clamp((std::min)(fall/8.f,(height-fall)/8.f),0.f,1.f);
        const auto alpha=static_cast<uint32_t>(fade*(size>2.f ? 215.f : 175.f));
        if(alpha && !quiet.contains(x,y)) frame->draw_rect(x,y,size,size,0xF4F9FF00u|alpha);
    }
    // Snow lying along the bottom edge.
    const float column=3.f;
    for(float at=0;at<width;at+=column) {
        const float lying=1.f+std::round((spacious ? 2.f : .9f)*(1.f+std::sin(at*.11f)*.55f+std::sin(at*.043f+2.f)*.45f));
        frame->draw_rect(left+at,top+height-lying,(std::min)(column,width-at),lying,0xE3EEFBFF);
    }
    // The lights hang from a wire along the top edge, in slow waves of brightness.
    constexpr uint32_t colors[]={0xFF4D4D00,0xFFC94D00,0x4DDB7A00,0x4DA6FF00,0xE07BFF00};
    const float unit=spacious ? 1.f : .6f, spacing=spacious ? 30.f : 26.f;
    const int bulbs=(std::max)(2,static_cast<int>(width/spacing));
    const float gap=width/bulbs;
    constexpr int per_swag=4; // lights between two of the wire's nails
    const auto wire=[&](float at) { // at: in lights from the left
        const float part=std::fmod(at,static_cast<float>(per_swag))/per_swag;
        return top+2.f+4.f*unit*4.f*part*(1.f-part);
    };
    if(can_draw_lines(frame)) {
        std::vector<float> line;
        for(int i=0;i<=bulbs*3;++i) {
            line.push_back(std::clamp(left+i*gap/3.f,left+2.f,left+width-3.f)); // its round ends stay in the panel
            line.push_back(wire(i/3.f));
        }
        frame->draw_polyline(line.data(),static_cast<uint32_t>(line.size()/2),0x2F6B4FFF,1.f,0);
    }
    for(int i=0;i<bulbs;++i) {
        const float x=std::floor(left+(i+.5f)*gap), y=std::floor(wire(i+.5f));
        const float wave=.5f+.5f*static_cast<float>(std::sin(now*2.2-i*1.9));
        const float light=.25f+.75f*wave*wave;
        const uint32_t color=colors[i%std::size(colors)];
        const auto tone=[&](float alpha) { return color|static_cast<uint32_t>(std::lround(alpha*light*255.f)); };
        const float w=spacious ? 5.f : 3.f, h=spacious ? 7.f : 4.f, half=std::floor(w/2.f), cap=spacious ? 2.f : 1.f;
        // Glow, cap, the unlit glass, then its light.
        for(int ring=spacious ? 4 : 2;ring>0;--ring) {
            const float r=ring*1.5f;
            frame->draw_rect(x-half-std::floor(r),y+cap+1.f-std::floor(r*.6f),w+2.f*std::floor(r),h-1.f+std::floor(r*1.6f),tone(.10f));
        }
        frame->draw_rect(x-1.f,y,3.f,cap,0x2F6B4FFF);
        const uint32_t glass=((color>>1)&0x7F7F7F00u)|0xFF;
        frame->draw_rect(x-half,y+cap,w,h-1.f,glass);
        frame->draw_rect(x-half+1.f,y+cap+h-1.f,w-2.f,1.f,glass);
        frame->draw_rect(x-half,y+cap,w,h-1.f,tone(1.f));
        frame->draw_rect(x-half+1.f,y+cap+h-1.f,w-2.f,1.f,tone(1.f));
        if(spacious) frame->draw_rect(x-1.f,y+cap+1.f,1.f,3.f,0xFFFFFF00u|static_cast<uint32_t>(light*190.f));
    }
}
// The sunset logo under snow: its sun over ice, with snow on every ledge. Whole pixels, so the snow sits tight.
void draw_theme_logo(const victory_mod_frame* frame,float cx,float cy,bool spacious) {
    const float unit=spacious ? 3.f : 2.f;
    const float middle=std::floor(cx), base=std::floor(cy)+unit;
    constexpr int slices[]={5,9,11,12,11};
    for(int i=0;i<5;++i) {
        const float length=slices[i]*unit;
        frame->draw_rect(middle-std::floor(length/2),base+std::round((i*1.5f-3.5f)*unit),length,unit,i<3 ? 0xFFAB88FF : 0x9FD4FFFF);
    }
    // Left, top, right and bottom from the middle, in slice heights.
    constexpr float snow[][4]={
        {-2.f,-4.4f,2.f,-3.9f},{-2.8f,-3.9f,2.8f,-3.2f},{-2.8f,-3.2f,-1.6f,-2.8f},{.3f,-3.2f,1.8f,-2.85f},
        {-4.8f,-2.4f,-2.5f,-1.6f},{2.5f,-2.4f,4.8f,-1.6f},{-4.3f,-1.6f,-3.4f,-1.25f},{3.7f,-1.6f,4.5f,-1.25f},
        {-5.8f,-.9f,-4.5f,-.15f},{4.5f,-.9f,5.8f,-.15f}};
    for(const auto& [l,t,r,b] : snow) {
        const float x=std::round(l*unit), y=std::round(t*unit), w=std::round(r*unit)-x, h=std::round(b*unit)-y;
        if(w>0.f && h>0.f) frame->draw_rect(middle+x,base+y,w,h,theme_color(0xFFF1DAFF));
    }
}
