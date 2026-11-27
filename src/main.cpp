#include <Arduino.h>
#include <WiFi.h>
#include <ESPAsyncWebServer.h>
// #include "servoController/servo.h"
#include <Adafruit_PWMServoDriver.h>
#include <Wire.h>
#include <PubSubClient.h>
#include <WiFiClientSecure.h> 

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

bool deviceStatus = false;

IPAddress local_ip(192, 168, 4, 1);
IPAddress gateway(192, 168, 4, 1);
IPAddress subnet(255, 255, 255, 0);

WiFiServer server(port);
WiFiClientSecure wifiClient; 
PubSubClient mqttClient(wifiClient);
WiFiClient client;   // connection from the secondary board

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

// Adafruit_PWMServoDriver pwm = Adafruit_PWMServoDriver();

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
// One viewer at a time; runs in its own task so MQTT keeps working.
const IPAddress camIP(192, 168, 4, 2);
const uint16_t camPort = 80;
WiFiServer camRelayServer(81);

// Opens the camera for a new viewer. Returns false if the camera can't be reached.
bool openCamForViewer(WiFiClient& viewer, WiFiClient& cam) {
    // first line looks like "GET /stream HTTP/1.1" -> take the path
    viewer.setTimeout(2);
    String requestLine = viewer.readStringUntil('\n');
    String path = "/stream";
    int firstSpace = requestLine.indexOf(' ');
    int secondSpace = requestLine.indexOf(' ', firstSpace + 1);
    if (firstSpace > 0 && secondSpace > firstSpace) {
        path = requestLine.substring(firstSpace + 1, secondSpace);
    }
    // skip the rest of the request headers
    while (viewer.connected()) {
        String line = viewer.readStringUntil('\n');
        if (line.length() <= 1) break;
    }

    if (!cam.connect(camIP, camPort, 3000)) {
        viewer.print("HTTP/1.1 503 Service Unavailable\r\nContent-Type: text/plain\r\nAccess-Control-Allow-Origin: *\r\nConnection: close\r\n\r\nCamera not connected");
        viewer.flush();
        viewer.stop();
        Serial.println("[CAM RELAY] Camera not reachable (is the cam on robot-master WiFi?)");
        return false;
    }

    viewer.setNoDelay(true);
    cam.print("GET " + path + " HTTP/1.1\r\nHost: 192.168.4.2\r\nConnection: close\r\n\r\n");
    Serial.println("[CAM RELAY] Viewer connected: " + path);
    return true;
}

void camRelayTask(void*) {
    static uint8_t buf[8192];
    camRelayServer.begin();

    WiFiClient viewer;
    WiFiClient cam;
    bool streaming = false;
    unsigned long lastDataMs = 0;

    for (;;) {
        // A new viewer always replaces the old one (the camera can only stream to one),
        // so a closed browser tab can never block the relay.
        WiFiClient next = camRelayServer.accept();
        if (next) {
            if (streaming) {
                cam.stop();
                viewer.stop();
                Serial.println("[CAM RELAY] Old viewer replaced");
            }
            viewer = next;
            cam = WiFiClient();
            streaming = openCamForViewer(viewer, cam);
            lastDataMs = millis();
        }

        if (!streaming) {
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }

        // pipe camera -> viewer
        int n = cam.read(buf, sizeof(buf));
        if (n > 0) {
            if (viewer.write(buf, n) == 0) {
                streaming = false;   // viewer is gone
            }
            lastDataMs = millis();
        } else {
            vTaskDelay(pdMS_TO_TICKS(1));
        }

        bool camDone = !cam.connected() && cam.available() == 0;
        bool noData = millis() - lastDataMs > 5000;
        if (!streaming || !viewer.connected() || camDone || noData) {
            cam.stop();
            viewer.stop();
            streaming = false;
            Serial.println(noData ? "[CAM RELAY] Camera sent nothing for 5s, closed"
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

    // servoPWMSetup(pwm);
}


void loop() {
    wifiAPServer(client);

    if (!mqttClient.connected()) reconnect();
    mqttClient.loop();

    // setServoAngle(pwm, 0, 0);    // 0 degrees
    // delay();

    // check this status befor controll everything
    if (deviceStatus) {
            
    }
}