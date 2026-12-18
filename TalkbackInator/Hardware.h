#ifndef HARDWARE_H
#define HARDWARE_H

#include <driver/i2s.h>
#include <LittleFS.h>
#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>

class HardwareManager {
public:
    //constructor for mic pins
    HardwareManager(
        int I2S_MIC_SCK,
        int I2S_MIC_WS,
        int I2S_MIC_SD,

        int I2S_SPK_BCK,
        int I2S_SPK_WS,
        int I2S_SPK_DATA,
        int AMP_SD_PIN,
        int LED_PIN,

        int TRIG_PIN,
        int ECHO_PIN,

        int SAMPLE_RATE,
        int SAMPLE_BUFFER_SIZE,
        int RECORD_SECONDS,
        const char* OUTPUT_FILE
    );
    void writeWavHeader(File &f, uint32_t dataSize);
    bool record(int initdistance);
    void playback();
    bool sendToFlask(const char* serverUrl);
    bool sendAndPlayDirect(const char* serverUrl);
    float readDistance();
private:
    int I2S_MIC_SCK, I2S_MIC_WS, I2S_MIC_SD;
    int I2S_SPK_BCK, I2S_SPK_WS, I2S_SPK_DATA;
    int  AMP_SD_PIN, LED_PIN, TRIG_PIN, ECHO_PIN;
    int SAMPLE_RATE, SAMPLE_BUFFER_SIZE, RECORD_SECONDS;
    const char* OUTPUT_FILE;
};
#endif