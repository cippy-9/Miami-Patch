<h1 align="center">Miami-Patch</h1>

<p align="center">
  <strong>A personal fork of VI-Patch, patches for Grand Theft Auto VI PS5.</strong><br>
</p>

<p align="center">
  <code>PPSA01547</code> / <code>PPSA38500</code> <code>01.003.001</code> with vi-lite &nbsp;&middot;&nbsp;
  <code>PPSA38500 01.002.001</code> with the VI-Patch payload
</p>

---

A personal fork of [VI-Patch](https://github.com/ZiZc3/VI-Patch) 1.9.5 by ZiZc3.

## PPSA01547 and PPSA38500, 01.003.001 (latest)

`PPSA01547` and `PPSA38500` share the same 01.003.001 executable, so the same `vi-lite.elf` works on both. It only writes to the game when the bytes in memory match 01.003.001, so on another version it changes nothing.

Use [**vi-lite**](vi-lite/): a small payload with Vivid, Weather, Time of Day, third person FOV, Freecam, Custom Radio (your own music), gore and a few screen effect toggles in its own VI-PATCH tab. It does not include the police accuracy change below.

**Why "lite"?** The full VI-Patch payload has a lot: 60 / 40 FPS, forced 120 Hz, gyro aim, first person and many color filter presets. I removed the FPS changes and the extra color filter presets and kept only the quality-of-life mods, so it stays light and does not change how the game performs. Only **Vivid** is kept from the color filters. What is inside: Vivid, Weather, Time of Day, third person FOV, skip intro logos, Freecam, Custom Radio, gore and dismemberment, and the screen toggles (No Vignette, No Dark Edges, No Motion Blur, No Depth of Field, No Lens Flare). Details are in the [vi-lite README](vi-lite/README.md).

**Download:** [`vi-lite.elf`](https://github.com/MochiKernel/Miami-Patch/releases/latest) from the latest release (or [from this repository](vi-lite/vi-lite.elf)), then send it before you start the game.

> [!NOTE]
> vi-lite is not in the PS5 Payload Manager list, but you can add it yourself: import `vi-lite.elf` from a USB drive in Payload Manager and run it from there. Any other payload loader works too.

### New in 0.8: Custom Radio

Play your own music on the in-game radio.

1. Put MP3, FLAC, WAV or OGG files in `/data/vi-patch/radio/` on the PS5.
2. Send `vi-lite.elf`, start the game and load your save.
3. In a car, pick **Custom** on the radio wheel.

Skip songs with **R2 / L2** while the wheel is open, or **L3 + D-pad Right / Left** at any time. More in the [vi-lite README](vi-lite/README.md#custom-radio).

| Vivid off | Vivid on (strength 10) |
|---|---|
| <a href="images/vivid/off.jpg"><img src="images/vivid/off.jpg" width="420" alt="Vivid off"></a> | <a href="images/vivid/on.jpg"><img src="images/vivid/on.jpg" width="420" alt="Vivid on"></a> |

## PPSA38500, 01.002.001

The VI-Patch payload with two payload-only changes:

- **Vivid color filter**: replaces the Matrix preset (number 11). More saturation, more contrast and a small exposure boost. Pick it in the VI-PATCH tab → Picture.
- **More accurate police**: `police` and `police_ambient` accuracy goes from 35% to 45%, and `police_tactical` from 40% to 50%. It is applied automatically, with no on/off setting.

Tested on GTA VI **01.002.001**, PS5 firmware **13.60**.

> [!IMPORTANT]
> For these changes on 01.002.001, send [`src/vi-patch.elf`](src/vi-patch.elf) from **this** repository before you start the game. The upstream releases and Payload Manager source do **not** have them.
>
> To build it yourself:
>
> ```bash
> PS5_PAYLOAD_SDK=/path/to/ps5-payload-sdk bash src/build.sh
> ```

## Contributing

This is a personal fork and I am not actively maintaining it.

- **Pull requests:** only fixes for mods that are already here (for example, you got No Lens Flare working when it did not).
- **New features:** not accepted here, but **you are welcome to fork** and use this as your base. [vi-lite](vi-lite/) already has its own tab in the game's Settings, with toggles and sliders, so you can add your own mods to it.
- **Issues:** closed.

## Credits

This fork is other people's work with a few changes on top. Thank you to:

- **[ZiZc3](https://github.com/ZiZc3/VI-Patch)**: VI-Patch itself, the base of everything here
- **[Akoi89](https://github.com/Akoi89)**: Some 01.003.001 port used by vi-lite
- **[SoftCastleCode](https://github.com/SoftCastleCode)**: Freecam, and the color filter that Vivid is built on
- **[OverkillLabs3](https://github.com/OverkillLabs3)**: No Dark Edges
- **[Kemerd / Broadside-RT](https://github.com/Kemerd/Broadside-RT)**: the projection method of the FOV patch
- Everyone in the [full VI-Patch credits](https://github.com/ZiZc3/VI-Patch#credits), including Criminal, HSgod, Eizovoid, illusionyy, idarius, TaPiOn-, Swordpdf, gfgerard and lowbit

## Everything else

Everything else is the same as the original repository: the full patch list, how to install, the XML and payload options and the screenshots are in the [**VI-Patch README**](https://github.com/ZiZc3/VI-Patch#readme).
