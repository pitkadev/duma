<p align="center">
  <img src="docs/screens.png" alt="Duma on the Cardputer ADV: the chat, an answer, phone setup, the menu and the keys" width="100%">
</p>

<p align="center">
  <a href="https://github.com/pitkadev/duma/releases/latest"><img src="https://img.shields.io/github/v/release/pitkadev/duma?style=flat-square&color=5aa9ff" alt="Latest release"></a>
  <img src="https://img.shields.io/badge/device-Cardputer%20ADV-ff9a3d?style=flat-square" alt="Cardputer ADV">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT%20%2B%20LGPL--3.0-b197fc?style=flat-square" alt="MIT and LGPL-3.0"></a>
</p>

<p align="center">
  <b>Duma: talk to AI models on the M5Stack Cardputer ADV.<br>
  Type or hold a key and speak; Duma answers on screen and reads the answer aloud.</b>
</p>

---

## ✨ What it is

Duma is a chat app for the Cardputer ADV. It works with any OpenAI-compatible chat service:
**Groq** (free key, the default), **OpenAI**, **OpenRouter**, **Featherless**, or your own server
(Ollama, LM Studio, vLLM…).

You set it up from your phone in a minute: Duma shows a QR code, your phone joins it and gets a
settings page. No keys are built into the firmware and nothing has to be compiled.

## 🎛️ Features

|  |  |
|---|---|
| 💬 **Chat** | Answers appear while they are written; long chats scroll. The chat is kept on the SD card and goes on after a restart |
| 🎙️ **Voice input** | Hold **Opt**, speak, let go: Groq Whisper turns it into text (up to 30 s with an SD card) |
| 🔊 **Read aloud** | Microsoft's neural voices (Ava, Andrew, Emma, Brian: they speak most languages), Google's voice as the fallback |
| 📱 **Phone setup** | QR code → settings page: Wi-Fi, service, key, model, voice. Keys never come back to the page |
| 🔑 **Many services** | Groq, OpenAI, OpenRouter, Featherless or any OpenAI-compatible address, a key kept for each |
| ⌨️ **Keyboard** | A real keyboard, a menu for everything else (Tab), Russian letters on the same keys if you want them |
| 🎨 **Looks** | Dark and easy on the battery; under [Pusk](https://github.com/pitkadev/pusk) it takes the launcher's colour and brightness |

## 📦 Install

Download from [Releases](https://github.com/pitkadev/duma/releases/latest):

- **With [Pusk](https://github.com/pitkadev/pusk)** (or another launcher): copy `Duma-x.y.z.bin` to
  `/apps` on the SD card as `Duma.bin` and start it from the list. *Exit to launcher* in the menu
  goes back.
- **On its own**: flash `Duma-x.y.z-full.bin` at `0x0` with M5Burner, esptool or a web flasher.

An SD card is recommended: the chat and voice recordings live in `/duma` on it.

## 🚀 Set up

You need **one key**. The easiest: a free Groq key from
[console.groq.com/keys](https://console.groq.com/keys). It works for the chat *and* for voice input.

On the first start Duma opens **Phone setup**:

1. Scan the QR code with the phone camera (or join the Wi-Fi `Duma-XXXX` with the password shown).
2. The settings page opens by itself (if not, open `http://192.168.4.1`).
3. Pick your home Wi-Fi, the service, paste the key, **Save**. Duma joins your Wi-Fi and you can ask.

Tab → *Set up from phone* opens it again any time. While Duma is on your home Wi-Fi the same page
also answers at Duma's address there, so the phone can stay online.

### Other ways to set it up

- **A file on the SD card**: put `/duma/duma.json` on the card (see [duma.example.json](duma.example.json))
  and start Duma. It takes the settings and deletes the file, so the keys do not stay on the card.
- **Over USB**: `python3 tools/duma.py setup` asks for the Wi-Fi and the keys and sends them
  (`pip install pyserial`).
- **On the keyboard**: Tab → *API key*, *Model*, *Wi-Fi*… (keys are long, the phone is easier).

### Services

| Service | Key | Default model | Notes |
|---|---|---|---|
| Groq | [console.groq.com/keys](https://console.groq.com/keys) | `openai/gpt-oss-120b` | free tier; the same key does voice input |
| OpenAI | [platform.openai.com/api-keys](https://platform.openai.com/api-keys) | `gpt-4.1-mini` | paid |
| OpenRouter | [openrouter.ai/keys](https://openrouter.ai/keys) | `openai/gpt-4.1-mini` | hundreds of models, some free |
| Featherless | [featherless.ai](https://featherless.ai/account/api-keys) | `deepseek-ai/DeepSeek-V4-Flash` | open models, subscription |
| Custom | your server's | any | an OpenAI-compatible `/v1/chat/completions` address; `http://` works for a server in your own network |

Voice input always goes through Groq Whisper: with another chat service, add a Groq key as the
*voice input key*.

## ⌨️ Keys

| Key | |
|---|---|
| Enter | send |
| **hold Opt** | talk: speak while you hold it |
| Tab | menu: voice, speed, volume, service, model, keys, Wi-Fi… |
| Esc (\`) | stop an answer or the voice |
| Fn + `;` `.` / `,` `/` | scroll the chat / by pages |
| Fn + R | read the last answer again |
| Fn + V | reading answers aloud on / off |
| Fn + `-` `=` | volume |
| Fn + Esc | exit to the launcher |
| hold Tab | English / Russian letters (when *Russian letters* is on) |

Typed commands: `/new` (new chat), `/setup`, `/model NAME`, `/key KEY`, `/groq KEY`, `/wifi`,
`/vol 0-10`, `/speed 100-200`, `/say TEXT`, `/help`.

## 🔒 Privacy

Your messages go to the chat service you chose; voice recordings go to Groq; answers that are read
aloud go to Microsoft's (or Google's) online voice. The keys and Wi-Fi passwords are kept in the
Cardputer's own memory (NVS), never on the SD card and never shown on the setup page.

The Microsoft voices are the ones the Edge browser reads pages with; this is not an official API
and may stop working some day. Duma then falls back to Google's voice.

## 🔧 Build

```sh
git clone https://github.com/pitkadev/duma
cd duma
pio run                 # .pio/build/duma/firmware.bin
tools/release.sh        # dist/: the app and the full image
```

- `tools/duma.py`: the USB console: `setup`, `shot`, `!mem`, `!state`, `!key …`
- `tools/mkfonts.py`, `tools/mkfont_chat.py`: render the fonts and icons into `kit/` and `src/font_chat.h`
- `tools/edgetoken_test.cpp`: checks the Microsoft voice token against edge-tts on a PC

## 📄 License

MIT, © 2026 Pitkadev OÜ, except `src/tts.h` and `src/edgetoken.h`: their Microsoft voice client
follows [edge-tts](https://github.com/rany2/edge-tts) and is under the LGPL-3.0
([LICENSES/](LICENSES)). The other parts Duma is built from keep their own licenses: see
[THIRD_PARTY.md](THIRD_PARTY.md).
