# Fallout New Vegas Isometric Mod

Version 0.2.12, experimental, for New Vegas and for Tale of Two Wastelands.
Plays Fallout: New Vegas the way Fallout 1 and 2 played: a fixed top-down view at their own angle,
turn-based fights with action points, and the game's own interface. It is the same mod as the Fallout 3
Isometric Mod, built for New Vegas.

**What has been tried in New Vegas:** Goodsprings and the road out of it. The top-down camera indoors
and out, walking by mouse (across cell borders, into and out of houses), the bottom bar, the minimap
and quest tracker, the flat Pip-Boy with its page buttons, travel from the world map, a turn-based
fight with aimed shots, a creature fleeing and the fight ending, dialogue and a talking head (Doc
Mitchell); fights on the hex grid in Goodsprings (geckos with Sunny Smiles, the Powder Ganger gunfight)
and in Primm, on the street and inside the Bison Steve hotel; the menus of a new game (name, looks, points,
tag skills, traits), crafting, Caravan, blackjack, roulette, a slot machine and the companion wheel.
**Not tried yet:** a playthrough from the start, fights with companions, the Strip and the other big places,
hardcore mode and the add-ons (Dead Money, Honest Hearts, Old World Blues, Lonesome Road). **Tale of Two Wastelands:** tried in Megaton and Springvale (camera,
roof cut, bar, minimap); a new game from Vault 101 not tried yet. Keep a save from before you install it.

## What's new in 0.2.12

- **Aim at the weapon in their hand.** The aimed shot panel has a new row for it, as in V.A.T.S. (in the default hex fights; CheerfulOptimist's idea).
  It is as hard to hit as the head. The hit does no harm to them, it wears the gun down, and a gun that breaks, or one hit
  by a critical, drops out of their hand. A grenade or a mine goes off right there, so don't stand too close.
- **Enemies with empty hands pull out another weapon** if they carry one, instead of coming at you with their fists.
- If you use the optional Fallout 1 interface, update that file too: its aimed shot panel has the new row.

## What's new in 0.2.11

- **The friends of someone you attack fight back.** After a right-click attack out of nowhere they walked away: Vulpes' squad in
  Nipton, the Powder Gangers. Now they are told at once, as in the normal game, if they can see it.
- **The room no longer spins behind a talking head.** When you talked to someone who had their back to you, the camera went
  round with them as they turned. The head now comes up once they face you.
- The optional Fallout 1 interface file has not changed since 0.2.8.

## What's new in 0.2.10

- **People no longer get stuck on corners and open doors in fights.** They were sent closer to a wall than a body fits, and
  a door standing open was not seen, so they side-stepped back and forth and sometimes gave up. Now they, and you, walk
  round corners and open doors, and look for another way when a door moves during the walk.
- The optional Fallout 1 interface file has not changed since 0.2.8.

## What's new in 0.2.9

- **Enemies who survive a grenade no longer shake.** They could tremble from the waist up, guns still raised, until your
  next turn. It happened while the mod runs the game faster: as a grenade waits to go off, and in fast enemy turns.
  New Vegas has the flinch behind it switched off by default, so few will have seen it here.
- The optional Fallout 1 interface file has not changed since 0.2.8.

## What's new in 0.2.8

- **Your character no longer disappears in a fight.** Outdoors, after the turn of an enemy far away, the game faded your
  character out by distance and never faded it back in: a health bar with nobody under it. Enemies far from the camera
  stay in sight by the same fix.
- The aimed shot box fits long names.
- Fixed: with the optional Fallout 1 interface, the inventory wrote an item over your character's numbers right after the
  game's one-time help about apparel closed.
- Fixed: with the optional Fallout 1 interface, long effects of an item ran out of the box. Update the Fallout 1 interface
  file as well for this one.

0.2.8 is on GitHub only for now (https://github.com/irmol2002-max/fallout3-classic/releases/tag/v0.2.8): BitDefender and the
scanners that share its results flag its dll, which looks like a false positive. Nexus and ModDB stay at 0.2.3. The release
page has the details.

## What's new in 0.2.7

- **Fixed a crash at the end of your turn,** most often after loading a save made in the middle of a fight
  (CheerfulOptimist's report). An enemy with an empty gun set it off.
- **Aimed shots hit the body part you pick.** Many shots that hit used to count as leg hits, head shots too
  (CheerfulOptimist's report). A shot to the head does its double damage now.
- **Grenades go off at the enemy you throw them at,** near, far, uphill and downhill. Some throws were too weak, and
  grenades flew right through people (CheerfulOptimist's report). An enemy out of reach is marked "too far to throw".
- **Bursts at arm's length do their full damage.** With the enemy right in front of you, only the first round counted.
- Fixed: with the optional Fallout 1 interface, a talk under a roof or indoors with someone who has no talking head showed an
  empty white or black picture. It shows the two of you now.
- Fixed: with the optional Fallout 1 interface, you could not see what a body or container holds until you pointed at it
  (Catmole's report).
- Fixed: a crash on a critical hit with lStewieAl's Tweaks installed, so in Tale of Two Wastelands setups too.
- Click-to-walk crosses curbs and small steps where it used to take a long way round.
- Fixed: going to first person and back in the middle of a fight filled your action points up again.
- There is no 0.2.6 for New Vegas: that one was for Fallout 3 only.

## What's new in 0.2.5

- Fixed: with the LOD Flicker Fix mod installed, ceilings, roofs and walls stood between you and the camera, and the
  combat grid was drawn over walls. The ceiling cut and the see-through walls work together with that mod now
  (CheerfulOptimist's and flynntaggart7056's reports).
- **Space jumps** outside a fight, as in the regular game (CheerfulOptimist's idea). In a fight it still ends your turn.
- The mod finds its own pictures and menus even with archive invalidation turned off.
- There is no 0.2.4 for New Vegas: that one was for Fallout 3 only.

## What's new in 0.2.3

- The mod is called Fallout New Vegas Isometric Mod now, in the game as well.
- **What belongs to someone else glows red** under the pointer and while Alt is held, containers included, so you
  don't steal by accident (symesad's idea). The first click on such an item still only warns you.
- Fixed: clicking to walk did nothing when another mod's script lets go of the Forward key, as a sprint
  mod for Fallout 3 does.
- When the mod frees you from a tight spot it now sets you on the floor itself, not where the game's path map says
  the floor is.
- Fixed: the zip of 0.2.1 and 0.2.2 could unpack wrongly on Linux and Steam Deck (backslashes in its folder names).

## What's new in 0.2.2

- Fixed: with lStewieAl's Tweaks installed the hex grid could stay off, and fights fell back to the turn-based ones
  without it. Tale of Two Wastelands setups have that plugin, so the grid was missing there.

## What's new in 0.2.1

- Fixed: blood and other marks on the ground came out as black squares where a pavement or wall is drawn see-through.
- Fixed: after getting stuck at the edge of a floor you could fall out of the world.
- Fixed: in some places the lower half of the hex grid took no click, or marked the wrong hex.
- Fixed: a click on the last letter of the bar's END TURN did nothing.

## What's new in 0.2.0

- **Fights on a grid of hexes, the new default.** Click a hex to walk there or an enemy to attack; blue hexes
  leave you the points to attack, amber ones do not, and shields show what gives cover. The mod decides, walks
  and rolls for everyone in the fight, as Fallout 1 did. The turn-based fights of 0.1 are still there:
  `Mode=Turns` under `[Combat]` in `isometric.ini`.
- **A new optional Fallout 1 interface**, a separate download that takes the place of the metal bar add-on:
  **every menu laid out as Fallout 1's own screens.** The brown bar with its number counters; the inventory with
  the turning figure, the ARMOR, ITEM and AMMO slots and the green readout; the character screen with all of its
  parts at once and the card at the lower right; the Pip-Boy with its glass, tubes and note; talking and trading
  through the picture tube; loot, the called shot, message boxes, level up, the main and pause menus.
- **Xbox controller support** (see Controller below). Tried with an emulated pad only so far: tell me how a real
  one does.
- **Real-time fights (experimental)**, `Mode=Action`: the fights as a twin-stick shooter seen from above.
- Fixed: the ring under your feet could vanish near water.
- Fixed: loading a save in the middle of a fight kept the old fight going.

## What's new in 0.1.6.7

- Fixed: after about two minutes without a key press, the bar's INV, CHA and MAP buttons and the
  Pip-Boy keys did nothing until you walked.
- Fixed: a crash in New Vegas's own path finding when the game ran short of memory, for example on
  entering a house with many mods and no 4GB patch. The 4GB patcher is still recommended.

## What's new in 0.1.6.6

- Fixed: the lists of the Pip-Boy answered the mouse only in their left part. The whole row does now.
- Fixed: the page for a weapon's mods was not drawn, so you could not fit a mod in the top-down view.
- Fixed: the repair page sat in the corner over a black panel. It is in the middle now, like the others.
- Fixed: the bottom bar stayed on screen over the casino games, crafting and the choice of traits. It is
  hidden while one of them is open.

## What's new in 0.1.6.5

- Fixed: moving the mouse turned your character on the spot in the top-down view (LeeborTheHermit's
  report). The mouse only points there now; in first person it looks around as before.

## What's new in 0.1.6.4

- Fixed: attacks did nothing with **JIP LN NVSE** installed, so nobody could fight in Tale of Two
  Wastelands, which needs it. JIP LN changes the command the mod used to press Attack.
- Fixed: the help the game shows the first time you open a Pip-Boy page was not drawn, and Tab did not
  close the Pip-Boy until you pressed E. It shows now, with its Close button.
- Fixed: **F** (first person) sometimes left the camera behind your character instead.
- **F8** during the opening now says that the view comes on by itself when the opening is over, and no
  longer leaves the view off afterwards.

## You need

- Fallout: New Vegas for PC, version **1.4.0.525** (the Steam and GOG releases).
- **xNVSE** 6.4 or newer, from https://github.com/xNVSE/NVSE/releases. Start the game with
  `nvse_loader.exe` (or with the 4GB patcher, which starts xNVSE by itself).
- **Recommended for stability:** the **4GB patcher** (Nexus Mods, New Vegas, mod 62552) and a heap
  replacer or **NVTF (New Vegas Tick Fix)**. Unpatched New Vegas can crash in its own memory allocator
  when loading busy interiors and in big fights at 4K, with or without this mod.
- For Tale of Two Wastelands, only what TTW itself needs: its own NVSE plugins (TTW NVSE plugin,
  JIP LN, JohnnyGuitar, lStewieAl's Tweaks, ShowOff), the 4GB patch and `bBackgroundLoadLipFiles=1` in
  `FalloutCustom.ini`. TTW names any that are missing in a message box when a save loads.

## Install

1. Copy this archive's `Data` folder over the game's `Data` folder (or install it with your mod manager).
2. Add the line `Isometric.esp` to `%LOCALAPPDATA%\FalloutNV\plugins.txt`, or tick it in your mod manager.
3. Start the game with xNVSE and load a save.

It puts two menu files in `Data\menus`: the HUD (`menus\main\hud_main_menu.xml`) and the Pip-Boy's
page buttons (`menus\isometric\pip_tabs.xml`). An interface mod that replaces the HUD file (DarNified
UI, or one installed through UIO) will not work together with it; not tried yet. Vanilla UI Plus leaves that file
alone, its author says, so the two should work together.

The optional Fallout 1 interface (every menu laid out as Fallout 1's screens) and the optional isometric
camera are archives of their own: install them after this one.

### Nothing happens in game (the normal camera, F8 does nothing)

Then the plugin did not load. The game also says so in a message box ("Fallout New Vegas Isometric Mod is
not running") a few seconds after a save loads. Check, in this order:

1. The game was started with xNVSE (Steam's Play button starts it without, unless the 4GB patcher is
   installed).
2. `Data\NVSE\Plugins\isometric_nv.dll` is really in the game folder.
3. Open `nvse.log` in the game folder. It should have a line ending
   `isometric_nv.dll (isometric; version 1; infoVersion 1) loaded correctly`.
4. If it loaded, the game folder has an `isometric.log`. Please post it (and `nvse.log`) with your report.

## How it differs from Fallout 3

- The opening at Doc Mitchell's house plays as it always did; the mode comes on by itself when its quest,
  "Ain't That a Kick in the Head", is over.
- The bar, the minimap and the quest tracker take the HUD colour you set in the game's options.
- Talking heads: the characters with a voice of their own (Doc Mitchell, Benny, Boone, Cass, Veronica,
  Arcade, Caesar, Mr. House, Raul, Lily and the others). Sunny Smiles and others with a shared voice
  talk in the dialogue box.
- The Mod Configuration Menu page is Fallout 3's; in New Vegas the settings are in the ini only.
- Indoors, New Vegas's fake bounce light (glowing cards along the walls and light rays at the windows)
  is left out while the mode is on: with the ceiling cut away it showed as glowing lines on the walls.

## Controls

The same as in the Fallout 3 Isometric Mod: left click to walk, use, talk and (in a fight) attack; right click
twice on someone to attack; right click in a fight for an aimed shot (a body part, or the weapon in their hand); Space or END TURN ends your turn (outside a fight Space jumps).
Fights are turn-based on a grid of hexes: click a hex to walk there (blue: you can still attack, amber: only
the walk; shields show cover), W A S D move the view. `Mode` in the ini plays them without the grid
(`Turns`) or in real time (`Action`, experimental).
The mouse wheel zooms slightly; Left and Right arrow turn the view a quarter; Alt highlights what you
can use; F switches to first person and back; N shows or hides the minimap; F8 turns the mode off and
on; Tab or INV / CHA / MAP open the Pip-Boy.

## Real-time fights (experimental)

`Mode=Action` under `[Combat]` in `isometric.ini` plays fights in
real time, as a twin-stick shooter seen from above. W A S D move, the pointer aims, and holding the right
mouse button fires; the left one does too with the weapon out and nothing usable under the pointer. A line
from the gun shows where the shot goes, and it goes for the enemy nearest the pointer along that line. There
are no action points, no hit roll and no turns.

## Controller

An Xbox controller works in every mode (tried with an emulated pad only so far; `Gamepad=0` under `[Controls]` leaves it to the game):

| | |
|---|---|
| Left stick | walk (in a menu: move the pointer) |
| Right stick | move the pointer (real-time fights: aim) |
| A | left click (real-time fights: use the nearest thing) |
| Right trigger | right click (real-time fights: fire) |
| B | the Pip-Boy, and back out of a menu |
| X | reload; held, weapon away or out |
| Y | end your turn |
| Shoulder buttons | turn the view a quarter (in the Pip-Boy: the page before or after) |
| Pad up / down | zoom (in a menu: scroll the list) |
| Left trigger (held) | highlight what can be used |
| Left stick pressed | sneak |
| Right stick pressed | first person and back |
| Start | the game menu |

## Settings

`Data\NVSE\Plugins\isometric.ini`, the same file as Fallout 3's: each line is explained in it, and a
change saved while the game runs takes effect within a second. The keys are DirectInput scan codes
(F8 is 66). `ClassicMusic` has not been tried in New Vegas.

## Remove

Delete `isometric_nv.dll` and `isometric.ini` from `Data\NVSE\Plugins` (and `isometric_square.ini` if
you have the camera add-on), `Isometric.esp` from `Data`, the folder `Data\textures\interface\isometric`,
`Data\menus\main\hud_main_menu.xml` and the folder `Data\menus\isometric`. Take the line `Isometric.esp`
out of `plugins.txt`.

## Credits

- The xNVSE team: the script extender this plugin is written for.
- The FOSE team, Fallout3-FLOW (MIT), ButcherPeteFOSE and f3_decomp by momusdigital (CC0): the Fallout 3
  build this one comes from.
- The optional Fallout 1 interface: metal surfaces from ambientCG (CC0); lettering from the fonts Londrina Solid, PT Sans,
  Fjalla One, Reenie Beanie and Leckerli One (SIL Open Font License).
- Written with an AI coding assistant (Claude).

Fallout is a trademark of its owner. This mod is not affiliated with or endorsed by them, contains
no game executable, and needs your own copy of the game.
