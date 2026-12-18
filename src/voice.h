#pragma once
// Microphone (ES8311 codec on Cardputer ADV) + Groq Whisper transcription.
#include <Arduino.h>
#include <Wire.h>
#include <WiFiClientSecure.h>
#include <functional>
#include <driver/i2s.h>
#include "certs.h"

namespace voice {

static const int SAMPLE_RATE = 16000;
static const size_t MAX_SAMPLES = SAMPLE_RATE * 6;       // recording kept in RAM (no SD card)
static const size_t MAX_SD_SAMPLES = SAMPLE_RATE * 30;   // recording written to the SD card
static const uint8_t ES8311_ADDR = 0x18;

static void codecWrite(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(ES8311_ADDR);
  Wire.write(reg);
  Wire.write(val);
  Wire.endTransmission();
}

static void codecInit() {
  // M5Unified's ADV microphone + speaker register setup combined (ADC and DAC clocks on),
  // with +24 dB microphone PGA gain.
  static const uint8_t regs[][2] = {
      {0x00, 0x80}, {0x01, 0xBF}, {0x02, 0x18}, {0x0D, 0x01}, {0x0E, 0x02}, {0x12, 0x00},
      {0x13, 0x10}, {0x14, 0x18}, {0x17, 0xBF}, {0x1C, 0x6A}, {0x32, 0xBF}, {0x37, 0x08},
  };
  for (auto &r : regs) codecWrite(r[0], r[1]);
}

// Microphone and speaker share BCLK/WS, so I2S0 is reinstalled in RX or TX mode as needed.
static bool startRx() {
  i2s_driver_uninstall(I2S_NUM_0);
  i2s_config_t cfg = {};
  cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX);
  cfg.sample_rate = SAMPLE_RATE;
  cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  cfg.channel_format = I2S_CHANNEL_FMT_ONLY_RIGHT;
  cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  cfg.dma_buf_count = 8;  // 128 ms of slack while a write to the SD card takes its time
  cfg.dma_buf_len = 256;
  if (i2s_driver_install(I2S_NUM_0, &cfg, 0, nullptr) != ESP_OK) return false;

  i2s_pin_config_t pins = {};
  pins.mck_io_num = I2S_PIN_NO_CHANGE;
  pins.bck_io_num = 41;
  pins.ws_io_num = 43;
  pins.data_out_num = I2S_PIN_NO_CHANGE;
  pins.data_in_num = 46;
  if (i2s_set_pin(I2S_NUM_0, &pins) != ESP_OK) return false;

  // The codec only arms its capture path when SYSTEM(0x0D) is written while the I2S clock runs.
  for (int i = 0; i < 3; i++) {
    delay(30);
    codecWrite(0x0D, 0x01);
  }
  return true;
}

static bool startTx(int rate) {
  i2s_driver_uninstall(I2S_NUM_0);
  i2s_config_t cfg = {};
  cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX);
  cfg.sample_rate = rate;
  cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  cfg.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
  cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  cfg.dma_buf_count = 8;
  cfg.dma_buf_len = 256;
  cfg.tx_desc_auto_clear = true;
  if (i2s_driver_install(I2S_NUM_0, &cfg, 0, nullptr) != ESP_OK) return false;

  i2s_pin_config_t pins = {};
  pins.mck_io_num = I2S_PIN_NO_CHANGE;
  pins.bck_io_num = 41;
  pins.ws_io_num = 43;
  pins.data_out_num = 42;
  pins.data_in_num = I2S_PIN_NO_CHANGE;
  return i2s_set_pin(I2S_NUM_0, &pins) == ESP_OK;
}

// volume 0..10; 8 = 0 dB, 4 dB per step.
static void setVolume(int v) { codecWrite(0x32, v <= 0 ? 0x00 : 0x7F + v * 8); }

// Wire must already be running on the internal bus (SDA 8, SCL 9).
static bool begin() {
  codecInit();
  return startRx();
}

static uint8_t linearToUlaw(int16_t pcm) {
  const int BIAS = 0x84, CLIP = 32635;
  int sign = (pcm >> 8) & 0x80;
  int s = sign ? -(int)pcm : pcm;
  if (s > CLIP) s = CLIP;
  s += BIAS;
  int exponent = 7;
  for (int mask = 0x4000; (s & mask) == 0 && exponent > 0; mask >>= 1) exponent--;
  int mantissa = (s >> (exponent + 3)) & 0x0F;
  return ~(sign | (exponent << 4) | mantissa);
}

static void flush() {
  int16_t tmp[256];
  size_t got;
  while (i2s_read(I2S_NUM_0, tmp, sizeof(tmp), &got, 0) == ESP_OK && got > 0) {
  }
}

// Reads one block into dst (mu-law). Returns samples written; peak gets the max |sample|.
static size_t readBlock(uint8_t *dst, size_t room, int &peak) {
  int16_t tmp[256];
  size_t want = min(room, (size_t)256);
  size_t got = 0;
  i2s_read(I2S_NUM_0, tmp, want * 2, &got, 100);
  size_t n = got / 2;
  for (size_t i = 0; i < n; i++) {
    int v = tmp[i];
    if (abs(v) > peak) peak = abs(v);
    dst[i] = linearToUlaw((int16_t)v);
  }
  return n;
}

static void wavHeader(uint8_t *h, uint32_t dataLen) {
  auto u32 = [&](int o, uint32_t v) { h[o] = v; h[o + 1] = v >> 8; h[o + 2] = v >> 16; h[o + 3] = v >> 24; };
  auto u16 = [&](int o, uint16_t v) { h[o] = v; h[o + 1] = v >> 8; };
  memcpy(h, "RIFF", 4);
  u32(4, 36 + dataLen);
  memcpy(h + 8, "WAVEfmt ", 8);
  u32(16, 16);
  u16(20, 7);  // mu-law
  u16(22, 1);
  u32(24, SAMPLE_RATE);
  u32(28, SAMPLE_RATE);
  u16(32, 1);
  u16(34, 8);
  memcpy(h + 36, "data", 4);
  u32(40, dataLen);
}

// Fills dst with the next part of the recording (at most room bytes); returns the bytes given.
typedef std::function<size_t(uint8_t *dst, size_t room)> Source;

// Sends the recording (len mu-law bytes from src) to Groq Whisper. Returns transcript, or "!" + error message.
static String transcribe(Source src, size_t len, const String &apiKey) {
  WiFiClientSecure c;
  c.setCACert(ROOT_CA);
  // WiFiClientSecure::setTimeout only covers connect; reads use the Stream timeout.
  ((Stream &)c).setTimeout(30000);
  if (!c.connect("api.groq.com", 443)) return "!no connection to Groq";

  const String b = "cardputerBoundary7MA4YWxk";
  String head = "--" + b + "\r\nContent-Disposition: form-data; name=\"model\"\r\n\r\nwhisper-large-v3-turbo\r\n" +
                "--" + b + "\r\nContent-Disposition: form-data; name=\"response_format\"\r\n\r\ntext\r\n" +
                "--" + b + "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"voice.wav\"\r\n" +
                "Content-Type: audio/wav\r\n\r\n";
  String tail = "\r\n--" + b + "--\r\n";
  uint8_t wav[44];
  wavHeader(wav, len);
  size_t total = head.length() + sizeof(wav) + len + tail.length();

  // HTTP/1.0 so the reply is not chunked and simply ends when the server closes.
  c.print("POST /openai/v1/audio/transcriptions HTTP/1.0\r\nHost: api.groq.com\r\nAuthorization: Bearer " + apiKey +
          "\r\nContent-Type: multipart/form-data; boundary=" + b + "\r\nContent-Length: " + String(total) + "\r\n\r\n");
  c.print(head);
  c.write(wav, sizeof(wav));
  const size_t CHUNK = 2048;
  uint8_t *chunk = (uint8_t *)malloc(CHUNK);  // not on the stack: TLS needs it
  if (!chunk) {
    c.stop();
    return "!not enough memory to send";
  }
  const char *err = nullptr;
  for (size_t off = 0; off < len && !err;) {
    size_t n = src(chunk, min(CHUNK, len - off));
    if (!n) err = "!the recording cannot be read";
    else if (c.write(chunk, n) != n) err = "!the connection to Groq broke";
    off += n;
  }
  free(chunk);
  if (err) {
    c.stop();
    return err;
  }
  c.print(tail);

  String status = c.readStringUntil('\n');
  int code = status.length() > 12 ? status.substring(9, 12).toInt() : 0;
  while (c.connected() || c.available()) {
    String h = c.readStringUntil('\n');
    if (h == "\r" || h.isEmpty()) break;
  }
  String body;
  uint32_t t0 = millis();
  while ((c.connected() || c.available()) && millis() - t0 < 20000) {
    while (c.available()) {
      int ch = c.read();
      if (ch >= 0) body += (char)ch;
    }
    delay(5);
  }
  c.stop();
  body.trim();
  if (code != 200) {
    int i = body.indexOf("\"message\":\"");
    if (i >= 0) body = body.substring(i + 11, body.indexOf('"', i + 11));
    return "!Groq " + String(code) + ": " + body.substring(0, 120);
  }
  return body;
}

static String transcribe(const uint8_t *audio, size_t len, const String &apiKey) {
  size_t pos = 0;
  return transcribe(
      [&](uint8_t *dst, size_t room) {
        memcpy(dst, audio + pos, room);
        pos += room;
        return room;
      },
      len, apiKey);
}

}  // namespace voice
