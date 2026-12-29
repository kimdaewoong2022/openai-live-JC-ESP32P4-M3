// Moving filaments and orbiters for the 480 x 800 portrait display.
// Angles use 65536 units per turn. All hot-path math is fixed point.
#include "ui.h"
#include <string.h>

enum { HALF_ROWS = 96, MID = SIDE / 2, CYCLE = 8400 };
_Static_assert(2*HALF_ROWS*SIDE == UI_MOTION_PIXELS, "Motion cache size");
static const uint16_t ice[3] = {0xbfff,0xff55,0xe7f5};
static const uint16_t lilac[3] = {0xbd7f,0xfcff,0x87ff};
static const int16_t quarter[65] = {
    0,25,50,75,100,125,150,175,200,224,
    249,273,297,321,345,369,392,415,438,460,
    483,505,526,548,569,590,610,630,650,669,
    688,706,724,742,759,775,792,807,822,837,
    851,865,878,891,903,915,926,936,946,955,
    964,972,980,987,993,999,1004,1009,1013,1016,
    1019,1021,1023,1024,1024,
};
static inline int wave(unsigned angle)
{
    unsigned x=angle & 32767u;
    if (x>16384) x=32768-x;
    int a=quarter[x>>8];
    if (x&255) a+=((quarter[(x>>8)+1]-a)*(int)(x&255))>>8;
    return (angle&32768u) ? -a : a;
}

static inline uint16_t mix(uint16_t a, uint16_t b, unsigned fraction)
{
    // Interpolate all three RGB565 channels in parallel, 0..32.
    const uint32_t mask=0x07e0f81fu;
    uint32_t p=(a|((uint32_t)a<<16))&mask;
    uint32_t q=(b|((uint32_t)b<<16))&mask;
    uint32_t v=(p+(((q-p)*fraction)>>5))&mask;
    return (uint16_t)(v|(v>>16));
}

static inline int phase(const ui_t *s)
{
    return (int)((s->motion_ms%CYCLE)*65536u/CYCLE);
}

static inline void mark(uint16_t *tiles, int y1, int y2, unsigned mask)
{
    for (int y=y1;y<=y2;y++) tiles[y]|=mask;
}

// Restore only pixels covered by the previous filaments. The panel gets
// the union of those tiles and the fresh drawing, including erased trails.
static void restore(ui_t *s,int top)
{
    for(int i=0;i<2*HALF_ROWS;i++) {
        unsigned dirty=s->motion_tiles[top+i];
        if(!dirty) continue;
        s->motion_dirty[top+i]=dirty;
        s->motion_tiles[top+i]=0;
        while (dirty) {
            int from=__builtin_ctz(dirty);
            int width=__builtin_ctz(~(dirty>>from));
            int x=32*from;
            memcpy(s->pixels+(top+i)*SIDE+x, s->motion_bg+i*SIDE+x, 64*width);
            dirty&=~((1u<<(width+from))-1);
        }
    }
}

static inline void stroke(uint16_t *dst, int y8, uint16_t color, int alpha)
{
    uint16_t *p=dst+(y8>>8)*SIDE;
    int lower=(alpha*(y8&255))>>8;
    *p=mix(*p,color,alpha-lower);
    if (lower) p[SIDE]=mix(p[SIDE],color,lower);
}

// Two moving banks of light. The envelope ties both ends to the sphere;
// the middle fans out and folds back on itself as the phases drift.
static void ribbons(ui_t *s, int r, int t, int level)
{
    int extent=9*r/10, center=s->motion_center*256;
    int amp=(r*(56+level/8))>>8;
    int lo=HEIGHT, hi=0, lo2=HEIGHT, hi2=0;
    for (int i=-extent;i<=extent;i++) {
        int u=i*1024/extent;
        int span=1024-((u*u)>>10);
        int a=wave(34*u-t), b=wave(23*u+2*t+9100);
        int tilt=wave(16*u+t+14500);
        int fold=wave(30*u-t+13800);
        int y=center+((amp*(a+b/3)*span)>>12)+(i*25);
        int y2=center+((amp*(tilt-fold/2)*span)>>12)-(i*34);
        int spread=(span*(1340+tilt))>>10;
        uint16_t *p=s->pixels+MID+i;
        uint16_t shade=mix(ice[s->theme],lilac[s->theme],(u+1024)>>6);
        int bright=(span*(23+level/32))>>10;
        int w=spread*3/2;
        if (w<1280) w=1280;
        int first=(y-w)>>8, end=((y+w)>>8)+1;
        int end2=((y2+(spread*3)/4)>>8)+1;
        if(first<lo) lo=first;
        if(end>hi) hi=end;
        if((y2>>8)<lo2) lo2=y2>>8;
        if(end2>hi2) hi2=end2;
        // Coalesce damage for one cache line at a time.
        if(((MID+i)&31)==31 || i==extent) {
            unsigned bit=1u<<((MID+i)/32);
            mark(s->motion_tiles,lo,hi,bit);
            mark(s->motion_tiles,lo2,hi2,bit);
            lo=lo2=HEIGHT;
            hi=hi2=0;
        }
        for (int j=-3;j<=3;j++) {
            int strength=j==0?bright:(span*(12-(j<0?-j:j)*2))>>10;
            if (strength) stroke(p,y+(j*spread)/2,shade,strength);
        }
        if (bright>0) {
            // Soft halo behind the two light fronts.
            uint16_t *glow=p+(y>>8)*SIDE;
            for(int k=-5;k<=5;k++) {
                int gain=(bright*(31-k*k))>>7;
                if (gain) glow[k*SIDE]=mix(glow[k*SIDE],shade,gain);
            }
            stroke(p,y-256,shade,bright/3);
            stroke(p,y+256,shade,bright/3);
            stroke(p,y2,lilac[s->theme],bright*3/4);
            stroke(p,y2+(spread*3)/4,ice[s->theme],bright/4);
        }
    }
}

// Orthographic projection of two tilted circular orbits. The front and rear
// halves have different luminance and the sphere occludes the rear arc.
static void orbit(ui_t *s,int radius,int head,int tilt,int pitch,uint16_t color)
{
    const int r=radius*143/100;
    for(int i=240;i>=0;i--) {
        int a=head-60*i;
        int z=wave(a), x=(r*wave(a+16384))>>10;
        int y=((r*z*pitch)>>20)+((x*tilt)>>10);
        if (z<0 && x*x+y*y<radius*radius) continue;
        uint16_t *p=s->pixels+(s->motion_center+y)*SIDE+MID+x;
        int opacity=(240-i)*(240-i)*(z<0?10:20)/57600;
        if (!opacity) continue;
        int cy=s->motion_center+y;
        int spread=opacity>7 ? 1 : 0;
        mark(s->motion_tiles,cy-spread,cy+spread,1u<<((MID+x)/32));
        *p=mix(*p,color,opacity);
        if (opacity>7) {
            p[SIDE]=mix(p[SIDE],color,opacity/4);
            p[-SIDE]=mix(p[-SIDE],color,opacity/4);
        }
        if (i==0) {
            unsigned mask=(1u<<((MID+x-9)/32)) | (1u<<((MID+x+9)/32));
            mark(s->motion_tiles,cy-9,cy+9,mask);
            for (int dy=-9;dy<=9;dy++) {
                for (int dx=-9;dx<=9;dx++) {
                    int d=dx*dx+dy*dy;
                    if (d>81) continue;
                    uint16_t *q=p+dy*SIDE+dx;
                    if (d<=4) *q=0xffff;
                    else *q=mix(*q,color,(81-d)*(81-d)/340);
                }
            }
        }
    }
}

static void draw_orb(ui_t *s)
{
    int t=phase(s);
    int r=s->page==HOME ? 124:99;
    int energy=(int)(s->speaker_level>s->mic_level?s->speaker_level:s->mic_level);
    ribbons(s,r,t,energy);
    orbit(s,r,t+7400,-325,320,ice[s->theme]);
    orbit(s,r,t+39800,250,365,lilac[s->theme]);
}

void ui_motion_prime(ui_t *s, int center)
{
    s->motion_center=0;
    if (!s->motion_bg || s->motion_off) return;
    s->motion_center=center;
    memset(s->motion_tiles,0,sizeof(s->motion_tiles));
    memcpy(s->motion_bg, s->pixels+(center-HALF_ROWS)*SIDE,
           UI_MOTION_PIXELS*sizeof(uint16_t));
    draw_orb(s);
}

static inline void changed(ui_t *s,int top,int end)
{
    if (s->top>top) s->top=top;
    if (s->bottom<end) s->bottom=end;
}

void ui_motion_indicator(ui_t *s)
{
    if (s->motion_off || s->page!=CHAT || (s->call!=LISTENING && s->call!=MUTED_MIC)) return;
    // Keep clear of both the caption heading and the status on its right.
    const int cx=279;
    for(int y=18;y<70;y++) {
        uint16_t *p=s->pixels+y*SIDE+cx-45;
        for (int k=0;k<90;k++) p[k]=0x0863;
    }
    bool reply=s->speaker_level>s->mic_level;
    int level=(int)(reply?s->speaker_level:s->mic_level);
    uint16_t color=reply?lilac[s->theme]:ice[s->theme];
    int angle=phase(s)*5;
    for(int i=-5;i<=5;i++) {
        int x=cx+i*8;
        int weight=12-(i<0?-i:i);
        int h=2+((level*weight*(1420+wave(angle+i*8400)))>>18);
        if (!level && s->call==LISTENING) h+=(wave(angle-i*5200)+1024)>>10;
        if (h>23) h=23;
        for(int k=-h;k<=h;k++) {
            uint16_t *p=s->pixels+(44+k)*SIDE+x;
            int edge=(k==h || k==-h)?1:2;
            for(int j=-edge;j<=edge;j++)
                p[j]=mix(0x0863,color,level?28:13);
        }
    }
    changed(s,18,70);
}

static unsigned damp(unsigned old,unsigned sample)
{
    if (sample>255) sample=255;
    return sample>old ? (old+3*sample+2)/4 : (old*2+sample)/3;
}

bool ui_animate(ui_t *s, uint32_t now_ms, unsigned mic, unsigned speaker)
{
    if (s->motion_off || s->pressed) return false;
    bool home=s->page==HOME;
    bool chat=s->page==CHAT && (s->call==LISTENING || s->call==MUTED_MIC);
    if (!home && !chat) return false;
    memset(s->motion_dirty,0,sizeof(s->motion_dirty));
    s->motion_ms=now_ms;
    s->mic_level=chat && s->call!=MUTED_MIC ? damp(s->mic_level,mic) : 0;
    s->speaker_level=chat ? damp(s->speaker_level,speaker) : 0;
    if ((home || (!s->captions.count && s->call==LISTENING)) && s->motion_bg && s->motion_center) {
        int top=s->motion_center-HALF_ROWS;
        restore(s,top);
        draw_orb(s);
        for (int i=top;i<top+2*HALF_ROWS;i++) s->motion_dirty[i]|=s->motion_tiles[i];
        changed(s,top,top+2*HALF_ROWS);
    }
    if (chat) {
        ui_motion_indicator(s);
        mark(s->motion_dirty,18,69,0x780); // columns 224..351
    }
    return s->bottom>s->top;
}
