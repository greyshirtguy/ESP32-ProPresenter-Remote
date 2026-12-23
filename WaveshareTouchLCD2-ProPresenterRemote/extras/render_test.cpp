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
}
