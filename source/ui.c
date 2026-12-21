#include "ui.h"
#include "glyphs.h"
#include <stdio.h>
#include <string.h>

#define RGB(r,g,b) (UINT32_C(0xff000000) | (r) | ((g)<<8) | ((b)<<16))
static const uint32_t bg=RGB(15,21,30), panel=RGB(27,38,52), line=RGB(57,74,93);
static const uint32_t paper=RGB(244,248,252), soft=RGB(176,195,213), dim=RGB(145,164,181);
static const uint32_t aqua=RGB(93,221,248), coral=RGB(255,122,107);
static const uint32_t mint=RGB(97,233,193), amber=RGB(255,201,115);
typedef struct { uint32_t *base; unsigned pitch; } Canvas;
typedef struct { int x,y,w,h; Action action; } Box;

static const Box buttons[] = {
    {56,584,512,88,PRIMARY}, {586,584,348,88,RESTORE}, {952,584,272,88,EXIT_APP}
};
Action hit_test(int x,int y) {
#ifdef PAIR_LINK_ICON
    if (x>=366 && x<580 && y>=34 && y<98) return CHECK_TILE;
#endif
    for (int i=0; i<3; ++i) {
        const Box b=buttons[i];
        if (x>=b.x && x<b.x+b.w && y>=b.y && y<b.y+b.h) return b.action;
    }
    return NONE;
}

static inline uint32_t blend(uint32_t old,uint32_t ink,unsigned n) {
    const uint32_t m=UINT32_C(0xff00ff);
    return UINT32_C(0xff000000) | ((((old&m)*(16-n)+(ink&m)*n)>>4)&m)
           | ((((old&0xff00)*(16-n)+(ink&0xff00)*n)>>4)&0xff00);
}
static void rect(Canvas c,int x,int y,int w,int h,uint32_t color) {
    for (int j=0; j<h; j++) {
        uint32_t *row=c.base+(y+j)*c.pitch+x;
        for (int i=0; i<w; i++) row[i]=color;
    }
}

/* Compute coverage only in the rounded corners. All shapes have fixed bounds. */
static void slab(Canvas c,int x,int y,int w,int h,int r,uint32_t color) {
    rect(c,x,y+r,w,h-2*r,color);
    rect(c,x+r,y,w-2*r,r,color);
    rect(c,x+r,y+h-r,w-2*r,r,color);
    for (int j=0; j<r; ++j) {
        uint32_t *top=c.base+(y+j)*c.pitch+x, *bot=top+(h-1-2*j)*c.pitch;
        for (int i=0; i<r; ++i) {
            int a=(r-i)*8, b=(r-j)*8, n=0;
            for (int dx=1; dx<8; dx+=2)
                for (int dy=1; dy<8; dy+=2)
                    n+=(a-dx)*(a-dx)+(b-dy)*(b-dy)<=64*r*r;
            if (!n) continue;
            top[i]=blend(top[i],color,n);
            bot[i]=blend(bot[i],color,n);
            top[w-1-i]=blend(top[w-1-i],color,n);
            bot[w-1-i]=blend(bot[w-1-i],color,n);
        }
    }
}
static void dot(Canvas c,int x,int y,int r,uint32_t color) {
    slab(c,x-r,y-r,2*r,2*r,r,color);
}
static const Glyph *glyph(enum Face f,char ch) {
    return &glyphs[f][ch>=32 && ch<=126 ? ch-32 : '?'-32];
}
static int width(enum Face f,const char *s) {
    int w=0;
    for (; *s; ++s) w+=glyph(f,*s)->advance;
    return w;
}

/* Baseline anchored text. Only shrink exceptionally long lines. */
static void text(Canvas c,int x,int y,int maxw,enum Face f,uint32_t color,const char *s) {
    int w=width(f,s), pos=0, k=w>maxw ? maxw*1024/w : 1024;
    for (; *s; ++s) {
        const Glyph *g=glyph(f,*s);
        int x0=x+(pos+g->x)*k/1024, y0=y+g->y*k/1024;
        int gw=(g->w*k+512)/1024, gh=(g->h*k+512)/1024;
        for (int j=0; j<gh; j++) {
            int gy=k==1024 ? j : (2*j+1)*g->h/(2*gh);
            uint32_t *row=c.base+(y0+j)*c.pitch+x0;
            for (int i=0; i<gw; i++) {
                int gx=k==1024 ? i : (2*i+1)*g->w/(2*gw);
                int p=gy*g->w+gx;
                unsigned n=(masks[g->offset+(p>>1)]>>(4*(p&1)))&15;
                if (n) row[i]=n==15 ? color : blend(row[i],color,n+(n>=8));
            }
        }
        pos+=g->advance;
    }
}
static void center(Canvas c,int x,int y,int maxw,enum Face f,uint32_t color,const char *s) {
    int w=width(f,s);
    text(c,x-(w<maxw?w:maxw)/2,y,maxw,f,color,s);
}

static void controller(Canvas c,int x,int y,bool right,bool held) {
    uint32_t color=right ? coral : aqua;
    int stick=y+(right?98:48), pad=y+(right?48:98);
    slab(c,x-36,y,72,146,35,color);
    slab(c,right ? x-36 : x-6,y,42,146,7,color);
    dot(c,x,stick,17,bg);
    dot(c,x,stick,13,color);
    dot(c,x,stick,11,bg);
    for (int i=-1; i<=1; i+=2) {
        dot(c,x+i*14,pad,6,bg);
        dot(c,x,pad+i*14,6,bg);
    }
    int p=x+(right?-21:21);
    rect(c,p-7,y+13,14,4,bg);
    if (right) rect(c,p-2,y+8,4,14,bg);
    dot(c,p,y+128,6,bg);
    if (held) dot(c,p,y+128,3,paper);
}

static void side(Canvas c,int x,const char *state,const char *detail,bool right,bool held) {
    controller(c,x+74,163,right,held);
    text(c,x+149,193,280,BODY,soft,right?"Right Joy-Con":"Left Joy-Con");
    bool absent=!strcmp(state,"Unknown") || !strcmp(state,"Not listed");
    text(c,x+148,248,300,TITLE,absent?amber:paper,state);
    text(c,x+149,298,300,BODY,!strcmp(detail,"No game input")?amber:mint,detail);
    uint32_t accent=right ? coral : aqua;
    slab(c,x+459,210,78,52,16,held?accent:line);
    if (!held) slab(c,x+461,212,74,48,14,panel);
    center(c,x+498,246,60,LABEL,held?bg:soft,right?"R":"L");
}

static void setting(Canvas c,int x,const char *label,const char *state) {
    text(c,x,76,210,BODY,soft,label);
    int x2=x+width(BODY,label)+25;
    uint32_t color=!strcmp(state,"On")?mint:!strcmp(state,"Off")?amber:dim;
    dot(c,x2,67,6,color);
    text(c,x2+17,76,133,LABEL,paper,state);
}

static void button(Canvas c,Box b,bool enabled,const char *title,const char *key) {
    uint32_t fill=enabled?(b.action==PRIMARY?mint:panel):RGB(34,46,60);
    uint32_t ink=enabled?(b.action==PRIMARY?bg:paper):dim;
    slab(c,b.x,b.y,b.w,b.h,16,(b.action!=PRIMARY && enabled)?line:fill);
    slab(c,b.x+2,b.y+2,b.w-4,b.h-4,14,fill);
    int mid=b.x+b.w/2;
    if (key) {
        int k=mid-width(LABEL,title)/2-10;
        dot(c,k,b.y+44,19,ink);
        center(c,k,b.y+53,34,BODY,fill,key);
        mid+=25;
    }
    center(c,mid,b.y+54,b.w-(key?88:24),LABEL,ink,title);
}

#ifdef PAIR_LINK_ICON
static void pair_logo(Canvas c) {
    static const uint8_t rgba[] = {
        #embed "../assets/pair-link.rgba"
    };
    _Static_assert(sizeof rgba == 80*80*4, "Pair Link header must be 80x80 RGBA");
    const uint8_t *src=rgba;
    for (int y=0; y<80; ++y) {
        uint8_t *dst=(uint8_t *)(c.base+(26+y)*c.pitch+50);
        for (int x=0; x<80; ++x,src+=4,dst+=4) {
            int xedge=x<40?x:79-x, yedge=y<40?y:79-y;
            int dx=xedge<18?35-2*xedge:0, dy=yedge<18?35-2*yedge:0;
            int d2=dx*dx+dy*dy;
            if (d2>=37*37) continue;
            unsigned alpha=src[3];
            if (d2>35*35) alpha=alpha*(37*37-d2)/(37*37-35*35);
            for (int k=0; k<3; ++k)
                dst[k]=(src[k]*alpha + dst[k]*(255-alpha) + 127)/255;
        }
    }
}
#endif

void draw_screen(uint32_t *pixels,unsigned pitch,const Screen *s) {
    if (!pixels || pitch<1280 || !s) return;
    Canvas c={pixels,pitch};
    rect(c,0,0,1280,720,bg);
#ifdef PAIR_LINK_ICON
    pair_logo(c);
    text(c,150,80,440,TITLE,paper,s->title?s->title:"Pair Link");
    if (s->tile_button) {
        slab(c,366,34,214,64,16,line);
        slab(c,368,36,210,60,14,panel);
        center(c,473,76,196,LABEL,aqua,s->tile_button);
    }
#else
    slab(c,56,43,12,47,6,aqua);
    slab(c,75,43,12,47,6,coral);
    text(c,107,80,440,TITLE,paper,s->title?s->title:"Rail Trace");
#endif
    if (s->link_status) setting(c,654,"Link",s->link_status);
    else setting(c,616,"Rails",s->rail);
    setting(c,860,"Handheld input",s->handheld);

    slab(c,56,128,1168,216,24,panel);
    rect(c,639,166,2,140,line);
    side(c,56,s->left,s->left_detail,false,s->l_held);
    side(c,640,s->right,s->right_detail,true,s->r_held);

    text(c,56,421,s->seconds>0?866:1168,TITLE,s->warning?amber:paper,s->heading);
    if (s->seconds>0) {
        int sec=s->seconds>45?45:s->seconds;
        char buf[32];
        snprintf(buf,sizeof buf,"%s %d s",s->timer?s->timer:"Restores in",sec);
        text(c,1224-width(BODY,buf),410,268,BODY,amber,buf);
        rect(c,986,425,238,5,line);
        rect(c,986,425,238*sec/45,5,amber);
    }
    text(c,56,478,1168,BODY,paper,s->line1);
    text(c,56,522,1168,BODY,soft,s->line2);
    button(c,buttons[0],s->primary_enabled,s->primary,NULL);
    const char *secondary=s->secondary?s->secondary:"Restore";
    button(c,buttons[1],s->restore_enabled,secondary,
           !strcmp(secondary,"Stop link") || !s->restore_enabled?NULL:"X");
    button(c,buttons[2],true,s->exit_label?s->exit_label:"Save & Exit","+");
}
