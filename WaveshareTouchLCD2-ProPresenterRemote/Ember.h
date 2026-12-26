#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "EmberFonts.h"

namespace Ember {
enum Link { Joining, Connecting, Online, Offline };
struct Model {
  Link link = Joining;
  bool details = false;
  char title[192] = "";
  char activeName[192] = "";
  int titleOffset = 0, activeOffset = 0;
  bool followFocus = false;
  int slide = -1, total = 0, signal = 0, battery = -1;
  char volts[16] = "-- V", network[40] = "", address[48] = "", server[48] = "", notice[40] = "";
};

// Composite complete strips before touching the LCD. A 240 x 320 framebuffer
// would take 150 KiB on this board with PSRAM disabled.
constexpr int W = 240, H = 320, Rows = 16;
constexpr int headerHeight = 48;
// Allow finger padding around the Remote label and the two status icons.
constexpr bool isHeaderItem(int x, int y) {
  return y>=0 && y<headerHeight && x>=0 && x<W && (x<120 || x>=152);
}
static uint16_t pixels[W*Rows];
static int top;
using Color = uint32_t;
constexpr Color bg=0x0a0909, orange=0xff862b, white=0xfff6f0, dim=0xbfb5ae, red=0xff6255;
static uint16_t pack(Color c) {
  return ((c>>8)&0xf800) | ((c>>5)&0x7e0) | ((c>>3)&31);
}
static Color blend(Color a, Color b, int n) {
  return ((((a&0xff00ff)*(256-n)+(b&0xff00ff)*n)>>8)&0xff00ff)
       | ((((a&0xff00)*(256-n)+(b&0xff00)*n)>>8)&0xff00);
}
static void pixel(int x,int y,Color c,int alpha=15) {
  if ((unsigned)x>=W || (unsigned)(y-top)>=Rows || !alpha) return;
  auto &dst=pixels[(y-top)*W+x];
  if (alpha<15) {
    Color prev=((dst&0xf800)<<8)|((dst&0x7e0)<<5)|((dst&31)<<3);
    c=blend(prev,c,alpha*17);
  }
  dst=pack(c);
}
static void box(int x,int y,int w,int h,int r,Color c) {
  if (y>=top+Rows || y+h<=top) return;
  for (int j=0;j<h;j++) {
    if ((unsigned)(y+j-top)>=Rows) continue;
    int dy=j<r?r-1-j:j>=h-r?j-h+r:0;
    int edge=0;
    while (edge<r && (r-edge)*(r-edge)+dy*dy>r*r) edge++;
    for (int i=edge;i<w-edge;i++) pixel(x+i,y+j,c);
  }
}
static int glyph(const Face &f,char ch) {
  return (ch<f.first || ch>f.last)?0:ch-f.first;
}
static int width(const Face &f,int k) { return (f.offset[k+1]-f.offset[k])/f.height; }
static void text(const Face &f,int x,int base,const char *s,Color c,int spacing=0,bool gradient=false,int margin=0,int left=0) {
  int y=base-f.above;
  if (y>=top+Rows || y+f.height<=top) return;
  if (x<0 && !margin) {
    int len=-spacing;
    for (auto p=s;*p;p++) len+=width(f,glyph(f,*p))+spacing;
    x=(W-len)/2;
  }
  if(!left) left=margin;
  for (;*s && x<W;s++) {
    int k=glyph(f,*s),w=width(f,k);
    if (x+w<=left) { x+=w+spacing; continue; }
    for (int j=0;j<Rows;j++) {
      int row=top+j-y;
      if ((unsigned)row>=(unsigned)f.height) continue;
      Color ink=gradient?blend(0xfffaf6,0xffdec2,row*256/f.height):c;
      int offset=f.offset[k]+row*w;
      for(int i=0;i<w;i++) {
        if (x+i<left || x+i>=W-margin) continue;
        int pos=offset+i, a=f.alpha[pos/2];
        pixel(x+i,top+j,ink,(pos&1)?a&15:a>>4);
      }
    }
    x+=w+spacing;
  }
}
static void wifi(int x,int y,int bars,Color c) {
  for(int j=0;j<13;j++) for(int i=-9;i<=9;i++) {
    int r=i*i+j*j;
    if (r<=2) pixel(x+i,y-j,c);
    if (j<abs(i)) continue;
    int level=r>=110 && r<=150?3:r>=43 && r<=71?2:r>=10 && r<=24?1:0;
    if (level) pixel(x+i,y-j,level<=bars?c:0x554e4a);
  }
}
static void battery(int x,int y,int pct,Color c) {
  box(x,y,21,12,3,c); box(x+1,y+1,19,10,2,bg); box(x+22,y+3,2,6,1,c);
  if(pct>=0) box(x+3,y+3,1+14*pct/100,6,1,pct<15?red:c);
}
static void header(const Model &m) {
  // Two opposing orange panels in the compact header.
  for(int j=-10;j<=10;j++) {
    Color c=blend(0xff6c1b,0xffa235,(j+10)*12);
    int d=abs(j);
    if(d<=8) box(15,24+j,d==8?3:6,1,0,c);
    int start=d<5?31:d==5?29:d<8?23:23+(d-7)*4;
    box(start,24+j,37-start,1,0,c);
  }
  text(font15,46,29,"Remote",white);
  Color c=m.details?orange:white;
  wifi(179,29,m.signal,m.link==Joining?dim:c);
  battery(200,18,m.battery,c);
}
static void details(const Model &m) {
  box(8,47,224,232,16,0x101010);
  box(8,47,224,38,14,orange); box(8,66,224,19,0,orange);
  text(font12,22,71,"CONNECTION",bg,1);
  char s[32];
  if(m.link==Online && m.slide>0) {
    snprintf(s,sizeof(s),"SLIDE %d",m.slide);
    text(font12,150,71,s,bg);
  }
  for(int j=0;j<3;j++) {
    box(16,93+60*j,208,55,10,0x1b1a19);
    box(25,106+60*j,30,30,15,0x392517);
  }
  wifi(40,126,m.signal,orange);
  text(font12,63,116,m.network,white);
  text(font12,63,134,m.address,dim);
  box(30,174,20,13,2,orange); box(32,176,16,9,1,bg); box(36,189,8,2,1,orange);
  text(font12,63,176,m.server,white);
  text(font12,63,194,m.link==Online?"ProPresenter connected":
       m.link==Offline?"ProPresenter offline":"Connecting...",m.link==Offline?red:orange);
  battery(28,235,m.battery,orange);
  text(font15,63,239,m.volts,white);
  if(m.battery>=0) {
    snprintf(s,sizeof(s),"~%d%%",m.battery);
    text(font12,170,238,s,dim);
    box(63,250,146,5,2,0x383533);
    box(63,250,146*m.battery/100,5,2,orange);
  }
  text(font12,-1,304,"Tap Wi-Fi or server to change",dim);
  text(font15,212,125,">",orange);
  text(font15,212,185,">",orange);
}
static void connection(const Model &m) {
  bool down=m.link==Offline;
  Color c=down?red:orange;
  box(9,52,222,218,18,0x302c2a); box(11,54,218,214,16,0x11100f);
  for(int y=65;y<255;y++) {
    if ((unsigned)(y-top)>=Rows) continue;
    for(int x=16+y%10;x<224;x+=10) pixel(x,y,0x1b1918);
  }
  box(94,95,52,52,26,c); box(96,97,48,48,24,0x171312);
  text(font22,-1,129,down?"!":"...",c);
  text(font15,-1,182,down?"ProPresenter offline":m.link==Joining?"Joining Wi-Fi":"Connecting...",white);
  text(font12,-1,204,down?"Wi-Fi connected   /   Retrying":m.link==Joining?"Waiting for network":"Waiting for ProPresenter",dim);
  if(down && m.slide>0) {
    char s[32]; snprintf(s,sizeof(s),"Last seen: %d",m.slide);
    text(font12,-1,242,s,dim);
  }
}
constexpr int titleMargin=10, titleLeft=91, titleWidth=W-titleLeft-titleMargin;
static int titleLength(const char *s) {
  int length=0;
  for (;*s;s++) length+=width(font15,glyph(font15,*s));
  return length;
}
// Pause at both ends. Position depends on elapsed time, not poll frequency.
static int scrollOffset(int length,uint32_t elapsed) {
  int travel=length-titleWidth;
  if (travel<=0) return 0;
  int phase=elapsed%(2400+travel*40);
  if (phase<1200) return 0;
  int x=(phase-1200)/40;
  return x<travel?x:travel;
}
constexpr Color focusBlue=0x69caff;
static void targetRow(int y,bool focused,bool selected,const char *name,int offset) {
  if(top+Rows<=y || top>=y+28) return;
  Color accent=focused?focusBlue:orange;
  Color ink=selected?bg:dim;
  box(9,y,74,28,9,selected?accent:0x252323);
  text(font12,focused?23:21,y+18,focused?"FOCUS":"ACTIVE",ink);
  if(selected) {
    for(int i=0;i<5;i++) box(72+i,y+10+i,1,9-2*i,0,ink);
  }
  text(font15,titleLeft-offset,y+19,name,selected?white:dim,0,false,titleMargin,titleLeft);
}
static void mainScreen(const Model &m) {
  targetRow(50,false,!m.followFocus,m.activeName[0]?m.activeName:"No active cue",m.activeOffset);
  char s[32];
  if(m.slide>0) {
    snprintf(s,sizeof(s),"%d",m.slide);
    const Face &f=m.slide<100?font152:m.slide<1000?font118:font86;
    text(f,-1,146+f.above-f.height/2,s,white,-4,true);
  } else text(font22,-1,154,"No slide",dim);
  if(m.total>0 && m.slide>0 && m.slide<=m.total) {
    snprintf(s,sizeof(s),"of %d",m.total);
    text(font22,-1,239,s,0xffebd8);
    box(22,259,196,7,3,0x40342d);
    int end=(196*m.slide+m.total-1)/m.total;
    for(int x=0;x<end;x++) {
      int inset=(x==0||x==end-1)?2:(x==1||x==end-2)?1:0;
      box(22+x,259+inset,1,7-2*inset,0,blend(0xff6418,0xffab48,x*256/end));
    }
  }
  targetRow(282,true,m.followFocus,m.notice[0]?"":m.title[0]?m.title:"No focus",m.titleOffset);
  if(m.notice[0]) text(font12,titleLeft,300,m.notice,orange);
}
static void compose(const Model &m,int y) {
  top=y;
  bool glow=!m.details && m.link==Online;
  for(int j=0;j<Rows;j++) for(int x=0;x<W;x++) {
    int dx=x-120,dy=y+j-151;
    int k=256-(dx*dx+dy*dy)/90;
    // Ordered dithering softens contour bands in the dark RGB565 glow.
    static constexpr uint8_t noise[4][4]={{0,4,1,5},{6,2,7,3},{1,5,0,4},{7,3,6,2}};
    Color color=glow && k>0?blend(bg,0x49250e,k*k/256):bg;
    int d=noise[j&3][x&3];
    pixels[j*W+x]=pack(color+(d<<16)+((d/2)<<8)+d);
  }
  if(y<headerHeight) header(m);
  if(m.details) details(m);
  else if(m.link==Online) mainScreen(m);
  else connection(m);
}
} // namespace Ember
