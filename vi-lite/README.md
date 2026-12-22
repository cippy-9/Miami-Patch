# vi-lite (GTA VI 01.003.001)

A small payload for **PPSA01547 or PPSA38500, version 01.003.001** (the same executable under two Title IDs), with only the VI-Patch mods this fork's owner uses, plus its own **VI-PATCH** tab in the game's Settings. Built on [VI-Patch](https://github.com/ZiZc3/VI-Patch) by ZiZc3. Tested on PS5 firmware **13.60**.

This is separate from the upstream payload in `src/`, which is made for 01.002.001 / 01.002.002. Do not run both.

## Why it is called "lite"

The full VI-Patch payload does a lot: 60 / 40 FPS unlockers, forced 120 Hz, gyro aim, first person, a long list of color filter presets (Vice Neon, Noir, Old Film, Night Vision and more) and so on. I did not want any of that. I wanted a **light** payload that only adds quality-of-life changes and does not change the frame rate or how hard the game works the console.

So vi-lite leaves out:

- **FPS changes**: no 60 / 40 FPS cap changes, no 120 Hz switch, no frame pacing tricks
- **The color filter presets**: only **Vivid** is kept, because it is a small picture improvement I actually use
- **Gyro aim, first person, No clothing and other upstream extras**

What is left is small, easy to turn on and off, and has little that can go wrong: a cleaner picture (no vignette, motion blur, depth of field, lens flare, dark edges), weather and time of day, a wider third person FOV, skip intro logos, gore, Freecam and a Custom Radio for your own music.

If you want the full feature set, use the upstream VI-Patch.

## Use

1. Send `vi-lite.elf` with your payload loader **before** you start the game.
2. Start the game. A notification says how many patches were applied.
3. Change the mods in **Settings → VI-PATCH**.

vi-lite is not in the PS5 Payload Manager list, but you can add it yourself: import `vi-lite.elf` from a USB drive in Payload Manager and run it from there. Any other payload loader works too.

Settings are kept in `/data/vi-lite/config.txt`, the log is `/data/vi-lite/payload.log`. Weather and Time of Day are not kept: every launch starts with the game's own.

## Mods

"Seen" means the effect was checked in the game. "Not checked" means the patch goes in without errors but nobody has confirmed the effect on screen yet.

| Mod | What it does | Status |
|---|---|---|
| Vivid, Vivid Strength | More saturation, contrast and a small exposure boost (0 to 10) | Seen |
| Weather | 0 = game, 1 to 17 picks a weather | Seen |
| Time of Day | 1 to 24 sets the hour, 0 = leave the clock alone | Seen |
| Third Person FOV | 0 = game, each step adds 5 %, 10 = 150 % | Seen |
| Skip intro logos | No logo movie at start | Seen |
| Freecam | Off by default. Turn it on in the tab, then **R3 + D-pad Left** to fly: left stick moves, right stick looks, R1 / L1 up / down, R2 faster, L2 slower, D-pad Up / Down speed | Seen |
| Custom Radio | A **Custom** station on the radio wheel that plays your own music, with skip buttons (see below) | Seen |
| Gore dead bodies, Dismemberment | Limbs come off, also on dead bodies; slider sets how often | Seen |
| Explosion Dismemberment | Explosions take limbs off | Not checked |
| No Vignette | No dark corners when driving fast or aiming | Not checked |
| No Dark Edges | No darkening at the edges of the screen | Not checked |
| No Motion Blur | Removes motion blur | Not checked |
| No Depth of Field | No background blur | Not checked |
| No Lens Flare | No lens flares | Not checked |
| Unlock hidden settings | Shows the settings the game hides (no row in the tab) | Not checked |

## Custom Radio

1. Put MP3, FLAC, WAV or OGG files in `/data/vi-patch/radio/` on the PS5.
2. Send `vi-lite.elf`, start the game and load your save. A notification says **Custom radio ready**.
3. In a car, pick **Custom** on the radio wheel. The song title shows under the name (at most 17 characters).

| Button | What it does |
|---|---|
| **R2 / L2**, radio wheel open | Next / previous song |
| **L3 + D-pad Right / Left** | Next / previous song, any time Custom plays |

The music player is a second program that `vi-lite` starts through the ELF loader on port 9021. **Custom Radio** in the VI-PATCH tab is on by default. Folders, cover pictures and USB drives of the upstream Custom radio are not set up here.

`radio/` holds the upstream audio code and music player with their addresses changed for 01.003.001. `tools/gen_radio.py` rebuilds it from `src/`.

## Vivid

Same spot, taken on PS5 (SDR screenshots).

| Vivid off | Vivid on (strength 10) |
|---|---|
| <a href="../images/vivid/off.jpg"><img src="../images/vivid/off.jpg" width="420" alt="Vivid off"></a> | <a href="../images/vivid/on.jpg"><img src="../images/vivid/on.jpg" width="420" alt="Vivid on"></a> |

## Use it as a base

Fork it and add your own mods: the VI-PATCH tab in Settings, with toggles and sliders, is already working.

To add a row, add a line to `SPEC` in `tools/gen_menu.py`, rebuild `menu.h`, then handle the new row in `vi-lite.c`. The generator needs your own decrypted game files (never commit them) and `pip install capstone`:

```bash
VI_GAMES=/path/to/games python3 tools/gen_menu.py   # games/01.002.001/eboot.bin and games/01.003.001/eboot.bin
```

## Build

```bash
PS5_PAYLOAD_SDK=/path/to/ps5-payload-sdk ./build.sh
```

`patches.h` and `menu.h` hold the addresses for 01.003.001 only. Another game version needs new addresses.

## Credits

- **[ZiZc3](https://github.com/ZiZc3/VI-Patch)**: VI-Patch, which this is built from: the patches, the VI-PATCH tab, the weather / time request code, the FOV and dismemberment code, Custom Radio and its music player, and the game process access
- **[lowbit](https://github.com/lowbit)**: the song name on the wheel, the R2 / L2 skip and other work on Custom Radio
- **[mackron / dr_libs](https://github.com/mackron/dr_libs)** and **Sean Barrett / stb_vorbis**: the music decoders in the player
- **Akoi89**: the 01.003.001 port in `PPSA01547.xml`, used for motion blur, depth of field, lens flare, intro logos and hidden settings
- **[SoftCastleCode](https://github.com/SoftCastleCode)**: Freecam, and the color filter method that Vivid uses
- **[OverkillLabs3](https://github.com/OverkillLabs3)**: the research and patch behind No Dark Edges
- **[Kemerd / Broadside-RT](https://github.com/Kemerd/Broadside-RT)**: the projection method used by the FOV patch

The credits in the main [README](../README.md) apply too.

## Licence note

The upstream repository has no licence file. The FOV code carries a **GPL-3.0** note in its source (`src/asm/fov.asm`), because its filter rule is derived from VIctory-NVIDIA-RT.
