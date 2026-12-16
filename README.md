# LabGuard IoT — Smart Lab Access Control & Attendance System

> **1st Place Winning IoT Project** | Built by **The Bare Wire** (Faculty of Computers & Artificial Intelligence)

[![Live Dashboard](https://img.shields.io/badge/Live%20Dashboard-GitHub%20Pages-2ea44f?style=for-the-badge&logo=github)](https://abol3ela.github.io/thebarewire-lab/)
[![Hardware](https://img.shields.io/badge/Hardware-ESP32%20%7C%20RFID%20RC522-blue?style=for-the-badge&logo=espressif)](firmware/lab_access_control.ino)
[![Protocol](https://img.shields.io/badge/Protocol-MQTT%203.1.1%20%7C%20WSS-purple?style=for-the-badge)](mosquitto/lab.conf)

A resilient, two-way **Hybrid Cloud–Edge IoT** laboratory security and smart attendance system. It combines offline-safe **ESP32** RFID edge authentication with **EMQX Cloud** messaging, automatic **Local Mosquitto** failover, real-time occupancy tracking, hardware health monitoring (**LWT**), and a zero-dependency web dashboard.

🔗 **Live Web Dashboard:** [https://abol3ela.github.io/thebarewire-lab/](https://abol3ela.github.io/thebarewire-lab/)

---

## Key Features

* **Hybrid Cloud + Edge Auto-Failover:** Connects to **EMQX Cloud** (`broker.emqx.io`) over the internet by default; automatically fails over to a local **Mosquitto** broker if internet connectivity drops.
* **Offline-Safe Edge Validation:** Uses non-blocking Wi-Fi/MQTT maintenance with a fast `500 ms` probe timeout so RFID cards continue unlocking the door locally even when all networks are down.
* **Two-Way Remote Door Control:** Trigger `PULSE` (3-second auto-close), `OPEN` (hold unlocked), or `CLOSE` (lock immediately) directly from the web dashboard over encrypted WebSockets (`wss://`).
* **Smart Occupancy & Attendance:** First card scan logs **Check-In**; second scan logs **Check-Out** and calculates visit duration, with one-click **Excel (CSV)** export.
* **Live Intrusion Alerts:** Unauthorized RFID scans trigger the local Red LED and Active Buzzer on the ESP32 alongside an instant visual banner and Web Audio alarm on the dashboard.
* **Device Health & Telemetry (LWT):** Uses MQTT **Last Will and Testament (LWT)** to detect sudden power/network loss (`ONLINE` / `OFFLINE`) plus 10-second telemetry heartbeats (Wi-Fi RSSI, IP address, and uptime).
* **Zero-Dependency Dashboard:** Pure HTML/CSS/JS with a built-in MQTT 3.1.1 WebSocket client, Dark/Light themes, and Arabic/English (RTL/LTR) language toggle.

---

## System Architecture

```text
[RFID RC522 (SPI)] ──► [ESP32 Edge Controller] ──► [Servo / I2C LCD / LEDs / Buzzer]
                                │   ▲
                   MQTT (1883)  │   │  Remote Commands
                                ▼   │
             [EMQX Cloud Broker  <─failover─>  Local Mosquitto]
                                │   ▲
                    WSS (8084)  │   │  WS (9001)
                                ▼   │
                  [Live Web Dashboard (GitHub Pages)]
```

### MQTT Topics

| Topic | Direction | Retained | Payload Example | Purpose |
| :--- | :--- | :---: | :--- | :--- |
| `thebarewire/sec6/lab/access/events` | ESP32 → Dashboard | No | `{"uid":"23 30 7F FE","user":"Admin","status":"granted"}` | Live RFID access logging & intrusion alerts |
| `thebarewire/sec6/lab/door/status` | ESP32 → Dashboard | Yes | `OPEN` / `CLOSED` | Syncs physical servo door state on load |
| `thebarewire/sec6/lab/door/cmd` | Dashboard → ESP32 | No | `PULSE` / `OPEN` / `CLOSE` | Remote door actuation commands |
| `thebarewire/sec6/lab/device/online` | ESP32 → Dashboard | Yes (LWT) | `ONLINE` / `OFFLINE` | Instant disconnect detection via MQTT LWT |
| `thebarewire/sec6/lab/device/telemetry` | ESP32 → Dashboard | No | `{"rssi":-54,"ip":"10.x","uptime":120,"mode":"CLOUD"}` | Periodic Wi-Fi signal & device health |

---

## Hardware & Wiring Pinout

| Component | Interface / Type | ESP32 GPIO Pins | Power |
| :--- | :--- | :--- | :--- |
| **RFID RC522** | SPI Input (`13.56 MHz`) | `SS: 14`, `RST: 32`, `SCK: 13`, `MISO: 26`, `MOSI: 27` | **3.3V** + GND |
| **LCD 16x2** | I2C Display (`0x27`) | `SDA: 25`, `SCL: 33` | **5V** + GND |
| **Servo SG90** | PWM Actuator (`50 Hz`) | `Signal: 18` (`Open: 25°`, `Closed: 68°`) | **5V** + GND |
| **Green LED** | Visual Indicator | `GPIO 21` (via resistor) | GPIO + GND |
| **Red LED** | Visual Indicator | `GPIO 19` (via resistor) | GPIO + GND |
| **Active Buzzer** | Audio Alert (`Active-HIGH`) | `GPIO 22` | GPIO + GND |

> **Hardware Notes:** All modules share a **Common Ground (GND)**. Strapping pins (`GPIO 0, 2, 12, 15`) are avoided for reliable booting, and `rfid.PCD_Init()` is re-invoked after servo actuation to eliminate brownout-induced SPI lockups.

---

## Repository Structure

```text
thebarewire-lab/
├── index.html                      # Live Web Dashboard (deployed via GitHub Pages)
├── README.md                       # Project documentation
├── firmware/
│   └── lab_access_control.ino      # ESP32 Hybrid Cloud + Local Failover firmware
├── mosquitto/
│   └── lab.conf                    # Local Mosquitto broker config (TCP 1883 + WS 9001)
└── images/                         # (Optional) Hardware prototype & dashboard screenshots
```

---

## Getting Started

### 1. Flash the ESP32 Firmware
1. Open `firmware/lab_access_control.ino` in **Arduino IDE**.
2. Install required libraries: `MFRC522`, `LiquidCrystal_I2C`, `ESP32Servo`, and `PubSubClient`.
3. Update `WIFI_SSID`, `WIFI_PASSWORD`, `LOCAL_MQTT_SERVER`, and your RFID card UIDs in `USERS[]`.
4. Upload to your **ESP32** board at `115200` baud *(tip: disconnect the servo `5V` wire during flashing to prevent power dips)*.

### 2. Open the Dashboard
* **Cloud Mode (Default):** Visit the [Live Dashboard](https://abol3ela.github.io/thebarewire-lab/) from any phone or PC.
* **Local Edge Failover Mode:** Run Mosquitto locally with the included config:
  ```bash
  mosquitto -c mosquitto/lab.conf -v
  ```
  Then open `index.html` locally and click **Local** in the sidebar.

---

## Team — The Bare Wire

* **Abo El Ela Magdy**
* **Basem Mohammed**
* **Ahmed Ezzat**
* **Ahmed Abdelmageed**
* **Ahmed Gaber**
* **Bavly Reda**
* **Ehab Mohamed**
* **Anton Ayman**
