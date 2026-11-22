#include <Arduino.h>
#include <WiFi.h>
#include <ESPAsyncWebServer.h>
#include <LittleFS.h>
#include "servoController/servo.h"
#include <Adafruit_PWMServoDriver.h>
#include <Wire.h>

const char* ap_ssid = "robot-master";
const char* ap_pass = "12345678";
const uint16_t port = 8080;

const char* wifiSSID = "Han";
const char* wifiPassword = "12345678";

bool deviceStatus = false;

IPAddress local_ip(192, 168, 4, 1);
IPAddress gateway(192, 168, 4, 1);
IPAddress subnet(255, 255, 255, 0);

WiFiServer server(port);
WiFiClient wifiClient;
AsyncWebServer webServer(80);

Adafruit_PWMServoDriver pwm = Adafruit_PWMServoDriver();

#define SERVO_MIN  150     // Pulse น้อยสุด กำหนด 150 จาก 4096
#define SERVO_MAX  1000    // Pulse มากสุด กำหนด 1000 จาก 4096

void wifiApSetup() {
    WiFi.mode(WIFI_AP);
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

void wifiAPServer() {
    WiFiClient client = server.available();
    if (client) {
        Serial.println("\nClient Connected");

        while (client.connected()) {
            if (client.available()) {
                String data = client.readStringUntil('\n');
                if (data.length() > 0) {
                    Serial.println("Received: " + data);
                }
            }
            delay(10);
        }

        client.stop();
        Serial.println("Client Disconnected.");
    }

    server.begin();
}

// void wifiConnect() {
//     if (wifiClient.connected()) {
//         Serial.println("Connecting to wifi server...");
//         if (wifiClient.available()) {
//             Serial.println("Wifi Connected!");
//         }
//     } else {
//         Serial.println("Falied to connect wifi, retrying in 2 secs.");
//         delay(2000);
//         return;
//     }
// }

void webServerRuner() {
    webServer.on("/api/status", HTTP_GET, [](AsyncWebServerRequest *request) {
        request->send(200, "application/json", "{\"status\":\"online\"}");
    });

    webServer.serveStatic("/", LittleFS, "/").setDefaultFile("index.html");

    webServer.onNotFound([](AsyncWebServerRequest *request) {
        if (request->method() == HTTP_OPTIONS) {
            request->send(200);
            return;
        }
        if (LittleFS.exists("/index.html")) {
            request->send(LittleFS, "/index.html", "text/html");
        } else {
            request->send(404, "text/plain", "index.html missing from LittleFS");
        }
    });

    webServer.begin();
}

void setup() {
    Serial.begin(115200);

    // if (!LittleFS.begin(true)) {
    //     Serial.println("Failed to mount LittleFS");
    //     return;
    // }
    
    // this func use for intialize the wifi access point.
    wifiApSetup();
    // this func use for intialize wifi connection with wifi credential.
    wifiConnectSetup();
    // webServerRuner();

    // servoPWMSetup(pwm);
    pwm.begin();
    pwm.setPWMFreq(60);     // กำหนด Frequency = 60 Hz (เซอร์โวส่วนใหญ่จะทำงานที่ 50-60 Hz)
}


void setServoAngle(
    Adafruit_PWMServoDriver &pwm,
    uint8_t channel,
    int angle
) {
    angle = constrain(angle, 0, 180);

    int pulse = map(
        angle,
        0,
        180,
        SERVO_MIN,
        SERVO_MAX
    );

    pwm.setPWM(channel, 0, pulse);
}

void loop() {
    wifiAPServer();
    // wifiConnect();

    // Servo channel 0
    setServoAngle(pwm, 0, 0);    // 0 degrees
    delay(3000);

    setServoAngle(pwm, 0, 45);   // 90 degrees
    delay(3000);

    setServoAngle(pwm, 0, 90);   // 90 degrees
    delay(3000);

    setServoAngle(pwm, 0, 120);  // 180 degrees
    delay(3000);

    // check this status befor controll everything
    if (deviceStatus) {
            
    }
}