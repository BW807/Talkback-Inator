#include "Hardware.h"

// ---------------------------------------------------------------------------
// HardwareManager constructor arguments, in order:
//
//   I2S_MIC_SCK        26      Microphone bit clock (SCK/BCLK)
//   I2S_MIC_WS         22      Microphone word select (WS/LRCL)
//   I2S_MIC_SD         21      Microphone data in (SD/DOUT)
//
//   I2S_SPK_BCK        27      Speaker amp bit clock (BCK)
//   I2S_SPK_WS         14      Speaker amp word select (LRC/WS)
//   I2S_SPK_DATA       25      Speaker amp data in (DIN)
//   AMP_SD_PIN         32      Amp shutdown. HIGH mutes, LOW enables
//   LED_PIN            23      Status LED, on while recording
//
//   TRIG_PIN            4      Ultrasonic sensor trigger (output, sends the ping)
//   ECHO_PIN           16      Ultrasonic sensor echo (input, reads the return pulse)
//
//   SAMPLE_RATE      16000     Recording sample rate in Hz
//   SAMPLE_BUFFER_SIZE 512     Samples read per I2S DMA block
//   RECORD_SECONDS     10      Maximum recording length in seconds
//   OUTPUT_FILE      "/recording.wav"   File path in LittleFS
// ---------------------------------------------------------------------------
HardwareManager Hardware(
    26, 22, 21,              // mic:     SCK, WS, SD
    27, 14, 25,              // speaker: BCK, WS, DATA
    32, 23,                  // AMP_SD_PIN, LED_PIN
    4, 16,                   // TRIG_PIN, ECHO_PIN
    16000, 512, 10,          // SAMPLE_RATE, SAMPLE_BUFFER_SIZE, RECORD_SECONDS
    "/recording.wav"         // OUTPUT_FILE
);

// Fill these in for your network and server.
const char* WIFI_SSID     = "";
const char* WIFI_PASSWORD = "";
const char* FLASK_URL     = "http://*your ip*:5000/voice-assistant";

void setup() {
    Serial.begin(115200);
    LittleFS.begin(true);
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
    if (!Hardware.record(Hardware.readDistance())) {
        return;
    }

    bool success = Hardware.sendAndPlayDirect(FLASK_URL);
    Serial.println(success ? "Voice pipeline request success." : "Voice pipeline request failed.");
    delay(1000);
}