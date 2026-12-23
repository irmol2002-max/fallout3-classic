"""The full Fallout 1 interface's fonts, in the game's own format: a chunky seven-pixel terminal lettering in
the manner of Fallout 1's, drawn pixel by pixel below (nothing taken from any game's font), one file per font
slot of the game, and for slot 8 the painted label letters with the counters' white digits on black wheels.
usage: python fo1_font.py      (writes menus_build_fo1/textures/fonts/fo1_<slot>.fnt and .tex)

A .fnt file: float line height, two ints (1, 1), the texture's name in 284 bytes, then 256 glyphs of 14
floats: one unused, four texture corners (x, y each: upper left, upper right, lower left, lower right), width,
height, space before, space after, and how far the glyph's top is above the baseline. All in interface units;
the texture may be finer than that. A .tex file: width and height as ints, then RGBA rows. In slot 5, the
terminals' font, every letter takes the 17 units the game's own takes: the hacking screen counts on its columns.
"""
import math, os, struct, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFilter
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))	# python -I leaves this folder off the path
from fo1_art import ROOT, font

OUT = os.path.join(ROOT, "menus_build_fo1", "textures", "fonts")

# Rows from the capitals' top down, "/" between them; seven to the baseline, up to two below it.
G = {
 "A": " #####/##  ##/##  ##/######/##  ##/##  ##/##  ##", "B": "##### /##  ##/##  ##/##### /##  ##/##  ##/##### ",
 "C": "######/##    /##    /##    /##    /##    /######", "D": "##### /##  ##/##  ##/##  ##/##  ##/##  ##/##### ",
 "E": "######/##    /##    /####  /##    /##    /######", "F": "######/##    /##    /####  /##    /##    /##    ",
 "G": "######/##    /##    /## ###/##  ##/##  ##/######", "H": "##  ##/##  ##/##  ##/######/##  ##/##  ##/##  ##",
 "I": "##/##/##/##/##/##/##", "J": "    ##/    ##/    ##/    ##/    ##/##  ##/######",
 "K": "##  ##/##  ##/## ## /####  /## ## /##  ##/##  ##", "L": "##   /##   /##   /##   /##   /##   /#####",
 "M": "########/## ## ##/## ## ##/## ## ##/##    ##/##    ##/##    ##", "N": "##   ##/###  ##/#### ##/## ####/##  ###/##   ##/##   ##",
 "O": "######/##  ##/##  ##/##  ##/##  ##/##  ##/######", "P": "######/##  ##/##  ##/######/##    /##    /##    ",
 "Q": "######/##  ##/##  ##/##  ##/##  ##/## ## /###  #", "R": "######/##  ##/##  ##/##### /##  ##/##  ##/##  ##",
 "S": "######/##    /##    /######/    ##/    ##/######", "T": "######/  ##  /  ##  /  ##  /  ##  /  ##  /  ##  ",
 "U": "##  ##/##  ##/##  ##/##  ##/##  ##/##  ##/######", "V": "##  ##/##  ##/##  ##/##  ##/##  ##/ #### /  ##  ",
 "W": "##    ##/##    ##/##    ##/## ## ##/## ## ##/## ## ##/########", "X": "##  ##/##  ##/ #### /  ##  / #### /##  ##/##  ##",
 "Y": "##  ##/##  ##/##  ##/ #### /  ##  /  ##  /  ##  ", "Z": "######/    ##/   ## /  ##  / ##   /##    /######",
 "a": "//######/    ##/######/##  ##/######", "b": "##    /##    /######/##  ##/##  ##/##  ##/######",
 "c": "//#####/##   /##   /##   /#####", "d": "    ##/    ##/######/##  ##/##  ##/##  ##/######",
 "e": "//######/##  ##/######/##    /######", "f": " ####/ ##  /#### / ##  / ##  / ##  / ##  ",
 "g": "//######/##  ##/##  ##/##  ##/######/    ##/ #####", "h": "##    /##    /######/##  ##/##  ##/##  ##/##  ##",
 "i": "##//##/##/##/##/##", "\u0131": "//##/##/##/##/##", "j": " ##// ##/ ##/ ##/ ##/ ##/ ##/###", "k": "##    /##    /##  ##/## ## /####  /## ## /##  ##",
 "l": "##/##/##/##/##/##/##", "m": "//########/## ## ##/## ## ##/## ## ##/## ## ##", "n": "//######/##  ##/##  ##/##  ##/##  ##",
 "o": "//######/##  ##/##  ##/##  ##/######", "p": "//######/##  ##/##  ##/##  ##/######/##    /##    ",
 "q": "//######/##  ##/##  ##/##  ##/######/    ##/    ##", "r": "//#####/##   /##   /##   /##   ",
 "s": "//######/##    /######/    ##/######", "t": " ##  / ##  /#####/ ##  / ##  / ##  / ####", "u": "//##  ##/##  ##/##  ##/##  ##/######",
 "v": "//##  ##/##  ##/##  ##/ #### /  ##  ", "w": "//## ## ##/## ## ##/## ## ##/## ## ##/########", "x": "//##  ##/ #### /  ##  / #### /##  ##",
 "y": "//##  ##/##  ##/##  ##/##  ##/######/    ##/ #####", "z": "//######/   ## /  ##  / ##   /######",
 "0": "######/##  ##/## ###/######/### ##/##  ##/######", "1": " ## /### / ## / ## / ## / ## /####", "2": "######/    ##/    ##/######/##    /##    /######",
 "3": "######/    ##/    ##/ #####/    ##/    ##/######", "4": "##  ##/##  ##/##  ##/######/    ##/    ##/    ##", "5": "######/##    /##    /######/    ##/    ##/######",
 "6": "######/##    /##    /######/##  ##/##  ##/######", "7": "######/    ##/    ##/   ## /  ##  /  ##  /  ##  ", "8": "######/##  ##/##  ##/######/##  ##/##  ##/######",
 "9": "######/##  ##/##  ##/######/    ##/    ##/######",
 " ": "", ".": "/////##/##", ",": "/////##/##/# ", ":": "//##/##//##/##", ";": "//##/##//##/##/# ", "!": "##/##/##/##/##//##", "?": "######/    ##/    ##/  ####/  ##  //  ##  ",
 "'": "##/##/# ", '"': "## ##/## ##/#  # ", "-": "///#####", "_": "///////######", "+": "//  ##  /  ##  /######/  ##  /  ##  ", "=": "//#####//#####", "*": "/# ## #/ #### /######/ #### /# ## #",
 "/": "    ##/    ##/   ## /  ##  / ##   /##    /##    ", "\\": "##    /##    / ##   /  ##  /   ## /    ##/    ##", "|": "##/##/##/##/##/##/##/##", "%": "##   ##/##  ## /   ##  /  ##   / ##    /##  ## /#   ## ",
 "(": " ##/## /## /## /## /## / ##", ")": "## / ##/ ##/ ##/ ##/ ##/## ", "[": "####/##  /##  /##  /##  /##  /####", "]": "####/  ##/  ##/  ##/  ##/  ##/####", "{": "  ###/ ##  / ##  /##   / ##  / ##  /  ###", "}": "###  /  ## /  ## /   ##/  ## /  ## /###  ",
 "<": "/   ##/  ## / ##  /  ## /   ##", ">": "/##   / ##  /  ## / ##  /##   ", "#": "/ ## ## /########/ ## ## /########/ ## ## ", "$": "  ##  /######/##    /######/    ##/######/  ##  ", "&": " ####  /##     / ##    /#### ##/##  ## /##  ## /#### ##",
 "@": "########/##    ##/## ## ##/## #####/##      /##      /########", "^": "  ##  / #### /##  ##", "`": "## / ##", "~": "///### ##/## ###",
 "\x95": "/// ## /####/####/ ## ", "\xb0": "####/#  #/####", "\xa9": "########/##    ##/## #####/## ##  #/## #####/##    ##/########", "\xb7": "///##/##", "\xbf": "  ##  //  ##  /####  /##    /##    /######", "\xa1": "##//##/##/##/##/##",
 "\x99": "### # #/ #  ###/ #  # #", "\xb1": "/  ##  /######/  ##  //######", "\xdf": "######/##  ##/##  ##/## ## /##  ##/##  ##/## ###",
}
for new, old in {"\x91": "'", "\x92": "'", "\x93": '"', "\x94": '"', "\x96": "-", "\x97": "-", "\xad": "-", "\xb4": "'", "\xa0": " "}.items(): G[new] = G[old]
G["\x97"] = "///########"; G["\x85"] = "/////## ## ##/## ## ##"
# Letters with accents: the plain letter with the mark over it (capitals: above their top).
MARKS = {"`": "## / ##", "'": " ##/## ", "^": " ## /#  #", "~": " ## #/# ## ", ":": "## ##", "o": " ## / ## "}
for chars, base in (("\xc0\xc1\xc2\xc3\xc4\xc5", "A"), ("\xe0\xe1\xe2\xe3\xe4\xe5", "a"), ("\xd2\xd3\xd4\xd5\xd6", "O"), ("\xf2\xf3\xf4\xf5\xf6", "o")):
    for c, m in zip(chars, "`'^~:o"): G[c] = (base, m)
for chars, base in (("\xc8\xc9\xca\xcb", "E"), ("\xe8\xe9\xea\xeb", "e"), ("\xcc\xcd\xce\xcf", "I"), ("\xec\xed\xee\xef", "\u0131"), ("\xd9\xda\xdb\xdc", "U"), ("\xf9\xfa\xfb\xfc", "u")):
    for c, m in zip(chars, "`'^:"): G[c] = (base, m)
G["\xd1"], G["\xf1"] = ("N", "~"), ("n", "~")
G["\xc7"], G["\xe7"] = G["C"] + "/  ## ", G["c"] + "/  ## "
# The rest of the Western letters and signs (code page 1252), by their Unicode names; the game's own fonts leave most of these out.
MARKS["v"] = "#  #/ ## "
G.update({c: (b, m) for c, b, m in (("\xdd", "Y", "'"), ("\xfd", "y", "'"), ("\xff", "y", ":"), ("\u0178", "Y", ":"), ("\u0160", "S", "v"), ("\u0161", "s", "v"), ("\u017d", "Z", "v"), ("\u017e", "z", "v"))})
G.update({
 "\xc6": " #########/##  ##    /##  ##    /########  /##  ##    /##  ##    /##  ######", "\xe6": "//##########/    ##  ##/##########/##  ##    /##########",
 "\u0152": "##########/##  ##    /##  ##    /##  ####  /##  ##    /##  ##    /##########", "\u0153": "//##########/##  ##  ##/##  ######/##  ##    /##########",
 "\xd8": G["0"], "\xf8": "//######/## ###/######/### ##/######", "\xd0": " #####  / ##  ## / ##  ## /#### ## / ##  ## / ##  ## / #####  ", "\xf0": " ## ##/  ### / ## ## /######/##  ##/##  ##/######",
 "\xde": "##    /######/##  ##/##  ##/######/##    /##    ", "\xfe": "##    /##    /######/##  ##/##  ##/##  ##/######/##    /##    ",
 "\u20ac": " #####/##    /##### /##    /##### /##    / #####", "\xa3": "  ####/ ##   / ##   /#####  / ##   / ##   /######", "\xa5": "##  ##/##  ##/ #### /######/  ##  /######/  ##  ", "\xa2": "  ##  /######/##    /##    /##    /######/  ##  ",
 "\xa4": "/#    #/ #### / #  # / #  # / #### /#    #", "\u0192": "  ####/  ##  /###### /  ##  /  ##  /  ##  /###   ", "\xa7": " #####/##    / #### /##  ##/ #### /    ##/##### ", "\xb6": " #######/#### ##/#### ##/ ### ##/   # ##/   # ##/   # ##",
 "\xab": "//  ## ##/ ## ## /## ##  / ## ## /  ## ##", "\xbb": "//## ##  / ## ## /  ## ##/ ## ## /## ##  ", "\u2039": "//  ##/ ## /##  / ## /  ##", "\u203a": "//##  / ## /  ##/ ## /##  ",
 "\u201a": G[","], "\u201e": "/////## ##/## ##/#  # ", "\u2020": "  ##  /  ##  /######/  ##  /  ##  /  ##  /  ##  ", "\u2021": "  ##  /  ##  /######/  ##  /######/  ##  /  ##  ",
 "\u02c6": G["^"], "\u02dc": " ## #/# ## ", "\xa8": "## ##", "\xaf": "######", "\xb8": "//////  ##/ ## ", "\xa6": "##/##/##//##/##/##", "\xac": "///######/    ##", "\xd7": "//##  ##/ #### /  ##  / #### /##  ##", "\xf7": "//  ##  //######//  ##  ",
 "\xaa": " ###/#  #/ ###//####", "\xba": "####/#  #/####//####", "\xb9": "## / # / # /###", "\xb2": "###/  #/ # /###", "\xb3": "###/ ##/  #/###", "\xb5": "//##  ##/##  ##/##  ##/##  ##/######/##    /##    ",
 "\xbc": "##    # / #   #  / #  #   /### # # /  #  ###/ #     #", "\xbd": "##    # / #   #  / #  #   /### # ##/  #    #/ #    ##", "\xbe": "###   # / ##  #  /  # #   /### # # /  #  ###/ #     #",
 "\u2030": "##   ##      /##  ##       /   ##        /  ##         / ##    ## ## /##  ## ## ##/#   ## ## ##", "\xae": "##########/##      ##/## ####  ##/## ##  # ##/## ####  ##/## ##  # ##/##########",
})
BOX = "######/#    #/#    #/#    #/#    #/#    #/######"	# a code with no letter: seen, not a gap in the word

UP, DOWN = 3, 3	# rows kept above the capitals (accents) and below the baseline
BELOW = 0.39	# how far every letter's picture reaches under the baseline, in lines: the game puts a text's first baseline twice that under its y (measured with three fonts)

def pixels(c):
    """A character's rows of booleans, UP + 7 + DOWN high."""
    g = G.get(c, "")
    mark = None
    if isinstance(g, tuple): g, mark = G[g[0]], MARKS[g[1]]
    rows = g.split("/")
    w = max(map(len, rows)) if g else 0
    if mark: w = max(w, max(map(len, mark.split("/"))))
    a = np.zeros((UP + 7 + DOWN, w), bool)
    for y, r in enumerate(rows):
        for x, ch in enumerate(r): a[UP + y, x] = ch == "#"
    if mark:
        m = mark.split("/"); top = UP + next(i for i, r in enumerate(rows) if r) - 1 - len(m)
        for y, r in enumerate(m):
            for x, ch in enumerate(r): a[max(0, top + y), (w - len(r)) // 2 + x] |= ch == "#"
    return a

def write(slot, glyphs, line, density, W=1024, wide=None):
    """glyphs: 256 of (RGBA picture or None, before, after, top above the baseline); sizes in texels, density = texels a unit (wide: across, if not the same).
    The game keeps every sheet uncompressed and more than once: at 33 MB of sheets New Vegas ran out of addresses (2026-12-22)."""
    glyphs = [list(g) for g in glyphs]; tops = [0] * 256; at = {}
    for i, g in enumerate(glyphs):	# without the empty rows over and under it; one letter (_) keeps those under it, for BELOW
        if g[0]: box = g[0].getbbox() or (0, 0, 1, 1); tops[i] = box[1]; g[0] = g[0].crop((0, box[1], g[0].width, g[0].height if i == 95 else box[3]))
    pictures = {(g[0].size, g[0].tobytes()): g[0] for g in glyphs if g[0]}	# each once: a label's small letters are its capitals
    x = y = 4; row = 0	# the sheet's corner stays empty: the game draws a space with it
    for key, picture in sorted(pictures.items(), key=lambda p: -p[1].height):
        w, h = picture.size
        if x + w > W - 4: x = 4; y += row; row = 0
        at[key] = (x, y); x += w + 4; row = max(row, h + 2)	# the gap: without it a letter shows its neighbour's edge as a faint dash
    places = [at[g[0].size, g[0].tobytes()] if g[0] else None for g in glyphs]
    H = 256
    while H < y + row + 2: H *= 2
    if __name__ == "__main__": print(f"slot {slot}: {W} x {H}, {y + row} rows used")
    sheet = Image.new("RGBA", (W, H), (255, 255, 255, 0))
    out = bytearray(struct.pack("<fii", line, 1, 1) + f"fo1_{slot}".encode().ljust(284, b"\0"))
    for g, at, off in zip(glyphs, places, tops):
        if at is None: out += struct.pack("<14f", *[0.0] * 12, float(round(g[2])), 0.0); continue
        w, h = g[0].size; sheet.paste(g[0], at); across = w / (wide or density); after = g[2]
        # The game measures a line in whole units a letter: with fractions a long line stood right of its middle and ran over
        # its wrap width. So the picture takes a little of the gap beside it, and the step to the next letter is whole.
        if not wide: step = round(g[1] + across + after); across = math.ceil(across - 0.01); after = step - g[1] - across; w = across * density
        u0, v0, u1, v1 = at[0] / W, at[1] / H, (at[0] + w) / W, (at[1] + h) / H
        out += struct.pack("<14f", 0, u0, v0, u1, v0, u0, v1, u1, v1, across, h / density, g[1], after, g[3] - off / density)
    os.makedirs(OUT, exist_ok=True)
    with open(os.path.join(OUT, f"fo1_{slot}.fnt"), "wb") as f: f.write(out)
    with open(os.path.join(OUT, f"fo1_{slot}.tex"), "wb") as f: f.write(struct.pack("<ii", W, H) + sheet.tobytes())
    assert len(out) == 296 + 256 * 56
    return sheet

def terminal(slot, pixel, line, below=BELOW, edge=0, cell=0):
    """The terminal lettering with pixels that many units wide and high. edge: texels of dark round the letters, for
    text over the world. cell: every letter as wide as that, its pixels as narrow as that needs."""
    k = 4	# texels a pixel of the letter (5.4 on a 4K screen, 2.7 at 1080)
    side = max(1, edge); across = cell / 9 if cell else pixel	# units a pixel is wide: eight and a space
    glyphs = []
    for code in range(256):
        c = chr(code)
        if c not in G and 0x80 <= code < 0xa0: c = bytes([code]).decode("cp1252", "ignore")
        a = pixels(c)
        if code > 32 and code != 0x7f and c not in G: G[c] = BOX; a = pixels(c)
        if not a.any(): glyphs.append((None, 0, (cell or 4 * pixel) if code >= 32 else 0, 0)); continue
        m = Image.fromarray((np.kron(a, np.ones((k, k))) * 255).astype(np.uint8), "L")
        if cell and a.shape[1] > 8: m = m.resize((8 * k, m.height), Image.BOX)
        w, h = m.width + 2 * side, round(((UP + 7) + below * line / pixel) * k)
        letter = Image.new("L", (w, h), 0); letter.paste(m, (side, 0))
        v = np.asarray(letter); alpha = v
        if edge: alpha = np.maximum(v, np.asarray(letter.filter(ImageFilter.MaxFilter(2 * edge + 1))) * 0.85)
        rgba = Image.fromarray(np.dstack([v if edge else np.full_like(v, 255)] * 3 + [alpha]).astype(np.uint8), "RGBA")
        wide = w * across / k; before = (cell - wide) / 2 if cell else 0.0
        glyphs.append((rgba, before, before if cell else pixel - 2 * side * pixel / k, (UP + 7) * pixel))
    return write(slot, glyphs, line, k / pixel, 512, k / across if cell else None)

def labels(slot=8, cap=26, digit=(20, 32), sink=5):
    """Capitals and figures as painted labels; the counters' number wheels at 0x80 to 0x89."""
    k = 2; f = font("label", int(cap * k * 1.38)); fd = font("digits", int(digit[1] * k * 0.70))
    glyphs = []
    for code in range(256):
        c = bytes([code]).decode("cp1252", "replace")
        if 0x80 <= code < 0x8a:	# the counters' figures (hud.cpp's Counter)
            c = chr(code - 0x50)
            w, h = digit[0] * k, digit[1] * k
            y, x = np.mgrid[0:h, 0:w]
            t = np.abs((y + 0.5) / h * 2 - 1); s = np.minimum(x, w - 1 - x) / k
            shade = np.sqrt(np.clip(1 - t ** 2.2, 0, 1)) * np.clip(s / 1.6, 0, 1)
            m = Image.new("L", (w, h), 0); ImageDraw.Draw(m).text((w / 2, h / 2), c, font=fd, fill=255, anchor="mm")
            v = 34 * shade + (np.asarray(m) / 255) * (232 * np.clip(0.35 + 0.65 * shade, 0, 1) - 34 * shade)
            g = Image.fromarray(np.dstack([v, v, v * 0.98, np.full_like(v, 255)]).clip(0, 255).astype(np.uint8), "RGBA")
            glyphs.append((g, 0.0, 0.0, cap + (digit[1] - cap) / 2 - sink + 11.5)); continue	# 11.5: the bar's counters were placed before BELOW
        if c == " ": glyphs.append((None, 0, cap * 0.32, 0)); continue
        if code < 33 or not c.isprintable() or 0xa0 < code < 0xc0 and c not in "\xa1\xbf\xab\xbb\xb0\xa9\xae\xb7": glyphs.append((None, 0, 0, 0)); continue	# no label has the rest
        C = c.upper(); box = f.getbbox(C, anchor="ls")
        w, h = max(1, box[2]) + 2 * k, round(cap * k * (1.15 + 1.5 * BELOW))
        m = Image.new("L", (w, h), 0); ImageDraw.Draw(m).text((k, int(cap * k * 1.15)), C, font=f, fill=255, anchor="ls")
        g = Image.new("RGBA", (w, h), (255, 255, 255, 0)); g.putalpha(m)
        glyphs.append((g, 0.0, -0.5, cap * 1.15))
    return write(slot, glyphs, cap * 1.5, k)

def hand(slot=6, size=36, line=28):
    """Handwriting, for the note on the Pip-Boy."""
    k = 1.5; f = font("hand", int(size * k)); glyphs = []
    for code in range(256):
        c = bytes([code]).decode("cp1252", "replace")
        if code < 33 or not c.isprintable() or not f.getbbox(c)[2]: glyphs.append((None, 0, size * 0.22 if c == " " else 0, 0)); continue
        box = f.getbbox(c, anchor="ls"); w, h = int(max(1, box[2] - min(0, box[0])) + 2 * k), int(size * k * 1.4)
        m = Image.new("L", (w, h), 0); ImageDraw.Draw(m).text((k - min(0, box[0]), int(size * k)), c, font=f, fill=255, anchor="ls", stroke_width=1)
        g = Image.new("RGBA", (w, h), (255, 255, 255, 0)); g.putalpha(m)
        glyphs.append((g, -1.0, f.getlength(c) / k - w / k + 1.0, size))
    return write(slot, glyphs, line, k)

# slot -> (units a letter pixel, line height). The game's own capitals: slot 1 23 units tall, 2 24, 3 20, 4 28, 6 26, 7 28.
SIZES = {1: (2.4, 28), 2: (2.4, 28), 3: (1.8, 20), 4: (2.6, 34)}	# 6 is the handwriting: in the game's files only menus that fo1_menus.py replaces use it

def build():
    for slot, (pixel, line) in SIZES.items(): terminal(slot, pixel, line)
    terminal(7, 2.6, 34, edge=2)	# what lies over the world: subtitles, messages
    terminal(5, 2.1, 25, below=8 / 25, cell=17)	# (the game's reaches 8 units under the baseline)
    labels(); hand()
    print(f"fonts: {len(SIZES) + 4} written to {OUT}")

if __name__ == "__main__":
    build()
    if len(sys.argv) > 1:	# a sample sheet, to look at
        lines = ["You can leave now.  Hit Points 40/40", "Can you give me directions to the Hub and Junktown?", "Draw your best weapon next time we go into battle.",
                 "What weapons are you skilled with? \x95 10mm SMG x142", "ABCDEFGHIJKLMNOPQRSTUVWXYZ 0123456789 #$%&@!?()[]{}<>", "abcdefghijklmnopqrstuvwxyz 'quote' \"two\" - _ + = * / \\ | ~ ^", "\xe9\xe8\xea\xeb \xf1 \xfc \xc9 \xd6 \xe7 \xdf \xa9 \xb0 caf\xe9; naive: 100% -- it's", "\xc6\xe6\u0152\u0153\xd8\xf8\xd0\xf0\xde\xfe\xdd\xfd\xff\u0178\u0160\u0161\u017d\u017e \u20ac\xa3\xa5\xa2\xa4\u0192 \xa7\xb6\xb5 \xab\xbb\u2039\u203a\u201a\u201e\u2020\u2021\u2030", "\xa8\xaf\xb8\xa6\xac\xd7\xf7\xaa\xba\xb9\xb2\xb3\xbc\xbd\xbe\xae \xe3\xf5\xe5\xc5 \xa1Qu\xe9? \xbfS\xed!  \x81"]
        img = Image.new("RGB", (1500, 60 * len(lines)), (30, 30, 30)); px = img.load()
        for j, l in enumerate(lines):
            x = 10
            for c in l:
                a = pixels(c)
                for yy, xx in zip(*np.nonzero(a)): ImageDraw.Draw(img).rectangle((x + xx * 4, 60 * j + 4 + yy * 4, x + xx * 4 + 3, 60 * j + 7 + yy * 4), fill=(60, 248, 0))
                x += (a.shape[1] + 1 if a.shape[1] else 4) * 4
        img.save(sys.argv[1])
