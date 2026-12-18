// Duma: a chat with AI models on the M5Stack Cardputer ADV, with voice in and out.
//
// Messages are bubbles; answers appear while they are written; long chats scroll (Fn + arrows,
// held: repeats; Fn+, / Fn+/ by pages). The chat is kept on the SD card (/duma/chat.txt).
// The model is any OpenAI-compatible chat API (presets: Groq, OpenAI, OpenRouter, Featherless,
// or your own URL). Voice input goes through Groq Whisper (voice.h, recorded to the SD card);
// answers are read aloud by Microsoft's neural voices with Google as the fallback (tts.h).
// Tab opens the menu (settings and actions). Keys and Wi-Fi are set from a phone (setup.h),
// from /duma/duma.json on the SD card, or typed in the menu: nothing secret is built in.
#define LGFX_USE_V1
#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <LovyanGFX.hpp>
#include <Preferences.h>
#include <SD.h>
#include <SPI.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <Wire.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <esp_sleep.h>

#include <algorithm>
#include <vector>

#include "certs.h"
#include "font_chat.h"
#include "fonts_shop.h"
#include "kit.h"
#include "portal.h"
#include "tts.h"
#include "voice.h"

// minimp3 keeps ~16 KB of scratch data on the stack; the default loop task has only 8 KB.
SET_LOOP_TASK_STACK_SIZE(28 * 1024);

#ifndef DUMA_VERSION
#define DUMA_VERSION "dev"
#endif
static const char *VERSION = DUMA_VERSION;
static const char *DIR = "/duma";
static const char *CHAT_FILE = "/duma/chat.txt";
static const char *IMPORT_FILE = "/duma/duma.json";  // settings to take over at start (then deleted)
static const char *NVS_NS = "duma";

// Chat APIs to choose from. Any OpenAI-compatible endpoint works through "Custom".
struct Provider {
  const char *name, *url, *model;
  const char *keys;    // where to get a key
  const char *models;  // suggestions for the setup page, comma separated
};
static const Provider PROVIDERS[] = {
    {"Groq", "https://api.groq.com/openai/v1/chat/completions", "openai/gpt-oss-120b", "https://console.groq.com/keys",
     "openai/gpt-oss-120b,openai/gpt-oss-20b,qwen/qwen3.8-27b"},
    {"OpenAI", "https://api.openai.com/v1/chat/completions", "gpt-4.1-mini", "https://platform.openai.com/api-keys",
     "gpt-4.1-mini,gpt-4.1,gpt-4.1-nano,gpt-4o-mini"},
    {"OpenRouter", "https://openrouter.ai/api/v1/chat/completions", "openai/gpt-4.1-mini", "https://openrouter.ai/keys",
     "openai/gpt-4.1-mini,google/gemini-2.5-flash,deepseek/deepseek-chat,meta-llama/llama-3.3-70b-instruct"},
    {"Featherless", "https://api.featherless.ai/v1/chat/completions", "deepseek-ai/DeepSeek-V4-Flash",
     "https://featherless.ai/account/api-keys", "deepseek-ai/DeepSeek-V4-Flash"},
    {"Custom", "", "", "", ""},
};
static const int PROVIDER_COUNT = sizeof PROVIDERS / sizeof PROVIDERS[0];
static const int P_GROQ = 0, P_OPENROUTER = 2, P_FEATHERLESS = 3, P_CUSTOM = PROVIDER_COUNT - 1;
static const char *DEFAULT_SYSTEM =
    "You are an assistant on a tiny M5Stack Cardputer ADV (240x135 screen). Answer briefly, in plain "
    "text, no markdown, no tables. Reply in the user's language.";

using namespace kit;

// ---------------------------------------------------------------- display

class LGFX : public lgfx::LGFX_Device {
  lgfx::Panel_ST7789 _panel;
  lgfx::Bus_SPI _bus;
  lgfx::Light_PWM _light;

 public:
  LGFX() {
    auto b = _bus.config();
    b.spi_host = SPI3_HOST;
    b.spi_mode = 0;
    b.freq_write = 40000000;
    b.pin_sclk = 36;
    b.pin_mosi = 35;
    b.pin_miso = -1;
    b.pin_dc = 34;
    _bus.config(b);
    _panel.setBus(&_bus);

    auto p = _panel.config();
    p.pin_cs = 37;
    p.pin_rst = 33;
    p.memory_width = 240;
    p.memory_height = 320;
    p.panel_width = 135;
    p.panel_height = 240;
    p.offset_x = 52;
    p.offset_y = 40;
    p.invert = true;
    p.readable = false;
    _panel.config(p);

    auto l = _light.config();
    l.pin_bl = 38;
    l.freq = 256;
    l.pwm_channel = 7;
    _light.config(l);
    _panel.setLight(&_light);

    setPanel(&_panel);
  }
};

// ---------------------------------------------------------------- keyboard (TCA8418 on Cardputer ADV)

#define KEY_BACKSPACE 0x08
#define KEY_TAB 0x09
#define KEY_ENTER 0x0d
#define KEY_FN 0xff
#define KEY_SHIFT 0x81
#define KEY_CTRL 0x80
#define KEY_ALT 0x82
#define KEY_OPT 0x01
#define KEY_TAB_HOLD 0x83  // Tab held down (a short press gives KEY_TAB on release)

static const uint8_t KEYMAP[4][14][2] = {
    {{'`', '~'}, {'1', '!'}, {'2', '@'}, {'3', '#'}, {'4', '$'}, {'5', '%'}, {'6', '^'},
     {'7', '&'}, {'8', '*'}, {'9', '('}, {'0', ')'}, {'-', '_'}, {'=', '+'}, {KEY_BACKSPACE, KEY_BACKSPACE}},
    {{KEY_TAB, KEY_TAB}, {'q', 'Q'}, {'w', 'W'}, {'e', 'E'}, {'r', 'R'}, {'t', 'T'}, {'y', 'Y'},
     {'u', 'U'}, {'i', 'I'}, {'o', 'O'}, {'p', 'P'}, {'[', '{'}, {']', '}'}, {'\\', '|'}},
    {{KEY_FN, KEY_FN}, {KEY_SHIFT, KEY_SHIFT}, {'a', 'A'}, {'s', 'S'}, {'d', 'D'}, {'f', 'F'}, {'g', 'G'},
     {'h', 'H'}, {'j', 'J'}, {'k', 'K'}, {'l', 'L'}, {';', ':'}, {'\'', '"'}, {KEY_ENTER, KEY_ENTER}},
    {{KEY_CTRL, KEY_CTRL}, {KEY_OPT, KEY_OPT}, {KEY_ALT, KEY_ALT}, {'z', 'Z'}, {'x', 'X'}, {'c', 'C'}, {'v', 'V'},
     {'b', 'B'}, {'n', 'N'}, {'m', 'M'}, {',', '<'}, {'.', '>'}, {'/', '?'}, {' ', ' '}}};

struct KeyEvent {
  uint8_t code;  // printable char or KEY_* code
  bool fn;
};

class Keyboard {
  static const uint8_t ADDR = 0x34;
  bool shift = false;
  uint8_t held = 0, heldCode = 0;
  bool heldFn = false;
  uint32_t heldSince = 0, lastRepeat = 0;
  bool tabDown = false, tabHeld = false, tabFn = false;
  uint32_t tabSince = 0;
  static const uint32_t TAB_HOLD_MS = 400;

  void wr(uint8_t reg, uint8_t v) {
    Wire.beginTransmission(ADDR);
    Wire.write(reg);
    Wire.write(v);
    Wire.endTransmission();
  }
  uint8_t rd(uint8_t reg) {
    Wire.beginTransmission(ADDR);
    Wire.write(reg);
    Wire.endTransmission(false);
    Wire.requestFrom(ADDR, (uint8_t)1);
    return Wire.available() ? Wire.read() : 0;
  }

 public:
  bool fn = false, opt = false;

  void begin() {
    Wire.begin(8, 9, 400000);
    for (uint8_t r = 0x23; r <= 0x25; r++) wr(r, 0x00);  // GPIO_DIR: inputs
    for (uint8_t r = 0x20; r <= 0x22; r++) wr(r, 0xFF);  // GPI_EM
    for (uint8_t r = 0x26; r <= 0x28; r++) wr(r, 0x00);  // GPIO_INT_LVL
    for (uint8_t r = 0x1A; r <= 0x1C; r++) wr(r, 0xFF);  // GPIO_INT_EN
    wr(0x1D, 0x7F);                                      // 7 rows
    wr(0x1E, 0xFF);                                      // 8 columns
    for (int i = 0; i < 64 && rd(0x04) != 0; i++) {
    }
    wr(0x02, 0x03);
    wr(0x01, rd(0x01) | 0x03);
  }

  // A key that went down. Backspace and Fn + arrows repeat while held.
  bool poll(KeyEvent &ev) {
    while (rd(0x03) & 0x0F) {
      uint8_t raw = rd(0x04);
      if (!raw) break;
      bool down = raw & 0x80;
      uint8_t n = (raw & 0x7F) - 1;
      uint8_t r = n / 10, c = n % 10;
      uint8_t x = r * 2 + (c > 3 ? 1 : 0);
      uint8_t y = c % 4;
      if (x >= 14 || y >= 4) continue;
      uint8_t base = KEYMAP[y][x][0];
      if (base == KEY_FN) { fn = down; continue; }
      if (base == KEY_SHIFT) { shift = down; continue; }
      if (base == KEY_OPT) {
        opt = down;
        if (!down) continue;
        ev.code = KEY_OPT;
        ev.fn = fn;
        wr(0x02, 0x01);
        return true;
      }
      if (base == KEY_TAB) {  // a tap and a hold do different things: decided on release or after a while
        if (down) {
          tabDown = true;
          tabHeld = false;
          tabFn = fn;
          tabSince = millis();
          continue;
        }
        bool tap = tabDown && !tabHeld;
        tabDown = false;
        if (!tap) continue;
        ev.code = KEY_TAB;
        ev.fn = tabFn;
        wr(0x02, 0x01);
        return true;
      }
      if (base == KEY_CTRL || base == KEY_ALT) {
        if (!down) continue;
        ev.code = base;
        ev.fn = fn;
        wr(0x02, 0x01);
        return true;
      }
      if (!down) {
        if (held == base) held = 0;
        continue;
      }
      held = base;
      heldCode = KEYMAP[y][x][shift ? 1 : 0];
      heldFn = fn;
      heldSince = lastRepeat = millis();
      ev.code = heldCode;
      ev.fn = fn;
      wr(0x02, 0x01);
      return true;
    }
    wr(0x02, 0x01);
    if (tabDown && !tabHeld && millis() - tabSince >= TAB_HOLD_MS) {
      tabHeld = true;
      ev.code = KEY_TAB_HOLD;
      ev.fn = tabFn;
      return true;
    }
    bool repeats = held == KEY_BACKSPACE || (heldFn && (held == ';' || held == '.' || held == ',' || held == '/'));
    uint32_t every = held == KEY_BACKSPACE ? 60 : 45;
    if (repeats && millis() - heldSince > 380 && millis() - lastRepeat > every) {
      lastRepeat = millis();
      ev.code = heldCode;
      ev.fn = heldFn;
      return true;
    }
    return false;
  }
};

// ---------------------------------------------------------------- state

struct Net {
  String ssid;
  String pass;
};

// What Enter does with the input line.
enum Mode { CHAT, PICK_NET, ENTER_PASS, ENTER_KEY, ENTER_VOICE_KEY, ENTER_MODEL, ENTER_URL };

struct Config {
  std::vector<Net> nets;
  int provider = P_GROQ;
  String keys[PROVIDER_COUNT];  // an API key per service, so switching back and forth keeps them
  String customUrl;             // the API address of "Custom"
  String model = PROVIDERS[P_GROQ].model;
  String groqKey;  // voice input; with Groq as the chat provider its key is used when this is empty
  String system = DEFAULT_SYSTEM;
  int maxTokens = 600;
  bool speak = true;  // read answers aloud (Fn+V or the menu turns it off)
  int volume = 8;
  int speed = 110;  // percent
  int voice = tts::V_AVA;
  bool russian = false;  // a second keyboard layout: Russian letters on the same keys
  int bright = -1;       // 0..4; -1: take the launcher's
  int accent = -1;       // colour; -1: take the launcher's
} cfg;

static String &apiKey() { return cfg.keys[cfg.provider]; }
static String apiUrl() { return cfg.provider == P_CUSTOM ? cfg.customUrl : String(PROVIDERS[cfg.provider].url); }
// Voice input goes through Groq: its own key, or the chat key when Groq is the chat service too.
static String voiceKey() { return cfg.groqKey.length() ? cfg.groqKey : cfg.keys[P_GROQ]; }
static bool needsSetup() { return cfg.provider == P_CUSTOM ? cfg.customUrl.isEmpty() : apiKey().isEmpty(); }

// What the model sees: the conversation, trimmed to HISTORY_CHAR_LIMIT.
struct Turn {
  bool user;
  String text;
};
static const size_t HISTORY_CHAR_LIMIT = 6000;
std::vector<Turn> history;

// What the screen shows.
enum Role : uint8_t { R_USER, R_AI, R_INFO, R_ERROR };
struct Span {
  uint16_t start, len;  // a wrapped line: bytes of Msg::text
};
struct Msg {
  Role role;
  String text;               // as shown (markdown removed)
  std::vector<Span> lines;   // wrapped
  int width = 0;             // of the widest line
  int y = 0, h = 0;          // place in the chat
  String line(size_t i) const { return text.substring(lines[i].start, lines[i].start + lines[i].len); }
};
static const size_t MAX_MSGS = 50, MAX_CHAT_CHARS = 7000;  // older messages leave the screen
std::vector<Msg> chat;

LGFX lcd;
LGFX_Sprite canvas(&lcd);
Keyboard kbd;
Preferences prefs;
SPIClass sdSPI(FSPI);
std::vector<String> scanned;
String input;
String status;          // busy state in the header: "thinking"
String pendingSsid;
bool ruLayout = false;
bool sdOk = false;
Mode mode = CHAT;
int battery = -1;
uint32_t lastBat = 0;

// ---------------------------------------------------------------- the chat font

static lgfx::PointerWrapper chatData;
static lgfx::VLWfont chatFont;
static const int LH = 16;  // line height of the chat font

static int chatW(const String &s) {
  canvas.setFont(&chatFont);
  return canvas.textWidth(s.c_str());
}

static void chatText(const String &s, int x, int base, Color c) {
  canvas.setFont(&chatFont);
  canvas.setTextColor(c);
  canvas.setTextDatum(lgfx::baseline_left);
  canvas.drawString(s.c_str(), x, base);
}

static int utf8Len(uint8_t c) {
  if (c < 0x80) return 1;
  if ((c >> 5) == 0x6) return 2;
  if ((c >> 4) == 0xE) return 3;
  if ((c >> 3) == 0x1E) return 4;
  return 1;
}

static void utf8PopBack(String &s) {
  int i = s.length() - 1;
  while (i > 0 && (((uint8_t)s[i]) & 0xC0) == 0x80) i--;
  if (i >= 0) s.remove(i);
}

static bool hasGlyph(uint32_t cp) {
  return std::binary_search(CHAT_CHARS, CHAT_CHARS + sizeof CHAT_CHARS / sizeof CHAT_CHARS[0], (uint16_t)(cp > 0xFFFF ? 0 : cp));
}

// The text as the screen shows it: markdown marks out, characters the font lacks replaced.
static String forScreen(const String &in) {
  String out;
  out.reserve(in.length());
  bool lineStart = true;
  for (int i = 0; i < (int)in.length();) {
    uint8_t c = in[i];
    int n = utf8Len(c);
    if (lineStart) {
      // "## Title" -> "Title", "* item" / "- item" -> "• item"
      int j = i;
      while (j < (int)in.length() && in[j] == '#') j++;
      if (j > i && j < (int)in.length() && in[j] == ' ') { i = j + 1; lineStart = false; continue; }
      if ((c == '*' || c == '-') && i + 1 < (int)in.length() && in[i + 1] == ' ') { out += "• "; i += 2; lineStart = false; continue; }
    }
    if (c == '*' || c == '`' || (c == '_' && i + 1 < (int)in.length() && in[i + 1] == '_')) {
      i += (c == '_' ? 2 : 1);
      continue;
    }
    if (c == '\r') { i++; continue; }
    lineStart = c == '\n' || (lineStart && c == ' ');
    if (n == 1) {
      out += (char)(c == '\t' ? ' ' : c);
      i++;
      continue;
    }
    uint32_t cp = n == 2 ? ((c & 0x1F) << 6) | (in[i + 1] & 0x3F)
                 : n == 3 ? ((c & 0x0F) << 12) | ((in[i + 1] & 0x3F) << 6) | (in[i + 2] & 0x3F)
                          : ((c & 0x07) << 18) | ((in[i + 1] & 0x3F) << 12) | ((in[i + 2] & 0x3F) << 6) | (in[i + 3] & 0x3F);
    if (hasGlyph(cp)) out += in.substring(i, i + n);
    // models like narrow and thin spaces and non-breaking hyphens, which the font lacks
    else if ((cp >= 0x2000 && cp <= 0x200A) || cp == 0x202F || cp == 0x205F || cp == 0x3000) out += ' ';
    else if (cp >= 0x2010 && cp <= 0x2012) out += '-';
    else if (cp == 0x2192) out += "->";
    else if (cp == 0x2190) out += "<-";
    else if (cp == 0x2264) out += "<=";
    else if (cp == 0x2265) out += ">=";
    else if (cp == 0x2248) out += "~";
    else if (cp == 0x2713 || cp == 0x2705) out += "+";
    // anything else (emoji, rare symbols) is left out
    i += n;
  }
  return out;
}

// ---------------------------------------------------------------- chat layout

static const int HEAD_H = 19;       // header
static const int INPUT_H = 23;      // input field at the bottom
static const int VIEW_TOP = HEAD_H, VIEW_H = 135 - HEAD_H - INPUT_H;
static const int PAD = 5, GAP = 5;  // inside a bubble, between messages

static int maxWidth(Role r) { return r == R_USER ? W - 44 : r == R_AI ? W - 12 - 2 * PAD : W - 16; }

static void wrapMsg(Msg &m) {
  m.lines.clear();
  m.width = 0;
  int maxW = maxWidth(m.role);
  const String &t = m.text;
  int n = t.length();
  int start = 0;
  while (start <= n) {
    int nl = t.indexOf('\n', start);
    if (nl < 0) nl = n;
    // greedy: the longest run of words from ls that fits
    int ls = start;
    while (true) {
      int end = ls, fitEnd = -1;
      while (end < nl) {
        int sp = t.indexOf(' ', end);
        if (sp < 0 || sp > nl) sp = nl;
        if (chatW(t.substring(ls, sp)) > maxW) break;
        fitEnd = sp;
        end = sp + 1;
      }
      if (fitEnd < 0) {
        if (ls >= nl) {
          m.lines.push_back({(uint16_t)ls, 0});
          break;
        }
        // one word wider than the line: cut it by characters
        int cut = ls;
        while (cut < nl) {
          int c2 = cut + utf8Len((uint8_t)t[cut]);
          if (chatW(t.substring(ls, c2)) > maxW && cut > ls) break;
          cut = c2;
        }
        m.lines.push_back({(uint16_t)ls, (uint16_t)(cut - ls)});
        ls = cut;
        if (ls >= nl) break;
        continue;
      }
      m.lines.push_back({(uint16_t)ls, (uint16_t)(fitEnd - ls)});
      if (fitEnd >= nl) break;
      ls = fitEnd + 1;
    }
    if (nl >= n) break;
    start = nl + 1;
  }
  while (m.lines.size() > 1 && m.lines.back().len == 0) m.lines.pop_back();
  for (size_t i = 0; i < m.lines.size(); i++) m.width = max(m.width, chatW(m.line(i)));
  m.lines.shrink_to_fit();
  bool bubble = m.role == R_USER || m.role == R_AI;
  m.h = m.lines.size() * LH + (bubble ? 2 * PAD - 2 : 0);
}

static int contentH = 0;

static void layout() {
  int y = GAP;
  for (auto &m : chat) {
    m.y = y;
    y += m.h + GAP;
  }
  contentH = y;
}

// Scrolling: scrollY is the content line at the top of the view; follow keeps the end in view.
static float scrollY = 0, scrollTo = 0;
static bool follow = true;
static int anchorMsg = -1;  // a new answer: keep its first line in view once it is taller than the screen

static int maxScroll() { return max(0, contentH - VIEW_H); }

static void keepInView() {
  if (anchorMsg >= 0 && anchorMsg < (int)chat.size()) {
    // follow the answer while it grows, but never past its first line
    int top = max(0, chat[anchorMsg].y - GAP);
    scrollTo = min(maxScroll(), top);
    if (maxScroll() <= top) scrollTo = maxScroll();
    else follow = false;
  } else if (follow) {
    scrollTo = maxScroll();
  }
  scrollTo = constrain(scrollTo, 0.0f, (float)maxScroll());
}

static void scrollBy(int d) {
  anchorMsg = -1;
  scrollTo = constrain(scrollTo + d, 0.0f, (float)maxScroll());
  follow = scrollTo >= maxScroll();
}

static void addMsg(Role role, const String &text) {
  Serial.println(text);
  Msg m;
  m.role = role;
  m.text = role == R_AI ? forScreen(text) : text;
  wrapMsg(m);
  chat.push_back(m);
  size_t chars = 0;
  for (auto &x : chat) chars += x.text.length();
  while (chat.size() > 2 && (chat.size() > MAX_MSGS || chars > MAX_CHAT_CHARS)) {
    chars -= chat.front().text.length();
    chat.erase(chat.begin());
    if (anchorMsg >= 0) anchorMsg--;
  }
  layout();
  if (role == R_USER) {
    follow = true;
    anchorMsg = -1;
  }
  keepInView();
}

// ---------------------------------------------------------------- drawing

static void readBattery() {
  uint32_t mv = 0;
  for (int i = 0; i < 8; i++) mv += analogReadMilliVolts(10);
  mv = mv / 8 * 2;
  battery = (mv < 2500 || mv > 4500) ? -1 : constrain(((int)mv - 3300) * 100 / 850, 0, 100);
}

static String modelShort() {
  int s = cfg.model.lastIndexOf('/');
  return s >= 0 ? cfg.model.substring(s + 1) : cfg.model;
}

static void drawHeader(uint32_t now) {
  canvas.fillRect(0, 0, W, HEAD_H, BG);
  rrect(5, 2, 15, 15, 5, accent());
  text("AI", 12, 14, BG, F_SMALL, CENTER);
  int x = 25;
  if (status.length()) {
    // busy: animated dots after the state
    String s = status;
    int dots = (now / 350) % 4;
    for (int i = 0; i < dots; i++) s += ".";
    text(s.c_str(), x, 14, accent(), F_SMALL);
  } else {
    text(fit(modelShort().c_str(), 120, F_SMALL), x, 14, TEXT3, F_SMALL);
  }
  // right: battery, Wi-Fi, sound
  int rx = W - 5;
  if (battery >= 0) {
    char b[8];
    snprintf(b, sizeof b, "%d%%", battery);
    text(b, rx, 14, battery < 15 ? BAD : TEXT2, F_SMALL, RIGHT);
    rx -= textW(b, F_SMALL) + 4;
  }
  bool on = WiFi.status() == WL_CONNECTED;
  icon(on ? IC_WIFI : IC_WIFI_OFF, rx - 16, 1, on ? TEXT2 : TEXT3);
  rx -= 19;
  if (cfg.speak) icon(IC_VOLUME, rx - 16, 1, TEXT3);
  canvas.drawFastHLine(0, HEAD_H - 1, W, SURFACE);
}

static void drawChat(uint32_t now) {
  canvas.setClipRect(0, VIEW_TOP, W, VIEW_H);
  int sy = (int)lroundf(scrollY);
  bool any = false;
  for (auto &m : chat) {
    int y = VIEW_TOP + m.y - sy;
    if (y + m.h < VIEW_TOP || y > VIEW_TOP + VIEW_H) continue;
    any = true;
    if (m.role == R_USER) {
      int bw = m.width + 2 * PAD + 2, bx = W - 6 - bw;
      rrect(bx, y, bw, m.h, 8, mix(SURFACE, accent(), 0.38f));
      for (size_t i = 0; i < m.lines.size(); i++) chatText(m.line(i), bx + PAD + 1, y + PAD + 9 + i * LH, TEXT);
    } else if (m.role == R_AI) {
      int bw = min(W - 12, m.width + 2 * PAD + 2);
      rrect(6, y, bw, m.h, 8, SURFACE);
      for (size_t i = 0; i < m.lines.size(); i++) {
        int ly = y + PAD + 9 + i * LH;
        if (ly < VIEW_TOP - LH || ly > VIEW_TOP + VIEW_H + LH) continue;
        chatText(m.line(i), 6 + PAD + 1, ly, TEXT);
      }
    } else {
      Color c = m.role == R_ERROR ? BAD : TEXT3;
      for (size_t i = 0; i < m.lines.size(); i++) chatText(m.line(i), 8, y + 11 + i * LH, c);
    }
  }
  canvas.clearClipRect();
  (void)any;
  // scroll bar, and a sign that there is more below
  if (contentH > VIEW_H) {
    scrollbar(W - 3, VIEW_TOP + 2, VIEW_H - 4, scrollY, VIEW_H, contentH);
    if (scrollY < maxScroll() - 2) {
      const char *more = "more  Fn+.";
      int w = textW(more, F_SMALL) + 26;
      int x = W - 8 - w, y = VIEW_TOP + VIEW_H - 19;
      rrect(x, y, w, 17, 8, SURFACE2);
      icon(IC_DOWN, x + 3, y, accent());
      text(more, x + 20, y + 13, TEXT2, F_SMALL);
    }
  }
}

static void drawEmpty() {
  int cy = VIEW_TOP + 5;
  rrect((W - 24) / 2, cy, 24, 24, 7, accent());
  text("AI", W / 2, cy + 17, BG, F_BODY, CENTER);
  text("Ask me anything", W / 2, cy + 42, TEXT, F_TITLE, CENTER);
  text("Hold Opt and speak: voice input", W / 2, cy + 58, TEXT2, F_SMALL, CENTER);
  text(cfg.russian ? "Tab: menu · hold Tab: EN / RU" : "Tab: menu and settings", W / 2, cy + 72, TEXT3, F_SMALL, CENTER);
}

static void drawInput(uint32_t now) {
  int y = 135 - INPUT_H;
  canvas.fillRect(0, y, W, INPUT_H, BG);
  rrect(4, y + 2, W - 8, INPUT_H - 4, 9, SURFACE2);
  // the chip: what the line is for (the keyboard layout while chatting)
  static const char *CHIP[] = {"", "net", "pass", "key", "key", "model", "url"};
  const char *chip = mode != CHAT ? CHIP[mode] : ruLayout ? "RU" : "EN";
  int cw = textW(chip, F_SMALL) + 10;
  rrect(7, y + 5, cw, INPUT_H - 10, 6, mode != CHAT ? WARN : ruLayout ? accent() : OUTLINE);
  text(chip, 7 + cw / 2, y + 15, mode != CHAT ? BG : ruLayout ? BG : TEXT, F_SMALL, CENTER);
  int tx = 7 + cw + 6, room = W - 12 - tx;
  if (input.isEmpty()) {
    static const char *PH[] = {"Ask something…", "network number, Enter", "password, Enter", "API key, Enter",
                               "Groq key, Enter", "model name, Enter", "https://…, Enter"};
    const char *ph = status.length() ? "Esc: stop" : PH[mode];
    text(ph, tx, y + 16, TEXT3, F_BODY);
    if (!status.length() && (now / 500) % 2 == 0) canvas.fillRect(tx - 1, y + 6, 1, 12, accent());
    return;
  }
  String shown = mode == ENTER_PASS ? String() : input;
  if (mode == ENTER_PASS)
    for (size_t i = 0; i < input.length(); i++) shown += "•";
  // show the end of a long input
  while (shown.length() > 1 && chatW(shown) > room - 4) shown.remove(0, utf8Len((uint8_t)shown[0]));
  chatText(shown, tx, y + 16, TEXT);
  if ((now / 500) % 2 == 0) canvas.fillRect(tx + chatW(shown) + 1, y + 6, 1, 12, accent());
}

static uint32_t lastDraw = 0;
static bool moving = false;

// A screenshot at a set time, taken even while Duma is busy listening, answering or speaking
// (!shotin MS on the USB console): the pictures of the README are made so.
static uint32_t shotAt = 0;
static void sendShot();
static void maybeShot() {
  if (shotAt && (int32_t)(millis() - shotAt) >= 0) {
    shotAt = 0;
    sendShot();
  }
}

// The settings list (Tab) and the page of keys; see "menu" below.
enum Page { P_CHAT, P_MENU, P_KEYS, P_SETUP };
static Page page = P_CHAT;
static bool drawMenu(float k);
static void drawKeys();
static void drawSetup(uint32_t now);

static void draw() {
  uint32_t now = millis();
  float dt = now - lastDraw;
  lastDraw = now;
  keepInView();
  float k = 1 - expf(-min(dt, 200.0f) / 45.0f);
  moving = approach(scrollY, scrollTo, k, 0.5f);
  canvas.fillScreen(BG);
  if (page != P_CHAT) {
    if (page == P_MENU) moving |= drawMenu(k);
    else if (page == P_SETUP) drawSetup(now);
    else drawKeys();
    canvas.pushSprite(0, 0);
    return;
  }
  // Nothing said yet: a greeting, and only the last note (Wi-Fi...) at the bottom.
  bool empty = true;
  for (auto &m : chat) empty &= m.role == R_INFO || m.role == R_ERROR;
  if (empty && contentH <= 3 * LH + 2 * GAP) {
    drawEmpty();
    if (!chat.empty()) {
      const Msg &m = chat.back();
      String l = m.lines.empty() ? String() : m.line(0);
      int w = chatW(l);
      chatText(l, (W - w) / 2, VIEW_TOP + VIEW_H - 2, m.role == R_ERROR ? BAD : TEXT3);
    }
  } else {
    drawChat(now);
  }
  drawHeader(now);
  drawInput(now);
  canvas.pushSprite(0, 0);
  maybeShot();
}

static void setStatus(const String &s) {
  status = s;
  draw();
}

// ---------------------------------------------------------------- the chat on the card

static bool startSd() {
  // The LoRa cap shares the card's SPI pins: keep its radio deselected (CS GPIO5).
  pinMode(5, OUTPUT);
  digitalWrite(5, HIGH);
  sdSPI.begin(40, 39, 14, 12);
  return SD.begin(12, sdSPI, 25000000) || SD.begin(12, sdSPI, 4000000);
}

static String escapeLine(const String &s) {
  String o;
  o.reserve(s.length() + 8);
  for (char c : s) {
    if (c == '\\') o += "\\\\";
    else if (c == '\n') o += "\\n";
    else if (c != '\r') o += c;
  }
  return o;
}

static String unescapeLine(const String &s) {
  String o;
  o.reserve(s.length());
  for (int i = 0; i < (int)s.length(); i++) {
    if (s[i] == '\\' && i + 1 < (int)s.length()) {
      o += s[i + 1] == 'n' ? '\n' : s[i + 1];
      i++;
    } else {
      o += s[i];
    }
  }
  return o;
}

static void saveChat() {
  if (!sdOk) return;
  if (!SD.exists(DIR)) SD.mkdir(DIR);
  File f = SD.open("/duma/chat.tmp", FILE_WRITE);
  if (!f) return;
  for (auto &t : history) {
    f.print(t.user ? "U\t" : "A\t");
    f.println(escapeLine(t.text));
  }
  f.close();
  SD.remove(CHAT_FILE);
  SD.rename("/duma/chat.tmp", CHAT_FILE);
}

static void loadChat() {
  if (!sdOk) return;
  File f = SD.open(CHAT_FILE, FILE_READ);
  if (!f) return;
  while (f.available()) {
    String l = f.readStringUntil('\n');
    if (l.endsWith("\r")) l.remove(l.length() - 1);
    if (l.length() < 3 || l[1] != '\t') continue;
    history.push_back({l[0] == 'U', unescapeLine(l.substring(2))});
  }
  f.close();
  for (auto &t : history) addMsg(t.user ? R_USER : R_AI, t.text);
  if (!history.empty()) addMsg(R_INFO, "Your last chat. Tab > New chat starts over");
}

// ---------------------------------------------------------------- config (NVS, or duma.json on the card)

static String lastWifi;  // the network the last settings named: joined first

static int providerByName(const String &n) {
  for (int i = 0; i < PROVIDER_COUNT; i++)
    if (n.equalsIgnoreCase(PROVIDERS[i].name)) return i;
  return -1;
}

static int voiceByName(const String &n) {
  for (int i = 0; i < tts::V_COUNT; i++)
    if (n.equalsIgnoreCase(tts::voiceName(i))) return i;
  return -1;
}

static void setProvider(int p) {
  cfg.provider = (p + PROVIDER_COUNT) % PROVIDER_COUNT;
  if (cfg.provider != P_CUSTOM) cfg.model = PROVIDERS[cfg.provider].model;
}

// Takes what the document has; leaves the rest. Used for NVS, duma.json and the phone setup.
static void applyConfig(JsonDocument &doc) {
  for (JsonObject n : doc["wifi"].as<JsonArray>()) {
    String ssid = n["ssid"] | "";
    String pass = n["pass"] | "";
    if (ssid.isEmpty()) continue;
    lastWifi = ssid;
    bool found = false;
    for (auto &x : cfg.nets) {
      if (x.ssid == ssid) {
        if (n["pass"].is<const char *>()) x.pass = pass;  // no "pass": keep the saved one
        found = true;
      }
    }
    if (!found) cfg.nets.push_back({ssid, pass});
  }
  if (doc["provider"].is<const char *>()) {
    int p = providerByName(doc["provider"].as<const char *>());
    if (p >= 0) setProvider(p);
  }
  if (doc["custom_url"].is<const char *>()) cfg.customUrl = doc["custom_url"].as<const char *>();
  // "api_url": any OpenAI-compatible address; one of the presets' selects that preset
  if (doc["api_url"].is<const char *>() && strlen(doc["api_url"].as<const char *>())) {
    String url = doc["api_url"].as<const char *>();
    int p = P_CUSTOM;
    for (int i = 0; i < P_CUSTOM; i++)
      if (url == PROVIDERS[i].url) p = i;
    if (p != cfg.provider) setProvider(p);
    if (p == P_CUSTOM) cfg.customUrl = url;
  }
  for (JsonPair kv : doc["keys"].as<JsonObject>()) {
    int p = providerByName(kv.key().c_str());
    if (p >= 0) cfg.keys[p] = kv.value() | "";
  }
  if (doc["api_key"].is<const char *>()) apiKey() = doc["api_key"].as<const char *>();
  if (doc["model"].is<const char *>() && strlen(doc["model"].as<const char *>())) cfg.model = doc["model"].as<const char *>();
  if (doc["groq_key"].is<const char *>()) cfg.groqKey = doc["groq_key"].as<const char *>();
  if (doc["system"].is<const char *>()) cfg.system = doc["system"].as<const char *>();
  if (doc["max_tokens"].is<int>()) cfg.maxTokens = constrain((int)doc["max_tokens"], 50, 4000);
  if (doc["speak"].is<bool>()) cfg.speak = doc["speak"];
  if (doc["volume"].is<int>()) cfg.volume = constrain((int)doc["volume"], 0, 10);
  if (doc["speed"].is<int>()) cfg.speed = constrain((int)doc["speed"], 100, 200);
  if (doc["voice"].is<int>()) cfg.voice = constrain((int)doc["voice"], 0, tts::V_COUNT - 1);
  if (doc["voice"].is<const char *>()) {
    int v = voiceByName(doc["voice"].as<const char *>());
    if (v >= 0) cfg.voice = v;
  }
  if (doc["russian"].is<bool>()) cfg.russian = doc["russian"];
  if (doc["brightness"].is<int>()) cfg.bright = constrain((int)doc["brightness"], 0, 4);
  if (doc["accent"].is<int>()) cfg.accent = constrain((int)doc["accent"], 0, themeCount() - 1);
}

static void saveConfig() {
  JsonDocument doc;
  JsonArray arr = doc["wifi"].to<JsonArray>();
  for (auto &n : cfg.nets) {
    JsonObject o = arr.add<JsonObject>();
    o["ssid"] = n.ssid;
    o["pass"] = n.pass;
  }
  doc["provider"] = PROVIDERS[cfg.provider].name;
  doc["custom_url"] = cfg.customUrl;
  for (int i = 0; i < PROVIDER_COUNT; i++)
    if (cfg.keys[i].length()) doc["keys"][PROVIDERS[i].name] = cfg.keys[i];
  doc["model"] = cfg.model;
  doc["groq_key"] = cfg.groqKey;
  doc["system"] = cfg.system;
  doc["max_tokens"] = cfg.maxTokens;
  doc["speak"] = cfg.speak;
  doc["voice"] = cfg.voice;
  doc["volume"] = cfg.volume;
  doc["speed"] = cfg.speed;
  doc["russian"] = cfg.russian;
  if (cfg.bright >= 0) doc["brightness"] = cfg.bright;
  if (cfg.accent >= 0) doc["accent"] = cfg.accent;
  String json;
  serializeJson(doc, json);
  prefs.begin(NVS_NS, false);
  prefs.putString("cfg", json);
  prefs.end();
}

static void loadConfig() {
  prefs.begin(NVS_NS, true);
  String saved = prefs.getString("cfg", "");
  prefs.end();
  JsonDocument doc;
  if (saved.length() && !deserializeJson(doc, saved)) applyConfig(doc);
}

// /duma/duma.json: settings written on a computer. They are taken over and the file is deleted,
// so the keys do not stay on the card. Returns a note for the chat, empty if there was no file.
static String importFromCard() {
  if (!sdOk || !SD.exists(IMPORT_FILE)) return "";
  File f = SD.open(IMPORT_FILE, FILE_READ);
  if (!f) return "";
  JsonDocument doc;
  DeserializationError e = deserializeJson(doc, f);
  f.close();
  if (e) return String("!duma.json on the card is not valid JSON: ") + e.c_str();
  applyConfig(doc);
  saveConfig();
  SD.remove(IMPORT_FILE);
  return "Settings taken over from duma.json (the file is deleted)";
}

// ---------------------------------------------------------------- wifi

// Exact match first, otherwise prefix match ("Pixel" matches "Pixel_1234").
static Net *findNet(const String &ssid) {
  for (auto &n : cfg.nets)
    if (n.ssid == ssid) return &n;
  for (auto &n : cfg.nets)
    if (n.ssid.length() && ssid.startsWith(n.ssid)) return &n;
  return nullptr;
}

static bool tryConnect(const String &ssid, const String &pass) {
  setStatus("Wi-Fi " + ssid);
  WiFi.disconnect();
  WiFi.begin(ssid.c_str(), pass.c_str());
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 15000) {
    delay(100);
    draw();
  }
  status = "";
  if (WiFi.status() != WL_CONNECTED) {
    addMsg(R_ERROR, "Could not join " + ssid);
    draw();
    return false;
  }
  addMsg(R_INFO, "Wi-Fi: " + ssid);
  configTime(0, 0, "pool.ntp.org", "time.google.com");  // Microsoft's voice needs the time
  draw();
  return true;
}

static void askPassword(const String &ssid) {
  pendingSsid = ssid;
  mode = ENTER_PASS;
  input = "";
  addMsg(R_INFO, "Password for " + ssid + ", then Enter (empty: cancel)");
}

static int scanNets() {
  setStatus("scanning");
  WiFi.mode(WIFI_STA);
  int n = WiFi.scanNetworks();
  std::vector<int> idx;
  for (int i = 0; i < n; i++) idx.push_back(i);
  std::sort(idx.begin(), idx.end(), [](int a, int b) { return WiFi.RSSI(a) > WiFi.RSSI(b); });
  scanned.clear();
  for (int i : idx) {
    String s = WiFi.SSID(i);
    if (s.isEmpty()) continue;
    bool dup = false;
    for (auto &x : scanned) dup |= (x == s);
    if (!dup) scanned.push_back(s);
  }
  status = "";
  return scanned.size();
}

static bool connectWifi() {
  if (WiFi.status() == WL_CONNECTED) return true;
  scanNets();
  for (auto &s : scanned) {
    Net *n = findNet(s);
    if (!n) continue;
    if (n->pass.isEmpty()) {
      askPassword(s);
      return false;
    }
    if (tryConnect(s, n->pass)) return true;
  }
  addMsg(R_ERROR, "No known Wi-Fi here. Tab > Wi-Fi to pick one");
  return false;
}

static void startWifiPicker() {
  int n = scanNets();
  if (n == 0) {
    addMsg(R_ERROR, "No networks found");
    return;
  }
  String list = "Pick a network (number, then Enter):";
  for (int i = 0; i < n && i < 9; i++) list += "\n" + String(i + 1) + ". " + scanned[i];
  addMsg(R_INFO, list);
  mode = PICK_NET;
  input = "";
}

static void onPassword(const String &pass) {
  mode = CHAT;
  if (pass.isEmpty()) {
    addMsg(R_INFO, "Cancelled");
    return;
  }
  if (tryConnect(pendingSsid, pass)) {
    Net *n = findNet(pendingSsid);
    if (n) {
      n->ssid = pendingSsid;
      n->pass = pass;
    } else {
      cfg.nets.push_back({pendingSsid, pass});
    }
    saveConfig();
    addMsg(R_INFO, "Password saved. Ask away!");
  } else {
    addMsg(R_ERROR, "Wrong password? Try again: Tab > Wi-Fi");
  }
}

// ---------------------------------------------------------------- OpenAI-compatible chat API

static void speakText(const String &text);
static void exitToLauncher();
static void openSetup();
static void onSettingTyped(Mode m, const String &v);

// Keys while an answer is coming: Esc stops it, Fn + arrows scroll. True: stop.
static bool pollWhileBusy() {
  KeyEvent ev;
  bool stop = false;
  if (Serial.available()) {   // tests from a PC: "!esc"
    String l = Serial.readStringUntil('\n');
    l.trim();
    if (l == "!esc") stop = true;
  }
  while (kbd.poll(ev)) {
    if (ev.code == '`' && !ev.fn) stop = true;
    else if (ev.fn && ev.code == ';') scrollBy(-2 * LH);
    else if (ev.fn && ev.code == '.') scrollBy(2 * LH);
    else if (ev.fn && ev.code == ',') scrollBy(-(VIEW_H - LH));
    else if (ev.fn && ev.code == '/') scrollBy(VIEW_H - LH);
  }
  return stop;
}

// HTTPClient decodes chunk framing; SSE is parsed one line at a time to save RAM, and the
// answer is shown while it grows.
class ResponseBuffer : public Stream {
  String line;
  bool failed = false;
  uint32_t lastShown = 0;

  bool event() {
    if (!line.startsWith("data: ")) return true;
    if (line == "data: [DONE]") {
      complete = true;
      return true;
    }
    JsonDocument doc;
    if (deserializeJson(doc, line.c_str() + 6) || !doc["error"].isNull()) return false;
    const char *delta = doc["choices"][0]["delta"]["content"] | "";
    if (strlen(delta) > 24576 - text.length() || !text.concat(delta)) return false;
    if (String(doc["choices"][0]["finish_reason"] | "") == "length") limited = true;
    if (text.length() && millis() - lastShown > 120) show();  // no empty bubble before the first word
    return true;
  }

 public:
  String text;
  bool streaming = false, complete = false, limited = false, cancelled = false;
  int msg = -1;  // the chat message being written

  void show() {
    lastShown = millis();
    if (msg < 0) {
      status = "writing";
      Msg m;
      m.role = R_AI;
      chat.push_back(m);
      msg = chat.size() - 1;
      anchorMsg = follow ? msg : -1;
    }
    Msg &m = chat[msg];
    String t = text;
    t.trim();
    m.text = forScreen(t);
    wrapMsg(m);
    layout();
    if (pollWhileBusy()) cancelled = true;
    draw();
  }

  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() override {}
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t *data, size_t n) override {
    if (failed || cancelled) return 0;
    if (!streaming) {
      if (n > 24576 - text.length()) return 0;
      return text.concat((const char *)data, n) ? n : 0;
    }
    for (size_t i = 0; i < n; i++) {
      char c = data[i];
      if (c == '\r') continue;
      if (c == '\n') {
        if (!event()) {
          failed = true;
          return 0;
        }
        line = "";
      } else if (line.length() >= 8192 || !line.concat(c)) {
        failed = true;
        return 0;
      }
    }
    if (cancelled) return 0;
    return n;
  }
};

static void trimHistory() {
  size_t total = 0;
  for (auto &m : history) total += m.text.length();
  while (history.size() > 1 && total > HISTORY_CHAR_LIMIT) {
    total -= history.front().text.length();
    history.erase(history.begin());
    while (!history.empty() && !history.front().user) {
      total -= history.front().text.length();
      history.erase(history.begin());
    }
  }
}

static void ask(const String &q) {
  addMsg(R_USER, q);
  if (needsSetup()) {
    addMsg(R_ERROR, cfg.provider == P_CUSTOM ? "No API address yet. Tab > Set up from phone"
                                             : "No API key yet. Tab > Set up from phone");
    return;
  }
  draw();
  if (!connectWifi()) return;

  history.push_back({true, q});
  trimHistory();

  String body;
  {
    JsonDocument doc;
    doc["model"] = cfg.model;
    doc["max_tokens"] = cfg.maxTokens;
    doc["stream"] = true;
    // Thinking models: answer at once. Each service has its own switch (others reject it).
    if (cfg.provider == P_FEATHERLESS) doc["chat_template_kwargs"]["thinking"] = false;
    if (cfg.provider == P_GROQ && cfg.model.startsWith("openai/gpt-oss")) doc["reasoning_effort"] = "low";
    JsonArray msgs = doc["messages"].to<JsonArray>();
    if (cfg.system.length()) {
      JsonObject system = msgs.add<JsonObject>();
      system["role"] = "system";
      system["content"] = cfg.system;
    }
    for (auto &m : history) {
      JsonObject o = msgs.add<JsonObject>();
      o["role"] = m.user ? "user" : "assistant";
      o["content"] = m.text;
    }
    serializeJson(doc, body);
  }

  // One more try when the request broke before the first word (a flaky network).
  ResponseBuffer response;
  int code = 0, received = 0;
  for (int attempt = 0; attempt < 2; attempt++) {
    setStatus(attempt ? "retrying" : "thinking");
    // https with the roots of certs.h; plain http for a server in your own network (Ollama...)
    String url = apiUrl();
    bool tls = !url.startsWith("http://");
    WiFiClientSecure secure;
    WiFiClient plain;
    secure.setCACert(cfg.provider == P_CUSTOM ? WIDE_CA : ROOT_CA);
    HTTPClient http;
    http.setConnectTimeout(15000);
    http.setTimeout(60000);
    http.setReuse(false);
    if (tls ? !http.begin(secure, url) : !http.begin(plain, url)) {
      code = received = -1;
      continue;
    }
    http.addHeader("Content-Type", "application/json");
    if (apiKey().length()) http.addHeader("Authorization", "Bearer " + apiKey());
    if (cfg.provider == P_OPENROUTER) {  // OpenRouter lists the apps that use it
      http.addHeader("HTTP-Referer", "https://github.com/pitkadev/duma");
      http.addHeader("X-Title", "Duma");
    }
    code = http.POST(body);
    response = ResponseBuffer();
    response.streaming = code == 200;
    received = code > 0 ? http.writeToStream(&response) : code;
    http.end();
    bool retry = (received < 0 || code < 0) && response.text.isEmpty() && response.msg < 0 && !response.cancelled;
    if (!retry) break;
    Serial.printf("[ai] attempt %d failed: %d / %d\n", attempt + 1, code, received);
    delay(400);
  }
  body = String();
  status = "";

  if (response.cancelled) {
    String partial = response.text;
    partial.trim();
    if (partial.length()) {
      partial += " [stopped]";
      history.push_back({false, partial});
      chat[response.msg].text = forScreen(partial);
      wrapMsg(chat[response.msg]);
      layout();
      saveChat();
    } else {
      history.pop_back();
      if (response.msg >= 0) chat.erase(chat.begin() + response.msg);
      layout();
    }
    addMsg(R_INFO, "Stopped");
    return;
  }
  auto dropPartial = [&]() {
    if (response.msg >= 0 && response.msg < (int)chat.size()) chat.erase(chat.begin() + response.msg);
    anchorMsg = -1;
    layout();
  };
  if (received < 0) {
    history.pop_back();
    dropPartial();
    addMsg(R_ERROR, "Network error: " + HTTPClient::errorToString(received));
    return;
  }
  if (code != 200) {
    JsonDocument doc;
    deserializeJson(doc, response.text);
    history.pop_back();
    dropPartial();
    String msg = doc["error"]["message"] | "API error";
    addMsg(R_ERROR, "Error " + String(code) + ": " + msg);
    return;
  }
  if (!response.complete || response.text.isEmpty()) {
    history.pop_back();
    dropPartial();
    addMsg(R_ERROR, "The answer broke off. Try again.");
    return;
  }

  String answer = std::move(response.text);
  answer.trim();
  if (answer.isEmpty()) answer = "(empty answer)";
  if (response.limited) answer += " […]";
  history.push_back({false, answer});
  if (response.msg >= 0) {
    Msg &m = chat[response.msg];
    m.text = forScreen(answer);
    wrapMsg(m);
    layout();
  } else {
    anchorMsg = follow ? (int)chat.size() : -1;
    addMsg(R_AI, answer);
  }
  saveChat();
  draw();
  if (cfg.speak) speakText(answer);
}

// ---------------------------------------------------------------- voice

bool micOk = false;

static void drawLevel(int peak, size_t n) {
  int y = 135 - INPUT_H;
  canvas.fillRect(0, y, W, INPUT_H, BG);
  rrect(4, y + 2, W - 8, INPUT_H - 4, 9, SURFACE2);
  int full = W - 70;
  int w = min(full, (int)((long)peak * full / 12000));
  rrect(10, y + 8, full, 6, 3, SURFACE);
  if (w > 2) rrect(10, y + 8, w, 6, 3, peak > 30000 ? BAD : GOOD);
  char b[16];
  snprintf(b, sizeof b, "%.1f s", n / (float)voice::SAMPLE_RATE);
  text(b, W - 12, y + 15, TEXT, F_SMALL, RIGHT);
  drawHeader(millis());
  canvas.pushSprite(0, 0);
  maybeShot();
}

// Push-to-talk: records while Opt is held, then transcribes into the input line. With the SD card
// the recording goes to VOICE_FILE (up to 30 s, needs almost no RAM); without it, into RAM (a few s).
static const char *VOICE_FILE = "/duma/voice.ulaw";

static bool voiceForce = false;  // test: send even a silent recording (USB command !rec MS force)

static void recordVoice(uint32_t fixedMs = 0) {
  if (!micOk) {
    addMsg(R_ERROR, "The microphone did not start");
    return;
  }
  if (voiceKey().isEmpty()) {
    addMsg(R_ERROR, "Voice input needs a Groq key. Tab > Set up from phone");
    return;
  }
  File file;
  if (sdOk) {
    if (!SD.exists(DIR)) SD.mkdir(DIR);
    file = SD.open(VOICE_FILE, FILE_WRITE);
  }
  uint8_t *buf = nullptr;
  size_t cap;
  const bool onSd = (bool)file;
  if (onSd) {
    cap = voice::MAX_SD_SAMPLES;
    buf = (uint8_t *)malloc(4096);  // collects blocks, written to the card 4 KB at a time
  } else {
    // Leave room for the TLS connection that sends the recording (~50 KB).
    size_t freeHeap = ESP.getFreeHeap();
    cap = min((size_t)voice::MAX_SAMPLES, (size_t)ESP.getMaxAllocHeap() - 512);
    cap = min(cap, freeHeap > 56000 ? freeHeap - 56000 : (size_t)0);
    if (cap < voice::SAMPLE_RATE) {
      addMsg(R_ERROR, "Not enough memory to record. A new chat frees some");
      return;
    }
    while (cap >= voice::SAMPLE_RATE && !(buf = (uint8_t *)malloc(cap))) cap -= voice::SAMPLE_RATE / 2;
  }
  if (!buf) {
    if (file) file.close();
    addMsg(R_ERROR, "Not enough memory to record");
    return;
  }
  status = "listening";
  voice::flush();
  size_t n = 0, fill = 0;  // fill: bytes waiting in buf (file mode)
  bool writeErr = false;
  uint32_t lastLevel = 0;
  int peak = 0, maxPeak = 0;
  KeyEvent ev;
  while (n < cap) {
    if (onSd) {
      size_t got = voice::readBlock(buf + fill, min((size_t)256, cap - n), peak);
      n += got;
      fill += got;
      if (fill > 4096 - 256) {
        writeErr |= file.write(buf, fill) != fill;
        fill = 0;
      }
    } else {
      n += voice::readBlock(buf + n, cap - n, peak);
    }
    maxPeak = max(maxPeak, peak);
    if (fixedMs) {
      if (n >= fixedMs * (voice::SAMPLE_RATE / 1000)) break;
    } else {
      kbd.poll(ev);
      if (!kbd.opt) break;
    }
    if (millis() - lastLevel > 80) {
      drawLevel(peak, n);
      peak = 0;
      lastLevel = millis();
    }
  }
  if (onSd) {
    if (fill) writeErr |= file.write(buf, fill) != fill;
    file.close();
    free(buf);
    buf = nullptr;
  }
  status = "";
  Serial.printf("[voice] %u samples, peak %d%s\n", (unsigned)n, maxPeak, onSd ? ", on SD" : "");
  if (n < voice::SAMPLE_RATE / 3) {
    free(buf);
    addMsg(R_INFO, "Too short: keep holding Opt while you speak");
    return;
  }
  if (writeErr) {
    addMsg(R_ERROR, "Could not write the recording to the SD card");
    return;
  }
  // Whisper invents phrases on near-silence (noise floor is ~200), so don't send it.
  if (maxPeak < 1000 && !voiceForce) {
    free(buf);
    addMsg(R_INFO, "Too quiet to hear anything. Speak closer");
    return;
  }
  if (!connectWifi()) {
    free(buf);
    return;
  }
  setStatus("transcribing");
  String text;
  if (buf) {
    text = voice::transcribe(buf, n, voiceKey());
    free(buf);
  } else {
    File in = SD.open(VOICE_FILE, FILE_READ);
    if (!in) {
      text = "!the recording cannot be opened";
    } else {
      text = voice::transcribe([&](uint8_t *dst, size_t room) { return (size_t)in.read(dst, room); }, n, voiceKey());
      in.close();
    }
  }
  status = "";
  if (text.startsWith("!")) {
    addMsg(R_ERROR, text.substring(1));
    return;
  }
  if (text.isEmpty()) {
    addMsg(R_INFO, "Nothing recognised");
    return;
  }
  Serial.println("[voice] " + text);
  input = text;
}

// ---------------------------------------------------------------- speech output

static void speakText(const String &text) {
  if (text.isEmpty()) return;
  if (WiFi.status() != WL_CONNECTED) return;
  setStatus("speaking (any key: stop)");
  KeyEvent ev;
  tts::speak(text, cfg.voice, cfg.speed, [&]() {
    maybeShot();
    return kbd.poll(ev) || Serial.available();
  });
  status = "";
}

static String lastAnswer() {
  for (int i = (int)history.size() - 1; i >= 0; i--)
    if (!history[i].user) return history[i].text;
  return "";
}

static void setSpeak(bool on) {
  cfg.speak = on;
  saveConfig();
  addMsg(R_INFO, on ? "Answers are read aloud" : "Answers are not read aloud");
}

// ---------------------------------------------------------------- input

static const char *ruMap(char c) {
  static const char *lower = "qwertyuiop[]asdfghjkl;'zxcvbnm,.`/";
  static const char *upper = "QWERTYUIOP{}ASDFGHJKL:\"ZXCVBNM<>~?";
  static const char *ru[] = {"й", "ц", "у", "к", "е", "н", "г", "ш", "щ", "з", "х", "ъ",
                             "ф", "ы", "в", "а", "п", "р", "о", "л", "д", "ж", "э",
                             "я", "ч", "с", "м", "и", "т", "ь", "б", "ю", "ё", "."};
  static const char *RU[] = {"Й", "Ц", "У", "К", "Е", "Н", "Г", "Ш", "Щ", "З", "Х", "Ъ",
                             "Ф", "Ы", "В", "А", "П", "Р", "О", "Л", "Д", "Ж", "Э",
                             "Я", "Ч", "С", "М", "И", "Т", "Ь", "Б", "Ю", "Ё", ","};
  const char *p = strchr(lower, c);
  if (p && c) return ru[p - lower];
  p = strchr(upper, c);
  if (p && c) return RU[p - upper];
  return nullptr;
}

static void showHelp() { page = P_KEYS; }

static void newChat() {
  history.clear();
  chat.clear();
  anchorMsg = -1;
  follow = true;
  layout();
  saveChat();  // the greeting shows that the chat is new
}

static void handleCommand(const String &cmd) {
  if (cmd == "/new") {
    newChat();
  } else if (cmd.startsWith("/model")) {
    String m = cmd.substring(6);
    m.trim();
    if (m.length()) {
      cfg.model = m;
      saveConfig();
    }
    addMsg(R_INFO, "Model: " + cfg.model);
  } else if (cmd == "/setup") {
    openSetup();
  } else if (cmd.startsWith("/key ")) {
    onSettingTyped(ENTER_KEY, cmd.substring(5));
  } else if (cmd.startsWith("/groq")) {
    cfg.groqKey = cmd.substring(5);
    cfg.groqKey.trim();
    saveConfig();
    addMsg(R_INFO, "Groq key saved");
  } else if (cmd == "/tts on" || cmd == "/tts off") {
    setSpeak(cmd == "/tts on");
  } else if (cmd == "/tts") {
    setSpeak(!cfg.speak);
  } else if (cmd.startsWith("/vol")) {
    String v = cmd.substring(4);
    v.trim();
    if (v.length()) {
      cfg.volume = constrain(v.toInt(), 0, 10);
      voice::setVolume(cfg.volume);
      saveConfig();
    }
    addMsg(R_INFO, "Volume: " + String(cfg.volume) + "/10");
  } else if (cmd.startsWith("/speed")) {
    int v = cmd.substring(6).toInt();
    if (v >= 100 && v <= 200) {
      cfg.speed = v;
      saveConfig();
    }
    addMsg(R_INFO, "Speech speed: " + String(cfg.speed) + "% (100-200)");
  } else if (cmd.startsWith("/say ")) {
    speakText(cmd.substring(5));
  } else if (cmd == "/wifi") {
    startWifiPicker();
  } else if (cmd == "/help") {
    showHelp();
  } else if (cmd == "/exit") {
    exitToLauncher();
  } else {
    addMsg(R_ERROR, "Unknown command. /help");
  }
}

// ---------------------------------------------------------------- menu (Tab)
// One list for everything that is not typing: sound, voice, chat, the AI service, Wi-Fi, keys, exit.
// Up/down choose, left/right change a value, Enter does or toggles, Esc or Tab closes.

enum MenuRow {
  M_SPEAK, M_VOICE, M_SPEED, M_VOLUME, M_READ, M_NEW, M_SETUP, M_PROVIDER, M_MODEL, M_KEY, M_VKEY,
  M_WIFI, M_RUSSIAN, M_KEYS, M_EXIT, M_COUNT
};
static int menuSel = 0;
static float menuHl = 0, menuScroll = 0;
static const int MENU_ROW = 19, MENU_Y = 23, MENU_ROWS = 5;  // rows that fit above the key hints

static const char MENU_ICONS[M_COUNT] = {IC_VOICE, IC_PERSON, IC_SPEED, IC_VOLUME, IC_PLAY, IC_NEW_CHAT,
                                         IC_PHONE, IC_CLOUD, IC_MEMORY, IC_KEY, IC_MIC, IC_WIFI,
                                         IC_TRANSLATE, IC_KEYBOARD, IC_EXIT};
static const char *menuLabel(int i) {
  static const char *L[M_COUNT] = {"Read answers", "Voice", "Speech speed", "Volume", "Read last answer",
                                   "New chat", "Set up from phone", "AI service", "Model", "API key",
                                   "Voice input key", "Wi-Fi", "Russian letters", "Keys", "Exit to launcher"};
  return L[i];
}
static String menuValue(int i) {
  switch (i) {
    case M_SPEAK: return cfg.speak ? "on" : "off";
    case M_VOICE: return tts::voiceName(cfg.voice);
    case M_SPEED: return String(cfg.speed) + "%";
    case M_PROVIDER: return PROVIDERS[cfg.provider].name;
    case M_MODEL: return modelShort();
    case M_KEY: return apiKey().length() ? "set" : "none";
    case M_VKEY: return cfg.groqKey.length() ? "set" : cfg.keys[P_GROQ].length() ? "Groq's" : "none";
    case M_WIFI: return WiFi.status() == WL_CONNECTED ? WiFi.SSID() : String("off");
    case M_RUSSIAN: return cfg.russian ? "on" : "off";
    default: return "";
  }
}
static bool menuHasValue(int i) { return i <= M_VOLUME || (i >= M_PROVIDER && i <= M_RUSSIAN); }
static bool menuChangeable(int i) { return i <= M_VOLUME || i == M_PROVIDER || i == M_RUSSIAN; }

static bool drawMenu(float k) {
  header("Menu", battery);
  bool mv = approach(menuHl, menuSel, k);
  int first = min(max(0, menuSel - MENU_ROWS + 2), M_COUNT - MENU_ROWS);
  first = max(0, min(first, menuSel));
  mv |= approach(menuScroll, first, k);
  canvas.setClipRect(0, MENU_Y, W, MENU_ROWS * MENU_ROW);
  int sy = (int)lroundf(menuScroll * MENU_ROW);
  rrect(4, MENU_Y + (int)lroundf(menuHl * MENU_ROW) - sy, W - 12, MENU_ROW, 7, selCard());
  for (int i = 0; i < M_COUNT; i++) {
    int y = MENU_Y + i * MENU_ROW - sy;
    if (y < MENU_Y - MENU_ROW || y > MENU_Y + MENU_ROWS * MENU_ROW) continue;
    bool on = i == menuSel;
    icon(MENU_ICONS[i], 10, y + 1, i == M_EXIT ? (on ? BAD : TEXT3) : on ? accent() : TEXT3);
    text(menuLabel(i), 32, y + 14, on ? TEXT : TEXT2, F_BODY);
    if (!menuHasValue(i)) continue;
    int right = W - 14 - (on && menuChangeable(i) ? 14 : 0);
    int left;
    if (i == M_VOLUME) {  // ten steps as a bar of dots
      left = right - 10 * 6 + 2;
      for (int j = 0; j < 10; j++) rrect(left + j * 6, y + 6, 4, 7, 2, j < cfg.volume ? accent() : OUTLINE);
    } else {
      String v = menuValue(i);
      int room = W - 46 - textW(menuLabel(i), F_BODY) - (on && menuChangeable(i) ? 30 : 0);
      std::string vs = fit(v.c_str(), max(30, room), F_BODY);
      left = right - textW(vs, F_BODY);
      bool missing = (i == M_KEY || i == M_VKEY) && v == "none";
      text(vs, right, y + 14, missing ? WARN : on ? TEXT : TEXT2, F_BODY, RIGHT);
    }
    if (on && menuChangeable(i)) {
      icon(IC_RIGHT, W - 26, y + 1, TEXT2);
      icon(IC_LEFT, left - 16, y + 1, TEXT2);
    }
  }
  canvas.clearClipRect();
  scrollbar(W - 4, MENU_Y + 1, MENU_ROWS * MENU_ROW - 2, menuScroll, MENU_ROWS, M_COUNT);
  if (menuChangeable(menuSel))
    footer({{K_LEFT, ""}, {K_RIGHT, "Change"}, {"Esc", "Back"}});
  else if (menuSel == M_MODEL || menuSel == M_KEY || menuSel == M_VKEY)
    footer({{"Enter", "Type it"}, {"Esc", "Back"}});
  else
    footer({{"Enter", "Select"}, {"Esc", "Back"}});
  return mv;
}

static void drawKeys() {
  header("Keys", battery);
  const int step = 15;
  int y = 25;
  hints({{"Enter", "Send"}}, 6, y);
  hints({{"Tab", "Menu"}}, 6, y + step);
  hints({{"Esc", "Stop"}}, 6, y + step * 2);
  hints({{"Fn", ""}, {K_UP, ""}, {K_DOWN, "Scroll"}}, 116, y);
  hints({{"Fn", ""}, {"R", "Read aloud"}}, 116, y + step);
  hints({{"Fn", ""}, {"V", "Voice on/off"}}, 116, y + step * 2);
  hints({{"Fn", ""}, {"Esc", "Exit"}}, 116, y + step * 3);
  canvas.drawFastHLine(8, y + step * 4 + 1, W - 16, SURFACE2);
  int hy = y + step * 4 + 6;
  text("Hold:", 6, hy + 11, TEXT2, F_SMALL);
  if (cfg.russian)
    hints({{"Opt", "talk"}, {"Tab", "EN / RU"}}, 6 + textW("Hold:", F_SMALL) + 6, hy);
  else
    hints({{"Opt", "talk to Duma"}}, 6 + textW("Hold:", F_SMALL) + 6, hy);
  footer({{"Esc", "Back"}});
}

// ---------------------------------------------------------------- setup from a phone (portal.h)

static bool setupDone = false;  // settings came from the phone: close the screen and connect

static void setupState(JsonDocument &doc) {
  doc["version"] = VERSION;
  JsonArray nets = doc["nets"].to<JsonArray>();
  for (size_t i = 0; i < scanned.size() && i < 20; i++) nets.add(scanned[i]);
  JsonArray saved = doc["saved"].to<JsonArray>();
  for (auto &n : cfg.nets) saved.add(n.ssid);
  if (WiFi.status() == WL_CONNECTED) doc["connected"] = WiFi.SSID();
  doc["provider"] = PROVIDERS[cfg.provider].name;
  doc["api_url"] = cfg.customUrl;
  doc["model"] = cfg.model;
  doc["has_groq_key"] = cfg.groqKey.length() > 0;
  JsonArray ps = doc["providers"].to<JsonArray>();
  for (int i = 0; i < PROVIDER_COUNT; i++) {
    JsonObject o = ps.add<JsonObject>();
    o["name"] = PROVIDERS[i].name;
    o["url"] = i == P_CUSTOM ? cfg.customUrl.c_str() : PROVIDERS[i].url;
    o["model"] = i == cfg.provider ? cfg.model.c_str() : PROVIDERS[i].model;
    o["keys"] = PROVIDERS[i].keys;
    o["has_key"] = cfg.keys[i].length() > 0;
    JsonArray ms = o["models"].to<JsonArray>();
    String list = PROVIDERS[i].models;
    while (list.length()) {
      int c = list.indexOf(',');
      ms.add(c < 0 ? list : list.substring(0, c));
      list = c < 0 ? String() : list.substring(c + 1);
    }
  }
  JsonArray vs = doc["voices"].to<JsonArray>();
  for (int i = 0; i < tts::V_COUNT; i++) vs.add(tts::voiceName(i));
  doc["voice"] = tts::voiceName(cfg.voice);
  doc["speak"] = cfg.speak;
  doc["russian"] = cfg.russian;
}

static void setupSave(JsonDocument &doc) {
  lastWifi = "";
  applyConfig(doc);
  saveConfig();
  setupDone = true;
  Serial.println("[setup] saved from the phone");
}

static void openSetup() {
  page = P_SETUP;
  setupDone = false;
  status = "";
  draw();
  scanNets();  // the page offers the networks in range
  // The access point has to share the channel of the home network when Duma is on one.
  portal::start(setupState, setupSave, WiFi.status() == WL_CONNECTED ? WiFi.channel() : 1);
  draw();
}

static void closeSetup() {
  portal::stop();
  page = P_CHAT;
  if (setupDone) {
    setupDone = false;
    addMsg(R_INFO, String("Saved: ") + PROVIDERS[cfg.provider].name + ", " + modelShort());
    // Join the network the phone named, unless Duma is on it already.
    if (lastWifi.length() && !(WiFi.status() == WL_CONNECTED && WiFi.SSID() == lastWifi)) {
      Net *n = findNet(lastWifi);
      WiFi.disconnect();
      if (!n || !tryConnect(lastWifi, n->pass)) connectWifi();
    } else {
      connectWifi();
    }
  } else if (needsSetup()) {
    addMsg(R_INFO, "Later: Tab > Set up from phone");
  }
}

static void drawSetup(uint32_t now) {
  (void)now;
  header("Phone setup", battery);
  bool joined = portal::phoneJoined();
  // The code: first the Duma network to join, then (a phone is on it) the page to open.
  String qr = joined ? portal::pageUrl() : portal::joinQr();
  canvas.qrcode(qr.c_str(), 4, HEAD_H + 2, 112);
  int x = 124, y = HEAD_H + 16;
  if (setupDone) {
    text("Saved!", x, y, GOOD, F_TITLE);
    text("Connecting...", x, y + 18, TEXT2, F_SMALL);
    return;
  }
  if (!joined) {
    text("Scan with the", x, y, TEXT, F_BODY);
    text("phone camera", x, y + 16, TEXT, F_BODY);
    text("or join the Wi-Fi", x, y + 36, TEXT3, F_SMALL);
    text(portal::apName.c_str(), x, y + 50, accent(), F_SMALL);
    text("password", x, y + 64, TEXT3, F_SMALL);
    text(portal::apPass.c_str(), x, y + 78, accent(), F_SMALL);
  } else {
    text("Phone joined", x, y, GOOD, F_BODY);
    text("The page opens by", x, y + 20, TEXT2, F_SMALL);
    text("itself, or scan, or", x, y + 34, TEXT2, F_SMALL);
    text("open in a browser:", x, y + 48, TEXT2, F_SMALL);
    text(WiFi.softAPIP().toString().c_str(), x, y + 64, accent(), F_BODY);
  }
  hints({{"Esc", "Close"}}, x - 2, 135 - 18);
}

// ---------------------------------------------------------------- menu actions

static void sampleVoice() {
  if (!connectWifi()) return;
  draw();
  speakText("Hi! This is how I sound.");
}

static void typeSetting(Mode m, const String &start, const String &note) {
  page = P_CHAT;
  mode = m;
  input = start;
  addMsg(R_INFO, note);
}

static void menuChange(int dir) {
  switch (menuSel) {
    case M_SPEAK: cfg.speak = !cfg.speak; break;
    case M_VOICE: cfg.voice = (cfg.voice + dir + tts::V_COUNT) % tts::V_COUNT; break;
    case M_SPEED: cfg.speed = constrain(cfg.speed + dir * 10, 100, 200); break;
    case M_VOLUME:
      cfg.volume = constrain(cfg.volume + dir, 0, 10);
      voice::setVolume(cfg.volume);
      break;
    case M_PROVIDER: setProvider(cfg.provider + dir); break;
    case M_RUSSIAN:
      cfg.russian = !cfg.russian;
      if (!cfg.russian) ruLayout = false;
      break;
    default: return;
  }
  saveConfig();
}

static void menuEnter() {
  switch (menuSel) {
    case M_SPEAK:
    case M_RUSSIAN: menuChange(1); break;
    case M_VOICE:
    case M_SPEED:
    case M_VOLUME: sampleVoice(); break;
    case M_READ: {
      String a = lastAnswer();
      page = P_CHAT;
      if (a.isEmpty()) addMsg(R_INFO, "Nothing to read yet");
      else if (connectWifi()) speakText(a);
      break;
    }
    case M_NEW: page = P_CHAT; newChat(); break;
    case M_SETUP: openSetup(); break;
    case M_PROVIDER:
      if (cfg.provider == P_CUSTOM)
        typeSetting(ENTER_URL, cfg.customUrl, "Type the API address (OpenAI-compatible), then Enter");
      else
        menuChange(1);
      break;
    case M_MODEL: typeSetting(ENTER_MODEL, cfg.model, "Change the model name, then Enter"); break;
    case M_KEY:
      typeSetting(ENTER_KEY, "", String("Type the ") + PROVIDERS[cfg.provider].name +
                                     " API key, then Enter (or set it up from a phone: much easier)");
      break;
    case M_VKEY: typeSetting(ENTER_VOICE_KEY, "", "Type the Groq key for voice input, then Enter"); break;
    case M_WIFI: page = P_CHAT; startWifiPicker(); break;
    case M_KEYS: page = P_KEYS; break;
    case M_EXIT: exitToLauncher(); break;
  }
}

// Arrows on the Cardputer are Fn + ; . , /; in the menu they also work without Fn.
static void menuKey(const KeyEvent &ev) {
  char c = ev.code;
  if (page == P_SETUP) {
    if (c == '`' || c == KEY_TAB || c == KEY_BACKSPACE) closeSetup();
    return;
  }
  if (page == P_KEYS) {
    if (c == '`' || c == KEY_TAB || c == KEY_ENTER || c == KEY_BACKSPACE) page = P_MENU;
    return;
  }
  if (c == ';') menuSel = (menuSel + M_COUNT - 1) % M_COUNT;
  else if (c == '.') menuSel = (menuSel + 1) % M_COUNT;
  else if (c == ',' || c == '/') menuChange(c == ',' ? -1 : 1);
  else if (c == KEY_ENTER) menuEnter();
  else if (c == '`' || c == KEY_TAB || c == KEY_BACKSPACE) page = P_CHAT;
}

// A setting typed on the keyboard (menu: Model, API key, ...).
static void onSettingTyped(Mode m, const String &v) {
  if (v.isEmpty()) {
    addMsg(R_INFO, "Cancelled");
    return;
  }
  if (m == ENTER_KEY) {
    apiKey() = v;
    addMsg(R_INFO, String(PROVIDERS[cfg.provider].name) + " key saved");
  } else if (m == ENTER_VOICE_KEY) {
    cfg.groqKey = v;
    addMsg(R_INFO, "Groq key saved");
  } else if (m == ENTER_MODEL) {
    cfg.model = v;
    addMsg(R_INFO, "Model: " + v);
  } else if (m == ENTER_URL) {
    cfg.customUrl = v;
    addMsg(R_INFO, "API address: " + v);
  }
  saveConfig();
}

static void onEnter() {
  String q = input;
  input = "";
  if (mode != ENTER_PASS) q.trim();
  if (mode == ENTER_PASS) {
    onPassword(q);
  } else if (mode >= ENTER_KEY) {
    Mode m = mode;
    mode = CHAT;
    onSettingTyped(m, q);
  } else if (mode == PICK_NET) {
    int i = q.toInt();
    mode = CHAT;
    if (i >= 1 && i <= (int)scanned.size()) {
      Net *n = findNet(scanned[i - 1]);
      bool known = n && n->pass.length() && n->ssid == scanned[i - 1];
      if (!known || !tryConnect(n->ssid, n->pass)) askPassword(scanned[i - 1]);
    } else {
      addMsg(R_INFO, "Cancelled");
    }
  } else if (q.startsWith("/")) {
    handleCommand(q);
  } else if (q.length()) {
    ask(q);
  }
}

static void handleKey(const KeyEvent &ev) {
  if (page != P_CHAT && ev.code != KEY_OPT) {
    if (ev.code == KEY_TAB_HOLD) return;
    if (ev.fn && ev.code == '`') exitToLauncher();
    menuKey(ev);
    return;
  }
  if (page == P_SETUP) return;  // Opt: no talking while the phone sets things up
  if (mode != CHAT && ev.code == '`' && !ev.fn) {  // Esc leaves a password, key... line
    mode = CHAT;
    input = "";
    addMsg(R_INFO, "Cancelled");
  } else if (ev.code == KEY_TAB_HOLD || ev.code == KEY_ALT || ev.code == KEY_CTRL || (ev.code == KEY_TAB && ev.fn)) {
    if (cfg.russian) ruLayout = !ruLayout;
  } else if (ev.code == KEY_TAB) {
    page = P_MENU;
  } else if (ev.code == KEY_OPT) {
    page = P_CHAT;
    recordVoice();
  } else if (ev.fn) {
    if (ev.code == ';') scrollBy(-2 * LH);
    else if (ev.code == '.') scrollBy(2 * LH);
    else if (ev.code == ',') scrollBy(-(VIEW_H - LH));
    else if (ev.code == '/') scrollBy(VIEW_H - LH);
    else if (ev.code == '`') exitToLauncher();
    else if (ev.code == 'v' || ev.code == 'V') setSpeak(!cfg.speak);
    else if (ev.code == 'r' || ev.code == 'R') {
      String a = lastAnswer();
      if (a.length()) speakText(a);
      else addMsg(R_INFO, "Nothing to read yet");
    } else if (ev.code == '-' || ev.code == '_' || ev.code == '=' || ev.code == '+') {
      cfg.volume = constrain(cfg.volume + ((ev.code == '-' || ev.code == '_') ? -1 : 1), 0, 10);
      voice::setVolume(cfg.volume);
      saveConfig();
      addMsg(R_INFO, "Volume: " + String(cfg.volume) + "/10");
    }
  } else if (ev.code == KEY_BACKSPACE) {
    if (input.length()) utf8PopBack(input);
  } else if (ev.code == KEY_ENTER) {
    onEnter();
  } else if (ev.code >= 0x20 && ev.code < 0x7f) {
    const char *r = (ruLayout && mode == CHAT) ? ruMap((char)ev.code) : nullptr;
    if (r) input += r;
    else input += (char)ev.code;
    // typing brings the end of the chat back
    if (!follow && anchorMsg < 0) {
      follow = true;
      scrollTo = maxScroll();
    }
  }
}

static void exitToLauncher() {
  Serial.println("BYE");
  Serial.flush();
  WiFi.disconnect(true);
  lcd.setBrightness(0);
  esp_sleep_enable_timer_wakeup(20000);  // a launcher (Pusk...) starts itself after the wake; alone, Duma starts again
  esp_deep_sleep_start();
}

// ---------------------------------------------------------------- USB console
// A line is handled like typed input. Lines starting with "!" are for tests from a PC:
// !shot (screenshot), !shotin MS (one later, even while busy), !mem, !state, !cfg {json} (settings), !stt, !rec [ms] [force] (voice input tests),
// !key <keys> (enter esc tab tabhold bs fn; fn. fn, fn/ or text).

static void sendShot() {
  size_t n = (size_t)W * H * 2;
  Serial.printf("SHOT %d %d %u 565\n", W, H, (unsigned)n);
  const uint8_t *b = (const uint8_t *)canvas.getBuffer();
  for (size_t o = 0; o < n; o += 512) Serial.write(b + o, min((size_t)512, n - o));
  Serial.flush();
}

static void cmdShot() {
  draw();
  sendShot();
}

static void debugCommand(const String &c) {
  if (c == "!shot") {
    cmdShot();
  } else if (c == "!mem") {
    Serial.printf("Duma %s, heap %u (block %u, lowest %u), chat %u msgs %d px, scroll %d/%d, sd %d\n", VERSION,
                  (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap(), (unsigned)ESP.getMinFreeHeap(),
                  (unsigned)chat.size(), contentH, (int)scrollY, maxScroll(), sdOk);
    Serial.printf("wifi %s %s\n", WiFi.status() == WL_CONNECTED ? WiFi.SSID().c_str() : "-",
                  WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString().c_str() : "-");
  } else if (c == "!stt") {
    // Sends 1 s of silence with the configured Groq key: shows whether the key and network work.
    Serial.printf("[voice] mic %d, voice key %s\n", micOk, voiceKey().length() ? "set" : "none");
    if (connectWifi()) {
      uint8_t *quiet = (uint8_t *)malloc(voice::SAMPLE_RATE / 2);
      if (quiet) {
        memset(quiet, 0xFF, voice::SAMPLE_RATE / 2);
        Serial.println("[voice] stt: " + voice::transcribe(quiet, voice::SAMPLE_RATE / 2, voiceKey()));
        free(quiet);
      }
    }
  } else if (c.startsWith("!type ")) {  // text into the input line, without Enter
    input += c.substring(6);
    Serial.println("OK");
  } else if (c.startsWith("!shotin ")) {
    shotAt = millis() + max(1L, c.substring(8).toInt());
    Serial.println("OK");
  } else if (c.startsWith("!cfg ")) {
    // !cfg {json}: settings over USB, the same keys as duma.json (tools/duma.py setup).
    JsonDocument d;
    if (deserializeJson(d, c.substring(5))) {
      Serial.println("ERR json");
      return;
    }
    lastWifi = "";
    applyConfig(d);
    saveConfig();
    if (page == P_SETUP) setupDone = true;  // closes the setup screen and joins the Wi-Fi
    Serial.println("OK");
  } else if (c == "!state") {
    // what is set, without the keys
    JsonDocument d;
    setupState(d);
    serializeJson(d, Serial);
    Serial.println();
  } else if (c.startsWith("!rec")) {
    // !rec [ms]: records like a held Opt for a fixed time (default 3 s), then transcribes.
    Serial.printf("[voice] mic %d\n", micOk);
    int ms = c.length() > 5 ? c.substring(5).toInt() : 3000;
    voiceForce = c.endsWith(" force");
    recordVoice(ms > 0 ? ms : 3000);
    voiceForce = false;
    Serial.println("[voice] done, input: " + input);
  } else if (c.startsWith("!key ")) {
    String a = c.substring(5) + " ";
    int p = 0;
    while (p < (int)a.length()) {
      int sp = a.indexOf(' ', p);
      String t = a.substring(p, sp);
      p = sp + 1;
      if (!t.length()) continue;
      KeyEvent ev{0, false};
      if (t == "enter") ev.code = KEY_ENTER;
      else if (t == "esc") ev.code = '`';
      else if (t == "tab") ev.code = KEY_TAB;
      else if (t == "tabhold") ev.code = KEY_TAB_HOLD;
      else if (t == "bs") ev.code = KEY_BACKSPACE;
      else if (t.startsWith("fn") && t.length() == 3) {
        ev.code = t[2];
        ev.fn = true;
      }
      if (ev.code) {
        handleKey(ev);
      } else {
        for (char ch : t) handleKey({(uint8_t)ch, false});
      }
    }
    Serial.println("OK");
  } else {
    Serial.println("ERR");
  }
}

// ---------------------------------------------------------------- main

void setup() {
  Serial.begin(115200);
  loadConfig();
  // The look follows the launcher's settings when Duma runs under Pusk; duma.json can set its own.
  uint8_t accentIdx = 0, bright = 2;
  if (prefs.begin("pusk", true)) {
    accentIdx = prefs.getUChar("accent", 0);
    bright = min<uint8_t>(4, prefs.getUChar("bright", 2));
    prefs.end();
  }
  if (cfg.accent >= 0) accentIdx = cfg.accent;
  if (cfg.bright >= 0) bright = cfg.bright;

  lcd.init();
  lcd.setRotation(1);
  canvas.setColorDepth(16);
  canvas.createSprite(W, H);
  canvas.setTextWrap(false);
  kit::begin(&canvas);
  kit::extraIcons(font_icon2, sizeof font_icon2, font_iconbig2, sizeof font_iconbig2);
  setAccent(accentIdx);
  chatData.set(font_chat, sizeof font_chat);
  chatFont.loadFont(&chatData);
  draw();
  lcd.setBrightness(backlightLevel(bright));

  kbd.begin();
  micOk = voice::begin();
  readBattery();
  sdOk = startSd();
  String note = importFromCard();
  if (note.length()) {
    if (cfg.accent >= 0) setAccent(cfg.accent);
    if (cfg.bright >= 0) lcd.setBrightness(backlightLevel(cfg.bright));
  }
  voice::setVolume(cfg.volume);
  loadChat();
  if (note.startsWith("!")) addMsg(R_ERROR, note.substring(1));
  else if (note.length()) addMsg(R_INFO, note);
  if (!sdOk) addMsg(R_INFO, "No SD card: the chat is not kept, voice input is short");
  draw();
  if (needsSetup()) openSetup();  // the first start: set up from a phone
  else if (!connectWifi()) draw();
  draw();
}

void loop() {
  if (Serial.available()) {
    String l = Serial.readStringUntil('\n');
    l.trim();
    if (l.startsWith("!")) {
      debugCommand(l);
    } else {
      input = l;
      onEnter();
    }
    draw();
  }
  if (page == P_SETUP) {
    portal::poll();
    static uint32_t doneAt = 0;
    if (setupDone && !doneAt) doneAt = millis();
    if (doneAt && millis() - doneAt > 1500) {  // let the page get its answer first
      doneAt = 0;
      closeSetup();
    }
  }
  if (millis() - lastBat > 20000) {
    lastBat = millis();
    readBattery();
  }
  KeyEvent ev;
  bool got = false;
  while (kbd.poll(ev)) {
    handleKey(ev);
    got = true;
  }
  // the cursor blinks: redraw twice a second; scrolling animates every frame
  static uint32_t lastBlink = 0;
  if (got || moving || millis() - lastBlink > 500) {
    if (!got && !moving) lastBlink = millis();
    draw();
  }
  delay(moving ? 2 : 10);
}
