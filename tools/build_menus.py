"""Builds the mod's HUD additions from the game's own HUD file, by a list of edits.
usage: python build_menus.py            (Fallout 3: reads extern/menus_vanilla, writes menus_build/)
       python build_menus.py nv         (New Vegas: reads extern/menus_vanilla_nv, writes menus_build_nv/)
The game's XML is extracted once with:
  python tools/bsa_extract.py "<Fallout 3>/Data/Fallout - Misc.bsa" extern/menus_vanilla "menus\\"
  python tools/bsa_extract.py "<Fallout New Vegas>/Data/Fallout - Misc.bsa" extern/menus_vanilla_nv "menus\\"
Only the edits live in git; the game's files and the built ones do not.
An edit that no longer finds its text stops the build, so a wrong edit cannot slip through, and so does a
tile the plugin looks for by name that the built files (or the game's own) lack (NEEDS, below).

The game keeps its own menus: every one is the game's own. The HUD becomes a bottom bar laid out like
Fallout 1's and drawn in the HUD's own style (its green, its font), which takes over what the game's
HUD parts showed, plus the aimed-shot panel and the words spoken in passing over heads. (The rings round the player
are drawn on the floor by the plugin itself.)
"""
import os, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))	# python -I leaves this folder off the path: head_sides.py is here
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# New Vegas's HUD file is Fallout 3's with its own parts (hardcore needs, DT icons, ammo type, weapon
# condition arrows) added after the crippled-limb indicator, so the same edits find their text in both.
# Each game has its own copy of the game's files and its own output; the add-on's pictures are the same.
GAME = sys.argv[1] if len(sys.argv) > 1 else "fo3"
if GAME not in ("fo3", "nv"):
    sys.exit(__doc__)
BUILT = {"fo3": "menus_build", "nv": "menus_build_nv"}[GAME]
SRC = os.path.join(ROOT, "extern", {"fo3": "menus_vanilla", "nv": "menus_vanilla_nv"}[GAME], "menus")
OUT = os.path.join(ROOT, BUILT, "menus")

# The bottom bar, laid out like Fallout 1's and drawn like Fallout 3's HUD (its green, its font, a dark
# see-through strip), at the bottom middle; the game's own HUD parts are not drawn while the mode is on.
# On the left the message log (three lines of events, then the live line: what is under the pointer,
# whose turn it is); under it the action points as a row of lights in a fight, with the weapon in hand
# (its ammunition and attack cost) beside them; then health and armour class, with SNEAK / RAD beside
# them. On the right the INV, CHA, MAP and END TURN buttons. plugin/src/hud.cpp places it, fills it and reads the buttons' places back from here, by name.
# Units: the screen is 960 high.
BAR_W, BAR_H = 860, 172
BTN_X, BTN_W, BTN_H = 736, 122, 26	# END TURN is 119 wide with its margin: a click on its last letter did nothing (2026-12-23)

def _lights():
    return "".join(rf"""
			<image name="IsoAP{i}">
				<filename> Interface\Isometric\white.dds </filename>
				<width> 16 </width> <height> 16 </height>
				<x> {44 + i * 21} </x> <y> 4 </y>
			</image>""" for i in range(12))

def _button(name, label, y):
    return rf"""
		<rect name="{name}">
			<locus> &true; </locus>
			<x> {BTN_X} </x> <y> {y} </y> <width> {BTN_W} </width> <height> {BTN_H} </height>
			<image name="frame">
				<filename> Interface\Isometric\black.dds </filename>
				<width> {BTN_W} </width> <height> {BTN_H} </height>
				<systemcolor> &nosystemcolor; </systemcolor>
				<alpha> 110 </alpha>
			</image>
			<image name="over">
				<filename> Interface\Isometric\white.dds </filename>
				<width> {BTN_W} </width> <height> {BTN_H} </height>
				<alpha> 0 </alpha>
			</image>
			<text name="label"> <font> 3 </font> <string> {label} </string> <x> 8 </x> <y> 3 </y> </text>
		</rect>"""

BAR = rf"""
  <!-- isometric mod: the bottom bar (plugin/src/hud.cpp) -->
  <rect name="IsoBar">
		<id> &noglow_branch; </id>
		<systemcolor> &hudmain; </systemcolor>
		<locus> &true; </locus>	<!-- the children's places are relative to the bar's -->
		<visible> &false; </visible>
		<width> {BAR_W} </width> <height> {BAR_H} </height> <x> 0 </x> <y> 0 </y>	<!-- placed by plugin/src/hud.cpp -->
		<image name="IsoBarBack">
			<filename> Interface\Isometric\black.dds </filename>
			<width> {BAR_W} </width> <height> {BAR_H} </height>
			<depth> -2 </depth>
			<systemcolor> &nosystemcolor; </systemcolor>
			<alpha> 120 </alpha>
		</image>
		<text name="IsoBarLine0"> <font> 3 </font> <x> 12 </x> <y> 6 </y> <alpha> 120 </alpha> <string></string> </text>
		<text name="IsoBarLine1"> <font> 3 </font> <x> 12 </x> <y> 30 </y> <alpha> 160 </alpha> <string></string> </text>
		<text name="IsoBarLine2"> <font> 3 </font> <x> 12 </x> <y> 54 </y> <alpha> 200 </alpha> <string></string> </text>
		<text name="IsoBarStatus"> <font> 3 </font> <x> 12 </x> <y> 84 </y> <string></string> </text>
		<text name="IsoBarWeapon"> <font> 3 </font> <x> 340 </x> <y> 114 </y> <string></string> </text>
		<text name="IsoBarStats"> <font> 3 </font> <x> 12 </x> <y> 142 </y> <string></string> </text>
		<text name="IsoBarFlags"> <font> 3 </font> <x> 340 </x> <y> 142 </y> <string></string> </text>
		<rect name="IsoBarAP">
			<locus> &true; </locus>
			<visible> &false; </visible>
			<x> 12 </x> <y> 114 </y> <width> 320 </width> <height> 26 </height>
			<text name="label"> <font> 3 </font> <string> AP </string> <x> 0 </x> <y> 0 </y> </text>{_lights()}
		</rect>{_button("IsoBtnInv", "INV", 6)}{_button("IsoBtnCha", "CHA", 34)}{_button("IsoBtnMap", "MAP", 62)}{_button("IsoBtnFirst", "1ST [F]", 90)}{_button("IsoBtnEnd", "END TURN", 140)}
  </rect>
"""

# Subtle reminder shown in the top-right corner when the player toggled into First-Person navigation mode.
FP_HINT = """
  <!-- isometric mod: first-person navigation mode indicator (plugin/src/hud.cpp) -->
  <rect name="IsoFpHint">
		<id> &noglow_branch; </id>
		<systemcolor> &hudmain; </systemcolor>
		<locus> &true; </locus>
		<visible> &false; </visible>
		<width> 296 </width> <height> 28 </height> <x> 0 </x> <y> 0 </y>
		<image name="back">
			<filename> Interface\\Isometric\\black.dds </filename>
			<width> 296 </width> <height> 28 </height>
			<depth> -2 </depth>
			<systemcolor> &nosystemcolor; </systemcolor>
			<alpha> 130 </alpha>
		</image>
		<text name="label"> <font> 3 </font> <string> 1ST PERSON - [F] ISO </string> <x> 12 </x> <y> 4 </y> </text>
  </rect>
"""

# The quest tracker under the minimap (user, 2026-12-18: "like an mmo questlog type thing"): the current
# quest's name, its objective and how far it is. Wider than the map (250 of the screen's 960 units): at the
# map's width the HUD's font took six lines for one objective, and the game's one smaller font (5) is no
# narrower. The plugin puts its right edge under the map's and fits the back to the text (plugin/src/hud.cpp).
QUEST_W = 400
QUEST_LOG = f"""
  <!-- isometric mod: the quest tracker under the minimap (plugin/src/hud.cpp) -->
  <rect name="IsoQuest">
		<id> &noglow_branch; </id>
		<systemcolor> &hudmain; </systemcolor>
		<locus> &true; </locus>
		<visible> &false; </visible>
		<width> {QUEST_W} </width> <height> 100 </height> <x> 0 </x> <y> 0 </y>
		<image name="back">
			<filename> Interface\\Isometric\\black.dds </filename>
			<width> {QUEST_W} </width> <height> 100 </height>
			<depth> -2 </depth>
			<systemcolor> &nosystemcolor; </systemcolor>
			<alpha> 150 </alpha>
		</image>
		<text name="title"> <font> 3 </font> <x> 10 </x> <y> 6 </y> <wrapwidth> {QUEST_W - 20} </wrapwidth> <string></string> </text>
		<text name="goal"> <font> 3 </font> <x> 10 </x> <y> 34 </y> <wrapwidth> {QUEST_W - 20} </wrapwidth> <alpha> 190 </alpha> <string></string> </text>
		<text name="far"> <font> 3 </font> <x> 10 </x> <y> 70 </y> <alpha> 140 </alpha> <string></string> </text>
  </rect>
"""

# Buttons under a flat Pip-Boy page for its three pages, so another page is one click away instead of
# closing the Pip-Boy and opening it again (user, 2026-12-17). The game draws no HUD over a page, so this is
# its own file, which plugin/src/hud.cpp reads into each page as it opens (into its GLOW_BRANCH, under the
# page's own row of tabs: those are 855 wide from x 50, at y 650). Drawn like the page's tabs: a word, and
# a line box round the open page's (the plugin lights it, and the one under the pointer). Page units.
TAB_W, TAB_H, TAB_GAP = 150, 44, 24
TABS_W = 3 * TAB_W + 2 * TAB_GAP

def _line(name, x, y, w, h):
    return rf"""
				<image name="{name}">
					<filename> solid.dds </filename>
					<texatlas> Interface\InterfaceShared.tai </texatlas>
					<x> {x} </x> <y> {y} </y> <width> {w} </width> <height> {h} </height>
					<alpha> 0 </alpha>
				</image>"""

def _tab(name, label, x):
    return rf"""
		<rect name="{name}">
			<locus> &true; </locus>
			<x> {x} </x> <y> 0 </y> <width> {TAB_W} </width> <height> {TAB_H} </height>
			<rect name="box">
				<locus> &true; </locus>{_line("top", 0, 0, TAB_W, 2)}{_line("bottom", 0, TAB_H - 2, TAB_W, 2)}{_line("left", 0, 0, 2, TAB_H)}{_line("right", TAB_W - 2, 0, 2, TAB_H)}
			</rect>
			<text name="label"> <font> 2 </font> <string> {label} </string> <justify> &center; </justify> <x> {TAB_W // 2} </x> <y> 14 </y> </text>
		</rect>"""

PIP_TABS = rf"""<!-- isometric mod: the Pip-Boy's pages as buttons under a flat page (tools/build_menus.py, plugin/src/hud.cpp) -->
<rect name="IsoPipTabs">
	<systemcolor> &pipboy; </systemcolor>
	<locus> &true; </locus>
	<visible> &false; </visible>
	<depth> 3 </depth>
	<x> {50 + (855 - TABS_W) // 2} </x> <y> 712 </y> <width> {TABS_W} </width> <height> {TAB_H} </height>{_tab("IsoTabStats", "STATS", 0)}{_tab("IsoTabItems", "ITEMS", TAB_W + TAB_GAP)}{_tab("IsoTabData", "DATA", 2 * (TAB_W + TAB_GAP))}
</rect>
"""

# The aimed-shot panel (Fallout 1's called shot): a title, up to six body parts with the chance to hit
# each, and a line on how to leave, on the game's own dark backdrop with a HUD-green frame.
# plugin/src/hud.cpp shows it and fills it.
AIM_SIZE = (512, 362)

def _aimrow(i):
    return rf"""
		<rect name="IsoAimRow{i}">
			<locus> &true; </locus>
			<x> 32 </x> <y> {70 + i * 32} </y> <width> 448 </width> <height> 28 </height>
			<image name="over">
				<filename> Interface\Isometric\white.dds </filename>
				<width> 448 </width> <height> 28 </height>
				<alpha> 0 </alpha>
			</image>
			<text name="part"> <font> 1 </font> <string></string> <x> 8 </x> <y> 2 </y> </text>
			<text name="hit"> <font> 1 </font> <string></string> <x> 372 </x> <y> 2 </y> </text>
		</rect>"""

def _frame(w, h, t=2):
    """A thin HUD-green box, four lines of the plain white texture (tinted by the system colour)."""
    return "".join(rf"""
		<image name="IsoFrame{n}"> <filename> Interface\Isometric\white.dds </filename> <x> {x} </x> <y> {y} </y> <width> {fw} </width> <height> {fh} </height> <depth> -1 </depth> </image>"""
        for n, (x, y, fw, fh) in enumerate(((0, 0, w, t), (0, h - t, w, t), (0, 0, t, h), (w - t, 0, t, h))))

AIM = rf"""
  <!-- isometric mod: the aimed-shot panel (plugin/src/hud.cpp) -->
  <rect name="IsoAim">
		<systemcolor> &hudmain; </systemcolor>
		<locus> &true; </locus>
		<visible> &false; </visible>
		<width> {AIM_SIZE[0]} </width>
		<height> {AIM_SIZE[1]} </height> <x> 0 </x> <y> 0 </y>	<!-- placed by plugin/src/hud.cpp -->
		<image name="IsoAimBack">
			<filename> Interface\Isometric\black.dds </filename>
			<width> {AIM_SIZE[0]} </width> <height> {AIM_SIZE[1]} </height>
			<alpha> 190 </alpha>
			<depth> -2 </depth>
			<systemcolor> &nosystemcolor; </systemcolor>
		</image>{_frame(*AIM_SIZE)}
		<text name="IsoAimTitle"> <font> 1 </font> <x> 36 </x> <y> 26 </y> <string></string> </text>{"".join(_aimrow(i) for i in range(7))}
		<text name="IsoAimHint"> <font> 1 </font> <x> 36 </x> <y> 300 </y> <alpha> 150 </alpha> <string> Click outside to cancel </string> </text>
  </rect>
"""

# What people say in passing, over their heads (plugin/src/hud.cpp places them): the HUD's green, each
# line over a black copy of itself set a little down and right, so the words show on bright ground.
# Font 3 (Monofonto medium, the bar's): font 1 (large) was too big over heads (user, 2026-12-16).
FLOAT = "".join(rf"""
  <text name="IsoFloat{name}{i}">
		<id> &noglow_branch; </id>
		{colour}
		<font> 3 </font>
		<justify> &center; </justify>
		<wrapwidth> 380 </wrapwidth>
		<visible> &false; </visible>
		<depth> {depth} </depth>
		<string></string>
  </text>""" for i in range(4) for name, colour, depth in (
      ("Shadow", "<systemcolor> &nosystemcolor; </systemcolor> <red> 0 </red> <green> 0 </green> <blue> 0 </blue>", -9.5),
      ("", "<systemcolor> &hudmain; </systemcolor>", -9)))

# ---- The optional Fallout 1-style interface (a separate download) ------------------------------------
# Metal copies of the bar, the aimed-shot panel and a bezel round the talking head, drawn here (nothing
# taken from any game). Their blocks are in the HUD file always, hidden; their pictures are the add-on,
# alone in textures\interface\isometric\classic. plugin/src/hud.cpp uses these blocks in place of the plain
# ones only when that folder holds bar.dds, so deleting the folder brings the plain look back and the
# add-on overwrites nothing. The blocks' children have the plain ones' names: the same code fills both.
CLASSIC = r"Interface\Isometric\Classic"
CBAR_W, CBAR_H = 1024, 172
CBAR_SCREENS = [(16, 12, 588, 124), (16, 132, 588, 160), (604, 12, 862, 90), (604, 98, 862, 160)]	# log, AP, weapon, health
CBTN_X, CBTN_W, CBTN_H = 870, 136, 28	# clear of the rivets on the right

def _cbutton(name, label, y):
    return rf"""
		<rect name="{name}">
			<locus> &true; </locus>
			<x> {CBTN_X} </x> <y> {y} </y> <width> {CBTN_W} </width> <height> {CBTN_H} </height>
			<image name="frame">
				<filename> {CLASSIC}\bar_button.dds </filename>
				<systemcolor> &nosystemcolor; </systemcolor>
				<width> {CBTN_W} </width> <height> {CBTN_H} </height>
			</image>
			<image name="over">
				<filename> Interface\Isometric\white.dds </filename>
				<width> {CBTN_W} </width> <height> {CBTN_H} </height>
				<alpha> 0 </alpha>
			</image>
			<text name="label"> <font> 3 </font> <string> {label} </string> <x> 28 </x> <y> 6 </y> <depth> 3 </depth> </text>
		</rect>"""

BAR_CLASSIC = rf"""
  <!-- isometric mod: the bottom bar, Fallout 1-style add-on (plugin/src/hud.cpp) -->
  <rect name="IsoBarClassic">
		<id> &noglow_branch; </id>
		<systemcolor> &hudmain; </systemcolor>
		<locus> &true; </locus>
		<visible> &false; </visible>
		<width> {CBAR_W} </width> <height> {CBAR_H} </height> <x> 0 </x> <y> 0 </y>
		<image name="IsoBarBack">
			<filename> {CLASSIC}\bar.dds </filename>
			<width> {CBAR_W} </width> <height> {CBAR_H} </height>
			<depth> -2 </depth>
			<systemcolor> &nosystemcolor; </systemcolor>
		</image>
		<text name="IsoBarLine0"> <font> 3 </font> <x> 30 </x> <y> 20 </y> <alpha> 120 </alpha> <string></string> </text>
		<text name="IsoBarLine1"> <font> 3 </font> <x> 30 </x> <y> 43 </y> <alpha> 160 </alpha> <string></string> </text>
		<text name="IsoBarLine2"> <font> 3 </font> <x> 30 </x> <y> 66 </y> <alpha> 200 </alpha> <string></string> </text>
		<text name="IsoBarStatus"> <font> 3 </font> <x> 30 </x> <y> 92 </y> <string></string> </text>
		<text name="IsoBarWeapon"> <font> 3 </font> <x> 618 </x> <y> 20 </y> <wrapwidth> 232 </wrapwidth> <string></string> </text>
		<text name="IsoBarStats"> <font> 3 </font> <x> 618 </x> <y> 104 </y> <string></string> </text>
		<text name="IsoBarFlags"> <font> 3 </font> <x> 618 </x> <y> 130 </y> <string></string> </text>
		<rect name="IsoBarAP">
			<locus> &true; </locus>
			<visible> &false; </visible>
			<x> 28 </x> <y> 133 </y> <width> 320 </width> <height> 26 </height>
			<text name="label"> <font> 3 </font> <string> AP </string> <x> 0 </x> <y> 0 </y> </text>{_lights()}
		</rect>{_cbutton("IsoBtnInv", "INV", 8)}{_cbutton("IsoBtnCha", "CHA", 40)}{_cbutton("IsoBtnMap", "MAP", 72)}{_cbutton("IsoBtnFirst", "1ST [F]", 104)}{_cbutton("IsoBtnEnd", "END TURN", 136)}
  </rect>
"""

AIM_CLASSIC = AIM.replace('name="IsoAim"', 'name="IsoAimClassic"').replace("the aimed-shot panel", "the aimed-shot panel, Fallout 1-style add-on") \
    .replace(r"Interface\Isometric\black.dds </filename>", rf"{CLASSIC}\aim_panel.dds </filename>", 1) \
    .replace("<alpha> 190 </alpha>", "").replace(_frame(*AIM_SIZE), "") \
    .replace("<font> 1 </font>", "<font> 3 </font>").replace("<y> 2 </y>", "<y> 3 </y>")
assert AIM_CLASSIC.count("aim_panel.dds") == 1 and "IsoFrame" not in AIM_CLASSIC

# The talking head's window (plugin/src/talk.cpp: kWindowTop, kWindowBottom; the face is centred across)
# in a bezel, black round it and riveted instrument panels either side (tools/head_sides.py), as Fallout 1
# Depths: the blacks (none given) < panels 3 < bezel and console 4. Panels at 1 tied with the blacks and
# lost to them at random: one more image hid the left panel and cut the right one at y 560.
# framed its heads; the game's own dialogue text stays below. Menu images are shown at one texel per unit,
# cropped, not stretched: the bezel is HW + 2 rims wide.
HT, HB, HW, RIM = 40, 560, 952, 36
HH = HB - HT
# Under the bezel and as wide, a console with a screen for the game's dialogue text (it was bare black: "I think
# that's missing something", then "make the dialogue box fit better", user, 2026-12-17). Fallout 3's own text
# box (menus/dialog/dialog_menu.xml, DM_TextBackground, 1080 wide and centred; the reply and the replies are
# laid out from it) is narrowed to 970 while the head is up, to fit the screen (plugin/src/talk.cpp).
CON_W, CON_H = HW + 2 * RIM, 960 - HB - RIM
CON_SCREEN = (18, 16, CON_W - 19, CON_H - 17)
_W = '<copy src="screen()" trait="width"/>'
_LEFT = f'{_W} <sub> {HW} </sub> <div> 2 </div>'	# the window's left edge

def _black(name, x, y, w, h):
    return rf"""
		<image name="{name}">
			<filename> Interface\Isometric\black.dds </filename>
			<systemcolor> &nosystemcolor; </systemcolor>
			<x> {x} </x> <y> {y} </y> <width> {w} </width> <height> {h} </height>
		</image>"""

def _head_classic():
    from head_sides import SIDE_W
    return rf"""
  <!-- isometric mod: the talking head's frame, Fallout 1-style add-on (plugin/src/hud.cpp) -->
  <rect name="IsoHeadClassic">
		<id> &noglow_branch; </id>
		<systemcolor> &hudmain; </systemcolor>
		<visible> &false; </visible>
		<x> 0 </x> <y> 0 </y> <width> {_W} </width> <height> 960 </height>
		{_black("IsoHeadTop", 0, 0, _W, HT)}{_black("IsoHeadBottom", 0, HB, _W, 960 - HB)}{_black("IsoHeadLeft", 0, HT, _LEFT, HH)}{_black("IsoHeadRight", f'{_LEFT} <add> {HW} </add>', HT, _LEFT, HH)}
		<image name="IsoHeadBezel">
			<filename> {CLASSIC}\head_bezel.dds </filename>
			<systemcolor> &nosystemcolor; </systemcolor>
			<x> {_LEFT} <sub> {RIM} </sub> </x> <y> {HT - RIM} </y> <width> {HW + 2 * RIM} </width> <height> {HH + 2 * RIM} </height>
			<depth> 4 </depth>
		</image>
		<image name="IsoHeadSideLeft">
			<filename> {CLASSIC}\head_side_l.dds </filename>
			<systemcolor> &nosystemcolor; </systemcolor>
			<x> {_LEFT} <sub> {RIM + SIDE_W} </sub> </x> <y> 0 </y> <width> {SIDE_W} </width> <height> 960 </height>
			<depth> 3 </depth>
		</image>
		<image name="IsoHeadSideRight">
			<filename> {CLASSIC}\head_side_r.dds </filename>
			<systemcolor> &nosystemcolor; </systemcolor>
			<x> {_LEFT} <add> {HW + RIM} </add> </x> <y> 0 </y> <width> {SIDE_W} </width> <height> 960 </height>
			<depth> 3 </depth>
		</image>
		<image name="IsoHeadConsole">
			<filename> {CLASSIC}\head_console.dds </filename>
			<systemcolor> &nosystemcolor; </systemcolor>
			<x> {_LEFT} <sub> {RIM} </sub> </x> <y> {HB + RIM} </y> <width> {CON_W} </width> <height> {CON_H} </height>
			<depth> 4 </depth>
		</image>
  </rect>
"""

def _metal(w, h, tex_w, tex_h, screens, glass=255, seed=13):
    """Dark metal, lit from above, w x h in a tex_w x tex_h picture (the rest clear), with rivets in the
    corners and screens cut into it: [(box, radius), ...], each a dark recess with a pale rim."""
    from PIL import Image, ImageDraw, ImageFilter
    import random
    rng = random.Random(seed)
    img = Image.new("RGBA", (tex_w, tex_h), (0, 0, 0, 0))
    px = img.load()
    for y in range(h):
        shade = 70 - 30 * y / h
        for x in range(w):
            n = rng.uniform(-5, 5)
            px[x, y] = (int(shade + n), int(shade + 2 + n), int(shade - 3 + n), 255)
    draw = ImageDraw.Draw(img)
    draw.rectangle((0, 0, w - 1, h - 1), outline=(18, 18, 16, 255), width=4)
    for inner, radius in screens:
        draw.rounded_rectangle((inner[0] - 5, inner[1] - 5, inner[2] + 5, inner[3] + 5), radius + 5, outline=(22, 23, 20, 255), width=5)
        draw.rounded_rectangle((inner[0] - 2, inner[1] - 2, inner[2] + 2, inner[3] + 2), radius + 2, outline=(130, 146, 122, 255), width=2)
        mask = Image.new("L", (tex_w, tex_h), 0)
        ImageDraw.Draw(mask).rounded_rectangle(inner, radius, fill=255)
        glow = mask.filter(ImageFilter.GaussianBlur(min(18, (inner[3] - inner[1]) // 3)))	# darker towards the edges
        m, g = mask.load(), glow.load()
        for y in range(inner[1], inner[3] + 1):
            for x in range(inner[0], inner[2] + 1):
                if m[x, y]:
                    base = 6 + 10 * g[x, y] / 255
                    px[x, y] = (int(base * 0.8), int(base * 1.1), int(base * 0.8), glass)
    rim = 22
    for cx, cy in ((rim // 2, rim // 2), (w - rim // 2, rim // 2), (rim // 2, h - rim // 2), (w - rim // 2, h - rim // 2)):
        draw.ellipse((cx - 6, cy - 6, cx + 6, cy + 6), fill=(40, 41, 37, 255))
        draw.ellipse((cx - 5, cy - 5, cx + 2, cy + 2), fill=(118, 120, 110, 255))
    return img

def _button_plate():
    """A raised plate with a little red lamp, as Fallout 1's bar buttons had, CBTN_W x CBTN_H in 256 x 32."""
    from PIL import Image, ImageDraw
    img = Image.new("RGBA", (256, 32), (0, 0, 0, 0))
    draw = ImageDraw.Draw(img)
    w, h = CBTN_W, CBTN_H
    for y in range(h):
        shade = 96 - 40 * y / h
        draw.line((0, y, w - 1, y), fill=(int(shade), int(shade + 2), int(shade - 4), 255))
    draw.line((0, 0, w - 1, 0), fill=(150, 152, 140, 255))		# lit top edge
    draw.line((0, 0, 0, h - 1), fill=(130, 132, 122, 255))
    draw.line((0, h - 1, w - 1, h - 1), fill=(20, 20, 18, 255))	# shadowed bottom edge
    draw.line((w - 1, 0, w - 1, h - 1), fill=(24, 24, 22, 255))
    c = h // 2
    draw.ellipse((7, c - 8, 23, c + 8), fill=(30, 10, 8, 255))	# the lamp
    draw.ellipse((9, c - 6, 21, c + 6), fill=(150, 30, 22, 255))
    draw.ellipse((11, c - 5, 16, c), fill=(235, 120, 100, 255))
    return img

def _bezel():
    """A dark metal frame round a screen with rounded corners, a pale rim on the glass edge, four rivets,
    the screen's corners shaded like an old monitor's; clear where the face shows. In 1024 x 1024."""
    from PIL import Image, ImageDraw, ImageFilter
    import random
    w, h, rim, radius = HW + 2 * RIM, HH + 2 * RIM, RIM, 70
    rng = random.Random(7)
    img = Image.new("RGBA", (1024, 1024), (0, 0, 0, 0))
    px = img.load()
    for y in range(h):
        shade = 74 - 34 * y / h
        for x in range(w):
            n = rng.uniform(-5, 5)
            px[x, y] = (int(shade + n), int(shade + 2 + n), int(shade - 3 + n), 255)
    draw = ImageDraw.Draw(img)
    draw.rectangle((0, 0, w - 1, h - 1), outline=(18, 18, 16, 255), width=4)
    hole = (rim, rim, w - 1 - rim, h - 1 - rim)
    draw.rounded_rectangle((hole[0] - 6, hole[1] - 6, hole[2] + 6, hole[3] + 6), radius + 6, outline=(22, 23, 20, 255), width=6)
    draw.rounded_rectangle((hole[0] - 2, hole[1] - 2, hole[2] + 2, hole[3] + 2), radius + 2, outline=(150, 168, 140, 255), width=2)
    for cx, cy in ((rim // 2, rim // 2), (w - rim // 2, rim // 2), (rim // 2, h - rim // 2), (w - rim // 2, h - rim // 2)):
        draw.ellipse((cx - 7, cy - 7, cx + 7, cy + 7), fill=(40, 41, 37, 255))
        draw.ellipse((cx - 6, cy - 6, cx + 3, cy + 3), fill=(118, 120, 110, 255))
    inside = Image.new("L", img.size, 0)
    ImageDraw.Draw(inside).rounded_rectangle(hole, radius, fill=255)
    soft = inside.filter(ImageFilter.GaussianBlur(28))
    ins, sft = inside.load(), soft.load()
    for y in range(h):
        for x in range(w):
            if ins[x, y]:
                px[x, y] = (0, 0, 0, int((255 - sft[x, y]) * 0.75))
    return img

def _classic_art():
    from head_sides import head_side	# each SIDE_W x 960 in 512 x 1024
    return {"bar": _metal(CBAR_W, CBAR_H, 1024, 256, [(box, 10) for box in CBAR_SCREENS]),
            "bar_button": _button_plate(),
            "aim_panel": _metal(AIM_SIZE[0], AIM_SIZE[1], 512, 512, [((22, 22, AIM_SIZE[0] - 23, AIM_SIZE[1] - 23), 34)]),
            "head_bezel": _bezel(), "head_console": _metal(CON_W, CON_H, 1024, 512, [(CON_SCREEN, 24)], seed=29),
            "head_side_l": head_side(True), "head_side_r": head_side(False)}

# file -> list of (text to find, replacement); each must be found exactly once.
EDITS = {
    "main/hud_main_menu.xml": [('<rect name="Messages">', BAR.strip("\n") + FP_HINT + QUEST_LOG + AIM + FLOAT + BAR_CLASSIC + AIM_CLASSIC + _head_classic()
                                + '\n  <rect name="Messages">')],
}

# What the plugin finds by name, as menu/tile/child paths: Tile::GetChild looks one level down only, so
# the parents count too. "*/" marks main.cpp's FindTile, which looks deeper. The mod's blocks are looked
# for in the built files, the game's own parts that the plugin hides, reads or moves in the game's files.
_BTNS = ("IsoBtnInv", "IsoBtnCha", "IsoBtnMap", "IsoBtnFirst", "IsoBtnEnd")
_BAR = ["IsoBarLine0", "IsoBarLine1", "IsoBarLine2", "IsoBarStatus", "IsoBarStats", "IsoBarWeapon", "IsoBarFlags"] \
    + [f"IsoBarAP/IsoAP{i}" for i in range(12)] + [f"{b}/over" for b in _BTNS]
_AIM = ["IsoAimTitle"] + [f"IsoAimRow{i}/{c}" for i in range(7) for c in ("part", "hit", "over")]
NEEDS = {
    (True, "main/hud_main_menu.xml"): [f"HUDMainMenu/{b}/{c}" for b in ("IsoBar", "IsoBarClassic") for c in _BAR]
        + [f"HUDMainMenu/{a}/{c}" for a in ("IsoAim", "IsoAimClassic") for c in _AIM]
        + [f"HUDMainMenu/IsoQuest/{c}" for c in ("title", "goal", "far", "back")]
        + [f"HUDMainMenu/{n}" for n in ["IsoFpHint", "IsoHeadClassic"] + [f"IsoFloat{s}{i}" for s in ("", "Shadow") for i in range(4)]
           + ["HitPoints", "ActionPoints", "Info", "EnemyHealth", "ReticleCenter", "SneakMeter", "RadiationMeter", "XPMeter",
              "QuestReminder", "Region_Location", "Messages", "Subtitles"]],
    (True, "isometric/pip_tabs.xml"): [f"IsoPipTabs/{t}/box/{s}" for t in ("IsoTabStats", "IsoTabItems", "IsoTabData")
                                       for s in ("top", "bottom", "left", "right")],
    (False, "main/inventory_menu.xml"): ["InventoryMenu/GLOW_BRANCH", "*/IM_Background", "*/IM_DropButton"],
    (False, "main/stats_menu.xml"): ["StatsMenu/GLOW_BRANCH", "*/background_layout"],
    (False, "main/map_menu.xml"): ["MapMenu/GLOW_BRANCH", "*/MM_Background", "*/MM_WorldMap_ParentImage"],
    (False, "dialog/dialog_menu.xml"): [f"DialogMenu/NOGLOW_BRANCH/{n}" for n in ("DM_TopicList", "DM_SpeakerText", "DM_TextBackground")],
}

def _tiles(path):
    """Every tile's path in a menu file (menu/tile/child). Read by pattern, not as XML: the game's files are
    not always well-formed (New Vegas's HUD has "<systemcolor</systemcolor>" and "--->" comments)."""
    import re
    with open(path, encoding="cp1252") as f:
        text = re.sub(r"<!--.*?-->", "", f.read(), flags=re.S)
    paths, stack = set(), []
    for close, name in re.findall(r'<(/?)(?:menu|rect|image|text|nif|hotrect|radial|template|window)\b(?:[^>]*?name="([^"]*)")?[^>]*>', text):
        if close:
            stack.pop()
        else:
            stack.append(name)
            paths.add("/".join(stack))
    assert not stack, f"{path}: tiles left open: {stack}"
    return paths

def check(classic):
    """Stops the build when a tile in NEEDS or a picture the built files name is missing."""
    missing = []
    for (built, name), needs in NEEDS.items():
        paths = _tiles(os.path.join(OUT if built else SRC, name))
        missing += [f"{name}: {n}" for n in needs if n not in paths and not (n.startswith("*/") and any(p.endswith(n[1:]) for p in paths))]
    import re
    textures = os.path.join(ROOT, BUILT, "textures", "interface", "isometric")
    files = {os.path.join(textures, n) for n in ("arrow.cur", "target.cur")}	# main.cpp's pointers
    for name in ("main/hud_main_menu.xml", "isometric/pip_tabs.xml"):
        with open(os.path.join(OUT, name), encoding="cp1252") as f:
            for picture in re.findall(r"Interface\\Isometric\\([\w\\]+\.dds)", f.read(), re.I):	# the add-on's are in their own folder
                files.add(os.path.join(os.path.dirname(classic) if picture.lower().startswith("classic\\") else textures, picture))
    missing += [f for f in sorted(files) if not os.path.exists(f)]
    if missing:
        sys.exit("missing:\n  " + "\n  ".join(missing))
    print(f"checked {sum(map(len, NEEDS.values()))} tile(s) the plugin finds by name and {len(files)} picture(s)")

def _dds(img):
    """An uncompressed 32-bit DDS file of a PIL RGBA image (header 128 bytes, then BGRA rows, top first)."""
    import struct
    w, h = img.size
    header = struct.pack("<4sIIIIIII44x", b"DDS ", 124, 0x100F, h, w, w * 4, 0, 1)
    pixel_format = struct.pack("<IIIIIIII", 32, 0x41, 0, 32, 0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000)
    caps = struct.pack("<IIIII", 0x1000, 0, 0, 0, 0)
    r, g, b, a = img.split()
    from PIL import Image
    data = header + pixel_format + caps + Image.merge("RGBA", (b, g, r, a)).tobytes()
    assert len(data) == 128 + w * h * 4
    return data

# The mouse pointers, drawn here (nothing taken from any game): a pale arrow with a dark edge, and for an
# enemy under the pointer in a fight a red reticle. One 128 x 128 picture each; plugin/src/main.cpp loads
# them at a size that suits the window.
def _cursor_arrow():
    from PIL import Image, ImageDraw
    img = Image.new("RGBA", (512, 512), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    shape = [(16, 16), (16, 400), (112, 312), (176, 468), (244, 440), (180, 288), (312, 288)]
    d.polygon(shape, fill=(206, 212, 196, 255), outline=(14, 20, 14, 255))
    d.line(shape + shape[:1], fill=(14, 20, 14, 255), width=22, joint="curve")
    d.line([(44, 80), (44, 330)], fill=(250, 252, 240, 255), width=12)	# a light edge
    return img.resize((128, 128), Image.LANCZOS), (4, 4)

def _cursor_target():
    from PIL import Image, ImageDraw
    img = Image.new("RGBA", (512, 512), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    for colour, width in (((20, 0, 0, 255), 40), ((255, 60, 44, 255), 20)):	# a dark edge under the red
        d.ellipse((96, 96, 416, 416), outline=colour, width=width)
        for x0, y0, x1, y1 in ((256, 20, 256, 150), (256, 362, 256, 492), (20, 256, 150, 256), (362, 256, 492, 256)):
            d.line((x0, y0, x1, y1), fill=colour, width=width)
    d.ellipse((240, 240, 272, 272), fill=(255, 60, 44, 255))
    return img.resize((128, 128), Image.LANCZOS), (64, 64)

def _cur(img, hotspot):
    """A .cur file holding one 32-bit picture: directory, entry (with the hot spot), then a DIB (header with
    doubled height, the pixels bottom row first as BGRA, and an all-zero 1-bit mask: the alpha decides)."""
    import struct
    from PIL import Image
    w, h = img.size
    r, g, b, a = img.split()
    pixels = Image.merge("RGBA", (b, g, r, a)).transpose(Image.FLIP_TOP_BOTTOM).tobytes()
    mask = bytes(((w + 31) // 32 * 4) * h)
    dib = struct.pack("<IiiHHIIiiII", 40, w, h * 2, 1, 32, 0, len(pixels) + len(mask), 0, 0, 0, 0) + pixels + mask
    return struct.pack("<HHH", 0, 2, 1) + struct.pack("<BBBBHHII", w % 256, h % 256, 0, 0, hotspot[0], hotspot[1], len(dib), 22) + dib

def build():
    import shutil
    # The menus of earlier builds (the classic interface replaced eight of the game's) are cleared, so
    # deploying puts back only what is built now.
    shutil.rmtree(os.path.join(ROOT, BUILT), ignore_errors=True)
    for name, edits in EDITS.items():
        with open(os.path.join(SRC, name), encoding="cp1252", newline="") as f:
            text = f.read()
        for find, replace in edits:
            if text.count(find) != 1:
                sys.exit(f"{name}: expected one '{find[:50]}', found {text.count(find)}")
            text = text.replace(find, replace.replace("\r\n", "\n").replace("\n", "\r\n"))
        target = os.path.join(OUT, name)
        os.makedirs(os.path.dirname(target), exist_ok=True)
        with open(target, "w", encoding="cp1252", newline="") as f:
            f.write(text)
    from PIL import Image
    textures = {"black": Image.new("RGBA", (8, 8), (0, 0, 0, 255)), "white": Image.new("RGBA", (8, 8), (255, 255, 255, 255))}
    for name, img in textures.items():
        target = os.path.join(ROOT, BUILT, "textures", "interface", "isometric", name + ".dds")
        os.makedirs(os.path.dirname(target), exist_ok=True)
        with open(target, "wb") as f:
            f.write(_dds(img))
    for name, (img, hotspot) in {"arrow": _cursor_arrow(), "target": _cursor_target()}.items():
        with open(os.path.join(ROOT, BUILT, "textures", "interface", "isometric", name + ".cur"), "wb") as f:
            f.write(_cur(img, hotspot))
    target = os.path.join(OUT, "isometric", "pip_tabs.xml")	# a new file, not an edit of the game's
    os.makedirs(os.path.dirname(target), exist_ok=True)
    with open(target, "w", encoding="cp1252", newline="\r\n") as f:
        f.write(PIP_TABS)
    print(f"{len(EDITS) + 1} menu file(s) built in {OUT}")
    # The Fallout 1-style add-on's pictures, in their own folder (packed as their own archive). Slow to draw:
    # drawn again only when this file or head_sides.py is newer than them.
    classic = os.path.join(ROOT, "menus_build_classic", "textures", "interface", "isometric", "classic")
    stamp = os.path.join(classic, "head_side_r.dds")
    newest = max(os.path.getmtime(os.path.join(ROOT, "tools", n)) for n in ("build_menus.py", "head_sides.py"))
    if not os.path.exists(stamp) or os.path.getmtime(stamp) < newest:
        os.makedirs(classic, exist_ok=True)
        for name, img in _classic_art().items():	# head_side_r last: it is the stamp
            with open(os.path.join(classic, name + ".dds"), "wb") as f:
                f.write(_dds(img))
        print(f"Fallout 1-style add-on pictures drawn in {classic}")
    check(classic)

if __name__ == "__main__":
    build()
