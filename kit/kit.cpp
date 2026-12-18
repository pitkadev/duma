#include "kit.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>

#include "fonts.h"

namespace kit {

LGFX_Sprite *g = nullptr;

namespace {

struct Theme {
  const char *name;
  Color accent;
};
const Theme THEMES[] = {
    {"Blue", 0x4688D0}, {"Green", 0x2FB27A}, {"Orange", 0xD07C30}, {"Pink", 0xCF6294}, {"Lilac", 0x8F7ACC},
};
const int THEME_COUNT = sizeof THEMES / sizeof THEMES[0];
uint8_t theme = 0;

// App tiles take one of these by the name of the app.
const Color TILES[] = {0x8C3608, 0x801F41, 0x692579, 0x442B8B, 0x283B8D, 0x114C80, 0x07505C, 0x05583E, 0x1C5F29, 0x8A4800};

const int CAP[] = {FONT_SMALL_CAP, FONT_BODY_CAP, FONT_TITLE_CAP, FONT_BIG_CAP};

lgfx::PointerWrapper fontData[F_COUNT];
lgfx::VLWfont fonts[F_COUNT];

void load(Font f, const uint8_t *data, size_t len) {
  fontData[f].set(data, len);
  fonts[f].loadFont(&fontData[f]);
}

size_t utf8Len(unsigned char c) { return c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1; }

// The letter on an app's tile: its first letter or digit, in upper case.
std::string initial(const std::string &name) {
  for (size_t i = 0; i < name.size();) {
    unsigned char c = name[i];
    size_t n = utf8Len(c);
    if (n == 1 && isalnum(c)) return std::string(1, (char)toupper(c));
    if (n == 2 && i + 1 < name.size()) {
      unsigned cp = ((c & 0x1F) << 6) | ((unsigned char)name[i + 1] & 0x3F);
      if (cp >= 0x430 && cp <= 0x44F) cp -= 0x20;
      if (cp == 0x451) cp = 0x401;
      if ((cp >= 0x410 && cp <= 0x42F) || cp == 0x401) {
        char b[3] = {(char)(0xC0 | (cp >> 6)), (char)(0x80 | (cp & 0x3F)), 0};
        return b;
      }
    }
    i += n;
  }
  return "?";
}

// Hashes the leading word, so "Bruce-1.16" and "Bruce-1.17" keep one colour.
Color tileColor(const std::string &name) {
  uint32_t h = 2166136261u;
  size_t used = 0;
  for (unsigned char c : name) {
    if (!(isalpha(c) || c >= 0x80)) {
      if (used) break;
      continue;
    }
    h = (h ^ (uint32_t)tolower(c)) * 16777619u;
    used++;
  }
  return TILES[(h >> 8) % (sizeof TILES / sizeof TILES[0])];
}

int buttonW(const std::string &label) { return std::max(64, textW(label, F_BODY) + 24); }

void button(const std::string &label, int x, int y, bool focus, Color c) {
  int w = buttonW(label);
  rrect(x, y, w, 22, 11, focus ? c : SURFACE2);
  text(label, x + w / 2, y + 16, focus ? BG : TEXT2, F_BODY, CENTER);
}

}  // namespace

const char K_UP[] = {1, IC_UP, 0}, K_DOWN[] = {1, IC_DOWN, 0}, K_LEFT[] = {1, IC_LEFT, 0}, K_RIGHT[] = {1, IC_RIGHT, 0};

void begin(LGFX_Sprite *canvas) {
  g = canvas;
  load(F_SMALL, font_small, sizeof font_small);
  load(F_BODY, font_body, sizeof font_body);
  load(F_TITLE, font_title, sizeof font_title);
  load(F_BIG, font_big, sizeof font_big);
  load(F_ICON, font_icon, sizeof font_icon);
  load(F_ICONBIG, font_iconbig, sizeof font_iconbig);
  g->setTextWrap(false);
}

void extraIcons(const uint8_t *small, size_t smallLen, const uint8_t *big, size_t bigLen) {
  load(F_ICON2, small, smallLen);
  load(F_ICONBIG2, big, bigLen);
}

uint8_t backlightLevel(uint8_t setting) {
  static const uint8_t levels[] = {6, 16, 35, 70, 140};
  return levels[setting < 5 ? setting : 4];
}

void setAccent(uint8_t index) { theme = index % THEME_COUNT; }
int themeCount() { return THEME_COUNT; }
const char *themeName(int index) { return THEMES[(unsigned)index % THEME_COUNT].name; }
Color accent() { return THEMES[theme].accent; }
Color selCard() { return mix(SURFACE, accent(), 0.26f); }
Color toneColor(Tone t) { return t == T_OK ? GOOD : t == T_WARN ? WARN : t == T_ERROR ? BAD : accent(); }

Color mix(Color a, Color b, float t) {
  if (t <= 0) return a;
  if (t >= 1) return b;
  int k = (int)(t * 256);
  auto ch = [&](int sh) -> Color {
    int x = (a >> sh) & 255, y = (b >> sh) & 255;
    return (Color)((x * (256 - k) + y * k) >> 8) << sh;
  };
  return ch(16) | ch(8) | ch(0);
}

void rrect(int x, int y, int w, int h, int r, Color c) {
  if (w <= 0 || h <= 0) return;
  g->fillSmoothRoundRect(x, y, w, h, r, c);
}

int textW(const std::string &s, Font f) {
  g->setFont(&fonts[f]);
  return g->textWidth(s.c_str());
}

int capHeight(Font f) { return f <= F_BIG ? CAP[f] : 0; }

void text(const std::string &s, int x, int base, Color c, Font f, Align a) {
  g->setFont(&fonts[f]);
  g->setTextColor(c);
  g->setTextDatum(a == LEFT ? lgfx::baseline_left : a == CENTER ? lgfx::baseline_center : lgfx::baseline_right);
  g->drawString(s.c_str(), x, base);
}

void icon(char ic, int x, int y, Color c, bool big) {
  char s[2] = {ic, 0};
  bool extra = ic >= 'a';
  g->setFont(&fonts[big ? (extra ? F_ICONBIG2 : F_ICONBIG) : (extra ? F_ICON2 : F_ICON)]);
  g->setTextColor(c);
  g->setTextDatum(lgfx::top_left);
  g->drawString(s, x, y);
}

std::string fit(const std::string &s, int maxW, Font f) {
  if (textW(s, f) <= maxW) return s;
  std::string t = s;
  while (!t.empty()) {
    size_t n = t.size() - 1;
    while (n > 0 && ((unsigned char)t[n] & 0xC0) == 0x80) n--;
    t.erase(n);
    while (!t.empty() && t.back() == ' ') t.pop_back();
    if (textW(t + "…", f) <= maxW) break;
  }
  return t + "…";
}

std::vector<std::string> wrap(const std::string &s, int maxW, Font f) {
  std::vector<std::string> lines;
  size_t a = 0;
  while (a <= s.size()) {
    size_t nl = s.find('\n', a);
    if (nl == std::string::npos) nl = s.size();
    std::string line;
    size_t p = a;
    while (p < nl) {
      size_t sp = s.find(' ', p);
      if (sp == std::string::npos || sp > nl) sp = nl;
      std::string word = s.substr(p, sp - p);
      std::string cand = line.empty() ? word : line + " " + word;
      if (!line.empty() && textW(cand, f) > maxW) {
        lines.push_back(line);
        line = word;
      } else {
        line = cand;
      }
      p = sp + 1;
    }
    lines.push_back(line);
    a = nl + 1;
  }
  return lines;
}

void tile(const std::string &name, int x, int y, int size, Font f) {
  rrect(x, y, size, size, size * 3 / 10, tileColor(name));
  text(initial(name), x + size / 2, y + (size + CAP[f] + 1) / 2, WHITE, f, CENTER);
}

bool approach(float &v, float target, float k, float eps) {
  float d = target - v;
  if (fabsf(d) <= eps) {
    v = target;
    return false;
  }
  v += d * k;
  return true;
}

void header(const char *title, int battery, char status, Color statusColor) {
  if (title) {
    icon(IC_LEFT, 2, 3, TEXT3);
    text(title, 20, 17, TEXT, F_TITLE);
  } else {
    rrect(6, 3, 16, 16, 5, accent());
    icon(IC_BOLT, 6, 3, BG);
    text("Duma", 28, 17, TEXT, F_TITLE);
  }
  int bx = W - 8 - 22, by = 6;
  if (battery < 0) {
    if (status) icon(status, W - 24, 3, statusColor);
    return;
  }
  rrect(bx, by, 20, 10, 3, TEXT2);
  rrect(bx + 1, by + 1, 18, 8, 2, BG);
  g->fillRect(bx + 20, by + 3, 2, 4, TEXT2);
  int lw = std::max(2, (14 * battery + 50) / 100);
  g->fillRect(bx + 3, by + 3, lw, 4, battery < 15 ? BAD : battery < 30 ? WARN : TEXT);
  char b[8];
  snprintf(b, sizeof b, "%d%%", battery);
  text(b, bx - 4, 16, TEXT2, F_SMALL, RIGHT);
  if (status) icon(status, bx - 4 - textW(b, F_SMALL) - 22, 3, statusColor);
}

int keycapW(const char *key) { return key[0] == 1 ? 15 : std::max(15, textW(key, F_SMALL) + 8); }

int keycap(const char *key, int x, int y) {
  int w = keycapW(key);
  rrect(x, y, w, 13, 4, OUTLINE);
  rrect(x + 1, y + 1, w - 2, 11, 3, BG);
  if (key[0] == 1)
    icon(key[1], x, y - 2, TEXT2);
  else
    text(key, x + w / 2, y + 11, TEXT2, F_SMALL, CENTER);
  return w;
}

void hints(std::initializer_list<Hint> list, int x, int y) {
  for (auto &h : list) {
    x += keycap(h.key, x, y) + 4;
    if (h.label[0]) {
      text(h.label, x, y + 11, TEXT3, F_SMALL);
      x += textW(h.label, F_SMALL) + 9;
    } else {
      x -= 2;
    }
  }
}

void footer(std::initializer_list<Hint> list) {
  int total = -9;
  for (auto &h : list) total += keycapW(h.key) + (h.label[0] ? 4 + textW(h.label, F_SMALL) + 9 : 2);
  hints(list, (W - total) / 2, H - 15);
}

void scrollbar(int x, int y, int h, float pos, float view, float total) {
  if (total <= view) return;
  int th = std::max(10, (int)(h * view / total));
  int ty = y + (int)lroundf((h - th) * pos / (total - view));
  rrect(x, y, 2, h, 1, SURFACE2);
  rrect(x, ty, 2, th, 1, TEXT3);
}

void emptyState(char ic, Color c, const char *title, const std::string &body) {
  icon(ic, (W - 30) / 2, 30, c, true);
  text(title, W / 2, 80, TEXT, F_TITLE, CENTER);
  int y = 96;
  for (auto &l : wrap(body, W - 24, F_SMALL)) {
    text(l, W / 2, y, TEXT2, F_SMALL, CENTER);
    y += 14;
  }
}

bool drawList(ListAnim &an, int n, int &sel, float k, bool &fresh, RowFn row, void *ctx) {
  const int TOP = HEAD, VIEW = H - HEAD - FOOT;
  sel = std::max(0, std::min(n - 1, sel));
  bool moving = false;
  if ((int)an.focus.size() != n) {
    an.focus.assign(n, 0);
    fresh = true;
  }
  if (fresh) k = 1;
  for (int i = 0; i < n; i++) moving |= approach(an.focus[i], i == sel ? 1 : 0, k);

  // Keep the selected row, and a neighbour on each side, in view.
  float total = n * ROW + (ROW_SEL - ROW);
  float lo = sel * ROW + ROW_SEL + (sel < n - 1 ? ROW : 0) - VIEW;
  float hi = sel * ROW - (sel > 0 ? ROW : 0);
  an.scrollTo = std::max(lo, std::min(hi, an.scrollTo));
  an.scrollTo = std::max(0.0f, std::min(std::max(0.0f, total - VIEW), an.scrollTo));
  moving |= approach(an.scroll, an.scrollTo, k, 0.4f);

  g->setClipRect(0, TOP, W, VIEW);
  float y = TOP - an.scroll;
  for (int i = 0; i < n; i++) {
    float h = ROW + (ROW_SEL - ROW) * an.focus[i];
    int y0 = (int)lroundf(y), y1 = (int)lroundf(y + h);
    if (y1 > TOP && y0 < TOP + VIEW) row(ctx, i, y0, y1 - y0, an.focus[i]);
    y += h;
  }
  // Rows that run under the header or the footer fade out.
  for (int j = 0; j < 5; j++) {
    uint8_t alpha = 230 - j * 50;
    if (an.scroll > 0.5f) g->fillRectAlpha(0, TOP + j, W, 1, alpha, BG);
    if (an.scroll < total - VIEW - 0.5f) g->fillRectAlpha(0, TOP + VIEW - 1 - j, W, 1, alpha, BG);
  }
  g->clearClipRect();
  scrollbar(W - 4, TOP + 3, VIEW - 6, an.scroll, VIEW, total);
  return moving;
}

bool drawSheet(SheetAnim &an, bool open, float k, const std::string &title, const std::string &tileName, const std::string &right,
               const std::vector<MenuItem> &items, int &sel) {
  const int SHEET_HEAD = 29, MENU_ROW = 18, MENU_ROWS = 5;
  bool moving = false;
  int n = items.size();
  const int SHEET_H = SHEET_HEAD + MENU_ROW * std::max(2, std::min(n, MENU_ROWS)) + 2;  // as tall as its rows
  int y0 = H - (int)lroundf(SHEET_H * an.shown);
  g->fillRectAlpha(0, 0, W, H, (uint8_t)(170 * an.shown), BLACK);
  rrect(0, y0, W, SHEET_H + 14, 12, SURFACE);

  if (!tileName.empty()) {
    tile(tileName, 10, y0 + 5, 18, F_SMALL);
    text(right, W - 12, y0 + 19, TEXT3, F_SMALL, RIGHT);
    text(fit(title, W - 34 - 20 - textW(right, F_SMALL), F_TITLE), 34, y0 + 20, TEXT, F_TITLE);
  } else {
    text(right, W - 12, y0 + 19, TEXT3, F_SMALL, RIGHT);
    text(fit(title, W - 12 - 20 - textW(right, F_SMALL), F_TITLE), 12, y0 + 20, TEXT, F_TITLE);
  }
  g->drawFastHLine(10, y0 + SHEET_HEAD - 2, W - 20, SURFACE2);

  sel = std::max(0, std::min(n - 1, sel));
  if (sel < an.top) an.top = sel;
  if (sel > an.top + MENU_ROWS - 1) an.top = sel - MENU_ROWS + 1;
  an.top = std::max(0, std::min(std::max(0, n - MENU_ROWS), an.top));
  // While the sheet is still sliding in, its rows do not move on their own.
  float snapK = open && an.shown > 0.3f ? k : 1;
  moving |= approach(an.scroll, an.top, snapK);
  moving |= approach(an.hl, sel, snapK);

  int my = y0 + SHEET_HEAD;
  bool bar = n > MENU_ROWS;
  g->setClipRect(0, my, W, MENU_ROW * MENU_ROWS);
  rrect(6, my + (int)lroundf((an.hl - an.scroll) * MENU_ROW), W - 12 - (bar ? 6 : 0), MENU_ROW, 7, selCard());
  for (int i = 0; i < n; i++) {
    int ry = my + (int)lroundf((i - an.scroll) * MENU_ROW);
    if (ry + MENU_ROW <= my || ry >= my + MENU_ROW * MENU_ROWS) continue;
    const MenuItem &m = items[i];
    bool on = i == sel;
    Color c = m.danger ? BAD : on ? TEXT : TEXT2;
    icon(m.icon, 12, ry + 1, m.danger ? BAD : on ? accent() : TEXT3);
    text(m.label, 36, ry + 14, c, F_BODY);
  }
  g->clearClipRect();
  if (bar) scrollbar(W - 7, my + 3, MENU_ROW * MENU_ROWS - 6, an.scroll, MENU_ROWS, n);
  return moving;
}

void drawDialog(const Dialog &d, float shown) {
  g->fillRectAlpha(0, 0, W, H, (uint8_t)(185 * shown), BLACK);
  const int cw = 220, cx = (W - cw) / 2;
  auto lines = wrap(d.body, cw - 24, F_SMALL);
  if (lines.size() > 4) {
    lines.resize(4);
    lines[3] = fit(lines[3] + " …", cw - 24, F_SMALL);
  }
  if (lines.size() == 1 && lines[0].empty()) lines.clear();
  const int pad = lines.size() > 3 ? 7 : 10, lineH = lines.size() > 3 ? 13 : 14;
  int ch = pad + 30 + 4 + (int)lines.size() * lineH + 8 + 22 + pad;
  int cy = (H - ch) / 2 + (int)lroundf((1 - shown) * 14);
  rrect(cx - 1, cy - 1, cw + 2, ch + 2, 13, SURFACE2);
  rrect(cx, cy, cw, ch, 12, SURFACE);

  Color c = toneColor(d.tone);
  icon(d.icon ? d.icon : IC_INFO, cx + 12, cy + pad, c, true);
  text(fit(d.title, cw - 62, F_TITLE), cx + 50, cy + pad + 21, TEXT, F_TITLE);
  int y = cy + pad + 30 + 4 + 11;
  for (auto &l : lines) {
    text(l, cx + 12, y, TEXT2, F_SMALL);
    y += lineH;
  }
  int by = cy + ch - pad - 22;
  int x = cx + cw - 12 - buttonW(d.yes);
  bool yes = d.no.empty() || d.focusYes;
  button(d.yes, x, by, yes, c);
  if (!yes && d.tone == T_ERROR) text(d.yes, x + buttonW(d.yes) / 2, by + 16, BAD, F_BODY, CENTER);
  if (!d.no.empty()) button(d.no, x - 8 - buttonW(d.no), by, !d.focusYes, TEXT);
}

bool drawToast(char ic, std::string &note, uint32_t start, uint32_t now) {
  if (note.empty()) return false;
  const uint32_t LIFE = 1700;
  uint32_t age = now - start;
  if (age >= LIFE) {
    note.clear();
    return true;  // one more frame without it
  }
  float t = std::min(1.0f, std::min(age / 110.0f, (LIFE - age) / 150.0f));
  t = 1 - (1 - t) * (1 - t);
  int w = textW(note, F_SMALL) + 20 + (ic ? 18 : 0);
  int x = (W - w) / 2, y = H - 25 + (int)lroundf((1 - t) * 28);
  rrect(x - 1, y - 1, w + 2, 24, 12, OUTLINE);
  rrect(x, y, w, 22, 11, SURFACE2);
  if (ic) icon(ic, x + 7, y + 3, TEXT);
  text(note, x + (ic ? 28 : 10), y + 15, TEXT, F_SMALL);
  return true;
}

}  // namespace kit
