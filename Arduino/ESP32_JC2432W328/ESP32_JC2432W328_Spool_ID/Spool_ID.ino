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
#include <Adafruit_ST7789.h>
#include <Adafruit_MAX1704X.h>
#include <Fonts/FreeSans9pt7b.h>
#include <Fonts/FreeSansBold9pt7b.h>
#include <Fonts/FreeSansBold12pt7b.h>
#include <rom/miniz.h>
#include <esp_sleep.h>

// Onboard RGB-LED (Low-Activ: LOW = On, HIGH = Off)
#define LED_R 4
#define LED_G 16
#define LED_B 17


// I2C Pins für PN532 (neu auf 27 & 22 statt 21 & 22)
#define I2C_SDA     22
#define I2C_SCL     21
//#define PN532_IRQ   -1
//#define PN532_RESET -1
#define SPK_PIN     26   // Onboard speaker connection (or freely selectable)
#define MODE_PIN    0   // Free pin for your button to GND (with INPUT_PULLUP)
#define USE_FUEL_GAUGE true

// Display-Ausrichtung (0 = Hoch, 1 = Quer, 2 = Hoch 180°, 3 = Quer 180°)
#define DISPLAY_ROTATION 2

// ESP32-2432S032N Onboard ST7789 LCD (HSPI)
#define TFT_MOSI    13
#define TFT_SCLK    14
#define TFT_CS      15
#define TFT_DC       2
#define TFT_RST     -1
#define TFT_BL      27

// Kapazitiver Touch CST820 (I2C) -> ERSETZT DIE ALTEN SPI-TOUCH-PINS!
#define TOUCH_SDA   33
#define TOUCH_SCL   32
#define TOUCH_RST   25
#define TOUCH_INT   21   // -1, damit GPIO 21 frei für deinen PN532 bleibt

#define BL_BRIGHT       220     // Full brightness (0 - 255)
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
    analogWrite(TFT_BL, BL_BRIGHT);
  }
}

Adafruit_PN532 nfc(-1, -1, &Wire);
SPIClass hspi(HSPI);
Adafruit_ST7789 tft = Adafruit_ST7789(&hspi, TFT_CS, TFT_DC, TFT_RST);
bool readCST820(uint16_t &x, uint16_t &y) {
  Wire1.beginTransmission(0x15);
  Wire1.write(0x02); // Register für Anzahl der Finger + Koordinaten
  if (Wire1.endTransmission(false) != 0) return false;
  if (Wire1.requestFrom((uint8_t)0x15, (uint8_t)5) != 5) return false;

  uint8_t fingers = Wire1.read() & 0x0F;
  uint8_t xHigh   = Wire1.read();
  uint8_t xLow    = Wire1.read();
  uint8_t yHigh   = Wire1.read();
  uint8_t yLow    = Wire1.read();

  if (fingers == 0) return false;
  x = ((xHigh & 0x0F) << 8) | xLow;
  y = ((yHigh & 0x0F) << 8) | yLow;
  return true;
}
Adafruit_MAX17048 lc;
bool hasFuelGauge = false;
bool hasPn532 = false;

// Current display values (neutraler Initial-Zustand beim Start)
String dispBrand  = "---";
String dispType   = "---";
String dispSize   = "---";
String dispColor  = "NONE";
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
String spoolData = "";
String AP_SSID = "K2_RFID";
String AP_PASS = "password";
String WIFI_SSID = "";
String WIFI_PASS = "";
String WIFI_HOSTNAME = "k2.local";
String PRINTER_HOSTNAME = "";
String SPOOLMAN_HOST = "";
String SPOOLMAN_PORT = "";
int SLEEP_MINUTES = 5; // Auto-Off Timer in Minuten (0 = deaktiviert)
int BAT_CAPACITY_MAH = 1000; // Nennkapazität für LC709203F (100 ... 5000)
bool showInfoScreen = false; // true = System- & Akku-Info-Menü auf dem Display aktiv
bool isChargingState = false;
String calFeedbackTxt = "";
unsigned long sw1PressStartMs = 0;
bool encrypted = false;

bool readMode = true; // Default in setup: READ
bool eraseMode = false; // One-time tag erase mode (factory default)
int lastHwState = HIGH;
String lastReadData = "";
String lastReadStatus = "";
unsigned long readSeq = 0;

void playTone(int pin, int freq, int duration) {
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
               "\r\nSPOOLMAN_PORT=" + SPOOLMAN_PORT +
               "\r\nSLEEP_MIN=" + String(SLEEP_MINUTES) +
               "\r\nBAT_MAH=" + String(BAT_CAPACITY_MAH) +
               "\r\nMODE=" + String(readMode ? "read" : "write") + "\r\n");
    file.close();
  }
}

bool isWriteActive() {
  if ((lastHwState == LOW || touchBtnPressed) && !btnWriteConsumed) return true;
  return !readMode;
}

void enterDeepSleep();

void updateDisplay(bool forceFull = false);
void updateHwSwitch() {
  int curState = digitalRead(MODE_PIN);
  if (curState != lastHwState) {
    delay(20); // Debounce
    curState = digitalRead(MODE_PIN);
    if (curState != lastHwState) {
      lastHwState = curState;
      wakeDisplay(); // Timer bei Tastendruck zurücksetzen
      if (lastHwState == LOW) {
        sw1PressStartMs = millis();
        btnWriteConsumed = false;
        Serial.println("Button: PRESSED (Active Mode: WRITE)");
      } else {
        sw1PressStartMs = 0;
        btnWriteConsumed = false;
        Serial.println("Button: RELEASED (Active Mode: READ)");
      }
      updateDisplay();
    }
  }

  // Langer Druck (>= 2,5 Sek.) auf SW1 -> Manuelles Ausschalten (Deep Sleep)
  if (lastHwState == LOW && sw1PressStartMs > 0 && (millis() - sw1PressStartMs >= 2500)) {
    sw1PressStartMs = 0;
    enterDeepSleep();
  }
}

uint16_t hexTo565(String hex) {
  hex.replace("#", "");
  if (hex.length() != 6) return ST77XX_BLUE;
  uint32_t rgb = strtol(hex.c_str(), NULL, 16);
  uint8_t r = (rgb >> 16) & 0xFF;
  uint8_t g = (rgb >> 8) & 0xFF;
  uint8_t b = rgb & 0xFF;

  // TN-Panel Blickwinkel-Kompensation für senkrechte Draufsicht:
  // Bei Violett-Tönen (viel Blau + Anteil Rot) überstrahlt Blau senkrecht von oben das Rot.
  if (b > 80 && r > 25 && g < (b / 2)) {
    r = (uint8_t)min(255, (int)round(r * 1.45f + 25)); // Rotanteil kräftig anheben
    b = (uint8_t)round(b * 0.82f);                     // Überstrahlendes Blau leicht dämpfen
  } else {
    auto gammaFix = [](uint8_t c) -> uint8_t {
      if (c == 0 || c == 255) return c;
      return (uint8_t)round(pow((float)c / 255.0f, 0.72f) * 255.0f);
    };
    r = gammaFix(r);
    g = gammaFix(g);
    b = gammaFix(b);
  }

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
bool displayIsAsleep = false;
void setRgbPwm(uint8_t r, uint8_t g, uint8_t b) {
  if (r == 0) {
    ledcDetachPin(LED_R);
    pinMode(LED_R, OUTPUT);
    digitalWrite(LED_R, HIGH);
  } else {
    analogWrite(LED_R, 255 - r);
  }
  if (g == 0) {
    ledcDetachPin(LED_G);
    pinMode(LED_G, OUTPUT);
    digitalWrite(LED_G, HIGH);
  } else {
    analogWrite(LED_G, 255 - g);
  }
  if (b == 0) {
    ledcDetachPin(LED_B);
    pinMode(LED_B, OUTPUT);
    digitalWrite(LED_B, HIGH);
  } else {
    analogWrite(LED_B, 255 - b);
  }
}

void setRgbDirect(bool r, bool g, bool b) {
  setRgbPwm(r ? 255 : 0, g ? 255 : 0, b ? 255 : 0);
}

void updateLed(bool writeAct) {
  (void)writeAct;
  static float avgVolt = 0.0f;
  static float minVolt = 5.0f;
  static unsigned long lastSampleMs = 0;
  static unsigned long chargingHoldUntilMs = 0;
  static bool isCharging = false;
  static bool initialized = false;

  if (!hasFuelGauge) {
    setRgbDirect(false, false, false);
    return;
  }

  float rawV = lc.cellVoltage();

  if (!initialized || avgVolt <= 0.0f) {
    initialized = true;
    avgVolt = rawV;
    minVolt = rawV;
    lastSampleMs = millis();
    float rate0 = lc.chargeRate();
    if ((!isnan(rate0) && rate0 >= 0.6f) || avgVolt >= 4.195f) {
      isCharging = true;
      chargingHoldUntilMs = millis() + 15000UL;
    }
  } else if (millis() - lastSampleMs >= 2000) {
    lastSampleMs = millis();
    float rate = lc.chargeRate();
    if (isnan(rate)) rate = 0.0f;

    bool unpluggedDrop = (isCharging && (avgVolt - rawV) >= 0.025f && rate < 0.3f);
    avgVolt = (avgVolt * 0.6f) + (rawV * 0.4f);

    bool activeChargeSignal = (!unpluggedDrop) && (rate >= 0.6f || avgVolt >= 4.195f || (!displayIsAsleep && (avgVolt - minVolt) >= 0.045f));
    if (activeChargeSignal) {
      isCharging = true;
      chargingHoldUntilMs = millis() + 15000UL;
    } else if (isCharging) {
      if (unpluggedDrop || avgVolt < 4.16f || millis() > chargingHoldUntilMs) {
        isCharging = false;
        minVolt = avgVolt;
      }
    } else {
      if (avgVolt < minVolt) minVolt = avgVolt;
    }
  }

  isChargingState = isCharging;
  int pct = getBatteryPercent();

  if (!isCharging) {
    setRgbDirect(false, false, false);
    return;
  }

  if (pct >= 100) {
    setRgbPwm(0, 255, 0);     // 100% Voll geladen -> sattes Gruen
  } else if (pct > 75) {
    setRgbPwm(20, 255, 0);    // 76..99% -> Hellgruen
  } else if (pct > 50) {
    setRgbPwm(255, 190, 0);   // 51..75% -> Gelb
  } else if (pct > 25) {
    setRgbPwm(255, 70, 0);    // 26..50% -> Orange
  } else {
    setRgbPwm(255, 0, 0);     // 0..25% -> Rot
  }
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
      bool hasLot = (lastTagSerial.length() == 6 && lastTagSerial != "000000" && (obj.indexOf("\"lot_nr\":\"" + lastTagSerial + "\"") >= 0 || obj.indexOf("\"lot_nr\": \"" + lastTagSerial + "\"") >= 0)); if (!hasLot && cDist > 900) return;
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

int lastStablePct = -1;

void applyBatteryCapacity() {
}

int stepBatteryCapacity(int delta) {
  BAT_CAPACITY_MAH = constrain(BAT_CAPACITY_MAH + (delta * 50), 100, 5000);
  saveConfig();
  return BAT_CAPACITY_MAH;
}

bool calibrateBattery() {
  if (!hasFuelGauge) return false;
  analogWrite(TFT_BL, 0);
  WiFi.setSleep(true);
  delay(250);
  lc.quickStart();
  delay(250);
  float vIdle = lc.cellVoltage();
  WiFi.setSleep(false);
  analogWrite(TFT_BL, isDisplayDimmed ? BL_DIM : BL_BRIGHT);

  if (!isnan(vIdle) && vIdle >= 3.40f) {
    int idlePct = constrain((int)round(((vIdle - 3.40f) / (4.14f - 3.40f)) * 100.0f), 0, 100);
    lastStablePct = idlePct;
  } else {
    lastStablePct = -1;
  }
  return true;
}

int getBatteryPercent() {
  if (!hasFuelGauge) return -1;
  static unsigned long lastPctStepMs = 0;

  float v = lc.cellVoltage();
  float chipPct = lc.cellPercent();
  if (isnan(v) || v < 2.5f || isnan(chipPct) || chipPct < 0.0f) return lastStablePct;

  bool effectiveCharging = isChargingState || (millis() < 3000UL && v >= 4.08f);
  float effV = effectiveCharging ? (v - 0.14f) : v;

  float fullV = effectiveCharging ? 4.06f : 4.10f; float voltPct = ((effV - 3.40f) / (fullV - 3.40f)) * 100.0f;
  voltPct = constrain(voltPct, 0.0f, 100.0f);
  float adjChipPct = constrain(chipPct - (effectiveCharging ? 12.0f : 0.0f), 0.0f, 100.0f);
  int targetPct = constrain((int)round((voltPct * 0.70f) + (adjChipPct * 0.30f)), 0, 99);

  if (lastStablePct >= 97 && millis() > 20000UL && isChargingState && v >= 4.16f) {
    targetPct = 100;
  }

  if (lastStablePct < 0 || millis() < 3000UL) {
    lastStablePct = targetPct;
    lastPctStepMs = millis();
    return lastStablePct;
  }

  unsigned long now = millis();
  if (isChargingState) {
    if (targetPct > lastStablePct && (now - lastPctStepMs >= 20000UL)) {
      lastStablePct++;
      lastPctStepMs = now;
    }
  } else {
    if (targetPct < lastStablePct && (now - lastPctStepMs >= 20000UL)) {
      lastStablePct--;
      lastPctStepMs = now;
    }
  }
  return lastStablePct;
}

void drawBatteryIcon(int x, int y, int pct) {
  if (pct < 0) return;
  uint16_t col = isChargingState
                 ? tft.color565(60, 235, 110)
                 : ((pct > 30) ? ST77XX_WHITE : ((pct > 15) ? tft.color565(255, 200, 0) : tft.color565(255, 80, 80)));
  tft.drawRoundRect(x, y, 26, 13, 2, col);
  tft.fillRect(x + 26, y + 3, 3, 7, col);
  int fillW = (pct * 22) / 100;
  if (fillW > 0) tft.fillRect(x + 2, y + 2, fillW, 9, col);

  // Ladepfeil nach oben im Batterie-Symbol anzeigen, wenn geladen wird
  if (isChargingState) {
    int cx = x + 13;
    uint16_t outline = tft.color565(18, 22, 28);
    // Kontrast-Hintergrund für gute Lesbarkeit auf hellem und dunklem Füllstand
    tft.fillTriangle(cx, y + 1, cx - 5, y + 7, cx + 5, y + 7, outline);
    tft.fillRect(cx - 2, y + 6, 5, 5, outline);
    // Weißer Pfeil nach oben
    tft.fillTriangle(cx, y + 2, cx - 3, y + 6, cx + 3, y + 6, ST77XX_WHITE);
    tft.fillRect(cx - 1, y + 6, 3, 4, ST77XX_WHITE);
  }

  String pctTxt = String(pct) + "%";
  tft.setFont(&FreeSans9pt7b);
  tft.setTextColor(col);
  int16_t x1, y1;
  uint16_t w, h;
  tft.getTextBounds(pctTxt, 0, y + 12, &x1, &y1, &w, &h);
  tft.setCursor(x - w - 5, y + 12);
  tft.print(pctTxt);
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

String lastFullFrameSig = "";
String lastBatFrameSig  = "";

void updateDisplay(bool forceFull) {
  uint16_t bgCol      = tft.color565(24, 28, 36);
  uint16_t cardCol    = tft.color565(38, 44, 56);
  uint16_t borderCol  = tft.color565(65, 75, 92);
  uint16_t labelCol   = tft.color565(160, 174, 192);
  uint16_t readBadge  = tft.color565(34, 139, 87);
  uint16_t writeBadge = tft.color565(200, 45, 45);
  bool writeAct       = isWriteActive();
  int batPct          = getBatteryPercent();

  updateLed(writeAct);

  String fullSig = String(showInfoScreen) + "|" + String(DISPLAY_ROTATION) + "|" + String(eraseMode) + "|" +
                   String(writeAct) + "|" + String(lastHwState) + "|" + String(touchBtnPressed) + "|" +
                   dispBrand + "|" + dispType + "|" + dispSize + "|" + dispColor + "|" + String(dispSpoolId) + "|" +
                   dispMsg + "|" + String(dispMsgColor) + "|" + String(SLEEP_MINUTES) + "|" +
                   String(BAT_CAPACITY_MAH) + "|" + calFeedbackTxt + "|" + String(WiFi.status());
  String batSig  = String(batPct) + "|" + String(isChargingState);

  if (!forceFull && fullSig == lastFullFrameSig) {
    if (batSig == lastBatFrameSig) {
      return; // Absolut keine Änderung -> kein Neuzeichnen, 0% Flackern!
    }
    if (!showInfoScreen && batPct >= 0) {
      // Selektives Teil-Update NUR für das Batterie-Icon im Header ohne fillScreen!
      uint16_t eraseBadge = tft.color565(230, 110, 0);
      uint16_t headerCol  = eraseMode ? eraseBadge : (writeAct ? writeBadge : readBadge);
      if (DISPLAY_ROTATION == 1 || DISPLAY_ROTATION == 3) {
        tft.fillRect(224, 9, 80, 22, headerCol);
        drawBatteryIcon(274, 13, batPct);
      } else {
        tft.fillRect(142, 9, 86, 22, headerCol);
        drawBatteryIcon(200, 13, batPct);
      }
      lastBatFrameSig = batSig;
      return;
    }
  }

  lastFullFrameSig = fullSig;
  lastBatFrameSig  = batSig;
  tft.fillScreen(bgCol);

  if (showInfoScreen) {
    float vBat = hasFuelGauge ? lc.cellVoltage() : 0.0f;
    String batLine = hasFuelGauge ? (String(vBat, 2) + " V (" + String(batPct) + "%)") : "No Fuel Gauge";
    String ipLine  = (WiFi.status() == WL_CONNECTED) ? WiFi.localIP().toString() : WiFi.softAPIP().toString();
    String wifiStr = (WiFi.status() == WL_CONNECTED) ? (String(WiFi.RSSI()) + " dBm") : "AP Mode";

    if (DISPLAY_ROTATION == 1 || DISPLAY_ROTATION == 3) {
      // LANDSCAPE INFO SCREEN (320 x 240)
      tft.fillRoundRect(10, 6, 300, 28, 6, tft.color565(30, 100, 180));
      printCenteredInBox("BATTERY & HARDWARE INFO", 10, 300, 25, &FreeSansBold9pt7b, ST77XX_WHITE);

      tft.fillRoundRect(10, 40, 300, 54, 6, cardCol);
      tft.drawRoundRect(10, 40, 300, 54, 6, borderCol);
      tft.setFont(&FreeSans9pt7b); tft.setTextColor(labelCol); tft.setCursor(18, 57); tft.print("BATTERY:");
      tft.setFont(&FreeSansBold9pt7b); tft.setTextColor(ST77XX_WHITE); tft.setCursor(110, 57); tft.print(batLine);

      // Akku-Kapazität mit [-] und [+] Buttons
      tft.setFont(&FreeSans9pt7b); tft.setTextColor(labelCol); tft.setCursor(18, 83); tft.print("CAPACITY:");
      tft.fillRoundRect(110, 66, 34, 22, 4, tft.color565(65, 80, 105));
      printCenteredInBox("-", 110, 34, 82, &FreeSansBold9pt7b, ST77XX_WHITE);
      printCenteredInBox(String(BAT_CAPACITY_MAH) + " mAh", 148, 105, 82, &FreeSansBold9pt7b, tft.color565(74, 222, 128));
      tft.fillRoundRect(258, 66, 34, 22, 4, tft.color565(65, 80, 105));
      printCenteredInBox("+", 258, 34, 82, &FreeSansBold9pt7b, ST77XX_WHITE);

      tft.fillRoundRect(10, 100, 300, 90, 6, cardCol);
      tft.drawRoundRect(10, 100, 300, 90, 6, borderCol);
      tft.setFont(&FreeSans9pt7b); tft.setTextColor(labelCol);
      tft.setCursor(18, 120); tft.print("PN532 NFC: "); tft.setTextColor(ST77XX_WHITE); tft.print(hasPn532 ? "Connected (I2C)" : "Not found");
      tft.setTextColor(labelCol); tft.setCursor(18, 142); tft.print("IP / WiFi: "); tft.setTextColor(ST77XX_WHITE); tft.print(ipLine + " (" + wifiStr + ")");
      tft.setTextColor(labelCol); tft.setCursor(18, 164); tft.print("Auto-Off:  "); tft.setTextColor(ST77XX_WHITE); tft.print(SLEEP_MINUTES > 0 ? (String(SLEEP_MINUTES) + " min") : "Disabled");
      tft.setTextColor(labelCol); tft.setCursor(18, 184); tft.print("Firmware:  "); tft.setTextColor(ST77XX_WHITE); tft.print("K2-RFID v2.2 (JC2432W328)");

      tft.fillRoundRect(10, 198, 186, 36, 8, tft.color565(34, 139, 87));
      tft.drawRoundRect(10, 198, 186, 36, 8, ST77XX_WHITE);
      printCenteredInBox("BACK", 10, 186, 221, &FreeSansBold9pt7b, ST77XX_WHITE);

      tft.fillRoundRect(202, 198, 108, 36, 8, tft.color565(30, 100, 180));
      tft.drawRoundRect(202, 198, 108, 36, 8, ST77XX_WHITE);
      printCenteredInBox("CALIBRATE", 202, 108, 221, &FreeSansBold9pt7b, ST77XX_WHITE);
    } else {
      // PORTRAIT INFO SCREEN (240 x 320)
      tft.fillRoundRect(8, 6, 224, 30, 6, tft.color565(30, 100, 180));
      printCenteredInBox("BATTERY & INFO", 8, 224, 27, &FreeSansBold9pt7b, ST77XX_WHITE);

      // Akku-Karte + Kapazität [-] / [+]
      tft.fillRoundRect(8, 42, 224, 78, 6, cardCol);
      tft.drawRoundRect(8, 42, 224, 78, 6, borderCol);
      tft.setFont(&FreeSans9pt7b); tft.setTextColor(labelCol); tft.setCursor(16, 60); tft.print("STATUS:");
      tft.setFont(&FreeSansBold9pt7b); tft.setTextColor(ST77XX_WHITE); tft.setCursor(92, 60); tft.print(batLine);

      tft.setFont(&FreeSans9pt7b); tft.setTextColor(labelCol); tft.setCursor(16, 84); tft.print("NOMINAL CAPACITY:");
      tft.fillRoundRect(16, 90, 42, 24, 5, tft.color565(65, 80, 105));
      tft.drawRoundRect(16, 90, 42, 24, 5, ST77XX_WHITE);
      printCenteredInBox("-", 16, 42, 107, &FreeSansBold9pt7b, ST77XX_WHITE);

      printCenteredInBox(String(BAT_CAPACITY_MAH) + " mAh", 62, 116, 107, &FreeSansBold9pt7b, tft.color565(74, 222, 128));

      tft.fillRoundRect(182, 90, 42, 24, 5, tft.color565(65, 80, 105));
      tft.drawRoundRect(182, 90, 42, 24, 5, ST77XX_WHITE);
      printCenteredInBox("+", 182, 42, 107, &FreeSansBold9pt7b, ST77XX_WHITE);

      // Hardware-Karte
      tft.fillRoundRect(8, 126, 224, 140, 6, cardCol);
      tft.drawRoundRect(8, 126, 224, 140, 6, borderCol);
      tft.setFont(&FreeSans9pt7b);
      tft.setTextColor(labelCol); tft.setCursor(16, 146); tft.print("PN532: ");
      tft.setTextColor(ST77XX_WHITE); tft.print(hasPn532 ? "OK (I2C)" : "Not found");

      tft.setTextColor(labelCol); tft.setCursor(16, 170); tft.print("IP: ");
      tft.setTextColor(ST77XX_WHITE); tft.print(ipLine);

      tft.setTextColor(labelCol); tft.setCursor(16, 194); tft.print("WiFi: ");
      tft.setTextColor(ST77XX_WHITE); tft.print(wifiStr);

      tft.setTextColor(labelCol); tft.setCursor(16, 218); tft.print("Auto-Off: ");
      tft.setTextColor(ST77XX_WHITE); tft.print(SLEEP_MINUTES > 0 ? (String(SLEEP_MINUTES) + " min") : "OFF");

      tft.setTextColor(labelCol); tft.setCursor(16, 242); tft.print("Board: ");
      tft.setTextColor(ST77XX_WHITE); tft.print("JC2432W328C");

      // BACK & CAL Buttons unten
      tft.fillRoundRect(8, 275, 126, 39, 8, tft.color565(34, 139, 87));
      tft.drawRoundRect(8, 275, 126, 39, 8, ST77XX_WHITE);
      printCenteredInBox("BACK", 8, 126, 300, &FreeSansBold9pt7b, ST77XX_WHITE);

      bool hasCalMsg = (calFeedbackTxt.length() > 0);
      uint16_t calBg  = hasCalMsg ? (calFeedbackTxt == "SYNC OK!" ? tft.color565(34, 139, 87) : tft.color565(180, 45, 45))
                                  : (isChargingState ? tft.color565(70, 75, 85) : tft.color565(30, 100, 180));
      uint16_t calTxt = (isChargingState && !hasCalMsg) ? tft.color565(140, 145, 155) : ST77XX_WHITE;
      String calLbl   = hasCalMsg ? calFeedbackTxt : "SYNC";
      tft.fillRoundRect(140, 275, 92, 39, 8, calBg);
      tft.drawRoundRect(140, 275, 92, 39, 8, calTxt);
      printCenteredInBox(calLbl, 140, 92, 300, &FreeSansBold9pt7b, calTxt);
    }
    return;
  }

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

  bool hasColor = (dispColor.length() >= 6 && dispColor != "NONE");
  String hexUpper = hasColor ? dispColor : "---";
  hexUpper.replace("#", "");
  hexUpper.toUpperCase();
  uint16_t spoolCol = hasColor ? hexTo565(dispColor) : cardCol;
  bool isStatusErr = (dispMsgColor == ST77XX_RED);
  bool isStatusOk  = (dispMsgColor == tft.color565(46, 125, 50));
  uint16_t statusBgCol  = isStatusErr ? tft.color565(195, 35, 35) : (isStatusOk ? tft.color565(34, 139, 87) : cardCol);
  uint16_t statusTxtCol = (isStatusErr || isStatusOk) ? ST77XX_WHITE : tft.color565(180, 192, 208);
  uint16_t eraseBadge = tft.color565(230, 110, 0);
  uint16_t headerCol  = eraseMode ? eraseBadge : (writeAct ? writeBadge : readBadge);


    if (DISPLAY_ROTATION == 1 || DISPLAY_ROTATION == 3) {
    // ================= LANDSCAPE (320 x 240) mit Touch-Button unten rechts =================
    // 1. Header (y = 6, H = 28) -> volle Breite wie original!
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
    tft.drawRoundRect(232, 63, 68, 76, 6, hasColor ? ST77XX_WHITE : borderCol);
    tft.setFont(&FreeSans9pt7b); tft.setTextColor(ST77XX_WHITE); tft.setCursor(231, 160); tft.print(hasColor ? ("#" + hexUpper) : "---");

    // 6. STATUS UNTEN LINKS (x = 10, y = 173, W = 176, H = 61)
    tft.fillRoundRect(10, 173, 176, 61, 6, statusBgCol);
    if (!isStatusErr && !isStatusOk) tft.drawRoundRect(10, 173, 176, 61, 6, borderCol);
    String m = dispMsg.length() > 16 ? dispMsg.substring(0, 15) + ".." : dispMsg;
    printCenteredInBox(m, 10, 176, 209, &FreeSansBold9pt7b, statusTxtCol);

    // 7. TOUCH-BUTTONS UNTEN RECHTS (Querformat: WRITE oben, OFF schmal unten)
    uint16_t btnBg = (touchBtnPressed && !btnWriteConsumed) ? writeBadge : tft.color565(55, 68, 90);
    tft.fillRoundRect(192, 173, 118, 36, 6, btnBg);
    tft.drawRoundRect(192, 173, 118, 36, 6, ST77XX_WHITE);
    String wLbl = (touchBtnPressed && !btnWriteConsumed) ? "RELEASE->RD" : "HOLD WRITE";
    printCenteredInBox(wLbl, 192, 118, 196, &FreeSansBold9pt7b, ST77XX_WHITE);

    tft.fillRoundRect(192, 213, 118, 21, 5, tft.color565(150, 30, 30));
    tft.drawRoundRect(192, 213, 118, 21, 5, ST77XX_WHITE);
    printCenteredInBox("OFF (HOLD)", 192, 118, 228, &FreeSans9pt7b, ST77XX_WHITE);
    } else {
    // ================= PORTRAIT (240 x 320) mit Touch-Button unten =================
    // 1. Header (y = 6, H = 30) -> volle Breite wie original, keine Überlappung mehr!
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
    tft.setFont(&FreeSansBold9pt7b); tft.setTextColor(ST77XX_WHITE); tft.setCursor(16, 218); tft.print(hasColor ? ("#" + hexUpper) : "---");
    tft.fillRoundRect(148, 182, 74, 40, 6, spoolCol);
    tft.drawRoundRect(148, 182, 74, 40, 6, hasColor ? ST77XX_WHITE : borderCol);

    // 6. STATUS BANNER (y = 233, H = 36)
    tft.fillRoundRect(8, 233, 224, 36, 6, statusBgCol);
    if (!isStatusErr && !isStatusOk) tft.drawRoundRect(8, 233, 224, 36, 6, borderCol);
    String m = dispMsg.length() > 21 ? dispMsg.substring(0, 20) + ".." : dispMsg;
    printCenteredInBox(m, 8, 224, 256, &FreeSansBold9pt7b, statusTxtCol);

    // 7. TOUCH-BUTTONS UNTEN (Hochformat: links OFF, rechts breit HOLD FOR WRITE)
    tft.fillRoundRect(8, 275, 58, 39, 8, tft.color565(150, 30, 30));
    tft.drawRoundRect(8, 275, 58, 39, 8, ST77XX_WHITE);
    printCenteredInBox("OFF", 8, 58, 300, &FreeSansBold9pt7b, ST77XX_WHITE);

    uint16_t btnBg = (touchBtnPressed && !btnWriteConsumed) ? writeBadge : tft.color565(55, 68, 90);
    tft.fillRoundRect(72, 275, 160, 39, 8, btnBg);
    tft.drawRoundRect(72, 275, 160, 39, 8, ST77XX_WHITE);
    String btnLabel = (touchBtnPressed && !btnWriteConsumed) ? "RELEASE -> READ" : "HOLD FOR WRITE";
    printCenteredInBox(btnLabel, 72, 160, 300, &FreeSans9pt7b, ST77XX_WHITE);
  }
}

void enterDeepSleep() {
  Serial.println("Entering Soft-Off (Touch Wakeup)...");
  dispMsg = "POWER OFF...";
  dispMsgColor = ST77XX_RED;
  updateDisplay();
  playTone(SPK_PIN, 600, 180);
  delay(400);

  // 1. WLAN abschalten (Strom sparen)
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);

  // 2. Display-Backlight & RGB-LEDs abschalten
  analogWrite(TFT_BL, 0);
  ledcDetachPin(TFT_BL);
  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, LOW);

  analogWrite(LED_R, 255);
  analogWrite(LED_G, 255);
  analogWrite(LED_B, 255);
  ledcDetachPin(LED_R);
  ledcDetachPin(LED_G);
  ledcDetachPin(LED_B);
  pinMode(LED_R, OUTPUT);
  pinMode(LED_G, OUTPUT);
  pinMode(LED_B, OUTPUT);
  digitalWrite(LED_R, HIGH);
  digitalWrite(LED_G, HIGH);
  digitalWrite(LED_B, HIGH);

  // Warten bis Finger vom Touch-OFF-Button genommen wurde
  uint16_t rx = 0, ry = 0;
  while (readCST820(rx, ry)) {
    delay(50);
  }
  delay(300);

  // 3. Takt auf 40 MHz senken
  setCpuFrequencyMhz(40);

  // 4. Warten auf Fingertipp auf den Touchscreen + Lade-LED weiter überwachen
  unsigned long lastSleepLedMs = 0;
  while (!readCST820(rx, ry)) {
    if (millis() - lastSleepLedMs >= 10000) {
      lastSleepLedMs = millis();
      updateLed(false);
    }
    delay(80);
  }

  // Warten bis Finger wieder losgelassen wurde (verhindert Fehlklick direkt nach dem Aufwachen)
  while (readCST820(rx, ry)) {
    delay(30);
  }

  // 5. Sauberes Aufwecken ohne kompletten ESP-Neustart:
  setCpuFrequencyMhz(240);
  delay(50);

  // Touch-Controller (Wire1) & Sensor-Bus (Wire) frisch synchronisieren
  recoverI2CBus(TOUCH_SDA, TOUCH_SCL);
  Wire1.begin(TOUCH_SDA, TOUCH_SCL);
  Wire1.setClock(100000);
  Wire1.setTimeOut(50);

  recoverI2CBus(I2C_SDA, I2C_SCL);
  Wire.begin(I2C_SDA, I2C_SCL);
  Wire.setTimeOut(50);
  Wire.setClock(100000);
  if (hasPn532) {
    nfc.SAMConfig();
  }

  // Display, LEDs & Timer wieder aktivieren
  isDisplayDimmed = false;
  touchBtnPressed = false;
  btnWriteConsumed = false;
  showInfoScreen = false;
  lastActivityMs = millis();

  pinMode(TFT_BL, OUTPUT);
  analogWrite(TFT_BL, BL_BRIGHT);
  dispMsg = "Ready";
  dispMsgColor = ST77XX_WHITE;
  updateDisplay();
  beepMode(!isWriteActive());

  // WLAN im Hintergrund wieder verbinden
  if (WIFI_SSID != "" && WIFI_PASS != "") {
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.begin(WIFI_SSID.c_str(), WIFI_PASS.c_str());
  } else {
    WiFi.mode(WIFI_AP);
    WiFi.softAPConfig(Server_IP, Server_IP, Subnet_Mask);
    WiFi.softAP(AP_SSID.c_str(), AP_PASS.c_str());
  }
}

void recoverI2CBus(int sdaPin, int sclPin) {
  pinMode(sdaPin, INPUT_PULLUP);
  pinMode(sclPin, OUTPUT);
  digitalWrite(sclPin, HIGH);
  delay(5);
  for (int i = 0; i < 9; i++) {
    digitalWrite(sclPin, LOW);
    delayMicroseconds(20);
    digitalWrite(sclPin, HIGH);
    delayMicroseconds(20);
  }
  pinMode(sdaPin, OUTPUT);
  digitalWrite(sdaPin, LOW);
  delayMicroseconds(20);
  digitalWrite(sclPin, HIGH);
  delayMicroseconds(20);
  digitalWrite(sdaPin, HIGH);
  delayMicroseconds(20);
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  pinMode(TFT_BL, OUTPUT);
  pinMode(LED_R, OUTPUT);
  pinMode(LED_G, OUTPUT);
  pinMode(LED_B, OUTPUT);
  analogWrite(LED_R, 255);
  analogWrite(LED_G, 255);
  analogWrite(LED_B, 255);
  analogWrite(TFT_BL, BL_BRIGHT);
  lastActivityMs = millis();

  // 1. Display starten (JC2432W328C Standard-ST7789)
  hspi.begin(TFT_SCLK, -1, TFT_MOSI, TFT_CS);
  tft.init(240, 320);
  tft.invertDisplay(false); // Falls Farben invertiert sind, auf false setzen!
  tft.setRotation(DISPLAY_ROTATION); // Ersetzt den alten madctl-Workaround
  // Falls die Farben beim JC2432W328C invertiert sein sollten, hier invertDisplay(true) testen

  // PN532 I2C-Wakeup-Impuls (SDA für 2 ms auf LOW ziehen, falls Chip schläft)
  recoverI2CBus(I2C_SDA, I2C_SCL);
  pinMode(I2C_SDA, OUTPUT);
  digitalWrite(I2C_SDA, LOW);
  delay(5);
  digitalWrite(I2C_SDA, HIGH);
  delay(10);

  Wire.begin(I2C_SDA, I2C_SCL);
  Wire.setTimeOut(50);
  Wire.setClock(100000);
  delay(200);

  // 2. Touchscreen starten (CST820 über Wire1)
  recoverI2CBus(TOUCH_SDA, TOUCH_SCL);
  pinMode(TOUCH_RST, OUTPUT);
  digitalWrite(TOUCH_RST, LOW);
  delay(50);
  digitalWrite(TOUCH_RST, HIGH);
  delay(200);
  Wire1.begin(TOUCH_SDA, TOUCH_SCL);
  Wire1.setClock(100000);
  Wire1.setTimeOut(50);

  Serial.println("ESP32 PN532 setup started");
  pinMode(MODE_PIN, INPUT_PULLUP);
  lastHwState = digitalRead(MODE_PIN);

  LittleFS.begin(true); if (LittleFS.exists("/factory_map.txt")) { File tf = LittleFS.open("/factory_map.txt", "r"); String ts = tf ? tf.readString() : ""; if (tf) tf.close(); if (ts.indexOf("=1\n") >= 0 || ts.indexOf("=1\r") >= 0) LittleFS.remove("/factory_map.txt"); }
  loadConfig();
  updateDisplay();
  beepMode(!isWriteActive());

  // 3. I2C starten (zwingend 100 kHz beim ESP32!)
  recoverI2CBus(I2C_SDA, I2C_SCL);
  Wire.begin(I2C_SDA, I2C_SCL);
  Wire.setTimeOut(50);
  Wire.setClock(100000);
  delay(200);

  if (USE_FUEL_GAUGE) {
    if (!lc.begin(&Wire)) {
      Serial.println("MAX17048 not found!");
    } else {
      hasFuelGauge = true;
      lc.setAlertVoltages(3.4, 4.25);
      delay(350);
      Serial.printf("MAX17048 found! Battery: %.2fV (%.1f%%) Rate: %.1f%%/h\n", lc.cellVoltage(), lc.cellPercent(), lc.chargeRate());
    }
  }

  delay(100);
  nfc.begin();
  uint32_t versiondata = nfc.getFirmwareVersion();
  if (!versiondata) {
    Serial.println("PN532 not found!");
  } else {
    hasPn532 = true;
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
  updateDisplay();
  webServer.on("/factory_map", HTTP_GET, []() { String res = "ACTIVE=" + String(dispSpoolId) + "\n"; if (LittleFS.exists("/factory_map.txt")) { File f = LittleFS.open("/factory_map.txt", "r"); if (f) { res += f.readString(); f.close(); } } webServer.send(200, "text/plain", res); });
  webServer.on("/config", HTTP_GET, handleConfig);
  webServer.on("/index.html", HTTP_GET, handleIndex);
  webServer.on("/", HTTP_GET, handleIndex);
  webServer.on("/material_database.json", HTTP_GET, handleDb);
  webServer.on("/spoolman", HTTP_GET, handleSpoolman);
  webServer.on("/spoolman/add", HTTP_POST, handleSpoolmanAdd);
  webServer.on("/mode", HTTP_GET, handleModeGet);
  webServer.on("/sysinfo", HTTP_GET, []() {
   float vBat = hasFuelGauge ? lc.cellVoltage() : 0.0f;
   int pct = getBatteryPercent();
   String ipStr = (WiFi.status() == WL_CONNECTED) ? WiFi.localIP().toString() : WiFi.softAPIP().toString();
   int rssi = (WiFi.status() == WL_CONNECTED) ? WiFi.RSSI() : 0;
   String json = "{";
   json += "\"hasBat\":" + String(hasFuelGauge ? "true" : "false") + ",";
   json += "\"volt\":" + String(vBat, 2) + ",";
   json += "\"pct\":" + String(pct) + ",";
   json += "\"mah\":" + String(BAT_CAPACITY_MAH) + ",";
   json += "\"pn532\":" + String(hasPn532 ? "true" : "false") + ",";
   json += "\"ip\":\"" + ipStr + "\",";
   json += "\"rssi\":" + String(rssi) + ",";
   json += "\"sleepMin\":" + String(SLEEP_MINUTES) + ",";
   json += "\"board\":\"JC2432W328C\"}";
   webServer.send(200, "application/json", json);
  });
  webServer.on("/batmah", HTTP_POST, []() {
    if (webServer.hasArg("mah")) {
      BAT_CAPACITY_MAH = constrain(webServer.arg("mah").toInt(), 100, 5000);
      applyBatteryCapacity();
      saveConfig();
      if (showInfoScreen) updateDisplay();
      webServer.send(200, "text/plain", String(BAT_CAPACITY_MAH));
    } else {
      webServer.send(400, "text/plain", "Missing mah");
    }
  });
    webServer.on("/batcal", HTTP_POST, []() {
    if (calibrateBattery()) {
      if (showInfoScreen) updateDisplay();
      float vBat = lc.cellVoltage();
      int pct = getBatteryPercent();
      webServer.send(200, "application/json", "{\"ok\":true,\"volt\":" + String(vBat, 2) + ",\"pct\":" + String(pct) + "}");
    } else {
      webServer.send(400, "application/json", "{\"ok\":false}");
    }
  });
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
  static unsigned long offTouchStartMs = 0;

  if (millis() - lastPollMs < 30) return;
  lastPollMs = millis();

  uint16_t rawX = 0, rawY = 0;
  bool touching = readCST820(rawX, rawY);
  if (touching) {
    int tx = 0, ty = 0;
    bool hitWrite = false;
    bool hitOff   = false;

    switch (DISPLAY_ROTATION) {
      case 0:
      case 2: // Hochformat (240 x 320): OFF links (x < 69), WRITE rechts (x >= 69)
        tx = rawX;
        ty = rawY;
        hitOff   = (ty >= 265 && tx < 69);
        hitWrite = (ty >= 265 && tx >= 69);
        break;
      case 1: // Querformat (90°)
        tx = rawY;
        ty = 239 - rawX;
        hitWrite = (tx >= 185 && ty >= 165 && ty < 211);
        hitOff   = (tx >= 185 && ty >= 211);
        break;
      case 3: // Querformat (270°)
        tx = 319 - rawY;
        ty = rawX;
        hitWrite = (tx >= 185 && ty >= 165 && ty < 211);
        hitOff   = (tx >= 185 && ty >= 211);
        break;
    }

    if (isDisplayDimmed) {
      wakeDisplay();
      return;
    }
    wakeDisplay();

    // 1. Wenn das Info-Menü offen ist: [-], [+], [BACK] und [CAL] bedienen
    if (showInfoScreen) {
      static unsigned long lastInfoTapMs = 0;
      if (millis() - lastInfoTapMs < 250) return; // Entprellen
      lastInfoTapMs = millis();

      if (DISPLAY_ROTATION == 1 || DISPLAY_ROTATION == 3) {
        if (ty >= 60 && ty <= 95 && tx >= 105 && tx <= 148) { stepBatteryCapacity(-1); updateDisplay(); return; }
        if (ty >= 60 && ty <= 95 && tx >= 254 && tx <= 298) { stepBatteryCapacity(+1); updateDisplay(); return; }
        if (ty >= 192 && tx < 198)  { showInfoScreen = false; updateDisplay(); return; }
        if (ty >= 192 && tx >= 198) {
          if (isChargingState) {
            calFeedbackTxt = "UNPLUG!";
            updateDisplay();
            playTone(SPK_PIN, 400, 180);
            delay(1400);
            calFeedbackTxt = "";
            updateDisplay();
            return;
          }
          calibrateBattery();
          calFeedbackTxt = "SYNC OK!";
          updateDisplay();
          playTone(SPK_PIN, 1200, 120);
          delay(1400);
          calFeedbackTxt = "";
          updateDisplay();
          return;
        }
      } else {
        if (ty >= 85 && ty <= 120 && tx >= 12 && tx <= 64)   { stepBatteryCapacity(-1); updateDisplay(); return; }
        if (ty >= 85 && ty <= 120 && tx >= 176 && tx <= 230) { stepBatteryCapacity(+1); updateDisplay(); return; }
        if (ty >= 268 && tx < 137)  { showInfoScreen = false; updateDisplay(); return; }
        if (ty >= 268 && tx >= 137) {
          if (isChargingState) {
            calFeedbackTxt = "UNPLUG!";
            updateDisplay();
            playTone(SPK_PIN, 400, 180);
            delay(1400);
            calFeedbackTxt = "";
            updateDisplay();
            return;
          }
          calibrateBattery();
          calFeedbackTxt = "SYNC OK!";
          updateDisplay();
          playTone(SPK_PIN, 1200, 120);
          delay(1400);
          calFeedbackTxt = "";
          updateDisplay();
          return;
        }
      }
      return;
    }

    // 2. Tipp oben rechts auf die Batterieanzeige -> Battery & Info Menü öffnen
    bool hitBattery = (DISPLAY_ROTATION == 1 || DISPLAY_ROTATION == 3)
                      ? (ty <= 40 && tx >= 225)
                      : (ty <= 42 && tx >= 150);
    if (hitBattery) {
      showInfoScreen = true;
      updateDisplay();
      return;
    }

    if (hitOff) {
      if (offTouchStartMs == 0) {
        offTouchStartMs = millis();
        dispMsg = "Hold OFF...";
        dispMsgColor = ST77XX_RED;
        updateDisplay();
      } else if (millis() - offTouchStartMs >= 1200) {
        offTouchStartMs = 0;
        enterDeepSleep();
      }
      return;
    } else {
      offTouchStartMs = 0;
    }

    if (hitWrite && !touchBtnPressed) {
      touchBtnPressed = true;
      Serial.printf("Touch-Button: PRESSED (tx=%d, ty=%d)\n", tx, ty);
      updateDisplay();
    }
  } else {
    if (offTouchStartMs > 0) {
      offTouchStartMs = 0;
      dispMsg = "Ready";
      dispMsgColor = ST77XX_WHITE;
      updateDisplay();
    }
    if (touchBtnPressed && (millis() - lastReleaseMs > 80)) {
      touchBtnPressed = false;
      btnWriteConsumed = false;
      Serial.println("Touch-Button: RELEASED (Active Mode: READ)");
      updateDisplay();
    }
  }
}

void loop() {
  // =========================================================================
  // 1. TASTER, WEBSERVER & DISPLAY-TIMER (Auto-Dim / Status-Reset / Akku)
  // =========================================================================
  updateHwSwitch();
  webServer.handleClient();
  handleTouch();

  // Auto-Power-Off nach eingestellter Inaktivität (SLEEP_MINUTES > 0)
  if (SLEEP_MINUTES > 0 && (millis() - lastActivityMs > (unsigned long)SLEEP_MINUTES * 60000UL)) {
    enterDeepSleep();
  }

  // Dim display after 30s of inactivity
  if (!isDisplayDimmed && (millis() - lastActivityMs > DIM_TIMEOUT_MS)) {
    isDisplayDimmed = true;
    analogWrite(TFT_BL, BL_DIM);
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

  // Check battery indicator & RGB status LED every 15s (without waking the display)
  static unsigned long lastBatCheck = 0;
  static int lastBatPct = -2;
  if (hasFuelGauge && millis() - lastBatCheck > 15000) {
    lastBatCheck = millis();
    updateLed(isWriteActive());
    int curBat = getBatteryPercent();
    if (curBat != lastBatPct) {
      lastBatPct = curBat;
      bool wasDim = isDisplayDimmed;
      updateDisplay();
      if (wasDim) {
        isDisplayDimmed = true;
        analogWrite(TFT_BL, BL_DIM);
      }
    }
  }

  // =========================================================================
  // 2. NFC TAG DETECTION & AUTHENTICATION (fast polling + retry)
  // =========================================================================
  if (!hasPn532) return;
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
  
  wakeDisplay(); // Setzt lastActivityMs zurück, sobald ein RFID-Tag erkannt wird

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
      else { dispSpoolId = 0; }
      dispSpoolRemG = -1.0f;
      lookupMaterialInDb(matId);
      spoolData = tagStr;
      dispMsg   = "Read OK (" + matId + ")";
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
  wakeDisplay();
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
  String htmStr = AP_SSID + "|-|" + WIFI_SSID + "|-|" + WIFI_HOSTNAME + "|-|" + PRINTER_HOSTNAME + "|-|" + SPOOLMAN_HOST + "|-|" + SPOOLMAN_PORT + "|-|" + String(SLEEP_MINUTES) + "|-|" + String(BAT_CAPACITY_MAH);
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
    }
    if (webServer.hasArg("spoolman_port")) {
      SPOOLMAN_PORT = webServer.arg("spoolman_port");
      SPOOLMAN_PORT.trim();
    }
    if (webServer.hasArg("sleep_min")) {
      SLEEP_MINUTES = constrain(webServer.arg("sleep_min").toInt(), 0, 240);
    }
    if (webServer.hasArg("bat_mah")) {
      BAT_CAPACITY_MAH = constrain(webServer.arg("bat_mah").toInt(), 100, 5000);
      applyBatteryCapacity(); 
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
  wakeDisplay();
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

    dispSpoolId = (linkedSpoolId > 0 && linkedSpoolId < 100000) ? linkedSpoolId : 0; String snUse = (lastTagSerial.length() == 6) ? lastTagSerial : (spoolData.length() >= 34 ? spoolData.substring(28, 34) : ""); if (dispSpoolId > 0 && snUse.length() == 6 && snUse != "000000") { saveFactorySerialMap(snUse, dispSpoolId); if (WiFi.status() == WL_CONNECTED && SPOOLMAN_HOST.length() > 0) { WiFiClient smCli; HTTPClient smHttp; smHttp.setTimeout(2500); if (smHttp.begin(smCli, getSpoolmanBaseUrl() + "/api/v1/spool/" + String(dispSpoolId))) { smHttp.addHeader("Content-Type", "application/json"); smHttp.PATCH("{\"lot_nr\":\"" + snUse + "\"}"); smHttp.end(); } } } dispSpoolRemG = -1.0f; if (webServer.hasArg("materialBrand")) dispBrand = webServer.arg("materialBrand");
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
      if (instr(iniData, "SLEEP_MIN=")) {
        String sm = split(iniData, "SLEEP_MIN=", "\r\n");
        sm.trim();
        SLEEP_MINUTES = constrain(sm.toInt(), 0, 240);
      }
      if (instr(iniData, "BAT_MAH=")) {
        String bm = split(iniData, "BAT_MAH=", "\r\n");
        bm.trim();
        BAT_CAPACITY_MAH = constrain(bm.toInt(), 100, 5000);
      }
      if (instr(iniData, "MODE=")) {
        iniData.toLowerCase();
        readMode = (iniData.indexOf("mode=read") != -1);
      }
    }
  } else {
    saveConfig();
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