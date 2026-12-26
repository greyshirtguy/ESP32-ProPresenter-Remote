// Host check: c++ -std=c++17 extras/render_test.cpp -o /tmp/ember-test && /tmp/ember-test
#include "../Ember.h"
#include <cassert>
#include <array>
using namespace Ember;
using Frame = std::array<uint16_t, W*H>;

static Frame render(Model m) {
  Frame frame;
  for(int y=0;y<H;y+=Rows) {
    compose(m,y);
    memcpy(frame.data()+y*W,pixels,sizeof pixels);
  }
  return frame;
}

int main() {
  assert(isHeaderItem(22,24) && isHeaderItem(84,24));
  assert(isHeaderItem(179,24) && isHeaderItem(212,24));
  assert(!isHeaderItem(135,24));
  assert(isHeaderItem(160,47) && !isHeaderItem(160,48));
  assert(!isHeaderItem(240,24) && !isHeaderItem(10,-1));
  for(int y=48;y<H;y++) for(int x=0;x<W;x++) assert(!isHeaderItem(x,y));
  Model m;
  m.link=Online;
  m.total=40;
  m.slide=24;
  auto before=render(m);
  m.slide++;
  auto after=render(m);
  assert(before!=after);
  for(int row=0;row<H;row++) {
    if((row>=80 && row<208) || (row>=256 && row<272)) continue;
    assert(!memcmp(before.data()+row*W,after.data()+row*W,W*sizeof(uint16_t)));
  }
  // Orange fill ends at 25/40 of the 196-pixel track.
  assert(after[262*W+143]!=pack(0x40342d));
  assert(after[262*W+146]==pack(0x40342d));
  m.link=Offline;
  auto lost=render(m);
  m.total=0;
  assert(render(m)==lost);
  m.link=Online;
  assert(render(m)!=after);
  m.slide=-1;
  auto empty=render(m);
  m.total=40;
  assert(render(m)==empty);
  m.slide=128;
  m.total=150;
  m.details=true;
  auto panel=render(m);
  m.details=false;
  assert(render(m)!=panel);

  auto blank=render(m);
  strcpy(m.title,"Sunday Service");
  assert(scrollOffset(titleLength(m.title),5000)==0);
  assert(render(m)!=blank);
  strcpy(m.title,"Sunday Service - Morning Worship and Announcements");
  int length=titleLength(m.title), travel=length-titleWidth;
  assert(travel>0 && scrollOffset(length,1199)==0);
  assert(scrollOffset(length,1240)==1);
  assert(scrollOffset(length,1200+40*travel)==travel);
  assert(scrollOffset(length,2400+40*travel)==0);
  auto start=render(m);
  m.titleOffset=travel;
  auto end=render(m);
  assert(start!=end);
  for(int y=0;y<H;y++) for(int x=0;x<W;x++) {
    if (y>=288 && y<304 && x>=titleLeft && x<W-titleMargin) continue;
    assert(start[y*W+x]==blank[y*W+x] && end[y*W+x]==blank[y*W+x]);
  }

  // A mode switch changes only the two title rows, never the active slide.
  strcpy(m.activeName,"Active song");
  auto active=render(m);
  m.followFocus=true;
  auto focus=render(m);
  assert(active!=focus);
  for(int y=0;y<H;y++) for(int x=0;x<W;x++) {
    if((y>=50 && y<78) || (y>=282 && y<310)) continue;
    assert(active[y*W+x]==focus[y*W+x]);
  }
  strcpy(m.notice,"CLEAR OK");
  auto notice=render(m);
  assert(notice[294*W+16]==pack(focusBlue));
}
