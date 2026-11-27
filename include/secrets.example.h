#pragma once
// Wi-Fi and MQTT credentials. This file is git-ignored; copy secrets.example.h to start.
// MQTT must be the same broker as the backend's MQTT_URL / MQTT_USERNAME / MQTT_PASSWORD.

#define WIFI_SSID      "<your-2.4GHz-wifi>"
#define WIFI_PASSWORD  "<wifi-password>"

#define MQTT_HOST      "<host>.cloudamqp.com"
#define MQTT_PORT      8883   // 8883 = TLS (CloudAMQP), 1883 = plain
#define MQTT_USER      "<vhost>:<user>"
#define MQTT_PASS      "<password>"
