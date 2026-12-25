#pragma once
// Included inside Setup. Jobs run on the command task, drawing on the UI task.
static String activeId, playlistName, playlistId, focusedItem, liveItem;
static int slideLimit, chosen;
static bool completed;
static bool uuidOK(const String &s) {
  if(s.length()!=36) return false;
  for(int i=0;i<36;i++) {
    if(i==8 || i==13 || i==18 || i==23) { if(s[i]!='-') return false; }
    else if(!isxdigit((unsigned char)s[i])) return false;
  }
  return true;
}
static String stringField(JSONVar v) {
  return JSON.typeof(v)=="string"?String((const char*)v):String();
}
static bool getJson(const String &path,JSONVar &out) {
  int code=0;
  String body;
  if(!httpGET_codeOnly(baseUrl()+path,code,&body) || code!=200) return false;
  out=JSON.parse(body);
  return JSON.typeof(out)=="object";
}
// ProPresenter 21.4 can have an active playlist item while the operator
// is viewing a library. Only the presentation destination drives this remote.
struct PlaylistContext {
  String active, item, focused, selection;
};
static bool playlistContext(PlaylistContext &ctx) {
  JSONVar active,focus;
  if(!getJson("/v1/playlist/active",active)) return false;
  JSONVar main=active["presentation"];
  if(JSON.typeof(main)=="object") {
    ctx.item=stringField(main["item"]["uuid"]);
    if(uuidOK(ctx.item)) ctx.active=stringField(main["playlist"]["uuid"]);
  }
  if(getJson("/v1/playlist/focused",focus)) {
    ctx.focused=stringField(focus["playlist"]["uuid"]);
    ctx.selection=stringField(focus["item"]["uuid"]);
  }
  return true;
}
static bool focusActivePlaylist(const String &playlist,const String &item) {
  int code=0;
  if(!httpGET_codeOnly(baseUrl()+"/v1/playlist/active/presentation/focus",code) || code!=204)
    return false;
  // 21.4 acknowledges before its UI has necessarily moved. Retry reads only.
  for(int i=0;i<3;i++) {
    delay(75);
    JSONVar focus;
    if(!getJson("/v1/playlist/focused",focus)) return false;
    if(stringField(focus["playlist"]["uuid"])==playlist &&
       stringField(focus["item"]["uuid"])==item) return true;
  }
  return false;
}
static bool prepareBrowse() {
  PlaylistContext ctx;
  if(!playlistContext(ctx)) return false;
  if(!uuidOK(ctx.active)) return uuidOK(ctx.focused);
  if(ctx.active==ctx.focused && uuidOK(ctx.selection)) return true;
  return focusActivePlaylist(ctx.active,ctx.item);
}
static void loadPlaylist() {
  count=first=0;
  chosen=-1;
  playlistName="";
  playlistId="";
  {
    PlaylistContext ctx;
    if(!playlistContext(ctx)) {message="Cannot check playlist";return;}
    playlistId=uuidOK(ctx.active)?ctx.active:ctx.focused;
    if(!uuidOK(playlistId)) {message="Select a playlist in Pro";return;}
    focusedItem=ctx.focused==playlistId?ctx.selection:String();
    liveItem=ctx.item;
  }
  JSONVar playlist;
  if(!uuidOK(playlistId) || !getJson("/v1/playlist/"+playlistId,playlist) ||
     JSON.typeof(playlist["items"])!="array") { message="Playlist unavailable"; return; }
  playlistName=stringField(playlist["id"]["name"]);
  JSONVar items=playlist["items"];
  int n=items.length();
  for(int i=0;i<n;i++) {
    JSONVar item=items[i];
    if(stringField(item["type"])!="presentation" || (bool)item["is_hidden"]) continue;
    // Keep the original zero-based position including headers and hidden rows.
    // The playlist entry UUID distinguishes repeated uses of a presentation.
    String uuid=stringField(item["id"]["uuid"]);
    if(!uuidOK(uuid)) continue;
    if(count>=int(sizeof(list)/sizeof(list[0]))) {message="First 96 presentations";break;}
    bool currentItem=uuid==focusedItem;
    if(currentItem || (!uuidOK(focusedItem) && uuid==liveItem)) first=(count/5)*5;
    list[count++]={stringField(item["id"]["name"]),uuid,i,currentItem};
  }
  if(!count) message="No presentations";
  Serial.printf("[Setup] Playlist presentations=%d\n",count);
}
static void navigationAction(Job j) {
  String path;
  if(j==LoadList) {loadPlaylist(); return;}
  if(j==Jump) {
    JSONVar state;
    int target=input.toInt();
    if(!getJson("/v1/presentation/slide_index",state)) {message="Check connection";return;}
    JSONVar pi=state["presentation_index"];
    if(!uuidOK(activeId) || activeId!=stringField(pi["presentation_id"]["uuid"]) ||
       target<1 || target>(int)pi["total_cues"]) { message="Slides changed. Reopen."; return; }
    path="/v1/presentation/active/"+String(target-1)+"/trigger";
  } else {
    if(j!=TriggerItem || chosen<0 || chosen>=count || !uuidOK(playlistId)) {
      message="Select an item"; return;
    }
    const Entry &selected=list[chosen];
    const int index=selected.value;
    String route="/v1/playlist/"+playlistId;
    JSONVar playlist;
    if(!getJson(route,playlist) || JSON.typeof(playlist["items"])!="array") {
      message="Cannot check playlist"; return;
    }
    JSONVar items=playlist["items"];
    if(index<0 || index>=items.length() ||
       stringField(items[index]["id"]["uuid"])!=selected.address ||
       stringField(items[index]["type"])!="presentation" || (bool)items[index]["is_hidden"]) {
      message="Playlist changed. Reopen."; return;
    }
    path=route+"/"+String(index)+"/trigger";
  }
  int code=0;
  if(!httpGET_codeOnly(baseUrl()+path,code) || code!=204) {
    message="Failed. Check ProPresenter";
    return;
  }
  // Never retry a trigger. An explicit playlist trigger can leave the old
  // selection in the UI, even when the new item is already on screen.
  if(j==TriggerItem) {
    delay(300);
    JSONVar active;
    if(!getJson("/v1/playlist/active",active) ||
       stringField(active["presentation"]["playlist"]["uuid"])!=playlistId ||
       stringField(active["presentation"]["item"]["uuid"])!=list[chosen].address ||
       !focusActivePlaylist(playlistId,list[chosen].address)) {
      chosen=-1;
      message="Sent. Check focus in Pro";
      return;
    }
  }
  completed=true;
}
static void openJump(int total,const char *uuid) {
  activeId=uuid;
  slideLimit=total;
  input=message="";
  page=Keypad;
  dirty=true;
  active=true;
}
static void openList() {
  page=Playlist;
  request(LoadList);
}
static void navigationTap(int x,int y) {
  if(y<44 && x<65) {exitMenu();return;}
  if(page==Keypad) {
    if(y>=96 && y<264) {
      int k=(y-96)/42*3+x/80;
      if(k==9) input="";
      else if(k==11) {if(input.length()) input.remove(input.length()-1);}
      else if(input.length()<4 && (k!=10 || input.length())) input+=char('0'+(k==10?0:k+1));
      message="";
    } else if(y>=270 && x>=8 && x<232) {
      if(input.toInt()>=1 && input.toInt()<=slideLimit) request(Jump);
      else message="Enter a valid slide";
    }
  } else if(y>=66 && y<266) {
    int idx=first+(y-66)/40;
    if(idx<count) {chosen=idx;message="";}
  } else if(y>=272) {
    if(x<66 && first>=5) {first-=5;chosen=-1;}
    else if(x>=174 && first+5<count) {first+=5;chosen=-1;}
    else if(x>=70 && x<170 && chosen>=0) request(TriggerItem);
  }
}
static void navigationScreen() {
  using namespace Ember;
  button(5,5,55,34,"< Back");
  if(page==Keypad) {
    text(font15,75,27,"Jump to slide",orange);
    char buf[48];
    snprintf(buf,sizeof(buf),"%s  /  %d",input.length()?input.c_str():"_",slideLimit);
    text(font22,-1,68,buf,white);
    text(font12,-1,88,message.length()?message.c_str():"Active presentation",message.length()?red:dim);
    const char *labels[]={"1","2","3","4","5","6","7","8","9","Clear","0","Del"};
    for(int k=0;k<12;k++) button(k%3*80+4,96+k/3*42,72,38,labels[k]);
    button(8,270,224,44,"Go",input.toInt()>0 && input.toInt()<=slideLimit);
  } else {
    text(font15,74,27,"Playlist",orange);
    text(font12,9,56,message.length()?message.c_str():playlistName.c_str(),message.length()?red:dim);
    for(int i=0;i<5 && first+i<count;i++) {
      auto &e=list[first+i];
      int row=66+40*i;
      bool selected=first+i==chosen;
      box(6,row,228,37,7,selected?0x623211:0x201d1b);
      char number[12];
      snprintf(number,sizeof(number),"%d",e.value+1);
      text(font12,12,row+23,number,e.open?orange:dim);
      if(e.address==liveItem) box(225,row+14,8,8,4,0x65df98);
      if(e.open) box(6,row+5,3,27,1,orange);
      text(font15,43,row+23,e.name.c_str(),white,0,false,20);
    }
    if(first) button(4,272,60,42,"Prev");
    if(count>first+5) button(176,272,60,42,"Next");
    button(70,272,100,42,"Trigger",chosen>=0);
  }
}
