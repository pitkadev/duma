// SPDX-License-Identifier: LGPL-3.0-only
// The Microsoft voice client here follows edge-tts (https://github.com/rany2/edge-tts, LGPLv3):
// the same requests, headers and token. See LICENSES/LGPL-3.0.txt.
#pragma once
// Text-to-speech: Microsoft Edge's online read-aloud voices (neural, MP3), with Google Translate's
// voice as the fallback, decoded with minimp3 and played on the ES8311 speaker.
#include <Arduino.h>
#include <WiFiClientSecure.h>
#define MINIMP3_ONLY_MP3
#define MINIMP3_NO_SIMD
#define MINIMP3_IMPLEMENTATION
#include "minimp3.h"
#include "certs.h"
#include "voice.h"
#include "edgetoken.h"
#include <time.h>

namespace tts {

static const size_t GOOGLE_CHUNK = 180;  // bytes: Google's endpoint rejects long texts
static const size_t EDGE_CHUNK = 1800;   // bytes per request to Microsoft (it takes up to 4 KB)

static String urlEncode(const String &s) {
  static const char *hex = "0123456789ABCDEF";
  String out;
  for (size_t i = 0; i < s.length(); i++) {
    uint8_t c = s[i];
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
      out += (char)c;
    } else {
      out += '%';
      out += hex[c >> 4];
      out += hex[c & 15];
    }
  }
  return out;
}

// Removes markdown symbols that would be read aloud.
static String clean(const String &s) {
  String out;
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '*' || c == '#' || c == '`' || c == '_' || c == '|' || c == '>') continue;
    out += (c == '\n' || c == '\t') ? ' ' : c;
  }
  return out;
}

static std::vector<String> split(const String &text, size_t CHUNK_CHARS) {
  std::vector<String> parts;
  String rest = clean(text);
  rest.trim();
  while (rest.length()) {
    if (rest.length() <= CHUNK_CHARS) {
      parts.push_back(rest);
      break;
    }
    int cut = -1;
    for (int i = CHUNK_CHARS; i > 40; i--) {
      char c = rest[i];
      if ((c == '.' || c == '!' || c == '?' || c == ';' || c == ':') && rest[i + 1] == ' ') {
        cut = i + 1;
        break;
      }
    }
    if (cut < 0) cut = rest.lastIndexOf(' ', CHUNK_CHARS);
    if (cut <= 0) cut = CHUNK_CHARS;
    while (cut > 0 && (((uint8_t)rest[cut]) & 0xC0) == 0x80) cut--;  // keep UTF-8 intact
    parts.push_back(rest.substring(0, cut));
    rest = rest.substring(cut);
    rest.trim();
  }
  return parts;
}

static bool hasCyrillic(const String &s) {
  for (size_t i = 0; i < s.length(); i++) {
    uint8_t c = s[i];
    if (c == 0xD0 || c == 0xD1) return true;
  }
  return false;
}

static mp3dec_t dec;
static uint8_t inbuf[4096];
static int16_t pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];
static int16_t stereo[MINIMP3_MAX_SAMPLES_PER_FRAME * 2];
static uint32_t played;

// ---- WSOLA time stretch: faster speech without raising the pitch.
static int speedPct = 100;
static const int WN = 512, HS = WN / 2, SEEK = 96;
static int16_t ibuf[4096];
static int ilen, ipos, prevStart;
static int32_t tail[HS];
static int16_t obuf[HS * 2];

static void out(const int16_t *mono, int n) {
  for (int i = 0; i < n; i++) stereo[2 * i] = stereo[2 * i + 1] = mono[i];
  size_t written;
  i2s_write(I2S_NUM_0, stereo, n * 4, &written, portMAX_DELAY);
  played += n;
}

static void stretchReset() {
  ilen = ipos = 0;
  prevStart = -1;
  memset(tail, 0, sizeof(tail));
}

static void stretchFeed(const int16_t *x, int n) {
  if (speedPct <= 100) {
    out(x, n);
    return;
  }
  memcpy(ibuf + ilen, x, n * 2);
  ilen += n;
  const int ha = HS * speedPct / 100;
  while (ipos + SEEK + WN <= ilen) {
    int best = 0;
    if (prevStart >= 0) {
      // Pick the window start whose overlap best matches the natural continuation of the last one.
      const int16_t *ref = ibuf + prevStart + HS;
      int32_t bestCorr = INT32_MIN;
      for (int k = -SEEK; k <= SEEK; k += 2) {
        if (ipos + k < 0) continue;
        const int16_t *cand = ibuf + ipos + k;
        int32_t corr = 0;
        for (int j = 0; j < HS; j += 4) corr += ((int32_t)ref[j] * cand[j]) >> 8;
        if (corr > bestCorr) { bestCorr = corr; best = k; }
      }
    }
    int start = ipos + best;
    for (int j = 0; j < HS; j++) {
      obuf[j] = (tail[j] + (int32_t)ibuf[start + j] * j / HS);
      tail[j] = (int32_t)ibuf[start + HS + j] * (HS - j) / HS;
    }
    out(obuf, HS);
    prevStart = start;
    ipos += ha;
  }
  int drop = min(prevStart < 0 ? ipos : prevStart, ipos - SEEK);
  if (drop > 0) {
    memmove(ibuf, ibuf + drop, (ilen - drop) * 2);
    ilen -= drop;
    ipos -= drop;
    if (prevStart >= 0) prevStart -= drop;
  }
}

static void stretchFlush() {
  if (speedPct <= 100 || prevStart < 0) return;
  for (int j = 0; j < HS; j++) obuf[j] = tail[j];
  out(obuf, HS);
}

// ---- Sources of MP3 data. Each returns bytes copied into dst, 0 if nothing has arrived yet,
// -1 at the end of the stream.

// Google Translate's voice: plain HTTPS GET, the MP3 is the response body.
static bool googleOpen(WiFiClientSecure &c, const String &text) {
  c.setCACert(ROOT_CA);
  ((Stream &)c).setTimeout(10000);
  if (!c.connect("translate.google.com", 443)) {
    Serial.println("[tts] google: connect failed");
    return false;
  }
  c.print("GET /translate_tts?ie=UTF-8&client=tw-ob&tl=" + String(hasCyrillic(text) ? "ru" : "en") +
          "&q=" + urlEncode(text) + " HTTP/1.0\r\nHost: translate.google.com\r\nUser-Agent: Mozilla/5.0\r\n\r\n");
  String status = c.readStringUntil('\n');
  if (status.indexOf(" 200") < 0) {
    Serial.println("[tts] google: " + status);
    c.stop();
    return false;
  }
  while (c.connected() || c.available()) {
    String h = c.readStringUntil('\n');
    if (h == "\r" || h.isEmpty()) break;
  }
  return true;
}

static int googleRead(WiFiClientSecure &c, uint8_t *dst, size_t room) {
  if (c.available()) {
    int n = c.read(dst, room);
    return n > 0 ? n : 0;
  }
  return c.connected() ? 0 : -1;
}

// Microsoft Edge's read-aloud neural voices over a WebSocket (protocol of edge-tts 7.4.2).
namespace edge {

static const char *HOST = "speech.platform.bing.com";
static const char *UA =
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/143.0.0.0 "
    "Safari/537.36 Edg/143.0.0.0";
static int64_t clockSkew = 0;  // server time - our time, learned from a refused handshake

static String hexId() {
  char b[33];
  for (int i = 0; i < 4; i++) snprintf(b + 8 * i, 9, "%08X", (unsigned)esp_random());
  return b;
}

static String xmlEscape(const String &s) {
  String o;
  o.reserve(s.length() + 16);
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '&') o += "&amp;";
    else if (c == '<') o += "&lt;";
    else if (c == '>') o += "&gt;";
    else if (c == '"') o += "&quot;";
    else if (c == '\'') o += "&apos;";
    else if ((uint8_t)c < 32) o += ' ';
    else o += c;
  }
  return o;
}

static String jsDate(time_t t) {
  char b[80];
  struct tm tm;
  gmtime_r(&t, &tm);
  strftime(b, sizeof b, "%a %b %d %Y %H:%M:%S GMT+0000 (Coordinated Universal Time)", &tm);
  return b;
}

// "Fri, 18 Dec 2026 12:39:28 GMT" -> unix time, 0 if it does not parse.
static time_t parseHttpDate(const String &d) {
  static const char *MON = "JanFebMarAprMayJunJulAugSepOctNovDec";
  char mon[4] = {0};
  int day, year, hh, mm, ss;
  if (sscanf(d.c_str(), "%*[^,], %d %3s %d %d:%d:%d", &day, mon, &year, &hh, &mm, &ss) != 6) return 0;
  const char *p = strstr(MON, mon);
  if (!p) return 0;
  int m = (p - MON) / 3;  // days from civil (Howard Hinnant)
  int y = year - (m < 2);
  int era = y / 400, yoe = y - era * 400, mp = (m + 9) % 12;
  int doy = (153 * mp + 2) / 5 + day - 1;
  int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  int64_t days = (int64_t)era * 146097 + doe - 719468;
  return (time_t)(days * 86400 + hh * 3600 + mm * 60 + ss);
}

static bool sendText(WiFiClientSecure &c, const String &msg) {
  size_t n = msg.length();
  uint8_t h[8];
  size_t hl = 0;
  h[hl++] = 0x81;
  if (n < 126) {
    h[hl++] = 0x80 | n;
  } else {
    h[hl++] = 0x80 | 126;
    h[hl++] = n >> 8;
    h[hl++] = n & 255;
  }
  uint32_t mask = esp_random();
  uint8_t m[4] = {(uint8_t)mask, (uint8_t)(mask >> 8), (uint8_t)(mask >> 16), (uint8_t)(mask >> 24)};
  memcpy(h + hl, m, 4);
  hl += 4;
  if (c.write(h, hl) != hl) return false;
  uint8_t buf[256];
  for (size_t off = 0; off < n;) {
    size_t k = min(sizeof buf, n - off);
    for (size_t i = 0; i < k; i++) buf[i] = (uint8_t)msg[off + i] ^ m[(off + i) & 3];
    if (c.write(buf, k) != k) return false;
    off += k;
  }
  return true;
}

// Reads exactly n bytes (or fails after a pause of 10 s).
static bool readExact(WiFiClientSecure &c, uint8_t *dst, size_t n) {
  uint32_t last = millis();
  while (n) {
    int k = c.available() ? c.read(dst, n) : 0;
    if (k > 0) {
      dst += k;
      n -= k;
      last = millis();
    } else {
      if (!c.connected() || millis() - last > 10000) return false;
      delay(1);
    }
  }
  return true;
}

// The WebSocket handshake. Returns the HTTP status (101 = open), 0 if there is no connection.
static int handshake(WiFiClientSecure &c, String &serverDate) {
  c.setCACert(EDGE_CA);
  ((Stream &)c).setTimeout(10000);
  if (!c.connect(HOST, 443)) return 0;
  char tok[96];
  edgetoken::make((uint64_t)(time(nullptr) + clockSkew), tok);
  uint8_t key[16];
  for (int i = 0; i < 16; i += 4) {
    uint32_t r = esp_random();
    memcpy(key + i, &r, 4);
  }
  static const char *B64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  String k64;
  for (int i = 0; i < 16; i += 3) {
    uint32_t v = key[i] << 16 | (i + 1 < 16 ? key[i + 1] << 8 : 0) | (i + 2 < 16 ? key[i + 2] : 0);
    k64 += B64[(v >> 18) & 63];
    k64 += B64[(v >> 12) & 63];
    k64 += i + 1 < 16 ? B64[(v >> 6) & 63] : '=';
    k64 += i + 2 < 16 ? B64[v & 63] : '=';
  }
  c.print(String("GET /consumer/speech/synthesize/readaloud/edge/v1?TrustedClientToken=") + edgetoken::CLIENT_TOKEN +
          "&ConnectionId=" + hexId() + "&Sec-MS-GEC=" + tok + "&Sec-MS-GEC-Version=2-143.0.3650.75 HTTP/1.1\r\n" +
          "Host: " + HOST + "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: " + k64 +
          "\r\nSec-WebSocket-Version: 13\r\nOrigin: chrome-extension://jdiccldimpdaibmpdkjnbmckianbfold\r\n"
          "Pragma: no-cache\r\nCache-Control: no-cache\r\nAccept-Language: en-US,en;q=0.9\r\nUser-Agent: " +
          UA + "\r\nCookie: muid=" + hexId() + ";\r\n\r\n");
  String status = c.readStringUntil('\n');
  int code = status.length() > 12 ? status.substring(9, 12).toInt() : 0;
  while (c.connected() || c.available()) {
    String h = c.readStringUntil('\n');
    if (h == "\r" || h.isEmpty()) break;
    if (h.startsWith("Date:") || h.startsWith("date:")) serverDate = h.substring(5);
  }
  return code;
}

// Opens the connection and asks for the text; voice e.g. "ru-RU-SvetlanaNeural", rate in % (0 = normal).
static bool open(WiFiClientSecure &c, const String &text, const String &voice, int rate) {
  String date;
  int code = handshake(c, date);
  if (code != 101 && code != 0 && date.length()) {
    // Most likely our clock is off and the token was refused: take the server's time and retry.
    time_t server = parseHttpDate(date);
    c.stop();
    if (server) {
      clockSkew = (int64_t)server - (int64_t)time(nullptr);
      Serial.printf("[tts] edge: HTTP %d, clock skew %lld s, retrying\n", code, (long long)clockSkew);
      code = handshake(c, date);
    }
  }
  if (code != 101) {
    Serial.printf("[tts] edge: handshake %d\n", code);
    c.stop();
    return false;
  }
  String now = jsDate(time(nullptr) + clockSkew);
  String lang = voice.substring(0, 5);
  int dash = voice.indexOf('-', 3);
  String name = "Microsoft Server Speech Text to Speech Voice (" + lang + ", " + voice.substring(dash + 1) + ")";
  bool ok = sendText(c, "X-Timestamp:" + now +
                            "\r\nContent-Type:application/json; charset=utf-8\r\nPath:speech.config\r\n\r\n"
                            "{\"context\":{\"synthesis\":{\"audio\":{\"metadataoptions\":{"
                            "\"sentenceBoundaryEnabled\":\"true\",\"wordBoundaryEnabled\":\"false\"},"
                            "\"outputFormat\":\"audio-24khz-48kbitrate-mono-mp3\"}}}}\r\n") &&
            sendText(c, "X-RequestId:" + hexId() + "\r\nContent-Type:application/ssml+xml\r\nX-Timestamp:" + now +
                            "Z\r\nPath:ssml\r\n\r\n<speak version='1.0' xmlns='http://www.w3.org/2001/10/synthesis' "
                            "xml:lang='en-US'><voice name='" + name + "'><prosody pitch='+0Hz' rate='" +
                            (rate >= 0 ? "+" : "") + String(rate) + "%' volume='+0%'>" + xmlEscape(text) +
                            "</prosody></voice></speak>");
  if (!ok) c.stop();
  return ok;
}

// Frame reader: hands out the MP3 bytes of the "audio" messages until "turn.end".
struct Reader {
  size_t remain = 0;  // payload bytes left in the current frame
  bool audio = false;  // the current frame carries audio
  bool lastBinary = false;
  bool done = false;
};

static int read(WiFiClientSecure &c, Reader &r, uint8_t *dst, size_t room) {
  if (r.done) return -1;
  if (r.remain && r.audio) {
    if (!c.available()) return c.connected() ? 0 : -1;
    int n = c.read(dst, min(room, r.remain));
    if (n <= 0) return 0;
    r.remain -= n;
    return n;
  }
  if (r.remain) {  // the rest of a frame we do not need
    uint8_t skip[128];
    while (r.remain) {
      size_t k = min(sizeof skip, r.remain);
      if (!readExact(c, skip, k)) return -1;
      r.remain -= k;
    }
  }
  if (c.available() < 2) {
    if (!c.connected()) Serial.printf("[tts] edge: connection gone at %lu\n", millis());
    return c.connected() ? 0 : -1;
  }
  uint8_t h[2];
  if (!readExact(c, h, 2)) return -1;
  uint8_t op = h[0] & 15;
  uint64_t n = h[1] & 127;
  if (n == 126) {
    uint8_t e[2];
    if (!readExact(c, e, 2)) return -1;
    n = e[0] << 8 | e[1];
  } else if (n == 127) {
    uint8_t e[8];
    if (!readExact(c, e, 8)) return -1;
    n = 0;
    for (int i = 0; i < 8; i++) n = n << 8 | e[i];
  }
  r.audio = false;
  r.remain = (size_t)n;
  if (op == 1 || (op == 0 && !r.lastBinary)) {  // text: look for the end of the turn
    r.lastBinary = false;
    char t[256];
    size_t k = min(sizeof t - 1, r.remain);
    if (!readExact(c, (uint8_t *)t, k)) return -1;
    t[k] = 0;
    r.remain -= k;
    if (strstr(t, "Path:turn.end")) r.done = true;
  } else if (op == 2) {  // binary: 2-byte header length, headers, then audio
    r.lastBinary = true;
    uint8_t hl2[2];
    if (r.remain < 2 || !readExact(c, hl2, 2)) return -1;
    size_t hl = hl2[0] << 8 | hl2[1];
    r.remain -= 2;
    if (hl > r.remain) return -1;
    char hd[256];
    size_t k = min(sizeof hd - 1, hl);
    if (!readExact(c, (uint8_t *)hd, k)) return -1;
    hd[k] = 0;
    for (size_t left = hl - k; left;) {  // over-long headers
      uint8_t skip[64];
      size_t j = min(sizeof skip, left);
      if (!readExact(c, skip, j)) return -1;
      left -= j;
    }
    r.remain -= hl;
    r.audio = strstr(hd, "Path:audio") != nullptr;
  } else if (op == 0) {  // continuation of a binary message: raw audio
    r.audio = true;
  } else if (op == 8) {  // close
    Serial.printf("[tts] edge: closed (%u bytes)\n", (unsigned)r.remain);
    r.done = true;
    return -1;
  } else if (op == 9) {  // ping: answer with a pong carrying the same data
    uint8_t p[125];
    size_t k = min(sizeof p, r.remain);
    if (!readExact(c, p, k)) return -1;
    r.remain -= k;
    uint8_t f[6] = {0x8A, (uint8_t)(0x80 | k), 0, 0, 0, 0};  // zero mask
    c.write(f, 6);
    c.write(p, k);
  }
  return 0;
}

}  // namespace edge

// Plays one chunk with the given voice (empty: Google). Returns false if stopped by the user or on error;
// failed (if given) tells an error from a stop.
template <typename StopFn>
static bool speakChunk(const String &text, const String &voice, int rate, StopFn shouldStop, int &txRate,
                       bool *failed = nullptr) {
  WiFiClientSecure c;
  edge::Reader er;
  bool isEdge = voice.length() > 0;
  if (failed) *failed = true;
  uint32_t t0 = millis();
  if (isEdge ? !edge::open(c, text, voice, rate) : !googleOpen(c, text)) return false;
  uint32_t tOpen = millis();
  auto src = [&](uint8_t *dst, size_t room) -> int {
    return isEdge ? edge::read(c, er, dst, room) : googleRead(c, dst, room);
  };

  mp3dec_init(&dec);
  stretchReset();
  size_t have = 0;
  bool ok = true, ended = false, any = false;
  uint32_t lastData = millis();
  while (true) {
    while (have < sizeof(inbuf) && !ended) {
      int n = src(inbuf + have, sizeof(inbuf) - have);
      if (n < 0) ended = true;
      if (n <= 0) break;
      have += n;
      lastData = millis();
    }
    if (have < 2048 && !ended) {
      if (millis() - lastData > 10000) {
        Serial.printf("[tts] no data for 10 s at %lu\n", millis());
        break;
      }
      if (shouldStop()) { ok = false; break; }
      delay(2);
      continue;
    }
    if (have == 0) break;

    mp3dec_frame_info_t info;
    int samples = mp3dec_decode_frame(&dec, inbuf, have, pcm, &info);
    if (info.frame_bytes == 0) {
      if (ended) break;
      continue;
    }
    memmove(inbuf, inbuf + info.frame_bytes, have - info.frame_bytes);
    have -= info.frame_bytes;
    if (samples <= 0) continue;
    if (!any) Serial.printf("[tts] %s: connected in %lu ms, first sound after %lu ms\n", isEdge ? "edge" : "google",
                            tOpen - t0, millis() - t0);
    any = true;

    if (txRate != info.hz) {
      voice::startTx(info.hz);
      txRate = info.hz;
    }
    if (info.channels == 2)
      for (int i = 0; i < samples; i++) pcm[i] = pcm[2 * i];
    stretchFeed(pcm, samples);
    if (shouldStop()) { ok = false; break; }
  }
  c.stop();
  if (ok) stretchFlush();
  if (failed) *failed = ok && !any;
  if (!any) Serial.println("[tts] no audio");
  return ok && any;
}

// The voices to choose from: Microsoft's multilingual neural voices (they read most languages,
// Russian and English included), and Google as the plain fallback.
enum Voice : uint8_t { V_AVA, V_ANDREW, V_EMMA, V_BRIAN, V_GOOGLE, V_COUNT };
static const char *voiceName(int v) {
  static const char *N[V_COUNT] = {"Ava", "Andrew", "Emma", "Brian", "Google"};
  return N[(unsigned)v % V_COUNT];
}
static String edgeVoice(int v, bool cyr) {
  (void)cyr;
  static const char *E[V_COUNT] = {"en-US-AvaMultilingualNeural", "en-US-AndrewMultilingualNeural",
                                   "en-US-EmmaMultilingualNeural", "en-US-BrianMultilingualNeural", ""};
  return E[(unsigned)v % V_COUNT];
}

// Speaks the whole text; any key press (checked by shouldStop) interrupts. speed: 100..200 %.
// If Microsoft does not answer, the rest is read by Google.
template <typename StopFn>
static void speak(const String &text, int v, int speed, StopFn shouldStop) {
  int txRate = 0;
  played = 0;
  bool google = v == V_GOOGLE;
  for (auto &part : split(text, google ? GOOGLE_CHUNK : EDGE_CHUNK)) {
    if (!google) {
      speedPct = 100;  // Microsoft speeds up the voice itself, more cleanly
      // Microsoft now and then drops the connection before any sound: try again before giving up.
      bool failed = false, spoke = false;
      for (int attempt = 0; attempt < 3 && !spoke; attempt++) {
        if (attempt) delay(300);
        spoke = speakChunk(part, edgeVoice(v, hasCyrillic(part)), speed - 100, shouldStop, txRate, &failed);
        if (!spoke && !failed) goto done;  // stopped by the user
      }
      if (spoke) continue;
      Serial.println("[tts] Microsoft failed, falling back to Google");
      google = true;
      for (auto &g : split(part, GOOGLE_CHUNK)) {
        speedPct = speed;
        if (!speakChunk(g, "", 0, shouldStop, txRate)) goto done;
      }
      continue;
    }
    speedPct = speed;
    if (!speakChunk(part, "", 0, shouldStop, txRate)) break;
  }
done:
  if (txRate) {
    i2s_zero_dma_buffer(I2S_NUM_0);
    delay(50);
  }
  voice::startRx();
  Serial.print("[tts] played ");
  Serial.println(played);
}

}  // namespace tts
