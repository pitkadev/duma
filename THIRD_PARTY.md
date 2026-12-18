# Third-party parts

| Part | Where | License |
|---|---|---|
| [edge-tts](https://github.com/rany2/edge-tts) | how `src/tts.h` talks to Microsoft's read-aloud voices, and the token in `src/edgetoken.h` (ported from its `drm.py`) | LGPL-3.0 ([LICENSES/LGPL-3.0.txt](LICENSES/LGPL-3.0.txt), which builds on [LICENSES/GPL-3.0.txt](LICENSES/GPL-3.0.txt)) |
| [minimp3](https://github.com/lieff/minimp3) | MP3 decoder, `src/minimp3.h` | CC0 1.0 |
| [LovyanGFX](https://github.com/lovyan03/LovyanGFX) | display driver and QR codes, fetched by PlatformIO | FreeBSD (BSD-2-Clause) |
| [ArduinoJson](https://github.com/bblanchon/ArduinoJson) | JSON, fetched by PlatformIO | MIT |
| [Noto Sans](https://fonts.google.com/noto/specimen/Noto+Sans) | text, rendered into `kit/fonts.h` and `src/font_chat.h` | SIL Open Font License 1.1 |
| [Material Symbols Rounded](https://github.com/google/material-design-icons) | icons, rendered into `kit/fonts.h` and `kit/fonts_shop.h` | Apache License 2.0 |
| Arduino core for ESP32 / ESP-IDF | framework, fetched by PlatformIO | LGPL 2.1 / Apache 2.0 |

Online services Duma talks to (chosen by you): the chat API you set up, Groq for voice input,
Microsoft's read-aloud voices and Google Translate's voice. Their own terms apply.

## edge-tts

edge-tts by rany and contributors, licensed under the GNU Lesser General Public License v3
(all of it except `srt.py`, which is MIT). Duma's `src/tts.h` and `src/edgetoken.h` are under the
same license; their full source is this repository, so you can change them and build Duma again.
