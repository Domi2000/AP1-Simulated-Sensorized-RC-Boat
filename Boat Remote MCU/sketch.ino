#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <esp_system.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
static const char PAIR_ID[] = "boat-20261110-k3q7xz";
static const char BROKER[] = "test.mosquitto.org";
static const uint16_t PORT = 1883;
static const int BUTTON_COUNT = 5, INTERVAL_BUTTON = 4;
static const int BUTTON_PINS[BUTTON_COUNT] = {22, 21, 19, 18, 23};
static const char *const BUTTON_CMDS[BUTTON_COUNT - 1] = {"SPEED_UP", "SPEED_DOWN", "LEFT", "RIGHT"};
static const int LED_R = 25, LED_G = 26, LED_B = 27;
static const size_t TEXT_MAX = 80;
static const uint32_t PERIOD_MS = 2000, ACK_TIMEOUT_MS = 4000;
static const uint32_t WIFI_RETRY_MS = 10000, MQTT_RETRY_MS = 3000;
static const int SENSOR_RX = 16, SENSOR_TX = 17;
static const uint32_t SENSOR_BAUD = 9600;
static const uint32_t INTERVALS[] = {5000, 10000, 15000, 30000};
static const int INTERVAL_COUNT = sizeof(INTERVALS) / sizeof(INTERVALS[0]);
static const size_t SAMPLE_MAX = 512, SENSOR_BUFFER = 2048;
static const int BATTERY_LOW = 15;
static const bool showPingLogs = false;
bool boatBatteryLow = false;
int boatBatteryPct = 100;
WiFiClient transport;
PubSubClient mqtt(transport);
char dataTopic[120], ackTopic[120], clientId[96], sessionId[16];
char messageText[TEXT_MAX + 1] = "PING";
char sentText[TEXT_MAX + 1] = "";
bool autoMode = true, awaitingAck = false;
uint32_t sequenceNumber = 0, lastSentMs = 0, lastAutoMs = 0, lastAckMs = 0;
uint32_t lastWifiTry = 0, lastMqttTry = 0;
bool firstMqttTry = true, hadWifi = false;
char command[128];
size_t commandLength = 0;
bool commandOverflow = false;
int intervalIndex = 0;
uint32_t sampleCount = 0;
String sampleLine, lastSample;
bool sampleOverflow = false;
bool buttonRaw[BUTTON_COUNT] = {HIGH, HIGH, HIGH, HIGH, HIGH};
bool buttonStable[BUTTON_COUNT] = {HIGH, HIGH, HIGH, HIGH, HIGH};
uint32_t buttonChanged[BUTTON_COUNT] = {0, 0, 0, 0, 0};
// Demo scenarios, terminated by a null entry.
const char *const DEMO[][6] = {
  {"STOP", "2000"},
  {"STOP"},
  {"STOP", "1500", "RIGHT", "RIGHT"},
  {"STOP", "1300", "LEFT", "LEFT", "LEFT"}
};
const uint32_t DEMO_MS = 5000;
const int DEMO_COUNT = sizeof(DEMO) / sizeof(DEMO[0]);
bool demoOn = false, demoStop = false;
int demoStep = -1, demoCmd = -1;
uint32_t lastDemoMs = 0;
const int OLED_SDA = 32, OLED_SCL = 33, OLED_WIDTH = 128, OLED_HEIGHT = 64, OLED_ADDR = 0x3C;
const uint32_t OLED_MS = 250;
const int THROTTLE_MIN = 1000, THROTTLE_MAX = 2000, RUDDER_MAX = 90;
Adafruit_SSD1306 oled(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);
bool oledReady = false;
int boatSpeed = THROTTLE_MIN, boatRudder = 0;
uint32_t boatRTT = 0;
// Checks whether the boat has answered recently.
bool boatOnline() {
  return mqtt.connected() && lastAckMs != 0 && millis() - lastAckMs < ACK_TIMEOUT_MS;
}
// Gives a name to the reported throttle.
const char *speedName(int us) {
  if (us <= 1000) return "STOP";
  if (us < 1400) return "LOW";
  if (us < 1700) return "MEDIUM";
  return "HIGH";
}
// Lists the available commands.
void help() {
  Serial.println("Commands: auto on | auto off | demo on | demo off | status | help");
  Serial.println("Buttons: SPEED+ (green), SPEED- (red), LEFT (blue), RIGHT (yellow), INTERVAL (white).");
}
// Prints the remote status.
void status() {
  Serial.printf("[STATUS] role=remote WiFi=%s MQTT=%s auto=%s\n", WiFi.status() == WL_CONNECTED ? "up" : "down", mqtt.connected() ? "up" : "down", autoMode ? "on" : "off");
  Serial.printf("[STATUS] interval=%lu ms received=%lu\n", (unsigned long)INTERVALS[intervalIndex], (unsigned long)sampleCount);
  if (sampleCount) Serial.println(lastSample);
  Serial.printf("DATA topic: %s\nACK  topic: %s\n", dataTopic, ackTopic);
}
// Sends the selected interval to the sensor MCU.
void sendInterval() {
  String message = String("INTERVAL:") + String(INTERVALS[intervalIndex]);
  Serial2.print(message + "\n");
  Serial.println(message);
}
// Receives complete sample strings from the sensor MCU.
void serviceSensor() {
  while (Serial2.available()) {
    char c = (char)Serial2.read();
    if (c == '\r') continue;
    if (c == '\n') {
      if (!sampleOverflow && sampleLine.startsWith("SAMPLE ")) {
        lastSample = sampleLine;
        ++sampleCount;
        Serial.println(lastSample);
        bool sent = mqtt.publish("boat/boat-20261110-k3q7xz/telemetry",
                        lastSample.c_str(), false);

if (!sent) {
  Serial.println(" publish failed");
}       
      }
      sampleLine = "";
      sampleOverflow = false;
    } else if (sampleLine.length() < SAMPLE_MAX && !sampleOverflow) sampleLine += c;
    else sampleOverflow = true;
  }
}
// Shows the connection status with the RGB LED.
void showStatusLed() {
  bool r = false, g = false, b = false;
  if (!mqtt.connected()) {
    if (WiFi.status() == WL_CONNECTED) b = true;
    else r = true;
  } else if (boatOnline()) {
    if (boatBatteryLow) { r = true; b = true; }
    else g = true;
  } else {
    r = true;
    g = true;
  }
  digitalWrite(LED_R, r);
  digitalWrite(LED_G, g);
  digitalWrite(LED_B, b);
}
// Sends the current command to the boat.
bool publishData() {
  if (!mqtt.connected()) {
    Serial.println("[TX skipped] MQTT disconnected; try again after reconnect.");
    return false;
  }
  StaticJsonDocument<512> doc;
  doc["session"] = sessionId;
  doc["seq"] = sequenceNumber + 1;
  doc["text"] = messageText;
  char payload[512];
  serializeJson(doc, payload, sizeof(payload));
  if (!mqtt.publish(dataTopic, payload, false)) {
    Serial.println("[TX failed] local MQTT write failed.");
    return false;
  }
  ++sequenceNumber;
  lastSentMs = millis();
  awaitingAck = true;
  strcpy(sentText, messageText);
  if (showPingLogs || strcmp(messageText, "PING") != 0) {
    Serial.printf("[TX] topic=%s\n%s\n", dataTopic, payload);
    Serial.println("[TX] written to connection; awaiting boat ACK.");
  }
  return true;
}
// Sends one demo command at a time, waiting for its ACK.
void runDemo(uint32_t now) {
  if (!mqtt.connected() || awaitingAck) return;
  if (demoStop) {
    strcpy(messageText, "STOP");
    if (publishData()) demoStop = false;
    return;
  }
  if (!demoOn || !boatOnline()) return;
  if (demoCmd < 0) {
    if (now - lastDemoMs < DEMO_MS) return;
    lastDemoMs = now;
    demoStep = (demoStep + 1) % DEMO_COUNT;
    demoCmd = 0;
    Serial.printf("[DEMO] Scenario %d\n", demoStep + 1);
  }
  strcpy(messageText, DEMO[demoStep][demoCmd]);
  if (publishData() && !DEMO[demoStep][++demoCmd]) demoCmd = -1;
}
// Displays the latest confirmed telemetry on the OLED.
void showOled() {
  static uint32_t lastOledMs = 0;
  uint32_t now = millis();
  if (!oledReady || now - lastOledMs < OLED_MS) return;
  lastOledMs = now;
  bool online = boatOnline();
  int throttle = constrain(map(boatSpeed, THROTTLE_MIN, THROTTLE_MAX, 0, 100), 0L, 100L);
  int rudderX = constrain(map(boatRudder, -RUDDER_MAX, RUDDER_MAX, 77, 125), 77L, 125L);
  oled.clearDisplay();
  oled.setCursor(0, 0);
  oled.print("BOAT");
  if (demoOn && demoStep >= 0) oled.printf(" D%d", demoStep + 1);
  oled.setCursor(86, 0);
  oled.print(online ? "ONLINE" : "OFFLINE");
  oled.drawFastHLine(0, 9, OLED_WIDTH, SSD1306_WHITE);
  if (online) {
    oled.setCursor(0, 12);
    oled.printf("THR %d%%", throttle);
    oled.setCursor(76, 12);
    oled.printf("RUD %+d", boatRudder);
    oled.drawRect(0, 21, 64, 6, SSD1306_WHITE);
    oled.fillRect(2, 23, throttle * 60 / 100, 2, SSD1306_WHITE);
    oled.drawFastHLine(76, 24, 52, SSD1306_WHITE);
    oled.drawFastVLine(101, 21, 7, SSD1306_WHITE);
    oled.fillTriangle(rudderX - 2, 20, rudderX + 2, 20, rudderX, 24, SSD1306_WHITE);
    oled.setCursor(0, 29);
    oled.printf("PWM %dus", boatSpeed);
    oled.setCursor(76, 29);
    oled.printf("BAT %d%%", boatBatteryPct);
  } else {
    oled.setCursor(0, 22);
    oled.print("WAITING FOR BOAT");
  }
  oled.drawFastHLine(0, 37, OLED_WIDTH, SSD1306_WHITE);
  oled.setCursor(0, 39);
  oled.printf("INT %lums", (unsigned long)INTERVALS[intervalIndex]);
  oled.setCursor(0, 47);
  oled.printf("SAMPLES %lu", (unsigned long)sampleCount);
  oled.setCursor(0, 56);
  if (online) oled.printf("RTT %lums", (unsigned long)boatRTT);
  else oled.print("BOAT OFFLINE");
  oled.display();
}
// Processes the boat ACKs.
void received(char *topic, byte *payload, unsigned int length) {
  if (strcmp(topic, ackTopic) != 0) return;
  StaticJsonDocument<512> doc;
  DeserializationError error = deserializeJson(doc, (const byte *)payload, length);
  if (error || !doc["session"].is<const char *>() || !doc["seq"].is<uint32_t>() || !doc["text"].is<const char *>() || !doc["speed"].is<int>() || !doc["rudder"].is<int>() || !doc["battery"].is<int>()) {
    Serial.println("[RX ignored] malformed JSON or wrong field types.");
    return;
  }
  const char *sid = doc["session"];
  const char *text = doc["text"];
  if (strlen(sid) > 15 || strlen(text) > TEXT_MAX) {
    Serial.println("[RX ignored] field too long.");
    return;
  }
  if (strcmp(sid, sessionId) != 0) return;
  uint32_t seq = doc["seq"];
  int speed = doc["speed"];
  int rudder = doc["rudder"];
  int battery = doc["battery"];
  if (awaitingAck && seq == sequenceNumber && strcmp(text, sentText) == 0) {
    bool isPing = (strcmp(text, "PING") == 0);
    bool ok = doc["ok"] | true;
    awaitingAck = false;
    lastAckMs = millis();
    boatBatteryPct = battery;
    if (!boatBatteryLow && boatBatteryPct < BATTERY_LOW) {
      boatBatteryLow = true;
      Serial.printf("[ALERT] Boat battery low (%d%%)! Remote warning LED ON.\n", boatBatteryPct);
    } else if (boatBatteryLow && boatBatteryPct >= 20) {
      boatBatteryLow = false;
      Serial.printf("[OK] Boat battery recovered (%d%%). Warning cleared.\n", boatBatteryPct);
    }
    boatSpeed = speed;
    boatRudder = rudder;
    boatRTT = millis() - lastSentMs;
    if (showPingLogs || !isPing) {
      Serial.printf("[ACK MATCH] seq=%lu cmd=%s round-trip=%lu ms\n", (unsigned long)seq, text, (unsigned long)boatRTT);
      if (ok) {
        Serial.printf("[BOAT] speed=%s (%d us) rudder=%d deg battery=%d%%\n", speedName(speed), speed, rudder, battery);
      } else {
        const char *why = doc["err"] | "unknown";
        Serial.printf("[BOAT REFUSED] cmd=%s reason=%s\n", text, why);
        if (demoOn) { demoOn = false; demoStop = true; }
      }
    }
    if (battery < BATTERY_LOW && !isPing) {
      Serial.println("[WARNING] boat battery is below 15%, bring it back!");
    }
  } else {
    Serial.printf("[ACK late/unmatched] seq=%lu (latest=%lu)\n", (unsigned long)seq, (unsigned long)sequenceNumber);
  }
}
// Processes a complete serial command.
void commandReady() {
  command[commandLength] = '\0';
  if (commandOverflow) {
    Serial.println("[CLI] line too long; discarded.");
  } else if (!strcmp(command, "help")) help();
  else if (!strcmp(command, "status")) status();
  else if (!strcmp(command, "demo off")) {
    demoOn = false;
    demoStop = true;
    Serial.println("[CLI] demo OFF");
  } else if (!strcmp(command, "demo on") && !demoStop) {
    demoOn = true;
    autoMode = true;
    demoStep = demoCmd = -1;
    lastDemoMs = millis() - DEMO_MS;
    Serial.println("[CLI] demo ON");
  } else if (demoOn || demoStop) {
    if (commandLength) Serial.println("[CLI] stop demo before manual control.");
  } else if (!strcmp(command, "auto off")) {
    autoMode = false;
    Serial.println("[CLI] automatic PING OFF");
  } else if (!strcmp(command, "auto on")) {
    autoMode = true;
    lastAutoMs = millis();
    Serial.println("[CLI] automatic PING ON");
  } else if (commandLength) Serial.println("[CLI] unknown command; type help.");
  commandLength = 0;
  commandOverflow = false;
}
// Builds a command from the serial input.
void serviceSerial() {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\r') continue;
    if (c == '\n') { commandReady(); continue; }
    if ((c == '\b' || c == 127) && commandLength) { --commandLength; continue; }
    if (c < 32 || c > 126) continue;
    if (commandLength < sizeof(command) - 1) command[commandLength++] = c;
    else commandOverflow = true;
  }
}
// Maintains the WiFi and MQTT connections.
void serviceNetwork() {
  uint32_t now = millis();
  if (WiFi.status() != WL_CONNECTED) {
    if (hadWifi) {
      Serial.println("[WiFi] lost connection");
      hadWifi = false;
      mqtt.disconnect();
    }
    if ((uint32_t)(now - lastWifiTry) >= WIFI_RETRY_MS) {
      lastWifiTry = now;
      WiFi.disconnect();
      WiFi.begin("Wokwi-GUEST", "", 6);
      Serial.println("[WiFi] retrying...");
    }
    return;
  }
  if (!hadWifi) {
    hadWifi = true;
    Serial.printf("[WiFi] connected: %s\n", WiFi.localIP().toString().c_str());
    firstMqttTry = true;
  }
  if (!mqtt.connected() && (firstMqttTry || (uint32_t)(now - lastMqttTry) >= MQTT_RETRY_MS)) {
    firstMqttTry = false;
    lastMqttTry = now;
    Serial.printf("[MQTT] connecting %s:%u as %s\n", BROKER, PORT, clientId);
    if (mqtt.connect(clientId)) {
      transport.setNoDelay(true);
      if (!mqtt.subscribe(ackTopic, 0)) {
        Serial.println("[MQTT] failed to write SUBSCRIBE; will reconnect");
        mqtt.disconnect();
        return;
      }
      Serial.printf("[MQTT] connected; subscription requested: %s\n", ackTopic);
      lastAutoMs = millis();
      lastAckMs = 0;
    } else {
      Serial.printf("[MQTT] connect failed, state=%d; retry in 3 seconds\n", mqtt.state());
    }
  }
}
// Initializes the controller and OLED.
void setup() {
  Serial.begin(115200);
  Serial2.setRxBufferSize(SENSOR_BUFFER);
  Serial2.begin(SENSOR_BAUD, SERIAL_8N1, SENSOR_RX, SENSOR_TX);
  sampleLine.reserve(SAMPLE_MAX);
  lastSample.reserve(SAMPLE_MAX);
  Wire.begin(OLED_SDA, OLED_SCL);
  oledReady = oled.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR, true, false);
  if (oledReady) {
    oled.setTextSize(1);
    oled.setTextColor(SSD1306_WHITE);
    oled.setTextWrap(false);
    oled.clearDisplay();
    oled.display();
  } else Serial.println("[OLED] initialization failed");
  for (int i = 0; i < BUTTON_COUNT; i++) pinMode(BUTTON_PINS[i], INPUT_PULLUP);
  pinMode(LED_R, OUTPUT);
  pinMode(LED_G, OUTPUT);
  pinMode(LED_B, OUTPUT);
  snprintf(dataTopic, sizeof(dataTopic), "boat/%s/data", PAIR_ID);
  snprintf(ackTopic, sizeof(ackTopic), "boat/%s/ack", PAIR_ID);
  snprintf(sessionId, sizeof(sessionId), "%08lx", (unsigned long)esp_random());
  snprintf(clientId, sizeof(clientId), "%s-remote-%s", PAIR_ID, sessionId);
  mqtt.setServer(BROKER, PORT);
  mqtt.setCallback(received);
  mqtt.setKeepAlive(30);
  mqtt.setSocketTimeout(5);
  if (!mqtt.setBufferSize(768)) {
    Serial.println("[FATAL] cannot allocate MQTT packet buffer");
    while (true) delay(1000);
  }
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.begin("Wokwi-GUEST", "", 6);
  lastWifiTry = millis();
  Serial.println("\nBOAT REMOTE (MQTT publisher)");
  Serial.println("Public broker: no passwords and no private data.");
  status();
  help();
}
// Services the network, controls, demo and display.
void loop() {
  serviceNetwork();
  if (mqtt.connected()) mqtt.loop();
  serviceSerial();
  serviceSensor();
  showStatusLed();
  uint32_t now = millis();
  for (int i = 0; i < BUTTON_COUNT; i++) {
    bool raw = digitalRead(BUTTON_PINS[i]);
    if (raw != buttonRaw[i]) { buttonRaw[i] = raw; buttonChanged[i] = now; }
    if ((uint32_t)(now - buttonChanged[i]) > 20 && buttonStable[i] != raw) {
      buttonStable[i] = raw;
      if (raw == LOW && i == INTERVAL_BUTTON) {
        intervalIndex = (intervalIndex + 1) % INTERVAL_COUNT;
        sendInterval();
      } else if (raw == LOW && !demoOn && !demoStop && !(awaitingAck && !strcmp(sentText, "STOP"))) {
        strcpy(messageText, BUTTON_CMDS[i]);
        publishData();
      }
    }
  }
  now = millis();
  if (demoOn && demoStep >= 0 && !mqtt.connected()) { demoOn = false; demoStop = true; }
  if (awaitingAck && (uint32_t)(now - lastSentMs) >= ACK_TIMEOUT_MS) {
    Serial.printf("[ACK TIMEOUT] seq=%lu; boat receipt is NOT confirmed.\n", (unsigned long)sequenceNumber);
    awaitingAck = false;
    if (demoOn) { demoOn = false; demoStop = true; }
  }
  runDemo(now);
  if (autoMode && !awaitingAck && !demoStop && mqtt.connected() && (uint32_t)(now - lastAutoMs) >= PERIOD_MS) {
    lastAutoMs = now;
    strcpy(messageText, "PING");
    publishData();
  }
  showOled();
  delay(2);
}