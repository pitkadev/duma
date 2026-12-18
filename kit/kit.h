// The look of Duma, shared with the Pusk launcher, Pult and Efir: colours, fonts, icons and the small
// parts every screen is built from (header, key hints, dialogs, toasts). Portable: it draws into
// a LovyanGFX sprite and builds on a PC as well.
#pragma once
#include <stdint.h>

#include <initializer_list>
#include <string>
#include <vector>

#define LGFX_USE_V1
#include <LovyanGFX.hpp>

#include "icons.h"

namespace kit {

static const int W = 240, H = 135;
static const int HEAD = 22, FOOT = 17;  // height of the header and of the key hints at the bottom

// Colours are 0xRRGGBB; LovyanGFX reads a uint32_t as RGB888 (and an int as RGB565, so every
// colour has to stay typed).
typedef uint32_t Color;

static const Color BG = 0x000000, SURFACE = 0x0E1116, SURFACE2 = 0x181C24, OUTLINE = 0x272D38;
static const Color TEXT = 0xC4CAD3, TEXT2 = 0x8A93A0, TEXT3 = 0x586270;
static const Color GOOD = 0x34B565, WARN = 0xD29E1C, BAD = 0xD85656, BLACK = 0x000000, WHITE = 0xD6DAE0;

enum Font : uint8_t { F_SMALL, F_BODY, F_TITLE, F_BIG, F_ICON, F_ICONBIG, F_ICON2, F_ICONBIG2, F_COUNT };
enum Align : uint8_t { LEFT, CENTER, RIGHT };
enum Tone : uint8_t { T_ACCENT, T_OK, T_WARN, T_ERROR };

extern LGFX_Sprite *g;  // the canvas everything is drawn into

void begin(LGFX_Sprite *canvas);
// A second set of icons (codes from 'a'), for the program that has more of them.
void extraIcons(const uint8_t *small, size_t smallLen, const uint8_t *big, size_t bigLen);

// Backlight for brightness setting 0..4.
uint8_t backlightLevel(uint8_t setting);

// The colour theme: one accent colour chosen in the launcher's settings.
void setAccent(uint8_t index);
int themeCount();
const char *themeName(int index);
Color accent();
Color selCard();  // background of the selected row
Color toneColor(Tone t);

Color mix(Color a, Color b, float t);
void rrect(int x, int y, int w, int h, int r, Color c);
int textW(const std::string &s, Font f);
int capHeight(Font f);
// base is the text baseline.
void text(const std::string &s, int x, int base, Color c, Font f, Align a = LEFT);
// x, y: top left of the icon's cell (16 px, big: 30 px).
void icon(char ic, int x, int y, Color c, bool big = false);
// Cuts s to maxW pixels, ending with an ellipsis.
std::string fit(const std::string &s, int maxW, Font f);
std::vector<std::string> wrap(const std::string &s, int maxW, Font f);

// An app's tile: a coloured square with the first letter of its name.
void tile(const std::string &name, int x, int y, int size, Font f);
// Moves v towards target; k is the share of the way covered in this frame. True while moving.
bool approach(float &v, float target, float k, float eps = 0.01f);

// The top line: a page title with a back arrow, or (title == nullptr) the app name. On the
// right the battery, and before it one status icon if given.
void header(const char *title, int battery, char status = 0, Color statusColor = WARN);

// A key hint: a keycap and what the key does. A key starting with '\1' is an icon.
struct Hint {
  const char *key, *label;
};
extern const char K_UP[], K_DOWN[], K_LEFT[], K_RIGHT[];
int keycapW(const char *key);
int keycap(const char *key, int x, int y);
void hints(std::initializer_list<Hint> list, int x, int y);
void footer(std::initializer_list<Hint> list);

void scrollbar(int x, int y, int h, float pos, float view, float total);
void emptyState(char ic, Color c, const char *title, const std::string &body);

// The main list of both programs: rows between the header and the key hints, the selected one
// taller. row() draws row i at y, h pixels high; f runs from 0 (plain) to 1 (selected) as the
// selection moves.
static const int ROW = 20, ROW_SEL = 36;
struct ListAnim {
  std::vector<float> focus;
  float scroll = 0, scrollTo = 0;
};
typedef void (*RowFn)(void *ctx, int i, int y, int h, float f);
// k: share of every movement done in this frame (1: jump). sel is kept inside the list. Sets
// fresh when the number of rows changed, so the caller can drop its other animations too.
bool drawList(ListAnim &an, int n, int &sel, float k, bool &fresh, RowFn row, void *ctx);

// A menu that slides up from below: a title line, then rows with icons.
struct MenuItem {
  char icon;
  std::string label;
  int action;  // the program's own code
  bool danger;
};
struct SheetAnim {
  float shown = 0, hl = 0, scroll = 0;
  int top = 0;
};
// open: the menu is the active thing (else it is sliding away). tileName: draw that app's tile
// before the title; right: small text at the right of the title line.
bool drawSheet(SheetAnim &an, bool open, float k, const std::string &title, const std::string &tileName, const std::string &right,
               const std::vector<MenuItem> &items, int &sel);

struct Dialog {
  char icon = 0;
  Tone tone = T_ACCENT;
  std::string title, body;
  std::string yes, no;  // button labels; with an empty "no" it is a message with one button
  bool focusYes = true;
  int action = 0;       // what "yes" does: the program's own code
};
// shown: 0 hidden .. 1 fully there (it slides in over a darkened screen).
void drawDialog(const Dialog &d, float shown);

// A short note at the bottom of the screen. Clears text when its time is over; true while it
// is on the screen.
bool drawToast(char ic, std::string &text, uint32_t start, uint32_t now);

}  // namespace kit
