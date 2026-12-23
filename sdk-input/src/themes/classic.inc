// The menu's first theme: a sunset over the lagoon, with a plain header. Kept for reference and not used by the
// menu. It defines the same three functions as winter.inc; menu.cpp includes one of the two.

uint32_t theme_color(uint32_t classic) { return classic; }
void draw_theme_header(const victory_mod_frame*,float,float,float,float,bool,const Hit&) {}
void draw_theme_logo(const victory_mod_frame* frame,float cx,float cy,bool spacious) {
    draw_sunset(frame,cx,cy,spacious ? 3.f : 2.f,theme_color(0xFFAB88FF),theme_color(0x78D5CCFF));
}
