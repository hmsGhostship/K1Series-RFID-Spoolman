#include <FS.h>
#include <Wire.h>
#include <Adafruit_PN532.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <Update.h>
#include <LittleFS.h>
#include "src/includes.h"
#define ST77XX_BLACK 0x0000
#define ST77XX_WHITE 0xFFFF
#define ST77XX_RED 0xF800
#define ST77XX_GREEN 0x07E0
#define ST77XX_BLUE 0x001F
#define ST77XX_YELLOW 0xFFE0
#define ST77XX_ORANGE 0xFD20
#define ST77XX_CYAN 0x07FF
struct GFXfont {}; GFXfont FreeSans9pt7b, FreeSansBold9pt7b, FreeSansBold12pt7b; SPIClass touchSpi;
struct TS_Point { int16_t x, y, z; };
struct DummyTft {
  void init(int,int){} void invertDisplay(bool){} void sendCommand(uint8_t,uint8_t*,uint8_t){}
  void fillScreen(uint16_t){} void fillRect(int,int,int,int,uint16_t){} void drawRect(int,int,int,int,uint16_t){}
  void fillRoundRect(int,int,int,int,int,uint16_t){} void drawRoundRect(int,int,int,int,int,uint16_t){}
  void setFont(const GFXfont* = nullptr){} void setTextSize(uint8_t){} void setTextColor(uint16_t){} void setTextColor(uint16_t,uint16_t){}
  void setCursor(int,int){} void getTextBounds(const String&,int16_t,int16_t,int16_t*,int16_t*,uint16_t* w,uint16_t* h){*w=0;*h=0;}
  void getTextBounds(const char*,int16_t,int16_t,int16_t*,int16_t*,uint16_t* w,uint16_t* h){*w=0;*h=0;}
  template<typename T> void print(T){} template<typename T> void println(T){}
  uint16_t color565(uint8_t r,uint8_t g,uint8_t b){return ((r&0xF8)<<8)|((g&0xFC)<<3)|(b>>3);}
};
struct DummyTs { void begin(SPIClass&){} void setRotation(uint8_t){} bool touched(){return false;} TS_Point getPoint(){return {0,0,0};} };
#include <rom/miniz.h>

// Onboard RGB-LED (Low-Activ: LOW = On, HIGH = Off)
#define LED_R -1
#define LED_G -1
#define LED_B -1


// I2C Pins für PN532 (neu auf 27 & 22 statt 21 & 22)
#define I2C_SDA     27
#define I2C_SCL     22
//#define PN532_IRQ   -1
//#define PN532_RESET -1
#define SPK_PIN     26   // Onboard speaker connection (or freely selectable)
#define MODE_PIN    9   // Free pin for your button to GND (with INPUT_PULLUP)
#define BAT_PIN     -1   // Free ADC1 pin at the second white JST connector (with a 1:1 voltage divider)

// Display-Ausrichtung (0 = Hoch, 1 = Quer, 2 = Hoch 180°, 3 = Quer 180°)
#define DISPLAY_ROTATION 2

// ESP32-2432S032N Onboard ST7789 LCD (HSPI)
#define TFT_MOSI    13
#define TFT_SCLK    14
#define TFT_CS      15
#define TFT_DC       2
#define TFT_RST     -1
#define TFT_BL      -1

#define TOUCH_CS   33
#define TOUCH_IRQ  36
#define TOUCH_CLK  25
#define TOUCH_MISO 39
#define TOUCH_MOSI 32

#define BL_BRIGHT       255     // Full brightness (0 - 255)
#define BL_DIM          30      // Dimmed brightness while idle
#define DIM_TIMEOUT_MS  30000   // Dim after 30 seconds of inactivity

unsigned long lastActivityMs = 0;
bool isDisplayDimmed = false;
bool btnWriteConsumed = false; // Blocks WRITE after a successful write until the button is released
bool touchBtnPressed  = false; // Merkt sich, ob der Touch-Button gerade gehalten wird

void wakeDisplay() {
  lastActivityMs = millis();
  if (isDisplayDimmed) {
    isDisplayDimmed = false;
    
  }
}

Adafruit_PN532 nfc(-1, -1, &Wire);
DummyTft tft; DummyTs ts;

// Current display values
String dispBrand  = "Generic";
String dispType   = "PLA";
String dispSize   = "1 KG";
String dispColor  = "0000FF";
String dispMsg    = "Ready...";
uint16_t dispMsgColor = ST77XX_BLACK;

uint8_t key[6];
uint8_t ekey[6];
WebServer webServer(80);
AES aes;
File upFile;
String upMsg;
MD5Builder md5;

IPAddress Server_IP(10, 1, 0, 1);
IPAddress Subnet_Mask(255, 255, 255, 0);
String spoolData = "AB1240276A210100100000FF016500000100000000000000";
String AP_SSID = "K1C_EXT_RFID";
String AP_PASS = "password";
String WIFI_SSID = "";
String WIFI_PASS = "";
String WIFI_HOSTNAME = "k1c-ext.local";
String PRINTER_HOSTNAME = "";
String SPOOLMAN_HOST = "";
String SPOOLMAN_PORT = "";
bool encrypted = false;

bool readMode = true; // Default in setup: READ
bool eraseMode = false; // One-time tag erase mode (factory default)
int lastHwState = HIGH;
String lastReadData = "";
String lastReadStatus = "";
unsigned long readSeq = 0;

void playTone(int pin, int freq, int duration) { return;
  ledcSetup(0, freq, 8);
  ledcAttachPin(pin, 0);
  ledcWrite(0, 128);
  delay(duration);
  ledcWrite(0, 0);
}

void beepMode(bool isRead) {
  if (isRead) {
    playTone(SPK_PIN, 1200, 100);
    delay(150);
    playTone(SPK_PIN, 1200, 100);
  } else {
    playTone(SPK_PIN, 800, 300);
  }
}

void saveConfig() {
  File file = LittleFS.open("/config.ini", "w");
  if (file) {
    file.print("\r\nAP_SSID=" + AP_SSID +
               "\r\nAP_PASS=" + AP_PASS +
               "\r\nWIFI_SSID=" + WIFI_SSID +
               "\r\nWIFI_PASS=" + WIFI_PASS +
               "\r\nWIFI_HOST=" + WIFI_HOSTNAME +
               "\r\nPRINTER_HOST=" + PRINTER_HOSTNAME +
               "\r\nSPOOLMAN_HOST=" + SPOOLMAN_HOST +
               "\r\nSPOOLMAN_HOST=" + SPOOLMAN_HOST +
               "\r\nSPOOLMAN_PORT=" + SPOOLMAN_PORT +
               "\r\nMODE=" + String(readMode ? "read" : "write") + "\r\n");
    file.close();
  }
}

bool isWriteActive() {
  if ((lastHwState == LOW || touchBtnPressed) && !btnWriteConsumed) return true;
  return !readMode;
}

void updateHwSwitch() {
  int curState = digitalRead(MODE_PIN);
  if (curState != lastHwState) {
    delay(20); // Debounce
    curState = digitalRead(MODE_PIN);
    if (curState != lastHwState) {
      lastHwState = curState;
      if (lastHwState == HIGH) {
        btnWriteConsumed = false; // Button released -> re-enable lock
      }
      Serial.println(lastHwState == LOW
        ? "Button: PRESSED (Active Mode: WRITE)"
        : "Button: RELEASED (Active Mode: READ)");
      updateDisplay();
    }
  }
}

uint16_t hexTo565(String hex) {
  hex.replace("#", "");
  if (hex.length() != 6) return ST77XX_BLUE;
  uint32_t rgb = strtol(hex.c_str(), NULL, 16);
  uint8_t r = (rgb >> 16) & 0xFF;
  uint8_t g = (rgb >> 8) & 0xFF;
  uint8_t b = rgb & 0xFF;
  return tft.color565(r, g, b);
}

String lenToWeightCpp(String lenStr) {
  int n = lenStr.toInt();
  if (n >= 300) return "1 KG";
  if (n >= 220) return "750 G";
  if (n >= 180) return "600 G";
  if (n >= 120) return "500 G";
  return "250 G";
}

void printCentered(const String &txt, int y, const GFXfont *font, uint16_t color) {
  tft.setFont(font);
  tft.setTextColor(color);
  int16_t x1, y1;
  uint16_t w, h;
  tft.getTextBounds(txt, 0, y, &x1, &y1, &w, &h);
  tft.setCursor((320 - w) / 2, y);
  tft.print(txt);
}

void updateLed(bool writeAct) {
  int dim = 235; // 255 = off, 235 = pleasantly subtle, 0 = full brightness
  analogWrite(LED_R, writeAct ? dim : 255);  // Red on WRITE
  analogWrite(LED_G, writeAct ? 255 : dim);  // Green on READ
                     // Blue always off
}

String extractJsonField(const String &chunk, const String &key) {
  int kPos = chunk.indexOf("\"" + key + "\"");
  if (kPos == -1) return "";
  int colon = chunk.indexOf(':', kPos + key.length() + 2);
  if (colon == -1) return "";
  int q1 = chunk.indexOf('"', colon + 1);
  if (q1 == -1) return "";
  int q2 = chunk.indexOf('"', q1 + 1);
  if (q2 == -1) return "";
  return chunk.substring(q1 + 1, q2);
}

String extractJsonStringField(const String &src, const String &key, int searchFrom = 0) {
  int kPos = src.indexOf("\"" + key + "\"", searchFrom);
  if (kPos < 0) return "";
  int colon = src.indexOf(':', kPos + key.length() + 2);
  if (colon < 0) return "";
  int q1 = src.indexOf('"', colon + 1);
  if (q1 < 0) return "";
  int q2 = src.indexOf('"', q1 + 1);
  while (q2 > 0 && src.charAt(q2 - 1) == '\\') {
    q2 = src.indexOf('"', q2 + 1);
  }
  if (q2 <= q1) return "";
  return src.substring(q1 + 1, q2);
}
String getSpoolmanBaseUrl() {
  String host = SPOOLMAN_HOST;
  host.trim();
  if (host.startsWith("http://")) host = host.substring(7);
  if (host.startsWith("https://")) host = host.substring(8);
  while (host.endsWith("/")) host.remove(host.length() - 1);
  if (host.indexOf(':') < 0) {
    String port = SPOOLMAN_PORT;
    port.trim();
    if (port.length() == 0) port = "7912";
    host += ":" + port;
  }
  return "http://" + host;
}

float extractJsonNumberField(const String &src, const String &key, int searchFrom = 0) {
  int kPos = src.indexOf("\"" + key + "\"", searchFrom);
  if (kPos < 0) return -1.0f;
  int colon = src.indexOf(':', kPos + key.length() + 2);
  if (colon < 0) return -1.0f;
  int p = colon + 1;
  while (p < (int)src.length() && (src.charAt(p) == ' ' || src.charAt(p) == '"')) p++;
  String numStr = "";
  while (p < (int)src.length()) {
    char c = src.charAt(p);
    if ((c >= '0' && c <= '9') || c == '.' || c == '-') {
      numStr += c;
      p++;
    } else {
      break;
    }
  }
  return numStr.length() > 0 ? numStr.toFloat() : -1.0f;
}

int dispSpoolId = 0;
float dispSpoolRemG = -1.0f;
String lastTagSerial = ""; String lastTagMatId = ""; String lastTagColor = "";

int lookupFactorySerialMap(const String &sn) {
  if (sn.length() != 6 || !LittleFS.exists("/factory_map.txt")) return 0;
  File f = LittleFS.open("/factory_map.txt", "r");
  if (!f) return 0; String cUp0 = (lastTagColor.length() == 6 ? lastTagColor : dispColor); cUp0.replace("#",""); cUp0.toUpperCase(); String mKey = (lastTagMatId.length() == 5 ? lastTagMatId : (spoolData.length() >= 17 ? spoolData.substring(12, 17) : "")) + "_" + cUp0 + "_" + sn;
  String pref = mKey + "=";
  int found = 0;
  while (f.available()) {
    String ln = f.readStringUntil('\n'); ln.trim();
    if (ln.startsWith(pref)) { found = ln.substring(pref.length()).toInt(); break; }
  }
  f.close();
  return found;
}

void saveFactorySerialMap(const String &sn, int sid) {
  if (sn.length() != 6 || sid <= 0) return; String cUp0 = (lastTagColor.length() == 6 ? lastTagColor : dispColor); cUp0.replace("#",""); cUp0.toUpperCase(); String mKey = (lastTagMatId.length() == 5 ? lastTagMatId : (spoolData.length() >= 17 ? spoolData.substring(12, 17) : "")) + "_" + cUp0 + "_" + sn;
  String out = "";
  if (LittleFS.exists("/factory_map.txt")) {
    File f = LittleFS.open("/factory_map.txt", "r");
    if (f) {
      String pref = mKey + "=";
      while (f.available()) {
        String ln = f.readStringUntil('\n'); ln.trim();
        if (ln.length() > 0 && !ln.startsWith(pref)) out += ln + "\n";
      }
      f.close();
    }
  }
  out += mKey + "=" + String(sid) + "\n";
  File wf = LittleFS.open("/factory_map.txt", "w");
  if (wf) { wf.print(out); wf.close(); }
}

bool lookupSpoolmanByIdCpp(int sid, bool updateNameFromSm = false) {
  if (sid <= 0 || WiFi.status() != WL_CONNECTED || SPOOLMAN_HOST.length() == 0) return false;
  WiFiClient client; HTTPClient http; http.setTimeout(2000);
  if (!http.begin(client, getSpoolmanBaseUrl() + "/api/v1/spool/" + String(sid))) return false;
  int code = http.GET();
  if (code != 200) { http.end(); return false; }
  String body = http.getString();
  http.end();
  float rem = extractJsonNumberField(body, "remaining_weight", 0);
  int filPos = body.indexOf("\"filament\"");
  int basePos = (filPos >= 0) ? filPos : 0;
  String fName = extractJsonStringField(body, "name", basePos);
  int venPos = body.indexOf("\"vendor\"", basePos);
  String vName = (venPos >= 0) ? extractJsonStringField(body, "name", venPos) : "";
  dispSpoolId = sid;
  if (rem >= 0.0f) {
    dispSpoolRemG = rem;
    String baseSize = dispSize;
    int slashIdx = baseSize.indexOf('/');
    if (slashIdx >= 0) baseSize = baseSize.substring(slashIdx + 1);
    baseSize.replace(" ", ""); baseSize.toLowerCase();
    dispSize = String((int)round(rem)) + "g / " + baseSize;
  }
  if (updateNameFromSm && fName.length() > 0) {
    if (vName.length() > 0) dispBrand = vName;
    dispType = fName;
  }
  return true;
}

bool lookupSpoolmanDirectCpp(const String &matId, bool updateNameFromSm = true) {
  dispSpoolRemG = -1.0f;
  if (dispSpoolId > 0 && lookupSpoolmanByIdCpp(dispSpoolId, updateNameFromSm)) return true;
  if (WiFi.status() != WL_CONNECTED || SPOOLMAN_HOST.length() == 0) return false;

  WiFiClient client;
  HTTPClient http;
  http.useHTTP10(true);
  http.setTimeout(3000);
  if (!http.begin(client, getSpoolmanBaseUrl() + "/api/v1/spool")) return false;
  int code = http.GET();
  if (code != 200) { http.end(); return false; }

  WiFiClient *stream = http.getStreamPtr();
  bool matched = false;
  String foundBrand = "Generic";
  String foundName  = "ID " + matId;
  float foundRemG   = -1.0f;
  int foundSpoolId  = 0;
  String targetHex  = dispColor;
  targetHex.replace("#", "");
  targetHex.toUpperCase();

  int depth = 0;
  bool inStr = false, esc = false;
  String obj = "";
  obj.reserve(1024);

  auto evalObj = [&]() {
    if (obj.indexOf("\"archived\":true") >= 0 || obj.indexOf("\"archived\": true") >= 0) return;
    int filPos = obj.indexOf("\"filament\"");
    if (filPos < 0) return;
    String cHex = extractJsonStringField(obj, "color_hex", filPos);
    cHex.replace("#", ""); cHex.toUpperCase();
    int cDist = 0;
    if (targetHex.length() == 6 && cHex.length() == 6) {
      long tVal = strtol(targetHex.c_str(), NULL, 16);
      long cVal = strtol(cHex.c_str(), NULL, 16);
      int dr = ((tVal >> 16) & 0xFF) - ((cVal >> 16) & 0xFF);
      int dg = ((tVal >> 8) & 0xFF) - ((cVal >> 8) & 0xFF);
      int db = (tVal & 0xFF) - (cVal & 0xFF);
      cDist = dr*dr + dg*dg + db*db;
      bool hasLot = (lastTagSerial.length() == 6 && (obj.indexOf("\"lot_nr\":\"" + lastTagSerial + "\"") >= 0 || obj.indexOf("\"lot_nr\": \"" + lastTagSerial + "\"") >= 0)); if (cDist > (hasLot ? 25000 : 3600)) return;
    }

    bool idMatch = (matId.length() == 5 && obj.indexOf(matId) >= 0);
    String vName = "";
    int venPos = obj.indexOf("\"vendor\"", filPos);
    if (venPos >= 0) vName = extractJsonStringField(obj, "name", venPos);
    bool brandMatch = (dispBrand.length() > 0 && dispBrand != "Generic" && vName.equalsIgnoreCase(dispBrand));
    if (!idMatch && !brandMatch) return;

    String preFil = obj.substring(0, filPos);
    float sidF = extractJsonNumberField(preFil, "id", 0);
    if (sidF <= 0.0f) {
      int postFil = obj.indexOf("}", filPos);
      if (venPos >= 0 && postFil >= 0) postFil = obj.indexOf("}", postFil + 1);
      if (postFil >= 0) sidF = extractJsonNumberField(obj, "id", postFil);
    }
    int candSid = (sidF > 0.0f && sidF < 100000.0f) ? (int)round(sidF) : 0;
    if (!matched || (candSid > 0 && (foundSpoolId == 0 || candSid < foundSpoolId))) {
      matched = true;
      if (candSid > 0) foundSpoolId = candSid;
      float rem = extractJsonNumberField(obj, "remaining_weight", 0);
      if (rem >= 0.0f) foundRemG = rem;
      String fName = extractJsonStringField(obj, "name", filPos);
      if (fName.length() > 0) foundName = fName;
      if (vName.length() > 0) foundBrand = vName;
    }
  };

  unsigned long startMs = millis();
  while ((http.connected() || stream->available()) && (millis() - startMs < 5000)) {
    while (stream->available()) {
      char ch = (char)stream->read();
      if (depth == 0) {
        if (ch == '{') { depth = 1; obj = "{"; inStr = false; esc = false; }
        continue;
      }
      if (obj.length() < 1600) obj += ch;
      if (esc) { esc = false; continue; }
      if (ch == '\\' && inStr) { esc = true; continue; }
      if (ch == '"') { inStr = !inStr; continue; }
      if (!inStr) {
        if (ch == '{') depth++;
        else if (ch == '}') {
          depth--;
          if (depth == 0) { evalObj(); obj = ""; }
        }
      }
    }
    if (!stream->available()) delay(5);
  }
  http.end();

  if (matched) {
    if (updateNameFromSm) {
      dispBrand = foundBrand;
      dispType  = foundName + " (" + matId + ")";
      File f = LittleFS.open("/idmap.txt", "a");
      if (f) { f.println(matId + "|" + foundBrand + "|" + foundName); f.close(); }
    }
    if (foundSpoolId > 0) {
      dispSpoolId = foundSpoolId;
      if (lastTagSerial.length() == 6) saveFactorySerialMap(lastTagSerial, foundSpoolId);
    }
    if (foundRemG >= 0.0f) {
      dispSpoolRemG = foundRemG;
      String baseSize = dispSize;
      int sIdx2 = baseSize.indexOf('/');
      if (sIdx2 >= 0) baseSize = baseSize.substring(sIdx2 + 1);
      baseSize.replace(" ", ""); baseSize.toLowerCase();
      dispSize = String((int)round(foundRemG)) + "g / " + baseSize;
    }
    Serial.println("Spoolman live match #" + String(dispSpoolId) + ": " + foundBrand + " - " + foundName + " (" + dispSize + ")");
  }
  return matched;
}
void lookupMaterialInDb(const String &matId) {
  if (LittleFS.exists("/idmap.txt")) {
    File f = LittleFS.open("/idmap.txt", "r");
    if (f) {
      String prefix = matId + "|";
      while (f.available()) {
        String line = f.readStringUntil('\n');
        line.trim();
        if (line.startsWith(prefix)) {
          int sep1 = line.indexOf('|');
          int sep2 = line.indexOf('|', sep1 + 1);
          if (sep1 != -1 && sep2 != -1) {
            dispBrand = line.substring(sep1 + 1, sep2);
            dispType  = line.substring(sep2 + 1) + " (" + matId + ")";
            f.close();
            lookupSpoolmanDirectCpp(matId, false); // Fetch remaining weight live from Spoolman
            return;
          }
        }
      }
      f.close();
    }
  }

  // Not found in /idmap.txt -> look it up live in Spoolman
  if (!lookupSpoolmanDirectCpp(matId, true)) {
    dispBrand = "Unknown";
    dispType  = "ID: " + matId;
  }
}

int getBatteryPercent() {
  if (BAT_PIN < 0) return -1;
  uint32_t mv = 0;
  for (int i = 0; i < 8; i++) {
    mv += analogReadMilliVolts(BAT_PIN);
    delay(2);
  }
  float batVolt = (mv / 8.0f) * 2.0f / 1000.0f; // Factor of 2 due to the 1:1 voltage divider
  if (batVolt < 2.5f) return -1; // No battery connected / pin floating
  int pct = (int)((batVolt - 3.30f) / (4.20f - 3.30f) * 100.0f);
  if (pct > 100) pct = 100;
  if (pct < 0) pct = 0;
  return pct;
}

void drawBatteryIcon(int x, int y, int pct) {
  if (pct < 0) return;
  uint16_t col = (pct > 30) ? ST77XX_WHITE : ((pct > 15) ? tft.color565(255, 200, 0) : tft.color565(255, 80, 80));
  tft.drawRoundRect(x, y, 26, 13, 2, col);
  tft.fillRect(x + 26, y + 3, 3, 7, col);
  int fillW = (pct * 22) / 100;
  if (fillW > 0) tft.fillRect(x + 2, y + 2, fillW, 9, col);

  tft.setFont(&FreeSans9pt7b);
  tft.setTextColor(col);
  tft.setCursor(x - 38, y + 12);
  tft.print(String(pct) + "%");
}

void printCenteredInBox(const String &txt, int boxX, int boxW, int y, const GFXfont *font, uint16_t color) {
  tft.setFont(font);
  tft.setTextColor(color);
  int16_t x1, y1;
  uint16_t w, h;
  tft.getTextBounds(txt, 0, y, &x1, &y1, &w, &h);
  tft.setCursor(boxX + (boxW - w) / 2, y);
  tft.print(txt);
}

unsigned long statusClearMs = 0;

void flashStatusBanner(uint16_t flashCol) {
  wakeDisplay();
  if (DISPLAY_ROTATION == 1 || DISPLAY_ROTATION == 3) {
    tft.fillRoundRect(10, 173, 176, 61, 6, flashCol);
  } else {
    tft.fillRoundRect(8, 233, 224, 36, 6, flashCol);
  }
  delay(120);
}

void updateDisplay() {
  uint16_t bgCol      = tft.color565(24, 28, 36);
  uint16_t cardCol    = tft.color565(38, 44, 56);
  uint16_t borderCol  = tft.color565(65, 75, 92);
  uint16_t labelCol   = tft.color565(160, 174, 192);
  uint16_t readBadge  = tft.color565(34, 139, 87);
  uint16_t writeBadge = tft.color565(200, 45, 45);
  bool writeAct       = isWriteActive();
  int batPct          = getBatteryPercent();

  wakeDisplay();
  updateLed(writeAct);
  tft.fillScreen(bgCol);

  // Separate material name and ID
  String matName = dispType;
  String matIdBadge = "";
  int pOpen = dispType.lastIndexOf('(');
  int pClose = dispType.lastIndexOf(')');
  if (pOpen != -1 && pClose > pOpen) {
    matName = dispType.substring(0, pOpen);
    matName.trim();
    matIdBadge = "ID: " + dispType.substring(pOpen + 1, pClose);
  }

  String hexUpper = dispColor;
  hexUpper.replace("#", "");
  hexUpper.toUpperCase();
  uint16_t spoolCol = hexTo565(dispColor);
  bool isStatusErr = (dispMsgColor == ST77XX_RED);
  bool isStatusOk  = (dispMsgColor == tft.color565(46, 125, 50));
  uint16_t statusBgCol  = isStatusErr ? tft.color565(195, 35, 35) : (isStatusOk ? tft.color565(34, 139, 87) : cardCol);
  uint16_t statusTxtCol = (isStatusErr || isStatusOk) ? ST77XX_WHITE : tft.color565(180, 192, 208);
  uint16_t eraseBadge = tft.color565(230, 110, 0);
  uint16_t headerCol  = eraseMode ? eraseBadge : (writeAct ? writeBadge : readBadge);

    if (DISPLAY_ROTATION == 1 || DISPLAY_ROTATION == 3) {
    // ================= LANDSCAPE (320 x 240) mit Touch-Button unten rechts =================
    // 1. Header (y = 6, H = 28)
    tft.fillRoundRect(10, 6, 300, 28, 6, headerCol);
    String modeTxt = eraseMode ? "ERASE TAG" : ((lastHwState == LOW || touchBtnPressed) ? "WRITE (BTN)" : (writeAct ? "WRITE MODE" : "READ MODE"));
    int hdrW = (batPct >= 0) ? 215 : 300;
    printCenteredInBox(modeTxt, 10, hdrW, 25, &FreeSansBold9pt7b, ST77XX_WHITE);
    if (batPct >= 0) drawBatteryIcon(274, 13, batPct);

    // 2. BRAND (y = 39, H = 38)
    tft.fillRoundRect(10, 39, 204, 38, 6, cardCol);
    tft.drawRoundRect(10, 39, 204, 38, 6, borderCol);
    tft.setFont(&FreeSans9pt7b); tft.setTextColor(labelCol); tft.setCursor(18, 54); tft.print("BRAND"); if (dispSpoolId > 0) { String smTag = "SM #" + String(dispSpoolId); int16_t bx1,by1; uint16_t bw,bh; tft.getTextBounds(smTag, 0, 54, &bx1, &by1, &bw, &bh); tft.setTextColor(tft.color565(74, 222, 128)); tft.setCursor(206 - bw, 54); tft.print(smTag); }
    tft.setFont(&FreeSansBold9pt7b); tft.setTextColor(ST77XX_WHITE); tft.setCursor(18, 72);
    tft.print(dispBrand.length() > 17 ? dispBrand.substring(0, 16) + ".." : dispBrand);

    // 3. MATERIAL + ID (y = 82, H = 52)
    tft.fillRoundRect(10, 82, 204, 52, 6, cardCol);
    tft.drawRoundRect(10, 82, 204, 52, 6, borderCol);
    tft.setFont(&FreeSans9pt7b); tft.setTextColor(labelCol); tft.setCursor(18, 97); tft.print("MATERIAL");
    if (matIdBadge != "") {
      tft.setTextColor(tft.color565(130, 180, 255)); tft.setCursor(132, 97); tft.print(matIdBadge);
    }
    tft.setFont(&FreeSansBold9pt7b); tft.setTextColor(ST77XX_WHITE); tft.setCursor(18, 121);
    tft.print(matName.length() > 18 ? matName.substring(0, 17) + ".." : matName);

    // 4. SIZE (y = 139, H = 28)
    tft.fillRoundRect(10, 139, 204, 28, 6, cardCol);
    tft.drawRoundRect(10, 139, 204, 28, 6, borderCol);
    tft.setFont(&FreeSans9pt7b); tft.setTextColor(labelCol); tft.setCursor(18, 158); tft.print("SIZE:");
    tft.setFont(&FreeSansBold9pt7b); tft.setTextColor(ST77XX_WHITE); tft.setCursor(74, 158); tft.print(dispSize);

    // 5. COLOR rechts (y = 39, H = 128)
    tft.fillRoundRect(222, 39, 88, 128, 6, cardCol);
    tft.drawRoundRect(222, 39, 88, 128, 6, borderCol);
    tft.setFont(&FreeSans9pt7b); tft.setTextColor(labelCol); tft.setCursor(238, 55); tft.print("COLOR");
    tft.fillRoundRect(232, 63, 68, 76, 6, spoolCol);
    tft.drawRoundRect(232, 63, 68, 76, 6, ST77XX_WHITE);
    tft.setFont(&FreeSans9pt7b); tft.setTextColor(ST77XX_WHITE); tft.setCursor(231, 160); tft.print("#" + hexUpper);

    // 6. STATUS UNTEN LINKS (x = 10, y = 173, W = 176, H = 61)
    tft.fillRoundRect(10, 173, 176, 61, 6, statusBgCol);
    if (!isStatusErr && !isStatusOk) tft.drawRoundRect(10, 173, 176, 61, 6, borderCol);
    String m = dispMsg.length() > 16 ? dispMsg.substring(0, 15) + ".." : dispMsg;
    printCenteredInBox(m, 10, 176, 209, &FreeSansBold9pt7b, statusTxtCol);

    // 7. TOUCH-BUTTON UNTEN RECHTS (x = 192, y = 173, W = 118, H = 61)
    uint16_t btnBg = (touchBtnPressed && !btnWriteConsumed) ? writeBadge : tft.color565(55, 68, 90);
    tft.fillRoundRect(192, 173, 118, 61, 8, btnBg);
    tft.drawRoundRect(192, 173, 118, 61, 8, ST77XX_WHITE);
    if (touchBtnPressed && !btnWriteConsumed) {
      printCenteredInBox("RELEASE", 192, 118, 198, &FreeSansBold9pt7b, ST77XX_WHITE);
      printCenteredInBox("-> READ", 192, 118, 220, &FreeSans9pt7b, ST77XX_WHITE);
    } else {
      printCenteredInBox("HOLD FOR", 192, 118, 198, &FreeSansBold9pt7b, ST77XX_WHITE);
      printCenteredInBox("WRITE", 192, 118, 220, &FreeSansBold9pt7b, ST77XX_WHITE);
    }
    } else {
    // ================= PORTRAIT (240 x 320) mit Touch-Button unten =================
    // 1. Header (y = 6, H = 30)
    tft.fillRoundRect(8, 6, 224, 30, 6, headerCol);
    String modeTxt = eraseMode ? "ERASE TAG" : (writeAct ? ((lastHwState == LOW || touchBtnPressed) ? "WRITE (BTN)" : "WRITE MODE") : "READ MODE");
    int hdrW = (batPct >= 0) ? 145 : 224;
    printCenteredInBox(modeTxt, 8, hdrW, 27, &FreeSansBold9pt7b, ST77XX_WHITE);
    if (batPct >= 0) drawBatteryIcon(198, 14, batPct);

    // 2. BRAND (y = 41, H = 42)
    tft.fillRoundRect(8, 41, 224, 42, 6, cardCol);
    tft.drawRoundRect(8, 41, 224, 42, 6, borderCol);
    tft.setFont(&FreeSans9pt7b); tft.setTextColor(labelCol); tft.setCursor(16, 56); tft.print("BRAND"); if (dispSpoolId > 0) { String smTag = "SM #" + String(dispSpoolId); int16_t bx1,by1; uint16_t bw,bh; tft.getTextBounds(smTag, 0, 56, &bx1, &by1, &bw, &bh); tft.setTextColor(tft.color565(74, 222, 128)); tft.setCursor(224 - bw, 56); tft.print(smTag); }
    tft.setFont(&FreeSansBold9pt7b); tft.setTextColor(ST77XX_WHITE); tft.setCursor(16, 76);
    tft.print(dispBrand.length() > 19 ? dispBrand.substring(0, 18) + ".." : dispBrand);

    // 3. MATERIAL + ID (y = 88, H = 48)
    tft.fillRoundRect(8, 88, 224, 48, 6, cardCol);
    tft.drawRoundRect(8, 88, 224, 48, 6, borderCol);
    tft.setFont(&FreeSans9pt7b); tft.setTextColor(labelCol); tft.setCursor(16, 103); tft.print("MATERIAL");
    if (matIdBadge != "") {
      tft.setTextColor(tft.color565(130, 180, 255)); tft.setCursor(148, 103); tft.print(matIdBadge);
    }
    tft.setFont(&FreeSansBold9pt7b); tft.setTextColor(ST77XX_WHITE); tft.setCursor(16, 127);
    tft.print(matName.length() > 19 ? matName.substring(0, 18) + ".." : matName);

    // 4. SIZE (y = 141, H = 30)
    tft.fillRoundRect(8, 141, 224, 30, 6, cardCol);
    tft.drawRoundRect(8, 141, 224, 30, 6, borderCol);
    tft.setFont(&FreeSans9pt7b); tft.setTextColor(labelCol); tft.setCursor(16, 161); tft.print("SIZE:");
    tft.setFont(&FreeSansBold9pt7b); tft.setTextColor(ST77XX_WHITE); tft.setCursor(76, 161); tft.print(dispSize);

    // 5. COLOR (y = 176, H = 52)
    tft.fillRoundRect(8, 176, 224, 52, 6, cardCol);
    tft.drawRoundRect(8, 176, 224, 52, 6, borderCol);
    tft.setFont(&FreeSans9pt7b); tft.setTextColor(labelCol); tft.setCursor(16, 195); tft.print("COLOR");
    tft.setFont(&FreeSansBold9pt7b); tft.setTextColor(ST77XX_WHITE); tft.setCursor(16, 218); tft.print("#" + hexUpper);
    tft.fillRoundRect(148, 182, 74, 40, 6, spoolCol);
    tft.drawRoundRect(148, 182, 74, 40, 6, ST77XX_WHITE);

    // 6. STATUS BANNER (y = 233, H = 36)
    tft.fillRoundRect(8, 233, 224, 36, 6, statusBgCol);
    if (!isStatusErr && !isStatusOk) tft.drawRoundRect(8, 233, 224, 36, 6, borderCol);
    String m = dispMsg.length() > 21 ? dispMsg.substring(0, 20) + ".." : dispMsg;
    printCenteredInBox(m, 8, 224, 256, &FreeSansBold9pt7b, statusTxtCol);

    // 7. TOUCH-BUTTON UNTEN (y = 275, H = 39) -> ersetzt MODE_PIN 0
    uint16_t btnBg = (touchBtnPressed && !btnWriteConsumed) ? writeBadge : tft.color565(55, 68, 90);
    tft.fillRoundRect(8, 275, 224, 39, 8, btnBg);
    tft.drawRoundRect(8, 275, 224, 39, 8, ST77XX_WHITE);
    String btnLabel = (touchBtnPressed && !btnWriteConsumed) ? "RELEASE -> READ" : "HOLD FOR WRITE";
    printCenteredInBox(btnLabel, 8, 224, 300, &FreeSansBold9pt7b, ST77XX_WHITE);
  }
}

void setup() {
  Serial.begin(115200);
  
  
  
  
  
  
  
  
  lastActivityMs = millis();

  // 1. Display starten & Spiegelung/Farben für das 2-USB-Board korrigieren
  pinMode(8, OUTPUT); digitalWrite(8, HIGH);
  tft.init(240, 320);
  tft.invertDisplay(false);          // Behebt die falschen/invertierten Farben
  uint8_t madctl = 0x40 | 0x08;      // Behebt Spiegelung (Rotation 2) + BGR-Farben
  tft.sendCommand(0x36, &madctl, 1); // Setzt Ausrichtung direkt (ersetzt setRotation)

  // 2. Touchscreen starten (XPT2046 über VSPI)
  
  ts.begin(touchSpi);
  ts.setRotation(DISPLAY_ROTATION);

  Serial.println("ESP32 PN532 setup started");
  pinMode(MODE_PIN, INPUT_PULLUP);
  lastHwState = digitalRead(MODE_PIN);

  LittleFS.begin(true); if (LittleFS.exists("/factory_map.txt")) { File tf = LittleFS.open("/factory_map.txt", "r"); String ts = tf ? tf.readString() : ""; if (tf) tf.close(); if (ts.indexOf("=1\n") >= 0 || ts.indexOf("=1\r") >= 0) LittleFS.remove("/factory_map.txt"); }
  loadConfig();
  updateDisplay();
  beepMode(!isWriteActive());

  // 3. I2C auf die freien Pins (27, 22) legen & PN532 starten
  Wire.begin(4, 5);
  nfc.begin();
  uint32_t versiondata = nfc.getFirmwareVersion();
  if (!versiondata) {
    Serial.println("PN532 not found! Check the I2C switch and wiring.");
  } else {
    Serial.printf("PN532 found (chip PN5%02X)\n", (versiondata >> 24) & 0xFF);
    nfc.SAMConfig();
  }

  memset(key, 0xFF, 6);
  if (AP_SSID == "" || AP_PASS == "") {
    AP_SSID = "K2_RFID";
    AP_PASS = "password";
  }

  bool connectedToHome = false;
  if (WIFI_SSID != "" && WIFI_PASS != "") {
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.setAutoReconnect(true);
    WiFi.hostname(WIFI_HOSTNAME);
    WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
    WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
    WiFi.begin(WIFI_SSID.c_str(), WIFI_PASS.c_str());
    unsigned long startAttempt = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - startAttempt < 15000) {
      delay(500);
    }
    if (WiFi.status() == WL_CONNECTED) {
      connectedToHome = true;
      Serial.print("ESP32 home network IP: ");
      Serial.println(WiFi.localIP());
      Serial.printf("Wi-Fi signal strength (RSSI): %d dBm\n", WiFi.RSSI());
    }
  }

  if (!connectedToHome) {
    WiFi.mode(WIFI_AP);
    WiFi.setSleep(false);
    WiFi.softAPConfig(Server_IP, Server_IP, Subnet_Mask);
    bool apStarted = WiFi.softAP(AP_SSID.c_str(), AP_PASS.c_str());
    Serial.printf("AP fallback started: %s | Name: %s | IP: %s\n", apStarted ? "yes" : "no", AP_SSID.c_str(), WiFi.softAPIP().toString().c_str());
  }

  if (WIFI_HOSTNAME != "") {
    String mdnsHost = WIFI_HOSTNAME;
    mdnsHost.replace(".local", "");
    MDNS.begin(mdnsHost.c_str());
  }

  if (spoolData.length() >= 34) { unsigned long wMs = millis(); while (WiFi.status() != WL_CONNECTED && millis() - wMs < 4000) delay(100); lookupSpoolmanDirectCpp(spoolData.substring(12, 17), dispType.startsWith("ID:")); updateDisplay(); }
  webServer.on("/factory_map", HTTP_GET, []() { String res = "ACTIVE=" + String(dispSpoolId) + "\n"; if (LittleFS.exists("/factory_map.txt")) { File f = LittleFS.open("/factory_map.txt", "r"); if (f) { res += f.readString(); f.close(); } } webServer.send(200, "text/plain", res); });
  webServer.on("/config", HTTP_GET, handleConfig);
  webServer.on("/index.html", HTTP_GET, handleIndex);
  webServer.on("/", HTTP_GET, handleIndex);
  webServer.on("/material_database.json", HTTP_GET, handleDb);
  webServer.on("/spoolman", HTTP_GET, handleSpoolman);
  webServer.on("/spoolman/add", HTTP_POST, handleSpoolmanAdd);
  webServer.on("/mode", HTTP_GET, handleModeGet);
  webServer.on("/mode", HTTP_POST, handleModePost);
  webServer.on("/config", HTTP_POST, handleConfigP);
  webServer.on("/spooldata", HTTP_POST, handleSpoolData);
  webServer.on("/display", HTTP_POST, handleDisplayUpdate);
  webServer.on("/idmap", HTTP_POST, []() {
    if (webServer.hasArg("map")) {
      File f = LittleFS.open("/idmap.txt", "w");
      if (f) {
        f.print(webServer.arg("map"));
        f.close();
      }
      webServer.send(200, "text/plain", "OK");
    } else {
      webServer.send(400, "text/plain", "Missing map");
    }
  });
  webServer.on("/favicon.ico", HTTP_GET, []() { webServer.send(204); });
  webServer.on("/update.html", HTTP_POST, []() {
  webServer.send(200, "text/plain", upMsg);
    delay(1000);
    ESP.restart();
  }, []() { handleFwUpdate(); });
  webServer.on("/updatedb.html", HTTP_POST, []() {
    webServer.send(200, "text/plain", upMsg);
  }, []() { handleDbUpdate(); });
    webServer.on("/resetdb", HTTP_POST, []() {
    if (LittleFS.exists("/matdb.gz")) LittleFS.remove("/matdb.gz");
    if (LittleFS.exists("/idmap.txt")) LittleFS.remove("/idmap.txt");
    webServer.send(200, "text/plain", "Database reset to factory default!");
  });
  webServer.onNotFound(handle404);
  webServer.begin();
}

void handleTouch() {
  static unsigned long lastPollMs = 0;
  static unsigned long lastReleaseMs = 0;

  // Nur alle 30 ms abfragen -> lässt dem PN532 genug Zeit in loop()
  if (millis() - lastPollMs < 30) return;
  lastPollMs = millis();

  bool touching = false;
  TS_Point p;
  if (ts.touched()) {
    p = ts.getPoint();
    // Druck-Filter (z > 300): verhindert Geister-Touches durch Rauschen auf GPIO 36
    if (p.z > 300 && p.x > 100 && p.y > 100) {
      touching = true;
    }
  }

  if (touching) {
    lastReleaseMs = millis();
    int tx, ty;
    bool hitButton = false;

    if (DISPLAY_ROTATION == 1 || DISPLAY_ROTATION == 3) {
      tx = constrain(map(p.x, 200, 3800, 0, 320), 0, 319);
      ty = constrain(map(p.y, 240, 3800, 0, 240), 0, 239);
      hitButton = (tx >= 185 && ty >= 165);
    } else {
      tx = constrain(map(p.x, 3800, 200, 0, 240), 0, 239);
      ty = constrain(map(p.y, 3800, 240, 0, 320), 0, 319);
      hitButton = (ty >= 265);
    }

    if (isDisplayDimmed) {
      wakeDisplay();
      return;
    }
    wakeDisplay();

    if (hitButton && !touchBtnPressed) {
      touchBtnPressed = true;
      Serial.printf("Touch-Button: PRESSED (tx=%d, ty=%d, z=%d)\n", tx, ty, p.z);
      updateDisplay();
    }
  } else {
    if (touchBtnPressed && (millis() - lastReleaseMs > 80)) {
      touchBtnPressed = false;
      btnWriteConsumed = false;
      Serial.println("Touch-Button: RELEASED (Active Mode: READ)");
      updateDisplay();
    }
  }
}

unsigned long extLastSeenMs = 0;
int extActiveSyncedSid = 0;

void syncExternalSpoolToPrinter(int sid) {
  if (WiFi.status() != WL_CONNECTED || PRINTER_HOSTNAME.length() == 0) return;
  String pHost = PRINTER_HOSTNAME; pHost.trim();
  if (!pHost.startsWith("http")) pHost = "http://" + pHost;
  int portPos = pHost.indexOf(':', 7);
  if (portPos >= 0) pHost = pHost.substring(0, portPos);
  String cleanType = dispType;
  int pIdx = cleanType.indexOf(" (");
  if (pIdx > 0) cleanType = cleanType.substring(0, pIdx);
  String col = dispColor; col.replace("#", "");
  WiFiClient cl; HTTPClient http; http.setTimeout(2500);
  if (http.begin(cl, pHost + ":8088/api/ext_spool")) {
    http.addHeader("Content-Type", "application/json");
    String body = "{\"spool_id\":" + String(sid) + ",\"brand\":\"" + dispBrand + "\",\"type\":\"" + cleanType + "\",\"color\":\"" + col + "\",\"rem_g\":" + String(dispSpoolRemG > 0 ? dispSpoolRemG : 0, 1) + "}";
    http.POST(body);
    http.end();
  }
  extActiveSyncedSid = sid;
  digitalWrite(8, sid > 0 ? LOW : HIGH);
  Serial.println(sid > 0 ? ("ExtSpool staged on K1C: #" + String(sid) + " (" + cleanType + ")") : "ExtSpool cleared on K1C");
}
void loop() {
  if (extActiveSyncedSid != 0 && extLastSeenMs > 0 && (millis() - extLastSeenMs > 20000UL)) {
    int prevSid = extActiveSyncedSid;
    extLastSeenMs = 0;
    syncExternalSpoolToPrinter(0);
    if (WiFi.status() == WL_CONNECTED && SPOOLMAN_HOST.length() > 0 && prevSid > 0) {
      WiFiClient cl3; HTTPClient http3; http3.setTimeout(2500);
      if (http3.begin(cl3, getSpoolmanBaseUrl() + "/api/v1/spool/" + String(prevSid))) {
        http3.addHeader("Content-Type", "application/json");
        http3.sendRequest("PATCH", "{\"location\":\"Regal\"}");
        http3.end();
      }
    }
  }
  // =========================================================================
  // 1. TASTER, WEBSERVER & DISPLAY-TIMER (Auto-Dim / Status-Reset / Akku)
  // =========================================================================
  updateHwSwitch();
  webServer.handleClient();
  handleTouch();

  // Dim display after 30s of inactivity
  if (!isDisplayDimmed && (millis() - lastActivityMs > DIM_TIMEOUT_MS)) {
    isDisplayDimmed = true;
    
  }

  // Reset colored status badge to neutral "Ready" after 4s
  if (statusClearMs > 0 && millis() > statusClearMs) {
    statusClearMs = 0;
    dispMsg = "Ready";
    dispMsgColor = ST77XX_WHITE;
    uint16_t cardCol   = tft.color565(38, 44, 56);
    uint16_t borderCol = tft.color565(65, 75, 92);
    uint16_t txtCol    = tft.color565(180, 192, 208);
    if (DISPLAY_ROTATION == 1 || DISPLAY_ROTATION == 3) {
      tft.fillRoundRect(10, 173, 176, 61, 6, cardCol);
      tft.drawRoundRect(10, 173, 176, 61, 6, borderCol);
      printCenteredInBox(dispMsg, 10, 176, 209, &FreeSansBold9pt7b, txtCol);
    } else {
      tft.fillRoundRect(8, 233, 224, 36, 6, cardCol);
      tft.drawRoundRect(8, 233, 224, 36, 6, borderCol);
      printCenteredInBox(dispMsg, 8, 224, 256, &FreeSansBold9pt7b, txtCol);
    }

  }

  // Check battery indicator every 30s (without waking the display)
  static unsigned long lastBatCheck = 0;
  static int lastBatPct = -2;
  if (BAT_PIN >= 0 && millis() - lastBatCheck > 30000) {
    lastBatCheck = millis();
    int curBat = getBatteryPercent();
    if (curBat != lastBatPct) {
      lastBatPct = curBat;
      bool wasDim = isDisplayDimmed;
      updateDisplay();
      if (wasDim) {
        isDisplayDimmed = true;
        
      }
    }
  }

  // =========================================================================
  // 2. NFC TAG DETECTION & AUTHENTICATION (fast polling + retry)
  // =========================================================================
  static unsigned long lastNfcCheck = 0;
  static unsigned long lastTagTime = 0;
  if (millis() - lastTagTime < 1500) {
    return; // 1.5s cooldown after completed operation
  }
  if (millis() - lastNfcCheck < 80) {
    return; // Faster 80ms polling responds immediately when a tag approaches
  }
  lastNfcCheck = millis();

  uint8_t uid[7] = {0};
  uint8_t uidLength = 0;
  if (!nfc.readPassiveTargetID(PN532_MIFARE_ISO14443A, uid, &uidLength, 80)) {
    return;
  }

  if (uidLength != 4) {
    Serial.println("Unsupported card type");
    playTone(SPK_PIN, 400, 400);
    lastTagTime = millis();
    return;
  }

  encrypted = false;
  createKey(uid);

  // Authentication with 2 attempts (standard key & Creality key)
  bool authOk = false;
  for (int attempt = 0; attempt < 2 && !authOk; attempt++) {
    if (attempt > 0) {
      nfc.readPassiveTargetID(PN532_MIFARE_ISO14443A, uid, &uidLength, 80);
    }
    if (nfc.mifareclassic_AuthenticateBlock(uid, uidLength, 7, 0, key)) {
      authOk = true;
      encrypted = false;
    } else {
      if (nfc.readPassiveTargetID(PN532_MIFARE_ISO14443A, uid, &uidLength, 80) &&
          nfc.mifareclassic_AuthenticateBlock(uid, uidLength, 7, 0, ekey)) {
        authOk = true;
        encrypted = true;
      }
    }
  }

  static uint8_t authFailStreak = 0;
  if (!authOk) {
    authFailStreak++;
    if (authFailStreak < 3) {
      return; // Briefly wait while approaching until the tag is steady on the antenna
    }
    authFailStreak = 0;
    Serial.println("Both keys failed");
    if (!isWriteActive()) {
      lastReadData = "";
      lastReadStatus = "AUTH_FAIL";
      readSeq++;
    }
    playTone(SPK_PIN, 400, 150);
    delay(200);
    playTone(SPK_PIN, 400, 150);
    lastTagTime = millis();
    return;
  }
  authFailStreak = 0;

  // =========================================================================
  // 3. READ MODE WITH BLOCK RETRY
  // =========================================================================
    if (eraseMode) {
    uint8_t zeroBlk[16] = {0};
    bool eraseOk = true;
    for (uint8_t b = 4; b < 7; b++) {
      bool blkOk = false;
      for (int w = 0; w < 3; w++) {
        if (nfc.mifareclassic_WriteDataBlock(b, zeroBlk)) {
          blkOk = true;
          break;
        }
        delay(12);
      }
      if (!blkOk) eraseOk = false;
    }

    // Reset the sector trailer (block 7) to the standard key (FF FF FF FF FF FF)
    if (eraseOk && encrypted) {
      uint8_t trailer[16];
      if (nfc.mifareclassic_ReadDataBlock(7, trailer)) {
        for (int i = 0; i < 6; i++) {
          trailer[i] = 0xFF;
          trailer[10 + i] = 0xFF;
        }
        bool trOk = false;
        for (int w = 0; w < 3; w++) {
          if (nfc.mifareclassic_WriteDataBlock(7, trailer)) {
            trOk = true;
            break;
          }
          delay(12);
        }
        if (!trOk) eraseOk = false;
      } else {
        eraseOk = false;
      }
    }

    eraseMode = false;
    readMode = true;
    if (eraseOk) {
      Serial.println("Tag erased & reset to factory key!");
      dispBrand = "Empty Tag";
      dispType  = "Factory Reset";
      dispColor = "FFFFFF";
      dispSize  = "-";
      dispMsg   = "Tag Erased -> READ";
      dispMsgColor = tft.color565(46, 125, 50);
      statusClearMs = millis() + 4000;
      flashStatusBanner(ST77XX_WHITE);
      updateDisplay();
      beepMode(false);
    } else {
      Serial.println("Tag erase FAILED!");
      dispMsg   = "Erase FAILED!";
      dispMsgColor = ST77XX_RED;
      statusClearMs = millis() + 4000;
      flashStatusBanner(ST77XX_WHITE);
      updateDisplay();
      playTone(SPK_PIN, 400, 350);
    }
  } else if (!isWriteActive()) {
    String tagStr = "";
    bool readOk = true;
    for (uint8_t blockID = 4; blockID < 7; blockID++) {
      uint8_t buffer[16];
      bool blkOk = false;
      for (int r = 0; r < 3; r++) { // Up to 3 read attempts per block
        if (nfc.mifareclassic_ReadDataBlock(blockID, buffer)) {
          blkOk = true;
          break;
        }
        delay(10);
      }
      if (!blkOk) {
        readOk = false;
        break;
      }
      byte decData[16];
      if (encrypted) {
        aes.decrypt(1, buffer, decData);
      } else {
        memcpy(decData, buffer, 16);
      }
      for (int i = 0; i < 16; i++) {
        if (decData[i] >= 32 && decData[i] <= 126) tagStr += (char)decData[i];
      }
    }
    lastReadData = readOk ? tagStr : "";
    lastReadStatus = readOk ? "OK" : "READ_FAIL";
    readSeq++;
    Serial.println("Read Tag: " + lastReadData + " (" + lastReadStatus + ")");

    if (readOk && tagStr.length() >= 28) {
      String matId = tagStr.substring(12, 17); lastTagMatId = matId;
      dispColor = tagStr.substring(18, 24); lastTagColor = dispColor; lastTagColor.replace("#",""); lastTagColor.toUpperCase();
      dispSize  = lenToWeightCpp(tagStr.substring(24, 28));
      lastTagSerial = (tagStr.length() >= 34) ? tagStr.substring(28, 34) : "";
      String tagRes = (tagStr.length() >= 40) ? tagStr.substring(34, 40) : "";
      int tagSid = lastTagSerial.toInt();
      spoolData = tagStr; int mappedSid = lookupFactorySerialMap(lastTagSerial);
      if (mappedSid > 0) { dispSpoolId = mappedSid; }
      else if (tagRes == "534D00" && tagSid > 0 && tagSid < 100000) { dispSpoolId = tagSid; }
      else if (tagSid > 1 && tagSid < 100000) { dispSpoolId = tagSid; }
      else { dispSpoolId = 0; }
      dispSpoolRemG = -1.0f;
      lookupMaterialInDb(matId);
      spoolData = tagStr;
      dispMsg = "Read OK (" + matId + ")"; extLastSeenMs = millis(); int sendSid = (dispSpoolId > 0) ? dispSpoolId : -1; if (sendSid != extActiveSyncedSid) syncExternalSpoolToPrinter(sendSid);
      dispMsgColor = tft.color565(46, 125, 50);
    } else {
      dispMsg   = "Read FAILED!";
      dispMsgColor = ST77XX_RED;
    }
    statusClearMs = millis() + 4000;
    flashStatusBanner(ST77XX_WHITE);
    updateDisplay();

    if (readOk) {
      beepMode(true);
    } else {
      playTone(SPK_PIN, 400, 300);
    }

  // =========================================================================
  // 4. WRITE MODE & VERIFICATION WITH BLOCK RETRIES
  // =========================================================================
  } else {
    byte blockData[17];
    byte encData[16];
    int blockID = 4;
    bool writeOk = true;
    for (unsigned int i = 0; i < spoolData.length(); i += 16) {
      spoolData.substring(i, i + 16).getBytes(blockData, 17);
      if (blockID >= 4 && blockID < 7) {
        aes.encrypt(1, blockData, encData);
        bool blkWr = false;
        for (int w = 0; w < 3; w++) { // Up to 3 write attempts per block
          if (nfc.mifareclassic_WriteDataBlock(blockID, encData)) {
            blkWr = true;
            break;
          }
          delay(12);
        }
        if (!blkWr) writeOk = false;
      }
      blockID++;
    }
    if (writeOk && !encrypted) {
      uint8_t buffer[16];
      if (nfc.mifareclassic_ReadDataBlock(7, buffer)) {
        for (int i = 0; i < 6; i++) {
          buffer[i] = ekey[i];
          buffer[10 + i] = ekey[i];
        }
        bool trWr = false;
        for (int w = 0; w < 3; w++) {
          if (nfc.mifareclassic_WriteDataBlock(7, buffer)) {
            trWr = true;
            break;
          }
          delay(12);
        }
        if (!trWr) writeOk = false;
      } else {
        writeOk = false;
      }
    }

    // Direct readback & verification
    bool verifyOk = false;
    if (writeOk) {
      nfc.SAMConfig();
      delay(50);
      bool reAuthOk = false;
      for (int a = 0; a < 2 && !reAuthOk; a++) {
        if (nfc.readPassiveTargetID(PN532_MIFARE_ISO14443A, uid, &uidLength, 250) &&
            nfc.mifareclassic_AuthenticateBlock(uid, uidLength, 4, 0, ekey)) {
          reAuthOk = true;
        } else {
          delay(30);
        }
      }
      if (reAuthOk) {

        String verifyStr = "";
        bool readBackOk = true;
        for (uint8_t b = 4; b < 6; b++) {
          uint8_t rBuf[16];
          bool blkOk = false;
          for (int r = 0; r < 3; r++) {
            delay(10);
            if (nfc.mifareclassic_ReadDataBlock(b, rBuf)) {
              blkOk = true;
              break;
            }
          }
          if (!blkOk) {
            readBackOk = false;
            Serial.println("Verify read block failed: " + String(b));
            break;
          }
          byte decData[16];
          aes.decrypt(1, rBuf, decData);
          for (int i = 0; i < 16; i++) {
            if (decData[i] >= 32 && decData[i] <= 126) verifyStr += (char)decData[i];
          }
        }

        String expected = spoolData.substring(0, min((unsigned int)28, spoolData.length()));
        if (readBackOk && verifyStr.startsWith(expected)) {
          verifyOk = true;
        } else {
          Serial.println("Verify mismatch! Expected: " + expected + " | Got: " + verifyStr);
        }
      } else {
        Serial.println("Verify re-auth failed!");
      }
    } else {
      Serial.println("Initial write failed!");
    }

    if (verifyOk) {
      Serial.println("Tag written & verified OK!");
      readMode = true;
      if (lastHwState == LOW || touchBtnPressed) {
        btnWriteConsumed = true;
      }
      dispMsg = "Written -> READ";
      dispMsgColor = tft.color565(46, 125, 50);
      statusClearMs = millis() + 4000;
      flashStatusBanner(ST77XX_WHITE);
      updateDisplay();
      beepMode(false);
    } else {
      Serial.println("Tag write/verify FAILED!");
      dispMsg = "Write FAILED!";
      dispMsgColor = ST77XX_RED;
      statusClearMs = millis() + 4000;
      flashStatusBanner(ST77XX_WHITE);
      updateDisplay();
      playTone(SPK_PIN, 400, 350);
    }
  }

  lastTagTime = millis();
}

void createKey(uint8_t *uid4) {
  int x = 0;
  byte uid[16];
  byte bufOut[16];
  for (int i = 0; i < 16; i++) {
    if (x >= 4) x = 0;
    uid[i] = uid4[x];
    x++;
  }
  aes.encrypt(0, uid, bufOut);
  for (int i = 0; i < 6; i++) {
    ekey[i] = bufOut[i];
  }
}

void handleDisplayUpdate() {
  if (webServer.hasArg("brand")) dispBrand = webServer.arg("brand");
  if (webServer.hasArg("type"))  dispType  = webServer.arg("type");
  if (webServer.hasArg("size"))  dispSize  = webServer.arg("size");
  if (webServer.hasArg("color")) dispColor = webServer.arg("color");
  if (webServer.hasArg("msg")) {
    dispMsg = webServer.arg("msg");
    dispMsgColor = tft.color565(46, 125, 50);
  }
  updateDisplay();
  webServer.send(200, "text/plain", "OK");
}

void handleModeGet() {
  updateHwSwitch();
  bool activeWrite = isWriteActive();
  int batPct = getBatteryPercent();
  String curModeStr = eraseMode ? "erase" : (activeWrite ? "write" : "read");
  String json = "{\"mode\":\"" + curModeStr + "\",";
  json += "\"setupMode\":\"" + String(readMode ? "read" : "write") + "\",";
  json += "\"hwPressed\":" + String(lastHwState == LOW ? "true" : "false") + ",";
  json += "\"bat\":" + String(batPct) + ",";
  json += "\"seq\":" + String(readSeq) + ",";
  json += "\"status\":\"" + lastReadStatus + "\",";
  json += "\"data\":\"" + lastReadData + "\"}";
  webServer.send(200, "application/json", json);
}

void handleModePost() {
  if (webServer.hasArg("mode")) {
    String m = webServer.arg("mode");
    if (m == "erase") {
      eraseMode = true;
      readMode = true;
      updateDisplay();
      beepMode(false);
      Serial.println("Einmal-Modus aktiviert: TAG LOESCHEN (ERASE)");
      webServer.send(200, "text/plain", "erase");
      return;
    }
    eraseMode = false;
    readMode = (m == "read");
    saveConfig();
    updateDisplay();
    beepMode(!isWriteActive());
    Serial.printf("Setup-Modus gespeichert: %s\n", readMode ? "LESEN" : "SCHREIBEN");
    webServer.send(200, "text/plain", readMode ? "read" : "write");
  } else {
    webServer.send(400, "text/plain", "Missing mode");
  }
}

void handleIndex() {
  webServer.send_P(200, "text/html", indexData);
}

void handle404() {
  webServer.send(404, "text/plain", "Not Found");
}

void handleConfig() {
  String htmStr = AP_SSID + "|-|" + WIFI_SSID + "|-|" + WIFI_HOSTNAME + "|-|" + PRINTER_HOSTNAME + "|-|" + SPOOLMAN_HOST + "|-|" + SPOOLMAN_PORT;
  webServer.setContentLength(htmStr.length());
  webServer.send(200, "text/plain", htmStr);
}

void handleConfigP() {
  if (webServer.hasArg("ap_ssid") && webServer.hasArg("ap_pass") && webServer.hasArg("wifi_ssid") && webServer.hasArg("wifi_pass") && webServer.hasArg("wifi_host") && webServer.hasArg("printer_host")) {
    AP_SSID = webServer.arg("ap_ssid");
    if (!webServer.arg("ap_pass").equals("********")) AP_PASS = webServer.arg("ap_pass");
    WIFI_SSID = webServer.arg("wifi_ssid");
    if (!webServer.arg("wifi_pass").equals("********")) WIFI_PASS = webServer.arg("wifi_pass");
    WIFI_HOSTNAME = webServer.arg("wifi_host");
    PRINTER_HOSTNAME = webServer.arg("printer_host");
    if (webServer.hasArg("spoolman_host")) {
      SPOOLMAN_HOST = webServer.arg("spoolman_host");
      SPOOLMAN_HOST.trim();
    if (webServer.hasArg("spoolman_port")) { SPOOLMAN_PORT = webServer.arg("spoolman_port"); SPOOLMAN_PORT.trim(); }
    }
    saveConfig();
    String htmStr = "OK";
    webServer.setContentLength(htmStr.length());
    webServer.send(200, "text/plain", htmStr);
    delay(1000);
    ESP.restart();
  } else {
    webServer.send(417, "text/plain", "Expectation Failed");
  }
}

void handleSpoolman() {
  if (SPOOLMAN_HOST == "") {
    webServer.send(400, "application/json", "{\"error\":\"Spoolman host not configured\"}");
    return;
  }
  String baseUrl = getSpoolmanBaseUrl();

  HTTPClient http;
  http.setTimeout(5000);
  if (!http.begin(baseUrl + "/api/v1/spool")) {
    webServer.send(500, "application/json", "{\"error\":\"Invalid Spoolman URL\"}");
    return;
  }
  int httpCode = http.GET();
  if (httpCode == 200) {
    webServer.send(200, "application/json", http.getString());
  } else {
    webServer.send(502, "application/json", "{\"error\":\"Spoolman HTTP " + String(httpCode) + "\"}");
  }
  http.end(); 
}

int findJsonIdByName(const String &json, const String &targetName, int reqVendorId = -1) {
  String lJson = json; lJson.toLowerCase();
  String needle = "\"name\":\"" + targetName + "\""; needle.toLowerCase();
  int pos = 0;
  while (true) {
    int nPos = lJson.indexOf(needle, pos);
    if (nPos == -1) {
      needle = "\"name\": \"" + targetName + "\""; needle.toLowerCase();
      nPos = lJson.indexOf(needle, pos);
      if (nPos == -1) return -1;
    }
    int objStart = json.lastIndexOf('{', nPos);
    int idKey = json.indexOf("\"id\":", objStart);
    if (objStart != -1 && idKey != -1 && idKey < nPos + 200) {
      int p = idKey + 5;
      while (p < (int)json.length() && (json[p] == ' ' || json[p] == ':')) p++;
      int e = p;
      while (e < (int)json.length() && isDigit(json[e])) e++;
      int foundId = json.substring(p, e).toInt();
      if (reqVendorId == -1) return foundId;
      String slice = json.substring(objStart, min((int)json.length(), nPos + 350));
      if (slice.indexOf("\"vendor\":{\"id\":" + String(reqVendorId) + ",") != -1 ||
          slice.indexOf("\"vendor\": {\"id\": " + String(reqVendorId) + ",") != -1) return foundId;
    }
    pos = nPos + needle.length();
  }
}

int extractFirstId(const String &json) {
  int idKey = json.indexOf("\"id\":");
  if (idKey == -1) return -1;
  int p = idKey + 5;
  while (p < (int)json.length() && (json[p] == ' ' || json[p] == ':')) p++;
  int e = p;
  while (e < (int)json.length() && isDigit(json[e])) e++;
  return json.substring(p, e).toInt();
}

void handleSpoolmanAdd() {
  if (SPOOLMAN_HOST == "") { webServer.send(400, "text/plain", "Spoolman host not configured"); return; }
  String baseUrl = getSpoolmanBaseUrl() + "/api/v1";
  String vendor = webServer.arg("vendor"); vendor.trim(); if (vendor == "") vendor = "Generic";
  String fName = webServer.arg("filamentName"); fName.trim(); if (fName == "") fName = "PLA";
  String matId = webServer.arg("materialId");
  String hex = webServer.arg("colorHex"); hex.replace("#", "");
  String cName = webServer.arg("colorName"); cName.trim(); if (cName == "") cName = hex;
  int weight = webServer.arg("weight").toInt(); if (weight <= 0) weight = 1000;
  String mat = webServer.arg("material"); if (mat == "") mat = "PLA";
  float dia = webServer.arg("diameter").toFloat(); if (dia <= 0) dia = 1.75;
  int nTemp = webServer.arg("nozzleTemp").toInt();
  int bTemp = webServer.arg("bedTemp").toInt();
  float dens = webServer.arg("density").toFloat();
  String fullFName = fName;

  HTTPClient http; http.setTimeout(5000);
  int vendorId = -1;
  if (http.begin(baseUrl + "/vendor")) {
    if (http.GET() == 200) vendorId = findJsonIdByName(http.getString(), vendor);
    http.end();
  }
  if (vendorId == -1 && http.begin(baseUrl + "/vendor")) {
    http.addHeader("Content-Type", "application/json");
    if (http.POST("{\"name\":\"" + vendor + "\",\"comment\":\"Created by: K2 RFID\"}") > 0) vendorId = extractFirstId(http.getString());
    http.end();
  }
  if (vendorId == -1) { webServer.send(500, "text/plain", "Vendor error"); return; }

  int filamentId = -1;
  if (http.begin(baseUrl + "/filament")) {
    if (http.GET() == 200) { String fJson = http.getString(); int candF = findJsonIdByName(fJson, fullFName, vendorId); if (candF > 0) { String hLow = hex; hLow.toLowerCase(); String fLow = fJson; fLow.toLowerCase(); int fPos = fLow.indexOf("\"id\": " + String(candF) + ","); if (fPos < 0) fPos = fLow.indexOf("\"id\":" + String(candF) + ","); String fSlice = (fPos >= 0) ? fLow.substring(fPos, min((int)fLow.length(), fPos + 450)) : ""; if (fSlice.indexOf(hLow) >= 0) filamentId = candF; } }
    http.end();
  }
  if (filamentId == -1 && http.begin(baseUrl + "/filament")) {
    http.addHeader("Content-Type", "application/json");
    if (mat.length() > 16) mat = mat.substring(0, 16);
    String fBody = "{\"name\":\"" + fullFName + "\",\"vendor_id\":" + String(vendorId) + ",\"material\":\"" + mat + "\",\"diameter\":" + String(dia, 2) + ",\"color_hex\":\"" + hex + "\"";
    if (nTemp > 0) fBody += ",\"settings_extruder_temp\":" + String(nTemp);
    if (bTemp > 0) fBody += ",\"settings_bed_temp\":" + String(bTemp);
    if (dens > 0) fBody += ",\"density\":" + String(dens, 2);
    fBody += ",\"comment\":\"Created by: K2 RFID | Creality DB ID: " + matId + "\"}";
    int c = http.POST(fBody);
    String resp = http.getString();
    http.end();
    if (c == 200 || c == 201) {
      filamentId = extractFirstId(resp);
    } else {
      Serial.println("Spoolman Filament POST failed (" + String(c) + "): " + resp);
      webServer.send(500, "text/plain", "Filament error (" + String(c) + "): " + resp);
      return;
    }
  }
  if (filamentId == -1) { webServer.send(500, "text/plain", "Filament error"); return; }

  if (http.begin(baseUrl + "/spool")) {
    http.addHeader("Content-Type", "application/json");
    String lotPart = (lastTagSerial.length() == 6) ? (",\"lot_nr\":\"" + lastTagSerial + "\"") : ""; String sBody = "{\"filament_id\":" + String(filamentId) + ",\"initial_weight\":" + String(weight) + ",\"remaining_weight\":" + String(weight) + lotPart + ",\"comment\":\"RFID tagged for K2 (Creality DB ID: " + matId + ")\"}";
    int c = http.POST(sBody);
    String sResp = http.getString();
    http.end();
    if (c == 200 || c == 201) {
      int regP = sResp.indexOf("\"registered\""); int idP = (regP >= 0) ? sResp.lastIndexOf("\"id\"", regP) : 0; int newSpoolId = (idP >= 0) ? (int)round(extractJsonNumberField(sResp, "id", idP)) : extractFirstId(sResp);
      if (newSpoolId > 0) {
        dispSpoolId = newSpoolId; dispSpoolRemG = weight; if (lastTagSerial.length() == 6) saveFactorySerialMap(lastTagSerial, newSpoolId);
        dispMsg = "Spool #" + String(newSpoolId) + " (" + String(weight) + "g)";
        dispMsgColor = tft.color565(46, 125, 50);
        updateDisplay();
        webServer.send(200, "text/plain", "Spool #" + String(newSpoolId) + " created: " + fullFName);
      } else {
        webServer.send(200, "text/plain", "Spool created: " + fullFName);
      }
      return;
    }
  }
  webServer.send(502, "text/plain", "Failed to create spool");
}

void handleDb() {
  if (LittleFS.exists("/matdb.gz")) {
    File dataFile = LittleFS.open("/matdb.gz", "r");
    if (dataFile) {
      webServer.streamFile(dataFile, "application/json");
      dataFile.close();
      return;
    }
  }
  webServer.sendHeader("Content-Encoding", "gzip");
  webServer.send_P(200, "application/json", material_database, sizeof(material_database));
}

void handleDbUpdate() {
  upMsg = "";
  if (webServer.uri() != "/updatedb.html") { upMsg = "Error"; return; }
  HTTPUpload &upload = webServer.upload();
  if (upload.filename != "material_database.json") { upMsg = "Invalid database file<br><br>" + upload.filename; return; }
  if (upload.status == UPLOAD_FILE_START) {
    if (LittleFS.exists("/matdb.gz")) LittleFS.remove("/matdb.gz");
    upFile = LittleFS.open("/matdb.gz", "w");
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    if (upFile) upFile.write(upload.buf, upload.currentSize);
  } else if (upload.status == UPLOAD_FILE_END) {
    if (upFile) { upFile.close(); upMsg = "Database update complete, Rebooting"; }
  }
}

void handleFwUpdate() {
  upMsg = "";
  if (webServer.uri() != "/update.html") { upMsg = "Error"; return; }
  HTTPUpload &upload = webServer.upload();
  if (!upload.filename.endsWith(".bin")) { upMsg = "Invalid update file<br><br>" + upload.filename; return; }
  if (upload.status == UPLOAD_FILE_START) {
    if (LittleFS.exists("/update.bin")) LittleFS.remove("/update.bin");
    upFile = LittleFS.open("/update.bin", "w");
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    if (upFile) upFile.write(upload.buf, upload.currentSize);
  } else if (upload.status == UPLOAD_FILE_END) {
    if (upFile) upFile.close();
    updateFw();
  }
}

void updateFw() {
  if (LittleFS.exists("/update.bin")) {
    File updateFile = LittleFS.open("/update.bin", "r");
    if (updateFile) {
      size_t updateSize = updateFile.size();
      if (updateSize > 0) {
        md5.begin();
        md5.addStream(updateFile, updateSize);
        md5.calculate();
        String md5Hash = md5.toString();
        updateFile.close();
        updateFile = LittleFS.open("/update.bin", "r");
        if (updateFile) {
          uint32_t maxSketchSpace = (ESP.getFreeSketchSpace() - 0x1000) & 0xFFFFF000;
          if (!Update.begin(maxSketchSpace, U_FLASH)) {
            updateFile.close();
            upMsg = "Update failed<br><br>" + errorMsg(Update.getError());
            return;
          }
          char md5Buf[md5Hash.length() + 1];
          md5Hash.toCharArray(md5Buf, sizeof(md5Buf));
          Update.setMD5(md5Buf);
          while (updateFile.available()) {
            uint8_t ibuffer;
            updateFile.read(&ibuffer, 1);
            Update.write(&ibuffer, 1);
          }
          updateFile.close();
          LittleFS.remove("/update.bin");
          if (Update.end(true)) {
            String uHash = md5Hash.substring(0, 10); uHash.toUpperCase();
            String iHash = Update.md5String().substring(0, 10); iHash.toUpperCase();
            upMsg = "Uploaded:&nbsp; " + uHash + "<br>Installed: " + iHash + "<br><br>Update complete, Rebooting";
          } else {
            upMsg = "Update failed";
          }
        }
      } else {
        updateFile.close();
        LittleFS.remove("/update.bin");
        upMsg = "Error, file is invalid";
      }
    }
  } else {
    upMsg = "No update file found";
  }
}

void handleSpoolData() {
  if (webServer.hasArg("materialColor") && webServer.hasArg("materialType") && webServer.hasArg("materialWeight")) {
    String materialColor = webServer.arg("materialColor");
    materialColor.replace("#", "");
    String filamentId = "1" + webServer.arg("materialType");
    String vendorId = "0276";
    String color = "0" + materialColor;
    String filamentLen = GetMaterialLength(webServer.arg("materialWeight"));
    int linkedSpoolId = webServer.hasArg("spoolId") ? webServer.arg("spoolId").toInt() : 0;
    String serialNum = String(random(100000, 999999));
    if (linkedSpoolId > 0 && linkedSpoolId < 100000) {
      char sBuf[8];
      snprintf(sBuf, sizeof(sBuf), "%06d", linkedSpoolId);
      serialNum = String(sBuf);
    }
    String reserve = (linkedSpoolId > 0 && linkedSpoolId < 100000) ? "534D00" : "000000";
    spoolData = "AB124" + vendorId + "A2" + filamentId + color + filamentLen + serialNum + reserve + "00000000";
    File file = LittleFS.open("/spool.ini", "w");
    if (file) { file.print(spoolData); file.close(); }

    dispSpoolId = (linkedSpoolId > 0 && linkedSpoolId < 100000) ? linkedSpoolId : 0; String snUse = (lastTagSerial.length() == 6) ? lastTagSerial : (spoolData.length() >= 34 ? spoolData.substring(28, 34) : ""); if (dispSpoolId > 0 && snUse.length() == 6) saveFactorySerialMap(snUse, dispSpoolId); dispSpoolRemG = -1.0f; if (webServer.hasArg("materialBrand")) dispBrand = webServer.arg("materialBrand");
    dispType = webServer.hasArg("materialTypeName") ? webServer.arg("materialTypeName") : ("ID: " + webServer.arg("materialType"));
    dispSize = webServer.arg("materialWeight");
    dispColor = materialColor;
    dispMsg = (linkedSpoolId > 0) ? ("Spool #" + String(linkedSpoolId) + " ready") : "Spool settings saved";
    dispMsgColor = tft.color565(46, 125, 50);
    lookupSpoolmanDirectCpp(webServer.arg("materialType"), false);
    updateDisplay();

    webServer.send(200, "text/plain", "OK");
  } else {
    webServer.send(417, "text/plain", "Expectation Failed");
  }
}

String GetMaterialLength(String materialWeight) {
  if (materialWeight == "1 KG") return "0330";
  if (materialWeight == "750 G") return "0247";
  if (materialWeight == "600 G") return "0198";
  if (materialWeight == "500 G") return "0165";
  if (materialWeight == "250 G") return "0082";
  return "0330";
}

String errorMsg(int errnum) {
  if (errnum == UPDATE_ERROR_OK) return "No Error";
  if (errnum == UPDATE_ERROR_WRITE) return "Flash Write Failed";
  if (errnum == UPDATE_ERROR_ERASE) return "Flash Erase Failed";
  if (errnum == UPDATE_ERROR_READ) return "Flash Read Failed";
  if (errnum == UPDATE_ERROR_SPACE) return "Not Enough Space";
  if (errnum == UPDATE_ERROR_SIZE) return "Bad Size Given";
  if (errnum == UPDATE_ERROR_STREAM) return "Stream Read Timeout";
  if (errnum == UPDATE_ERROR_MD5) return "MD5 Check Failed";
  if (errnum == UPDATE_ERROR_MAGIC_BYTE) return "Magic byte is wrong, not 0xE9";
  return "UNKNOWN";
}

void loadConfig() {
  if (LittleFS.exists("/config.ini")) {
    File file = LittleFS.open("/config.ini", "r");
    if (file) {
      String iniData;
      while (file.available()) iniData += (char)file.read();
      file.close();
      if (instr(iniData, "AP_SSID=")) { AP_SSID = split(iniData, "AP_SSID=", "\r\n"); AP_SSID.trim(); }
      if (instr(iniData, "AP_PASS=")) { AP_PASS = split(iniData, "AP_PASS=", "\r\n"); AP_PASS.trim(); }
      if (instr(iniData, "WIFI_SSID=")) { WIFI_SSID = split(iniData, "WIFI_SSID=", "\r\n"); WIFI_SSID.trim(); }
      if (instr(iniData, "WIFI_PASS=")) { WIFI_PASS = split(iniData, "WIFI_PASS=", "\r\n"); WIFI_PASS.trim(); }
      if (instr(iniData, "WIFI_HOST=")) { WIFI_HOSTNAME = split(iniData, "WIFI_HOST=", "\r\n"); WIFI_HOSTNAME.trim(); }
      if (instr(iniData, "PRINTER_HOST=")) { PRINTER_HOSTNAME = split(iniData, "PRINTER_HOST=", "\r\n"); PRINTER_HOSTNAME.trim(); }
      if (instr(iniData, "SPOOLMAN_HOST=")) { SPOOLMAN_HOST = split(iniData, "SPOOLMAN_HOST=", "\r\n"); SPOOLMAN_HOST.trim(); }
      if (instr(iniData, "SPOOLMAN_PORT=")) { SPOOLMAN_PORT = split(iniData, "SPOOLMAN_PORT=", "\r\n"); SPOOLMAN_PORT.trim(); }
      if (instr(iniData, "MODE=")) {
        iniData.toLowerCase();
        readMode = (iniData.indexOf("mode=read") != -1);
      }
    }
  } else {
    saveConfig();
  }
  if (LittleFS.exists("/spool.ini")) {
    File file = LittleFS.open("/spool.ini", "r");
    if (file) {
      String iniData;
      while (file.available()) iniData += (char)file.read();
      file.close();
      spoolData = iniData;
      if (spoolData.length() >= 34) {
        String bMatId = spoolData.substring(12, 17);
        dispColor = spoolData.substring(18, 24);
        dispSize  = lenToWeightCpp(spoolData.substring(24, 28));
        int bSid  = spoolData.substring(28, 34).toInt();
        dispSpoolId = (bSid > 0 && bSid < 100000) ? bSid : 0;
        dispType = "ID: " + bMatId;
        if (LittleFS.exists("/idmap.txt")) {
          File mf = LittleFS.open("/idmap.txt", "r");
          if (mf) {
            String pref = bMatId + "|";
            while (mf.available()) {
              String ln = mf.readStringUntil('\n'); ln.trim();
              if (ln.startsWith(pref)) {
                int p2 = ln.indexOf('|', pref.length());
                if (p2 > 0) { dispBrand = ln.substring(pref.length(), p2); dispType = ln.substring(p2 + 1) + " (" + bMatId + ")"; }
                break;
              }
            }
            mf.close();
          }
        }
      }
    }
  } else {
    File file = LittleFS.open("/spool.ini", "w");
    if (file) { file.print(spoolData); file.close(); }
  }
}

String split(String str, String from, String to) {
  String tmpstr = str; tmpstr.toLowerCase(); from.toLowerCase(); to.toLowerCase();
  int pos1 = tmpstr.indexOf(from);
  int pos2 = tmpstr.indexOf(to, pos1 + from.length());
  return str.substring(pos1 + from.length(), pos2);
}

bool instr(String str, String search) {
  return str.indexOf(search) != -1;
}
