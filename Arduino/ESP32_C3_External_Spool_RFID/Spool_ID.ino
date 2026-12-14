#define LED_BUILTIN_C3 8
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
#define I2C_SDA 4
#define I2C_SCL 5

Adafruit_PN532 nfc(-1, -1, &Wire);
void blinkLed(int count = 1, int onMs = 80) {
  for (int i = 0; i < count; i++) {
    if (i + 1 < count) delay(60);
  }
}

// Current display values
String dispBrand  = "Generic";
String dispType   = "PLA";
String dispSize   = "1 KG";
String dispColor  = "0000FF";
String dispMsg    = "Ready...";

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

String lastReadData = "";
String lastReadStatus = "";
unsigned long readSeq = 0;

void saveConfig() {
  File file = LittleFS.open("/config.ini", "w");
  if (file) {
    file.print("\r\nAP_SSID=" + AP_SSID + "\r\nAP_PASS=" + AP_PASS +
               "\r\nWIFI_SSID=" + WIFI_SSID + "\r\nWIFI_PASS=" + WIFI_PASS +
               "\r\nWIFI_HOST=" + WIFI_HOSTNAME + "\r\nPRINTER_HOST=" + PRINTER_HOSTNAME +
               "\r\nSPOOLMAN_HOST=" + SPOOLMAN_HOST + "\r\nSPOOLMAN_PORT=" + SPOOLMAN_PORT +
               "\r\nMODE=read\r\n");
    file.close();
  }
}

String lenToWeightCpp(String lenStr) {
  int n = lenStr.toInt();
  if (n >= 300) return "1 KG";
  if (n >= 220) return "750 G";
  if (n >= 180) return "600 G";
  if (n >= 120) return "500 G";
  return "250 G";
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

void setup() {
  pinMode(LED_BUILTIN_C3, OUTPUT);
  digitalWrite(LED_BUILTIN_C3, HIGH);
  Serial.begin(115200);
  delay(1500);
  Serial.println("\n=== ESP32-C3 External Spool RFID Reader (Read-Only) ===");

  if (!LittleFS.begin(true)) {
    Serial.println("LittleFS mount failed!");
  }
  loadConfig();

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
    Serial.print("Connecting to WiFi: " + WIFI_SSID);
    WiFi.begin(WIFI_SSID.c_str(), WIFI_PASS.c_str());
    unsigned long startAttempt = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - startAttempt < 15000) {
      delay(500);
      Serial.print(".");
    }
    Serial.println();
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

  webServer.on("/factory_map", HTTP_GET, []() { String res = "ACTIVE=" + String(dispSpoolId) + "\n"; if (LittleFS.exists("/factory_map.txt")) { File f = LittleFS.open("/factory_map.txt", "r"); if (f) { res += f.readString(); f.close(); } } webServer.send(200, "text/plain", res); });
  webServer.on("/mode", HTTP_GET, []() {
    String json = "{\"mode\":\"read\",\"setupMode\":\"read\",\"hwPressed\":false,\"bat\":-1,\"seq\":" + String(readSeq) + ",\"status\":\"" + lastReadStatus + "\",\"data\":\"" + lastReadData + "\"}";
    webServer.send(200, "application/json", json);
  });
  webServer.on("/config", HTTP_GET, handleConfig);
  webServer.on("/index.html", HTTP_GET, handleIndex);
  webServer.on("/", HTTP_GET, handleIndex);
  webServer.on("/material_database.json", HTTP_GET, handleDb);
  webServer.on("/spoolman", HTTP_GET, handleSpoolman);
  webServer.on("/spoolman/add", HTTP_POST, handleSpoolmanAdd);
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
  webServer.handleClient();

  static unsigned long lastWifiLogMs = 0;
  if (millis() - lastWifiLogMs >= 30000) {
    lastWifiLogMs = millis();
    if (WiFi.status() == WL_CONNECTED) {
      Serial.printf("[WiFi] Connected | IP: %s | RSSI: %d dBm\n", WiFi.localIP().toString().c_str(), WiFi.RSSI());
    } else {
      Serial.printf("[WiFi] Disconnected (status=%d) | AP: %s\n", (int)WiFi.status(), WiFi.softAPIP().toString().c_str());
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
    if (!false) {
      lastReadData = "";
      lastReadStatus = "AUTH_FAIL";
      readSeq++;
    }
    delay(200);
    lastTagTime = millis();
    return;
  }
  authFailStreak = 0;

  // =========================================================================
  // 3. READ MODE WITH BLOCK RETRY
  // =========================================================================
  if (true) {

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
    } else {
      dispMsg   = "Read FAILED!";
    }

    if (readOk) {
    } else {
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
  }
  webServer.send(200, "text/plain", "OK");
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
    lookupSpoolmanDirectCpp(webServer.arg("materialType"), false);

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