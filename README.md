# Fallout 3 Isometric Mod

Version 0.2.12, experimental. Plays Fallout 3 the way Fallout 1 and 2 played: a fixed top-down view at their own angle,
turn-based fights with action points, and Fallout 3's own interface.

**Project status:** I'm working on other projects too, but I keep patching this one as bugs are reported
and ideas come in. The core conversion is genuinely playable—the main quest has been played from the
escape from Vault 101 to its ending (the code typed at the purifier's keypad and closing slides),
along with all five add-ons (Broken Steel, Operation Anchorage, The Pitt, Point Lookout, Mothership
Zeta) to their ends (long walks between places skipped, a few steps and some long fights by console)
and 13 major side quests. The opening (birth to the G.O.A.T.) and many remaining side quests have not
been played through end to end, and rough edges remain. If you run into tight clutter, awkward stairs,
or elevated balcony switches, use the dedicated **1ST [F]** button on the HUD bar (or press **F**) to
hop straight into First Person and right back. Keep a save from before you install it.

## What's new in 0.2.12

- **Aim at the weapon in their hand.** The aimed shot panel has a new row for it, as in V.A.T.S. (in the default hex fights; CheerfulOptimist's idea).
  It is as hard to hit as the head. The hit does no harm to them, it wears the gun down, and a gun that breaks, or one hit
  by a critical, drops out of their hand. A grenade or a mine goes off right there, so don't stand too close.
- **Enemies with empty hands pull out another weapon** if they carry one, instead of coming at you with their fists.
- If you use the optional Fallout 1 interface, update that file too: its aimed shot panel has the new row.

## What's new in 0.2.11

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
- The optional Fallout 1 interface file has not changed since 0.2.8.

## What's new in 0.2.8

- **Your character no longer disappears in a fight.** Outdoors, after the turn of an enemy far away, the game faded your
  character out by distance and never faded it back in: a health bar with nobody under it. Enemies far from the camera
  stay in sight by the same fix.
- The aimed shot box fits long names, such as "Super Mutant Behemoth".
- Fixed: with the optional Fallout 1 interface, long effects of an item ran out of the box. Update the Fallout 1 interface
  file as well for this one.

## What's new in 0.2.7

- **Grenades go off at the enemy you throw them at,** near, far, uphill and downhill. Some throws were too weak, and
  grenades flew right through people (CheerfulOptimist's report). An enemy out of reach is marked "too far to throw".
- **Aimed shots hit the body part you pick.** Many shots that hit used to count as leg hits, head shots too
  (CheerfulOptimist's report). A shot to the head does its double damage now.
- **Bursts at arm's length do their full damage.** With the enemy right in front of you, only the first round counted.
- **Click-to-walk crosses long curbs as well,** such as the one before the Super-Duper Mart's left door (CheerfulOptimist's report).
- Fixed: with the optional Fallout 1 interface, a talk under a roof or indoors with someone who has no talking head showed an
  empty white or black picture. It shows the two of you now.
- Fixed: with the optional Fallout 1 interface, the Mod Configuration Menu's page was black, and the bottom bar lay over it
  (Ayyylmao007's report). Update the Fallout 1 interface file as well for this one.

## What's new in 0.2.6

- **Click-to-walk crosses curbs and small steps.** Where the game's own path map has no link across one, the character
  used to walk a long way round, or stop short (CheerfulOptimist's report). When the straight line can be walked, it is.
- Fixed: going to first person and back in the middle of a fight filled your action points up again.
- Burst weapons should no longer fire single shots after you went to first person and back in a fight (a report on Nexus):
  the switch lets go of the trigger now.

## What's new in 0.2.5

- Fixed: with the LOD Flicker Fix mod installed, ceilings, roofs and walls stood between you and the camera, and the
  combat grid was drawn over walls. The ceiling cut and the see-through walls work together with that mod now
  (CheerfulOptimist's and flynntaggart7056's reports).
- **Space jumps** outside a fight, as in the regular game (CheerfulOptimist's idea). In a fight it still ends your turn.

## What's new in 0.2.4

- Fixed: on a Fallout 3 without archive invalidation, as a fresh install is, the bottom bar and the quest tracker
  never showed, and the Fallout 1 interface was full of "PipOS Error -26 [File Not Found]" (xFaLL3NighTx's report).
  The mod finds its own files now whatever that setting says. Only this main file needs updating.

## What's new in 0.2.3

- The mod is called Fallout 3 Isometric Mod now, in the game as well.
- **What belongs to someone else glows red** under the pointer and while Alt is held, containers included, so you
  don't steal by accident (symesad's idea). The first click on such an item still only warns you.
- Fixed: clicking to walk did nothing with the "Animated Sprinting" mod installed (CheerfulOptimist's
  report). Both work together now.
- When the mod frees you from a tight spot it now sets you on the floor itself, not where the game's path map says
  the floor is.
- Fixed: the zip of 0.2.1 could unpack wrongly on Linux and Steam Deck (backslashes in its folder names).

## What's new in 0.2.1

- Fixed: blood and other marks on the ground came out as black squares where a pavement or wall is drawn see-through.
- Fixed: after getting stuck at the edge of a floor you could fall out of the world (by the Super-Duper Mart's inner door).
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
- The bar's MAP button always opens the world map now.

About the new Fallout 1 interface:

- It replaces none of the game's files: its menus, pictures and lettering are in folders of their own, and the mod
  shows them in place of the game's. `Fallout1Menus=0` under `[Interface]` in `isometric.ini` (or the switch in the
  Mod Configuration Menu) goes back to the plain one, from the next start of the game. If the
  earlier metal add-on is still installed, the new one is shown.
- Drawn for this mod: nothing is taken from Fallout 1. Computers, the S.P.E.C.I.A.L. book and the machine that shows
  your face are things in the game's world: they stay as they are, with the new lettering. In a language that needs
  letters the new lettering does not have (Russian, Polish, Czech and others), the game's own letters stay. Other interface mods' menus do not show while it is on.

## What's new in 0.1.6.7

- Fixed: after about two minutes without a key press, the bar's INV, CHA and MAP buttons and the
  Pip-Boy keys did nothing until you walked.

## What's new in 0.1.6.6

- Fixed: the lists of the Pip-Boy answered the mouse only in their left part. The whole row does now.
- Fixed: the repair page sat in the corner over a black panel. It is in the middle now, like the others.

## What's new in 0.1.6.5

- Fixed: moving the mouse turned your character on the spot in the top-down view. The mouse only points
  there now; in first person it looks around as before.
- Fixed: **F** (first person) could leave the camera behind your character instead.
- **F8** during the opening now says that the view comes on by itself when the opening is over.

## What's new in 0.1.6.3

- Fixed: with FOSE 1.2 the camera worked but fights stayed real time (an Epic player's report). The
  plugin now reads the game's own conditions itself when FOSE does not offer them.
- Fixed: the bar's **1ST** button could fire a shot in first person when the click was held a moment.
- Fixed: the mod could stay off ("Fallout 3 Isometric Mod is not running") with the plugin loaded, when another
  plugin opened a window of its own first: the mod now hooks the game's own window.
- The install notes and the "not running" message now say how to start a game patched with the
  Anniversary Patcher: with `Fallout3.exe`, which loads FOSE by itself (`fose_loader.exe` then reports
  an unknown version).

## What's new in 0.1.6

- **Live minimap** in the top right corner: the ground you can walk on around you, people, enemies (red),
  doors and places, with an arrow toward your current quest target (through the door out when it is
  elsewhere). Under it, an MMO-style **quest tracker**: the quest, its objective and how far it is.
  **N** shows or hides both; `[Minimap]` in `isometric.ini` sets the range or turns either off.
- **Settings in game** with the Mod Configuration Menu (Nexus Mods, Fallout 3, mod 27695, a separate
  download): Esc > Mod Configuration Menu > Fallout 3 Isometric Mod has every setting, keys included. A change
  to `isometric.ini` now takes effect while you play, whether made there or by hand.
- The keys are now in `[Hotkeys]` as scan codes, the numbers FOSE and the Mod Configuration Menu use. An
  older `isometric.ini` with `[Keys]` still works.
- Fixed: with an older FOSE the plugin crashed while loading ("disabled, fatal error occurred while
  loading plugin"; ArmitageTheThird's report on GOG with Mod Organizer 2). FOSE 1.3 beta 2 is still the
  one to use.
- The camera no longer bobs up and down as you walk over uneven ground (mirambel1817's report): it follows
  your height smoothly.
- Left and Right arrow now turn the view the other way round (CheerfulOptimist's suggestion).

## What's new in 0.1.5

- **The trimetric camera is now the default**: Fallout 1 and 2's own angle, turned 30 degrees and tilted
  25.66 (CheerfulOptimist's suggestion). The square view of 0.1 to 0.1.4 is now an optional add-on, a
  separate download: **the isometric camera** (`Data\FOSE\Plugins\isometric_square.ini`; delete it to go
  back), or `View=Isometric` in `isometric.ini`. The trimetric add-on is no longer needed and can be
  deleted (`isometric_trimetric.ini`).
- Fixed: clicking a pile of ammunition (a dropped stack, loose rounds) took one round instead of all of
  them.
- **Enemy turns play at normal speed by default.** Fallout 1's quicker enemy turns are an option:
  `EnemyTurnSpeed=2` in `isometric.ini` (the Pip-Boy radio and people talking stay at normal speed).
- Fixed: nothing could be dropped from the Pip-Boy in the top-down view. Right click an item on the items
  page to drop it; for a stack the game asks how many, and its slider and buttons work with the mouse.
- **STATS, ITEMS and DATA buttons under the open Pip-Boy page**: go to another page without closing the
  Pip-Boy and opening it again.

## What's new in 0.1.4

- **The Fallout 1-style interface: a dialogue screen under the talking heads.** The character's lines and
  your replies now sit on a screen in a riveted console under the head, as wide as the head's frame, in
  place of bare black. Update the main file and the interface add-on together: the console needs both.
- Fixed: with the interface add-on, an instrument panel beside a talking head could vanish, or be cut off
  halfway down.

## What's new in 0.1.3

- An optional add-on, a separate download: **the Fallout 1-style interface**. The bottom bar in a riveted
  metal panel with screens for the log, the weapon and health, raised buttons with red lamps; the aimed-shot
  panel in a metal screen; and the talking heads in a monitor bezel between two instrument panels, the
  character's lines on black below, as Fallout 1 showed its heads. Same layout and buttons as the plain
  bar. It only adds pictures in its own folder (`Data\textures\interface\isometric\classic`) and
  replaces no file; delete that folder to go back to the plain bar. Drawn for this mod: nothing is taken
  from Fallout 1.
- A second optional add-on, also a separate download: **the trimetric camera**, Fallout 1 and 2's own
  camera angle. The original games' art was rendered with a camera turned 30 degrees and tilted 25.66 (their
  3ds Max setup, as documented on Vault-Tec Labs); with the add-on the top-down view uses it, slightly
  turned and lower, instead of square to the buildings. It is one small file,
  `Data\FOSE\Plugins\isometric_trimetric.ini`; delete it to go back. Without the add-on, `View=Trimetric`
  in `isometric.ini` does the same.
- **A warning when the mod isn't running.** If the game was started without FOSE, or `isometric.dll`
  didn't load, a message box now says so a few seconds after you load a save, and what to check, instead
  of nothing happening.
- **Fights: you can see what you're fighting.** "Combat begins" names the enemies, red arrows at the edges
  of the screen point to each enemy out of view (the one whose turn it is, larger), and the status line
  says where an off-screen enemy is during its turn.
- **Fights: fairer melee.** Bites and blows at you roll to hit against your armour class, as enemy shots
  already did; a blow that lands in your own turn, or that the attacker can't pay for, doesn't count. Bursts
  from automatic weapons are longer (about five rounds from an assault rifle), and attacks cost less
  (an assault rifle burst 3 AP instead of 4, so two a turn with 7 AP). `BurstSeconds` and `VatsCostPerAP`
  in `isometric.ini`.
- Fixed: people far up the screen, more of them zoomed out, slid along without moving their legs (the
  game's bone detail goes by the distance from the camera, which stands far back in this view).
- Fixed: the view was dark in some directions, with the sun shining into the camera. Outdoors the sun now
  lights the view from behind your left in every direction, at its real height in the sky.

## What's new in 0.1.2

- Fixed: on a high refresh rate screen (120, 144 or 240 Hz) the game ran far faster than the 60 frames a
  second its engine is made for, and animations and scripted scenes went wrong (the opening's birth
  scene jerked about). The game is now capped at 60 (`MaxFPS` in `isometric.ini`; 0 turns the cap off).
- Fixed: fire and smoke (a flamer, a burning radroach) washed the whole screen white and yellow. Flames
  are now drawn their real size in the top-down view.
- Fixed: patches of floor went black indoors, and moved as you walked: halls between rooms, and the floor
  under see-through walls. The walls in front of you stay see-through; the floor under them stays solid.
- Fixed: your character vanished in some conversations (the ones the game holds in first person).
- Holding the left button keeps walking toward the pointer, and a click on a hallway's far wall walks
  down the hallway instead of back into the room you are in.
- The area that picks a character or creature is now about its body's size, so you can walk right up
  beside a radroach without clicking it.
- Fixed: at high resolutions (4K) nothing on the Pip-Boy's pages answered a click in the top-down view
  (items, tabs, buttons). The pages had been drawn in the right place since 0.1.1, but their clicks were
  still tested where the 3D Pip-Boy's screen would be.
- Fixed: what people said in an enemy's turn came out high-pitched, since the game clock runs faster
  through enemy turns (`EnemyTurnSpeed`). Time now runs at normal speed while anyone in the fight talks.
- The words shown over people's heads are smaller.
- Fixed: your character's model could aim straight up or down (a look kept from first person or the
  Pip-Boy map). It now always looks level in the top-down view.
- Shadows now show in the top-down view: the game faded them out long before the camera's distance.
- Fixed: an enemy knocked down (a crippled leg) could not be clicked where its body lay, nor a body
  the physics threw across the room be looted.
- Fixed: someone fighting your enemies (Tom Holden against the vault's guards) was treated as an enemy,
  and a click could kill him.
- Fixed: an enemy waiting for its turn could drift off toward its post while its body stood still, so
  shots went to the empty spot and it seemed to teleport when its turn came (Security Chief Hannon).
- Characters on your side that you cannot see no longer hold up the fight for three seconds each.

## What's new in 0.1.1

- Fixed: the Pip-Boy's pages sat small and off its screen in first person. They now sit on the Pip-Boy
  in first person and in the middle of the screen in the top-down view. The mod no longer replaces the
  Pip-Boy's menu files at all.
- Fixed: at high resolutions (4K) the Pip-Boy's lists, such as the item list, could show empty in the
  top-down view.
- Fixed: clicking open ground could pick up an item or open a container next to where you clicked.
- The Pip-Boy in the top-down view has a faint see-through backdrop instead of the monitor frame.
- Doors, containers, items and characters glow faintly under the pointer.
- The ring under the player is drawn on the floor (it tilts with slopes and goes behind your legs), and
  shows only in combat or while Alt is held.

## What it does

- **Top-down camera.** A parallel view from above at Fallout 1 and 2's own trimetric angle (or square
  to the buildings with the isometric camera add-on, or `View=Isometric` in `isometric.ini`); turn it a quarter with the Left and Right arrow keys, and smoothly zoom slightly in or out with the mouse wheel (or `=` and `-`, configurable via
  `ZoomMin`, `ZoomMax`, `ZoomStep` in `isometric.ini`). Indoors the ceiling is cut away; walls, trees
  and fog between the camera and you fade or go. Outdoors an in-engine colour grade removes Fallout 3's
  green tint in favour of the muted sepia and cool-grey look of the classic games (`ClassicLook=1`).
- **Instant First-Person navigation toggle.** Fallout 3's levels were built for first person, so
  tight interiors, stacked clutter, or elevated balcony switches can occasionally get awkward from
  above. Click **1ST [F]** on the bottom bar (or press **F**) at any time to drop straight into
  vanilla First Person with your crosshair and full controls restored, then press **F** again to snap
  back to the top-down view keeping your camera angle and zoom.
- **Live minimap.** The top right corner shows the ground you can walk on around you, drawn from the
  game's own navigation data, so it works indoors as well as out and turns with the view. Walls,
  rocks and buildings show as edges, water in blue, doors in amber, people in pale green and
  enemies in red. A yellow marker shows where the current quest objective is; when it is off the map, an
  arrow on the edge points the way (or to the door that leads there). Under the map, the current
  quest, its objective and how far it is. **N** shows or hides both; `[Minimap]` in `isometric.ini`
  sets how much ground the map covers and turns the quest tracker off (`QuestLog=0`).
- **Turn-based fights on a grid of hexes, Fallout 1's rules.** Click a hex to walk there: blue ones leave
  you the points to attack, amber ones do not, and shields on the hex pointed at show what gives cover
  (low: half, high: full). Action points from Agility, walking 1 point a hex (a metre),
  attacks 2 to 6 points by weapon, a hit roll from skill and distance, armour class from unspent
  points, aimed shots at body parts or the weapon in hand, bursts for automatic weapons, no shooting through walls. Followers and friendly
  townsfolk take their own turns on your side. V.A.T.S. is switched off. `Mode` in `isometric.ini` (or
  "Fights" on the Mod Configuration Menu page) plays them without the grid, or in real time (experimental).
- **Fallout 1's bottom bar in Fallout 3's HUD style.** The game's HUD gives way to one bar, drawn in the
  HUD's own green and font: a message log (the game's messages and quest notes too) and the live line
  (what is under the pointer, whose turn it is), action point lights in a fight, the weapon in hand with
  its ammunition and attack cost, health and armour class, SNEAK and RAD, and INV, CHA, MAP, 1ST [F] and
  END TURN buttons. A panel for aimed shots in the same style. The Pip-Boy (shown flat, in the middle of
  the screen), dialogue and menus are the game's own. A talking head (the character's own face, close up,
  Fallout 1-style) for 61 major characters; everyone keeps their full voice.
- **Mouse play.** Click the ground to walk, click a person, door or container to walk up and use
  it. W A S D walk along the screen's directions.
- **Speech over heads.** What people say in passing is written over their heads, as in Fallout 1.

The game's opening (birth to the G.O.A.T.) plays in first person as it always did; the mode comes
on by itself for the escape from Vault 101.

## You need

- Fallout 3 for PC with its executable at version **1.7.0.3**. The Steam and GOG Game of the Year
  editions are 1.7.0.4; the Fallout Anniversary Patcher (Nexus Mods, Fallout 3, mod 24913) makes
  them 1.7.0.3.
- **FOSE 1.3 beta 2**, from https://fose.silverlock.org/. After the Anniversary Patcher, start the game with
  `Fallout3.exe`: the patched exe loads FOSE by itself, and `fose_loader.exe` then reports an unknown
  version. Only an older 1.7.0.3 copy that was never patched starts with `fose_loader.exe`.

## Install

1. Copy this archive's `Data` folder over the game's `Data` folder.
2. Add the line `Isometric.esp` to `%LOCALAPPDATA%\Fallout3\plugins.txt`, or tick it in your mod manager.
3. Start the game with `Fallout3.exe` (patched game) or `fose_loader.exe` (unpatched 1.7.0.3), and load a save.

It puts one menu file in `Data\menus`: the HUD (`Data\menus\main\hud_main_menu.xml`). Another
interface mod that replaces the HUD will not work together with it.

For the optional add-ons (the Fallout 1 interface, the isometric camera), install each archive after
this one the same way (copy its `Data` folder over the game's, or add it in your mod manager). They are
independent: take either, both or neither.

### Nothing happens in game (the normal camera, F8 does nothing)

Then the plugin did not load. Since 0.1.3 the game also says so in a message box ("Fallout 3 Isometric Mod
is not running") a few seconds after a save loads. Check, in this order:

1. The game was started with FOSE: after the Anniversary Patcher that is `Fallout3.exe` itself (not
   `fose_loader.exe`, which then says the version is unknown); with Mod Organizer, run it from inside
   Mod Organizer. The game's launcher starts the game without FOSE.
2. `Data\FOSE\Plugins\isometric.dll` is really in the game folder (some mod managers, FOMM among them,
   put files elsewhere).
3. Open `fose.log` in the game folder, next to `Fallout3.exe`. It should have a line ending
   `isometric.dll (00000001 isometric 00000001) loaded correctly`. No `fose.log` at all: FOSE did not
   start. The plugin "reported as incompatible": the game's exe is not 1.7.0.3 (see You need above).
4. If it loaded, the game folder has an `isometric.log`. Please post it (and `fose.log`) with your report.

## Controls

| | |
|---|---|
| Left click on the ground | walk there (hold to keep walking) |
| Left click on a person or thing | walk up and talk, open or take |
| Left click twice on something that is not yours | steal it |
| W A S D | walk up, left, down, right on the screen |
| Space | jump (in a fight it ends your turn) |
| Mouse wheel, or `=` / `-` | slight smooth zoom in / out |
| Left / Right arrow | turn the view a quarter |
| Alt (held) | highlight loot, containers, doors, corpses, and characters, and show the ring on the floor under you (ARPG-style; both also appear automatically in combat, and outlines on whatever is under the pointer) |
| Pointer on a keypad, digits and Enter | type its code (click it first to walk up) |
| 1ST [F] button, or F | switch to First Person for tight/hard areas, and back to the top-down view |
| F8 | the mode off and on |
| Right click twice on someone | attack them |
| Right click twice on a thing | fire at it (a quest's machine, a generator) |
| In a fight: left click a hex | walk there; the number on it is what it costs |
| In a fight: left click an enemy | attack (the pointer turns into a red reticle, the chance to hit stands over the head); with fists or a blade you walk up first |
| In a fight: right click an enemy | aimed shot: pick a body part, or the weapon in their hand |
| In a fight: W A S D | move the view |
| In a fight: Space, or END TURN | end your turn |
| INV / CHA / MAP on the bar, or Tab | the Pip-Boy's pages |
| STATS / ITEMS / DATA under an open page | another Pip-Boy page |
| Right click an item on the Pip-Boy's items page | drop it (a stack asks how many) |
| 1ST [F] on the bar, or F | quick First-Person navigation toggle |
| N | show or hide the minimap |
| Esc | the game menu |

Without the grid (`Mode=Turns`), the thin ring round you on your turn is how far your action points will carry you.

## Real-time fights (experimental)

`Mode=Action` under `[Combat]` in `isometric.ini` (or Fights in the Mod Configuration Menu) plays fights in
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

`Data\FOSE\Plugins\isometric.ini`: the frame cap (`MaxFPS`, 60: Fallout 3's animations and scripted
scenes go wrong faster than that, as on a 120 or 240 Hz screen), the view (`View=Trimetric`, Fallout 1 and 2's
own angle, or `Isometric`, square to the buildings), camera angle, distance and zoom, the ceiling cut's height, classic
colour grading on or off (`ClassicLook`), indoor light, the keys, speech over heads on or off, and every
number of the fight rules. Each line is explained in the file. A change saved while the game runs
takes effect within a second (`ClassicMusic` waits for the next start).

**In game, with the Mod Configuration Menu.** With "Mod Configuration Menu" by simplycantsleep (Nexus
Mods, Fallout 3, mod 27695) installed, Esc > Mod Configuration Menu > Fallout 3 Isometric Mod changes all of
these, keys included: pick a line, press Enter and then the new key. The page is
`Data\FO3MCM\Mods\FalloutClassic.json` in this archive; without that mod it does nothing.

The keys are in `[Hotkeys]` as DirectInput scan codes, the numbers FOSE and the Mod Configuration Menu
use (F8 is 66). An `isometric.ini` from before 0.1.6 has `[Keys]` in Windows key codes instead, and
still works.

One option is another person's mod and is **not** in this archive; it is off unless its files are
present (the plugin's log says when it is asked for and missing):

- `ClassicMusic=1`: "Classic Fallout Music" by Nexux2472 (Nexus Mods, Fallout 3, mod 18652).

## Known issues

- Not played through: most side quests (The Power of the Atom, Those!, Blood Ties, The Superhuman Gambit,
  Big Trouble in Big Town, Oasis, Agatha's Song,
  Tenpenny Tower, The Nuka-Cola Challenge, You Gotta Shoot 'Em in the Head, Reilly's Rangers, The Replicated Man and Head of State are), and a new game from its first minute.
- In a fight you cannot use a door that leads elsewhere; Fallout 1 kept you on the map too.
- Doctor Barrows's clinic in Underworld could wash out to white when you walked in from the hub. It was
  probably the fire fixed in 0.1.2, but it has not been checked there since.
- A walk that cannot reach the next point of its route a short way off (clutter the map does not know)
  puts you on it.
- Outdoors at night a talking head is as dark as the scene around it.
- Scripted battles that keep sending enemies (the Hangar siege, the Bridge's ship battle in Mothership
  Zeta) are very slow in turns.
- **1ST [F] / `F` button & hotkey for hard-to-navigate areas (recommended):** use the dedicated First-Person toggle whenever a tight room, clutter pile, or high switch gets in the way.
- A switch or control on a balcony well above you is hidden by the ceiling cut and cannot be pointed
  at from below: go up to it first (or hop into First Person with `F`).
- A tree between the camera and you is taken out whole, not made see-through.
- A fight in which nobody can reach anybody for three rounds, or nobody is hurt for six, breaks off;
  it begins again when you are hurt, when you attack, or when you have moved well away.
- Speech over heads can go over the wrong person when two people near you talk at once.
- In a fight, damage from an explosion or a stray shot is credited in the log to whoever's turn it is.
- A round with 20 enemies takes about 35 seconds.
- Automatic weapons always fire a burst; there is no single-shot mode.
- The cost shown for walking is the straight-line distance; a way round a wall costs more.

## Other mods

Reported by players, not tested here:

- **Enhanced Camera** takes over the camera: with it, F switches to the game's own third-person view
  instead of the top-down view's first-person hop, and the mouse does nothing there. Leave it off.
- **Command Extender**: one player saw clicks on the ground make the player run on the spot. The mod is
  made and tested with Command Extender installed, so something else in that load order is the likelier
  cause; not found yet.
- **VUI+** and HD Pip-Boy icons work now (a player's report, 2026-12-17). The stopped Pip-Boy clicks seen
  with them in 0.1.1 were most likely the 4K click problem fixed in 0.1.2.

## Remove

Delete `isometric.dll` and `isometric.ini` from `Data\FOSE\Plugins`, `Isometric.esp` from `Data`,
`Data\FO3MCM\Mods\FalloutClassic.json`, the
folder `Data\textures\interface\isometric` (the pictures of the Fallout 1 interface are inside it), the folder
`Data\menus\isometric` and the files `Data\textures\fonts\fo1_*` if you have that add-on, the
trimetric camera add-on's `isometric_trimetric.ini` from `Data\FOSE\Plugins` if you have it, and `Data\menus\main\hud_main_menu.xml` (the game's own is
still in its archive and comes back by itself). If you installed 0.1 by hand, also delete
`inventory_menu.xml`, `map_menu.xml` and `stats_menu.xml` from that folder.

Take the line `Isometric.esp` out of `plugins.txt`. With `ClassicMusic=1` set it to 0 and start the
game once first: that puts the game's own music back.

## Credits

- The FOSE team (Ian Patterson, Stephen Abel, Paul Connelly; contributions from Timeslip and
  Elminster EU): the script extender this plugin is written for.
- Fallout3-FLOW (MIT) and ButcherPeteFOSE: engine addresses and layouts.
- f3_decomp by momusdigital (CC0): the decompiled engine, read for class layouts.
- The optional Fallout 1 interface: metal surfaces from ambientCG (CC0); lettering from the fonts Londrina Solid, PT Sans,
  Fjalla One, Reenie Beanie and Leckerli One (SIL Open Font License).
- Written with an AI coding assistant (Claude).

Fallout is a trademark of its owner. This mod is not affiliated with or endorsed by them, contains
no game executable, and needs your own copy of the game.
