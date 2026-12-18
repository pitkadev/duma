<p align="center">
  <img src="docs/banner.png" alt="Duma: AI chat that listens and talks, for M5Stack Cardputer ADV" width="100%">
</p>

<p align="center">
  <a href="https://github.com/pitkadev/duma/releases/latest"><img src="https://img.shields.io/github/v/release/pitkadev/duma?style=flat-square&color=5aa9ff" alt="Latest release"></a>
  <img src="https://img.shields.io/badge/device-Cardputer%20ADV-ff9a3d?style=flat-square" alt="Cardputer ADV">
  <img src="https://img.shields.io/badge/AI-Groq%20%7C%20OpenAI%20%7C%20OpenRouter%20%7C%20your%20own-3ddc97?style=flat-square" alt="Groq, OpenAI, OpenRouter or your own server">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT%20%2B%20LGPL--3.0-b197fc?style=flat-square" alt="MIT and LGPL-3.0"></a>
</p>

<p align="center">
  <b>Ask anything on your Cardputer: type it, or hold a key and say it.<br>
  The answer appears on the screen and Duma reads it aloud in a natural voice.</b>
</p>

---

## ✨ How it works

<img src="docs/demo.gif" alt="Duma demo" align="right" width="360">

1. **Set it up from your phone**: scan the QR code on the screen, paste an API key, pick your Wi-Fi.
2. **Type** a question and press **Enter**, or **hold Opt** and say it.
3. The answer **streams in** as the model writes it.
4. Duma **reads it aloud** with a neural voice. Any key stops it.
5. The chat is kept on the SD card: next time you go on where you left off.

One free [Groq](https://console.groq.com/keys) key is enough for everything: the chat and the
voice input. Or bring your OpenAI or OpenRouter key, or point Duma at your own server.

<br clear="right">

## 🎛️ Features

|  |  |
|---|---|
| 💬 **Streaming chat** | Answers appear while they are written. Long chats scroll; the chat survives a restart |
| 🎙️ **Voice input** | Hold **Opt**, speak, let go: Groq Whisper turns it into text. Up to 30 s with an SD card |
| 🔊 **Natural voice** | Microsoft's neural voices (Ava, Andrew, Emma, Brian) read answers aloud, in most languages. Google's voice as the fallback |
| 📱 **Phone setup** | A QR code joins your phone to Duma; a settings page opens by itself. No app, no cable, no compiling |
| 🔑 **Any service** | Groq, OpenAI, OpenRouter, Featherless, or any OpenAI-compatible address (Ollama, LM Studio…). A key is kept for each |
| 🔒 **Keys stay put** | Nothing is built into the firmware. Keys live in the device's own memory and are never shown again |
| ⌨️ **Made for the keyboard** | One menu (Tab) for everything, shortcuts for the rest. Russian letters on the same keys if you want them |
| 🎨 **Easy on the battery** | Dark look; under [Pusk](https://github.com/pitkadev/pusk) it takes the launcher's colour and brightness |

<p align="center"><img src="docs/screens.png" alt="Duma screens" width="100%"></p>

## 🚀 Install

You need an **M5Stack Cardputer ADV**. A **microSD card** is recommended (the chat history and
longer voice input).

Choose whichever way suits you:

<details open>
<summary><b>M5Burner</b> (easiest)</summary>

1. Open [M5Burner](https://docs.m5stack.com/en/download) and go to the **Cardputer** section.
2. Search for **Duma** and click **Download**, then **Burn**.

   *The M5Burner listing is waiting for M5Stack's review. Until then, use one of the other ways.*

> ⚠️ Burning writes the whole flash: it replaces your current launcher. To keep a launcher, use Pusk below.

</details>

<details>
<summary><b>With Pusk</b> (or another launcher)</summary>

1. Download `Duma-x.y.z.bin` from the [latest release](https://github.com/pitkadev/duma/releases/latest).
2. Copy it to the `apps` folder of the SD card as `Duma.bin`.
3. Start it from the list. *Exit to launcher* in Duma's menu goes back.

</details>

<details>
<summary><b>Web flasher</b> (Chrome or Edge, nothing to install)</summary>

1. Download `Duma-x.y.z-full.bin` from the [latest release](https://github.com/pitkadev/duma/releases/latest).
2. Open [ESP Tool](https://espressif.github.io/esptool-js/), click **Connect** and pick the Cardputer.
3. Set **Flash Address** to `0x0`, choose the file and click **Program**.
4. When it's done, switch the Cardputer off and on.

> ⚠️ The full image replaces whatever is on the device, your launcher included.

</details>

<details>
<summary><b>esptool</b> (command line)</summary>

```sh
esptool.py --chip esp32s3 write_flash 0x0 Duma-x.y.z-full.bin
```

</details>

If the Cardputer doesn't show up on USB, hold the **G0** button while you plug the cable in.

## 📖 Guide

### Setting up

You need **one key**. The easiest is a free Groq key: sign in at
[console.groq.com/keys](https://console.groq.com/keys) and click **Create API Key**. Have it
ready on your phone (copy it to the clipboard).

On the first start Duma opens **Phone setup**:

1. Scan the QR code with the phone camera. The phone joins Duma's own Wi-Fi (`Duma-XXXX`; the
   password is on the screen if you'd rather type it).
2. The settings page opens by itself. If it doesn't, open `http://192.168.4.1`.
3. Pick your home Wi-Fi and type its password, choose the service, paste the key, **Save**.
4. Duma joins your Wi-Fi. Ask away!

**Tab → Set up from phone** opens it again whenever you want to change something. While Duma is
on your home Wi-Fi, the same page also answers at Duma's address there, so the phone can stay
online (handy for copying keys).

<details>
<summary><b>Other ways to set it up</b></summary>

- **A file on the SD card**: write `/duma/duma.json` (start from
  [duma.example.json](duma.example.json)) and start Duma. It takes the settings and **deletes
  the file**, so the keys don't stay on the card.
- **Over USB**: `python3 tools/duma.py setup` asks for the Wi-Fi and the keys and sends them
  (needs `pip install pyserial`).
- **On the keyboard**: Tab → *API key*, *Model*, *Wi-Fi*… Keys are long, so the phone is easier.

</details>

### Services

| Service | Get a key | Default model | Good to know |
|---|---|---|---|
| **Groq** | [console.groq.com/keys](https://console.groq.com/keys) | `openai/gpt-oss-120b` | free tier, very fast; the same key does voice input |
| **OpenAI** | [platform.openai.com/api-keys](https://platform.openai.com/api-keys) | `gpt-4.1-mini` | paid |
| **OpenRouter** | [openrouter.ai/keys](https://openrouter.ai/keys) | `openai/gpt-4.1-mini` | hundreds of models, some free |
| **Featherless** | [featherless.ai](https://featherless.ai/account/api-keys) | `deepseek-ai/DeepSeek-V4-Flash` | open models, subscription |
| **Custom** | your server's, if any | any | an OpenAI-compatible `/v1/chat/completions` address; `http://` works for a server in your own network |

Voice input always goes through Groq Whisper. With another chat service, add a Groq key as the
**voice input key** (the setup page asks for it).

### Keys

| Key | What it does |
|---|---|
| `Enter` | send |
| **hold** `Opt` | talk: speak while you hold it, let go to send it to the input line |
| `Tab` | the menu |
| `` ` `` (Esc) | stop an answer or the voice |
| `Fn` + `;` `.` | scroll the chat (`Fn` + `,` `/`: by pages) |
| `Fn` + `R` | read the last answer again |
| `Fn` + `V` | reading answers aloud: on / off |
| `Fn` + `-` `=` | volume |
| `Fn` + Esc | exit to the launcher |
| **hold** `Tab` | English / Russian letters (when *Russian letters* is on) |

You can also type commands: `/new`, `/setup`, `/model NAME`, `/key KEY`, `/groq KEY`, `/wifi`,
`/vol 0-10`, `/speed 100-200`, `/say TEXT`, `/help`.

### The menu (Tab)

| Entry | Values |
|---|---|
| Read answers | on / off |
| Voice | Ava, Andrew, Emma, Brian (Microsoft), Google. **Enter** plays a sample |
| Speech speed | 100–200 % |
| Volume | ten steps |
| Read last answer · New chat | |
| Set up from phone | the QR code and the settings page |
| AI service · Model · API key · Voice input key | change them here, or from the phone |
| Wi-Fi | pick a network |
| Russian letters | a second layout on the same keys, switched by holding Tab |
| Keys | the key help |
| Exit to launcher | back to Pusk |

## 🛠️ Troubleshooting

| Problem | Fix |
|---|---|
| **The setup page doesn't open** | Open `http://192.168.4.1` in the phone's browser. Some phones ask to "stay connected" to a Wi-Fi without internet: say yes. |
| **"No API key yet"** | Tab → *Set up from phone*, and paste the key there. |
| **"Error 401"** | The key is wrong, or belongs to another service than the one chosen. |
| **"Error 404" / "model not found"** | The model name doesn't exist at that service: Tab → *Model*, or pick it on the setup page. |
| **"Voice input needs a Groq key"** | Add a Groq key (free) on the setup page. |
| **"Too quiet to hear anything"** | Speak closer to the Cardputer, and keep holding Opt until you finish. |
| **Voice input is only a few seconds** | Insert an SD card: without one, the recording has to fit into memory. |
| **The voice sounds robotic** | That's the Google fallback: the Microsoft voice didn't answer. It usually comes back on the next answer. |

## 🔒 Privacy

- Your messages go to the chat service you chose, voice recordings go to Groq, and the answers
  that are read aloud go to Microsoft's (or Google's) online voice. Nothing else leaves the device.
- Keys and Wi-Fi passwords are kept in the Cardputer's own memory (NVS), never on the SD card,
  and the setup page never shows them again.
- The chat is kept in `/duma/chat.txt` on the SD card. **Tab → New chat** clears it.
- The setup Wi-Fi is open only while the setup screen is, and has a new random password each time.

The Microsoft voices are the ones the Edge browser reads pages with. That is not an official API
and may stop working some day; Duma then falls back to Google's voice.

## 🧑‍💻 For developers

<details>
<summary><b>Building</b></summary>

You need [PlatformIO](https://platformio.org/).

```sh
pio run                 # .pio/build/duma/firmware.bin
tools/release.sh        # the app and the full image into dist/
```

</details>

<details>
<summary><b>The USB console</b></summary>

Duma answers line commands on the USB serial port. `tools/duma.py` speaks them (needs `pyserial`):

```
tools/duma.py setup [duma.json]       settings: asked here, or from a file
tools/duma.py shot out.png            a screenshot
tools/duma.py shotin MS out.png CMD   a screenshot MS after CMD starts (also while busy)
tools/duma.py "!state"                what is set (never the keys)
tools/duma.py "!key tab . enter"      press keys
tools/duma.py "any text"              typed and sent
```

`tools/mkdocs.py` makes the pictures of this README from screenshots in `docs/shots/`.

</details>

<details>
<summary><b>Project layout</b></summary>

| Path | What |
|---|---|
| `src/main.cpp` | the app: screens, keyboard, chat API, settings, menu, USB console |
| `src/portal.h` | phone setup: Duma's Wi-Fi, the captive portal and the settings page |
| `src/voice.h` | microphone and speaker (ES8311), voice input through Groq Whisper |
| `src/tts.h`, `src/edgetoken.h` | reading aloud: Microsoft's voices, Google's as the fallback, MP3 decoding |
| `src/certs.h` | root certificates of the services |
| `kit/` | the UI kit shared with Pusk, Pult and Efir; fonts and icons (made by `tools/mkfonts.py`) |
| `src/font_chat.h` | the chat font (made by `tools/mkfont_chat.py`) |

</details>

## 📋 Status

Duma is tested on the **Cardputer ADV**: phone setup, the chat with Groq, voice input, reading
aloud, the menu and every screen. The other services use the same OpenAI-compatible API. The
original Cardputer has a different microphone and speaker and is not supported. If something
doesn't work, please [open an issue](https://github.com/pitkadev/duma/issues).

## 📄 License

[MIT](LICENSE) © Pitkadev OÜ, except `src/tts.h` and `src/edgetoken.h`: their Microsoft voice
client follows [edge-tts](https://github.com/rany2/edge-tts) and is under the LGPL-3.0
([LICENSES/](LICENSES)). Third-party parts are listed in [THIRD_PARTY.md](THIRD_PARTY.md).
Duma is not affiliated with M5Stack, Groq, OpenAI, OpenRouter, Microsoft or Google.

<p align="center">
  <sub>Made with ☕ in Tallinn by <a href="https://pitkadev.ee">PitkaDev</a></sub><br>
  <sub><i>Duma</i> means "a thought" in Russian.</sub>
</p>
