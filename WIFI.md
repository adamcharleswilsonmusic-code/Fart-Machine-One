# Fart Machine One Wi-Fi (Open Hotspot + Browser Remote)

This turns Fart Machine One on the M-VAVE FM-1 into a standalone **open Wi-Fi hotspot** (`FartMachineOne`, no password) with a built-in **HTTP web server** at `http://192.168.1.1`.

No home router, no Wi-Fi setup commands, no app, and no WebMIDI required—just turn on the FM-1, join the **`FartMachineOne`** Wi-Fi network from any phone, tablet, or laptop, and open **`http://192.168.1.1`**.

![Fart Machine One Wi-Fi Web UI](docs/images/wifi-web-ui.png)

## What You Can Control From the Browser

- **10 Sound Pads** (`TOOT`, `TRUMP`, `PFFT`, `RASPBERRY`, `WIND`, `FLATULENCE`, `BOTTOM BURP`, `AIR BISCUIT`, `RIPPER`, `SBD`) — tap to play immediately (and animate the cartoon on the FM-1 screen).
- **Transport**: `PLAY / STOP`, `REC`, `CLEAR`, plus **`RANDOM BEAT`** to generate an instant bouncy fart groove.
- **16-Step Sequencer Grid**: tap squares to toggle sounds on any step, with live playhead tracking.
- **Effects & Tempo**: sliders for Tempo (40–240 BPM), Reverb, Delay, Delay Time, and Repeats, synced live with the physical FM-1 knobs.

## Extra Hardware Controls

- **`HOME`**: toggle Wi-Fi on / off.
- **`SEL`**: show the Wi-Fi name and URL (`FartMachineOne` / `http://192.168.1.1`) on screen.

## Flash & Connect (Windows / macOS / Linux)

> **Note:** Back up your FM-1 first with [M-Flasher](https://github.com/jvitkauskas/m-flasher) (and consider installing `m-bootloader`) before flashing custom firmware.

1. Download **`fmo_wifi-firmware`** from the latest successful run in this repository's **Actions** tab and unzip `fmo_wifi.fwsc`.
2. Flash over USB-C:
   ```sh
   python3 base/tools/fm1_install.py path/to/fmo_wifi.fwsc
   ```
3. Unplug (or keep powered), wait a few seconds for **`AP 192.168.1.1`** to appear in the top-right of the FM-1 screen.
4. On your phone/tablet/laptop, join the open Wi-Fi network **`FartMachineOne`** and open **`http://192.168.1.1`** in your browser.

## Licensing Note

Fart Machine One is GPL-3.0-only, while JieLi's Wi-Fi binary libraries from `AC79_SDK` are Apache-2.0. You can build and flash this for personal use, but do not redistribute compiled `.fwsc` binaries combining GPL-3.0-only code with binary-only SDK libraries.
