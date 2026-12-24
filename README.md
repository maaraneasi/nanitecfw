# FiiO Echo Nano custom firmware

Not affiliated with or endorsed by FiiO. FiiO and Echo Nano are trademarks of their owners.

Patches for the official FiiO Echo Nano firmware **V3.0.0** that add media-library
features, make the library refresh much faster and add gapless playback
(experimental). This repository contains only the patches and the tools that
apply them. It does **not** contain FiiO's firmware: you download the official
image yourself and build the custom image on your computer.

> **Use at your own risk.** This is experimental, unofficial firmware. Flashing
> any firmware can leave a device unusable. Read [Recovery](#recovery) before you
> start. Nothing here changes the boot loader, and so far a stock image has always
> been able to replace a custom one, but there is no guarantee.

## Features

7.x is a port of the 6.0.x patches (written for V1.7.0) to FiiO's V3.0.0,
tested on device. 7.2.0 adds gapless playback, which is **experimental**: see
[Gapless playback](#gapless-playback-experimental). For V1.7.0 use the
`1.7.0_compatible` tag (no gapless).

| Feature |
|---|
| **Faster library refresh**: about 5× faster on a FLAC-heavy card (148 s → 28 s for 2,000 songs) |
| **Recent Albums** (Media Library): all albums, newest first, by the date the album's folder was created |
| **Shuffle** (main menu, 6th item): shuffle play over the whole card in one press, whatever Folder Jumping Song is set to |
| **Shuffle from the Media Library** works as in the stock firmware: an album shuffles within the album; Folder Navigation shuffles the current folder, or the whole card with Folder Jumping Song on |
| **Play mode and Folder Jumping Song are kept across firmware updates**: stock resets them after every update, and with Shuffle on, Now Playing then shows the Sequential icon while the Repeat menu shows Shuffle |
| **Unsupported tracks** are skipped without a popup; playback stops after 10 failures in a row |
| **Albums, artists and genres keep their own entries**: the V3.0.0 library sort compares only the first 4 characters of a name, so stock V3.0.0 lists e.g. "Greatest Hits" and "Great Expectations" as one album. The custom refresh sorts by the whole name; names that differ only in upper/lower case are still one entry |
| **Album Artists / Artists**: the stock Artists list, which groups by album artist, is renamed "Album Artists"; a new "Artists" list groups by each track's own artist |
| `CFWLOG.TXT` in the card's root after each refresh: timings and counters |
| **Gapless playback** *(experimental)*: no silence between CUE tracks and between consecutive FLAC files. Settings → Music Settings → Gapless Playback |
| **Power saving**: lower CPU clocks during playback (decode core 144-288 MHz instead of 350-450 MHz for MP3, AAC, WMA, WAV, OGG, FLAC and ALAC), the CPU sleeps between events with the screen on, and the scroll wheel is polled every 1 ms instead of every 0.4 ms |

About shows the custom version (7.2.0) instead of the stock version.

After flashing, run **Media Library → Media Library Refresh** once: Recent Albums
and Artists need data the stock refresh doesn't write.

### Gapless playback (experimental)

The stock firmware stops and restarts the decoder at every track change, which
leaves a short gap. With **Settings → Music Settings → Gapless Playback** set
to **Enabled** (the default), two cases play without a gap:

- **CUE albums**: from one CUE track to the next inside the same audio file.
  Only when playing from the Media Library (the library refresh creates the CUE
  tracks).
- **FLAC → FLAC**: from one FLAC file to the next in the play order, from the
  Media Library or from Folder Navigation, when both files have the same sample
  rate, bit depth and channel count.

Everything else falls back to the stock track change, with its usual gap:

- shuffle, repeat one / play one, A-B repeat, the last track of a list;
- any other codec (MP3, AAC, ALAC, WAV, APE, DSD, ...), or a FLAC file next to
  one of them;
- a change of sample rate, bit depth or channel count between the two files.

It is experimental because it drives the decoder in a way the stock firmware
never does. It was tested on one player with FLAC albums and CUE albums; earlier
test builds froze the player in some cases (all fixed before 7.2.0), so
other cases may still be found. Not tested yet: long hi-res files (24/192),
very short tracks, and seeking near the end of a track.

If the player freezes or a track change sounds wrong, set Gapless Playback to
**Disabled**: track changes then work as in the stock firmware. A freeze ends with
an automatic restart after a few seconds. To report a problem, build with
`make GAPLOG=1` (`gmake GAPLOG=1` on macOS; run `make clean` first), reproduce
it, pause for a few seconds, and attach `CFWGAP.TXT` from the root of the card.

## Minimal mode

Minimal mode is an optional build (`MINIMAL=1`) that turns the Echo Nano into a
"switch it on and it plays" player. It is **experimental**.

**At power-on** the player goes straight to Now Playing and continues with the
song that was last playing, from the start of that song. If a microSD card is
in, it is used instead of the internal storage.

**Play order** follows artist, album, disc and track number, then file name.
This needs one **Media Library Refresh** (see [Install](#install)). Folder
Navigation keeps its stock order.

**Buttons** on Now Playing:

| Button | Action |
|---|---|
| Previous, double press | Previous artist |
| Next, double press | Next artist (replaces adding to Favorites) |
| Play/pause, double press | Change play mode: Sequential → Repeat all → Repeat one → Shuffle |
| Play/pause, long press | Hold: lock or unlock the buttons, with the padlock animation |
| Power, double press | Change the display: track number, bar, visualizer (stock hold in other builds) |

**Screen:** Auto Rotate (flip screen) is always enabled.

**Not included:** the Shuffle item in the main menu, the Gapless Playback menu
entry, and the changes to the Media Library menu (the Artists and Recent Albums
entries and the Album Artists name).

### Building Minimal mode

Follow steps 1-4 under [Build](#build), then use this command in place of step 5
(`gmake` on macOS):

```sh
make clean
make MINIMAL=1
```

To also set the interface language at every boot, add `UILANG`, for example
`make MINIMAL=1 UILANG=pt` for Portuguese (other codes include `en`, `es`, `fr`
and `de`). The [build date](#build-date) rules apply as usual. Then follow
[Install](#install).

## Build

You build the custom firmware on your own computer (macOS, Linux or Windows).
This means typing a few commands into a terminal; each step below says exactly
what to type. Steps 1-3 are needed only once.

### 1. Download this project

On the GitHub page, click the green **Code** button, then **Download ZIP**, and
unzip it. You get a folder called `nanitecfw-main`. (If you use git:
`git clone https://github.com/maaraneasi/nanitecfw.git`.)

### 2. Download the official firmware

Download the official **Echo Nano V3.0.0** firmware from FiiO's website. If it
comes as a ZIP file, unzip it. Copy the file `NANOV300.IMG` into the
`nanitecfw-main` folder, next to the file called `Makefile`.

It must be exactly this file. The build checks it and refuses any other file
(SHA-256 `5970e2653fc098c6e85601f1a5701140fe9c23c2e58a2d022af749c86e342780`).
Other firmware versions are **not** supported: the patches are written for the
exact code addresses of V3.0.0. For V1.7.0, use the `1.7.0_compatible` tag of
this project.

### 3. Install the build tools

**macOS**

1. Install [Homebrew](https://brew.sh): open the **Terminal** app (press
   Cmd+Space, type `Terminal`, press Enter), paste the command shown on
   brew.sh and press Enter. Follow what it prints at the end.
2. In Terminal, paste this and press Enter:
   ```sh
   brew install make python && brew install --cask gcc-arm-embedded
   ```
3. Close the Terminal window, so that the next one finds the new tools.

**Windows** (through WSL, which runs Ubuntu Linux inside Windows; not tested yet)

1. Right-click the Start button, open **Terminal (Admin)** or
   **PowerShell (Admin)**, type `wsl --install` and press Enter. Restart the
   computer when it asks.
2. After the restart, an **Ubuntu** window opens and asks you to choose a user
   name and password. Then paste this and press Enter (it asks for that
   password):
   ```sh
   sudo apt update && sudo apt install make python3 gcc-arm-none-eabi
   ```

**Linux**

- Debian 12+ / Ubuntu 24.04+: `sudo apt install make python3 gcc-arm-none-eabi`
- Other distributions: install GNU make 4.3 or newer, Python 3.8 or newer and
  the Arm GNU toolchain (`arm-none-eabi-gcc`, binutils 2.39 or newer).
- Nix: run `nix-shell` in the project folder; it provides everything.

### 4. Open a terminal in the project folder

- **macOS**: open Terminal, type `cd` followed by a space, drag the
  `nanitecfw-main` folder from Finder onto the Terminal window, and press Enter.
- **Windows**: open the `nanitecfw-main` folder in File Explorer, click the
  address bar, type `wsl` and press Enter.
- **Linux**: right-click inside the folder in your file manager and choose
  **Open in Terminal**.

### 5. Build

Type this and press Enter:

| macOS | Windows / Linux |
|---|---|
| `gmake` | `make` |

The build prints many lines. It worked if the last two lines are:

```
stored 0x........ calc 0x........ OK
header copy OK
```

The custom firmware is now in the `out` folder inside the project folder:
`out/NANOV300.IMG`. Continue with [Install](#install).

### If something goes wrong

| Message | What to do |
|---|---|
| `GNU make 4.3 or newer needed` | On macOS, type `gmake`, not `make`. If `gmake` is not found, repeat step 3. |
| `arm-none-eabi-gcc not found` or `arm-none-eabi-gcc: command not found` | The tools are missing: repeat step 3. On macOS, open a new Terminal window afterwards. |
| `NANOV300.IMG not found` | Repeat step 2. The file must be in the project folder and be named exactly `NANOV300.IMG`; browsers sometimes rename a second download to `NANOV300 (1).IMG`. |
| `NOT a known stock image` | The file is not the official V3.0.0 firmware, or the download is damaged. Download it again. |
| `No targets specified and no makefile found` | The terminal is not in the project folder: repeat step 4. |

### Build date

The build stores a date in the image. The device boots whichever
firmware copy has the **newest** date, so every image you flash must have a
newer date than the one before it. The stock V3.0.0 image is dated 2026-11-30
and the build defaults to one day later, `DATE=20261201`. Keep the date as
close to stock as possible: a future official FiiO update with an older date
than your custom build would be ignored. If you flash another custom build
over this one, raise the date by a day each time (`make DATE=20261202`, ...).

## Install

1. Connect the Echo Nano by USB and copy `out/NANOV300.IMG` to the root of its
   internal storage.
2. Eject it and restart the player; it installs the update while it boots.
3. Check **About**: it should show `7.2.0`.
4. Run **Media Library Refresh** once.

If the player shows "Firmware Updating" only briefly and then boots the old
firmware (the file disappears from the storage), the internal storage's file
system may be damaged. Back up anything on it, format the internal storage
on the computer, then copy the image again.

## Recovery

To go back to the official firmware, build the stock code with a newer date and
flash it the same way:

```sh
make recovery                        # dated 20261202
```

The default date is one day after the default build. If you flashed custom
builds with later dates, pass a newer one: `make recovery DATE=...`.

This writes `out/recovery/NANOV300.IMG`: FiiO's unmodified code with only the
date changed, because the device would ignore the original file while a
newer-dated custom build is installed.

## Known issues

- Back from the new **Artists** list lands on **Album Artists**, and Back from
  **Recent Albums** lands on **Albums**.
- Both artist lists use the same list type internally. If a song plays from one
  of them and you pick the song at the same position in the other, the player
  reopens Now Playing instead of starting the new song.
- FLAC files tagged only with `ALBUM ARTIST` or `ALBUM_ARTIST` (instead of
  `ALBUMARTIST`) are grouped by track artist in Album Artists. This is stock
  behaviour.
- Playback can freeze on some files that show "Format Not Supported!". The cause
  is not found yet.
- Shuffle order is not kept across power cycles.
- Gapless playback is experimental: see
  [Gapless playback](#gapless-playback-experimental) for what it covers and how
  to turn it off.
- Power saving (6.0.5) is not yet tested on hi-res files (FLAC 24/192): watch for
  dropouts. A very fast spin of the scroll wheel may skip steps.

## How it works

The image is the stock firmware with patched bytes, a recomputed CRC and a new
date. Everything is applied at build time from four kinds of input:

- `patches/*.patch`: data patches, written at a runtime address inside a
  firmware module, or as UI strings by ID and language:
  ```
  32:0307e5b4:u"7.2.0"                 # module 32, UTF-16 string + NUL
  22:0307a854:0b20                     # raw hex bytes
  lang:8a:en:u"Recent Albums"          # UI string 0x8a, English
  ```
- `patches/*.S`: small Thumb-2 code patches, each assembled at its target address
  (`@ patch MOD ADDR`; see `patches/examples/template.S` and `patches/fw.inc`).
- `src/`: C code that runs from free RAM during the media-library refresh
  (faster tag reading and sorting, Recent Albums and Artists tables, the log).
  `src/hooks.txt` lists the firmware calls redirected into it.
- `play/`: C code for gapless playback, added to the image as a new firmware
  module (module 35) that stays loaded with the music service. `play/hooks.txt`
  lists the firmware calls redirected into it.

`minimal/` holds the patches applied only with `MINIMAL=1`; the Makefile also
leaves out some of `patches/` in that case (`MINIMAL_EXCLUDE_STEMS`).

`tools/rknano_fw.py` reads and writes the RKNano image format (`info`, `crc`,
`check`, `patch`); `tools/build_blob.sh` and `tools/build_play.sh` build the C
code; `tools/asm2patch.sh` assembles the `.S` patches.

### Image format

| Offset | Content |
|---|---|
| `0x000` | u16 year, u16 monthday (BCD build date). Loader boots the valid flash slot with the newest date |
| `0x010` | `"Rockchip"`, `0x030` `"RKnano SDK 1.0"` |
| `0x070..0x150` | resource section table (offset/length pairs) |
| `0x1F4` | firmware length, `0x1F8` `"RKnanoFW"` (checked by the loader) |
| `0x200` | module table: `load_base`, `count`, then 8-word entries `code_load, code_exec, code_len, data_load, data_exec, data_len, bss_exec, bss_len` |
| `0xF8C` | module 0 (resident kernel) at `0x03050000`; overlay modules (UI screens, services) are swapped in at `0x0307a768..` |
| `0x157F7C` | sysdefault · fonts · codepage · lang (21 languages) · images |
| `fw_len` | copy of the `0x200` header, compared with sector 0 by the loader |
| `end-4` | Rockchip CRC32 (poly `0x04C10DB7`, MSB-first, init 0) over everything before it, LE |
