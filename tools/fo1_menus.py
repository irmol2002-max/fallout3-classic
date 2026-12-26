"""The full Fallout 1 interface's menu files (a separate, optional download): every menu of the game laid out as
Fallout 1's screens, on the pictures tools/fo1_art.py draws and with the letters of tools/fo1_font.py.
usage: python fo1_menus.py [nv]     (writes menus_build_fo1/menus/isometric/fo1/, or menus_build_fo1_nv/...; the pictures and
fonts of menus_build_fo1 serve both games)

Each file is the game's own menu, read from extern/menus_vanilla and changed here: the game's code finds a tile by
its id and a list's rows by their template's name, so all of those stay, and only places, sizes, pictures and
colours change, with the panels added behind. The shared pieces the game's files include (prefabs) are written
into them, restyled once below (STYLE): buttons get Fallout 1's red lamp, thin lines and brackets are not drawn,
lists light the row under the pointer in yellow instead of boxing it. The game's files are left alone: the plugin
hands these to the game in their place (plugin/src/fo1.cpp).

Units: the interface is 960 high, so Fallout 1's 640 x 480 screens at two units a pixel fill it.
"""
import collections, os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GAME = sys.argv[1] if len(sys.argv) > 1 else "fo3"
SRC = os.path.join(ROOT, "extern", {"fo3": "menus_vanilla", "nv": "menus_vanilla_nv"}[GAME], "menus")
HUD = os.path.join(ROOT, {"fo3": "menus_build", "nv": "menus_build_nv"}[GAME], "menus")	# the plain build's HUD, with the mod's blocks
OUT = os.path.join(ROOT, {"fo3": "menus_build_fo1", "nv": "menus_build_fo1_nv"}[GAME], "menus", "isometric", "fo1")
ART = r"Interface\Isometric\Fo1"

# Fallout 1's colours: its green text, the yellow of what is chosen, the panels' painted yellow, the pale floating text.
GREEN, LIT, PAINT, PALE, RED = (60, 248, 0), (252, 252, 124), (176, 142, 40), (224, 214, 180), (252, 60, 30)

# ---- a menu file as a tree ----------------------------------------------------------------------------
TILES = "menu|rect|image|text|nif|hotrect|radial|template|window"
_TOKEN = re.compile(r"<!--.*?-->|<\?.*?\?>|</?[A-Za-z_][^>]*>|[^<]+", re.S)

class Tile:
    """tag, attribute text and body: child tiles, and traits as [name, inner xml]. used: the prefabs it includes."""
    def __init__(self, tag, attrs=""):
        self.tag, self.attrs, self.body, self.used = tag, attrs, [], []

    name = property(lambda self: (re.search(r'name\s*=\s*"([^"]*)"', self.attrs) or [0, ""])[1])
    tiles = property(lambda self: [b for b in self.body if isinstance(b, Tile)])

    def walk(self):
        yield self
        for t in self.tiles: yield from t.walk()

    def find(self, name):
        found = [t for t in self.walk() if t.name.lower() == name.lower() and t.tag != "template"]
        if len(found) != 1: sys.exit(f"{self.name or self.tag}: {len(found)} tiles named {name}")
        return found[0]
    __getitem__ = find

    def child(self, name): return next((t for t in self.tiles if t.name == name), None)

    def get(self, trait):
        return next((b[1] for b in reversed(self.body) if isinstance(b, list) and b[0].lower() == trait), None)

    def set(self, **traits):
        """Traits replaced where they stand (the last one counts), or added. Numbers and strings; None takes it out."""
        for k, v in traits.items():
            at = [i for i, b in enumerate(self.body) if isinstance(b, list) and b[0].lower() == k.lower()]
            for i in reversed(at[:-1] if v is not None else at): del self.body[i]
            if v is None: continue
            at = [i for i, b in enumerate(self.body) if isinstance(b, list) and b[0].lower() == k.lower()]
            if at: self.body[at[0]][1] = f" {v} "
            else:	# before the children, as the game's files have them
                first = next((i for i, b in enumerate(self.body) if isinstance(b, Tile)), len(self.body))
                self.body.insert(first, [k, f" {v} "])
        return self

    def at(self, x, y, w=None, h=None, **traits):
        for k, v in (("x", x), ("y", y), ("width", w), ("height", h)):
            if v is not None: self.set(**{k: v})
        return self.set(**traits)

    def add(self, xml, first=False):
        new = parse(xml)
        self.body[0:0] = new if first else []
        if not first: self.body += new
        return self

    def drop(self, *names):
        """Takes tiles out altogether: only ones nothing refers to."""
        for t in list(self.walk()):
            t.body = [b for b in t.body if not (isinstance(b, Tile) and b.name in names)]

    def paint(self, colour, lit=None):
        """Its own colour in place of the game's interface colour; lit: another while that (a trait expression) is true."""
        self.set(systemcolor="&nosystemcolor;")
        for k, c, l in zip(("red", "green", "blue"), colour, lit[1] if lit else colour):
            self.set(**{k: c if not lit or l == c else f"{lit[0]}<mult> {l - c} </mult><add> {c} </add>"})
        return self

    def xml(self, depth=0):
        pad = "\t" * depth
        out = [f"{pad}<{self.tag}{self.attrs}>"]
        for b in self.body:
            out.append(b.xml(depth + 1) if isinstance(b, Tile) else f"{pad}\t<{b[0]}>{b[1]}</{b[0].split()[0]}>" if isinstance(b, list) else pad + "\t" + b)
        return "\n".join(out + [f"{pad}</{self.tag}>"])

def parse(text, used=None):
    """The tiles and traits of a menu file's text, its included prefabs read into them. used: gets the names of
    those included at the top, by a prefab that is itself included."""
    top = Tile("top"); stack, trait, inner, level = [top], None, "", 0
    if used is not None: top.used = used
    text = re.sub(r"<(\w+)</\1>", "", text)	# New Vegas's files have an unfinished "<systemcolor</systemcolor>"
    for tok in _TOKEN.findall(text):
        if tok.startswith(("<!--", "<?")): continue
        m = re.match(r"<(/?)\s*([A-Za-z_]\w*)(.*?)(/?)>$", tok, re.S)
        if trait is None:
            if not m: continue	# blank space between tiles
            close, tag, attrs, single = m[1], m[2], m[3].rstrip(), m[4]
            if re.fullmatch(TILES, tag, re.I):
                if close:
                    if len(stack) > 1: stack.pop()	# New Vegas's deck builder closes one hotrect too many
                else:
                    t = Tile(tag, attrs); stack[-1].body.append(t)
                    if not single: stack.append(t)
            elif tag.lower() == "include":
                if close: continue
                name = re.search(r'src\s*=\s*"([^"]*)"', attrs)[1].lower()
                stack[-1].used.append(name)
                with open(os.path.join(SRC, "prefabs", name), encoding="cp1252") as f: stack[-1].body += parse(f.read().replace("ï»¿", ""), stack[-1].used)
            elif single: stack[-1].body.append(f"<{tag}{attrs}/>")
            elif not close: trait, inner, level = tag + attrs, "", 0
        else:
            name = trait.split()[0]
            if m and m[2] == name:
                level += -1 if m[1] else 0 if m[4] else 1
                if level < 0: stack[-1].body.append([trait, inner]); trait = None; continue
            inner += tok
    assert len(stack) == 1 and trait is None, (stack[-1].name, trait)
    return top.body

# ---- the shared pieces ----------------------------------------------------------------------------------
SCALE = "<zoom> &scale; </zoom>"
OWN = "<systemcolor> &nosystemcolor; </systemcolor>"
def rgb(c): return f"{OWN} <red> {c[0]} </red> <green> {c[1]} </green> <blue> {c[2]} </blue>"

def pic(name, file, x, y, w, h, more=""):
    """One of our pictures, stretched to w x h."""
    return f'<image name="{name}"> <filename> {ART}\\{file}.dds </filename> {OWN} {SCALE} <x> {x} </x> <y> {y} </y> <width> {w} </width> <height> {h} </height> {more} </image>\n'

def text(name, x, y, string="", font=2, colour=GREEN, justify=None, wrap=None, more=""):
    just = f"<justify> &{justify}; </justify>" if justify else ""
    wide = f"<wrapwidth> {wrap} </wrapwidth>" if wrap else ""
    return f'<text name="{name}"> {rgb(colour)} <font> {font} </font> {just} {wide} <x> {x} </x> <y> {y} </y> <string> {string} </string> {more} </text>\n'

def lamp_plate(name, label, x, y, w=200, h=60, more=""):
    """A plate with a lamp and its word, lit under the pointer (the plugin shows its "over")."""
    return rect(name, x, y, w, h, pic("front", f"tab_{label}", 0, 0, w, h) + pic("over", f"tab_{label}_on", 0, 0, w, h, "<alpha> 0 </alpha> <depth> 1 </depth>"), more)

def rect(name, x, y, w, h, inside="", more=""):
    return f'<rect name="{name}"> <locus> &true; </locus> <x> {x} </x> <y> {y} </y> <width> {w} </width> <height> {h} </height> {more}\n{inside}</rect>\n'

def window(name, x, y, w, h, art="panel", more=""):
    """A panel or a glass of any size up to its picture's: its four corners cut from the picture, meeting in the middle.
    What stands on it needs a depth 3 or more nearer: the game sorts by distance, and a piece off to the side counts as further away."""
    W, H = {"panel": (1000, 760), "glass": (920, 680)}[art]
    half = {t: f'<copy src="parent()" trait="{t}"/><div> 2 </div>' for t in ("width", "height")}
    parts = "".join(f'<image name="corner{i}{j}"> <filename> {ART}\\{art}.dds </filename> {OWN} <zoom> 50 </zoom> <x> {half["width"] if i else 0} </x> <y> {half["height"] if j else 0} </y> <width> {half["width"]} </width> <height> {half["height"]} </height>'
        + (f' <cropx> {half["width"]}<sub> {W} </sub><mul> -1 </mul> </cropx>' if i else "") + (f' <cropy> {half["height"]}<sub> {H} </sub><mul> -1 </mul> </cropy>' if j else "") + " </image>" for i in (0, 1) for j in (0, 1))
    return rect(name, x, y, w, h, parts, more)

SIDES = "".join(f'<image name="side{i}"> <filename> Interface\\Isometric\\black.dds </filename> {OWN} {SCALE} <x> {x} </x> <y> 0 </y> <width> 800 </width> <height> 960 </height> </image>' for i, x in enumerate((-800, 1280)))	# beside a page of 1280, whatever the screen's shape
BLACK = SIDES + f'<image name="middle"> <filename> Interface\\Isometric\\black.dds </filename> {OWN} {SCALE} <width> 1280 </width> <height> 960 </height> </image>'

def _hidden(t):
    for i in t.walk():
        if i.tag == "image": i.set(alpha=0)

def _button(t):
    """A line of text to click becomes Fallout 1's: a red lamp and the word painted beside it."""
    label = t.find("button_text")
    t.find("box").set(visible="&false;")
    t.find("PCShortcutLabel").set(visible="&false;")
    t.set(_box_visible="&false;", _lamp=30, _InheritBrightness="&false;",
          width='<copy src="child(button_text)" trait="width"/><add src="me()" trait="_lamp"/><add> 16 </add>',
          height='<copy src="child(button_text)" trait="height"/><max> 32 </max><add> 10 </add>')
    label.set(x='<copy src="parent()" trait="_lamp"/><add> 10 </add>', y='<copy src="parent()" trait="height"/><sub src="me()" trait="height"/><div> 2 </div>',
              justify="&left;", wrapwidth=None, font=8)
    label.paint(PAINT, ('<copy src="parent()" trait="mouseover"/>', LIT))
    t.add(f'<image name="fo1_lamp"> <filename><copy src="parent()" trait="mouseover"/><copy src="me()" trait="_file_"/></filename> <_file_0> {ART}\\lamp.dds </_file_0> <_file_1> {ART}\\lamp_lit.dds </_file_1>'
          f'{OWN} {SCALE} <alpha> <copy src="parent()" trait="_line_alpha"/> </alpha> <x> 2 </x> <y> <copy src="parent()" trait="height"/><sub> 28 </sub><div> 2 </div> </y>'
          f'<width> <copy src="parent()" trait="_lamp"/><sub> 2 </sub> </width> <height> 28 </height> <depth> 2 </depth>'
          f'<visible> <copy src="sibling(button_text)" trait="width"/><gt> 1 </gt> </visible> </image>')	# the game leaves a button without words where it has no use for it
    if t.name.endswith(("_Subtitle", "_ItemName")):	# only words, in the same box
        t.set(_lamp=0); t["fo1_lamp"].set(visible="&false;")

def _super(t):
    """The same in a wrapper that knows it is the one chosen: its lamp stays lit."""
    box = t.find("stb_text_box")
    t.set(alpha=0)
    on = '<copy src="grandparent()" trait="_selected"/><or src="parent()" trait="mouseover"/><or src="grandparent()" trait="mouseover"/>'
    box.find("fo1_lamp").set(filename=on + '<copy src="me()" trait="_file_"/>')
    box.find("button_text").paint(PAINT, (on, LIT))

def _listbox(t):
    box = t.child("lb_highlight_box")
    for i in box.walk(): i.set(alpha=0)

ROW_LIT = '<copy src="parent()" trait="_lit"/>'
def _row(t):
    """A list's row: lit while it is the one the list has its (now unseen) box round."""
    t.set(_lit='<copy src="me()" trait="y"/><eq src="parent()" trait="_highlight_y"/>')

def _scroll(t):
    t.find("scrollbar_vert_marker").paint(GREEN).set(brightness=140)
    for n in ("up", "down"):
        t.find(f"scrollbar_vert_{n}").set(filename=f"{ART}\\arrow_{n}.dds", texatlas=None, zoom="&scale;").set(systemcolor="&nosystemcolor;")

STYLE = {"line.xml": lambda t: t.set(alpha=0), "vertical_fade_line.xml": lambda t: t.set(alpha=0), "top_bracket.xml": _hidden, "bottom_bracket.xml": _hidden,
         "bracket_vert.xml": _hidden, "text_box.xml": _button, "super_text_box.xml": _super, "list_box.xml": _listbox, "list_box_template.xml": _row, "scrollbar_vert.xml": _scroll}

def load(name, path=None):
    """A menu of the game, its prefabs in place and restyled."""
    with open(path or os.path.join(SRC, name), encoding="cp1252") as f: top = Tile("top")
    with open(path or os.path.join(SRC, name), encoding="cp1252") as f: top.body = parse(f.read())
    def style(t):
        for c in t.tiles: style(c)	# the inner ones first: a wrapper changes what is in it
        for p in t.used: STYLE.get(p, lambda t: 0)(t)
    style(top)
    return top

def save(menu, name):
    """Colours every tile that has none of ours yet, and writes the file."""
    for t in menu.walk():
        own = t.get("systemcolor") or ""
        if own.strip() == "-1": own = "&nosystemcolor;"	# the same, on New Vegas's title pictures
        if t.tag == "text" and (t.get("font") or "1").strip() in ("0", "1", "6") and t.name != "note": t.set(font=2)	# slot 6 is the Pip-Boy note's handwriting (1 has to be terminal letters: the game sets any text with "<p>" or "<div>" in it in slot 1)
        if t.tag == "text" and t.get("depth") is None and "hud" not in name: t.set(depth=3)	# else it can end up under a panel
        if t.name.lower().endswith("_background") and (t.get("alpha") or "").strip() == "0": t.set(filename=f"{ART}\\none.dds")	# the game fades it in again
        if t.tag == "text" and t.get("red") is None: t.paint(GREEN)
        elif t.tag == "image" and "Isometric" not in (t.get("filename") or "") and "nosystemcolor" not in own: t.paint(GREEN)
        elif own and "nosystemcolor" not in own: t.paint(GREEN)	# a box as well: what another mod hangs in it takes its colour from it (FO3MCM's whole page was black)
    path = os.path.join(OUT, name)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="cp1252", newline="\r\n") as f:
        f.write("\n".join(t.xml() for t in menu.tiles) + "\n")

def rows(menu, template, **lit):
    """The rows of a list light up in yellow when pointed at."""
    for t in menu.walk():
        if t.tag == "template" and t.name == template:
            for c in t.walk():
                if c.tag == "text": c.paint(GREEN, (ROW_LIT, LIT))
            return t.tiles[0]
    sys.exit(f"no template {template}")

# ---- the HUD: Fallout 1's bar ---------------------------------------------------------------------------
LOG_LINES = 6
def _bar_button(name, label, x, y, w, h):
    return rect(name, x, y, w, h, pic("front", f"btn_{label}", 0, 0, w, h) + pic("over", f"btn_{label}_on", 0, 0, w, h, "<alpha> 0 </alpha> <depth> 2 </depth>"))

def hud():
    m = load("hud", os.path.join(HUD, "main", "hud_main_menu.xml"))
    root = m["HUDMainMenu"]
    for n in ("title", "goal"): m["IsoQuest"][n].set(wrapwidth=364)	# our letters run a little over the game's measure
    aps = "".join(pic(f"IsoAP{i}", "led", 8 + i * 24, 7, 16, 16) for i in range(12))
    lines = "".join(text(f"IsoBarLine{i}", 44, 36 + i * 20, font=3) for i in range(LOG_LINES))
    clear = lambda name, x, y, w, h: rect(name, x, y, w, h, pic("over", "lamp_glow", 0, 0, w, h, "<alpha> 0 </alpha>"))
    root.add(f"""<rect name="IsoBarFo1"> <id> &noglow_branch; </id> <locus> &true; </locus> <visible> &false; </visible> <width> 1280 </width> <height> 200 </height> <x> 0 </x> <y> 0 </y>
        {pic("IsoBarBack", "bar", 0, 0, 1280, 200, "<depth> -2 </depth>")}{lines}{text("IsoBarStatus", 44, 158, font=3, colour=LIT)}
        {pic("IsoBarIcon", "none", 618, 56, 200, 130, "<depth> 1 </depth>")}
        {text("IsoBarWeapon", 536, 60, font=3, colour=PALE, more="<depth> 2 </depth>")}{text("IsoBarCost", 536, 168, font=3, colour=PALE, more="<depth> 2 </depth>")}{text("IsoBarAmmo", 902, 168, font=3, colour=PALE, justify="right", more="<depth> 2 </depth>")}
        {text("IsoBarHP", 955, 74, font=8, colour=(255, 255, 255))}{text("IsoBarAC", 955, 146, font=8, colour=(255, 255, 255))}
        {rect("IsoBarAP", 570, 12, 302, 30, aps)}
        {rect("IsoBarFlags0", 0, -48, 240, 44, pic("back", "flag", 0, 0, 240, 44, "<depth> -2 </depth>") + text("word", 120, 11, font=2, justify="center"))}
        {rect("IsoBarFlags1", 246, -48, 240, 44, pic("back", "flag", 0, 0, 240, 44, "<depth> -2 </depth>") + text("word", 120, 11, font=2, colour=RED, justify="center"))}
        {_bar_button("IsoBtnInv", "inv", 428, 80, 64, 50)}{_bar_button("IsoBtnOpt", "opt", 428, 136, 64, 50)}
        {_bar_button("IsoBtnMap", "map", 1056, 76, 80, 36)}{_bar_button("IsoBtnCha", "cha", 1056, 116, 80, 36)}{_bar_button("IsoBtnPip", "pip", 1056, 156, 80, 36)}
        {clear("IsoBtnReload", 436, 12, 48, 48)}{rect("IsoBtnFirst", 1044, 10, 218, 48, pic("over", "lamp_glow", 0, 0, 48, 48, "<alpha> 0 </alpha>"))}
        {rect("IsoBtnEnd", 1166, 82, 100, 106, pic("front", "end_turn", 0, 0, 100, 106) + pic("over", "lamp_glow", 26, 12, 48, 48, "<alpha> 0 </alpha> <depth> 2 </depth>"))}
        </rect>""")
    if GAME == "nv":	# thirst, hunger, sleep, radiation, a crippled limb: the game's own warnings, on a plate (hud.cpp puts them beside the flags)
        needs = ("Dehydration", "Hunger", "Sleep", "Rads", "LMBs")
        shown = "".join(f'<{"max" if i else "copy"} src="sibling({n})" trait="alpha"/>' for i, n in enumerate(needs))	# the game hides each word by its alpha
        m["HardcoreMode"].add(pic("fo1_back", "flag", -74, -11, 336, 44, f"<depth> -2 </depth> <alpha> {shown} </alpha>"))
        for n in needs: m["HardcoreMode"][n].set(font=2)
    # the called shot: Fallout 1's window, its lines lit by a lamp
    AW, AH = 620, 458
    lines = "".join(rect(f"IsoAimRow{i}", 56, 96 + i * 38, AW - 112, 34, pic("over", "led", 4, 7, 16, 16, "<alpha> 0 </alpha>") + text("part", 32, 3) + text("hit", AW - 124, 3, justify="right")) for i in range(7))
    root.add(rect("IsoAimFo1", 0, 0, AW, AH, window("back", 0, 0, AW, AH, more="<depth> -6 </depth>") + window("glass", 38, 78, AW - 76, 298, "glass", "<depth> -3 </depth>")
        + text("IsoAimTitle", AW // 2, 30, font=8, colour=PAINT, justify="center") + lines + text("IsoAimHint", AW // 2, 390, "Click outside to cancel", 3, PAINT, "center"), "<id> &noglow_branch; </id> <depth> 10 </depth> <visible> &false; </visible>"))
    save(m, "main/hud_main_menu.xml")

# ---- lists of items: a column of pictures, as Fallout 1's -----------------------------------------------
LOOK = '<copy src="io()" trait="_Look"/>'	# the pointer is on an item (set by the plugin)

def pictures(m, template, w, h, marker=None):
    """A list's rows become pictures: the plugin gives each its item's (_Icon) and its number (_Number)."""
    row = rows(m, template)
    # some of the game's lists take a row's own height, others its text's (23 in this font) and _VerticalSpacing
    row.set(height=h, width=w, x=0, _Icon=f"{ART}\\none.dds", _Number="", _VerticalSpacing=h - 23)
    row["ListItemText"].set(visible="&false;", font=3, wrapwidth=None, string="X")
    side = h - 8
    row.add(f'''<image name="fo1_icon"> <filename> <copy src="parent()" trait="_Icon"/> </filename> {SCALE} <x> {(w - side) // 2} </x> <y> 4 </y> <width> {side} </width> <height> {side} </height> <clips> &true; </clips> </image>''')
    row["fo1_icon"].paint(GREEN, (ROW_LIT, LIT))
    row.add(text("fo1_number", 6, 6, '<copy src="parent()" trait="_Number"/>', 3, more="<clips> &true; </clips> <depth> 2 </depth>"))
    if marker: row[marker].at(w - 26, 8, 16, 16, filename=f"{ART}\\led.dds", texatlas=None, zoom="&scale;").set(systemcolor="&nosystemcolor;")
    return row

def scroller(lst, x, up, down, size=32):
    """The list's arrows on their plates beside it (x, and y of each, in the list's own units); its bar is not drawn."""
    bar = lst.child("lb_scrollbar")
    bar.set(_marker_alpha=255, _x=x, visible="&true;")
    bar["scrollbar_vert_marker"].set(visible="&false;", target="&false;")
    for n in ("scrollbar_vert_page_up", "scrollbar_vert_page_down"): bar[n].set(target="&false;")
    top = 'src="parent()" trait="y"'
    bar["scrollbar_vert_up"].at(0, f"<copy> {up} </copy><sub {top}/>")
    bar["scrollbar_vert_down"].at(0, f"<copy> {down} </copy><sub {top}/>")
    for n in ("up", "down"): bar[f"scrollbar_vert_{n}"].set(width=size, height=size, depth=4, visible="&true;")

def card(t, x, y, w):
    """A readout line of the game's: its title at the left, its value at the right."""
    t.at(x, y, w, 28)
    t["CI_TitleText"].at(0, 0); t["CI_ValueText"].set(y=0, wrapwidth=w)

# What the game says of an item, from the top; two on one line are never both there (a weapon's and a suit's).
FACTS = ((("DAMInfo", "DamageThresholdInfo"), ("DPSInfo", "DamageResistInfo"), ("WeightInfo",), ("ValueInfo",), ("ConditionInfo",), ("StrengthReqInfo", "EffectsInfo"), ("AmmoInfo",), ("ModInfoOne",), ("ModInfoTwo",), ("ModInfoThree",))
    if GAME == "nv" else (("DPSInfo", "DamageResistInfo"), ("WeightInfo",), ("ValueInfo",), ("ConditionInfo",), ("AmmoInfo",), ("EffectsInfo",)))
def facts(info, w, step):
    for i, names in enumerate(FACTS):
        for n in names: card(info[n], 0, i * step, w)
    line = [i for i, names in enumerate(FACTS) if "EffectsInfo" in names][0] * step	# the game writes this one's own y, by the size of its cards
    info["EffectsInfo"].set(_line=f'<copy> {line} </copy><sub src="me()" trait="y"/>')
    for n in ("CI_TitleText", "CI_ValueText"): info["EffectsInfo"][n].set(y='<copy src="parent()" trait="_line"/>')

# ---- the inventory --------------------------------------------------------------------------------------
def inventory():
    m = load("main/inventory_menu.xml")
    X, Y = 140, 22	# the window on the 1280 x 960 page (talk.cpp frames the turning figure by it)
    m["IM_Background"].at(X, Y, 1000, 756, filename=f"{ART}\\inventory.dds", brightness=255).set(systemcolor="&nosystemcolor;")
    m["IM_MainRect"].at(X, Y, 1000, 756)
    m["IM_Headline_Title"].set(visible="&false;")
    for n in ("WG", "HP", "DR", "Caps") + (("DT",) if GAME == "nv" else ()): m[f"IM_Headline_Player{n}Info"].set(visible="&false;")	# read from there by the plugin
    lst = m["IM_InventoryList"].at(54, 62, 172, 630)
    m["IM_EquipItemMarker"].set(alpha=0)
    scroller(lst, 230, 20, 60)
    pictures(m, "IM_InventoryListTemplate", 172, 105, "IM_Template_ItemMarker")
    # the readout: 566 to 944 across, 56 to 476 down
    looked = LOOK + "<mult> 255 </mult>"
    m["IM_ItemIcon"].at(690, 104, 130, 130, cropx=0, alpha=looked)
    info = m["IM_ItemInfoRect"].at(584, 250, 342, 200)
    info.set(visible=LOOK + '<and><not src="IM_HotKeyWheel" trait="visible"/></and>')
    facts(info, 342, 24 if GAME == "nv" else 28)
    info["EffectsInfo"]["CI_ValueText"].set(x=0, y='<copy src="parent()" trait="_line"/><add> 28 </add>', wrapwidth=342, font=3)	# under its title: there can be several
    info["ConditionMeter"].at(200, 4, 142, 18)
    m["IM_HotKeyWheel"].at(610, 80, 290, 250)
    m["IM_ButtonRect"].at(690, 694)
    if GAME == "nv":	# a weapon's mods: beside REPAIR; the mark on a faction's clothes: by the item's picture
        m["IM_ModButton"].set(_x=-250, _y=m["IM_RepairButton"].get("_y"), justify="&right;")
        m["IM_ItemIconBadge"].at(860, 130); m["IM_StrReq"].at(860, 200, font=3)
    page = rect("IM_Fo1", X, Y, 1000, 756,
        text("name", 584, 72, colour=LIT, wrap=342)
        + "".join(text(n, x, y, "", 3, wrap=w, more=f"<visible> <not src=\"io()\" trait=\"_Look\"/> </visible>") for n, x, y, w in (("special", 584, 116, 100), ("derived", 690, 116, 250), ("low", 584, 300, 342)))
        + "".join(pic(n, "none", x, y, w, h, "<depth> 3 </depth>").replace(OWN, rgb(GREEN)) for n, x, y, w, h in (("armour", 325, 345, 136, 136), ("weapon", 322, 547, 136, 136), ("ammo", 515, 547, 136, 136))),
        "<depth> 3 </depth>")
    around = "".join(f'<image name="around{i}"> <filename> Interface\\Isometric\\black.dds </filename> {OWN} {SCALE} <x> {x} </x> <y> {y} </y> <width> {w} </width> <height> {h} </height> </image>'
        for i, (x, y, w, h) in enumerate(((-800, 0, 805 + X, 960), (X + 995, 0, 1000, 960), (X, 0, 1000, Y + 5), (X, Y + 751, 1000, 200))))	# the camera films the player: the world is not behind this page
    m["GLOW_BRANCH"].add(rect("fo1_around", 0, 0, 1280, 960, around, "<depth> -3 </depth>") + page + pic("IM_Strip", "strip", X, 792, 1000, 138, "<depth> 1 </depth>"))
    m["IM_Tabline"].at(X + 36, 832, 928, 40)
    m["InventoryMenu"].set(_Look="&false;", **tabs((X + 188, 858), (X + 400, 858), (X + 612, 858), (X + 706, Y + 636, 0)))
    save(m, "main/inventory_menu.xml")

# ---- the Pip-Boy pages' own buttons: from page to page, and out ------------------------------------------
def tabs(stats, items, data, done, w=200):
    """Where a page has them (pip_tabs() reads these from the page's root); one it does not show is None. A third number
    0: the plate is drawn on the page already."""
    out = {"_TabW": w}
    for name, at in zip(("Stats", "Items", "Data", "Done"), (stats, items, data, done)):
        out |= {f"_Tab{name}X": at[0] if at else 0, f"_Tab{name}Y": at[1] if at else 0, f"_Tab{name}Shown": 0 if not at else 2 if len(at) > 2 else 1}
    return out

def pip_tabs():
    top = Tile("top")
    io = lambda t: f'<copy src="io()" trait="{t}"/>'
    top.add(rect("IsoPipTabs", 0, 0, 1280, 960, "".join(lamp_plate(f"IsoTab{n}", n.lower(), io(f"_Tab{n}X"), io(f"_Tab{n}Y"), io("_TabW"), io("_TabW") + "<mult> 0.3 </mult>", more=f"<visible> {io(f'_Tab{n}Shown')} </visible>") for n in ("Stats", "Items", "Data", "Done")),
        "<visible> &false; </visible> <depth> 6 </depth>"))
    top["IsoTabDone"]["front"].set(visible=io("_TabDoneShown") + "<eq> 1 </eq>")
    top["IsoTabDone"]["over"].set(visible=io("_TabDoneShown") + "<eq> 1 </eq>")
    save(top, "isometric/pip_tabs.xml")

# ---- the character screen -------------------------------------------------------------------------------
SPECIAL = ("ST", "PE", "EN", "CH", "IN", "AG", "LK")
FOLDER = '<copy src="io()" trait="_Folder"/>'	# the lower left folder: 0 status, 1 perks, 2 karma (set by the plugin)
def stats():
    m = load("main/stats_menu.xml")
    root = m["StatsMenu"]
    m["background_layout"].at(0, 0, 1280, 960, filename=f"{ART}\\character.dds", depth=0, brightness=255).set(systemcolor="&nosystemcolor;")
    for n in ("stats_title", "stats_lvl_info", "stats_hp_info", "stats_ap_info", "stats_xp_info"): m[n].set(visible="&false;")
    # all of the page at once, as in Fallout 1; the game has it in five parts, and the plugin opens the one the pointer is on
    def lst(name, x, y, w, h, row, visible="&true;", bar=None, textx=10):
        t = m[name].at(x, y, w, h, visible=visible, _enabled="&true;", _scrollbar_vis="&false;" if bar is None else -1, _scrollbar_pos="&right;", _item_offset=0, _number_of_visible_items=0, _Row=row, _TextX=textx)
        return t
    lst("stats_special_container", 14, 72, 324, 464, 66, textx=2000)
    lst("stats_skills_container", 726, 50, 512, 394, 30)
    lst("stats_perks_container", 48, 728, 572, 210, 30, FOLDER + "<eq> 1 </eq>", bar=1)
    lst("stats_general_container", 48, 728, 390, 210, 27, FOLDER + "<eq> 2 </eq>", bar=1)
    row = rows(m, "stats_list_template")
    row.set(height='<copy src="parent()" trait="_Row"/>', _VerticalSpacing=0)
    middle = '<copy src="parent()" trait="height"/><sub> 28 </sub><div> 2 </div>'
    row["ListItemText"].set(x='<copy src="parent()" trait="_TextX"/>'.replace("parent()", "grandparent()"), y=middle)
    row["stats_list_template_number"].set(y=middle, visible='<copy src="parent()" trait="user1"/><gte> 0 </gte><and><copy src="grandparent()" trait="_TextX"/><lt> 1000 </lt></and>')
    row["stats_list_template_extra"].set(y=middle, visible='<copy src="parent()" trait="user0"/><and><copy src="grandparent()" trait="_TextX"/><lt> 1000 </lt></and>')
    # karma: the picture and what it is called, beside the list
    k = m["stats_karma_rect"].at(446, 728, 180, 210, visible=FOLDER + "<eq> 2 </eq>")
    k["stats_karma_alignment"].at(90, 0, wrapwidth=180, font=3); k["stats_karma_title"].at(90, 184, wrapwidth=180, font=3)
    k["stats_karma_image"].at(30, 34, 120, 150, zoom="&scale;")
    # the card
    card = m["stats_display_rect"].at(676, 528, 596, 358)
    INK = (24, 18, 10)
    m["stats_icon"].at(372, 78, 214, 262, zoom="&scale;").paint(INK)
    if GAME == "nv": m["stats_icon_badge"].at(522, 10, 48, 48).paint(INK)	# the skill's sign, beside the title
    m["stats_icon_separator"].set(visible="&true;")
    m["stats_description_rect"].at(26, 86, 340, 260, visible="&true;")
    m["stats_description_scrollbar"].set(_height=240, _x=330, _y=10, visible='<copy src="sibling(stats_description)" trait="height"/><gt> 240 </gt>')
    m["stats_description"].paint(INK).set(wrapwidth=330, font=3)
    card.add(text("fo1_title", 26, 18, "", 4, INK))
    # status: the figure with its limbs, radiation and effects, in the folder
    st = m["stats_status_container"].at(40, 722, 588, 218, visible=FOLDER + "<eq> 0 </eq>")
    for i, n in enumerate(("CND", "RAD", "EFF")): m[f"stats_{n}_button"].set(_x=6, _y=8 + 44 * i, _fixedwidth=0)
    m["stats_stimpak_button"].set(_x=584, _y=176, justify="&right;"); m["stats_healing_mode"].set(_x=584, _y=132)
    m["stats_radaway_button"].set(_x=584, _y=8); m["stats_radx_button"].set(_x=584, _y=52)
    for n in ("stimpak", "radaway", "radx") + (("drbag",) if GAME == "nv" else ()): m[f"stats_{n}_button"]["button_text"].set(font=3)	# painted letters would reach over the figure's leg and the readings
    m["stats_player_head"].set(zoom=62, x=262, y=16)
    m["stats_player_face"].set(x=9)	# the game's 21 is for its figure at 145; every other part goes by the zoom
    if GAME == "nv":	# the doctor's bag over the stimpaks; Hardcore's three needs under the first three, each page as radiation's
        m["stats_drbag_button"].set(_x=584, _y=149, justify="&right;"); m["stats_stimpak_button"].set(_y=179)
        for i, n in enumerate(("CND", "RAD", "EFF", "H20", "FOD", "SLP")): m[f"stats_{n}_button"].set(_x=6, _y=2 + 35 * i, _fixedwidth=0)
    for n, x, y in (("head", 60, 0), ("torso", -23, 184), ("leftarm", 124, 60), ("rightarm", -154, 60), ("leftleg", 124, 128), ("rightleg", -154, 128)):	# beside the head, their parent
        box = m[f"stats_player_{n}_pct"].at(x, y, 90, 14, filename=f"{ART}\\none.dds")
        m[f"stats_player_{n}_pct_meter"].at(0, 0, 90, 12)
        m[f"stats_player_{n}_crippled"].at(x, y - 6, font=3).paint(RED)
    m["stats_player_name"].set(visible="&false;")
    # radiation, and in New Vegas Hardcore's thirst, hunger and sleep, all laid out alike
    for page, n, reading in (("radiation", "rad", "rads"),) + ((("dehydration", "h20", "h20"), ("hunger", "hunger", "hunger"), ("sleep", "sleep", "sleep")) if GAME == "nv" else ()):
        m[f"stats_{page}_container"].set(zoom=62)
        m[f"stats_{n}_effects_bracket"].set(filename=f"{ART}\\none.dds", x=150, y=44, width=420, height=60)
        m[f"stats_{n}_effects_label"].set(x=150, y=64)
        m[f"stats_{n}_resist"].at(150, 8, 300, 40)
        m[f"stats_{n}_resist_bracket"].set(alpha=0); m[f"stats_{n}_resist_label"].at(0, 0); m[f"stats_{n}_resist_level"].at(230, 0)
        m[f"stats_{n}_meter"].at(150, 150, 420, 60, _zero_pos=90, _full_pos=410, filename=f"{ART}\\none.dds")
        m[f"stats_{reading}_label"].at(0, 6)
    m["stats_effects_container"].at(130, 2, 444, 213, _number_of_visible_items=0)
    m["stats_no_effects"].at(300, 96, justify="&center;")
    row = rows(m, "stats_effects_template").set(x=0, height=42, _VerticalSpacing=0)	# two lines each: the game places the rows before it fills them in
    row["stats_effect_name"].set(font=3, y=1); row["stats_effect_string"].set(font=3, x=200, wrapwidth=240)
    # the folder's tabs, over the picture's own words
    tail = m["stats_tailline"].at(0, 0)
    for n, i in (("status", 0), ("perks", 1), ("general", 2)):
        t = m[f"stats_tailline_{n}"].at(14 + i * 208, 650, 206, 56)
        t["stb_text_box"].set(visible="&false;")
    for n in ("SPECIAL", "skills"): m[f"stats_tailline_{n}"].set(visible="&false;")
    # what the plugin fills in: the same places as in Fallout 1
    words = "".join(text(n, x, y, "", 8, PAINT, "center") for n, x, y in (("name", 162, 14), ("age", 390, 14), ("sex", 555, 14)))
    for i, n in enumerate(SPECIAL):
        words += "".join(pic(f"{n}{d}", "digit_0", 116 + 34 * d, 74 + 66 * i, 34, 48, "<depth> 2 </depth>") for d in (0, 1)) + text(f"{n}w", 204, 86 + 66 * i, "", 3)
    words += "".join(text(f"hp{i}", 372, 84 + 25 * i, "", 3) for i in range(8)) + "".join(text(f"d{i}", 372, 350 + 26 * i, "", 3) + text(f"v{i}", 566, 350 + 26 * i, "", 3) for i in range(10))
    words += "".join(text(f"lv{i}", 46, 564 + 23 * i, "", 3) for i in range(3))
    words += "".join(pic(f"sp{d}", "digit_0", 1040 + 34 * d, 460, 34, 46, "<depth> 2 </depth>") for d in (0, 1))
    m["GLOW_BRANCH"].add(rect("fo1_page", 0, 0, 1280, 960, SIDES + words + "".join(pic(f"folder{i}", f"folder_{i}", 10, 650, 648, 58, f"<visible> {FOLDER}<eq> {i} </eq> </visible>") for i in range(3)), "<depth> 1 </depth>"))
    root.set(_Folder=0, **tabs(None, (672, 896), (876, 896), (1080, 896)))
    save(m, "main/stats_menu.xml")

# ---- the Pip-Boy: quests, maps, notes, radio ---------------------------------------------------------------
def data():
    m = load("main/map_menu.xml")
    m["MM_Background"].at(0, 0, 1280, 960, filename=f"{ART}\\pipboy.dds", brightness=255).set(systemcolor="&nosystemcolor;")
    W, H = 666, 800	# the glass's inside, from 532, 88
    m["MM_MainRect"].at(532, 88, W, H)
    m["MM_Headline_Title"].set(visible="&false;")
    m["MM_Headline_LocationInfo"].at(W // 2, 0, justify="&center;")
    m["MM_Headline_TimeDateInfo"].at(40 - 532, 36 - 88, justify="&left;").paint((225, 225, 215))
    top, half = 40, 370
    for n in ("LocalMap", "WorldMap", "Highlight"): m[f"MM_{n}_ClipWindow"].at(0, top, W, H - top - 46)	# down to the buttons
    cx, cy = W / 2, (H - top - 46) / 2
    for n in ("LocalMap", "WorldMap"):	# the game centres and holds them by the middle of its own window, 855 x 500
        t = m[f"MM_{n}_ParentImage"]
        for trait, old, new in (("x", "427.5", cx), ("y", "250", cy)):
            assert t.get(trait).count(old) == 2; t.set(**{trait: t.get(trait).replace(old, str(new))})
    m["MM_WorldMap_ParentImage"].set(alpha=255).paint((222, 196, 152))
    m["MM_LocalMap_ParentImage"].paint(GREEN)	# a hotrect, so not among the pictures save() paints; the game writes its own over it, the plugin ours again (fo1.cpp)
    m["MM_MapHighlightBox"].at(cx - 80, cy - 80)
    for n in ("Quests", "Notes", "RadioStation"): m[f"MM_{n}List"].at(0, top, W, half, _scrollbar_pos="&right;")
    for t in ("MM_ListTemplate", "MM_ListMarkerTemplate"):
        row = rows(m, t).set(_VerticalSpacing=8, width=W - 50)	# the glass's width, up to the scroll bar: the game's rows are 400
        row["ListItemText"].set(wrapwidth=W - 80, y=6)
    row["MM_Template_ItemMarker"].at(10, 9, 16, 16, filename=f"{ART}\\led.dds", texatlas=None, zoom="&scale;", visible='<copy src="parent()" trait="_selected"/>').set(systemcolor="&nosystemcolor;")
    m["MM_Notes_SelectedNoteHighlight"].at(10, None, 16, 16, filename=f"{ART}\\led.dds", texatlas=None, zoom="&scale;").set(systemcolor="&nosystemcolor;")
    # what is chosen, in the lower half
    low = top + half + 16
    d = m["MM_DataRect"].at(0, low, W, H - low - 60)
    m["MM_MainRect"].add(f'<image name="fo1_rule"> <filename> Interface\\Isometric\\white.dds </filename> {rgb(GREEN)} {SCALE} <x> 20 </x> <y> {low - 10} </y> <width> {W - 40} </width> <height> 2 </height> <visible> <copy src="MM_Tabline" trait="_CurrentTab"/><gte> 2 </gte> </visible> </image>'.replace("\\\\", "\\"))
    m["MM_DataTextRect"].at(0, 0, W, H - low - 60)
    m["MM_DataText"].set(x=20, wrapwidth=W - 60)	# our letters run a little over the game's measure
    m["MM_DataImage"].at((W - 330) // 2, 0, 330, 330)
    m["MM_DataAudioInfo"].at(60, 60, W - 120)
    m["MM_QuestObjectivesList"].at(0, 0, W, H - low - 60, visible='<copy src="parent()" trait="_ItemType"/><eq> 4 </eq><and><copy src="MM_Tabline" trait="_CurrentTab"/><eq> 2 </eq></and>')	# not on MISC while no note is chosen
    m["MM_WaveformRect"].at((W - 330) // 2, low, 330, 330)
    m["MM_ButtonRect"].at(0, H - 40)
    m["MM_ButtonA"].set(_x=0, _y=0, justify="&left;"); m["MM_ButtonX"].set(_x=W - 6, _y=0, justify="&right;")
    if GAME == "nv":	# MISC: the notes, or the challenges under their kind
        m["MM_Headline_ChallengeType"].at(W // 2, top, justify="&center;").paint(LIT)
        m["MM_ChallengeList"].at(0, top + 40, W, half - 40, _scrollbar_pos="&right;")
        m["MM_Challenge_SelectedHighlight"].at(10, None, 16, 16, filename=f"{ART}\\led.dds", texatlas=None, zoom="&scale;").set(systemcolor="&nosystemcolor;")
        m["MM_ButtonY"].set(_x=0, _y='<copy> -46 </copy><onlyif src="sibling(MM_ButtonA)" trait="visible"/>', justify="&left;")	# over PLAY AUDIO
    # its five parts are the switches at the lower left
    m["MM_Tabline"].at(72, 652, 290, 216)
    tab = next(t for t in m.walk() if t.tag == "template" and t.name == "TabButtonTemplate").tiles[0]
    tab["stb_text_box"].set(x=0, y='<copy src="grandparent()" trait="listindex"/><mult> 43 </mult>'.replace("grandparent()", "parent()"))
    m["GLOW_BRANCH"].add(rect("fo1_page", 0, 0, 1280, 960, SIDES + text("note", 116, 218, "", 6, (24, 20, 28), wrap=214), "<depth> 3 </depth>"))
    m["MapMenu"].set(**tabs((10, 896), (152, 896), None, (294, 896), 138))
    save(m, "main/map_menu.xml")

# ---- talking ------------------------------------------------------------------------------------------------
MIDDLE = '<copy src="screen()" trait="width"/><sub> 1280 </sub><div> 2 </div>'
def cx(n): return f"{MIDDLE}<add> {n} </add>"
def put(t, x, y, w=None, h=None, **traits):
    """A tile's place on the 1280 x 960 page in the middle of the screen."""
    return t.at(cx(x), y, w, h, **traits)
def dialog():
    m = load("dialog/dialog_menu.xml")
    root = m["DialogMenu"]
    m["DM_TextBackground"].set(alpha=0)
    m["DM_SpeakerNameLabel"].set(font=3); put(m["DM_SpeakerNameLabel"], 1026, 552, visible='<copy src="io()" trait="_DialogVisible"/>').paint(PAINT)
    # what was said stays on the grille while the replies are on the glass, as in Fallout 1
    put(m["DM_SpeakerText"], 284, 462, font=2, wrapwidth=710, visible='<copy src="io()" trait="_DialogVisible"/>')
    put(m["DM_TopicList"], 250, 640, 786, 268, _scrollbar_pos="&right;", _FixedHeight=268)	# (read by the plugin)
    row = rows(m, "DM_TopicTemplate").set(_VerticalSpacing=6)
    row["ListItemText"].set(font=2, x=30, y=3, wrapwidth=680)
    row.add(text("fo1_dot", 6, 3, "\u2022", more="<clips> &true; </clips>"))
    row["fo1_dot"].paint(GREEN, (ROW_LIT, LIT))
    m["NOGLOW_BRANCH"].add(rect("fo1_page", MIDDLE, 0, 1280, 960, SIDES + pic("tube", "talk_top", 0, 0, 1280, 580) + pic("low", "talk_low", 0, 580, 1280, 380), '<visible> <copy src="io()" trait="_DialogVisible"/> </visible>'), first=True)
    save(m, "dialog/dialog_menu.xml")

# ---- two lists of things ----------------------------------------------------------------------------------------
def kinds(m, prefix, x, y, w):
    """What a list shows ("ITEMS", "WEAPONS"), between its two arrows; x, y, w in the list's rect."""
    for side, at in (("Left", x), ("Right", x + w - 32)):
        m[f"{prefix}_{side}FilterArrow"].at(at, y, 32, 32, filename=f"{ART}\\arrow_{side.lower()}.dds").set(systemcolor="&nosystemcolor;")
    title = m[f"{prefix}Title"].at(x + w // 2, y + 3, font=3, justify="&center;")
    return title

def readout(info, w):
    """The game's cards on what is pointed at, as lines of a readout."""
    facts(info, w, 24)
    for names in FACTS:
        for n in names: info[n]["CI_TitleText"].set(font=3); info[n]["CI_ValueText"].set(font=3)
    info["ConditionMeter"].at(w - 90, 3, 88, 12)
    info["EffectsInfo"]["CI_ValueText"].set(x=0, y='<copy src="parent()" trait="_line"/><add> 22 </add>', wrapwidth=w)	# under its title: there can be several

def container():
    m = load("container_menu.xml")
    W, H = 1160, 752
    m["CM_MainRect"].at(f'<copy src="screen()" trait="width"/><sub> {W} </sub><div> 2 </div>', 4, W, H)
    m["CM_Background"].at('<copy src="CM_MainRect" trait="x"/>', '<copy src="CM_MainRect" trait="y"/>', W, H, filename=f"{ART}\\loot.dds", brightness=255, alpha=255).set(systemcolor="&nosystemcolor;")
    X0 = '<copy src="CM_MainRect" trait="x"/>'
    for side, prefix, label, lst, at in (("CM_ItemsRect", "CM_Items", 26, "CM_Items_InventoryList", 317), ("CM_ContainerRect", "CM_Container", W - 282, "CM_Container_InventoryList", W - 501)):
        m[side].at(X0, 4)
        kinds(m, prefix, label + 4, 36, 248)
        l = m[lst].at(at + 6, 62, 172, 630)
        scroller(l, (536 if at < 500 else 592) - at - 6, 330 - 62, 372 - 62)
    # what is looted has the whole of its display ("Pharmacy Supplies"); its arrows are under the seal
    for n, x in (("Left", W - 194), ("Right", W - 146)): m[f"CM_Container_{n}FilterArrow"].at(x, 338, 32, 32)
    row = pictures(m, "CM_list_template", 172, 105, "CM_list_template_ItemMarker")
    m["CM_Items_CapsLabel"].at(154, 660, justify="&center;", font=3)
    m["CM_ArrowIcon"].at(X0 + "<add> 548 </add>", 214, 64, 90)
    m["CM_ItemIcon"].at(X0 + "<add> 82 </add>", 150, 144, 144, _x=0)
    info = m["CM_ItemData"].at(X0 + "<add> 62 </add>", 372, 184, 200)
    readout(info, 184)
    m["CM_ButtonRect"].at(X0, 0)
    for n, y in (("CM_TakeAllButton", 440), ("CM_ExitButton", 512)):
        m[n].set(_x=W - 270, _y=y, justify="&left;", width=230)	# the whole plate can be clicked
    plates = "".join(pic(f"plate{i}", "row_plate", W - 284, y, 256, 52) for i, y in enumerate((439, 511)))
    m["NOGLOW_BRANCH"].add(rect("CM_Fo1", X0, 4, W, H, plates + text("name", 154, 306, "", 3, LIT, "center", 190), "<depth> 2 </depth>"))
    save(m, "container_menu.xml")

def barter():
    m = load("barter_menu.xml")
    m["BM_MainRect"].at(MIDDLE, 0, 1280, 960)
    m["BM_Background"].at(MIDDLE, 0, 8, 8, alpha=0)
    for side, prefix, x, lst, at in (("BM_ItemsRect", "BM_Items", 280, "BM_Items_InventoryList", 208), ("BM_ContainerRect", "BM_Container", 760, "BM_Container_InventoryList", 928)):
        m[side].at(MIDDLE, 0)
        kinds(m, prefix, x, 466, 260)
        m[f"{prefix}_CapsLabel"].at(x + 130, 512, justify="&center;")
        l = m[lst].at(at, 620, 144, 315)
        scroller(l, (384 if at < 500 else 864) - at, 684 - 620, 726 - 620)
        focus = m["BM_Items_FocusRect" if at < 500 else "BM_Container_FocusRect"]
        focus.at(cx(at), 620, 144, 315)
    pictures(m, "BM_list_template", 144, 105)
    for t in m.walk():
        if t.tag == "template" and t.name == "BM_list_template":
            r = t.tiles[0]
            r["BM_list_template_ItemValue"].at(138, 82, font=3, justify="&right;", depth=2)
            r["BM_list_template_ItemMarker"].at(120, 6, 16, 16, filename=f"{ART}\\led.dds", texatlas=None, zoom="&scale;").set(systemcolor="&nosystemcolor;")
    # the table: what is pointed at, and what the deal comes to
    m["BM_ItemIcon"].at(cx(446), 624, 150, 150)
    info = m["BM_ItemData"].at(cx(612), 640, 216, 200)
    readout(info, 216)
    flow = m["BM_CapsFlow"].at(MIDDLE, 0)
    m["BM_CapsFlowIcon"].at(446, 800, 60, 130)
    m["BM_TransactionAmount"].at(640, 850, justify="&center;", font=4).paint(LIT)
    m["BM_CapsLabel"].at(640, 886, justify="&center;").paint(LIT)
    m["BM_ButtonRect"].at(MIDDLE, 0)
    for n, x in (("BM_ButtonX", 19), ("BM_ButtonB", 1111)): m[n].set(_x=x, _y=892, justify="&left;", _lamp=26)	# "ACCEPT" just fits its plate
    m["NOGLOW_BRANCH"].add(rect("BM_Fo1", MIDDLE, 0, 1280, 960, SIDES + pic("tube", "talk_top", 0, 0, 1280, 580) + pic("low", "barter", 0, 580, 1280, 380)
        + text("name", 640, 604, "", 2, LIT, "center", 400)))
    save(m, "barter_menu.xml")

# ---- boxes ----------------------------------------------------------------------------------------------------------
def button_row(row, w, font=8):
    """A list's line as a plate with a lamp and its painted word (well apart in depth: at 1 the lamp went under the plate on some rows)."""
    lit = '<copy src="parent()" trait="_lit"/>'
    row.add(pic("fo1_plate", "row_plate", 0, 0, w, 48, "<clips> &true; </clips>"))
    row.add(f'<image name="fo1_lamp"> <filename> {lit}<copy src="me()" trait="_file_"/> </filename> <_file_0> {ART}\\lamp.dds </_file_0> <_file_1> {ART}\\lamp_lit.dds </_file_1> {OWN} {SCALE} <x> 8 </x> <y> 9 </y> <width> 30 </width> <height> 30 </height> <depth> 4 </depth> <clips> &true; </clips> </image>')
    row["ListItemText"].at(44, 6, font=font, justify="&left;", depth=5).paint(PAINT, (lit, LIT))
    return row

def message():
    m = load("message_menu.xml")
    m["MM_Background"].set(alpha=0)
    main = m["MM_MainRect"].set(depth=10)
    # The game makes the box for its own measure of the text, which can be narrower than the text is: ours is as wide as the
    # wider of the two, and title and text begin at the left of what is written, in the middle of the box.
    icon = '<copy> 120 </copy><onlyif src="sibling(MM_MessageIcon)" trait="visible"/>'
    written = lambda other: f'<copy src="me()" trait="width"/><max src="sibling({other})" trait="width"/><mul> -1 </mul><add src="parent()" trait="width"/><div> 2 </div>'
    m["MM_Title"].set(y=2, x=m["MM_Title"].get("x").replace("<copy> 60 </copy>", written("MM_MessageText"))).paint(LIT)
    x = m["MM_MessageText"].get("x"); horbuf = '<copy src="io()" trait="_horbuf"/>'; assert horbuf in x
    m["MM_MessageText"].set(x=x.replace(horbuf, written("MM_Title"), 1).replace(" 120 ", " 60 ", 1))
    m["MM_MessageIcon"].set(x='<copy src="sibling(MM_MessageText)" trait="x"/><sub> 120 </sub>')
    title = 'src="sibling(MM_Title)"'	# without a title its line is not kept free
    m["MM_MessageText"].set(y=f'<copy {title} trait="y"/><add> <copy {title} trait="height"/><add> 15 </add><onlyif> <copy {title} trait="width"/><gt> 12 </gt> </onlyif> </add>')
    # the answers: painted words while they are short; a long one in the readouts' letters, over as many lines as it needs
    words = 'src="child(ListItemText)"'
    row = rows(m, "MM_ButtonTemplate").set(height=f'<copy {words} trait="height"/><add> 14 </add><max> 52 </max>', _VerticalSpacing=0, _short=f'<copy {words} trait="width"/><lte> 200 </lte>')
    button_row(row, '<copy src="parent()" trait="width"/>')
    row["ListItemText"].set(font=2, y=10, wrapwidth='<copy src="io()" trait="_MaxMenuWidth"/><sub> 160 </sub>', visible='<not src="parent()" trait="_short"/>')
    row.add(text("fo1_label", 44, 6, '<copy src="parent()" trait="string"/>', 8, more='<visible> <copy src="parent()" trait="_short"/> </visible> <clips> &true; </clips> <depth> 5 </depth>'))
    row["fo1_label"].paint(PAINT, (ROW_LIT, LIT))
    row["fo1_plate"].set(height='<copy src="parent()" trait="height"/><sub> 4 </sub>')
    lst = m["MM_ButtonList"]
    lst.set(y=lst.get("y").replace(" 30 ", " 38 ") + f'<max> <copy {title} trait="y"/><add {title} trait="height"/><add> 28 </add> </max>')	# a title may be all there is
    lst.set(width="<add> 80 </add><max> 240 </max>" + lst.get("width"))	# the game sets it by its own row's width, without the lamp
    wide = lambda more: f'<copy src="sibling(MM_MessageText)" trait="width"/><add> {icon} </add><max src="sibling(MM_Title)" trait="width"/><max src="parent()" trait="width"/><add> {more} </add>'
    middle = '<copy src="parent()" trait="width"/><sub src="me()" trait="width"/><div> 2 </div>'
    main.add(window("fo1_panel", middle, -48, wide(128), '<copy src="parent()" trait="height"/><add> 84 </add>', more="<depth> -6 </depth>")
        + window("fo1_glass", middle, -22, wide(72), '<copy src="sibling(MM_ButtonList)" trait="y"/><add> 26 </add>', "glass", "<depth> -3 </depth>"))
    save(m, "message_menu.xml")

def quantity():
    m = load("quantity_menu.xml")
    m["QM_Background"].set(alpha=0)
    main = m["QM_MainRect"].set(depth=10)
    m["QM_HowManyText"].at(345, 26)
    for n, x in (("Decrease", 112), ("Increase", 546)): m[f"QM_{n}Arrow"].at(x, 109, 32, 32, filename=f"{ART}\\arrow_{'minus' if x < 200 else 'plus'}.dds").set(systemcolor="&nosystemcolor;")
    m["QM_AmountChosen"].at(345, 160).set(visible="&false;")
    for n, x in (("OK", 150), ("Cancel", 390)): m[f"QM_{n}Button"].set(_x=x, _y=222, justify="&left;", width=172)
    main.add(window("fo1_panel", 40, -20, 610, 310, more="<depth> -6 </depth>") + window("fo1_glass", 90, 8, 510, 66, "glass", "<depth> -3 </depth>")
        + rect("fo1_counter", 290, 158, 110, 46, f'<image name="hole"> <filename> Interface\\Isometric\\black.dds </filename> {OWN} {SCALE} <width> 110 </width> <height> 46 </height> </image>' + text("count", 55, 9, "", 8, (255, 255, 255), "center"))
        + "".join(pic(f"plate{i}", "row_plate", x, 219, 200, 50, "<depth> -3 </depth>") for i, x in enumerate((136, 356))))
    save(m, "quantity_menu.xml")

def wait():
    m = load("sleep_wait_menu.xml")
    m["SWM_Background"].set(alpha=0)
    main = m["SWM_MainRect"].set(depth=10)
    m["SWM_HowManyText"].at(430, 30, font=2)
    m["SWM_HoursChosen"].at(430, 212, font=2); m["SWM_CurrentTime"].at(430, 246, font=2)
    m["SWM_MeterImage"].at(50, 132); m["SWM_Scrollbar"].set(_y=112)
    for n, x in (("Wait", 190), ("Cancel", 470)): m[f"SWM_{n}Button"].set(_x=x, _y=322, justify="&left;", width=194)
    main.add(window("fo1_panel", -30, -30, 920, 440, more="<depth> -6 </depth>") + window("fo1_glass", 14, 6, 832, 290, "glass", "<depth> -3 </depth>")
        + "".join(pic(f"plate{i}", "row_plate", x, 319, 220, 50, "<depth> -3 </depth>") for i, x in enumerate((178, 458))))
    save(m, "sleep_wait_menu.xml")

def textedit():
    m = load("dialog/texteditmenu.xml")
    m["TEM_Background"].set(alpha=0)
    m["textedit_prompt"].set(y=14); m["textedit_text"].set(y=62).paint(LIT)
    m["textedit_button_ok"].set(_x=290, _y=130, justify="&left;", width=152)
    m["TEM_MainRect"].set(depth=10).add(window("fo1_panel", -20, -30, 760, 240, more="<depth> -6 </depth>") + window("fo1_glass", 20, -2, 680, 110, "glass", "<depth> -3 </depth>") + pic("plate", "row_plate", 276, 127, 180, 50, "<depth> -3 </depth>"))
    save(m, "dialog/texteditmenu.xml")

# ---- choosing: a list, a card, lamps ------------------------------------------------------------------------------------
INK = (24, 18, 10)
CARD = (1160, 720)
def adjusters(row, prefix, h, lit=True):
    """Minus and plus either side of a line's number."""
    for side, x, sign in (("Left", 330, "minus"), ("Right", 446, "plus")):
        row[f"{prefix}_Template_{side}Arrow"].at(x, (h - 32) // 2, 32, 32, filename=f"{ART}\\arrow_{sign}.dds", zoom="&scale;").set(systemcolor="&nosystemcolor;")
    row[f"{prefix}_Template_ItemValue"].at(404, (h - 28) // 2)
    row["ListItemText"].at(12, (h - 28) // 2)

def on_card(m, main, title, icon, words, points=None):
    """The 1160 x 720 window's right side: a title and its rule, the words, the picture on the card."""
    main.at(f'<copy src="screen()" trait="width"/><sub> {CARD[0]} </sub><div> 2 </div>', (960 - CARD[1]) // 2, *CARD)
    main.add(pic("fo1_card", "listcard", 0, 0, *CARD, "<depth> -1 </depth>"), first=True)
    if title: title.at(608, 52, font=4, wrapwidth=500, justify="&left;").paint(INK)
    icon.at(862, 296, 236, 236, zoom="&scale;", cropx=0).paint(INK)
    if words: words.at(608, f'<copy src="{title.name}" trait="height"/><add> 62 </add><max> 104 </max>' if title else 104, wrapwidth=484).paint(INK)	# under a title of two lines too
    if points: points.at(604, 574, font=2)

def levelup():
    m = load("levelup_menu.xml")
    m["LUM_Background"].set(alpha=0)
    main = m["LUM_MainRect"]
    m["LUM_HeadlineRect"].at(0, 0); m["LUM_SelectionInfoRect"].at(0, 0)
    on_card(m, main, m["LUM_Headline_Title"], m["LUM_SelectionIcon"], m["LUM_SelectionText"], m["LUM_PointCounter"])
    if GAME == "nv": m["LUM_SelectionIcon"].at(938, 380, 156, 156)	# its perks have more to say
    m["LUM_SkillList"].at(52, 46, 488, 628, _number_of_visible_items=0, _scrollbar_pos="&right;", _item_offset=0)
    m["LUM_PerkList"].at(52, 46, 488, 628, _scrollbar_pos="&right;", _item_offset=0)
    adjusters(rows(m, "LUM_SkillTemplate").set(height=48, _VerticalSpacing=0), "LUM", 48)
    row = rows(m, "LUM_PerkTemplate").set(_VerticalSpacing=10)
    row["ListItemText"].set(x=36, y=6, wrapwidth=400)
    row["LUM_Template_ItemMarker"].at(10, 10, 16, 16, filename=f"{ART}\\led.dds", texatlas=None, zoom="&scale;").set(systemcolor="&nosystemcolor;")
    m["LUM_ButtonRect"].at(0, 0)
    for n, x in (("Reset", 604), ("Continue", 760), ("Back", 976)): m[f"LUM_{n}Button"].set(_x=x, _y=634, justify="&left;")
    save(m, "levelup_menu.xml")

def chargen():
    m = load("chargen/char_gen_menu.xml")
    m["CGM_Background"].set(alpha=0)
    main = m["CGM_MainRect"]
    m["CGM_HeadlineRect"].at(0, 0); m["CGM_SelectionInfoRect"].at(0, 0)
    on_card(m, main, m["CGM_Headline_Title"], m["CGM_SelectionIcon"], m["CGM_SelectionText"], m["CGM_PointCounter"])
    m["CGM_Headline_Title"].set(font=2)	# "ATTRIBUTES: 40/40 Points Assigned"
    m["CGM_ItemList"].at(52, 46, 488, 628, _number_of_visible_items=0, _scrollbar_pos="&right;", _item_offset=0)
    adjusters(rows(m, "CGM_AttributeTemplate").set(height=60, _VerticalSpacing=0), "CGM", 60)
    row = rows(m, "CGM_SelectItemTemplate").set(height=46, _VerticalSpacing=0)	# 13 skills
    row["ListItemText"].set(x=36, y=10); row["CGM_Template_ItemValue"].set(x=440, y=10)
    row["CGM_Template_ItemMarker"].at(10, 16, 16, 16, filename=f"{ART}\\led.dds", texatlas=None, zoom="&scale;").set(systemcolor="&nosystemcolor;")
    m["CGM_ButtonRect"].at(0, 0)
    for n, x in (("Reset", 620), ("Done", 900)): m[f"CGM_{n}Button"].set(_x=x, _y=634, justify="&left;")
    save(m, "chargen/char_gen_menu.xml")

def _mend(m, p, main, lst, compare):
    """The two repair screens: before, after and what is gained, on the card under the picture."""
    m[f"{p}_ItemIcon"].at(740, 50, 230, 230, zoom="&scale;", cropx=0).paint(INK)
    m[compare].at(612, 296, 490, 240)
    for n, x, y in (("BrokenItemHealth", 0, 0), ("BrokenItemStat", 256, 0), ("FixedItemHealth", 0, 130), ("FixedItemStat", 256, 130)):
        t = m[f"{p}_{n}"].at(x, y, 234, 40)
        for c in ("CI_TitleText", "CI_ValueText"): t[c].set(y=8); t[c].paint(INK)
        if "Health" in n:
            t[f"{p}_{n}Meter"].at(140, 12, 90, 14)
            for i in ("MeterBackground", "MeterImage"): t[i].paint(INK)
    m[f"{p}_ArrowIcon"].at(216, 48, 64, 64).paint(INK)
    for n, x in (("HealthImprovementText", 110), ("StatImprovementText", 370)): m[f"{p}_{n}"].at(x, 70).paint(INK)
    row = rows(m, f"{p}_RepairListTemplate").set(x=0, width=480, _VerticalSpacing=10)
    row["ListItemText"].set(x=36, y=6, wrapwidth=320)
    for n in ("MeterBackground", "Meter"): row[f"{p}_Template_{n}"].set(x=390, y=10).paint(GREEN)
    row[f"{p}_Template_ItemMarker"].at(10, 10, 16, 16, filename=f"{ART}\\led.dds", texatlas=None, zoom="&scale;").set(systemcolor="&nosystemcolor;")
    m[lst].at(52, 46, 488, 628, _scrollbar_pos="&right;", _item_offset=0)

def repair():
    m = load("repair_menu.xml")
    m["RM_Background"].at(0, 0, 8, 8, alpha=0)
    main = m["RM_MainRect"]
    main.at(60, 120, *CARD).set(depth=8); main.add(pic("fo1_card", "listcard", 0, 0, *CARD, "<depth> -1 </depth>"), first=True)
    m["GLOW_BRANCH"].add(rect("fo1_page", 0, 0, 1280, 960, BLACK, "<depth> 1 </depth>"))	# the figure's close-up stands still behind it
    m["RM_Headline_Title"].set(visible="&false;")
    skill = m["RM_Headline_PlayerSkillInfo"].at(604, 566, 300, 40)
    for c in ("CI_TitleText", "CI_ValueText"): skill[c].set(y=8)
    _mend(m, "RM", main, "RM_RepairList", "RM_CompareRect")
    m["RM_ChooseItemText"].at(245, 150).paint(INK)
    m["RM_ButtonRect"].at(0, 0)
    m["RM_CancelButton"].set(_x=900, _y=634, justify="&left;")
    save(m, "repair_menu.xml")

def services():
    m = load("repair_services_menu.xml")
    m["RSM_Background"].set(alpha=0)
    main = m["RSM_MainRect"]
    on_card(m, main, None, m["RSM_ItemIcon"], None)
    m["RSM_Headline_Title"].set(visible="&false;")
    m["RSM_VendorSkillLabel"].at(604, 574, justify="&left;"); m["RSM_CapsLabel"].at(1112, 574, justify="&right;")
    m["RSM_EmptyRepairListText"].at(70, 60)
    _mend(m, "RSM", main, "RSM_RepairList", "RSM_StatsDisplayRect")
    m["RSM_ErrorText"].at(245, 150).paint(INK); m["RSM_RepairCostText"].at(0, 196, font=2).paint(INK)
    m["RSM_ButtonRect"].at(0, 0)
    for n, x in (("RepairAll", 604), ("Done", 940)): m[f"RSM_{n}Button"].set(_x=x, _y=634, justify="&left;")
    save(m, "repair_services_menu.xml")

# ---- New Vegas's own: traits, crafting, a weapon's mods -----------------------------------------------------------------------
def traits():
    m = load("trait_menu.xml")
    m["LUM_Background"].set(alpha=0)
    main = m["LUM_MainRect"]
    m["LUM_HeadlineRect"].at(0, 0); m["LUM_SelectionInfoRect"].at(0, 0)
    on_card(m, main, m["LUM_Headline_Title"], m["LUM_SelectionIcon"], None, m["LUM_PointCounter"])
    m["LUM_SelectionIcon"].at(938, 380, 156, 156); m["stats_icon_badge"].at(870, 470, 48, 48).paint(INK)
    m["TM_DescriptionBox"].at(608, 100, 490, 400)	# room for the longest: its scroll bar is not needed
    m["TM_DescriptionScrollbar"].set(visible="&false;")
    m["TM_DescriptionText"].set(wrapwidth=476).paint(INK)
    m["LUM_PerkList"].at(52, 46, 488, 628, _scrollbar_pos="&right;", _item_offset=0)
    row = rows(m, "LUM_PerkTemplate").set(_VerticalSpacing=10)
    row["ListItemText"].set(x=36, y=6, wrapwidth=400)
    row["LUM_Template_ItemMarker"].at(10, 10, 16, 16, filename=f"{ART}\\led.dds", texatlas=None, zoom="&scale;").set(systemcolor="&nosystemcolor;")
    m["LUM_ButtonRect"].at(0, 0)
    for n, x in (("Reset", 620), ("Continue", 900)): m[f"LUM_{n}Button"].set(_x=x, _y=634, justify="&left;")
    save(m, "trait_menu.xml")

def recipe():
    m = load("recipe_menu.xml")
    m["RM_Background"].set(alpha=0)
    on_card(m, m["RM_MainRect"], None, m["RM_ItemIcon"], None)
    X, Y = (f'<copy src="RM_MainRect" trait="{t}"/>' for t in "xy")
    for n in ("RM_ItemsRect", "RM_ContainerRect", "RM_ButtonRect"): m[n].at(X, Y).set(depth=6)
    m["RM_MainRect"].set(locus="&true;")	# the card goes with it
    m["RM_ItemIcon"].at(X + "<add> 862 </add>", Y + "<add> 296 </add>").set(depth=6)
    # the recipes on the glass, and under them what the one pointed at takes
    kinds(m, "RM_Items", 60, 52, 472)
    row = rows(m, "RM_list_template").set(x=0, width=470, _VerticalSpacing=8)
    row["ListItemText"].set(x=36, y=4, wrapwidth=350)
    row["RM_list_template_ItemValue"].at(456, 4, justify="&right;")
    row["RM_list_template_ItemMarker"].at(10, 9, 16, 16, filename=f"{ART}\\led.dds", texatlas=None, zoom="&scale;").set(systemcolor="&nosystemcolor;")
    m["RM_Items_InventoryList"].at(52, 92, 488, 356, _scrollbar_pos="&right;", _item_offset=0)
    for t in m.walk():
        if t.name == "RM_Items_IngredientList":
            if t.tag == "text": t.at(296, 464, font=4, justify="&center;").paint(LIT)
            else: t.at(52, 502, 488, 172, _scrollbar_pos="&right;", _item_offset=0)
    m["RM_ItemsRect"].add(f'<image name="fo1_rule"> <filename> Interface\\Isometric\\white.dds </filename> {rgb(GREEN)} {SCALE} <x> 72 </x> <y> 456 </y> <width> 448 </width> <height> 2 </height> </image>'.replace("\\\\", "\\"))
    # on the card: where it is made, by whom, and what comes of it
    for n, y, font in (("RM_ContainerTitle", 52, 4), ("RM_MadeAtVariable", 86, 2), ("RM_SkillRequirementHeader", 134, 4), ("RM_SkillRequirement", 168, 2)):
        m[n].at(608, y, font=font, justify="&left;", wrapwidth=484).paint(INK)
    info = m["RM_ItemData"].at(X + "<add> 608 </add>", Y + "<add> 330 </add>").set(depth=6)
    readout(info, 230)
    for t in info.walk():
        if t.tag == "text" or t.name in ("MeterBackground", "MeterImage"): t.paint(INK)
    for n, x in (("X", 604), ("B", 940)): m[f"RM_Button{n}"].set(_x=x, _y=634, justify="&left;")
    save(m, "recipe_menu.xml")

def item_mod():
    m = load("item_mod_menu.xml")
    m["WMM_Background"].at(0, 0, 8, 8, alpha=0)
    main = m["IMM_MainRect"]
    main.at(60, 120, *CARD).set(depth=8); main.add(pic("fo1_card", "listcard", 0, 0, *CARD, "<depth> -1 </depth>"), first=True)
    m["GLOW_BRANCH"].add(rect("fo1_page", 0, 0, 1280, 960, BLACK, "<depth> 1 </depth>"))	# the figure's close-up stands still behind it
    m["IMM_HeadlineRect"].at(0, 0); m["IMM_Headline_Title"].set(visible="&false;")
    m["IMM_ItemName"].set(_x=604, _y=566, x=594, y=566, justify="&left;")
    m["IMM_ItemName"]["button_text"].paint(LIT)
    m["IMM_ItemIcon"].at(740, 50, 200, 200, zoom="&scale;", cropx=0).paint(INK)
    m["IMM_ModDesc"].at(612, 256, wrapwidth=476).paint(INK)
    m["IMM_CompareRect"].at(612, 376, 490, 160)
    for n, x, y in (("IMM_ItemHealth", 0, 0), ("IMM_ItemStat", 256, 0), ("IMM_ModItemHealth", 0, 110), ("IM_ModItemStat", 256, 110)):
        t = m[n].at(x, y, 234, 40)
        for c in ("CI_TitleText", "CI_ValueText"): t[c].set(y=8); t[c].paint(INK)
        if "Health" in n:
            t[f"{n}Meter"].at(140, 12, 90, 14)
            for i in ("MeterBackground", "MeterImage"): t[i].paint(INK)
    m["IMM_ArrowIcon"].at(216, 42, 60, 60).paint(INK)
    for n, x in (("HealthImprovementText", 110), ("StatImprovementText", 370)): m[f"IMM_{n}"].at(x, 58).paint(INK)
    m["IMM_ChooseItemText"].at(245, 120).paint(INK)
    m["IMM_ItemModList"].at(52, 46, 488, 628, _scrollbar_pos="&right;", _item_offset=0)
    row = rows(m, "IMM_ItemModListTemplate").set(x=0, width=480, _VerticalSpacing=10)
    row["ListItemText"].set(x=36, y=6, wrapwidth=420)
    row["IMM_Template_ItemMarker"].at(10, 10, 16, 16, filename=f"{ART}\\led.dds", texatlas=None, zoom="&scale;").set(systemcolor="&nosystemcolor;")
    m["IMM_ButtonRect"].at(0, 0)
    for n, x in (("ItemMod", 604), ("Cancel", 940)): m[f"IMM_{n}Button"].set(_x=x, _y=634, justify="&left;")
    save(m, "item_mod_menu.xml")

# ---- locks -----------------------------------------------------------------------------------------------------------------
def lockpick():
    m = load("lockpick_menu.xml")
    info = m["LPM_InfoRect"].at(60, '<copy src="parent()" trait="height"/><sub> 200 </sub>', 420, 170)
    for n in ("LPM_TopFadeLine", "LPM_LeftBorder", "LPM_BottomBorder", "LPM_RightFadeLine"): info[n].set(alpha=0)
    for i, n in enumerate(("Skill", "PickCount", "Level")):
        t = info[f"LPM_{n}Display"].at(28, 26 + 40 * i, 364)
        for c in t.tiles: c.set(font=2)
    info.add(window("fo1_panel", -26, -30, 472, 226, more="<depth> -6 </depth>") + window("fo1_glass", 4, 4, 412, 158, "glass", "<depth> -3 </depth>"), first=True)
    b = m["LPM_ButtonRect"].at('<copy src="parent()" trait="width"/><sub> 420 </sub>', '<copy src="parent()" trait="height"/><sub> 190 </sub>')
    m["LPM_ForceLockButton"].set(_x=14, _y=9, justify="&left;", width=320); m["LPM_ExitButton"].set(_x=14, _y=73, justify="&left;", width=320)
    b.add(window("fo1_panel", -36, -30, 420, 206, more="<depth> -8 </depth>") + "".join(pic(f"plate{i}", "row_plate", 0, 8 + i * 64, 348, 50, "<depth> -4 </depth>") for i in (0, 1)), first=True)
    save(m, "lockpick_menu.xml")

# ---- the main menu, the pause menu, settings, saves ----------------------------------------------------------------------------
def start():
    m = load("options/start_menu.xml")
    main = m["main_container"]
    main.set(width=316 if GAME == "fo3" else 440);	# "Downloadable Content"
    m["settings_container"].set(width=300, x='<copy src="sibling(main_container)" trait="x"/><sub src="me()" trait="width"/><sub> 58 </sub>',
        visible='<copy src="me()" trait="_alpha"/><gt> 0 </gt><and><not src="sibling(options_container)" trait="visible"/></and>')
    # one panel at a time beside the menu: what a setting opens takes the settings' place (BACK returns)
    m["options_container"].set(x='<copy src="sibling(main_container)" trait="x"/><sub src="me()" trait="width"/><sub> 78 </sub>')
    main.set(x='<copy src="parent()" trait="width"/><sub src="me()" trait="width"/><sub> 90 </sub>')
    m["StartMenu"].set(_item_height=56)
    m["pause_background"].set(visible="&false;")	# the game's own old television in front of the world
    fade = lambda t: f'<copy src="sibling({t})" trait="_alpha"/>'
    around = lambda n, t, l, top, r, b: window(n, f'<copy src="sibling({t})" trait="x"/><sub> {l} </sub>', f'<copy src="sibling({t})" trait="y"/><sub> {top} </sub>', f'<copy src="sibling({t})" trait="width"/><add> {l + r} </add>',
        f'<copy src="sibling({t})" trait="height"/><add> {top} </add><add> {b} </add>'.replace("</sub><sub>", "</add><add>"), more=f'<visible> <copy src="sibling({t})" trait="visible"/> </visible> <depth> 1 </depth>')
    branch = m["NOGLOW_BRANCH"]
    row = next(t for t in m.walk() if t.tag == "template" and t.name == "lb_item_template").tiles[0]
    row.set(_lit='<copy src="me()" trait="y"/><eq src="parent()" trait="_highlight_y"/>')
    alpha = row["ListItemText"].get("alpha")
    button_row(row, '<copy src="parent()" trait="width"/>')
    row["ListItemText"].set(brightness=255)
    row["fo1_plate"].set(alpha=alpha); row["fo1_lamp"].set(alpha=alpha)
    row["lb_item_button_text"].set(font=2, y=11)
    for t in ("lb_meter_template", "lb_toggle_template"):
        r = next(x for x in m.walk() if x.tag == "template" and x.name == t).tiles[0]
        r.set(_lit='<copy src="me()" trait="y"/><eq src="parent()" trait="_highlight_y"/>')
        r["ListItemText"].set(font=2); r["ListItemText"].paint(GREEN, (ROW_LIT, LIT))
        for side in ("left", "right"):
            r[f"{'lb_meter' if 'meter' in t else 'lb_toggle'}_{side}"].set(filename=f"{ART}\\arrow_{side}.dds", zoom="&scale;", width=26, height=26).set(systemcolor="&nosystemcolor;")
    value = next(x for x in m.walk() if x.name == "lb_toggle_value")
    value.set(_y=8); value["fo1_lamp"].set(visible="&false;"); value["button_text"].set(font=2, x='<copy src="parent()" trait="width"/><div> 2 </div>', justify="&center;")
    for t, names in (("lb_saveload_template", ("lb_saveload_prefix", "lb_saveload_location")), ("lb_newsave_template", ("ListItemText",))):
        r = next(x for x in m.walk() if x.tag == "template" and x.name == t).tiles[0]
        r.set(_lit='<copy src="me()" trait="y"/><eq src="parent()" trait="_highlight_y"/>')
        for n in names: r[n].set(font=2); r[n].paint(GREEN, (ROW_LIT, LIT))
    m["lb_saveload_location"].set(x=124)
    m["saveload_container"].set(x='<copy src="sibling(main_container)" trait="x"/><sub src="me()" trait="width"/><sub> 78 </sub>')
    m["container_background"].set(alpha=0)
    for n in ("saveload_playername", "saveload_playerlevel", "saveload_playtime"): m[n].set(font=2, depth=7)
    m["saveload_screenshot"].set(depth=7)
    m["confirm_container"].set(depth=16)
    # quitting's question over its answers, in a box of its own (the plugin gives the answers their width and place)
    lines = '<copy src="confirm_question" trait="height"/><sub> 28 </sub><max> 0 </max>'	# New Vegas asks in two lines: the box grows upwards
    for n, y in (("confirm_warning", -98), ("confirm_question", -60)): m[n].set(font=2, x=-184, y=f'<copy> {y} </copy><sub> {lines} </sub>', justify="&left;")
    more = 60 if GAME == "nv" else 24	# the save's picture; in New Vegas the version's line over it
    branch.add(around("fo1_confirm", "confirm_container", 242, f"152 </sub><sub> {lines}", 242, 26).replace("<depth> 1 </depth>", "<depth> 10 </depth>")
        + window("fo1_confirm_glass", '<copy src="sibling(confirm_container)" trait="x"/><sub> 208 </sub>', f'<copy src="sibling(confirm_container)" trait="y"/><sub> 118 </sub><sub> {lines} </sub>', 676, f'<copy> 106 </copy><add> {lines} </add>', "glass", '<visible> <copy src="sibling(confirm_container)" trait="visible"/> </visible> <depth> 13 </depth>')
        + around("fo1_main", "main_container", 28, 28, 28, 28) + around("fo1_settings", "settings_container", 28, 28, 28, 28)
        + around("fo1_options", "options_container", 50, 60, 50, 50) + around("fo1_options_glass", "options_container", 16, 24, 16, 16).replace("panel.dds", "glass.dds").replace("1000", "920").replace("760", "680").replace("<depth> 1 </depth>", "<depth> 2 </depth>")
        + around("fo1_saves", "saveload_container", 50, 440 + more, 50, 40) + around("fo1_saves_glass", "saveload_container", 16, 406 + more, 16, 10).replace("panel.dds", "glass.dds").replace("1000", "920").replace("760", "680").replace("<depth> 1 </depth>", "<depth> 2 </depth>"))
    save(m, "options/start_menu.xml")

# ---- help -----------------------------------------------------------------------------------------------------------------------
def tutorial():
    m = load("tutorial_menu.xml")
    back = m["TM_Background"].at(None, None, 1000, 760, filename=f"{ART}\\panel.dds", brightness=255, alpha=255).set(systemcolor="&nosystemcolor;")
    m["TM_title"].paint(LIT); m["TM_VDSG_text"].paint(PAINT)
    for n, y in (("next", 150), ("prev", 200), ("close", 570)): m[f"TM_{n}_button"].set(justify="&left;", _x=782, _y=y)
    m["TM_scrollbar"].set(_x=64); m["TM_text"].set(wrapwidth='<copy src="parent()" trait="width"/><sub> 24 </sub>')	# our letters run a little over the game's measure
    m["TM_depth_rect"].add(window("fo1_glass", 40, 60, 730, 560, "glass", "<depth> -1 </depth>"), first=True)
    back.set(depth=10); m["NOGLOW_BRANCH"].add(rect("fo1_page", MIDDLE, 0, 1280, 960, BLACK, "<depth> 1 </depth>"))	# the frame behind it stands still: over the items page it was the figure's close-up
    save(m, "tutorial_menu.xml")

# ---- loading ---------------------------------------------------------------------------------------------------------------------
def loading():
    m = load("loading_menu.xml")
    m["loading_world_image"].paint((255, 255, 255))
    if GAME == "nv": return save(m, "loading_menu.xml")	# its other parts are placed by the game
    right = '<copy src="screen()" trait="width"/><sub> 78 </sub>'
    for i, n in enumerate(("currobj", "stat1", "stat2", "stat3", "levelprog")): m[f"loading_{n}_rect"].at(right, 66 + 92 * i)
    for t in m.walk():
        if t.tag == "text" and (t.get("font") or "").strip() == "7": t.set(font=2)
    for n in ("currobj_label", "stat1_label", "stat2_label", "stat3_label", "levelprog_label"): m[f"loading_{n}"].paint(LIT)
    for n in ("currobj_text", "stat1_val", "stat2_val", "stat3_val"): m[f"loading_{n}"].set(y=30)
    m["loading_currobj_text"].set(wrapwidth=410)
    m["loading_plateno_rect"].at(76, 60)
    m["loading_pinwheel"].set(_y_offset=-106)	# clear of the bar
    m["loading_info_rect"].at(100, 796); m["loading_info_text"].set(y=0, wrapwidth=800)
    # each on its glass, there while there is something on it
    there = lambda t: f'<visible> <copy src="{t}" trait="visible"/><and><copy src="{t}" trait="width"/><gt> 1 </gt></and> </visible>'
    def board(name, x, y, w, h, shown):
        return rect(name, x, y, w, h, window("back", 0, 0, w, h) + window("front", 30, 28, w - 60, h - 56, "glass", "<depth> 1 </depth>"), "<depth> 2 </depth>" + shown)
    m["NOGLOW_BRANCH"].add(board("fo1_facts", right + "<sub> 444 </sub>", 16, 520, 540, there("loading_stat1_val")) + board("fo1_tip", 40, 744, 920, 190, there("loading_info_text")))
    save(m, "loading_menu.xml")

def caravan():
    """New Vegas's card game is played on a table of boards, money and cards: its words lie on plates and glass, to be read."""
    shown = '<visible> <copy src="parent()" trait="visible"/> </visible>'
    board = lambda name, x, y, w, h: window(name, x, y, w, h, more=f"<depth> -6 </depth> {shown}")
    pane = lambda name, x, y, w, h: window(name, x, y, w, h, "glass", f"<depth> -3 </depth> {shown}")
    right = lambda n: f'<copy src="parent()" trait="width"/><sub> {n} </sub>'
    m = load("caravan_menu.xml")	# with its four pages in it
    for n in ("CBM_TopFadeLine", "CBM_LeftBorder", "CBM_BottomBorder", "CBM_RightFadeLine"): m[n].set(alpha=0)
    m["CBM_InfoRect"].add(board("fo1_board", -16, 2, 526, 188) + pane("fo1_pane", -2, 16, 498, 160))
    m["CBM_ButtonRect"].add(board("fo1_buttons", -276, -20, 298, 214))
    m["CDM_InfoRect"].add("".join(pic(f"fo1_plate{i}", "row_plate", -18, y, 456, 52, f"<depth> -3 </depth> {shown}") for i, y in enumerate((-72, 55))))
    for n in ("CaravanDeck", "AllCards", "Add", "Remove", "Play"):
        m[f"CDM_{n}Button"].add(pic("fo1_plate", "row_plate", -12, -5, '<copy src="parent()" trait="width"/><add> 24 </add>', '<copy src="parent()" trait="height"/><add> 10 </add>', f"<depth> -3 </depth> {shown}"))
    # the game writes these two pages' words itself: the plates are where it puts them
    m["CDG_MainRect"].add(board("fo1_board", right(464), -14, 460, 168) + pane("fo1_pane", right(450), 0, 432, 140) + board("fo1_buttons", right(344), 672, 322, 214))
    m["CRM_MainRect"].add(board("fo1_board", 158, 172, 760, 344) + pane("fo1_pane", 174, 188, 728, 312))
    save(m, "caravan_menu.xml")

# ---- the rest keep the game's layout, in Fallout 1's colours and letters ---------------------------------------------------------
def faces():
    """The gene projector: the game's machine as it is, drawn on its own screen; its buttons and slider as ours."""
    m = load("chargen/race_sex_menu.xml")
    for n in ("back", "next"): m[f"RSM_{n}_button"].set(alpha=0)	# the game lights the whole box
    m["RSM_slider_bar"].set(alpha=255)
    for n in ("SAL", "SAR", "SM"): m[f"RSM_{n}_text"].set(font=5)
    for n in ("RSM_list_item", "RSM_slider_option"):	# the line under the pointer lights up, without the game's box
        m[n].set(alpha=0, x=22, width=308)	# clear of the rounded edge of the glass
        for t in m[n].walk():
            if t.tag == "text": t.paint(GREEN, ('<copy src="parent()" trait="mouseover"/>', LIT))
    save(m, "chargen/race_sex_menu.xml")

def _plain(name):
    def make():
        m = load(name)
        save(m, name)
    return make
plain = [_plain(n) for n in (*(("black_jack_menu.xml", "companion_wheel_menu.xml",
    "reputation_menu.xml", "roulette_menu.xml", "slot_machine_menu.xml", "trait_select_menu.xml") if GAME == "nv" else ()), "options/credits_menu.xml", "generic/quest_added.xml", "generic/skill_perk.xml", "book_menu.xml", "select_menu.xml")]

def check():
    """Every tile and template the game's code can look for is still there with its id, and every picture named exists."""
    ids = lambda top: {(t.tag == "template", t.name.lower(), re.sub(r"\s", "", t.get("id") or "")) for t in top.walk() if t.name or t.get("id")}
    wrong, used = [], set()
    pictures = os.path.join(ROOT, "menus_build_fo1", "textures")
    for folder, _, files in os.walk(OUT):
        for f in files:
            name = os.path.relpath(os.path.join(folder, f), OUT).replace(os.sep, "/")
            with open(os.path.join(folder, f), encoding="cp1252") as h: text = h.read()
            new = Tile("top"); new.body = parse(text)
            source = os.path.join(HUD if name == "main/hud_main_menu.xml" else SRC, name)
            if os.path.exists(source):
                old = Tile("top")
                with open(source, encoding="cp1252") as h: old.body = parse(h.read())
                wrong += [f"{name}: {what} is gone" for what in sorted(ids(old) - ids(new))]
                # the game finds many of its tiles by name alone: one of ours called "face" was taken for the hurt head's
                count = lambda top: collections.Counter(t.name.lower() for t in top.walk() if t.name)
                if name == "main/hud_main_menu.xml":	# (its source here has the mod's own bars in it)
                    old = Tile("top")
                    with open(os.path.join(SRC, name), encoding="cp1252") as h: old.body = parse(h.read())
                before, after = count(old), count(new)
                wrong += [f"{name}: {n} is a name of the game's" for n in before if after[n] > before[n]]
            # the game takes a bare number before an operator for 0: it has to be <copy> 20 </copy><add> ...
            wrong += [f"{name}: a number before an operator: {bare}" for bare in re.findall(r">\s*-?[\d.]+\s*<(?:copy|add|sub|mul|mult|div|min|max|onlyif)\b[^>]*>", text)]
            used |= {p.lower() for p in re.findall(r"Interface\\Isometric\\Fo1\\\w+\.dds", text)}
    wrong += [f"no picture {p}" for p in sorted(used) if not os.path.exists(os.path.join(pictures, p))]
    if wrong: sys.exit("\n".join(wrong))
    print(f"checked: the game's ids are all there, {len(used)} pictures found")

if __name__ == "__main__":
    import shutil
    shutil.rmtree(OUT, ignore_errors=True)
    done = [hud, inventory, pip_tabs, stats, data, dialog, container, barter, message, quantity, wait, levelup, chargen, repair, services, lockpick, start, tutorial, textedit, faces, loading, *([traits, recipe, item_mod, caravan] if GAME == "nv" else []), *plain]
    for make in done: make()
    print(f"{len(done)} menu(s) written to {OUT}")
    check()
