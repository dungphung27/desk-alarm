#include "alert_view.hpp"
#include "graphics.hpp"
#include "alarm_schedule.hpp"
#include <cstdio>
#include <cstdlib>

namespace {
void line(int x0, int y0, int x1, int y1, int width=1) {
    int dx=abs(x1-x0), sx=x0<x1?1:-1;
    int dy=-abs(y1-y0), sy=y0<y1?1:-1, err=dx+dy;
    for (;;) {
        gfx_rect(x0,y0,width,width,true);
        if(x0==x1 && y0==y1) break;
        int e=2*err;
        if(e>=dy){err+=dy;x0+=sx;}
        if(e<=dx){err+=dx;y0+=sy;}
    }
}
void circle(int cx,int cy,int r) {
    int x=r,y=0,e=1-r;
    while(x>=y) {
        const int a[]={x,y,-y,-x,-x,-y,y,x};
        const int b[]={y,x,x,y,-y,-x,-x,-y};
        for(int i=0;i<8;i++)gfx_rect(cx+a[i],cy+b[i],1,1,true);
        ++y; if(e<0)e+=2*y+1;else{--x;e+=2*(y-x)+1;}
    }
}
void sparkle(int x,int y,int r) {
    line(x-r,y,x+r,y);line(x,y-r,x,y+r);
}
void bell(uint32_t frame) {
    const int sway[]={-3,0,3,0};
    int x=19+sway[frame%4];
    // A small outlined bell, clapper and alternating vibration marks.
    line(x,15,x+4,12,2);line(x+4,12,x+8,15,2);
    line(x,15,x-2,25,2);line(x+8,15,x+10,25,2);
    line(x-2,25,x-6,30,2);line(x+10,25,x+14,30,2);
    line(x-6,30,x+14,30,2);gfx_rect(x+3,34,4,3,true);
    if(frame%2==0){line(6,15,3,20);line(3,20,6,25);line(39,15,42,20);line(42,20,39,25);}
    else{line(9,16,7,20);line(7,20,9,24);line(36,16,38,20);line(38,20,36,24);}
}
}

void render_alert(const state_t &s,uint32_t frame) {
    gfx_clear();
    if(s.ring) {
        char heading[22]="ALARM";
        int n=5;for(int i=0;i<ALARM_SLOTS;i++)if(s.ring_mask&alarm_bit(i)){heading[n++]=' ';heading[n++]=char('1'+i);}
        heading[n]=0;gfx_center(1,heading,1);
        bell(frame);
        char t[16];std::snprintf(t,sizeof t,"%02u:%02u",s.seconds/3600,(s.seconds/60)%60);
        gfx_text(51,17,t,2,true);
        // Moving dots, never invert or flash the entire screen.
        for(unsigned i=0;i<5;i++)gfx_rect(51+13*i,35,i==frame%5?8:3,2,true);
        gfx_rect(0,41,128,1,true);
        gfx_center(45,"PUSH STOP",1);
        gfx_center(55,"BTN SNOOZE",1);
    } else if(s.focus_alert) {
        gfx_center(1,"FOCUS COMPLETE",1);
        int r=12;
        circle(23,27,r);
        line(17,27,21,31,2);line(21,31,29,22,2);
        sparkle(5,13+frame%5,2);sparkle(40,13+(frame+2)%5,2);
        sparkle(7,38-frame%4,2);sparkle(39,37-(frame+1)%4,2);
        gfx_text(49,15,"100%",2,true);
        gfx_text(49,32,"GOOD JOB",1,true);
        gfx_border(3,43,122,7);gfx_rect(5,45,118,3,true);
        gfx_center(55,"PUSH OK",1);
    }
}
