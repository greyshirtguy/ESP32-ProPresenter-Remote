#pragma once
#include <stdint.h>
#include <string.h>

namespace Setup {
struct Config {
  char ssid[33], password[65], host[64];
  uint16_t port;
};
struct Profiles {
  static constexpr int limit=8;
  Config entries[limit]{};
  int find(const char *ssid) const {
    if (*ssid) for(int i=0;i<limit;i++)
      if(!strcmp(entries[i].ssid,ssid)) return i;
    return -1;
  }
  // Move the most recently saved profile to the front. No network inherits
  // another SSID's host when joining for the first time.
  void put(Config value) {
    if(!value.ssid[0]) return;
    int index=find(value.ssid);
    if(index<0) index=limit-1;
    for(int i=index;i>0;i--) entries[i]=entries[i-1];
    entries[0]=value;
  }
  void restoreServer(Config &value) const {
    int i=find(value.ssid);
    if(i<0) { value.host[0]=0; value.port=50001; }
    else {
      memcpy(value.host,entries[i].host,sizeof(value.host));
      value.port=entries[i].port;
    }
  }
  int nextVisible(int current, unsigned mask) const {
    for(int step=1;step<limit;step++) {
      int i=(current+step)%limit;
      if(entries[i].ssid[0] && (mask & (1u<<i))) return i;
    }
    return current;
  }
};
}
