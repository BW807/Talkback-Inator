#include "Hardware.h"

HardwareManager::HardwareManager(
    int I2S_MIC_SCK,
    int I2S_MIC_WS,
    int I2S_MIC_SD,

    int I2S_SPK_BCK,
    int I2S_SPK_WS,
    int I2S_SPK_DATA,
    int AMP_SD_PIN,
    int LED_PIN,

    int SAMPLE_RATE,
    int SAMPLE_BUFFER_SIZE,
    int RECORD_SECONDS,
    const char* OUTPUT_FILE
)
{
    this->I2S_MIC_SCK = I2S_MIC_SCK;
    this->I2S_MIC_WS  = I2S_MIC_WS;
    this->I2S_MIC_SD  = I2S_MIC_SD;

    this->I2S_SPK_BCK  = I2S_SPK_BCK;
    this->I2S_SPK_WS   = I2S_SPK_WS;
    this->I2S_SPK_DATA = I2S_SPK_DATA;
    this->AMP_SD_PIN   = AMP_SD_PIN;
    this->LED_PIN      = LED_PIN;

    this->SAMPLE_RATE        = SAMPLE_RATE;
    this->SAMPLE_BUFFER_SIZE = SAMPLE_BUFFER_SIZE;
    this->RECORD_SECONDS     = RECORD_SECONDS;
    this->OUTPUT_FILE        = OUTPUT_FILE;
}

void HardwareManager::writeWavHeader(File &f, uint32_t dataSize) {
    uint32_t byteRate   = SAMPLE_RATE * 1 * 2;
    uint16_t blockAlign = 2;
    uint32_t chunkSize  = 36 + dataSize;
    uint32_t subchunk1  = 16;
    uint16_t audioFmt   = 1;
    uint16_t channels   = 1;
    uint32_t sr         = SAMPLE_RATE;
    uint16_t bps        = 16;

    f.write((const uint8_t *)"RIFF", 4);
    f.write((uint8_t *)&chunkSize,  4);
    f.write((const uint8_t *)"WAVE", 4);
    f.write((const uint8_t *)"fmt ", 4);
    f.write((uint8_t *)&subchunk1,  4);
    f.write((uint8_t *)&audioFmt,   2);
    f.write((uint8_t *)&channels,   2);
    f.write((uint8_t *)&sr,         4);
    f.write((uint8_t *)&byteRate,   4);
    f.write((uint8_t *)&blockAlign, 2);
    f.write((uint8_t *)&bps,        2);
    f.write((const uint8_t *)"data", 4);
    f.write((uint8_t *)&dataSize,   4);
}

bool HardwareManager::record(int initdistance, int trigPin, int echoPin) {
    delayMicroseconds(5000);
    if (!(initdistance > 10 && initdistance < 20)) {
        return false;
    }

    // Muting transistor
    pinMode(AMP_SD_PIN, OUTPUT);
    digitalWrite(AMP_SD_PIN, HIGH);
    pinMode(LED_PIN, OUTPUT);
    digitalWrite(LED_PIN, LOW);

    i2s_config_t mic_cfg = {
        .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX),
        .sample_rate = SAMPLE_RATE,
        .bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT,
        .channel_format = I2S_CHANNEL_FMT_ONLY_LEFT,
        .communication_format = I2S_COMM_FORMAT_STAND_I2S,
        .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
        .dma_buf_count = 8,
        .dma_buf_len = 512,
        .use_apll = false,
        .tx_desc_auto_clear = true,
        .fixed_mclk = 0
    };
    i2s_pin_config_t mic_pins = {
        .bck_io_num   = I2S_MIC_SCK,
        .ws_io_num    = I2S_MIC_WS,
        .data_out_num = I2S_PIN_NO_CHANGE,
        .data_in_num  = I2S_MIC_SD
    };

    i2s_driver_install(I2S_NUM_0, &mic_cfg, 0, NULL);
    i2s_set_pin(I2S_NUM_0, &mic_pins);
    i2s_zero_dma_buffer(I2S_NUM_0);

    if (LittleFS.exists(OUTPUT_FILE)) LittleFS.remove(OUTPUT_FILE);

    File f = LittleFS.open(OUTPUT_FILE, FILE_WRITE);
    writeWavHeader(f, 0);

    Serial.println("recording...");

    int32_t raw[SAMPLE_BUFFER_SIZE];
    int16_t pcm[SAMPLE_BUFFER_SIZE];
    float   filtered = 0.0f;

    // change record_seconds for a longer maximum recording file. Default is 10 sec
    uint32_t maxSamples = SAMPLE_RATE * RECORD_SECONDS;
    uint32_t written    = 0;

    unsigned long lastInRange = millis();
    while (written < maxSamples) {
        int distance = readDistance(trigPin, echoPin);
        digitalWrite(LED_PIN, HIGH);
        if (distance > 10 && distance < 20) {
            lastInRange = millis();                 // good reading, restart the timer
        } else if (millis() - lastInRange >= 2000) {
            break;                                  // out of range for 2 seconds, so stop
        }

        size_t bytes_read = 0;
        i2s_read(I2S_NUM_0, raw, sizeof(raw), &bytes_read, pdMS_TO_TICKS(50));

        int n = bytes_read / sizeof(int32_t);
        for (int i = 0; i < n; i++) {
            int16_t s = (int16_t)(raw[i] >> 16);
            filtered  = 0.25f * filtered + 0.75f * s;
            pcm[i]    = (int16_t)filtered;
        }

        uint32_t toWrite = min((uint32_t)n, maxSamples - written);
        f.write((uint8_t *)pcm, toWrite * sizeof(int16_t));
        written += toWrite;
    }
    digitalWrite(LED_PIN, LOW);

    uint32_t dataSize = written * sizeof(int16_t);
    f.seek(4);
    uint32_t chunkSize = 36 + dataSize;
    f.write((uint8_t *)&chunkSize, 4);

    f.seek(40);
    f.write((uint8_t *)&dataSize, 4);
    f.close();

    i2s_driver_uninstall(I2S_NUM_0);

    float actualSeconds = (float)written / SAMPLE_RATE;
    Serial.printf("Recorded %u samples (%.2f seconds) → %s\n", written, actualSeconds, OUTPUT_FILE);
    return true;
}

bool HardwareManager::sendAndPlayDirect(const char* serverUrl) {
    if (WiFi.status() != WL_CONNECTED) {
        //If this is where you are seeing errors, ensure you filled out
        //the wifi information in talkbackinator.ino
        Serial.println("Wi-Fi not connected!");
        return false;
    }

    File inFile = LittleFS.open(OUTPUT_FILE, "r");
    if (!inFile) {
        Serial.println("Failed to open local recording for upload");
        return false;
    }

    size_t fileSize = inFile.size();
    inFile.seek(0);
    
    Serial.printf("Uploading %d bytes directly from flash...\n", fileSize);


    HTTPClient http;
    http.begin(serverUrl);
    http.setTimeout(30000);
    http.addHeader("Content-Type", "audio/wav");


    int httpCode = http.sendRequest("POST", &inFile, fileSize);
    inFile.close();

    if (httpCode != 200) {
        Serial.printf("HTTP POST failed with status code: %d\n", httpCode);
        http.end();
        return false;
    }

    Serial.println("Streaming AI response directly to speaker...");
    WiFiClient *stream = http.getStreamPtr();

    uint8_t header[44];
    int headerRead = 0;
    while (headerRead < 44 && (http.connected() || stream->available())) {
        if (stream->available()) {
            int r = stream->readBytes(header + headerRead, 44 - headerRead);
            headerRead += r;
        }
    }

    if (headerRead < 44) {
        Serial.println("Failed to read WAV header from stream");
        http.end();
        return false;
    }

    uint32_t responseSampleRate = header[24] | (header[25] << 8) | (header[26] << 16) | (header[27] << 24);
    Serial.printf("Detected AI voice sample rate: %u Hz\n", responseSampleRate);

    i2s_driver_uninstall(I2S_NUM_1);

    i2s_config_t spk_cfg = {
        .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX),
        .sample_rate = responseSampleRate,
        .bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT,
        .channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT,
        .communication_format = I2S_COMM_FORMAT_I2S,
        .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
        .dma_buf_count = 8,
        .dma_buf_len = 1024,
        .use_apll = false,
        .tx_desc_auto_clear = true,
        .fixed_mclk = 0
    };
    i2s_pin_config_t spk_pins = {
        .bck_io_num   = I2S_SPK_BCK,
        .ws_io_num    = I2S_SPK_WS,
        .data_out_num = I2S_SPK_DATA,
        .data_in_num  = I2S_PIN_NO_CHANGE
    };

    i2s_driver_install(I2S_NUM_1, &spk_cfg, 0, NULL);
    i2s_set_pin(I2S_NUM_1, &spk_pins);

    pinMode(AMP_SD_PIN, OUTPUT);
    digitalWrite(AMP_SD_PIN, LOW);

    uint8_t buf[512];
    int16_t stereoBuf[512];
    size_t bytes_written = 0;
    float volume = 2.0f;

    while (http.connected() && (stream->available() || stream->connected())) {
        if (stream->available()) {
            int n = stream->readBytes(buf, sizeof(buf));
            int monoCount = n / 2;
            int16_t* samples = (int16_t*)buf;

            for (int i = 0; i < monoCount; i++) {
                int32_t amplified = (int32_t)(samples[i] * volume);
                if (amplified > 32767) amplified = 32767;
                else if (amplified < -32768) amplified = -32768;

                int16_t s = (int16_t)amplified;
                stereoBuf[2*i]     = s;
                stereoBuf[2*i + 1] = s;
            }

            i2s_write(I2S_NUM_1, stereoBuf, monoCount * 2 * sizeof(int16_t), &bytes_written, portMAX_DELAY);
        }
    }

    digitalWrite(AMP_SD_PIN, HIGH);
    i2s_driver_uninstall(I2S_NUM_1);
    http.end();
    Serial.println("Playback complete!");
    return true;
}

float HardwareManager::readDistance(int trigPin, int echoPin) {
  digitalWrite(trigPin, LOW);   // Set trig pin to low to ensure a clean pulse
  delayMicroseconds(2);         // Delay for 2 microseconds
  digitalWrite(trigPin, HIGH);  // Send a 10 microsecond pulse by setting trig pin to high
  delayMicroseconds(10);
  digitalWrite(trigPin, LOW);  // Set trig pin back to low

  // Measure the pulse width of the echo pin and calculate the distance value
  float distance = pulseIn(echoPin, HIGH, 30000) / 58.00;  // Formula: (340m/s * 1us) / 2
  return distance;
}

/*

---- Below are outdated functions that used to do what the new sendAndPlayDirect function does.
    But while sendAndPlayDirect is a live feed back from the flask script these functions are more generic,
    which may serve useful to someone searching this codebase for their own project.

    This system was retired since the workflow of save everything then upload everything and wait was far too
    long, to the point where users would think the system wasn't working at all. It also limited how long the input could be,
    cutting off users before they could finish talking due to the ESP 32's very small storage space.

//function to send a wav file to the flask script
bool HardwareManager::sendToFlask(const char* serverUrl) {
    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("Wi-Fi not connected!");
        return false;
    }

    File inFile = LittleFS.open(OUTPUT_FILE, "r");
    if (!inFile) {
        Serial.println("Failed to open local WAV file for upload");
        return false;
    }

    size_t fileSize = inFile.size();
    uint8_t *buffer = (uint8_t *)malloc(fileSize);
    if (!buffer) {
        Serial.println("RAM allocation failed for upload buffer");
        inFile.close();
        return false;
    }

    inFile.read(buffer, fileSize);
    inFile.close();

    HTTPClient http;
    http.begin(serverUrl);
    http.addHeader("Content-Type", "audio/wav");
    http.setTimeout(30000); //default 30 seconds before a timeout error

    Serial.println("Uploading audio to Flask...");
    int httpCode = http.POST(buffer, fileSize);
    free(buffer);

    if (httpCode == 200) {
        Serial.println("Response received! Overwriting OUTPUT_FILE with response audio...");

        File outFile = LittleFS.open(OUTPUT_FILE, FILE_WRITE);
        WiFiClient *stream = http.getStreamPtr();

        while (http.connected() && (stream->available() || stream->connected())) {
            if (stream->available()) {
                uint8_t chunk[4096];
                int bytesRead = stream->readBytes(chunk, sizeof(chunk));
                outFile.write(chunk, bytesRead);
            }
        }
        outFile.close();
        http.end();
        Serial.println("Response WAV written to LitteFS successfully!");
        return true;
    } else {
        Serial.printf("HTTP Request failed with status code: %d\n", httpCode);
        http.end();
        return false;
    }
}

//function to play the flashed littlefs wav file
void HardwareManager::playback() {
    File f = LittleFS.open(OUTPUT_FILE, "r");
    if (!f) {
        Serial.println("Failed to open file for playback");
        return;
    }

    uint8_t header[44];
    if (f.read(header, 44) < 44) {
        Serial.println("Invalid WAV header");
        f.close();
        return;
    }

    uint32_t wavSampleRate = header[24] | (header[25] << 8) | (header[26] << 16) | (header[27] << 24);
    Serial.printf("Playing WAV at detected sample rate: %u Hz\n", wavSampleRate);

    i2s_config_t spk_cfg = {
        .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX),
        .sample_rate = wavSampleRate,
        .bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT,
        .channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT,
        .communication_format = I2S_COMM_FORMAT_I2S,
        .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
        .dma_buf_count = 4,
        .dma_buf_len = 1024,
        .use_apll = false,
        .tx_desc_auto_clear = true,
        .fixed_mclk = 0
    };
    i2s_pin_config_t spk_pins = {
        .bck_io_num   = I2S_SPK_BCK,
        .ws_io_num    = I2S_SPK_WS,
        .data_out_num = I2S_SPK_DATA,
        .data_in_num  = I2S_PIN_NO_CHANGE
    };

    i2s_driver_install(I2S_NUM_1, &spk_cfg, 0, NULL);
    i2s_set_pin(I2S_NUM_1, &spk_pins);

    Serial.println("Playing...");
    pinMode(AMP_SD_PIN, OUTPUT);
    digitalWrite(AMP_SD_PIN, LOW);
    
    uint8_t buf[512];
    int16_t stereoBuf[512];
    size_t bytes_written = 0;
    float volume = 2.0f;

    while (f.available()) {
        int n = f.read(buf, sizeof(buf));
        int16_t* samples = (int16_t*)buf;
        int monoCount = n / 2;

        for (int i = 0; i < monoCount; i++) {
            int32_t amplified = (int32_t)(samples[i] * volume);
            if (amplified > 32767) amplified = 32767;
            else if (amplified < -32768) amplified = -32768;

            int16_t s = (int16_t)amplified;
            stereoBuf[2*i]     = s;
            stereoBuf[2*i + 1] = s;
        }

        i2s_write(I2S_NUM_1, stereoBuf, monoCount * 2 * sizeof(int16_t), &bytes_written, portMAX_DELAY);
    }

    digitalWrite(AMP_SD_PIN, HIGH);
    f.close();
    i2s_driver_uninstall(I2S_NUM_1);
    Serial.println("Done.");
}
*/