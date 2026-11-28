# Fart Machine One Wi-Fi (Browser Remote)

This adds **2.4 GHz Wi-Fi** and an **embedded HTTP web server** (port 80) to Fart Machine One on the M-VAVE FM-1, built on [`fm1-base`](https://github.com/charlesvestal/fm1-base).

Once connected to your Wi-Fi network, the FM-1 displays its IP address on the top bar (e.g. `192.168.1.42`). Open `http://<IP>` in any phone, tablet, or laptop browser to control the synth wirelessly—no app, no cables, no WebMIDI required.

## What You Can Control From the Browser

- **10 Sound Pads** (`TOOT`, `TRUMP`, `PFFT`, `RASPBERRY`, `WIND`, `FLATULENCE`, `BOTTOM BURP`, `AIR BISCUIT`, `RIPPER`, `SBD`) — tap to trigger immediately (and animate the cartoon on the FM-1 screen).
- **Transport**: `PLAY / STOP`, `REC`, `CLEAR`, plus **`RANDOM BEAT`** to generate an instant bouncy fart groove.
- **16-Step Sequencer Grid**: tap squares to toggle sounds on any step, with live playhead tracking.
- **Effects & Tempo**: sliders for Tempo (40–240 BPM), Reverb, Delay, Delay Time, and Repeats, synced live with the physical FM-1 knobs.

## Extra Hardware Controls

- **`HOME`**: toggle Wi-Fi on / off.
- **`SEL`**: show the current Wi-Fi IP address banner on screen.

## Build From Source

Requires Python 3 + Pillow, the JieLi `pi32v2` toolchain, and JieLi's AC79 SDK (see [BUILDING.md](BUILDING.md)):

```sh
git submodule update --init --recursive
sh tools/get_toolchain.sh "$PWD/tooling/jieli"
git clone --branch AC79NN_SDK_V1.2.1_2023-12-13 --depth 1 https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK tooling/ac79-sdk
./build_wifi.sh
```

Output firmware package: `app/build/fmo_wifi.fwsc` (identity `FM-1_7000`).

> **Note:** Make a full backup of your FM-1 with [M-Flasher](https://github.com/jvitkauskas/m-flasher) (and consider installing `m-bootloader`) before flashing custom firmware.

## Flash & Connect to Wi-Fi

1. **Install the firmware** over USB-C:
   ```sh
   python3 base/tools/fm1_install.py app/build/fmo_wifi.fwsc
   ```
2. **Join your 2.4 GHz Wi-Fi network** (saved in flash across reboots):
   ```sh
   python3 base/tools/fm1_remote.py wifi join "YOUR_WIFI_SSID" "YOUR_WIFI_PASSWORD"
   ```
3. **Open the browser controller:**
   Read the IP address shown in the top-right corner of the FM-1 screen (or press `SEL`) and open `http://<that-ip>` on your phone or computer.

## Licensing Note

Fart Machine One is GPL-3.0-only, while JieLi's Wi-Fi binary libraries from `AC79_SDK` are Apache-2.0. You can build and flash this locally for personal use, but do not redistribute compiled `.fwsc` binaries combining GPL-3.0-only code with binary-only SDK libraries.
