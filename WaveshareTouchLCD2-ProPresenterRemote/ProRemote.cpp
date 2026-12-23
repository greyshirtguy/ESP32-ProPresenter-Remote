/**
 * Waveshare ESP32-S3 Touch LCD-2 — ProPresenter Remote (M5Stick-style Tasks/Queues)
 */

#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <Arduino_JSON.h>

#include <Arduino_GFX_Library.h>
#include "bsp_cst816.h"

#if !__has_include("secrets.h")
#error "Copy secrets.example.h to secrets.h and fill in your Wi-Fi and ProPresenter details"
#endif
#include "secrets.h"

#include "DejaVu72.h"
#include "FreeSansBold18pt7b.h"
#include "FreeSansBold12pt7b.h"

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
char wifiSSID[]     = WIFI_SSID;
char wifiPassword[] = WIFI_PASSWORD;
String proHost = PRO_HOST;
String proPort = PRO_PORT;

static inline String baseUrl() {
  return "http://" + proHost + ":" + proPort;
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

struct CmdMsg { CmdType type; };

enum UiType : uint8_t {
  UI_STATUS,
  UI_WIFI,
  UI_SLIDE,
  UI_BATT
};

struct UiMsg {
  UiType type;
  char   text[64];
  int    slideIndexOneBased;
};

static QueueHandle_t cmdQ;
static QueueHandle_t uiQ;

// ===================== GLOBAL STATE =====================
static volatile int  gSlide   = -1;
static volatile bool gProDown = false;

static uint32_t gLastActivityMs = 0;

// ===================== DISPLAY =====================
Arduino_DataBus *bus = new Arduino_ESP32SPI(
  EXAMPLE_PIN_NUM_LCD_DC, EXAMPLE_PIN_NUM_LCD_CS,
  EXAMPLE_PIN_NUM_LCD_SCLK, EXAMPLE_PIN_NUM_LCD_MOSI, EXAMPLE_PIN_NUM_LCD_MISO
);

Arduino_GFX *gfx = new Arduino_ST7789(
  bus, EXAMPLE_PIN_NUM_LCD_RST, 2, true, LCD_W, LCD_H
);

// ===================== COLORS =====================
static const uint16_t COL_BG     = RGB565(  8,  10,  20);
static const uint16_t COL_PANEL  = RGB565( 22,  26,  46);
static const uint16_t COL_ACCENT = RGB565( 59, 130, 246);
static const uint16_t COL_FG     = RGB565(235, 235, 245);
static const uint16_t COL_DIM    = RGB565( 95, 100, 125);
static const uint16_t COL_LINE   = RGB565( 38,  42,  72);
static const uint16_t COL_GOOD   = RGB565( 52, 211, 153);
static const uint16_t COL_WARN   = RGB565(251, 191,  36);
static const uint16_t COL_BAD    = RGB565(239,  68,  68);

// ===================== LAYOUT =====================
static const int16_t LAY_ACCENT_H =   4;
static const int16_t LAY_HEADER_Y =   4;
static const int16_t LAY_HEADER_H =  44;
static const int16_t LAY_INFO_Y   =  50;
static const int16_t LAY_INFO_H   =  50;
static const int16_t LAY_SLIDE_Y  = 100;
static const int16_t LAY_SLIDE_H  =  22;
static const int16_t LAY_BOX_Y    = 122;
static const int16_t LAY_BOX_H    = 118;
static const int16_t LAY_STATUS_Y = 252;
static const int16_t LAY_STATUS_H =  60;

static void drawCenteredInZone(const char* str, int16_t zone_y, int16_t zone_h, uint16_t color) {
  if (!str) return;
  gfx->setTextColor(color);
  int16_t x1, y1; uint16_t w, h;
  gfx->getTextBounds(str, 0, 0, &x1, &y1, &w, &h);
  int16_t tx = (LCD_W - (int16_t)w) / 2 - x1;
  int16_t ty = (zone_y + zone_h / 2) - y1 - (int16_t)h / 2;
  gfx->setCursor(tx, ty);
  gfx->print(str);
}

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
#define CST816_ADDR 0x15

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
  CmdMsg c{t};
  xQueueSend(cmdQ, &c, 0);
}

static inline void enqueueUI(UiType t, const char* s, int slide = -1) {
  UiMsg m{};
  m.type = t;
  if (s) {
    strncpy(m.text, s, sizeof(m.text) - 1);
    m.text[sizeof(m.text) - 1] = '\0';
  } else {
    m.text[0] = '\0';
  }
  m.slideIndexOneBased = slide;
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

static bool isTouchActive() {
  uint16_t x, y;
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
  wl_status_t st = WiFi.status();
  if (st == WL_CONNECTED) {
    gWifiBeginInFlight = false;
    return true;
  }

  uint32_t now = millis();
  if (gWifiBeginInFlight && (now - gWifiBeginMs) < 5000) return false;

  if (st == WL_IDLE_STATUS) {
    gWifiBeginInFlight = true;
    return false;
  }

  enqueueUI(UI_WIFI, "Wi-Fi…");
  WiFi.mode(WIFI_STA);
  WiFi.begin(wifiSSID, wifiPassword);
  gWifiBeginInFlight = true;
  gWifiBeginMs = now;
  return false;
}

// ===================== HTTP =====================
static bool httpGET_codeOnly(const String& url, int& code, String* bodyOut = nullptr) {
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
static void triggerNext() {
  enqueueUI(UI_STATUS, "NEXT…");
  int code = 0;
  if (httpGET_codeOnly(baseUrl() + "/v1/trigger/next", code, nullptr) && code == HTTP_CODE_NO_CONTENT) {
    enqueueUI(UI_STATUS, "NEXT OK");
  } else {
    char buf[64]; snprintf(buf, sizeof(buf), "NEXT fail %d", code);
    enqueueUI(UI_STATUS, buf);
  }
}

static void triggerPrev() {
  enqueueUI(UI_STATUS, "PREV…");
  int code = 0;
  if (httpGET_codeOnly(baseUrl() + "/v1/trigger/previous", code, nullptr) && code == HTTP_CODE_NO_CONTENT) {
    enqueueUI(UI_STATUS, "PREV OK");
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

static void triggerFocusPrev() {
  triggerSimpleAction("FOCUS PREV…", "FOCUS PREV OK", "FOCUS PREV fail", "/v1/presentation/previous/focus");
}

static void triggerFocusNext() {
  triggerSimpleAction("FOCUS NEXT…", "FOCUS NEXT OK", "FOCUS NEXT fail", "/v1/presentation/next/focus");
}

static void pollSlideIndex() {
  int code = 0;
  String payload;

  if (!httpGET_codeOnly(baseUrl() + "/v1/presentation/slide_index", code, &payload)) {
    if (!gProDown) { gProDown = true; enqueueUI(UI_STATUS, "Pro Unreachable"); }
    return;
  }
  if (code != HTTP_CODE_OK) {
    if (!gProDown) { gProDown = true; enqueueUI(UI_STATUS, "Pro Unreachable"); }
    return;
  }

  JSONVar obj = JSON.parse(payload);
  if (JSON.typeof(obj) == "undefined") {
    if (!gProDown) { gProDown = true; enqueueUI(UI_STATUS, "Pro Unreachable"); }
    return;
  }

  int idx1 = -1;
  if (obj.hasOwnProperty("presentation_index")) {
    JSONVar pi = obj["presentation_index"];
    if (pi.hasOwnProperty("index")) idx1 = (int)pi["index"] + 1;
  }

  if (gProDown) { gProDown = false; enqueueUI(UI_STATUS, "Pro Connected"); }
  gSlide = idx1;
  enqueueUI(UI_SLIDE, nullptr, idx1);
}

// ===================== HTTP TASK =====================
void httpTask(void*) {
  vTaskDelay(pdMS_TO_TICKS(50));

  TickType_t nextForcedPoll = 0;
  TickType_t lastBgPoll = xTaskGetTickCount();

  for (;;) {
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

      if (WiFi.status() == WL_CONNECTED) {
        gWifiBeginInFlight = false;
        enqueueUI(UI_WIFI, "OK");
      }

      switch (cmd.type) {
        case CMD_NEXT:
          triggerNext();
          nextForcedPoll = xTaskGetTickCount() + kAfterTriggerDelay;
          break;

        case CMD_PREV:
          triggerPrev();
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
          triggerFocusPrev();
          nextForcedPoll = xTaskGetTickCount() + kAfterTriggerDelay;
          break;

        case CMD_FOCUS_NEXT:
          triggerFocusNext();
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
      if (WiFi.status() == WL_CONNECTED) pollSlideIndex();
    }

    if (!didWork && (now - lastBgPoll) >= kPollIntervalTicks) {
      lastBgPoll = now;
      if (WiFi.status() == WL_CONNECTED) pollSlideIndex();
      else qsendCmd(CMD_NET_KICK);
    }

    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

// ===================== UI =====================
static void drawStaticFrame() {
  gfx->fillScreen(COL_BG);

  gfx->fillRect(0, 0, LCD_W, LAY_ACCENT_H, COL_ACCENT);

  gfx->fillRect(0, LAY_HEADER_Y, LCD_W, LAY_HEADER_H, COL_PANEL);
  gfx->setFont(&FreeSansBold18pt7b);
  drawCenteredInZone("PRO REMOTE", LAY_HEADER_Y, LAY_HEADER_H, COL_FG);
  gfx->drawFastHLine(0, LAY_HEADER_Y + LAY_HEADER_H, LCD_W, COL_LINE);

  gfx->fillRect(0, LAY_INFO_Y, LCD_W, LAY_INFO_H, COL_PANEL);
  gfx->drawFastHLine(0, LAY_INFO_Y + LAY_INFO_H, LCD_W, COL_LINE);

  gfx->setFont(&FreeSansBold12pt7b);
  drawCenteredInZone("SLIDE", LAY_SLIDE_Y, LAY_SLIDE_H, COL_DIM);

  gfx->drawRoundRect(8, LAY_BOX_Y, LCD_W - 16, LAY_BOX_H, 10, COL_LINE);

  gfx->drawFastHLine(0, LAY_STATUS_Y - 2, LCD_W, COL_LINE);
  gfx->fillRect(0, LAY_STATUS_Y, LCD_W, LAY_STATUS_H, COL_PANEL);

  gfx->setFont(nullptr);
}

static void drawWifiBattLine(const char* wifi, const char* batt) {
  gfx->fillRect(0, LAY_INFO_Y, LCD_W, LAY_INFO_H, COL_PANEL);

  bool connected = wifi && strstr(wifi, "OK");
  uint16_t dotColor = connected ? COL_GOOD : COL_WARN;
  int16_t cy = LAY_INFO_Y + LAY_INFO_H / 2;

  gfx->fillCircle(22, cy, 8, COL_BG);
  gfx->fillCircle(22, cy, 6, dotColor);

  gfx->setFont(&FreeSansBold12pt7b);
  {
    char wbuf[32];
    snprintf(wbuf, sizeof(wbuf), "WiFi %s", wifi ? wifi : "...");
    int16_t x1, y1; uint16_t w, h;
    gfx->getTextBounds(wbuf, 0, 0, &x1, &y1, &w, &h);
    int16_t tx = 38 - x1;
    int16_t ty = cy - y1 - (int16_t)h / 2;
    gfx->setTextColor(dotColor);
    gfx->setCursor(tx, ty);
    gfx->print(wbuf);
  }

  if (batt && batt[0]) {
    float bv = atof(batt);
    uint16_t bcol = (bv >= 3.7f) ? COL_GOOD : (bv > 3.4f ? COL_WARN : COL_BAD);
    if (batt[0] == '-') bcol = COL_DIM;

    int16_t x1, y1; uint16_t w, h;
    gfx->getTextBounds(batt, 0, 0, &x1, &y1, &w, &h);
    int16_t tx = LCD_W - (int16_t)w - x1 - 10;
    int16_t ty = cy - y1 - (int16_t)h / 2;
    gfx->setTextColor(bcol);
    gfx->setCursor(tx, ty);
    gfx->print(batt);
  }

  gfx->setFont(nullptr);
}

static void drawStatusLine(const char* status) {
  gfx->fillRect(0, LAY_STATUS_Y, LCD_W, LAY_STATUS_H, COL_PANEL);
  if (!status || !status[0]) return;

  uint16_t col = COL_FG;
  if      (strstr(status, "OK")          || strstr(status, "Connected")) col = COL_GOOD;
  else if (strstr(status, "fail")        || strstr(status, "Unreachable")) col = COL_BAD;
  else if (strstr(status, "Booting")     || strstr(status, "Sleeping"))    col = COL_DIM;

  gfx->setFont(&FreeSansBold12pt7b);
  drawCenteredInZone(status, LAY_STATUS_Y, LAY_STATUS_H, col);
  gfx->setFont(nullptr);
}

static void drawSlideValue(int slide) {
  gfx->fillRoundRect(8, LAY_BOX_Y, LCD_W - 16, LAY_BOX_H, 10, COL_BG);
  gfx->drawRoundRect(8, LAY_BOX_Y, LCD_W - 16, LAY_BOX_H, 10, COL_LINE);

  char buf[8];
  if (slide > 0) snprintf(buf, sizeof(buf), "%d", slide);
  else strcpy(buf, "--");

  gfx->setFont(&DejaVu72);
  int16_t x1, y1; uint16_t w, h;
  gfx->getTextBounds(buf, 0, 0, &x1, &y1, &w, &h);
  int16_t tx = (LCD_W - (int16_t)w) / 2 - x1;
  int16_t ty = (LAY_BOX_Y + LAY_BOX_H / 2) - y1 - (int16_t)h / 2;

  gfx->setTextColor(gProDown ? COL_BAD : COL_GOOD);
  gfx->setCursor(tx, ty);
  gfx->print(buf);
  gfx->setFont(nullptr);
}

void uiTask(void*) {
  drawStaticFrame();
  drawWifiBattLine("...", "--.-V");
  drawStatusLine("Booting...");
  drawSlideValue(-1);

  char lastWifi[32]   = "...";
  char lastBatt[16]   = "--.-V";
  char lastStatus[64] = "Booting...";
  int  lastSlide      = -9999;
  bool lastDown       = true;

  UiMsg msg{};
  for (;;) {
    if (xQueueReceive(uiQ, &msg, portMAX_DELAY) == pdTRUE) {
      bool wifiBattDirty = false;
      bool statusDirty   = false;
      bool slideDirty    = false;

      if (msg.type == UI_WIFI) {
        if (strncmp(lastWifi, msg.text, sizeof(lastWifi)) != 0) {
          strncpy(lastWifi, msg.text, sizeof(lastWifi) - 1);
          lastWifi[sizeof(lastWifi) - 1] = '\0';
          wifiBattDirty = true;
        }
      } else if (msg.type == UI_BATT) {
        if (strncmp(lastBatt, msg.text, sizeof(lastBatt)) != 0) {
          strncpy(lastBatt, msg.text, sizeof(lastBatt) - 1);
          lastBatt[sizeof(lastBatt) - 1] = '\0';
          wifiBattDirty = true;
        }
      } else if (msg.type == UI_STATUS) {
        if (strncmp(lastStatus, msg.text, sizeof(lastStatus)) != 0) {
          strncpy(lastStatus, msg.text, sizeof(lastStatus) - 1);
          lastStatus[sizeof(lastStatus) - 1] = '\0';
          statusDirty = true;
        }
      } else if (msg.type == UI_SLIDE) {
        if (msg.slideIndexOneBased != lastSlide) {
          lastSlide = msg.slideIndexOneBased;
          slideDirty = true;
        }
      }

      bool downNow = gProDown;
      if (downNow != lastDown) {
        lastDown = downNow;
        slideDirty = true;
      }

      if (wifiBattDirty) drawWifiBattLine(lastWifi, lastBatt);
      if (statusDirty)   drawStatusLine(lastStatus);
      if (slideDirty)    drawSlideValue(lastSlide);
    }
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
  gfx->fillScreen(COL_BG);

#ifdef EXAMPLE_PIN_NUM_LCD_BL
  ledcAttach(EXAMPLE_PIN_NUM_LCD_BL, LEDC_FREQ, LEDC_TIMER_10_BIT);
  ledcWrite(EXAMPLE_PIN_NUM_LCD_BL, kBacklightOn);
#endif

  touchInit();

  WiFi.setSleep(false);
  analogReadResolution(12);

  cmdQ = xQueueCreate(64, sizeof(CmdMsg));
  uiQ  = xQueueCreate(32, sizeof(UiMsg));

  xTaskCreatePinnedToCore(httpTask,  "httpTask",  6144, nullptr, 4, nullptr, 0);
  xTaskCreatePinnedToCore(uiTask,    "uiTask",    4096, nullptr, 2, nullptr, 1);
  xTaskCreatePinnedToCore(sleepTask, "sleepTask", 3072, nullptr, 1, nullptr, 1);
  xTaskCreatePinnedToCore(battTask,  "battTask",  2048, nullptr, 1, nullptr, 1);

  enqueueUI(UI_WIFI, "...");
  enqueueUI(UI_STATUS, "Booting...");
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

  if (isTouchActive()) noteActivity();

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