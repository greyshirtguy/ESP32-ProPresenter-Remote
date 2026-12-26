#pragma once
// Included inside Setup. A mode change never sends a ProPresenter command.
static std::atomic<bool> followFocus{false};
static String targetId, targetName, outputName;
static void openTargets(const Ember::Model &m,const char *uuid) {
  targetId=uuid;
  targetName=m.title;
  outputName=m.activeName;
  message="";
  page=Targets;
  dirty=true;
  active=true;
}
static void targetTap(int x,int y) {
  if(y<44 && x<65) {exitMenu();return;}
  if(x<9 || x>=231) return;
  if(y>=50 && y<118) {
    followFocus=false;
    exitMenu();
  } else if(y>=126 && y<194 && uuidOK(targetId)) {
    followFocus=true;
    exitMenu();
  } else if(y>=254 && y<309 && !message.length() && uuidOK(targetId)) {
    request(StartFocused);
  }
}
static void startFocused() {
  JSONVar focus;
  if(!uuidOK(targetId) || !getJson("/v1/presentation/focused",focus) ||
     stringField(focus["uuid"])!=targetId) {
    message="Focus changed. Reopen.";
    targetId="";
    return;
  }
  int code=0;
  if(httpGET_codeOnly(baseUrl()+"/v1/presentation/focused/trigger",code) && code==204)
    completed=true;
  else message="Check ProPresenter";
}
static void targetScreen() {
  using namespace Ember;
  button(5,5,55,34,"< Back");
  text(font15,74,27,"Next / Previous",white);
  bool follow=followFocus.load();
  for(int i=0;i<2;i++) {
    int y=50+i*76;
    Color c=i?focusBlue:orange;
    bool selected=follow==bool(i);
    box(9,y,222,68,11,selected?c:0x242223);
    Color fg=selected?bg:white;
    text(font15,21,y+26,i?"Follow focus":"Stay active",fg);
    if(selected) text(font12,162,y+25,"IN USE",fg);
    const String &name=i?targetName:outputName;
    text(font12,21,y+49,name.length()?name.c_str():(i?"No selection":"No active cue"),selected?bg:dim,0,false,18);
  }
  text(font12,-1,216,"Follow focus tracks the Mac",dim);
  text(font12,-1,232,"even when selection changes.",dim);
  if(message.length()) text(font12,-1,281,message.c_str(),red);
  else if(uuidOK(targetId)) {
    button(9,254,222,55,"Start focused from slide 1",false);
    box(19,272,3,19,1,focusBlue);
  } else text(font12,-1,282,"Select a presentation in Pro",dim);
}
