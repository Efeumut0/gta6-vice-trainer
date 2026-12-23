// The menu's first theme: a sunset over the lagoon, with a plain header. Kept for reference and not used by the
// menu. It defines the same three functions as winter.inc; menu.cpp includes one of the two.

uint32_t theme_color(uint32_t classic) { return classic; }
void draw_theme_header(const victory_mod_frame*,float,float,float,float,bool,const Hit&) {}
void draw_theme_logo(const victory_mod_frame* frame,float cx,float cy,bool spacious) {
    const float unit=spacious ? 3.f : 2.f;
    constexpr int slices[]={5,9,11,12,11};
    for(int i=0;i<5;++i) {
        const float length=slices[i]*unit;
        frame->draw_rect(cx-length/2,cy+(i-2)*unit*1.5f,length,unit,i<3 ? 0xFFAB88FF : 0x78D5CCFF);
    }
}
