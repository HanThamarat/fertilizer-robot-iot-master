#include <Arduino.h>
#include <WiFi.h>
#include <ESPAsyncWebServer.h>
#include <Adafruit_PWMServoDriver.h>
#include <Wire.h>
#include <PubSubClient.h>
#include <WiFiClientSecure.h> 
#include "HX711.h"
#include <Preferences.h>
#include <algorithm>
#include <Adafruit_INA219.h>

// Wi-Fi AP credentials
const char* ap_ssid = "robot-master";
const char* ap_pass = "12345678";
const uint16_t port = 8080;

// Wi-Fi credentials
const char* wifiSSID = "akikiw_2.4G";
const char* wifiPassword = "ikkiw080150";

// MQTT broker settings
const char* mqtt_server = "gnu.lmq.cloudamqp.com";
const int   mqttPort     = 8883;
const char* mqttUser     = "scwodfbp:scwodfbp";    
const char* mqttPassword = "lQtfzmzbMTygTZoIIs8_agSuzY4PO5vr";

// load cell settings
const int DOUT_PIN = 13; 
const int SCK_PIN  = 12;
const float DEFAULT_SCALE_FACTOR = -384.7f;  // used until you calibrate with 'c<grams>'
const float BOOT_LOAD_THRESHOLD_G = 20.0f;   // more than this at boot = something is on the load cell
const float WEIGHT_DEADBAND_G = 2.0f;        // readings within +-2 g show as 0
float weight = 0;
unsigned long lastWeightPub = 0;

// Battery: 12V Li-ion = 3 cells in series (3S), 12.6V full
const int   BATTERY_CELLS = 3;
const char* BATTERY_TOPIC = "fertbot/robot1/sensor/battery/1";
bool batteryOk = false;
float batteryVoltage = 0;
unsigned long lastBatteryPub = 0;

bool deviceStatus = false;

IPAddress local_ip(192, 168, 4, 1);
IPAddress gateway(192, 168, 4, 1);
IPAddress subnet(255, 255, 255, 0);

WiFiServer server(port);
WiFiClientSecure wifiClient; 
PubSubClient mqttClient(wifiClient);
WiFiClient client;   // connection from the secondary board
HX711 scale;
Preferences prefs;
Adafruit_INA219 ina219; 

std::vector<std::string> split(const std::string& str, char delimiter) {
    std::vector<std::string> tokens;
    size_t start = 0;
    size_t end = str.find(delimiter);
    
    while (end != std::string::npos) {
        tokens.push_back(str.substr(start, end - start));
        start = end + 1;
        end = str.find(delimiter, start);
    }
    
    tokens.push_back(str.substr(start));
    return tokens;
}

void sendDataToAnotherboard(WiFiClient& client, const String& data) {
    client.println(data);
    Serial.println("Sent: " + data);
}

void wifiApSetup() {
    WiFi.mode(WIFI_AP_STA);   // AP for the secondary board + STA for internet/MQTT
    Serial.println("Start access point...");
    WiFi.softAP("ssid", "password");
    WiFi.softAPConfig(local_ip, gateway, subnet);
    WiFi.softAP(ap_ssid, ap_pass);
    Serial.println("SoftAP Started!");
    Serial.print("AP IP Address: ");
    Serial.println(WiFi.softAPIP());
}

void wifiConnectSetup() {
    WiFi.begin(wifiSSID, wifiPassword);
    Serial.print("Connecting to Wi-Fi");
    while (WiFi.status() != WL_CONNECTED) {
        Serial.print(".");
        delay(300);
    }
    Serial.println();
    Serial.print("Connected with IP: ");
    Serial.println(WiFi.localIP());
    Serial.println();
}

void wifiAPServer(WiFiClient& client) {
    // accept the secondary board when it connects (don't block, MQTT must keep running)
    if (!client || !client.connected()) {
        WiFiClient newClient = server.available();
        if (newClient) {
            client = newClient;
            client.setNoDelay(true);
            Serial.println("\nClient Connected");
        }
        return;
    }

    while (client.available()) {
        String data = client.readStringUntil('\n');
        if (data.length() > 0) {
            Serial.println("Received: " + data);
        }
    }
}

// ---- Power on/off ----
// Reports the power state to the dashboard on fertbot/robot1/sensor/power/1 (retained)
void publishPowerState() {
    mqttClient.publish("fertbot/robot1/sensor/power/1", deviceStatus ? "true" : "false", true);
    Serial.println(deviceStatus ? "Power: ON" : "Power: OFF");
}

void setPower(bool on) {
    // turning off: release all movement buttons on the secondary board so the wheels stop
    if (!on && client && client.connected()) {
        for (int ch = 1; ch <= 4; ch++) {
            sendDataToAnotherboard(client, "fertbot/robot1/cmd/movement/" + String(ch) + ",false");
        }
    }
    deviceStatus = on;
    publishPowerState();
}

void callback(char* topic, byte* payload, unsigned int length) {
    Serial.print("Message on ");
    Serial.print(topic);
    Serial.print(": ");
    for (unsigned int i = 0; i < length; i++) Serial.print((char)payload[i]);
    Serial.println();

    std::string topicStr(topic);

    if (topicStr == "fertbot/robot1/cmd/movement/1" || 
        topicStr == "fertbot/robot1/cmd/movement/2" || 
        topicStr == "fertbot/robot1/cmd/movement/3" || 
        topicStr == "fertbot/robot1/cmd/movement/4") {

        std::string payloadStr((char*)payload, length);

        if (client && client.connected()) {
            // e.g. "fertbot/robot1/cmd/movement/1,true"
            sendDataToAnotherboard(client, String(topic) + "," + String(payloadStr.c_str()));
        } else {
            Serial.println("Secondary board not connected, command not sent");
        }

        Serial.println("Movement command received: " + String(payloadStr.c_str()));
    }
    
    if (topicStr == "fertbot/robot1/cmd/camera-movement/1" || 
        topicStr == "fertbot/robot1/cmd/camera-movement/2" || 
        topicStr == "fertbot/robot1/cmd/camera-movement/3" || 
        topicStr == "fertbot/robot1/cmd/camera-movement/4") {

        std::string payloadStr((char*)payload, length);

        if (client && client.connected()) {
            // e.g. "fertbot/robot1/cmd/movement/1,true"
            sendDataToAnotherboard(client, String(topic) + "," + String(payloadStr.c_str()));
        } else {
            Serial.println("Secondary board not connected, command not sent");
        }

        Serial.println("Movement command received: " + String(payloadStr.c_str()));
    }

    // Truck door: "true" = open, "false" = close -> secondary board servo (PCA9685 ch2)
    if (topicStr == "fertbot/robot1/cmd/truck-door/1") {

        std::string payloadStr((char*)payload, length);

        if (client && client.connected()) {
            // e.g. "fertbot/robot1/cmd/truck-door/1,true"
            sendDataToAnotherboard(client, String(topic) + "," + String(payloadStr.c_str()));

            // report the new state to the dashboard (retained)
            String value = String(payloadStr.c_str());
            value.trim();
            value.toLowerCase();
            bool open = (value == "true" || value == "on" || value == "1" || value == "open");
            mqttClient.publish("fertbot/robot1/sensor/truck-door/1", open ? "true" : "false", true);
        } else {
            Serial.println("Secondary board not connected, command not sent");
        }

        Serial.println("Truck command received: " + String(payloadStr.c_str()));
    }

    // Power on/off: "true"/"false" (also "on"/"off", "1"/"0")
    if (topicStr == "fertbot/robot1/cmd/power/1") {
        String value = String(std::string((char*)payload, length).c_str());
        value.trim();
        value.toLowerCase();
        setPower(value == "true" || value == "on" || value == "1");
    }
}

void reconnect() {
  while (!mqttClient.connected()) {
    Serial.print("Connecting to MQTT...");
    String clientId = "esp32-" + String(random(0xffff), HEX);  // must be unique per device

    if (mqttClient.connect(clientId.c_str(), mqttUser, mqttPassword)) {
        Serial.println("connected");
        mqttClient.subscribe("fertbot/robot1/cmd/power/1");
            
        mqttClient.subscribe("fertbot/robot1/cmd/movement/1");
        mqttClient.subscribe("fertbot/robot1/cmd/movement/2");
        mqttClient.subscribe("fertbot/robot1/cmd/movement/3");
        mqttClient.subscribe("fertbot/robot1/cmd/movement/4");

        mqttClient.subscribe("fertbot/robot1/cmd/camera-movement/1");
        mqttClient.subscribe("fertbot/robot1/cmd/camera-movement/2");
        mqttClient.subscribe("fertbot/robot1/cmd/camera-movement/3");
        mqttClient.subscribe("fertbot/robot1/cmd/camera-movement/4");

        mqttClient.subscribe("fertbot/robot1/cmd/truck-door/1");
    } else {
        Serial.print("failed, rc=");
        Serial.print(mqttClient.state());   // see codes below
        Serial.println(" retrying in 5s");
        delay(5000);
    }
  }
}

// ---- Camera relay ----
// The cam board sits on the robot-master AP (192.168.4.2), which the website can't reach.
// This relays it on the master's home-WiFi IP: http://<master-ip>:81/stream (also /capture, /status).
// The cam can only stream to one viewer, so a new /stream request replaces the old viewer.
// Runs in its own task so MQTT keeps working.
//
// A connection only counts as a viewer once it has sent a full HTTP request. Browsers open
// spare "preconnect" sockets and ask for /favicon.ico; those used to kill the live stream,
// so the page froze until you refreshed.
const IPAddress camIP(192, 168, 4, 2);
const uint16_t camPort = 80;
WiFiServer camRelayServer(81);

const int CAM_MAX_PENDING = 4;
const unsigned long CAM_REQUEST_TIMEOUT_MS = 3000;  // socket sent no request this long -> drop it
const unsigned long CAM_NO_DATA_MS = 5000;          // camera silent this long -> close
const unsigned long CAM_WRITE_TIMEOUT_MS = 3000;    // viewer can't take data this long -> close

struct PendingViewer {
    WiFiClient client;
    String head;
    unsigned long since = 0;
    bool used = false;
};

void camSendSimple(WiFiClient& c, const char* status, const char* body) {
    c.printf("HTTP/1.1 %s\r\nContent-Type: text/plain\r\nAccess-Control-Allow-Origin: *\r\n"
             "Cache-Control: no-store\r\nConnection: close\r\nContent-Length: %u\r\n\r\n%s",
             status, (unsigned)strlen(body), body);
    c.flush();
    c.stop();
}

// Reads whatever request bytes have arrived. True once the header is complete.
bool camReadHead(PendingViewer& p) {
    while (p.client.available() && p.head.length() < 1024) {
        p.head += (char)p.client.read();
        if (p.head.endsWith("\r\n\r\n") || p.head.endsWith("\n\n")) return true;
    }
    return p.head.length() >= 1024;  // oversized header: use what we have
}

// "GET /stream?_=123 HTTP/1.1" -> "/stream?_=123" ("" if not a GET)
String camRequestPath(const String& head) {
    if (!head.startsWith("GET ")) return "";
    int end = head.indexOf(' ', 4);
    return end > 4 ? head.substring(4, end) : "";
}

// ESP32 WiFiClient::write can send only part of the buffer when the viewer is slow.
// Dropping the rest corrupts the MJPEG stream, so keep going until it's all sent.
bool camWriteAll(WiFiClient& c, const uint8_t* data, size_t len) {
    size_t sent = 0;
    unsigned long lastProgress = millis();
    while (sent < len) {
        if (!c.connected()) return false;
        size_t w = c.write(data + sent, len - sent);
        if (w > 0) {
            sent += w;
            lastProgress = millis();
        } else if (millis() - lastProgress > CAM_WRITE_TIMEOUT_MS) {
            return false;
        } else {
            vTaskDelay(pdMS_TO_TICKS(2));
        }
    }
    return true;
}

// Opens the camera for a viewer that asked for `path`. Returns false if the camera can't be reached.
bool openCamForViewer(WiFiClient& viewer, WiFiClient& cam, const String& path) {
    if (!cam.connect(camIP, camPort, 3000)) {
        camSendSimple(viewer, "503 Service Unavailable", "Camera not connected");
        Serial.println("[CAM RELAY] Camera not reachable (is the cam on robot-master WiFi?)");
        return false;
    }

    cam.setNoDelay(true);
    viewer.setNoDelay(true);
    cam.print("GET " + path + " HTTP/1.1\r\nHost: 192.168.4.2\r\nConnection: close\r\n\r\n");
    Serial.println("[CAM RELAY] Viewer connected: " + path);
    return true;
}

void camRelayTask(void*) {
    static uint8_t buf[4096];
    static PendingViewer pending[CAM_MAX_PENDING];
    camRelayServer.begin();

    WiFiClient viewer;
    WiFiClient cam;
    bool streaming = false;
    unsigned long lastDataMs = 0;

    for (;;) {
        // 1) Park new connections until they send a request. Don't touch the live stream yet.
        WiFiClient next = camRelayServer.accept();
        if (next) {
            int slot = 0;
            for (int i = 0; i < CAM_MAX_PENDING; i++) {
                if (!pending[i].used) { slot = i; break; }
                if (pending[i].since < pending[slot].since) slot = i;  // all full: reuse oldest
            }
            if (pending[slot].used) pending[slot].client.stop();
            pending[slot].client = next;
            pending[slot].head = "";
            pending[slot].since = millis();
            pending[slot].used = true;
        }

        // 2) Handle parked connections that have sent their request.
        for (int i = 0; i < CAM_MAX_PENDING; i++) {
            PendingViewer& p = pending[i];
            if (!p.used) continue;

            if (!camReadHead(p)) {
                if (!p.client.connected() || millis() - p.since > CAM_REQUEST_TIMEOUT_MS) {
                    p.client.stop();  // spare/idle socket: drop it, live stream untouched
                    p.used = false;
                }
                continue;
            }

            p.used = false;
            String path = camRequestPath(p.head);
            p.head = "";
            int q = path.indexOf('?');
            String base = q < 0 ? path : path.substring(0, q);

            if (path.isEmpty()) {
                camSendSimple(p.client, "405 Method Not Allowed", "GET only");
            } else if (base == "/favicon.ico") {
                camSendSimple(p.client, "404 Not Found", "");
            } else if (streaming && base != "/stream") {
                // The cam board can't answer anything else while it is streaming.
                camSendSimple(p.client, "503 Service Unavailable", "Camera is busy streaming");
            } else {
                if (streaming) {
                    cam.stop();
                    viewer.stop();
                    Serial.println("[CAM RELAY] Old viewer replaced");
                }
                viewer = p.client;
                cam = WiFiClient();
                streaming = openCamForViewer(viewer, cam, path);
                lastDataMs = millis();
            }
            p.client = WiFiClient();
        }

        if (!streaming) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }

        // 3) Pipe camera -> viewer, every byte (a dropped chunk corrupts the picture).
        int n = cam.read(buf, sizeof(buf));
        if (n > 0) {
            if (!camWriteAll(viewer, buf, n)) streaming = false;  // viewer gone or stuck
            lastDataMs = millis();
        } else {
            vTaskDelay(pdMS_TO_TICKS(1));
        }

        bool camDone = !cam.connected() && cam.available() == 0;
        bool noData = millis() - lastDataMs > CAM_NO_DATA_MS;
        if (!streaming || !viewer.connected() || camDone || noData) {
            cam.stop();
            viewer.stop();
            streaming = false;
            Serial.println(noData ? "[CAM RELAY] Camera sent nothing for 5s, closed"
                         : camDone ? "[CAM RELAY] Camera closed the stream"
                                   : "[CAM RELAY] Viewer disconnected");
        }
    }
}

void startCamRelay() {
    WiFi.setSleep(false);  // WiFi power save adds big delays to streaming
    xTaskCreatePinnedToCore(camRelayTask, "camRelay", 8192, nullptr, 1, nullptr, 0);
    Serial.print("[CAM RELAY] Stream at http://");
    Serial.print(WiFi.localIP());
    Serial.println(":81/stream");
}

// ---- Load cell (HX711) ----
// Median of the last 5 raw samples (kills single bad reads), then light smoothing.
const int MEDIAN_N = 5;
long rawBuf[MEDIAN_N];
int rawCount = 0;
int rawIdx = 0;
float weightFiltered = 0;
bool weightStarted = false;

long medianRaw() {
    long tmp[MEDIAN_N];
    for (int i = 0; i < rawCount; i++) tmp[i] = rawBuf[i];
    std::sort(tmp, tmp + rawCount);
    return tmp[rawCount / 2];
}

void resetWeightFilter() {
    rawCount = 0;
    rawIdx = 0;
    weightStarted = false;
    weightFiltered = 0;
    weight = 0;
}

void updateWeight() {
    if (!scale.is_ready()) return;   // non-blocking: HX711 has ~10 new samples/s

    rawBuf[rawIdx] = scale.read();
    rawIdx = (rawIdx + 1) % MEDIAN_N;
    if (rawCount < MEDIAN_N) rawCount++;

    float w = (medianRaw() - scale.get_offset()) / scale.get_scale();
    if (!weightStarted) {
        weightFiltered = w;          // start from the real value, not 0
        weightStarted = true;
    } else {
        weightFiltered = weightFiltered * 0.7f + w * 0.3f;
    }
    weight = fabsf(weightFiltered) < WEIGHT_DEADBAND_G ? 0.0f : weightFiltered;
}

// Serial Monitor commands:
//   t        -> re-zero (sensor EMPTY)
//   c500     -> calibrate with a known 500 g weight on the sensor (saved to flash)
void handleScaleSerial() {
    if (!Serial.available()) return;
    String cmd = Serial.readStringUntil('\n');
    cmd.trim();
    if (cmd.length() == 0) return;

    char c = tolower(cmd[0]);
    if (c == 't') {
        scale.tare(20);
        prefs.putLong("empty", scale.get_offset());   // remembered for the boot check
        resetWeightFilter();
        Serial.println("[SCALE] Re-zeroed (saved as empty)");
    } else if (c == 'c') {
        float known = cmd.substring(1).toFloat();
        if (known <= 0) {
            Serial.println("[SCALE] Usage: c<grams>, e.g. c500 (put the weight on first)");
            return;
        }
        long raw = scale.read_average(20);
        float factor = (raw - scale.get_offset()) / known;
        if (fabsf(factor) < 0.001f) {
            Serial.println("[SCALE] Calibration failed: no change from zero. Is the weight on?");
            return;
        }
        scale.set_scale(factor);
        prefs.putFloat("factor", factor);
        resetWeightFilter();
        Serial.printf("[SCALE] Calibrated. New factor: %.4f (saved)\n", factor);
    }
}

// ---- Battery (INA219) ----
// Li-ion cell voltage -> % (approx, at light load)
int cellVoltageToPercent(float v) {
    static const float volts[] = {3.20f, 3.50f, 3.61f, 3.69f, 3.73f, 3.77f, 3.80f, 3.84f, 3.87f, 3.95f, 4.02f, 4.11f, 4.20f};
    static const int   pct[]   = {0,     3,     5,     10,    20,    30,    40,    50,    60,    70,    80,    90,    100};
    const int n = sizeof(volts) / sizeof(volts[0]);
    if (v <= volts[0]) return 0;
    if (v >= volts[n - 1]) return 100;
    for (int i = 1; i < n; i++) {
        if (v < volts[i]) {
            float t = (v - volts[i - 1]) / (volts[i] - volts[i - 1]);
            return (int)roundf(pct[i - 1] + t * (pct[i] - pct[i - 1]));
        }
    }
    return 100;
}

void updateBattery() {
    if (!batteryOk) return;
    // battery voltage = bus voltage (VIN- to GND) + drop across the shunt
    float v = ina219.getBusVoltage_V() + ina219.getShuntVoltage_mV() / 1000.0f;
    batteryVoltage = batteryVoltage <= 0 ? v : batteryVoltage * 0.9f + v * 0.1f;  // smooth motor dips

    if (millis() - lastBatteryPub > 5000) {
        lastBatteryPub = millis();
        int percent = cellVoltageToPercent(batteryVoltage / BATTERY_CELLS);
        Serial.printf("[BATTERY] %.2f V, %.1f mA, %d%%\n", batteryVoltage, ina219.getCurrent_mA(), percent);
        mqttClient.publish(BATTERY_TOPIC, String(percent).c_str(), true);
    }
}

void setup() {
    Serial.begin(115200);
    
    // this func use for intialize the wifi access point.
    wifiApSetup();
    // this func use for intialize wifi connection with wifi credential.
    wifiConnectSetup(); 
    server.begin();   // start TCP server for the secondary board (once)
    startCamRelay();  // relay the cam board stream on port 81
    
    wifiClient.setInsecure();   // TLS without checking the certificate
    mqttClient.setServer(mqtt_server, mqttPort);
    mqttClient.setCallback(callback);
    mqttClient.setSocketTimeout(15);

    // INA219 battery monitor (I2C: SDA=21, SCL=22). If it's missing, keep running without battery data.
    batteryOk = ina219.begin();
    if (!batteryOk) {
        Serial.println("หา INA219 ไม่เจอ (battery will not be published)");
    }

    scale.begin(DOUT_PIN, SCK_PIN);

    prefs.begin("scale", false);
    float factor = prefs.getFloat("factor", DEFAULT_SCALE_FACTOR);  // saved by the 'c' command
    scale.set_scale(factor);
    Serial.printf("[SCALE] Calibration factor: %.4f\n", factor);

    // Boot zero: check if something was left on the load cell while the board was off.
    // Compare the current reading with the last known EMPTY zero saved in flash.
    delay(500);          // let the HX711 settle after power-up
    long bootRaw = scale.read_average(20);
    if (prefs.isKey("empty")) {
        long savedEmpty = prefs.getLong("empty");
        float loadOnBoot = (bootRaw - savedEmpty) / factor;
        if (fabsf(loadOnBoot) > BOOT_LOAD_THRESHOLD_G) {
            // something is on it -> keep the saved empty zero so its weight still counts
            scale.set_offset(savedEmpty);
            Serial.printf("[SCALE] WARNING: about %.1f g already on the load cell at boot. Using saved empty zero.\n", loadOnBoot);
        } else {
            // empty -> fresh zero (removes small drift) and remember it
            scale.set_offset(bootRaw);
            prefs.putLong("empty", bootRaw);
            Serial.println("[SCALE] Load cell empty at boot. Zeroed.");
        }
    } else {
        // first run ever: nothing to compare with, assume empty
        scale.set_offset(bootRaw);
        prefs.putLong("empty", bootRaw);
        Serial.println("[SCALE] First run: zeroed (make sure it was EMPTY, else type 't' when empty).");
    }
    Serial.println("[SCALE] Serial cmds: 't' = re-zero (empty), 'c<grams>' = calibrate, e.g. c500");
}


void loop() {
    wifiAPServer(client);

    if (!mqttClient.connected()) reconnect();
    mqttClient.loop();

    updateWeight();
    handleScaleSerial();
    updateBattery();

    if (millis() - lastWeightPub > 1000) {
        lastWeightPub = millis();
        Serial.printf("[SCALE] Weight: %.2f g\n", weight);
        mqttClient.publish("fertbot/robot1/sensor/total-fluffy/1", String(weight, 1).c_str(), true);
    }
    // check this status befor controll everything
    if (deviceStatus) {
            
    }
}  