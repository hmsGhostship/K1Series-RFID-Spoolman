#include <SPI.h>
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <ESP8266mDNS.h>
#include <ESP8266HTTPClient.h>
#include <LittleFS.h>
#include "src/includes.h"

#define SS_PIN 15
#define RST_PIN 0
#define SPK_PIN 16
#define MODE_PIN 4  // D2 am NodeMCU (gegen GND schalten für LESEN)

MFRC522 mfrc522(SS_PIN, RST_PIN);
MFRC522::MIFARE_Key key;
MFRC522::MIFARE_Key ekey;
ESP8266WebServer webServer(80);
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

bool readMode = false;
int lastHwState = HIGH;
String lastReadData = "";
String lastReadStatus = "";
unsigned long readSeq = 0;

void beepMode(bool isRead) {
  if (isRead) {
    // 2x kurzer hoher Piepton = LESEN
    tone(SPK_PIN, 1200, 100);
    delay(150);
    tone(SPK_PIN, 1200, 100);
  } else {
    // 1x langer tieferer Piepton = SCHREIBEN
    tone(SPK_PIN, 800, 300);
  }
}

void updateHwSwitch() {
  int hwState = digitalRead(MODE_PIN);
  if (hwState != lastHwState) {
    lastHwState = hwState;
    readMode = (hwState == LOW);
    beepMode(readMode);
    Serial.printf("Hardware-Schalter: %s\n", readMode ? "LESEN" : "SCHREIBEN");
  }
}

void setup()
{
  Serial.begin(115200);
  Serial.println("ESP8266 setup started");
  pinMode(SPK_PIN, OUTPUT);
  pinMode(MODE_PIN, INPUT_PULLUP);
  lastHwState = digitalRead(MODE_PIN);
  readMode = (lastHwState == LOW);

  LittleFS.begin();
  loadConfig();
  beepMode(readMode);
  SPI.begin();
  mfrc522.PCD_Init();
  key = {255, 255, 255, 255, 255, 255};
  if (AP_SSID == "" || AP_PASS == "")
  {
    AP_SSID = "K2_RFID";
    AP_PASS = "password";
  }
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAPConfig(Server_IP, Server_IP, Subnet_Mask);
  bool apStarted = WiFi.softAP(AP_SSID.c_str(), AP_PASS.c_str());

  Serial.printf("AP gestartet: %s | Name: %s | IP: %s\n", apStarted ? "ja" : "nein", AP_SSID.c_str(), WiFi.softAPIP().toString().c_str());

  if (WIFI_SSID != "" && WIFI_PASS != "")
  {
    WiFi.setAutoConnect(true);
    WiFi.setAutoReconnect(true);
    WiFi.hostname(WIFI_HOSTNAME);
    WiFi.begin(WIFI_SSID.c_str(), WIFI_PASS.c_str());
    if (WiFi.waitForConnectResult() == WL_CONNECTED)
    {
      Serial.print("ESP8266-Heimnetz-IP: ");
      Serial.println(WiFi.localIP());
    }
  }
  if (WIFI_HOSTNAME != "")
  {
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
  webServer.on("/update.html", HTTP_POST, []() {
    webServer.send(200, "text/plain", upMsg);
    delay(1000);
    ESP.restart();
  }, []() {
    handleFwUpdate();
  });
  webServer.on("/updatedb.html", HTTP_POST, []() {
    webServer.send(200, "text/plain", upMsg);
    delay(1000);
    ESP.restart();
  }, []() {
    handleDbUpdate();
  });
  webServer.onNotFound(handle404);
  webServer.begin(80);
}

void loop()
{
  updateHwSwitch();
  webServer.handleClient();
  if (!mfrc522.PICC_IsNewCardPresent())
    return;

  if (!mfrc522.PICC_ReadCardSerial())
    return;

  encrypted = false;

  MFRC522::PICC_Type piccType = mfrc522.PICC_GetType(mfrc522.uid.sak);
  if (piccType != MFRC522::PICC_TYPE_MIFARE_MINI && piccType != MFRC522::PICC_TYPE_MIFARE_1K && piccType != MFRC522::PICC_TYPE_MIFARE_4K)
  {
    Serial.println("Unsupported card type");
    tone(SPK_PIN, 400, 400);
    delay(2000);
    return;
  }

  createKey();

  MFRC522::StatusCode status;
  status = (MFRC522::StatusCode)mfrc522.PCD_Authenticate(MFRC522::PICC_CMD_MF_AUTH_KEY_A, 7, &key, &(mfrc522.uid));
  if (status != MFRC522::STATUS_OK)
  {
    mfrc522.PCD_StopCrypto1();
    if (!mfrc522.PICC_IsNewCardPresent())
      return;
    if (!mfrc522.PICC_ReadCardSerial())
      return;
    status = (MFRC522::StatusCode)mfrc522.PCD_Authenticate(MFRC522::PICC_CMD_MF_AUTH_KEY_A, 7, &ekey, &(mfrc522.uid));
    if (status != MFRC522::STATUS_OK)
    {
      Serial.println("Both keys failed");
      if (readMode) {
        lastReadData = "";
        lastReadStatus = "AUTH_FAIL";
        readSeq++;
      }
      mfrc522.PCD_StopCrypto1();
      mfrc522.PICC_HaltA();
      tone(SPK_PIN, 400, 150);
      delay(300);
      tone(SPK_PIN, 400, 150);
      delay(1500);
      return;
    }
    encrypted = true;
  }

  if (readMode)
  {
    String tagStr = "";
    bool readOk = true;
    for (byte blockID = 4; blockID < 7; blockID++)
    {
      byte buffer[18];
      byte byteCount = sizeof(buffer);
      status = (MFRC522::StatusCode)mfrc522.MIFARE_Read(blockID, buffer, &byteCount);
      if (status != MFRC522::STATUS_OK)
      {
        readOk = false;
        break;
      }
      byte decData[16];
      if (encrypted)
      {
        aes.decrypt(1, buffer, decData);
      }
      else
      {
        memcpy(decData, buffer, 16);
      }
      for (int i = 0; i < 16; i++)
      {
        if (decData[i] >= 32 && decData[i] <= 126)
          tagStr += (char)decData[i];
      }
    }
    lastReadData = readOk ? tagStr : "";
    lastReadStatus = readOk ? "OK" : "READ_FAIL";
    readSeq++;
    Serial.println("Read Tag: " + lastReadData + " (" + lastReadStatus + ")");
    if (readOk) {
      beepMode(true);
    } else {
      beepMode(false);
    }
  }
  else
  {
    byte blockData[17];
    byte encData[16];
    int blockID = 4;
    for (unsigned int i = 0; i < spoolData.length(); i += 16)
    {
      spoolData.substring(i, i + 16).getBytes(blockData, 17);
      if (blockID >= 4 && blockID < 7)
      {
        aes.encrypt(1, blockData, encData);
        mfrc522.MIFARE_Write(blockID, encData, 16);
      }
      blockID++;
    }

    if (!encrypted)
    {
      byte buffer[18];
      byte byteCount = sizeof(buffer);
      byte block = 7;
      status = (MFRC522::StatusCode)mfrc522.MIFARE_Read(block, buffer, &byteCount);
      int y = 0;
      for (int i = 10; i < 16; i++)
      {
        buffer[i] = ekey.keyByte[y];
        y++;
      }
      for (int i = 0; i < 6; i++)
      {
        buffer[i] = ekey.keyByte[i];
      }
      mfrc522.MIFARE_Write(7, buffer, 16);
    }
    Serial.println("Card processed successfully");
    tone(SPK_PIN, 1000, 200);
  }

  mfrc522.PICC_HaltA();
  mfrc522.PCD_StopCrypto1();
  delay(2000);
}

void createKey()
{
  int x = 0;
  byte uid[16];
  byte bufOut[16];
  for (int i = 0; i < 16; i++)
  {
    if (x >= 4)
      x = 0;
    uid[i] = mfrc522.uid.uidByte[x];
    x++;
  }
  aes.encrypt(0, uid, bufOut);
  for (int i = 0; i < 6; i++)
  {
    ekey.keyByte[i] = bufOut[i];
  }
}

void handleModeGet()
{
  updateHwSwitch();
  String json = "{\"mode\":\"" + String(readMode ? "read" : "write") + "\",";
  json += "\"hwLocked\":" + String(lastHwState == LOW ? "true" : "false") + ",";
  json += "\"seq\":" + String(readSeq) + ",";
  json += "\"status\":\"" + lastReadStatus + "\",";
  json += "\"data\":\"" + lastReadData + "\"}";
  webServer.send(200, "application/json", json);
}

void handleModePost()
{
  updateHwSwitch();
  if (lastHwState == LOW)
  {
    webServer.send(409, "text/plain", "Hardware switch is set to READ");
    return;
  }
  if (webServer.hasArg("mode"))
  {
    readMode = (webServer.arg("mode") == "read");
    saveConfig();
    beepMode(readMode);
    Serial.printf("Web-Schalter: %s\n", readMode ? "LESEN" : "SCHREIBEN");
    webServer.send(200, "text/plain", readMode ? "read" : "write");
  }
  else
  {
    webServer.send(400, "text/plain", "Missing mode");
  }
}

void handleIndex()
{
  webServer.send_P(200, "text/html", indexData);
}

void handle404()
{
  webServer.send(404, "text/plain", "Not Found");
}

void handleConfig()
{
  String htmStr = AP_SSID + "|-|" + WIFI_SSID + "|-|" + WIFI_HOSTNAME + "|-|" + PRINTER_HOSTNAME + "|-|" + SPOOLMAN_HOST;
  webServer.setContentLength(htmStr.length());
  webServer.send(200, "text/plain", htmStr);
}

void saveConfig()
{
  File file = LittleFS.open("/config.ini", "w");
  if (file)
  {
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

void handleConfigP()
{
  if (webServer.hasArg("ap_ssid") && webServer.hasArg("ap_pass") && webServer.hasArg("wifi_ssid") && webServer.hasArg("wifi_pass") && webServer.hasArg("wifi_host") && webServer.hasArg("printer_host"))
  {
    AP_SSID = webServer.arg("ap_ssid");
    if (!webServer.arg("ap_pass").equals("********"))
    {
      AP_PASS = webServer.arg("ap_pass");
    }
    WIFI_SSID = webServer.arg("wifi_ssid");
    if (!webServer.arg("wifi_pass").equals("********"))
    {
      WIFI_PASS = webServer.arg("wifi_pass");
    }
    WIFI_HOSTNAME = webServer.arg("wifi_host");
    PRINTER_HOSTNAME = webServer.arg("printer_host");
    if (webServer.hasArg("spoolman_host")) { SPOOLMAN_HOST = webServer.arg("spoolman_host"); SPOOLMAN_HOST.trim(); }
    saveConfig();
    String htmStr = "OK";
    webServer.setContentLength(htmStr.length());
    webServer.send(200, "text/plain", htmStr);
    delay(1000);
    ESP.restart();
  }
  else
  {
    webServer.send(417, "text/plain", "Expectation Failed");
  }
}

String getSmBaseUrl() {
  String u = SPOOLMAN_HOST; u.trim();
  if (!u.startsWith("http://") && !u.startsWith("https://")) u = "http://" + u;
  int se = u.indexOf("://") + 3;
  if (u.indexOf(":", se) == -1 && u.indexOf("/", se) == -1) u += ":7912";
  while (u.endsWith("/")) u.remove(u.length() - 1);
  return u;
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

void handleSpoolman() {
  if (SPOOLMAN_HOST == "") { webServer.send(400, "application/json", "{\"error\":\"Spoolman host not configured\"}"); return; }
  WiFiClient client; HTTPClient http; http.setTimeout(5000);
  if (!http.begin(client, getSmBaseUrl() + "/api/v1/spool")) { webServer.send(500, "application/json", "{\"error\":\"Invalid URL\"}"); return; }
  int code = http.GET();
  if (code == 200) webServer.send(200, "application/json", http.getString());
  else webServer.send(502, "application/json", "{\"error\":\"Spoolman HTTP " + String(code) + "\"}");
  http.end();
}

void handleSpoolmanAdd() {
  if (SPOOLMAN_HOST == "") { webServer.send(400, "text/plain", "Spoolman host not configured"); return; }
  String baseUrl = getSmBaseUrl() + "/api/v1";
  String vendor = webServer.arg("vendor"); vendor.trim(); if (vendor == "") vendor = "Generic";
  String fName = webServer.arg("filamentName"); fName.trim(); if (fName == "") fName = "PLA";
  String matId = webServer.arg("materialId");
  String hex = webServer.arg("colorHex"); hex.replace("#", "");
  String cName = webServer.arg("colorName"); cName.trim(); if (cName == "") cName = hex;
  int weight = webServer.arg("weight").toInt(); if (weight <= 0) weight = 1000;
  String mat = webServer.arg("material"); if (mat == "") mat = "PLA";
  float dia = webServer.arg("diameter").toFloat(); if (dia <= 0) dia = 1.75;
  int nTemp = webServer.arg("nozzleTemp").toInt(), bTemp = webServer.arg("bedTemp").toInt();
  float dens = webServer.arg("density").toFloat();
  String fullFName = fName;

  WiFiClient client; HTTPClient http; http.setTimeout(5000);
  int vendorId = -1;
  if (http.begin(client, baseUrl + "/vendor")) { if (http.GET() == 200) vendorId = findJsonIdByName(http.getString(), vendor); http.end(); }
  if (vendorId == -1 && http.begin(client, baseUrl + "/vendor")) {
    http.addHeader("Content-Type", "application/json");
    if (http.POST("{\"name\":\"" + vendor + "\",\"comment\":\"Created by: K2 RFID\"}") > 0) vendorId = extractFirstId(http.getString());
    http.end();
  }
  if (vendorId == -1) { webServer.send(500, "text/plain", "Vendor error"); return; }

  int filamentId = -1;
  if (http.begin(client, baseUrl + "/filament")) { if (http.GET() == 200) filamentId = findJsonIdByName(http.getString(), fullFName, vendorId); http.end(); }
  if (filamentId == -1 && http.begin(client, baseUrl + "/filament")) {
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

  if (http.begin(client, baseUrl + "/spool")) {
    http.addHeader("Content-Type", "application/json");
    String sBody = "{\"filament_id\":" + String(filamentId) + ",\"initial_weight\":" + String(weight) + ",\"remaining_weight\":" + String(weight) + ",\"comment\":\"RFID tagged for K2 (Creality DB ID: " + matId + ")\"}";
    int c = http.POST(sBody);
    http.end();
    if (c == 200 || c == 201) { webServer.send(200, "text/plain", "Spool created: " + fullFName); return; }
  }
  webServer.send(502, "text/plain", "Failed to create spool");
}

void handleDb()
{
  File dataFile = LittleFS.open("/matdb.gz", "r");
  if (!dataFile) {
    webServer.sendHeader("Content-Encoding", "gzip");
    webServer.send_P(200, "application/json", material_database, sizeof(material_database));
  }
  else
  {
    webServer.streamFile(dataFile, "application/json");
    dataFile.close();
  }
}

void handleDbUpdate()
{
  upMsg = "";
  if (webServer.uri() != "/updatedb.html") {
    upMsg = "Error";
    return;
  }
  HTTPUpload &upload = webServer.upload();
  if (upload.filename != "material_database.json") {
    upMsg = "Invalid database file<br><br>" + upload.filename;
    return;
  }
  if (upload.status == UPLOAD_FILE_START) {
    if (LittleFS.exists("/matdb.gz")) {
      LittleFS.remove("/matdb.gz");
    }
    upFile = LittleFS.open("/matdb.gz", "w");
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    if (upFile) {
      upFile.write(upload.buf, upload.currentSize);
    }
  } else if (upload.status == UPLOAD_FILE_END) {
    if (upFile) {
      upFile.close();
      upMsg = "Database update complete, Rebooting";
    }
  }
}

void handleFwUpdate()
{
  upMsg = "";
  if (webServer.uri() != "/update.html") {
    upMsg = "Error";
    return;
  }
  HTTPUpload &upload = webServer.upload();
  if (!upload.filename.endsWith(".bin")) {
    upMsg = "Invalid update file<br><br>" + upload.filename;
    return;
  }
  if (upload.status == UPLOAD_FILE_START) {
    if (LittleFS.exists("/update.bin")) {
      LittleFS.remove("/update.bin");
    }
    upFile = LittleFS.open("/update.bin", "w");
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    if (upFile) {
      upFile.write(upload.buf, upload.currentSize);
    }
  } else if (upload.status == UPLOAD_FILE_END) {
    if (upFile) {
      upFile.close();
    }
    updateFw();
  }
}

void updateFw()
{
  if (LittleFS.exists("/update.bin")) {
    File updateFile;
    updateFile = LittleFS.open("/update.bin", "r");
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
          int md5BufSize = md5Hash.length() + 1;
          char md5Buf[md5BufSize];
          md5Hash.toCharArray(md5Buf, md5BufSize) ;
          Update.setMD5(md5Buf);
          long bsent = 0;
          int cprog = 0;
          while (updateFile.available()) {
            uint8_t ibuffer[1];
            updateFile.read((uint8_t *)ibuffer, 1);
            Update.write(ibuffer, sizeof(ibuffer));
            bsent++;
            int progr = ((double)bsent /  updateSize) * 100;
            if (progr >= cprog) {
              cprog = progr + 10;
            }
          }
          updateFile.close();
          LittleFS.remove("/update.bin");
          if (Update.end(true))
          {
            String uHash = md5Hash.substring(0,10);
            String iHash = Update.md5String().substring(0,10);
            iHash.toUpperCase();
            uHash.toUpperCase();
            upMsg = "Uploaded:&nbsp; " + uHash + "<br>Installed: " + iHash + "<br><br>Update complete, Rebooting.";
          }
          else
          {
            upMsg = "Update failed";
          }
        }
      }
      else {
        updateFile.close();
        LittleFS.remove("/update.bin");
        upMsg = "Error, file is invalid";
        return;
      }
    }
  }
  else
  {
    upMsg = "No update file found";
  }
}

void handleSpoolData()
{
  if (webServer.hasArg("materialColor") && webServer.hasArg("materialType") && webServer.hasArg("materialWeight"))
  {
    String materialColor = webServer.arg("materialColor");
    materialColor.replace("#", "");
    String filamentId = "1" + webServer.arg("materialType"); // material_database.json
    String vendorId = "0276";                                               // 0276 creality
    String color = "0" + materialColor;
    String filamentLen = GetMaterialLength(webServer.arg("materialWeight"));
    String serialNum = String(random(100000, 999999)); // 000001
    String reserve = "000000";
    spoolData = "AB124" + vendorId + "A2" + filamentId + color + filamentLen + serialNum + reserve + "00000000";
    File file = LittleFS.open("/spool.ini", "w");
    if (file)
    {
      file.print(spoolData);
      file.close();
    }
    String htmStr = "OK";
    webServer.setContentLength(htmStr.length());
    webServer.send(200, "text/plain", htmStr);
  }
  else
  {
    webServer.send(417, "text/plain", "Expectation Failed");
  }
}

String GetMaterialLength(String materialWeight)
{
  if (materialWeight == "1 KG")
  {
    return "0330";
  }
  else if (materialWeight == "750 G")
  {
    return "0247";
  }
  else if (materialWeight == "600 G")
  {
    return "0198";
  }
  else if (materialWeight == "500 G")
  {
    return "0165";
  }
  else if (materialWeight == "250 G")
  {
    return "0082";
  }
  return "0330";
}

String errorMsg(int errnum)
{
  if (errnum == UPDATE_ERROR_OK) {
    return "No Error";
  } else if (errnum == UPDATE_ERROR_WRITE) {
    return "Flash Write Failed";
  } else if (errnum == UPDATE_ERROR_ERASE) {
    return "Flash Erase Failed";
  } else if (errnum == UPDATE_ERROR_READ) {
    return "Flash Read Failed";
  } else if (errnum == UPDATE_ERROR_SPACE) {
    return "Not Enough Space";
  } else if (errnum == UPDATE_ERROR_SIZE) {
    return "Bad Size Given";
  } else if (errnum == UPDATE_ERROR_STREAM) {
    return "Stream Read Timeout";
  } else if (errnum == UPDATE_ERROR_MD5) {
    return "MD5 Check Failed";
  } else if (errnum == UPDATE_ERROR_MAGIC_BYTE) {
    return "Magic byte is wrong, not 0xE9";
  } else {
    return "UNKNOWN";
  }
}

void loadConfig()
{
  if (LittleFS.exists("/config.ini"))
  {
    File file = LittleFS.open("/config.ini", "r");
    if (file)
    {
      String iniData;
      while (file.available())
      {
        char chnk = file.read();
        iniData += chnk;
      }
      file.close();
      if (instr(iniData, "AP_SSID="))
      {
        AP_SSID = split(iniData, "AP_SSID=", "\r\n");
        AP_SSID.trim();
      }

      if (instr(iniData, "AP_PASS="))
      {
        AP_PASS = split(iniData, "AP_PASS=", "\r\n");
        AP_PASS.trim();
      }

      if (instr(iniData, "WIFI_SSID="))
      {
        WIFI_SSID = split(iniData, "WIFI_SSID=", "\r\n");
        WIFI_SSID.trim();
      }

      if (instr(iniData, "WIFI_PASS="))
      {
        WIFI_PASS = split(iniData, "WIFI_PASS=", "\r\n");
        WIFI_PASS.trim();
      }

      if (instr(iniData, "WIFI_HOST="))
      {
        WIFI_HOSTNAME = split(iniData, "WIFI_HOST=", "\r\n");
        WIFI_HOSTNAME.trim();
      }

      if (instr(iniData, "PRINTER_HOST="))
      {
        PRINTER_HOSTNAME = split(iniData, "PRINTER_HOST=", "\r\n");
        PRINTER_HOSTNAME.trim();
      }

      if (instr(iniData, "SPOOLMAN_HOST="))
      {
        SPOOLMAN_HOST = split(iniData, "SPOOLMAN_HOST=", "\r\n");
        SPOOLMAN_HOST.trim();
      }
            if (instr(iniData, "MODE="))
      {
        String m = split(iniData, "MODE=", "\r\n");
        m.trim();
        m.toLowerCase();
        if (lastHwState != LOW)
        {
          readMode = (m == "read");
        }
      }
    }
  }
  else
  {
    saveConfig();
  }
  if (LittleFS.exists("/spool.ini"))
  {
    File file = LittleFS.open("/spool.ini", "r");
    if (file)
    {
      String iniData;
      while (file.available())
      {
        char chnk = file.read();
        iniData += chnk;
      }
      file.close();
      spoolData = iniData;
    }
  }
  else
  {
    File file = LittleFS.open("/spool.ini", "w");
    if (file)
    {
      file.print(spoolData);
      file.close();
    }
  }
}

String split(String str, String from, String to)
{
  String tmpstr = str;
  tmpstr.toLowerCase();
  from.toLowerCase();
  to.toLowerCase();
  int pos1 = tmpstr.indexOf(from);
  int pos2 = tmpstr.indexOf(to, pos1 + from.length());
  String retval = str.substring(pos1 + from.length(), pos2);
  return retval;
}

bool instr(String str, String search)
{
  int result = str.indexOf(search);
  if (result == -1)
  {
    return false;
  }
  return true;
}
