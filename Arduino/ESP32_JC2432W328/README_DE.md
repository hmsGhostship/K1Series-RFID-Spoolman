# K2-RFID Handheld (ESP32-JC2432W328C) – Bedienungsanleitung

**Sprache:** [English](README.md) | **Deutsch**

---

## 1. Erstinbetriebnahme & Netzwerk-Einrichtung

Beim allerersten Einschalten (oder wenn kein bekanntes WLAN erreichbar ist) startet das Gerät automatisch einen eigenen WLAN-Access-Point.

Default Access Point information:<br>
```text
SSID:    K2_RFID
PASS:    password
Web URL: http://10.1.0.1 or http://k2.local
```

### Schritte zur Ersteinrichtung
1. Gerät über den seitlichen Taster **`SW1`** einschalten.
2. Am Smartphone oder PC mit dem WLAN **`K2_RFID`** (Passwort: **`password`**) verbinden.
3. Im Browser **`http://10.1.0.1`** (oder **`http://k2.local`**) öffnen.
4. Oben rechts auf das **Zahnrad (`Setup`)** klicken und folgende Daten eintragen:
   * **Access Point:** Eigene AP-SSID und Passwort (mindestens 8 Zeichen).
   * **Wifi Connection:** Heim-WLAN (`WIFI SSID`, `WIFI PASSWORD`) und gewünschten mDNS-Hostnamen (Standard: `k2.local`) hinterlegen.
   * **Printer:** IP-Adresse oder Hostname deines 3D-Druckers (z. B. Creality K1C / K2 Plus) für den direkten Abgleich der Materialdatenbank.
   * **Spoolman:** IP-Adresse/Hostname und Port (Standard: `7912`) deiner Spoolman-Instanz (optional).
   * **Power Management:**
     * *Auto Off (Min, 0=Off):* Automatische Abschaltzeit bei Inaktivität (Standard: `5` Minuten).
     * *Battery Capacity (mAh):* Nennkapazität deines LiPo-Akkus (`100 – 5000 mAh`, z. B. `1700`).
5. Auf **Save** klicken. Der ESP32 startet neu und verbindet sich mit deinem Heimnetzwerk. Die zugewiesene IP-Adresse kann jederzeit im **Battery & Info Menü** abgelesen werden.

---

## 2. Ein- und Ausschalten

Das Gerät verfügt über zwei Ausschalt-Modi, abgestimmt auf den täglichen Einsatz am Drucker und auf längere Lagerung:

### A) Täglicher Betrieb (Touch-Sleep & Auto-Off-Timer)
* **Manuelles Ausschalten per Display:** Den roten **`OFF`**-Button (unten links auf dem Touchscreen) für **1,2 Sekunden** gedrückt halten, bis `POWER OFF...` erscheint. Display, Hintergrundbeleuchtung, RGB-LED und WLAN werden abgeschaltet; die zuletzt angezeigte Spule bleibt im Speicher erhalten.
* **Automatisches Abschalten (Timer):** Nach Ablauf der im Setup eingestellten Inaktivitätszeit wechselt das Gerät automatisch in den Touch-Sleep. Jede Berührung des Bildschirms, das Vorhalten eines RFID-Tags oder eine Web-Aktion setzt den Timer zurück.
* **Wiedereinschalten:** Einmal kurz auf den dunklen **Touchscreen tippen** – das Gerät wacht sofort mit voller Batterie- und RFID-Funktion wieder auf.

### B) Komplettes Trennen / Lagerung (Hard-Off über `SW1`)
* **Vollständiges Abschalten:** Ohne angeschlossenes USB-Kabel den seitlichen Taster **`SW1`** für **mindestens 10 Sekunden** gedrückt halten. Die Akku-Ladeelektronik trennt das Board vollständig vom Akku (`0,0 mA` Verbrauch).
* **Einschalten:** **`SW1` einmal kurz drücken**.
* *(Hinweis: Ist ein USB-Kabel angeschlossen, startet das Gerät nach einem 10-Sekunden-Druck auf `SW1` sofort wieder neu, da die Stromversorgung über USB aktiv bleibt. Zum Abschalten am USB-Kabel immer den Touch-**`OFF`**-Button nutzen.)*

---

## 3. RFID-Tags lesen, beschreiben & löschen

### Tag lesen (`READ MODE`)
1. Im Standardzustand zeigt die Kopfzeile grün **`READ MODE`**.
2. Einen Creality-K2 / CFS-RFID-Tag flach an die Antenne halten.
3. Nach einem kurzen Doppel-Piepton erscheinen **Hersteller (Brand)**, **Material & ID**, **Spulengröße** (inkl. Live-Restgewicht aus Spoolman, falls verknüpft) sowie das **Farbfeld** auf dem Display und im Web-Interface.

### Tag beschreiben (`WRITE`)
1. Im Web-Interface **Brand**, **Material**, **Spool Size** und **Color** auswählen (oder eine vorhandene Spule direkt aus Spoolman laden) und auf **Apply** klicken.
2. Auf dem Touchscreen unten rechts den Button **`HOLD FOR WRITE`** gedrückt halten (die Kopfzeile wechselt auf rot **`WRITE (BTN)`**).
3. Den RFID-Tag an den Leser halten, bis der Bestätigungston ertönt und `Written -> READ` erscheint. Anschließend den Button wieder loslassen.

### Tag auf Werkseinstellung zurücksetzen (`Erase Tag`)
* Im Web-Interface auf **`Erase Tag`** klicken und anschließend den Tag an den Leser halten – alle Spulendaten werden gelöscht und der Sektor-Schlüssel wieder auf den Werksstandard zurückgesetzt.
---

## 4. Akku, Laden & Fuel-Gauge-Synchronisation (`LC709203F`)

### Laden & Onboard-Status-LED
* **Im normalen Akkubetrieb** bleibt die interne RGB-LED aus, um die Akkulaufzeit zu maximieren.
* **Sobald ein USB-C-Kabel zum Laden angeschlossen wird**, zeigt die LED automatisch den Ladefortschritt an:
  * **Rot:** Akku wird geladen (`≤ 40 %`)
  * **Gelb / Orange:** Akku wird geladen (`> 40 %`)
  * **Grün:** Akku voll geladen (`≥ 4,17 V` / `100 %`)
* Nach dem Abziehen des USB-Kabels schaltet sich die LED wieder aus.

### Battery & Hardware Info Menü (Display & Web-UI)
* **Öffnen:** Auf dem Display oben rechts auf das **Batterie-Symbol** tippen – oder im Web-Interface oben auf das **Batterie-Badge (`🔋 ...%`)** klicken.
* **Angezeigte Informationen:**
  * Aktuelle Zellspannung (`V`) und Ladestand (`%`)
  * Eingestellte Akku-Nennkapazität (`mAh`)
  * Status von `PN532` (NFC), IP-Adresse, WLAN-Signal (`dBm`), Auto-Off-Timer, Firmware-Version sowie Quick Guide
* **Nennkapazität einstellen (`100 – 5000 mAh`):**
  * **Am Display:** Über **`-`** und **`+`** in `50-mAh`-Schritten auf die Kapazität der verbauten LiPo-Zelle (z. B. `1700 mAh`) stellen.
  * **Im Web-UI:** Den exakten `mAh`-Wert unter *Nominal Capacity* eintragen und mit **OK** speichern.

### Fuel Gauge neu synchronisieren (`SYNC`)
* Der `LC709203F`-Chip berechnet den Prozentwert anhand der Zellspannung und der eingestellten Nennkapazität (ein künstliches Entladen ist nicht nötig).
* **Empfohlenes Vorgehen nach einem Akkuwechsel oder nach Vollladung:**
  1. Akku vollständig aufladen, bis die Lade-LED **Grün** leuchtet (ca. `4,18 V – 4,20 V`).
  2. **USB-Kabel abziehen**, damit die unbelastete Ruhespannung ohne Ladestrom gemessen wird.
  3. Im Battery-Menü auf **`SYNC`** (am Display) bzw. **`Sync Now`** (im Web-UI) drücken.
  4. Bei Erfolg erscheint **`SYNC OK!`** und der Prozentwert wird neu abgeglichen. *(Solange das USB-Kabel noch lädt, ist `SYNC` gesperrt und zeigt `UNPLUG!` an.)*

---

## 5. Drucker- & Spoolman-Integration

* **Materialdatenbank-Sync:** Ist ein Printer Host/IP hinterlegt, lädt das Web-Interface automatisch die aktuellen Filament-Definitionen (`material_database.json`) vom Drucker und speichert sie komprimiert im LittleFS.
* **Spoolman-Live-Anbindung:**
  * Gleicht gescannte Tags (über Creality Material-ID, Farbe oder verknüpfte Spool-ID) automatisch mit dem aktiven Spoolman-Bestand ab und zeigt das Restgewicht (`g`) auf dem Display an.
  * Ermöglicht das direkte Anlegen neuer Filamente/Spulen in Spoolman sowie das Verknüpfen vorhandener Spulen vor dem Beschreiben eines Tags.
* **Reset-Button:** Setzt die Auswahl im Web-Interface und auf dem Display wieder auf den neutralen Startzustand (`---`) zurück.

---

## 6. Hardware-Pinbelegung (`ESP32-JC2432W328C`)

| Komponente | Signal | ESP32 GPIO | Hinweis |
| :--- | :--- | :--- | :--- |
| **ST7789 LCD (HSPI)** | MOSI / SCLK / CS / DC / BL | `13` / `14` / `15` / `2` / `27` | 240 × 320 TFT |
| **CST820 Touch (Wire1)** | SDA / SCL / RST | `33` / `32` / `25` | Kapazitiver I2C-Touch (`0x15`) |
| **PN532 NFC & LC709203F (Wire)** | SDA / SCL | `22` / `21` | Gemeinsamer 100-kHz-I2C-Bus |
| **Onboard RGB-LED** | R / G / B | `4` / `16` / `17` | Low-Active Ladeanzeige |
| **Lautsprecher / Buzzer** | PWM Audio | `26` | Bestätigungs- & Warntöne |
| **Hardware Mode Switch** | Taster | `0` | Optionaler externer Write-Taster |