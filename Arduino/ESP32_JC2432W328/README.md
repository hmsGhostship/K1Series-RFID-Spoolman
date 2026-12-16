# K2-RFID Handheld (ESP32-JC2432W328C) – User Manual

**Language:** **English** | [Deutsch](README_DE.md)

---

## 1. Initial Setup & Network Configuration

On first power-on (or whenever no configured Wi-Fi network is reachable), the device automatically starts its own fallback Wi-Fi Access Point.

Default Access Point information:<br>
```text
SSID:    K2_RFID
PASS:    password
Web URL: http://10.1.0.1 or http://k2.local
```

### First-Time Setup Steps
1. Power on the device using the side button **`SW1`**.
2. Connect your smartphone or PC to the Wi-Fi network **`K2_RFID`** (Password: **`password`**).
3. Open **`http://10.1.0.1`** (or **`http://k2.local`**) in your browser.
4. Click the **gear icon (`Setup`)** in the top-right corner and enter your settings:
   * **Access Point:** Custom AP SSID and password (minimum 8 characters).
   * **Wifi Connection:** Your home `WIFI SSID`, `WIFI PASSWORD`, and desired mDNS hostname (default: `k2.local`).
   * **Printer:** IP address or hostname of your 3D printer (e.g., Creality K1C / K2 Plus) for direct material database synchronization.
   * **Spoolman:** IP address/hostname and port (default: `7912`) of your Spoolman server (optional).
   * **Power Management:**
     * *Auto Off (Min, 0=Off):* Automatic sleep timeout after inactivity (default: `5` minutes).
     * *Battery Capacity (mAh):* Nominal capacity of your LiPo battery (`100 – 5000 mAh`, e.g., `1700`).
5. Click **Save**. The ESP32 restarts and connects to your home Wi-Fi. You can check the assigned IP address anytime in the **Battery & Info Menu**.

---

## 2. Powering On and Off

The handheld supports two distinct power-off modes designed for both quick workshop use and long-term battery storage:

### A) Daily Use (Touch-Sleep & Auto-Off Timer)
* **Manual Sleep via Touchscreen:** Press and hold the red **`OFF`** button (bottom-left on the screen) for **1.2 seconds** until `POWER OFF...` appears. Display, backlight, RGB LED, and Wi-Fi turn off while preserving the last scanned spool in memory.
* **Automatic Sleep (Timer):** After the configured inactivity period, the device enters Touch-Sleep automatically. Any touchscreen tap, RFID tag scan, or web action resets the timer.
* **Wake Up:** Briefly **tap anywhere on the dark touchscreen** – the device wakes up immediately with full battery and RFID functionality.

### B) Full Disconnect / Storage (Hard-Off via `SW1`)
* **Complete Shutdown:** With the USB cable unplugged, press and hold the side button **`SW1`** for **at least 10 seconds**. The battery protection/boost controller completely disconnects the battery (`0.0 mA` draw).
* **Power On:** Briefly **press `SW1` once**.
* *(Note: While a USB cable is plugged in, holding `SW1` for 10 seconds will immediately reboot the board because USB VBUS power remains active. Always use the touchscreen **`OFF`** button when connected to USB.)*

---

## 3. Reading, Writing & Erasing RFID Tags

### Reading a Tag (`READ MODE`)
1. By default, the top header displays green **`READ MODE`**.
2. Hold a Creality K2 / CFS RFID spool tag flat against the reader antenna.
3. After a confirmation double-beep, **Brand**, **Material & ID**, **Spool Size** (including live remaining weight from Spoolman if linked), and the **Color swatch** appear on both the display and the web interface.

### Writing a Tag (`WRITE`)
1. In the web interface, select **Brand**, **Material**, **Spool Size**, and **Color** (or load an existing spool directly from Spoolman) and click **Apply**.
2. Press and hold **`HOLD FOR WRITE`** on the bottom-right of the touchscreen (the header switches to red **`WRITE (BTN)`**).
3. Present the RFID tag to the reader until the confirmation tone sounds and `Written -> READ` is shown, then release the button.

### Resetting a Tag (`Erase Tag`)
* Click **`Erase Tag`** in the web interface and hold a tag to the reader. All spool data blocks are wiped and the sector trailer key is restored to factory defaults.
---

## 4. Battery, Charging & Fuel Gauge Sync (`LC709203F`)

### Charging & Onboard Status LED
* **During normal battery operation**, the internal RGB LED remains off to maximize battery runtime.
* **When a USB-C charger is connected**, the LED automatically indicates the charging progress:
  * **Red:** Charging (`≤ 40 %`)
  * **Yellow / Orange:** Charging (`> 40 %`)
  * **Green:** Fully charged (`≥ 4.17 V` / `100 %`)
* Once the USB cable is unplugged, the status LED turns off again.

### Battery & Hardware Info Menu (Display & Web UI)
* **How to Open:** Tap the **battery icon** in the top-right corner of the display, or click the **battery badge (`🔋 ...%`)** in the top bar of the web interface.
* **Displayed Information:**
  * Live cell voltage (`V`) and state of charge (`%`)
  * Configured nominal battery capacity (`mAh`)
  * `PN532` NFC reader status, IP address, Wi-Fi signal strength (`dBm`), Auto-Off timer, firmware version, and Quick Guide
* **Setting Nominal Capacity (`100 – 5000 mAh`):**
  * **On Display:** Tap **`-`** and **`+`** to adjust in `50 mAh` increments to match your LiPo cell (e.g., `1700 mAh`).
  * **In Web UI:** Enter the exact `mAh` value under *Nominal Capacity* and click **OK**.

### Re-Syncing the Fuel Gauge (`SYNC`)
* The `LC709203F` fuel gauge calculates the state of charge from the resting cell voltage and the configured capacity profile (an artificial full-discharge cycle is not required).
* **Recommended steps after replacing the battery or a full charge:**
  1. Charge the battery until the charging LED turns **Green** (~`4.18 V – 4.20 V`).
  2. **Unplug the USB cable** so the true resting cell voltage is measured without charger load.
  3. Open the Battery Menu and press **`SYNC`** (on display) or **`Sync Now`** (in Web UI).
  4. **`SYNC OK!`** confirms the updated reading. *(While USB is charging, `SYNC` is locked and displays `UNPLUG!`.)*

---

## 5. Printer & Spoolman Integration

* **Material Database Sync:** If a Printer Host/IP is configured, the web interface automatically synchronizes the latest filament definitions (`material_database.json`) from your printer and caches the compressed database in LittleFS.
* **Spoolman Live Integration:**
  * Automatically matches scanned tags (via Creality Material ID, color, or linked Spool ID) against your active Spoolman inventory and shows the remaining weight (`g`) on the display.
  * Allows creating new Spoolman filaments/spools directly from the web interface or linking an existing Spoolman spool before writing an RFID tag.
* **Reset Button:** Clears the current selection in the web interface and resets the display back to its clean neutral idle state (`---`).

---

## 6. Hardware Pinout (`ESP32-JC2432W328C`)

| Component | Signal | ESP32 GPIO | Notes |
| :--- | :--- | :--- | :--- |
| **ST7789 LCD (HSPI)** | MOSI / SCLK / CS / DC / BL | `13` / `14` / `15` / `2` / `27` | 240 × 320 TFT |
| **CST820 Touch (Wire1)** | SDA / SCL / RST | `33` / `32` / `25` | Capacitive I2C Touch (`0x15`) |
| **PN532 NFC & LC709203F (Wire)** | SDA / SCL | `22` / `21` | Shared 100 kHz I2C Bus |
| **Onboard RGB LED** | R / G / B | `4` / `16` / `17` | Low-Active Charging Indicator |
| **Speaker / Buzzer** | PWM Audio | `26` | Confirmation & Alert Tones |
| **Hardware Mode Switch** | Button | `0` | Optional external write button |