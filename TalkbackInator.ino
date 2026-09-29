#include "Hardware.h"

//Adjust pins to your liking here, see hardware.h to know which pin matchs your own microphone/amp setup.
const int buttonPin = 23;
HardwareManager Hardware(26,22,21,27,14,25,32,16000,512,10,"/recording.wav");

//Left blank for users to provide
const char* WIFI_SSID     = "your ssid";
const char* WIFI_PASSWORD = "your password";
const char* FLASK_URL    = "http://*your ip*:5000/voice-assistant";

void setup() {
    Serial.begin(115200);
    LittleFS.begin(true);
    pinMode(buttonPin, INPUT_PULLUP);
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
    if (digitalRead(buttonPin) == LOW) {
        
        Hardware.record(buttonPin);

        bool success = Hardware.sendAndPlayDirect(FLASK_URL);

        if (!success) {
            Serial.println("Voice pipeline request failed.");
        }

        delay(1000);
    }
}