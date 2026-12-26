#pragma once
#include <Preferences.h>
#include <ESPmDNS.h>
#include <atomic>
#include "Profiles.h"

extern Arduino_GFX *gfx;
namespace Setup {
static Profiles profiles;
static Config candidate;
static std::atomic<int> current{0};
// Resume at the same venue after deep sleep without writing flash each wake.
RTC_DATA_ATTR static int lastConnected=0;
static const Config &saved() { return profiles.entries[current.load()]; }
static void load() {
  profiles.put(Config{WIFI_SSID,WIFI_PASSWORD,PRO_HOST,(uint16_t)atoi(PRO_PORT)});
  Preferences prefs;
  if (prefs.begin("ember",false)) {
    if (prefs.isKey("profiles") && prefs.getBytesLength("profiles")==sizeof(profiles)) {
      prefs.getBytes("profiles",&profiles,sizeof(profiles));
    } else if (prefs.isKey("config") && prefs.getBytesLength("config")==sizeof(Config)) {
      Config previous{};
      prefs.getBytes("config",&previous,sizeof(previous));
      profiles.put(previous);
    }
    prefs.end();
  }
  if(lastConnected>=0 && lastConnected<Profiles::limit && profiles.entries[lastConnected].ssid[0])
    current=lastConnected;
  WiFi.persistent(false);
  WiFi.setAutoReconnect(false);
}
// Called only by the command task while disconnected. Give the preferred
// network a direct attempt before scanning. Never roam off a working link.
static void retryNetwork() {
  WiFi.disconnect();
  delay(150);
  unsigned visible=0;
  int n=WiFi.scanNetworks(false,false);
  for(int i=0;i<n;i++) {
    int k=profiles.find(WiFi.SSID(i).c_str());
    if(k>=0 && (WiFi.encryptionType(i)==WIFI_AUTH_OPEN)==(!profiles.entries[k].password[0]))
      visible|=1u<<k;
  }
  WiFi.scanDelete();
  current=profiles.nextVisible(current.load(),visible);
}
enum Page { Closed, Networks, Servers, Name, Password, Endpoint, Confirm, Keypad, Playlist, Targets };
enum Job { Idle, Scan, Discover, Join, Verify, Jump, LoadList, TriggerItem, StartFocused, Finished };
static Page page=Closed;
static std::atomic<Job> job{Idle};
static std::atomic<bool> active{false};
struct Entry {
  String name, address;
  int value;
  bool open;
};
static Entry list[96];
static int count, first, keyboard;
static String input, message;
static bool showPassword, dirty;
static const char *keys[]={
  "abcdefghijklmnopqrstuvwxyz0123456789.-_ ",
  "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-_ ",
  "1234567890.:/@-_!#$%&*+?=()[]{};,'\"\\|~^",
  "1234567890.:/@-_<>\x60!#$%&*+?=()[]{};,'\"\\|"
};

static void request(Job j) {
  message="";
  dirty=true;
  active=true;
  job=j;
}
static void browse(bool wifi) {
  page=wifi?Networks:Servers;
  first=0;
  request(wifi?Scan:Discover);
}
static void edit(Page p,String value="") {
  page=p;
  keyboard=p==Endpoint?2:0;
  input=value;
  showPassword=false;
  message="";
}
static void exitMenu() {
  input="";
  candidate=Config{};
  page=Closed;
  active=false;
}
static void saveAndRestart() {
  static Profiles updated;
  updated=profiles;
  updated.put(candidate);
  Preferences prefs;
  if (!prefs.begin("ember",false) ||
      prefs.putBytes("profiles",&updated,sizeof(updated))!=sizeof(updated)) {
    message="Could not save settings";
    return;
  }
  if(prefs.isKey("config")) prefs.remove("config");
  prefs.end();
  lastConnected=0;
  Serial.println("[Setup] Saved. Restarting");
  ESP.restart();
}
static void scanWifi() {
  count=0;
  WiFi.mode(WIFI_STA);
  if (!WiFi.isConnected()) WiFi.disconnect();
  delay(150);
  int n=WiFi.scanNetworks(false,false);
  for(int i=0;i<n && count<48;i++) {
    String name=WiFi.SSID(i);
    if(!name.length()) continue;
    bool open=WiFi.encryptionType(i)==WIFI_AUTH_OPEN;
    int k=0;
    while(k<count && (list[k].name!=name || list[k].open!=open)) k++;
    if(k==count) list[count++]={name,"",WiFi.RSSI(i),open};
  }
  WiFi.scanDelete();
  Serial.printf("[Setup] Wi-Fi networks=%d\n",count);
  if(!count) message=n<0?"Scan failed. Try again":"No networks found";
}
static void discover() {
  count=0;
  if(!WiFi.isConnected()) { message="Connect Wi-Fi first"; return; }
  char id[32];
  snprintf(id,sizeof(id),"ember-%08x",(unsigned)ESP.getEfuseMac());
  if(!MDNS.begin(id)) { message="Bonjour unavailable"; return; }
  int n=MDNS.queryService("proapiv1ws","tcp");
  for(int i=0;i<n && count<48;i++) {
    IPAddress ip=MDNS.address(i);
    int port=MDNS.port(i);
    if(!port || !uint32_t(ip)) continue;
    String addr=ip.toString();
    int k=0;
    while(k<count && (list[k].address!=addr || list[k].value!=port)) k++;
    if(k==count) {
      String name=MDNS.instanceName(i);
      list[count++]={name.length()?name:MDNS.hostname(i),addr,port,false};
    }
  }
  MDNS.end();
  Serial.printf("[Setup] Bonjour servers=%d\n",count);
  if(!count) message="None found. Try manual";
}
static void join() {
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  delay(250);
  WiFi.begin(candidate.ssid,candidate.password);
  uint32_t start=millis();
  while(millis()-start<15000) {
    if(WiFi.isConnected() && WiFi.SSID()==candidate.ssid) {
      // A server address on another LAN may refer to a different machine.
      profiles.restoreServer(candidate);
      saveAndRestart();
      break;
    }
    delay(100);
  }
  WiFi.disconnect();
  if(saved().ssid[0]) WiFi.begin(saved().ssid,saved().password);
  if(!message.length()) message="Join failed. Check password";
}
static bool parseEndpoint(String value) {
  value.trim();
  int split=value.lastIndexOf(':');
  String host=split<0?value:value.substring(0,split);
  String port=split<0?String(50001):value.substring(split+1);
  if(!host.length() || host.length()>63 || !port.length() || port.length()>5) return false;
  for(char c:host) if(!isalnum((unsigned char)c) && c!='-' && c!='.') return false;
  for(char c:port) if(!isdigit((unsigned char)c)) return false;
  long n=port.toInt();
  if(n<1 || n>65535) return false;
  host.toCharArray(candidate.host,sizeof(candidate.host));
  candidate.port=n;
  return true;
}
static void button(int x,int y,int w,int h,const char *label,bool selected=false) {
  using namespace Ember;
  box(x,y,w,h,6,selected?orange:0x242122);
  int len=0;
  for(auto s=label;*s;s++) len+=width(font12,glyph(font12,*s));
  text(font12,x+(w-len)/2,y+h/2+4,label,selected?bg:white);
}
#include "Navigation.h"
#include "Targets.h"
// Only the HTTP task owns network operations. The UI hands off the candidate
// while a job is running and reads the result after the atomic Finished flag.
static void work() {
  Job j=job.load();
  if(j==Idle || j==Finished) return;
  if(j==LoadList || j==Jump || j==TriggerItem) navigationAction(j);
  if(j==StartFocused) startFocused();
  if(j==Scan) scanWifi();
  if(j==Discover) discover();
  if(j==Join) join();
  if(j==Verify) {
    int code=0;
    String body;
    String url=String("http://")+candidate.host+":"+candidate.port+"/v1/presentation/slide_index";
    bool valid=false;
    if(WiFi.isConnected() && httpGET_codeOnly(url,code,&body) && code==200) {
      JSONVar state=JSON.parse(body);
      if(JSON.typeof(state)=="object") {
        valid=state.hasOwnProperty("presentation_index");
        // With no presentation active, the slide response can be empty.
        if(!valid && httpGET_codeOnly(String("http://")+candidate.host+":"+candidate.port+"/version",code,&body) && code==200) {
          JSONVar version=JSON.parse(body);
          valid=JSON.typeof(version)=="object" && version.hasOwnProperty("api_version") &&
                version.hasOwnProperty("platform") && version.hasOwnProperty("name");
        }
      }
    }
    if(valid) saveAndRestart();
    else message="API unavailable. Check address";
  }
  job=Finished;
}
static void submit() {
  if(page==Name) {
    if(!input.length()) {message="Enter network name";return;}
    input.toCharArray(candidate.ssid,sizeof(candidate.ssid));
    edit(Password);
  } else if(page==Password) {
    if(input.length() && input.length()<8) {message="Use 8+ chars or blank for open";return;}
    input.toCharArray(candidate.password,sizeof(candidate.password));
    request(Join);
  } else if(page==Endpoint) {
    if(!parseEndpoint(input)) {message="Use host:port or IPv4:port";return;}
    request(Verify);
  }
}
static void tap(int x,int y) {
  if(job!=Idle || x>=240 || y>=320) return;
  dirty=true;
  if(page==Targets) {targetTap(x,y);return;}
  if(page==Keypad || page==Playlist) {navigationTap(x,y);return;}
  if(y<44 && x<65) {
    if(page==Networks || page==Servers) exitMenu();
    else {page=page==Endpoint?Servers:Networks;input="";message="";}
    return;
  }
  if(page==Networks || page==Servers) {
    bool wifi=page==Networks;
    if(y>=270) {
      if(x<112) browse(wifi);
      else { candidate=saved(); edit(wifi?Name:Endpoint); }
    } else if(y>=224) {
      if(x<100 && first>=4) first-=4;
      if(x>=140 && first+4<count) first+=4;
    } else if(y>=48) {
      int i=first+(y-48)/44;
      if(i>=count) return;
      candidate=saved();
      if(wifi) {
        list[i].name.toCharArray(candidate.ssid,sizeof(candidate.ssid));
        candidate.password[0]=0;
        edit(list[i].open?Confirm:Password);
      } else edit(Endpoint,list[i].address+":"+list[i].value);
    }
  } else if(page==Confirm) {
    if(y>=200 && y<260) request(Join);
  } else if(page==Password && y<48 && x>175) showPassword=!showPassword;
  else if(y>=100 && y<280) {
    int i=(y-100)/36*8+x/30;
    unsigned limit=page==Name?32:page==Password?64:69;
    if(i<(int)strlen(keys[keyboard]) && input.length()<limit) input+=keys[keyboard][i];
    message="";
  } else if(y>=280) {
    if(x<60) keyboard=(keyboard+1)%4;
    else if(x<120) {if(input.length())input.remove(input.length()-1);}
    else if(x<178) input="";
    else submit();
  }
}
static void render(int y,Job j) {
  using namespace Ember;
  top=y;
  for(auto &px:pixels) px=pack(bg);
  bool wifi=page==Networks;
  if(j!=Idle) {
    if(j==StartFocused) {text(font15,-1,150,"Checking focus...",orange);return;}
    if(j==LoadList || j==Jump || j==TriggerItem) {
      text(font15,-1,148,j==LoadList?"Loading playlist...":j==Jump?"Jumping...":"Triggering item...",orange);
      return;
    }
    text(font15,-1,148,j==Scan?"Scanning Wi-Fi...":j==Discover?"Finding ProPresenter...":
         j==Join?"Joining Wi-Fi...":"Checking API...",orange);
    text(font12,-1,178,j==Join || j==Verify?"Restarts on success":"Looking on this network",dim);
    return;
  }
  if(page==Targets) {targetScreen();return;}
  if(page==Keypad || page==Playlist) {navigationScreen();return;}
  button(5,5,55,34,"< Back");
  text(font15,68,27,wifi?"Wi-Fi":page==Servers?"ProPresenter":page==Password?"Password":
       page==Name?"Network name":page==Confirm?"Open network":"Server address",orange);
  if(wifi || page==Servers) {
    if(!count) text(font12,-1,130,message.c_str(),dim);
    for(int k=0;k<4 && first+k<count;k++) {
      const auto &e=list[first+k];
      int row=48+44*k;
      box(6,row,228,41,7,0x201d1b);
      text(font15,14,row+17,e.name.c_str(),white);
      char buf[64];
      if(wifi) snprintf(buf,sizeof(buf),"%s    %d dBm",e.open?"Open":"Secured",e.value);
      else snprintf(buf,sizeof(buf),"%s:%d",e.address.c_str(),e.value);
      text(font12,14,row+34,buf,dim);
    }
    if(first) button(6,227,70,36,"Prev");
    if(first+4<count) button(164,227,70,36,"Next");
    char s[24];snprintf(s,sizeof(s),"%d / %d",count?1+first/4:0,(count+3)/4);
    text(font12,-1,250,s,dim);
    button(6,272,100,42,"Rescan");
    button(114,272,120,42,wifi?"Other Wi-Fi":"Manual",true);
  } else if(page==Confirm) {
    text(font15,8,117,candidate.ssid,white);
    text(font12,-1,160,message.length()?message.c_str():"Join without a password?",dim);
    button(18,200,204,56,"Join",true);
  } else {
    if(page==Password) button(182,5,53,34,showPassword?"Hide":"Show");
    char line[72];
    input.toCharArray(line,sizeof(line));
    if(page==Password && !showPassword) memset(line,'*',strlen(line));
    char *start=line;
    while(titleLength(start)>218) start++;
    text(font15,10,65,*start?start:"_",white);
    text(font12,9,88,message.length()?message.c_str():page==Password?candidate.ssid:
        page==Name?"SSID (case sensitive)":"Host or IPv4 : port (default 50001)",message.length()?red:dim);
    for(int i=0;i<40 && keys[keyboard][i];i++) {
      char key[]={keys[keyboard][i],0};
      button(i%8*30+1,100+i/8*36,28,34,key[0]==' '?"sp":key);
    }
    button(2,282,56,36,keyboard==0?"ABC":keyboard==1?"123":keyboard==2?"#+=":"abc");
    button(62,282,56,36,"Del");
    button(122,282,54,36,"Clear");
    button(180,282,58,36,page==Name?"Next":page==Password?"Join":"Test",true);
  }
}
static void draw() {
  Job j=job.load();
  if(j==Finished) {
    job=Idle;
    if(completed) {completed=false;exitMenu();return;}
    j=Idle;dirty=true;
  }
  if(!dirty) return;
  dirty=false;
  for(int y=0;y<320;y+=Ember::Rows) {
    render(y,j);
    gfx->draw16bitRGBBitmap(0,y,Ember::pixels,240,Ember::Rows);
  }
}
} // namespace Setup
