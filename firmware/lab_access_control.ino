/*
 * LabGuard IoT — Smart Lab Access Control & Attendance System
 * Team: The Bare Wire
 * Architecture: Hybrid EMQX Cloud + Local Mosquitto Auto-Failover + Offline-Safe RFID
 */

#include <SPI.h>
#include <MFRC522.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <ESP32Servo.h>
#include <WiFi.h>
#include <PubSubClient.h>

// ================= WIFI CONFIGURATION =================
const char* WIFI_SSID     = "YOUR_WIFI_SSID";
const char* WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";

// ================= HYBRID CLOUD + LOCAL BROKER =================
const char* CLOUD_MQTT_SERVER = "broker.emqx.io";
const int   CLOUD_MQTT_PORT   = 1883;

const char* LOCAL_MQTT_SERVER = "192.168.1.100"; // Replace with your local Mosquitto PC IP
const int   LOCAL_MQTT_PORT   = 1883;

// ================= UNIQUE TEAM MQTT TOPICS =================
const char* MQTT_EVENT_TOPIC     = "thebarewire/sec6/lab/access/events";
const char* MQTT_STATUS_TOPIC    = "thebarewire/sec6/lab/door/status";
const char* MQTT_CMD_TOPIC       = "thebarewire/sec6/lab/door/cmd";
const char* MQTT_ONLINE_TOPIC    = "thebarewire/sec6/lab/device/online";
const char* MQTT_TELEMETRY_TOPIC = "thebarewire/sec6/lab/device/telemetry";

WiFiClient espClient;
PubSubClient mqttClient(espClient);

unsigned long lastWifiAttempt = 0;
unsigned long lastMqttAttempt = 0;
unsigned long lastTelemetry   = 0;
bool firstMqttTry = true;
bool wifiWasConnected = false;
bool isDoorOpen = false;
String activeBrokerMode = "OFFLINE";
String pendingCommand = "";
String uniqueClientId = "";

// ================= RFID PINS (SPI) =================
#define SS_PIN      14
#define RST_PIN     32
#define SCK_PIN     13
#define MISO_PIN    26
#define MOSI_PIN    27

// ================= LCD PINS (I2C) =================
#define LCD_SDA     25
#define LCD_SCL     33
#define LCD_ADDR    0x27

// ================= OUTPUT PINS =================
#define SERVO_PIN   18
#define GREEN_LED   21
#define RED_LED     19
#define BUZZER_PIN  22

// ================= DOOR CONFIGURATION =================
const int DOOR_OPEN   = 25;
const int DOOR_CLOSED = 68;

const bool BUZZER_ACTIVE_LOW = false;
const bool BUZZER_IS_PASSIVE = false;

// ================= AUTHORIZED USERS =================
struct AuthorizedUser {
  const char* uid;
  const char* name;
};

// Replace with your authorized RFID card UIDs
const AuthorizedUser USERS[] = {
  {"23 30 7F FE", "Admin"},
  {"2F 58 23 1D", "Member 1"}
};

const int USERS_COUNT = sizeof(USERS) / sizeof(USERS[0]);

MFRC522 rfid(SS_PIN, RST_PIN);
LiquidCrystal_I2C lcd(LCD_ADDR, 16, 2);
Servo doorServo;

// ================= BUZZER =================
void setBuzzer(bool on) {
  if (BUZZER_ACTIVE_LOW) {
    digitalWrite(BUZZER_PIN, on ? LOW : HIGH);
  } else {
    digitalWrite(BUZZER_PIN, on ? HIGH : LOW);
  }
}

void beep(int count, int durationMs, int freq = 2000) {
  for (int i = 0; i < count; i++) {
    if (BUZZER_IS_PASSIVE) {
      tone(BUZZER_PIN, freq, durationMs);
      delay(durationMs);
      noTone(BUZZER_PIN);
    } else {
      setBuzzer(true);
      delay(durationMs);
      setBuzzer(false);
    }
    if (i < count - 1) delay(120);
  }
}

// ================= LCD STANDBY =================
void showStandby() {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Lab Access Sys");
  lcd.setCursor(0, 1);
  lcd.print("Scan Your Card..");
}

// ================= USER VALIDATION =================
String findUserName(const String& uid) {
  for (int i = 0; i < USERS_COUNT; i++) {
    if (uid == USERS[i].uid) {
      return String(USERS[i].name);
    }
  }
  return "";
}

// ================= PUBLISH HELPERS =================
void publishDoorStatus(const char* status) {
  if (!mqttClient.connected()) return;
  mqttClient.publish(MQTT_STATUS_TOPIC, status, true);
  Serial.print("Door Status Published: ");
  Serial.println(status);
}

void publishTelemetry() {
  if (!mqttClient.connected()) return;

  String payload = "{";
  payload += "\"rssi\":" + String(WiFi.RSSI()) + ",";
  payload += "\"ip\":\"" + WiFi.localIP().toString() + "\",";
  payload += "\"uptime\":" + String(millis() / 1000) + ",";
  payload += "\"mode\":\"" + activeBrokerMode + "\"";
  payload += "}";

  mqttClient.publish(MQTT_TELEMETRY_TOPIC, payload.c_str());
}

void publishAccessEvent(const String& uid, const String& userName, bool granted) {
  if (!mqttClient.connected()) {
    Serial.println("Offline Mode - Event kept local");
    return;
  }

  String status = granted ? "granted" : "denied";

  String payload = "{";
  payload += "\"uid\":\"" + uid + "\",";
  payload += "\"user\":\"" + userName + "\",";
  payload += "\"status\":\"" + status + "\"";
  payload += "}";

  if (mqttClient.publish(MQTT_EVENT_TOPIC, payload.c_str())) {
    Serial.println("MQTT Event Published [" + activeBrokerMode + "]:");
    Serial.println(payload);
  } else {
    Serial.println("MQTT Publish Failed");
  }
}

// ================= MQTT CALLBACK =================
void mqttCallback(char* topic, byte* payload, unsigned int length) {
  String message = "";
  for (unsigned int i = 0; i < length; i++) {
    message += (char)payload[i];
  }
  message.trim();
  message.toUpperCase();

  Serial.print("MQTT Command Received [");
  Serial.print(topic);
  Serial.print("]: ");
  Serial.println(message);

  if (String(topic) == MQTT_CMD_TOPIC) {
    pendingCommand = message;
  }
}

// ================= EXECUTE REMOTE COMMAND =================
void handleRemoteCommand() {
  if (pendingCommand == "") return;

  String cmd = pendingCommand;
  pendingCommand = "";

  if (cmd == "OPEN") {
    isDoorOpen = true;
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("Cloud Control");
    lcd.setCursor(0, 1);
    lcd.print("Door Opened");

    digitalWrite(GREEN_LED, HIGH);
    beep(1, 200, 2500);
    doorServo.write(DOOR_OPEN);
    delay(80);
    rfid.PCD_Init();

    publishDoorStatus("OPEN");
    publishAccessEvent("REMOTE", "Remote Admin", true);

  } else if (cmd == "CLOSE") {
    isDoorOpen = false;
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("Cloud Control");
    lcd.setCursor(0, 1);
    lcd.print("Door Closing...");

    doorServo.write(DOOR_CLOSED);
    beep(1, 100, 1800);
    publishDoorStatus("CLOSED");
    delay(600);

    digitalWrite(GREEN_LED, LOW);
    rfid.PCD_Init();
    showStandby();

  } else if (cmd == "PULSE") {
    isDoorOpen = true;
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("Cloud Access");
    lcd.setCursor(0, 1);
    lcd.print("Door Open...");

    digitalWrite(GREEN_LED, HIGH);
    beep(1, 200, 2500);
    doorServo.write(DOOR_OPEN);

    publishDoorStatus("OPEN");
    publishAccessEvent("REMOTE", "Remote Admin", true);

    delay(3000);

    lcd.setCursor(0, 1);
    lcd.print("Door Closing... ");
    doorServo.write(DOOR_CLOSED);
    isDoorOpen = false;
    publishDoorStatus("CLOSED");
    delay(600);

    digitalWrite(GREEN_LED, LOW);
    rfid.PCD_Init();
    showStandby();
  }
}

// ================= WIFI SETUP =================
void onWiFiDisconnected(WiFiEvent_t event, WiFiEventInfo_t info) {
  Serial.print("WiFi Lost! Reason code: ");
  Serial.println(info.wifi_sta_disconnected.reason);
}

void setupWiFi() {
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(false);
  WiFi.onEvent(onWiFiDisconnected, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);

  String mac = WiFi.macAddress();
  mac.replace(":", "");
  uniqueClientId = "TBW_ESP32_" + mac.substring(mac.length() - 4);

  WiFi.disconnect(true, true);
  delay(150);

  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  WiFi.setTxPower(WIFI_POWER_8_5dBm);
  lastWifiAttempt = millis();

  Serial.print("Connecting to WiFi: ");
  Serial.println(WIFI_SSID);
}

// ================= TRY CONNECTING TO A BROKER WITH LWT =================
bool tryBroker(const char* host, int port, int probeTimeoutMs, const char* modeLabel) {
  WiFiClient probe;
  if (!probe.connect(host, port, probeTimeoutMs)) {
    return false;
  }
  probe.stop();

  mqttClient.setServer(host, port);
  bool ok = mqttClient.connect(
    uniqueClientId.c_str(),
    MQTT_ONLINE_TOPIC,
    0,
    true,
    "OFFLINE"
  );

  if (ok) {
    activeBrokerMode = modeLabel;
    Serial.print("Connected to ");
    Serial.print(modeLabel);
    Serial.print(" Broker (");
    Serial.print(host);
    Serial.print(") as ");
    Serial.println(uniqueClientId);

    mqttClient.publish(MQTT_ONLINE_TOPIC, "ONLINE", true);
    mqttClient.subscribe(MQTT_CMD_TOPIC);
    publishDoorStatus(isDoorOpen ? "OPEN" : "CLOSED");
    publishTelemetry();
    lastTelemetry = millis();
    return true;
  }
  return false;
}

// ================= NON-BLOCKING HYBRID MAINTENANCE =================
void maintainConnections() {
  if (WiFi.status() == WL_CONNECTED) {
    if (!wifiWasConnected) {
      wifiWasConnected = true;
      firstMqttTry = true;
      Serial.println("WiFi Connected! IP: " + WiFi.localIP().toString());
    }
  } else {
    if (wifiWasConnected) {
      wifiWasConnected = false;
      activeBrokerMode = "OFFLINE";
    }
    if (millis() - lastWifiAttempt >= 20000) {
      Serial.println("Reconnecting to WiFi...");
      WiFi.disconnect(false);
      delay(100);
      WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
      WiFi.setTxPower(WIFI_POWER_8_5dBm);
      lastWifiAttempt = millis();
    }
    return;
  }

  if (!mqttClient.connected()) {
    activeBrokerMode = "OFFLINE";
    if (firstMqttTry || millis() - lastMqttAttempt >= 15000) {
      firstMqttTry = false;

      if (!tryBroker(CLOUD_MQTT_SERVER, CLOUD_MQTT_PORT, 1500, "CLOUD")) {
        Serial.println("Cloud unreachable -> Trying Local Mosquitto Failover...");
        if (!tryBroker(LOCAL_MQTT_SERVER, LOCAL_MQTT_PORT, 400, "LOCAL")) {
          Serial.println("All Brokers Offline - Standalone RFID Active");
        }
      }
      lastMqttAttempt = millis();
    }
  } else {
    if (millis() - lastTelemetry >= 10000) {
      lastTelemetry = millis();
      publishTelemetry();
    }
  }
}

// ================= SETUP =================
void setup() {
  Serial.begin(115200);
  delay(1000);

  pinMode(GREEN_LED, OUTPUT);
  pinMode(RED_LED, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);

  digitalWrite(GREEN_LED, LOW);
  digitalWrite(RED_LED, LOW);
  if (!BUZZER_IS_PASSIVE) setBuzzer(false);

  doorServo.setPeriodHertz(50);
  doorServo.attach(SERVO_PIN, 500, 2400);
  doorServo.write(DOOR_CLOSED);
  isDoorOpen = false;

  Wire.begin(LCD_SDA, LCD_SCL);
  lcd.init();
  lcd.backlight();

  SPI.begin(SCK_PIN, MISO_PIN, MOSI_PIN, SS_PIN);
  rfid.PCD_Init();
  delay(100);

  byte ver = rfid.PCD_ReadRegister(rfid.VersionReg);
  Serial.print("RC522 Version: 0x");
  Serial.println(ver, HEX);

  setupWiFi();
  mqttClient.setCallback(mqttCallback);
  mqttClient.setBufferSize(256);
  mqttClient.setSocketTimeout(2);

  showStandby();
  beep(1, 100, 2200);
  Serial.println("Full Hybrid Cloud+Edge System Ready!");
}

// ================= MAIN LOOP =================
void loop() {
  maintainConnections();
  if (mqttClient.connected()) {
    mqttClient.loop();
  }
  handleRemoteCommand();

  if (!rfid.PICC_IsNewCardPresent() || !rfid.PICC_ReadCardSerial()) {
    return;
  }

  String scannedUID = "";
  for (byte i = 0; i < rfid.uid.size; i++) {
    if (rfid.uid.uidByte[i] < 0x10) scannedUID += "0";
    scannedUID += String(rfid.uid.uidByte[i], HEX);
    if (i < rfid.uid.size - 1) scannedUID += " ";
  }
  scannedUID.toUpperCase();

  rfid.PICC_HaltA();
  rfid.PCD_StopCrypto1();

  Serial.print("Scanned UID: ");
  Serial.println(scannedUID);

  String userName = findUserName(scannedUID);
  bool accessGranted = (userName != "");

  publishAccessEvent(scannedUID, accessGranted ? userName : "", accessGranted);

  lcd.clear();

  if (accessGranted) {
    Serial.print("Status: Access Granted - ");
    Serial.println(userName);

    lcd.setCursor(0, 0);
    lcd.print("Access Granted");
    lcd.setCursor(0, 1);
    lcd.print("Welcome, ");
    lcd.print(userName);

    digitalWrite(GREEN_LED, HIGH);
    beep(1, 200, 2500);

    doorServo.write(DOOR_OPEN);
    isDoorOpen = true;
    publishDoorStatus("OPEN");
    delay(3000);

    lcd.setCursor(0, 1);
    lcd.print("Door Closing... ");

    doorServo.write(DOOR_CLOSED);
    isDoorOpen = false;
    publishDoorStatus("CLOSED");
    delay(600);

    digitalWrite(GREEN_LED, LOW);
    rfid.PCD_Init();
  } else {
    Serial.println("Status: Access Denied");

    lcd.setCursor(0, 0);
    lcd.print("Access Denied!");
    lcd.setCursor(0, 1);
    lcd.print("Unknown Card");

    digitalWrite(RED_LED, HIGH);
    beep(3, 120, 1000);
    delay(1500);
    digitalWrite(RED_LED, LOW);
  }

  showStandby();
}
