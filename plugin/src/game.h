// The game this build is for. The plugin is one source tree built twice: for Fallout 3 against FOSE, and
// for New Vegas (GAME_NV) against xNVSE. G(fo3, nv) gives an engine address or offset for this build's
// game, so both stay readable side by side. A 0 in the nv slot means New Vegas has no such thing: the
// code using it checks for that.
#pragma once
// GN is the same for a name (a member, a type), which must not be put in brackets.
#ifdef GAME_NV
#define G(fo3, nv) (nv)
#define GN(fo3, nv) nv
#else
#define G(fo3, nv) (fo3)
#define GN(fo3, nv) fo3
#endif

// The script extender's plugin folder, where the plugin, its ini and its add-on files live.
#define PLUGIN_DIR GN("Data\\FOSE\\Plugins\\", "Data\\NVSE\\Plugins\\")
// xNVSE's DisableControl also stops the plugin's own TapControl unless it is told to block only the player's
// presses (mask 1), which is all FOSE's ever blocks: in New Vegas the Attack the plugin pressed never fired
// (2026-12-18). Appended to every "DisableControl n".
#define PLAYER_ONLY GN("", " 1")
