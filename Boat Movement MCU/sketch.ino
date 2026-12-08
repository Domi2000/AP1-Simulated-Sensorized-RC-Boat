// ===== BOAT (subscriber) =====
// This is the code for the boat. It listens to the commands of the remote
// using MQTT, moves the rudder and the motor (ESC) and answers every message.
// It can also send one byte of sensor data to the remote (command SAMPLE).
// The broker is public and has no password, so I do not send private data.
#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <ESP32Servo.h>
#include <ctype.h>
#include <esp_system.h>

// ===== Hardware Pin Definitions =====
const int RUDDER_PIN      = 18;  // Steering Rudder Servo Signal Pin
const int ESC_PIN         = 19;  // Throttle / ESC PWM Signal Pin
const int BATTERY_ADC_PIN = 34;  // Potentiometer simulating 4S LiPo capacity
const int LED_LOW_POWER   = 21;  // Orange LED: Low Battery Alert (<15%)
const int LED_RANGE_WARN  = 22;  // Yellow LED: Range Warning (not used for now)
const int LED_LINK_LOSS   = 23;  // Red LED: no message from the remote (watchdog)
const int LED_SAMPLE_STAT = 15;  // Green LED: connected to the MQTT broker

// This name has to be exactly the same in the boat and in the remote,
// because it is used to build the MQTT topics.
static const char PAIR_ID[] = "boat-20261110-k3q7xz";
static const char BROKER[] = "test.mosquitto.org";
static const uint16_t PORT = 1883;

// ===== Control & Timing Constants =====
static const int THROTTLE_MIN  = 1000;
static const int THROTTLE_MAX  = 2000;
static const int THROTTLE_STEP = 100;
static const int RUDDER_STEP   = 15;
static const int RUDDER_MAX    = 90;   // rudder offset goes from -90 to +90 deg (90 deg servo = centered)
static const size_t TEXT_MAX   = 80;   // max length of the command text
static const uint32_t WATCHDOG_MS = 6000;  // 6 s without messages = link lost (3 missed 2 s PINGs)
static const uint32_t WIFI_RETRY_MS = 10000;
static const uint32_t MQTT_RETRY_MS = 3000;
// Limits for the time between two sample bytes.
static const uint32_t SAMPLE_MIN_MS     = 50;
static const uint32_t SAMPLE_MAX_MS     = 10000;
static const uint32_t SAMPLE_DEFAULT_MS = 1000;

WiFiClient transport;
PubSubClient mqtt(transport);
Servo rudderServo;
Servo escMotor;

char dataTopic[120], ackTopic[120], sampleTopic[120], clientId[96], sessionId[16];

// ===== Boat State Variables =====
int throttleUs       = THROTTLE_MIN; // 1000..2000 us in 100 us steps
int rudderOffsetDeg  = 0;            // 0 = centered -> 90 deg servo
int batteryPercent   = 100;
bool batteryLow      = false;
bool linkLost        = true;         // true until the first message of the remote arrives
bool ackPending      = false;
char pendingAck[512];

// Sample variables. When sampling is true the boat sends 1 byte every sampleMs.
bool sampling        = false;
uint32_t sampleMs    = SAMPLE_DEFAULT_MS;
uint32_t lastSampleMs = 0;

uint32_t lastValidMsgMs = 0;
uint32_t lastWifiTry    = 0;
uint32_t lastMqttTry    = 0;
bool firstMqttTry = true, hadWifi = false;

bool isDigitsOnly(const char* s) {
  if (!s || !*s) return false;
  for (const char* p = s; *p; p++) {
    if (!isdigit((unsigned char)*p)) return false;
  }
  return true;
}

void applyActuators() {
  int servoDeg = constrain(90 + rudderOffsetDeg, 0, 180);

  escMotor.writeMicroseconds(throttleUs);
  rudderServo.write(servoDeg);

  Serial.print("[ACTUATORS] Throttle: ");
  Serial.print(throttleUs);
  Serial.print(" us | Rudder: ");
  Serial.print(rudderOffsetDeg);
  Serial.print(" deg (Servo ");
  Serial.print(servoDeg);
  Serial.print(" deg) | Battery: ");
  Serial.print(batteryPercent);
  Serial.println("%");
}

void triggerFailSafe(const char* reason) {
  throttleUs      = THROTTLE_MIN;
  rudderOffsetDeg = 0;
  linkLost        = true;
  // If the remote is gone there is nobody to read the samples, so I stop them.
  if (sampling) {
    sampling = false;
    Serial.println("[SAMPLE] stopped by the fail-safe");
  }
  applyActuators();

  Serial.print("[FAIL-SAFE] ");
  Serial.println(reason);
}

// Reads the "sensor" and gives a value from 0 to 255 (1 byte).
// Right now the sensor is the potentiometer. ADC is 12 bits (0..4095),
// so shifting 4 bits to the right leaves 8 bits.
uint8_t readSensorByte() {
  int raw = analogRead(BATTERY_ADC_PIN);
  return (uint8_t)(raw >> 4);
}

// Prepares the answer for the remote. It is sent later from loop().
// text is the same command that arrived (echo). If err is NULL everything went ok,
// if not, err says what was wrong.
void queueAck(const char* session, uint32_t seq, const char* text, const char* err) {
  StaticJsonDocument<512> doc;
  doc["session"] = session;
  doc["seq"]     = seq;
  doc["ok"]      = (err == NULL);
  doc["text"]    = text;
  if (err) doc["err"] = err;
  doc["speed"]   = throttleUs;
  doc["rudder"]  = rudderOffsetDeg;
  doc["battery"] = batteryPercent;
  doc["sample"]  = sampling;
  doc["ms"]      = sampleMs;
  serializeJson(doc, pendingAck, sizeof(pendingAck));
  ackPending = true;
}

// This function runs by itself every time a message arrives from the broker.
void received(char* topic, byte* payload, unsigned int length) {
  if (strcmp(topic, dataTopic) != 0) return;

  // The payload does not end with a '\0', so I copy it using the length.
  char buf[200];
  size_t len = (length < sizeof(buf) - 1) ? length : sizeof(buf) - 1;
  memcpy(buf, payload, len);
  buf[len] = '\0';

  // Any message from the remote means that the remote is alive.
  lastValidMsgMs = millis();
  if (linkLost) {
    linkLost = false;
    Serial.println("[LINK RESTORED] Connection recovered (re-armed at 1000 us).");
  }

  // The cast to const char* makes ArduinoJson copy the text, so buf is not changed.
  StaticJsonDocument<512> doc;
  DeserializationError err = deserializeJson(doc, (const char*)buf);

  const char* session = "";
  uint32_t seq        = 0;
  const char* cmd     = buf;   // if it is not JSON I use the whole text as the command
  uint32_t ms         = 0;     // only used by the SAMPLE commands
  if (!err && doc["text"].is<const char*>()) {
    session = doc["session"] | "";
    seq     = doc["seq"] | 0;
    cmd     = doc["text"];
    ms      = doc["ms"] | 0;
  }

  if (strlen(cmd) > TEXT_MAX) {
    Serial.println("[RX ignored] command text too long.");
    return;
  }

  // PING does not move anything, it only answers (no print, it comes every 2 s).
  if (strcmp(cmd, "PING") == 0) {
    queueAck(session, seq, cmd, NULL);
    return;
  }

  Serial.print("[RX CMD] seq=");
  Serial.print(seq);
  Serial.print(" cmd=");
  Serial.println(cmd);

  // Handle numeric PWM throttle commands (1000..2000 in steps of 100)
  if (isDigitsOnly(cmd)) {
    int val = atoi(cmd);
    if (val >= THROTTLE_MIN && val <= THROTTLE_MAX && ((val - THROTTLE_MIN) % THROTTLE_STEP == 0)) {
      throttleUs = val;
      applyActuators();
      queueAck(session, seq, cmd, NULL);
    } else {
      Serial.print("[ERROR] Out-of-range throttle rejected: ");
      Serial.println(val);
      queueAck(session, seq, cmd, "INVALID_THROTTLE_RANGE");
    }
    return;
  }

  if (strcmp(cmd, "SPEED_UP") == 0 || strcmp(cmd, "SPEED+") == 0) {
    if (throttleUs + THROTTLE_STEP <= THROTTLE_MAX) {
      throttleUs += THROTTLE_STEP;
      applyActuators();
      queueAck(session, seq, cmd, NULL);
    } else {
      Serial.println("[LIMIT] Throttle already at maximum (2000 us)");
      queueAck(session, seq, cmd, "MAX_SPEED_LIMIT");
    }
  } else if (strcmp(cmd, "SPEED_DOWN") == 0 || strcmp(cmd, "SPEED-") == 0) {
    if (throttleUs - THROTTLE_STEP >= THROTTLE_MIN) {
      throttleUs -= THROTTLE_STEP;
      applyActuators();
      queueAck(session, seq, cmd, NULL);
    } else {
      Serial.println("[LIMIT] Throttle already at minimum (1000 us)");
      queueAck(session, seq, cmd, "MIN_SPEED_LIMIT");
    }
  } else if (strcmp(cmd, "LEFT") == 0) {
    if (rudderOffsetDeg - RUDDER_STEP >= -RUDDER_MAX) {
      rudderOffsetDeg -= RUDDER_STEP;
      applyActuators();
      queueAck(session, seq, cmd, NULL);
    } else {
      queueAck(session, seq, cmd, "MAX_LEFT_LIMIT");
    }
  } else if (strcmp(cmd, "RIGHT") == 0) {
    if (rudderOffsetDeg + RUDDER_STEP <= RUDDER_MAX) {
      rudderOffsetDeg += RUDDER_STEP;
      applyActuators();
      queueAck(session, seq, cmd, NULL);
    } else {
      queueAck(session, seq, cmd, "MAX_RIGHT_LIMIT");
    }
  } else if (strcmp(cmd, "STOP") == 0) {
    throttleUs      = THROTTLE_MIN;
    rudderOffsetDeg = 0;
    applyActuators();
    queueAck(session, seq, cmd, NULL);
  } else if (strcmp(cmd, "SAMPLE_ON") == 0) {
    // The remote can send the time between samples in the field "ms".
    if (ms != 0 && (ms < SAMPLE_MIN_MS || ms > SAMPLE_MAX_MS)) {
      queueAck(session, seq, cmd, "INVALID_SAMPLE_RATE");
    } else {
      if (ms != 0) sampleMs = ms;
      sampling = true;
      lastSampleMs = millis() - sampleMs;  // makes the first byte go out right away
      Serial.printf("[SAMPLE] ON, one byte every %lu ms\n", (unsigned long)sampleMs);
      queueAck(session, seq, cmd, NULL);
    }
  } else if (strcmp(cmd, "SAMPLE_OFF") == 0) {
    sampling = false;
    Serial.println("[SAMPLE] OFF");
    queueAck(session, seq, cmd, NULL);
  } else if (strcmp(cmd, "SAMPLE_RATE") == 0) {
    if (ms < SAMPLE_MIN_MS || ms > SAMPLE_MAX_MS) {
      queueAck(session, seq, cmd, "INVALID_SAMPLE_RATE");
    } else {
      sampleMs = ms;
      Serial.printf("[SAMPLE] new rate: one byte every %lu ms\n", (unsigned long)sampleMs);
      queueAck(session, seq, cmd, NULL);
    }
  } else {
    Serial.print("[ERROR] Invalid command rejected: ");
    Serial.println(cmd);
    queueAck(session, seq, cmd, "INVALID_COMMAND");
  }
}

void updateBatteryFromPot() {
  int rawAdc = analogRead(BATTERY_ADC_PIN);
  batteryPercent = map(rawAdc, 0, 4095, 0, 100);

  if (!batteryLow && batteryPercent < 15) {
    batteryLow = true;
    digitalWrite(LED_LOW_POWER, HIGH);
    Serial.print("[BATTERY WARNING] Low capacity (<15%): ");
    Serial.print(batteryPercent);
    Serial.println("% -> Orange LED ON");
  } else if (batteryLow && batteryPercent >= 20) {
    batteryLow = false;
    digitalWrite(LED_LOW_POWER, LOW);
    Serial.print("[BATTERY OK] Capacity recovered (>=20%): ");
    Serial.print(batteryPercent);
    Serial.println("% -> Orange LED OFF");
  }
}

// Red led = no message from the remote. Green led = connected to the broker.
void updateLeds() {
  digitalWrite(LED_LINK_LOSS, linkLost ? HIGH : LOW);
  digitalWrite(LED_SAMPLE_STAT, mqtt.connected() ? HIGH : LOW);
}

// This function takes care of the WiFi and MQTT connection.
// If something disconnects it tries to connect again.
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
      // Small packets are sent right away, without waiting to fill a bigger one.
      // This has to be done after the connection is open.
      transport.setNoDelay(true);
      // The boat listens to the DATA topic, which is where the remote sends the commands.
      if (!mqtt.subscribe(dataTopic, 0)) {
        Serial.println("[MQTT] failed to write SUBSCRIBE; will reconnect");
        mqtt.disconnect();
        return;
      }
      Serial.printf("[MQTT] connected; subscription requested: %s\n", dataTopic);
    } else {
      Serial.printf("[MQTT] connect failed, state=%d; retry in 3 seconds\n", mqtt.state());
    }
  }
}

void setup() {
  Serial.begin(115200);
  delay(300);

  pinMode(LED_LOW_POWER, OUTPUT);
  pinMode(LED_RANGE_WARN, OUTPUT);
  pinMode(LED_LINK_LOSS, OUTPUT);
  pinMode(LED_SAMPLE_STAT, OUTPUT);
  pinMode(BATTERY_ADC_PIN, INPUT);
  digitalWrite(LED_LINK_LOSS, HIGH);  // no remote yet

  ESP32PWM::allocateTimer(0);
  ESP32PWM::allocateTimer(1);

  rudderServo.setPeriodHertz(50);
  rudderServo.attach(RUDDER_PIN, 1000, 2000);

  escMotor.setPeriodHertz(50);
  escMotor.attach(ESC_PIN, 1000, 2000);

  applyActuators();

  // Topics are built with the PAIR_ID, so only my boat and my remote talk to each other.
  snprintf(dataTopic, sizeof(dataTopic), "boat/%s/data", PAIR_ID);
  snprintf(ackTopic, sizeof(ackTopic), "boat/%s/ack", PAIR_ID);
  snprintf(sampleTopic, sizeof(sampleTopic), "boat/%s/sample", PAIR_ID);
  // sessionId is a random number made at every boot, so the client id is not repeated.
  snprintf(sessionId, sizeof(sessionId), "%08lx", (unsigned long)esp_random());
  snprintf(clientId, sizeof(clientId), "%s-boat-%s", PAIR_ID, sessionId);

  mqtt.setServer(BROKER, PORT);
  mqtt.setCallback(received);
  mqtt.setKeepAlive(30);
  mqtt.setSocketTimeout(5);
  if (!mqtt.setBufferSize(768)) {
    Serial.println("[FATAL] cannot allocate MQTT packet buffer");
    while (true) delay(1000);
  }

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);  // the WiFi does not sleep between packets, so it answers faster
  WiFi.begin("Wokwi-GUEST", "", 6);
  lastWifiTry = millis();

  Serial.println("==================================================");
  Serial.println("  RC BOAT MQTT + PWM + BATTERY SIMULATION READY   ");
  Serial.println("==================================================");
}

void loop() {
  serviceNetwork();

  if (mqtt.connected()) {
    mqtt.loop();
    // The answer goes out in the same pass of the loop. If it fails it stays
    // pending and it is tried again in the next pass.
    if (ackPending && mqtt.publish(ackTopic, pendingAck, false)) {
      ackPending = false;
    }

    // Send the sample byte (raw byte, not JSON) every sampleMs.
    uint32_t now = millis();
    if (sampling && (uint32_t)(now - lastSampleMs) >= sampleMs) {
      lastSampleMs = now;
      uint8_t sampleByte = readSensorByte();
      mqtt.publish(sampleTopic, &sampleByte, 1, false);
    }
  }

  updateBatteryFromPot();

  // The watchdog works even if MQTT is down, so the boat always stops if the link is gone.
  if (!linkLost && (uint32_t)(millis() - lastValidMsgMs) > WATCHDOG_MS) {
    triggerFailSafe("No MQTT message/PING for 6 seconds -> ESC 1000 us & Rudder Centered");
  }

  updateLeds();
  delay(2);  // small pause for the simulated WiFi
}