[🇧🇷 Português](README.md) · 🇺🇸 English

# Brisa Heroes Remote

**Heroes of Might and Magic III** through [VCMI](https://vcmi.eu) (free engine, 1.7.5) running **entirely on a home
server** (Docker). A lightweight client receives the screen as H.264 video + Opus sound and sends back the touches.
Made for the Brisa OS tablet (Allwinner A13, single core), where an AI turn took ~10 s: on the server, the AI has a
real processor.

Part of **[Brisa OS](https://github.com/Brisa-OS/brisa-os)**. It reuses the BTL1 protocol and the server of the
Brisa Browser ([`brisa-tela`](https://github.com/Brisa-OS/brisa-tela)) without changing them. Full design (in
Portuguese): [`docs/desenho.md`](docs/desenho.md).

## The game data is yours

VCMI is free software, but **the Heroes III files are not**. This repository, the Brisa store and the system image
**contain no game data at all**. You need the original game (*Shadow of Death* or *Complete*, from CD or
[GOG](https://www.gog.com/en/game/heroes_of_might_and_magic_3_complete_edition); the *HD Edition* does not work) and
copy its `Data`, `Maps` and `Mp3` folders to **your own** server with `servidor/carrega-dados.sh`.

## Parts

| Folder | Contents |
|---|---|
| `servidor/` | `Dockerfile` (builds VCMI 1.7.5; Debian + Xvfb + PulseAudio + GStreamer), `heroes-servidor.py`, compose file, Docker firewall, deploy and data-loading scripts |
| `cliente/` | `heroes-remoto` app (C: X11 + cairo + GLES2), automatic test and virtual finger (uinput) |
| `loja/`, `buildroot/` | Brisa store recipe and Buildroot package |

Touch: **tap** = click; **hold** = right button (info, as in the original); **drag** = scroll the map; **≡** in the
corner = menu. If Wi-Fi drops, the game keeps going on the server and the app reconnects on its own. The server is
reachable only from the tablet and your PC, and the container opens no outgoing connections.

## Hardware

Brisa OS was built and tested on **one specific device**. Other hardware needs adapting (the DTS, U-Boot, drivers
and touch calibration are this tablet's), but the interface, the store and the apps do not depend on it: see
[which tablets are most likely to work](https://github.com/Brisa-OS/brisa-os/blob/main/docs/en/compatibility.md) and
[how to port it](https://github.com/Brisa-OS/brisa-os/blob/main/docs/en/porting.md).

| Item | Part |
|---|---|
| Tablet | **Ainol Novo 7 Rainbow** (7"), generic **SC3076N_V02** mainboard (revision V02, 2012; used by several brands) |
| SoC | **Allwinner A13** (sun5i): single **ARM Cortex-A8** core at 1 GHz, **Mali-400 MP1** GPU (Mesa/lima) |
| PMIC | X-Powers **AXP209** |
| RAM | **512 MB** DDR3 (2× SK Hynix H5TQ2G83EFR, 16-bit bus) |
| Storage | 4 GB **Hynix H27UBG8T2BTR** NAND (MLC, used in SLC mode = ~2 GB) + microSD |
| Display | 7" RGB LCD, **800×480**, LED backlight |
| Touch | capacitive, LT70020A1 sensor with a **Silead GSL1680** controller (I2C) |
| Wi-Fi | **Realtek RTL8188EUS** (USB, 802.11n; swapped in by the author, `rtl8xxxu` driver). Original: MediaTek MT7601U |
| Battery | 3.7 V, 2300 mAh |
| Buttons | Power, Volume −/+, Home (LRADC) |
| Ports | micro-USB OTG (also used in FEL mode for flashing), microSD, DC charger, headphones |

Details, board photos and the reverse-engineering diary (in Portuguese): [`docs/01-hardware.md`](https://github.com/Brisa-OS/brisa-os/blob/main/docs/01-hardware.md).

## Authors

Created together by **Alan Grossi** and **Claude** (Anthropic) in 2026: Alan defines the product, builds and tests
the hardware and approves every release; Claude, through Claude Code, writes the code, the build scripts and the
documentation. Commits carry both names.

## License

Code in this repository: GPL-3.0 or later. VCMI: GPL-2.0 or later.
