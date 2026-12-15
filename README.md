# FiiO Echo Nano custom firmware

Not affiliated with or endorsed by FiiO. FiiO and Echo Nano are trademarks of their owners.

Patches for the official FiiO Echo Nano firmware **V3.0.0** that add media-library
features and make the library refresh much faster. This repository contains only
the patches and the tools that apply them. It does **not** contain FiiO's
firmware: you download the official image yourself and build the custom image
on your computer.

> **Use at your own risk.** This is experimental, unofficial firmware. Flashing
> any firmware can leave a device unusable. Read [Recovery](#recovery) before you
> start. Nothing here changes the boot loader, and so far a stock image has always
> been able to replace a custom one, but there is no guarantee.

## Features

7.0.x is a port of the 6.0.x patches (written for V1.7.0) to FiiO's V3.0.0,
tested on device. For V1.7.0 use the `1.7.0_compatible` tag.

| Feature | Status |
|---|---|
| **Faster library refresh**: about 5× faster on a FLAC-heavy card (148 s → 28 s for 2,000 songs) | tested on device |
| **Recent Albums** (Media Library): all albums, newest first, by the date the album's folder was created | tested on device |
| **Shuffle** (main menu, 6th item): shuffle play over the whole card in one press, whatever Folder Jumping Song is set to | tested on device; new icon (crossed arrows) in 7.0.0 |
| **Shuffle from the Media Library** works as in the stock firmware: an album shuffles within the album; Folder Navigation shuffles the current folder, or the whole card with Folder Jumping Song on | tested on device (fixed in 6.0.6: 6.0.1-6.0.5 shuffled the whole card from Folder Navigation even with Folder Jumping Song off) |
| **Unsupported tracks** are skipped without a popup; playback stops after 10 failures in a row | tested on device |
| **Albums, artists and genres keep their own entries**: the V3.0.0 library sort compares only the first 4 characters of a name, so stock V3.0.0 lists e.g. "Greatest Hits" and "Great Expectations" as one album. The custom refresh sorts by the whole name; names that differ only in upper/lower case are still one entry | new in 7.0.0; tested on device |
| **Album Artists / Artists**: the stock Artists list, which groups by album artist, is renamed "Album Artists"; a new "Artists" list groups by each track's own artist | tested on device |
| `CFWLOG.TXT` in the card's root after each refresh: timings and counters | tested on device; shorter in 7.0.0 |
| **Power saving**: lower CPU clocks during playback (decode core 144-288 MHz instead of 350-450 MHz for MP3, AAC, WMA, WAV, OGG, FLAC and ALAC), the CPU sleeps between events with the screen on, and the scroll wheel is polled every 1 ms instead of every 0.4 ms | new in 6.0.5; battery gain not measured |

About shows the custom version (7.0.x) instead of the stock version.

After flashing, run **Media Library → Media Library Refresh** once: Recent Albums
and Artists need data the stock refresh doesn't write.

## Requirements

1. The official **Echo Nano V3.0.0** firmware file `NANOV300.IMG`, from FiiO's
   website. The build checks its SHA-256 and refuses any other file:
   `5970e2653fc098c6e85601f1a5701140fe9c23c2e58a2d022af749c86e342780`.
   Other firmware versions are **not** supported: the patches are written for the
   exact code addresses of V3.0.0 (the `1.7.0_compatible` tag has the V1.7.0
   version).
2. GNU make 4.3 or newer, `python3` (3.8 or newer, standard library only) and
   the Arm GNU toolchain (`arm-none-eabi-gcc`, binutils 2.39 or newer):
   - macOS: `brew install make python && brew install --cask gcc-arm-embedded`,
     then use **`gmake`** instead of `make` (the system make is too old).
   - Debian 12+ / Ubuntu 24.04+: `sudo apt install make python3 gcc-arm-none-eabi`
   - Nix: `nix-shell` in this directory provides everything.

## Build

```sh
cp ~/Downloads/NANOV300.IMG .        # the official V3.0.0 image
make check                           # confirms it is the expected stock file
make                                 # writes out/NANOV300.IMG
```

`DATE` is the build date stored in the image. The device boots whichever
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
3. Check **About**: it should show `7.0.x`.
4. Run **Media Library Refresh** once.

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
- Power saving (6.0.5) is not yet tested on hi-res files (FLAC 24/192): watch for
  dropouts. A very fast spin of the scroll wheel may skip steps.

## How it works

The image is the stock firmware with patched bytes, a recomputed CRC and a new
date. Everything is applied at build time from three kinds of input:

- `patches/*.patch`: data patches, written at a runtime address inside a
  firmware module, or as UI strings by ID and language:
  ```
  32:0307e5b4:u"7.0.0"                 # module 32, UTF-16 string + NUL
  22:0307a854:0b20                     # raw hex bytes
  lang:8a:en:u"Recent Albums"          # UI string 0x8a, English
  ```
- `patches/*.S`: small Thumb-2 code patches, each assembled at its target address
  (`@ patch MOD ADDR`; see `patches/examples/template.S` and `patches/fw.inc`).
- `src/`: C code that runs from free RAM during the media-library refresh
  (faster tag reading and sorting, Recent Albums and Artists tables, the log).
  `src/hooks.txt` lists the firmware calls redirected into it.

`tools/rknano_fw.py` reads and writes the RKNano image format (`info`, `crc`,
`check`, `patch`); `tools/build_blob.sh` builds the C code; `tools/asm2patch.sh`
assembles the `.S` patches.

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
