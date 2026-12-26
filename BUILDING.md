# Building Fallout 3 Isometric Mod

This is the source of `isometric.dll`, the FOSE plugin in Fallout 3 Isometric Mod (Nexus Mods, Fallout 3,
mod 27873), and of `isometric_nv.dll`, the xNVSE plugin in Fallout New Vegas Isometric Mod (the same mod for New Vegas
and Tale of Two Wastelands). Each tag is the exact source of a release: `v0.1.6` and `v0.1.6.1` of Fallout 3
Isometric Mod (`v0.1.6.2` on the branch `fallout3-0.1.6.x`), `v0.1.6.2-nv` of Fallout New Vegas Isometric Mod. For 0.1.6.5: `v0.1.6.5` is New Vegas, `v0.1.6.5-fo3` (branch `fallout3-0.1.6.x`) is Fallout 3. For 0.1.6.6 and 0.1.6.7 the same: `v0.1.6.6` and `v0.1.6.6-fo3`, `v0.1.6.7` and `v0.1.6.7-fo3`. From 0.2.0 on both games are built from the same tag. (`v0.2.2` was released for New Vegas only, `v0.2.4` and `v0.2.6` for Fallout 3 only.)

## The plugin (isometric.dll)

You need Windows, Visual Studio 2022 or later with "Desktop development with C++" (0.1.6 was built
with Visual Studio 2026, MSVC 14.51) and CMake 3.20 or later.

1. Get FOSE 1.3 beta 2 (`fose_v1_3_b2.7z`, https://fose.silverlock.org/). Copy its `src` folder to
   `extern/fose_src`, so that `extern/fose_src/fose/fose/GameAPI.cpp` exists. FOSE's source is not
   ours to publish, so it is not in this repository; the plugin builds against it unchanged.
2. From the repository's root:

   ```
   cmake -S plugin -B plugin/build -A Win32
   cmake --build plugin/build --config Release
   ```

3. The plugin is `plugin/build/Release/isometric.dll` (32-bit, like the game). The build also runs
   three small self-tests of the turn, path and hex grid logic (`turns_test`, `nav_test`, `tactics_test`)
   and stops if they fail.

Built this way from `v0.1.6`, the DLL is the released one's size (577,536 bytes) and differs from it
only in 57 bytes of build timestamps and debug information.

## The New Vegas plugin (isometric_nv.dll)

The same sources, built against xNVSE instead of FOSE.

1. Get xNVSE's source, version 6.4.9 (https://github.com/xNVSE/NVSE, tag `6.4.9`). Copy it to `extern/xnvse`,
   so that `extern/xnvse/nvse/nvse/GameAPI.cpp` exists. Like FOSE's, it is not ours to publish.
2. The same two `cmake` commands build both plugins once it is there; the New Vegas one is
   `plugin/build/Release/isometric_nv.dll`. Without `extern/xnvse` only `isometric.dll` is built.

`plugin/nv/shim` maps FOSE's header names to xNVSE's, so the sources compile unchanged; `G(fo3, nv)` in
`plugin/src/game.h` gives each engine address for the game being built (`GAME_NV`), and `plugin/src/forms.h`
names the form ids. Its esp and HUD: `python tools/build_esp.py "<New Vegas folder>"` writes
`esp_build_nv/Isometric.esp` from `FalloutNV.esm`; extract New Vegas's menus into `extern/menus_vanilla_nv`
with `tools/bsa_extract.py`, then `python tools/build_menus.py nv` writes `menus_build_nv/`.
`tools/deploy.ps1 -NV` and `tools/package.ps1 -NV` build, install and pack it (`tools/nv_text.ps1` renames the
ini files for it). xNVSE loads it into FalloutNV.exe 1.4.0.525; it does what the Fallout 3 plugin does, at
New Vegas's addresses, with its settings in `Data\NVSE\Plugins\isometric.ini`.

## The rest of the release archive

- `Isometric.esp`: `python tools/build_esp.py "<Fallout 3 folder>"` writes `esp_build/Isometric.esp`
  from records in the game's `Fallout3.esm` (Python 3, standard library only).
- The HUD files: extract the game's menus once with
  `python tools/bsa_extract.py "<Fallout 3 folder>/Data/Fallout - Misc.bsa" extern/menus_vanilla "menus\\"`,
  then `python tools/build_menus.py` writes `menus_build/` (the edited HUD file and the mod's pictures).
- The optional Fallout 1 interface: `python tools/fo1_art.py` draws its pictures (Python 3 with Pillow, NumPy and
  SciPy; it fetches surface scans and fonts, listed at its top), `tools/fo1_font.py` its lettering, and
  `tools/fo1_menus.py` (with `nv` for New Vegas) lays out its menus from the game's own, extracted as above.
- `tools/deploy.ps1` builds all of it and installs it into a Fallout 3 folder; `tools/package.ps1`
  makes the release zips from what it built.

## What the plugin does

FOSE loads it into Fallout3.exe (version 1.7.0.3). It changes the running game in memory only:
call and jump patches at fixed addresses of that exe (camera, input, HUD, menus, combat), written
with `VirtualProtect`, and console commands run through FOSE. It reads its settings from
`Data\FOSE\Plugins\isometric.ini` and writes its log to `isometric.log` in the game folder. With the
optional `ClassicMusic` setting it copies another mod's music files (if the player put them in
`Data\FOSE\Plugins\isometric_skins`) into `Data`, moving the game's own aside, and puts them back
when the setting is turned off; it only ever removes the copies it listed in its own record files
(`plugin/src/skin.cpp`). It makes no network connections and starts no other programs.

## Credits

Engine addresses and class layouts came from Fallout3-FLOW (MIT), ButcherPeteFOSE and
f3_decomp by momusdigital (CC0), and for New Vegas from fnv_decomp by momusdigital (CC0), xNVSE and
JIP LN NVSE, and were checked against the games. Written with an AI coding
assistant (Claude).
