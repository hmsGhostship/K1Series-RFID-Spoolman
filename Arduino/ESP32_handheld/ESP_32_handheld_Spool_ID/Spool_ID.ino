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

#define PN532_IRQ   32
#define PN532_RESET 33
#define SPK_PIN     27
#define MODE_PIN    26

// Neue Pins für Waveshare 2" ST7789 LCD (HSPI)
#define TFT_MOSI    13
#define TFT_SCLK    14
#define TFT_CS      15
#define TFT_DC      16
#define TFT_RST      4
#define TFT_BL      17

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

void updateDisplay() {
  // Hintergrund hellgrau wie im WebIF (#E0E0E0)
  uint16_t bgCol   = tft.color565(224, 224, 224);
  uint16_t pillCol = tft.color565(208, 215, 222);
  uint16_t boxBg   = ST77XX_WHITE;
  bool writeAct    = isWriteActive();

  tft.fillScreen(bgCol);

  // 1. Oben: Mode-Badge (wie im WebIF)
  tft.fillRoundRect(55, 8, 210, 26, 13, pillCol);
  tft.setTextSize(2);
  tft.setTextColor(writeAct ? tft.color565(198, 40, 40) : tft.color565(46, 125, 50));
  String modeTxt = writeAct ? (lastHwState == LOW ? "MODE: WRITE (BTN)" : "MODE: WRITE") : "MODE: READ";
  int16_t x1, y1; uint16_t w, h;
  tft.getTextBounds(modeTxt, 0, 0, &x1, &y1, &w, &h);
  tft.setCursor((320 - w) / 2, 14);
  tft.print(modeTxt);

  // 2. Vier Zeilen (Labels links, Werteboxen rechts)
  const char* labels[4] = { "Brand:", "Type:", "Size:", "Color:" };
  String vals[4] = { dispBrand, dispType, dispSize, "" };

  for (int i = 0; i < 4; i++) {
    int y = 46 + i * 38;
    tft.setTextSize(2);
    tft.setTextColor(ST77XX_BLACK);
    tft.setCursor(14, y + 6);
    tft.print(labels[i]);

    if (i < 3) {
      tft.fillRoundRect(110, y, 196, 28, 4, boxBg);
      tft.drawRoundRect(110, y, 196, 28, 4, tft.color565(120, 120, 120));
      tft.setCursor(118, y + 6);
      String txt = vals[i];
      if (txt.length() > 15) txt = txt.substring(0, 14) + ".";
      tft.print(txt);
    } else {
      // Farbfeld wie im WebIF
      tft.fillRect(110, y, 196, 28, ST77XX_WHITE);
      tft.drawRect(110, y, 196, 28, ST77XX_BLACK);
      tft.fillRect(114, y + 4, 188, 20, hexTo565(dispColor));
    }
  }

  // 3. Unten: Statusmeldung (grün oder rot wie im Screenshot)
  tft.setTextSize(2);
  tft.setTextColor(dispMsgColor);
  String m = dispMsg;
  if (m.length() > 25) m = m.substring(0, 24) + ".";
  tft.getTextBounds(m, 0, 0, &x1, &y1, &w, &h);
  tft.setCursor((320 - w) / 2, 208);
  tft.print(m);
}

void setup() {
  Serial.begin(115200);
  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, HIGH); // Hintergrundbeleuchtung an
  hspi.begin(TFT_SCLK, -1, TFT_MOSI, TFT_CS);
  tft.init(240, 320);
  tft.setRotation(1); // Querformat (1 oder 3 je nach Einbaurichtung)
  updateDisplay();
  Serial.println("ESP32 PN532 setup started");
  pinMode(MODE_PIN, INPUT_PULLUP);
  lastHwState = digitalRead(MODE_PIN);

  LittleFS.begin(true);
  loadConfig();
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
  webServer.on("/favicon.ico", HTTP_GET, []() { webServer.send(204); });
  webServer.on("/update.html", HTTP_POST, []() {
    webServer.send(200, "text/plain", upMsg);
    delay(1000);
    ESP.restart();
  }, []() { handleFwUpdate(); });
  webServer.on("/updatedb.html", HTTP_POST, []() {
    webServer.send(200, "text/plain", upMsg);
    delay(1000);
    ESP.restart();
  }, []() { handleDbUpdate(); });
  webServer.onNotFound(handle404);
  webServer.begin();
}

void loop() {
  updateHwSwitch();
  webServer.handleClient();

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
      dispBrand = "RFID Tag";
      dispType  = "ID: " + tagStr.substring(12, 17);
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

void handleModeGet() {
  updateHwSwitch();
  bool activeWrite = isWriteActive();
  String json = "{\"mode\":\"" + String(activeWrite ? "write" : "read") + "\",";
  json += "\"setupMode\":\"" + String(readMode ? "read" : "write") + "\",";
  json += "\"hwPressed\":" + String(lastHwState == LOW ? "true" : "false") + ",";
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
        String m = split(iniData, "MODE=", "\r\n");
        m.trim();
        m.toLowerCase();
        readMode = (m == "read");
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
