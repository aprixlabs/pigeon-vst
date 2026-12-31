# Pigeon

[![Build & Release](https://github.com/aprixlabs/pigeon-vst/actions/workflows/build.yml/badge.svg)](https://github.com/aprixlabs/pigeon-vst/actions/workflows/build.yml)
[![Latest Release](https://img.shields.io/github/v/release/aprixlabs/pigeon-vst)](https://github.com/aprixlabs/pigeon-vst/releases)
[![Downloads](https://img.shields.io/github/downloads/aprixlabs/pigeon-vst/total?color=brightgreen&label=Downloads)](https://github.com/aprixlabs/pigeon-vst/releases)
[![License](https://img.shields.io/github/license/aprixlabs/pigeon-vst)](https://github.com/aprixlabs/pigeon-vst/blob/main/LICENSE)

**Network audio for NDI® on Linux.** Native Linux VST3 plugins that move audio between your DAW and your network.

> Pigeon is an unofficial, independent project. It is not affiliated with, sponsored by, or endorsed by Vizrt NDI AB.

## Plugins

| Plugin | Bundle | Category | What it does |
| --- | --- | --- | --- |
| **Pigeon Input** | `Pigeon Input.vst3` | `Fx\|Network` | Receives up to 16 channels of audio from an NDI source into your DAW |
| **Pigeon Output** | `Pigeon Output.vst3` | `Fx\|Network` | Sends up to 16 channels of audio from your DAW to the network as an NDI source |

| Pigeon Input | Pigeon Output |
| :---: | :---: |
| ![Pigeon Input](docs/screenshots/pigeon-input.png) | ![Pigeon Output](docs/screenshots/pigeon-output.png) |

## Requirements

- **OS:** Linux `x86_64` (tested on Ubuntu)
- **Host:** A VST3 host with X11 editor support (tested on Bitwig Studio)
- **NDI Runtime:** NDI Runtime for Linux (`libndi.so.6`, loaded dynamically via `dlopen` from standard library paths or `/usr/local/lib/libndi.so.6`)
- **Discovery:** Avahi / mDNS (`avahi-daemon`) running on sender and receiver on the same network
- **Font (recommended):** `Noto Sans` (used by the plugin UI)

## Installation

1. Install the NDI Runtime for Linux (`libndi.so.6`).
2. Copy both `.vst3` bundles (from a release archive or `build/VST3/Release/`) to `~/.vst3/` (or `/usr/lib/vst3/`):

   ```bash
   mkdir -p ~/.vst3
   cp -a "build/VST3/Release/Pigeon Input.vst3" ~/.vst3/
   cp -a "build/VST3/Release/Pigeon Output.vst3" ~/.vst3/
   ```

3. Rescan plugins in your DAW.

## Usage

### Receive audio (**Pigeon Input**)

1. Insert **Pigeon Input** on a track.
2. Select a sender under **NDI Source**.
3. Choose the channel mapping under **Channel Number** (`Mono 1–16`, `Stereo`, `Quad`, `8 Channel`, or `16 Channel`, constrained to the track width).
4. Adjust input attenuation under **Audio Level** (`0dB`, `-6dB`, `-12dB`, `-14dB (EBU level)`, `-20dB (SMPTE level)`).

### Send audio (**Pigeon Output**)

1. Insert **Pigeon Output** on the track or bus you want to send (track audio passes through unchanged).
2. Set the stream name under **Output Name** (default: `Pigeon Output`). Multiple instances sharing the same **Output Name** combine into a single NDI sender and sum overlapping channels.
3. Choose the target NDI channels under **Channel Number** and optional gain boost under **Audio Level** (`0dB` to `+20dB`).
4. Select that stream on the receiving device.

## Build from source

### Dependencies

- CMake `>= 3.25`, C++17 compiler (GCC or Clang), Ninja (or Make)
- Steinberg VST3 SDK + VSTGUI4 (`v3.8.1_build_84`, auto-fetched by CMake by default, or use a local copy via `-DVST3_SDK_ROOT=/path/to/vst3sdk`)
- NDI C/C++ headers (MIT-licensed headers bundled in `third_party/ndi/include`, or override via `-DNDI_SDK_INCLUDE_DIR=/path/to/ndi/include`)
- Linux X11 / Wayland / Cairo / Pango / FreeType dev libraries (Debian/Ubuntu):
  - `libx11-dev`, `libxcb-util-dev`, `libxcb-cursor-dev`, `libxcb-keysyms1-dev`, `libxcb-xkb-dev`, `libxkbcommon-dev`, `libxkbcommon-x11-dev`
  - `libwayland-dev`, `wayland-protocols`, `libglib2.0-dev`, `libcairo2-dev`, `libpango1.0-dev`, `libfreetype-dev`, `libfontconfig1-dev`, `libexpat1-dev`

### Build & Validate

Auto-fetch VST3 SDK into `build/_deps/` (default):

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release -j"$(nproc)"
```

Or use a local VST3 SDK checkout (with `-DPIGEON_FETCH_VST3_SDK=OFF` for offline builds):

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DVST3_SDK_ROOT=/path/to/vst3sdk -DPIGEON_FETCH_VST3_SDK=OFF
cmake --build build --config Release -j"$(nproc)"
```

Built bundles are written to:

- `build/VST3/Release/Pigeon Input.vst3`
- `build/VST3/Release/Pigeon Output.vst3`

CMake runs Steinberg's `validator` automatically after linking (pass `-DSMTG_RUN_VST_VALIDATOR=OFF` to skip). You can also run validation manually:

```bash
./build/bin/Release/validator "build/VST3/Release/Pigeon Input.vst3"
./build/bin/Release/validator "build/VST3/Release/Pigeon Output.vst3"
```

## Troubleshooting

- **No sources listed:** Check that `avahi-daemon` is running, both devices are on the same subnet, and the firewall allows NDI discovery (mDNS, UDP `5353`) and NDI stream ports.
- **Plugin not found in the DAW:** Confirm both `.vst3` bundles are inside `~/.vst3/`, then rescan plugins.
- **Plugin loads but sends/receives silence:** Verify `libndi.so.6` is installed and discoverable by `ldconfig` (or located at `/usr/local/lib/libndi.so.6`).

## License

Plugin source code is licensed under the [MIT License](LICENSE).

- The NDI Runtime (`libndi.so.6`) is not bundled and is subject to the [NDI SDK License Agreement](https://ndi.video/); the NDI headers in `third_party/ndi/include` are MIT-licensed by Vizrt NDI AB.
- Built with the Steinberg VST3 SDK (MIT) and VSTGUI (BSD-3-Clause).

## Trademarks

NDI® is a registered trademark of Vizrt NDI AB. Learn more at [ndi.video](https://ndi.video/).

VST is a registered trademark of Steinberg Media Technologies GmbH.