/**
 * Waveshare ESP32-S3 Touch LCD-2 — ProPresenter Remote (M5Stick-style Tasks/Queues)
 */

#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <Arduino_JSON.h>

#include <Arduino_GFX_Library.h>
#include "bsp_cst816.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#define WIFI_SSID ""
#define WIFI_PASSWORD ""
#define PRO_HOST ""
#define PRO_PORT "50001"
#endif

#include "Ember.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

#include "esp_sleep.h"
#include "driver/gpio.h"
#include "driver/rtc_io.h"

// ===================== BUTTON PINS =====================
#define PIN_BTN_NEXT         2
#define PIN_BTN_PREV         6
#define PIN_BTN_CLEAR_SLIDE  18
#define PIN_BTN_CLEAR_ALL    21
#define PIN_BTN_FOCUS_PREV   7
#define PIN_BTN_FOCUS_NEXT   14

// ===================== LCD / TOUCH PINS =====================
#define EXAMPLE_PIN_NUM_LCD_SCLK 39
#define EXAMPLE_PIN_NUM_LCD_MOSI 38
#define EXAMPLE_PIN_NUM_LCD_MISO 40
#define EXAMPLE_PIN_NUM_LCD_DC   42
#define EXAMPLE_PIN_NUM_LCD_RST  -1
#define EXAMPLE_PIN_NUM_LCD_CS   45
#define EXAMPLE_PIN_NUM_LCD_BL   1

#define EXAMPLE_PIN_NUM_TP_SDA   48
#define EXAMPLE_PIN_NUM_TP_SCL   47

#define LCD_W 240
#define LCD_H 320

#define LEDC_FREQ         5000
#define LEDC_TIMER_10_BIT 10
static const int kBacklightOn  = (1 << LEDC_TIMER_10_BIT) * 80 / 100;
static const int kBacklightOff = 0;

// ===================== BATTERY =====================
#define EXAMPLE_PIN_NUM_BAT 5
#ifndef BAT_ADC_PIN
#define BAT_ADC_PIN EXAMPLE_PIN_NUM_BAT
#endif

#ifndef BAT_MULTIPLIER
#define BAT_MULTIPLIER 3.26f
#endif

#ifndef BAT_ADC_VREF
#define BAT_ADC_VREF 3.30f
#endif

// ===================== WIFI / PROPRESENTER =====================
static bool httpGET_codeOnly(const String&, int&, String* = nullptr);
static inline String baseUrl();
#include "ConnectionSetup.h"
static inline String baseUrl() {
  return String("http://") + Setup::saved().host + ":" + Setup::saved().port;
}

// ===================== QUEUES =====================
enum CmdType : uint8_t {
  CMD_NEXT,
  CMD_PREV,
  CMD_CLEAR_SLIDE,
  CMD_CLEAR_ALL,
  CMD_FOCUS_PREV,
  CMD_FOCUS_NEXT,
  CMD_POLL,
  CMD_NET_KICK
};

struct CmdMsg { CmdType type; bool focused; };

enum UiType : uint8_t {
  UI_STATUS,
  UI_WIFI,
  UI_SLIDE,
  UI_BATT,
  UI_TOUCH,
  UI_OFFLINE,
  UI_TITLE
};

struct UiMsg {
  UiType type;
  char   text[192];
  char uuid[40];
  union {
    struct { int slideIndexOneBased, total; };
    struct { int touchX, touchY; };
  };
};

static QueueHandle_t cmdQ;
static QueueHandle_t uiQ;
static TaskHandle_t focusReader;

// ===================== GLOBAL STATE =====================
static uint32_t gLastActivityMs = 0;

// ===================== DISPLAY =====================
Arduino_DataBus *bus = new Arduino_ESP32SPI(
  EXAMPLE_PIN_NUM_LCD_DC, EXAMPLE_PIN_NUM_LCD_CS,
  EXAMPLE_PIN_NUM_LCD_SCLK, EXAMPLE_PIN_NUM_LCD_MOSI, EXAMPLE_PIN_NUM_LCD_MISO
);

Arduino_GFX *gfx = new Arduino_ST7789(
  bus, EXAMPLE_PIN_NUM_LCD_RST, 2, true, LCD_W, LCD_H
);

// ===================== TIMING =====================
static const TickType_t kPollIntervalTicks = pdMS_TO_TICKS(250);
static const TickType_t kAfterTriggerDelay = pdMS_TO_TICKS(150);
static const uint32_t   kSleepAfterMs      = 7UL * 60UL * 1000UL;
static const uint32_t   kBattEveryMs       = 5000;

// ===================== HELPERS =====================
// ===================== PERIPHERAL SLEEP HELPERS =====================

// ST7789 command constants
#define ST7789_SLPIN  0x10
#define ST7789_SLPOUT 0x11

static void sleepLCD() {
  Serial.println("[SLEEP] Putting ST7789 into sleep");

  // Arduino_GFX exposes the underlying bus, so send command directly.
  bus->beginWrite();
  bus->writeCommand(ST7789_SLPIN);
  bus->endWrite();

  // ST7789 datasheet requires a short settling time after SLPIN.
  delay(10);
}


// CST816 family I2C address is normally 0x15.


static void cst816WriteReg(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(CST816_ADDR);
  Wire.write(reg);
  Wire.write(value);
  Wire.endTransmission();
}

static void sleepTouch() {
  Serial.println("[SLEEP] Putting CST816 into sleep");

  /*
   * CST816 sleep register.
   * 0xE5 = SleepMode
   * writing 0x03 requests sleep on common CST816S/D implementations.
   */
  cst816WriteReg(0xE5, 0x03);

  delay(5);
}


// QMI8658C normally uses I2C address 0x6B or 0x6A.
// Waveshare examples normally use 0x6B, but since we aren't otherwise
// talking to it in your program, try 0x6B first.
#define QMI8658_ADDR 0x6B

static void qmiWriteReg(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(QMI8658_ADDR);
  Wire.write(reg);
  Wire.write(value);
  Wire.endTransmission();
}

static void sleepIMU() {
  Serial.println("[SLEEP] Putting QMI8658 into power-down");

  /*
   * CTRL7 = 0x08
   * Clear accel/gyro enable bits.
   *
   * This disables both sensors while leaving the digital interface alive.
   */
  qmiWriteReg(0x08, 0x00);

  delay(5);
}

static inline void noteActivity() {
  gLastActivityMs = millis();
}

static inline void qsendCmd(CmdType t) {
  if (Setup::active) return;
  // Never queue a button press during a scan for delivery on a different LAN.
  if (t!=CMD_NET_KICK && t!=CMD_POLL && !WiFi.isConnected()) return;
  CmdMsg c{t,Setup::followFocus.load()};
  xQueueSend(cmdQ, &c, 0);
}

static inline void enqueueUI(UiType t, const char* s, int slide = -1, int total = 0, const char *uuid = nullptr) {
  UiMsg m{};
  m.type = t;
  if(uuid) strlcpy(m.uuid,uuid,sizeof(m.uuid));
  if (s) {
    strncpy(m.text, s, sizeof(m.text) - 1);
    m.text[sizeof(m.text) - 1] = '\0';
  } else {
    m.text[0] = '\0';
  }
  if (t==UI_TOUCH) {
    m.touchX=slide;
    m.touchY=total;
  } else {
    m.slideIndexOneBased=slide;
    m.total=total;
  }
  xQueueSend(uiQ, &m, 0);
}

static inline void setBacklight(bool on) {
#ifdef EXAMPLE_PIN_NUM_LCD_BL
  ledcWrite(EXAMPLE_PIN_NUM_LCD_BL, on ? kBacklightOn : kBacklightOff);
#else
  (void)on;
#endif
}

// ===================== TOUCH =====================
static void touchInit() {
  Wire.begin(EXAMPLE_PIN_NUM_TP_SDA, EXAMPLE_PIN_NUM_TP_SCL);
  bsp_touch_init(&Wire, gfx->getRotation(), gfx->width(), gfx->height());
  Serial.println("[TOUCH] init done");
}

static bool isTouchActive(uint16_t &x,uint16_t &y) {
  bsp_touch_read();
  return bsp_touch_get_coordinates(&x, &y);
}

// ===================== BUTTON EDGE HANDLING =====================
struct EdgeBtn {
  int last = HIGH;
  bool armed = true;
  uint32_t lockoutUntilMs = 0;
};

static EdgeBtn bNext, bPrev, bClearSlide, bClearAll, bFocusPrev, bFocusNext;

static void handleButton(EdgeBtn& b, int pin, CmdType cmd, const char* name) {
  int raw = digitalRead(pin);
  uint32_t now = millis();

  // Re-arm only after the line has been released for a little while.
  // This keeps the fast feel, but prevents noisy/bouncy buttons from triple-firing.
  static const uint32_t kRearmDelayMs = 40;

  if (raw == HIGH && (now - b.lockoutUntilMs) >= kRearmDelayMs) {
    b.armed = true;
  }

  if (b.last == HIGH && raw == LOW && b.armed) {
    if (now >= b.lockoutUntilMs) {
      b.armed = false;
      b.lockoutUntilMs = now + 80;
      noteActivity();

      Serial.printf("[BTN] %s EDGE @ %lu ms raw=%d pin=%d\n",
                    name, (unsigned long)now, raw, pin);
      qsendCmd(cmd);
    }
  }

  b.last = raw;
}

// ===================== WIFI =====================
static bool gWifiBeginInFlight = false;
static uint32_t gWifiBeginMs = 0;

static bool ensureWiFi() {
  if (!Setup::saved().ssid[0]) return false;
  wl_status_t st = WiFi.status();
  if (st == WL_CONNECTED) {
    gWifiBeginInFlight = false;
    return true;
  }

  uint32_t now = millis();
  const bool multiple=Setup::profiles.entries[1].ssid[0];
  if (gWifiBeginInFlight && (now - gWifiBeginMs) < (multiple?8500u:5000u)) return false;

  if (gWifiBeginInFlight && multiple) Setup::retryNetwork();

  enqueueUI(UI_WIFI, "Wi-Fi…");
  WiFi.mode(WIFI_STA);
  WiFi.begin(Setup::saved().ssid, Setup::saved().password);
  gWifiBeginInFlight = true;
  gWifiBeginMs = millis();
  return false;
}

// ===================== HTTP =====================
static bool httpGET_codeOnly(const String& url, int& code, String* bodyOut) {
  WiFiClient client;
  client.setNoDelay(true);
  client.setTimeout(2);

  HTTPClient http;
  http.useHTTP10(true);
  http.setTimeout(2000);
  http.setReuse(false);

  if (!http.begin(client, url)) {
    code = -1;
    return false;
  }

  http.addHeader("Connection", "close");
  code = http.GET();

  if (bodyOut && code > 0) *bodyOut = http.getString();

  http.end();
  return (code > 0);
}

// ===================== PROPRESENTER ACTIONS =====================
static bool atLastSlide=false, atFirstSlide=false;
static void triggerNext(bool focused) {
  enqueueUI(UI_STATUS, "NEXT…");
  int code = 0;
  if (httpGET_codeOnly(baseUrl() + (focused?"/v1/presentation/focused/next/trigger":"/v1/presentation/active/next/trigger"), code, nullptr) && code == HTTP_CODE_NO_CONTENT) {
    enqueueUI(UI_STATUS, "NEXT OK");
  } else if (code==404 && !focused && atLastSlide) {
    enqueueUI(UI_STATUS, "Last slide");
  } else {
    char buf[64]; snprintf(buf, sizeof(buf), "NEXT fail %d", code);
    enqueueUI(UI_STATUS, buf);
  }
}

static void triggerPrev(bool focused) {
  enqueueUI(UI_STATUS, "PREV…");
  int code = 0;
  if (httpGET_codeOnly(baseUrl() + (focused?"/v1/presentation/focused/previous/trigger":"/v1/presentation/active/previous/trigger"), code, nullptr) && code == HTTP_CODE_NO_CONTENT) {
    enqueueUI(UI_STATUS, "PREV OK");
  } else if (code==404 && !focused && atFirstSlide) {
    enqueueUI(UI_STATUS, "First slide");
  } else {
    char buf[64]; snprintf(buf, sizeof(buf), "PREV fail %d", code);
    enqueueUI(UI_STATUS, buf);
  }
}

static void triggerSimpleAction(const char* busyText, const char* okText, const char* failPrefix, const char* path) {
  enqueueUI(UI_STATUS, busyText);

  int code = 0;
  if (httpGET_codeOnly(baseUrl() + path, code, nullptr) && code == HTTP_CODE_NO_CONTENT) {
    enqueueUI(UI_STATUS, okText);
  } else {
    char buf[64];
    snprintf(buf, sizeof(buf), "%s %d", failPrefix, code);
    enqueueUI(UI_STATUS, buf);
  }
}

static void triggerClearSlide() {
  triggerSimpleAction("CLEAR SLIDE…", "CLEAR SLIDE OK", "CLEAR SLIDE fail", "/v1/clear/layer/slide");
}

static void triggerClearAll() {
  triggerSimpleAction("CLEAR ALL…", "CLEAR ALL OK", "CLEAR ALL fail", "/v1/clear/group/Clear%20All/trigger");
}

static void browsePresentation(bool next) {
  if(!Setup::prepareBrowse()) {
    enqueueUI(UI_STATUS,"Playlist focus fail");
    return;
  }
  if(next) triggerSimpleAction("FOCUS NEXT...", "FOCUS NEXT OK", "FOCUS NEXT fail", "/v1/presentation/next/focus");
  else triggerSimpleAction("FOCUS PREV...", "FOCUS PREV OK", "FOCUS PREV fail", "/v1/presentation/previous/focus");
}

static void pollSlideIndex() {
  int code = 0;
  String payload;

  if (!httpGET_codeOnly(baseUrl() + "/v1/presentation/slide_index", code, &payload) ||
      code != HTTP_CODE_OK) {
    enqueueUI(UI_OFFLINE, nullptr);
    return;
  }
  JSONVar obj = JSON.parse(payload);
  if (JSON.typeof(obj) != "object") {
    enqueueUI(UI_OFFLINE, nullptr);
    return;
  }
  int slide = -1, total = 0;
  String uuid,name;
  if (obj.hasOwnProperty("presentation_index")) {
    JSONVar pi = obj["presentation_index"];
    if (JSON.typeof(pi) == "object") {
      uuid=Setup::stringField(pi["presentation_id"]["uuid"]);
      name=Setup::stringField(pi["presentation_id"]["name"]);
      if (pi.hasOwnProperty("index") && JSON.typeof(pi["index"]) == "number") {
        int index = (int)pi["index"];
        if (index >= 0 && index < 9999) slide = index + 1;
      }
      if (pi.hasOwnProperty("total_cues") && JSON.typeof(pi["total_cues"]) == "number") {
        int count = (int)pi["total_cues"];
        if (slide > 0 && count >= slide && count <= 9999) total = count;
      }
    }
  }
  atLastSlide=slide>0 && slide==total;
  atFirstSlide=slide==1;
  enqueueUI(UI_SLIDE, name.c_str(), slide, total, uuid.c_str());
}

// Focus can move independently of the slide currently on the output.
// Keep this read-only request off the command task, including during timeouts.
static void focusTask(void*) {
  for (;;) {
    if (!Setup::active && Setup::saved().host[0] && WiFi.status()==WL_CONNECTED) {
      String payload;
      int code=0;
      char title[192]={};
      String uuid;
      if (httpGET_codeOnly(baseUrl()+"/v1/presentation/focused",code,&payload) && code==200) {
        JSONVar obj=JSON.parse(payload);
        if (JSON.typeof(obj)=="object" && obj.hasOwnProperty("name") &&
            JSON.typeof(obj["name"])=="string") {
          uuid=Setup::stringField(obj["uuid"]);
          const char *name=(const char*)obj["name"];
          // The embedded font covers printable ASCII. Replace each unsupported
          // UTF-8 character once rather than showing a glyph for every byte.
          size_t n=0;
          for (auto p=(const unsigned char*)name;p && *p && n<sizeof(title)-1;p++) {
            if ((*p&0xc0)==0x80) continue;
            title[n++]=(*p>=32 && *p<127)?*p:'?';
          }
        }
      }
      enqueueUI(UI_TITLE,title,-1,0,uuid.c_str());
    }
    if (ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(1500))) {
      vTaskDelay(kAfterTriggerDelay);
    }
  }
}

void httpTask(void*) {
  vTaskDelay(pdMS_TO_TICKS(50));

  TickType_t nextForcedPoll = 0;
  TickType_t lastBgPoll = xTaskGetTickCount();

  for (;;) {
    if (Setup::active) {
      Setup::work();
      vTaskDelay(pdMS_TO_TICKS(20));
      continue;
    }
    CmdMsg cmd;
    bool didWork = false;

    while (xQueueReceive(cmdQ, &cmd, 0) == pdTRUE) {
      didWork = true;

      if (cmd.type == CMD_NET_KICK) {
        (void)ensureWiFi();
        continue;
      }

      if (!ensureWiFi()) {
        vTaskDelay(pdMS_TO_TICKS(30));
        continue;
      }

      if (!Setup::saved().host[0]) continue;
      if (WiFi.status() == WL_CONNECTED) {
        gWifiBeginInFlight = false;
        enqueueUI(UI_WIFI, "OK");
      }

      switch (cmd.type) {
        case CMD_NEXT:
          triggerNext(cmd.focused);
          nextForcedPoll = xTaskGetTickCount() + kAfterTriggerDelay;
          break;

        case CMD_PREV:
          triggerPrev(cmd.focused);
          nextForcedPoll = xTaskGetTickCount() + kAfterTriggerDelay;
          break;

        case CMD_CLEAR_SLIDE:
          triggerClearSlide();
          nextForcedPoll = xTaskGetTickCount() + kAfterTriggerDelay;
          break;

        case CMD_CLEAR_ALL:
          triggerClearAll();
          nextForcedPoll = xTaskGetTickCount() + kAfterTriggerDelay;
          break;

        case CMD_FOCUS_PREV:
          browsePresentation(false);
          if (focusReader) xTaskNotifyGive(focusReader);
          nextForcedPoll = xTaskGetTickCount() + kAfterTriggerDelay;
          break;

        case CMD_FOCUS_NEXT:
          browsePresentation(true);
          if (focusReader) xTaskNotifyGive(focusReader);
          nextForcedPoll = xTaskGetTickCount() + kAfterTriggerDelay;
          break;

        case CMD_POLL:
          pollSlideIndex();
          break;

        default:
          break;
      }
    }

    TickType_t now = xTaskGetTickCount();

    if (nextForcedPoll && now >= nextForcedPoll) {
      nextForcedPoll = 0;
      if (Setup::saved().host[0] && WiFi.status() == WL_CONNECTED) pollSlideIndex();
    }

    if (!didWork && (now - lastBgPoll) >= kPollIntervalTicks) {
      lastBgPoll = now;
      if (WiFi.status() != WL_CONNECTED) qsendCmd(CMD_NET_KICK);
      else if (Setup::saved().host[0]) pollSlideIndex();
    }

    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

// ===================== UI =====================
static void paint(const Ember::Model &m, int start, int end) {
  for (int y=start; y<end; y+=Ember::Rows) {
    Ember::compose(m,y);
    gfx->draw16bitRGBBitmap(0,y,Ember::pixels,LCD_W,Ember::Rows);
  }
}

void uiTask(void*) {
  static Ember::Model m,old;
  static char activeId[40],focusId[40];
  uint32_t activeStart=0;
  int activePixels=0;
  uint32_t titleStart=0;
  int titlePixels=0;
  if (Setup::saved().host[0]) snprintf(m.server,sizeof(m.server),"%.24s:%u",Setup::saved().host,Setup::saved().port);
  else strcpy(m.server,"Tap to choose server");
  if (!Setup::saved().ssid[0]) Setup::browse(true);
  int profile=Setup::current.load();
  bool autoFind=!Setup::saved().host[0] && Setup::saved().ssid[0];
  uint32_t expires=0;
  bool first=true;
  for (;;) {
    old=m;
    static UiMsg msg;
    bool moving=!m.details && m.link==Ember::Online && (titlePixels>Ember::titleWidth || activePixels>Ember::titleWidth);
    if (xQueueReceive(uiQ,&msg,pdMS_TO_TICKS(Setup::active?60:(moving?40:250)))==pdTRUE) {
      do {
        switch (msg.type) {
          case UI_TITLE:
            strlcpy(focusId,msg.uuid,sizeof(focusId));
            snprintf(m.title,sizeof(m.title),"%s",msg.text);
            break;
          case UI_TOUCH:
            if (Setup::active) {
              Setup::tap(msg.touchX,msg.touchY);
              first=true;
            } else if (m.details && msg.touchY>=93 && msg.touchY<208) {
              Setup::browse(msg.touchY<150);
            } else if (m.details || Ember::isHeaderItem(msg.touchX,msg.touchY)) {
              m.details=!m.details;
            } else if (m.link==Ember::Online && ((msg.touchY>=48 && msg.touchY<86) ||
                       (msg.touchY>=276 && msg.touchX<88))) {
              Setup::openTargets(m,focusId);
              first=true;
            } else if (m.link==Ember::Online && msg.touchY>=276) {
              Setup::openList();
              first=true;
            } else if (m.link==Ember::Online && m.total>0 && msg.touchY>=86 && msg.touchY<212) {
              Setup::openJump(m.total,activeId);
              first=true;
            }
            break;
          case UI_BATT: {
            snprintf(m.volts,sizeof(m.volts),"%.14s",msg.text);
            // Approximate single-cell gauge, not a measurement of capacity.
            float v=atof(m.volts);
            m.battery=v>0?constrain(int((v-3.3f)*100/0.9f+0.5f),0,100):-1;
            break;
          }
          case UI_SLIDE:
            m.link=Ember::Online;
            strlcpy(activeId,msg.uuid,sizeof(activeId));
            strlcpy(m.activeName,msg.text,sizeof(m.activeName));
            m.slide=msg.slideIndexOneBased;
            m.total=msg.total;
            break;
          case UI_OFFLINE:
            m.link=Ember::Offline;
            break;
          case UI_STATUS:
            if (!strcmp(msg.text,"First slide") || !strcmp(msg.text,"Last slide")) {
              strlcpy(m.notice,msg.text,sizeof(m.notice));
              expires=millis()+900;
            } else if (strstr(msg.text,"fail") || strstr(msg.text," OK")) {
              bool failed=strstr(msg.text,"fail")!=nullptr;
              if (failed || !strncmp(msg.text,"CLEAR",5)) {
                snprintf(m.notice,sizeof(m.notice),"%.36s",msg.text);
                expires=millis()+(failed?2500:900);
              } else m.notice[0]=0;
            }
            break;
          default: break;
        }
      } while (xQueueReceive(uiQ,&msg,0)==pdTRUE);
    }
    int selected=Setup::current.load();
    if(profile!=selected) {
      profile=selected;
      Setup::followFocus=false;
      focusId[0]=0;
      const auto &cfg=Setup::profiles.entries[profile];
      m=Ember::Model{};
      if(cfg.host[0]) snprintf(m.server,sizeof(m.server),"%.24s:%u",cfg.host,cfg.port);
      else strcpy(m.server,"Tap to choose server");
      autoFind=!cfg.host[0];
      first=true;
    }
    if (!Setup::active && WiFi.isConnected()) Setup::lastConnected=profile;
    if (autoFind && !Setup::active && WiFi.isConnected()) {
      autoFind=false;
      Setup::browse(false);
    }
    if (Setup::active) {
      Setup::draw();
      if (!Setup::active) {
        first=true;
        qsendCmd(CMD_POLL);
        if(focusReader) xTaskNotifyGive(focusReader);
      }
      continue;
    }
    if (m.notice[0] && (int32_t)(millis()-expires)>=0) m.notice[0]=0;
    if (WiFi.status()!=WL_CONNECTED) {
      m.link=Ember::Joining;
      m.title[0]=0;
      m.signal=0;
      strcpy(m.network,"Wi-Fi disconnected");
      strcpy(m.address,"Reconnecting...");
    } else {
      if (m.link==Ember::Joining) m.link=Ember::Connecting;
      int rssi=WiFi.RSSI();
      m.signal=rssi>=-60?3:rssi>=-75?2:1;
      if (m.details) {
        snprintf(m.network,sizeof(m.network),"%.20s",Setup::saved().ssid);
        snprintf(m.address,sizeof(m.address),"%s / %d dBm",WiFi.localIP().toString().c_str(),rssi);
      }
    }
    if(m.link!=Ember::Online) {
      Setup::followFocus=false;
      focusId[0]=0;
      m.title[0]=0;
    }
    m.followFocus=Setup::followFocus.load();
    bool linkChanged=old.link!=m.link;
    bool activeChanged=strcmp(m.activeName,old.activeName)!=0;
    if(activeChanged || linkChanged || old.details!=m.details) {
      activeStart=millis();
      activePixels=Ember::titleLength(m.activeName);
    }
    m.activeOffset=Ember::scrollOffset(activePixels,millis()-activeStart);
    bool titleChanged=strcmp(m.title,old.title)!=0;
    if (titleChanged || linkChanged || old.details!=m.details || (old.notice[0] && !m.notice[0])) {
      titleStart=millis();
      titlePixels=Ember::titleLength(m.title);
      if (titleChanged) Serial.printf("[Ember] Focus title width=%d px\n",titlePixels);
    }
    m.titleOffset=Ember::scrollOffset(titlePixels,millis()-titleStart);
    bool slideChanged=m.slide!=old.slide || m.total!=old.total;
    bool headerChanged=m.signal!=old.signal || m.battery!=old.battery;
    if (first || linkChanged || m.details!=old.details || old.followFocus!=m.followFocus) {
      paint(m,0,320);
    } else if (m.details) {
      if (headerChanged) paint(m,0,32);
      if (slideChanged) paint(m,32,96);
      if (strcmp(old.address,m.address)) paint(m,80,160);
      if (strcmp(old.volts,m.volts)) paint(m,208,272);
    } else {
      if (headerChanged) paint(m,0,32);
      if (m.link==Ember::Online) {
        if (activeChanged || old.activeOffset!=m.activeOffset) paint(m,48,80);
        if (m.slide!=old.slide) paint(m,80,208);
        if (m.total!=old.total || (m.slide>0)!=(old.slide>0)) paint(m,208,256);
        if (slideChanged) paint(m,256,272);
        if (strcmp(m.notice,old.notice) || titleChanged || m.titleOffset!=old.titleOffset)
          paint(m,272,320);
      }
    }
    if (first || linkChanged || slideChanged || m.details!=old.details)
      Serial.printf("[Ember] link=%d slide=%d/%d details=%d heap=%u stack=%u\n",
                    m.link,m.slide,m.total,m.details,ESP.getFreeHeap(),uxTaskGetStackHighWaterMark(nullptr));
    first=false;
  }
}

// ===================== BATTERY =====================
static float readBatteryVolts() {
  uint16_t raw = analogRead(BAT_ADC_PIN);
  float v = (BAT_ADC_VREF / 4096.0f) * (float)raw * BAT_MULTIPLIER;
  return v;
}

void battTask(void*) {
  uint32_t last = 0;
  for (;;) {
    uint32_t now = millis();
    if (now - last >= kBattEveryMs) {
      last = now;

      float vb = readBatteryVolts();
      char buf[16];

      if (!(vb > 0.1f && vb < 6.0f)) snprintf(buf, sizeof(buf), "--.-V");
      else snprintf(buf, sizeof(buf), "%.2fV", vb);

      enqueueUI(UI_BATT, buf);
    }
    vTaskDelay(pdMS_TO_TICKS(200));
  }
}

// ===================== DEEP SLEEP =====================
static void enterDeepSleep() {
  Serial.println("[SLEEP] Entering deep sleep (wake: NEXT/GPIO2 LOW)");

  int n = digitalRead(PIN_BTN_NEXT);
  Serial.printf("[SLEEP] GPIO%d state before sleep = %d (1=HIGH idle, 0=LOW pressed)\n",
                PIN_BTN_NEXT, n);

  enqueueUI(UI_STATUS, "Sleeping...");
  vTaskDelay(pdMS_TO_TICKS(120));
  // Turn off the high-current backlight first.
  setBacklight(false);

  // Explicitly sleep the peripherals that otherwise remain powered.
  sleepLCD();
  //sleepTouch();
  sleepIMU();

  rtc_gpio_deinit((gpio_num_t)PIN_BTN_NEXT);
  rtc_gpio_init((gpio_num_t)PIN_BTN_NEXT);
  rtc_gpio_set_direction((gpio_num_t)PIN_BTN_NEXT, RTC_GPIO_MODE_INPUT_ONLY);
  rtc_gpio_pullup_en((gpio_num_t)PIN_BTN_NEXT);
  rtc_gpio_pulldown_dis((gpio_num_t)PIN_BTN_NEXT);
  rtc_gpio_hold_en((gpio_num_t)PIN_BTN_NEXT);

  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  esp_sleep_enable_ext0_wakeup((gpio_num_t)PIN_BTN_NEXT, 0);

  delay(80);
  Serial.flush();
  esp_deep_sleep_start();
}

void sleepTask(void*) {
  vTaskDelay(pdMS_TO_TICKS(500));
  for (;;) {
    uint32_t now = millis();
    if ((now - gLastActivityMs) > kSleepAfterMs) enterDeepSleep();
    vTaskDelay(pdMS_TO_TICKS(500));
  }
}

// ===================== SETUP / LOOP =====================
void setup() {
  Serial.begin(115200);
  delay(50);

  rtc_gpio_hold_dis((gpio_num_t)PIN_BTN_NEXT);

  Serial.println("\n====== ESP32-S3 ProRemote Boot ======");
  Serial.printf("[WAKE] cause=%d\n", (int)esp_sleep_get_wakeup_cause());

  pinMode(PIN_BTN_NEXT, INPUT_PULLUP);
  pinMode(PIN_BTN_PREV, INPUT_PULLUP);
  pinMode(PIN_BTN_CLEAR_SLIDE, INPUT_PULLUP);
  pinMode(PIN_BTN_CLEAR_ALL, INPUT_PULLUP);
  pinMode(PIN_BTN_FOCUS_PREV, INPUT_PULLUP);
  pinMode(PIN_BTN_FOCUS_NEXT, INPUT_PULLUP);

  gLastActivityMs = millis();

  if (!gfx->begin()) Serial.println("[LCD] gfx->begin() failed!");
  gfx->setRotation(2);
  gfx->fillScreen(0);

#ifdef EXAMPLE_PIN_NUM_LCD_BL
  ledcAttach(EXAMPLE_PIN_NUM_LCD_BL, LEDC_FREQ, LEDC_TIMER_10_BIT);
  ledcWrite(EXAMPLE_PIN_NUM_LCD_BL, kBacklightOn);
#endif

  touchInit();

  Setup::load();
  WiFi.setSleep(false);
  analogReadResolution(12);

  cmdQ = xQueueCreate(64, sizeof(CmdMsg));
  uiQ  = xQueueCreate(32, sizeof(UiMsg));

  xTaskCreatePinnedToCore(focusTask, "focus", 6144, nullptr, 1, &focusReader, 0);
  xTaskCreatePinnedToCore(httpTask,  "httpTask",  8192, nullptr, 4, nullptr, 0);
  xTaskCreatePinnedToCore(uiTask,    "uiTask",    6144, nullptr, 2, nullptr, 1);
  xTaskCreatePinnedToCore(sleepTask, "sleepTask", 3072, nullptr, 1, nullptr, 1);
  xTaskCreatePinnedToCore(battTask,  "battTask",  2048, nullptr, 1, nullptr, 1);

  enqueueUI(UI_WIFI, "...");
  qsendCmd(CMD_NET_KICK);
  qsendCmd(CMD_POLL);

  Serial.println("[BOOT] Setup done");
}

void loop() {
  handleButton(bNext,       PIN_BTN_NEXT,        CMD_NEXT,        "NEXT");
  handleButton(bPrev,       PIN_BTN_PREV,        CMD_PREV,        "PREV");
  handleButton(bClearSlide, PIN_BTN_CLEAR_SLIDE, CMD_CLEAR_SLIDE, "CLEAR SLIDE");
  handleButton(bClearAll,   PIN_BTN_CLEAR_ALL,   CMD_CLEAR_ALL,   "CLEAR ALL");
  handleButton(bFocusPrev,  PIN_BTN_FOCUS_PREV,  CMD_FOCUS_PREV,  "FOCUS PREV");
  handleButton(bFocusNext,  PIN_BTN_FOCUS_NEXT,  CMD_FOCUS_NEXT,  "FOCUS NEXT");

  static bool touching = false;
  static uint32_t lastTouch = 0;
  uint16_t x,y;
  if (isTouchActive(x,y)) {
    noteActivity();
    if (!touching) enqueueUI(UI_TOUCH, nullptr,x,y);
    touching = true;
    lastTouch = millis();
  } else if (millis() - lastTouch > 120) {
    touching = false;
  }

  static uint32_t lastKick = 0;
  uint32_t now = millis();
  if (now - lastKick > 3000) {
    lastKick = now;
    if (WiFi.status() != WL_CONNECTED) qsendCmd(CMD_NET_KICK);
  }

  static uint32_t lastPinDebug = 0;

if (millis() - lastPinDebug > 1000) {

  lastPinDebug = millis();

  Serial.printf(

    "[PINS] next=%d prev=%d clearSlide17=%d clearAll21=%d focusPrev7=%d focusNext14=%d\n",

    digitalRead(PIN_BTN_NEXT),

    digitalRead(PIN_BTN_PREV),

    digitalRead(PIN_BTN_CLEAR_SLIDE),

    digitalRead(PIN_BTN_CLEAR_ALL),

    digitalRead(PIN_BTN_FOCUS_PREV),

    digitalRead(PIN_BTN_FOCUS_NEXT)

  );

}

  vTaskDelay(pdMS_TO_TICKS(1));
}