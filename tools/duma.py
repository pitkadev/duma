#!/usr/bin/env python3
"""Talk to Duma over USB (needs pyserial: pip install pyserial).

  duma.py setup                 asks for the Wi-Fi and the keys here and sends them to Duma
  duma.py setup duma.json       sends a settings file (the same keys as /duma/duma.json on the card)
  duma.py shot [OUT.png]        screenshot
  duma.py shotin MS OUT.png CMD a screenshot MS after CMD starts (also while Duma is busy)
  duma.py "!mem" | "!state"     state (never shows the keys)
  duma.py "!key fn. enter"      key presses: enter esc tab tabhold bs fn<key>, or text
  duma.py "any text"            sent as typed, then Enter
"""
import getpass, glob, json, sys, time, zlib, struct

import serial


def open_port():
    ports = sorted(glob.glob("/dev/ttyACM*"))
    if not ports:
        sys.exit("Cardputer not found on USB")
    s = serial.Serial(ports[0], 115200, timeout=3)
    time.sleep(0.1)
    s.reset_input_buffer()
    return s


def line(s):
    l = s.readline()
    if not l:
        sys.exit("no answer (is Duma running?)")
    return l.decode(errors="replace").strip()


def png(path, w, h, raw):
    rows = b""
    for y in range(h):
        rows += b"\0"
        for x in range(w):
            v = (raw[(y * w + x) * 2] << 8) | raw[(y * w + x) * 2 + 1]
            r, g, b = (v >> 11) & 31, (v >> 5) & 63, v & 31
            rows += bytes(((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2)))
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    open(path, "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                           + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


PROVIDERS = ["Groq", "OpenAI", "OpenRouter", "Featherless", "Custom"]


def ask_settings():
    """Asks on the terminal; empty answers leave what Duma has."""
    cfg = {}
    ssid = input("Wi-Fi network (empty: keep): ").strip()
    if ssid:
        cfg["wifi"] = [{"ssid": ssid, "pass": getpass.getpass("Wi-Fi password: ")}]
    print("AI services: " + ", ".join(f"{i + 1}. {p}" for i, p in enumerate(PROVIDERS)))
    p = input("Service number (empty: keep): ").strip()
    if p:
        cfg["provider"] = PROVIDERS[int(p) - 1]
        if cfg["provider"] == "Custom":
            cfg["api_url"] = input("API address (OpenAI-compatible chat completions): ").strip()
    key = getpass.getpass("API key (hidden, empty: keep): ").strip()
    if key:
        cfg["api_key"] = key
    model = input("Model (empty: the service's default): ").strip()
    if model:
        cfg["model"] = model
    groq = getpass.getpass("Groq key for voice input (hidden, empty: keep or use the Groq key above): ").strip()
    if groq:
        cfg["groq_key"] = groq
    return cfg


def read_shot(s, path):
    hdr = line(s).split()
    for _ in range(300):   # chat lines and logs come first
        if hdr and hdr[0] == "SHOT":
            break
        hdr = line(s).split()
    if not hdr or hdr[0] != "SHOT":
        sys.exit(" ".join(hdr))
    w, h, n = map(int, hdr[1:4])
    raw = b""
    while len(raw) < n:
        c = s.read(n - len(raw))
        if not c:
            sys.exit("screenshot cut short")
        raw += c
    png(path, w, h, raw)


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    op, args = sys.argv[1], sys.argv[2:]
    if op == "setup":
        cfg = json.load(open(args[0])) if args else ask_settings()
        s = open_port()
        s.write(("!cfg " + json.dumps(cfg, ensure_ascii=False) + "\n").encode())
        for _ in range(50):
            l = line(s)
            if l in ("OK", "ERR json"):
                print("Duma: settings saved" if l == "OK" else "Duma did not take the settings: " + l)
                return
        sys.exit("no answer from Duma")
    s = open_port()
    if op == "shot":
        s.write(b"!shot\n")
        read_shot(s, args[0] if args else "shot.png")
    elif op == "shotin":
        # a screenshot MS after CMD starts, even while Duma listens, answers or speaks
        s.write(f"!shotin {args[0]}\n".encode())
        s.write((" ".join(args[2:]) + "\n").encode())
        s.timeout = 60
        read_shot(s, args[1])
    else:
        s.write((" ".join([op] + args) + "\n").encode())
        if not op.startswith("!"):
            return
        print(line(s))
        # some commands answer with several lines
        s.timeout = 1.5
        while True:
            try:
                l = s.readline()
            except serial.SerialException:  # the app went away (quit)
                break
            if not l:
                break
            print(l.decode(errors="replace").rstrip())


if __name__ == "__main__":
    main()
