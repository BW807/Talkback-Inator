#include "Hardware.h"

//Adjust pins to your liking here, see hardware.h to know which pin matchs your own microphone/amp setup.
const int trigPin = 4;
const int echoPin = 16;
HardwareManager Hardware(26,22,21,27,14,25,32,23,16000,512,10,"/recording.wav");

//Left blank for users to provide
const char* WIFI_SSID     = "";
const char* WIFI_PASSWORD = "";
const char* FLASK_URL    = "http://*ur ip*:5000/voice-assistant";

void setup() {
    Serial.begin(115200);
    LittleFS.begin(true);
    pinMode(echoPin, INPUT);               // Set echo pin as input
    pinMode(trigPin, OUTPUT);              // Set trig pin as output
    unsigned long startTime = millis();
    delay(500);

    Serial.print("Connecting to Wi-Fi: ");
    Serial.println(WIFI_SSID);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

    while (WiFi.status() != WL_CONNECTED) {
        delay(500);
        Serial.print(".");
    }
    Serial.println("\nWi-Fi Connected!");
    Serial.print("ESP32 IP Address: ");
    Serial.println(WiFi.localIP());
}

void loop() {
    int initdistance = Hardware.readDistance(trigPin,echoPin);
    //distance in cm
        if (!Hardware.record(initdistance, trigPin, echoPin)) {
            return;
        }

        bool success = Hardware.sendAndPlayDirect(FLASK_URL);

        if (!success) {
            Serial.println("Voice pipeline request failed.");
        }
        else {
            Serial.println("Voice pipeline request success.");
        }

        delay(1000); 
}