#include "../Profiles.h"
#include <cassert>
using namespace Setup;
int main() {
  Profiles p;
  Config home{"home","example1","192.168.1.12",50001};
  Config church{"church","example2","10.0.0.10",50200};
  p.put(home);
  p.put(church);
  assert(p.find("church")==0 && p.find("home")==1);
  assert(p.nextVisible(0,2)==1);
  assert(p.nextVisible(1,1)==0);
  assert(p.nextVisible(1,0)==1);
  Config changed{"home","example3","10.0.0.10",50200};
  p.restoreServer(changed);
  assert(!strcmp(changed.host,home.host) && changed.port==home.port);
  p.put(changed);
  assert(p.find("home")==0 && p.find("church")==1);
  assert(!strcmp(p.entries[1].host,church.host));
  assert(!strcmp(p.entries[0].password,"example3"));
  Config guest{"guest","","10.0.0.10",50200};
  p.restoreServer(guest);
  assert(!guest.host[0]);
  for(int i=0;i<10;i++) {
    guest.ssid[0]='a'+i;
    p.put(guest);
  }
  assert(p.find("home")==-1 && p.find("church")==-1);
}
