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
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <Fonts/FreeSans9pt7b.h>
#include <Fonts/FreeSansBold9pt7b.h>
#include <Fonts/FreeSansBold12pt7b.h>
#include <rom/miniz.h>

// Onboard RGB-LED (Low-Aktiv: LOW = An, HIGH = Aus)
#define LED_R 4
#define LED_G 16
#define LED_B 17

#define PN532_IRQ   32
#define PN532_RESET 33
#define SPK_PIN     26   // Onboard-Lautsprecher-Anschluss (oder frei waehlbar)
#define MODE_PIN    0   // Freier Pin fuer deinen Taster gegen GND (mit INPUT_PULLUP)
#define BAT_PIN     35   // Freier ADC1-Pin an der 2. weißen JST-Buchse (mit 1:1 Spannungsteiler)

// Display-Ausrichtung (0 = Hoch, 1 = Quer, 2 = Hoch 180°, 3 = Quer 180°)
#define DISPLAY_ROTATION 2

// ESP32-2432S032N Onboard ST7789 LCD (HSPI)
#define TFT_MOSI    13
#define TFT_SCLK    14
#define TFT_CS      15
#define TFT_DC       2
#define TFT_RST     -1
#define TFT_BL      27

Adafruit_PN532 nfc(PN532_IRQ, PN532_RESET);
SPIClass hspi(HSPI);
Adafruit_ST7789 tft = Adafruit_ST7789(&hspi, TFT_CS, TFT_DC, TFT_RST);

// Aktuelle Anzeige-Werte fürs Display
String dispBrand  = "Generic";
String dispType   = "PLA";
String dispSize   = "1 KG";
String dispColor  = "0000FF";
String dispMsg    = "Bereit...";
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
String AP_SSID = "K2_RFID";
String AP_PASS = "password";
String WIFI_SSID = "";
String WIFI_PASS = "";
String WIFI_HOSTNAME = "k2.local";
String PRINTER_HOSTNAME = "";
String SPOOLMAN_HOST = "";
bool encrypted = false;

bool readMode = true; // Standard im Setup: READ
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
               "\r\nMODE=" + String(readMode ? "read" : "write") + "\r\n");
    file.close();
  }
}

bool isWriteActive() {
  return (!readMode) || (digitalRead(MODE_PIN) == LOW);
}

void updateHwSwitch() {
  int hwState = digitalRead(MODE_PIN);
  if (hwState != lastHwState) {
    lastHwState = hwState;
    bool activeWrite = isWriteActive();
    updateDisplay();
    beepMode(!activeWrite);
    Serial.printf("Taster: %s (Aktiver Modus: %s)\n", hwState == LOW ? "GEDRUECKT" : "LOSGELASSEN", activeWrite ? "SCHREIBEN" : "LESEN");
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
  int dim = 235; // 255 = aus, 235 = angenehm dezent, 0 = volle Helligkeit
  analogWrite(LED_R, writeAct ? dim : 255);  // Rot bei WRITE
  analogWrite(LED_G, writeAct ? 255 : dim);  // Grün bei READ
  analogWrite(LED_B, 255);                   // Blau immer aus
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

void lookupMaterialInDb(const String &matId) {
  dispBrand = "Unknown";
  dispType  = "ID: " + matId;

  if (!LittleFS.exists("/idmap.txt")) return;
  File f = LittleFS.open("/idmap.txt", "r");
  if (!f) return;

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
      }
      break;
    }
  }
  f.close();
}

int getBatteryPercent() {
  if (BAT_PIN < 0) return -1;
  uint32_t mv = 0;
  for (int i = 0; i < 8; i++) {
    mv += analogReadMilliVolts(BAT_PIN);
    delay(2);
  }
  float batVolt = (mv / 8.0f) * 2.0f / 1000.0f; // Faktor 2 wegen 1:1 Spannungsteiler
  if (batVolt < 2.5f) return -1; // Kein Akku angeschlossen / Pin offen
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

void updateDisplay() {
  uint16_t bgCol      = tft.color565(24, 28, 36);
  uint16_t cardCol    = tft.color565(38, 44, 56);
  uint16_t borderCol  = tft.color565(65, 75, 92);
  uint16_t labelCol   = tft.color565(160, 174, 192);
  uint16_t readBadge  = tft.color565(34, 139, 87);
  uint16_t writeBadge = tft.color565(200, 45, 45);
  bool writeAct       = isWriteActive();
  int batPct          = getBatteryPercent();

  updateLed(writeAct);
  tft.fillScreen(bgCol);

  // Materialname und ID trennen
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
  uint16_t statusTextCol = (dispMsgColor == ST77XX_RED) ? tft.color565(255, 95, 95) : tft.color565(110, 231, 160);
  uint16_t headerCol = writeAct ? writeBadge : readBadge;

  if (DISPLAY_ROTATION == 1 || DISPLAY_ROTATION == 3) {
    // ================= QUERFORMAT (320 x 240) =================
    tft.fillRoundRect(10, 8, 300, 30, 8, headerCol);
    String modeTxt = writeAct ? (lastHwState == LOW ? "WRITE (BTN)" : "WRITE MODE") : "READ MODE";
    int hdrW = (batPct >= 0) ? 215 : 300;
    printCenteredInBox(modeTxt, 10, hdrW, 29, &FreeSansBold9pt7b, ST77XX_WHITE);
    if (batPct >= 0) drawBatteryIcon(274, 16, batPct);

    // BRAND
    tft.fillRoundRect(10, 44, 204, 42, 6, cardCol);
    tft.drawRoundRect(10, 44, 204, 42, 6, borderCol);
    tft.setFont(&FreeSans9pt7b); tft.setTextColor(labelCol); tft.setCursor(18, 60); tft.print("BRAND");
    tft.setFont(&FreeSansBold9pt7b); tft.setTextColor(ST77XX_WHITE); tft.setCursor(18, 80);
    tft.print(dispBrand.length() > 17 ? dispBrand.substring(0, 16) + ".." : dispBrand);

    // MATERIAL + ID
    tft.fillRoundRect(10, 92, 204, 60, 6, cardCol);
    tft.drawRoundRect(10, 92, 204, 60, 6, borderCol);
    tft.setFont(&FreeSans9pt7b); tft.setTextColor(labelCol); tft.setCursor(18, 108); tft.print("MATERIAL");
    if (matIdBadge != "") {
      tft.setTextColor(tft.color565(130, 180, 255)); tft.setCursor(132, 108); tft.print(matIdBadge);
    }
    tft.setFont(&FreeSansBold9pt7b); tft.setTextColor(ST77XX_WHITE); tft.setCursor(18, 134);
    tft.print(matName.length() > 18 ? matName.substring(0, 17) + ".." : matName);

    // SIZE (einzeilig)
    tft.fillRoundRect(10, 158, 204, 30, 6, cardCol);
    tft.drawRoundRect(10, 158, 204, 30, 6, borderCol);
    tft.setFont(&FreeSans9pt7b); tft.setTextColor(labelCol); tft.setCursor(18, 178); tft.print("SIZE:");
    tft.setFont(&FreeSansBold9pt7b); tft.setTextColor(ST77XX_WHITE); tft.setCursor(74, 178); tft.print(dispSize);

    // COLOR (rechts)
    tft.fillRoundRect(222, 44, 88, 144, 6, cardCol);
    tft.drawRoundRect(222, 44, 88, 144, 6, borderCol);
    tft.setFont(&FreeSans9pt7b); tft.setTextColor(labelCol); tft.setCursor(238, 61); tft.print("COLOR");
    tft.fillRoundRect(232, 70, 68, 86, 6, spoolCol);
    tft.drawRoundRect(232, 70, 68, 86, 6, ST77XX_WHITE);
    tft.setFont(&FreeSans9pt7b); tft.setTextColor(ST77XX_WHITE); tft.setCursor(231, 180); tft.print("#" + hexUpper);

    // STATUS UNTEN
    tft.fillRoundRect(10, 194, 300, 38, 6, cardCol);
    tft.drawRoundRect(10, 194, 300, 38, 6, borderCol);
    String m = dispMsg.length() > 26 ? dispMsg.substring(0, 25) + ".." : dispMsg;
    printCenteredInBox(m, 10, 300, 218, &FreeSansBold9pt7b, statusTextCol);

  } else {
    // ================= HOCHFORMAT (240 x 320) - 1-Spalten-Design =================
    // 1. Header (y = 8, H = 34)
    tft.fillRoundRect(8, 8, 224, 34, 8, headerCol);
    String modeTxt = writeAct ? (lastHwState == LOW ? "WRITE (BTN)" : "WRITE MODE") : "READ MODE";
    int hdrW = (batPct >= 0) ? 145 : 224;
    printCenteredInBox(modeTxt, 8, hdrW, 31, &FreeSansBold9pt7b, ST77XX_WHITE);
    if (batPct >= 0) drawBatteryIcon(198, 18, batPct);

    // 2. BRAND (y = 48, H = 48)
    tft.fillRoundRect(8, 48, 224, 48, 6, cardCol);
    tft.drawRoundRect(8, 48, 224, 48, 6, borderCol);
    tft.setFont(&FreeSans9pt7b); tft.setTextColor(labelCol); tft.setCursor(16, 65); tft.print("BRAND");
    tft.setFont(&FreeSansBold9pt7b); tft.setTextColor(ST77XX_WHITE); tft.setCursor(16, 87);
    tft.print(dispBrand.length() > 19 ? dispBrand.substring(0, 18) + ".." : dispBrand);

    // 3. MATERIAL + ID (y = 102, H = 56)
    tft.fillRoundRect(8, 102, 224, 56, 6, cardCol);
    tft.drawRoundRect(8, 102, 224, 56, 6, borderCol);
    tft.setFont(&FreeSans9pt7b); tft.setTextColor(labelCol); tft.setCursor(16, 119); tft.print("MATERIAL");
    if (matIdBadge != "") {
      tft.setTextColor(tft.color565(130, 180, 255)); tft.setCursor(148, 119); tft.print(matIdBadge);
    }
    tft.setFont(&FreeSansBold9pt7b); tft.setTextColor(ST77XX_WHITE); tft.setCursor(16, 145);
    tft.print(matName.length() > 19 ? matName.substring(0, 18) + ".." : matName);

    // 4. SIZE einzeilig (y = 164, H = 34)
    tft.fillRoundRect(8, 164, 224, 34, 6, cardCol);
    tft.drawRoundRect(8, 164, 224, 34, 6, borderCol);
    tft.setFont(&FreeSans9pt7b); tft.setTextColor(labelCol); tft.setCursor(16, 186); tft.print("SPOOL SIZE:");
    tft.setFont(&FreeSansBold9pt7b); tft.setTextColor(ST77XX_WHITE); tft.setCursor(135, 186); tft.print(dispSize);

    // 5. COLOR über volle Breite mit Hex-Wert daneben (y = 204, H = 62)
    tft.fillRoundRect(8, 204, 224, 62, 6, cardCol);
    tft.drawRoundRect(8, 204, 224, 62, 6, borderCol);
    tft.setFont(&FreeSans9pt7b); tft.setTextColor(labelCol); tft.setCursor(16, 225); tft.print("COLOR");
    tft.setFont(&FreeSansBold9pt7b); tft.setTextColor(ST77XX_WHITE); tft.setCursor(16, 250); tft.print("#" + hexUpper);
    tft.fillRoundRect(148, 212, 74, 46, 6, spoolCol);
    tft.drawRoundRect(148, 212, 74, 46, 6, ST77XX_WHITE);

    // 6. STATUS UNTEN (y = 272, H = 40)
    tft.fillRoundRect(8, 272, 224, 40, 6, cardCol);
    tft.drawRoundRect(8, 272, 224, 40, 6, borderCol);
    String m = dispMsg.length() > 21 ? dispMsg.substring(0, 20) + ".." : dispMsg;
    printCenteredInBox(m, 8, 224, 297, &FreeSansBold9pt7b, statusTextCol);
  }
}


void setup() {
  Serial.begin(115200);
  pinMode(TFT_BL, OUTPUT);
  pinMode(LED_R, OUTPUT);
  pinMode(LED_G, OUTPUT);
  pinMode(LED_B, OUTPUT);
  analogWrite(LED_R, 255);
  analogWrite(LED_G, 255);
  analogWrite(LED_B, 255);
  digitalWrite(TFT_BL, HIGH); // Hintergrundbeleuchtung an
  hspi.begin(TFT_SCLK, -1, TFT_MOSI, TFT_CS);
  tft.init(240, 320);
  tft.setRotation(DISPLAY_ROTATION); // Querformat (1 oder 3 je nach Einbaurichtung)
  Serial.println("ESP32 PN532 setup started");
  pinMode(MODE_PIN, INPUT_PULLUP);
  lastHwState = digitalRead(MODE_PIN);

  LittleFS.begin(true);
  loadConfig();
  updateDisplay();
  beepMode(!isWriteActive());

  Wire.begin(21, 22);
  nfc.begin();
  uint32_t versiondata = nfc.getFirmwareVersion();
  if (!versiondata) {
    Serial.println("PN532 nicht gefunden! I2C-Schalter & Verkabelung pruefen.");
  } else {
    Serial.printf("PN532 gefunden (Chip PN5%02X)\n", (versiondata >> 24) & 0xFF);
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
      Serial.print("ESP32-Heimnetz-IP: ");
      Serial.println(WiFi.localIP());
      Serial.printf("WLAN Signalstaerke (RSSI): %d dBm\n", WiFi.RSSI());
    }
  }

  if (!connectedToHome) {
    WiFi.mode(WIFI_AP);
    WiFi.setSleep(false);
    WiFi.softAPConfig(Server_IP, Server_IP, Subnet_Mask);
    bool apStarted = WiFi.softAP(AP_SSID.c_str(), AP_PASS.c_str());
    Serial.printf("AP Fallback gestartet: %s | Name: %s | IP: %s\n", apStarted ? "ja" : "nein", AP_SSID.c_str(), WiFi.softAPIP().toString().c_str());
  }

  if (WIFI_HOSTNAME != "") {
    String mdnsHost = WIFI_HOSTNAME;
    mdnsHost.replace(".local", "");
    MDNS.begin(mdnsHost.c_str());
  }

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

void loop() {
updateHwSwitch();
webServer.handleClient();

static unsigned long lastBatCheck = 0;
if (BAT_PIN >= 0 && millis() - lastBatCheck > 30000) {
   lastBatCheck = millis();
  updateDisplay();
}

static unsigned long lastNfcCheck = 0;
static unsigned long lastTagTime = 0;
if (millis() - lastTagTime < 2000) {
  return; // 2 Sekunden Cooldown nach einem Tag, aber Webserver läuft ungebremst weiter!
}
if (millis() - lastNfcCheck < 200) {
  return;
}
lastNfcCheck = millis();

  uint8_t uid[7] = {0};
  uint8_t uidLength = 0;
  if (!nfc.readPassiveTargetID(PN532_MIFARE_ISO14443A, uid, &uidLength, 50)) {
    return;
  }

  if (uidLength != 4) {
    Serial.println("Unsupported card type");
    playTone(SPK_PIN, 400, 400);
    delay(2000);
    return;
  }

  encrypted = false;
  createKey(uid);

  bool authOk = nfc.mifareclassic_AuthenticateBlock(uid, uidLength, 7, 0, key);
  if (!authOk) {
    if (!nfc.readPassiveTargetID(PN532_MIFARE_ISO14443A, uid, &uidLength, 100)) {
      return;
    }
    authOk = nfc.mifareclassic_AuthenticateBlock(uid, uidLength, 7, 0, ekey);
    if (!authOk) {
      Serial.println("Both keys failed");
      if (!isWriteActive()) {
        lastReadData = "";
        lastReadStatus = "AUTH_FAIL";
        readSeq++;
      }
      playTone(SPK_PIN, 400, 150);
      delay(300);
      playTone(SPK_PIN, 400, 150);
      delay(1500);
      return;
    }
    encrypted = true;
  }

    if (!isWriteActive()) {
    String tagStr = "";
    bool readOk = true;
    for (uint8_t blockID = 4; blockID < 7; blockID++) {
      uint8_t buffer[16];
      if (!nfc.mifareclassic_ReadDataBlock(blockID, buffer)) {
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
      String matId = tagStr.substring(12, 17);
      lookupMaterialInDb(matId);
      dispColor = tagStr.substring(18, 24);
      dispSize  = lenToWeightCpp(tagStr.substring(24, 28));
      dispMsg   = "Read OK (ID: " + tagStr.substring(12, 17) + ")";
      dispMsgColor = tft.color565(46, 125, 50);
    } else {
      dispMsg   = "Tag read failed";
      dispMsgColor = ST77XX_RED;
    }
    updateDisplay();

    if (readOk) {
      beepMode(true);
    } else {
      playTone(SPK_PIN, 400, 300);
    }
  } else {
    byte blockData[17];
    byte encData[16];
    int blockID = 4;
    for (unsigned int i = 0; i < spoolData.length(); i += 16) {
      spoolData.substring(i, i + 16).getBytes(blockData, 17);
      if (blockID >= 4 && blockID < 7) {
        aes.encrypt(1, blockData, encData);
        nfc.mifareclassic_WriteDataBlock(blockID, encData);
      }
      blockID++;
    }
    if (!encrypted) {
      uint8_t buffer[16];
      if (nfc.mifareclassic_ReadDataBlock(7, buffer)) {
        for (int i = 0; i < 6; i++) {
          buffer[i] = ekey[i];
          buffer[10 + i] = ekey[i];
        }
        nfc.mifareclassic_WriteDataBlock(7, buffer);
      }
    }
    Serial.println("Card processed successfully");
    dispMsg = "Tag written OK!";
    dispMsgColor = tft.color565(46, 125, 50);
    updateDisplay();
    beepMode(false);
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
  String json = "{\"mode\":\"" + String(activeWrite ? "write" : "read") + "\",";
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
    readMode = (webServer.arg("mode") == "read");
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
  String htmStr = AP_SSID + "|-|" + WIFI_SSID + "|-|" + WIFI_HOSTNAME + "|-|" + PRINTER_HOSTNAME + "|-|" + SPOOLMAN_HOST;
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
  String baseUrl = SPOOLMAN_HOST;
  if (!baseUrl.startsWith("http://") && !baseUrl.startsWith("https://")) baseUrl = "http://" + baseUrl;
  int schemeEnd = baseUrl.indexOf("://") + 3;
  if (baseUrl.indexOf(":", schemeEnd) == -1 && baseUrl.indexOf("/", schemeEnd) == -1) baseUrl += ":7912";
  while (baseUrl.endsWith("/")) baseUrl.remove(baseUrl.length() - 1);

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
  String baseUrl = SPOOLMAN_HOST; baseUrl.trim();
  if (!baseUrl.startsWith("http://") && !baseUrl.startsWith("https://")) baseUrl = "http://" + baseUrl;
  int se = baseUrl.indexOf("://") + 3;
  if (baseUrl.indexOf(":", se) == -1 && baseUrl.indexOf("/", se) == -1) baseUrl += ":7912";
  while (baseUrl.endsWith("/")) baseUrl.remove(baseUrl.length() - 1);
  baseUrl += "/api/v1";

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
  String fullFName = fName + " (" + cName + ")";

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
    if (http.GET() == 200) filamentId = findJsonIdByName(http.getString(), fullFName, vendorId);
    http.end();
  }
  if (filamentId == -1 && http.begin(baseUrl + "/filament")) {
    http.addHeader("Content-Type", "application/json");
    String fBody = "{\"name\":\"" + fullFName + "\",\"vendor_id\":" + String(vendorId) + ",\"material\":\"" + mat + "\",\"diameter\":" + String(dia, 2) + ",\"color_hex\":\"" + hex + "\"";
    if (nTemp > 0) fBody += ",\"settings_extruder_temp\":" + String(nTemp);
    if (bTemp > 0) fBody += ",\"settings_bed_temp\":" + String(bTemp);
    if (dens > 0) fBody += ",\"density\":" + String(dens, 2);
    fBody += ",\"comment\":\"Created by: K2 RFID | Creality DB ID: " + matId + "\"}";
    int c = http.POST(fBody);
    if (c == 200 || c == 201) filamentId = extractFirstId(http.getString());
    http.end();
  }
  if (filamentId == -1) { webServer.send(500, "text/plain", "Filament error"); return; }

  if (http.begin(baseUrl + "/spool")) {
    http.addHeader("Content-Type", "application/json");
    String sBody = "{\"filament_id\":" + String(filamentId) + ",\"initial_weight\":" + String(weight) + ",\"remaining_weight\":" + String(weight) + ",\"comment\":\"RFID tagged for K2 (Creality DB ID: " + matId + ")\"}";
    int c = http.POST(sBody);
    http.end();
    if (c == 200 || c == 201) { webServer.send(200, "text/plain", "Spool created: " + fullFName); return; }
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
    String serialNum = String(random(100000, 999999));
    String reserve = "000000";
    spoolData = "AB124" + vendorId + "A2" + filamentId + color + filamentLen + serialNum + reserve + "00000000";
    File file = LittleFS.open("/spool.ini", "w");
    if (file) { file.print(spoolData); file.close(); }

    if (webServer.hasArg("materialBrand")) dispBrand = webServer.arg("materialBrand");
    dispType = webServer.hasArg("materialTypeName") ? webServer.arg("materialTypeName") : ("ID: " + webServer.arg("materialType"));
    dispSize = webServer.arg("materialWeight");
    dispColor = materialColor;
    dispMsg = "Spool settings saved";
    dispMsgColor = tft.color565(46, 125, 50);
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
