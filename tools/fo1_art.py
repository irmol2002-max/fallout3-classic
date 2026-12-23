"""The full Fallout 1 interface's pictures (a separate, optional download): metal panels, glass screens, brass
slots, painted labels and lamps, lit from a height map. Everything is drawn here; nothing is taken from any
game. The layouts follow Fallout 1's own 640 x 480 screens at two interface units a pixel, so a whole screen
is 1280 x 960 units, the height of the game's interface.

Sources, fetched once into extern/fo1_src (not in git): surface scans from ambientCG (CC0) and label fonts
from Google Fonts (SIL Open Font License).
usage: python fo1_art.py [name ...]     (writes menus_build_fo1/textures/interface/isometric/fo1/, all or the named ones)
"""
import io, os, sys, urllib.request, zipfile
import numpy as np
from PIL import Image, ImageDraw, ImageFont
from scipy import ndimage as nd

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "extern", "fo1_src")
OUT = os.path.join(ROOT, "menus_build_fo1", "textures", "interface", "isometric", "fo1")
S = 2	# texels per interface unit: at 3840 x 2160 the screen shows 2.25

FONTS = {"label": "londrinasolid/LondrinaSolid-Regular.ttf", "sans": "ptsans/PT_Sans-Web-Bold.ttf", "digits": "fjallaone/FjallaOne-Regular.ttf",
         "hand": "reeniebeanie/ReenieBeanie.ttf", "script": "leckerlione/LeckerliOne-Regular.ttf"}

def _fetch(url, name):
    path = os.path.join(SRC, name)
    if not os.path.exists(path):
        os.makedirs(SRC, exist_ok=True)
        print("fetching", url)
        req = urllib.request.Request(url, headers={"User-Agent": "Mozilla/5.0"})
        data = urllib.request.urlopen(req, timeout=120).read()
        with open(path, "wb") as f:
            f.write(data)
    return path

def font(name, size):
    return ImageFont.truetype(_fetch("https://raw.githubusercontent.com/google/fonts/main/ofl/" + FONTS[name], os.path.basename(FONTS[name])), size)

_scans = {}
def scan(name, kind):
    """One map of an ambientCG material, 2048 x 2048, as floats 0..1 (Color: three channels)."""
    if (name, kind) not in _scans:
        z = zipfile.ZipFile(_fetch(f"https://ambientcg.com/get?file={name}_2K-JPG.zip", name + ".zip"))
        img = Image.open(io.BytesIO(z.read(f"{name}_2K-JPG_{kind}.jpg")))
        _scans[name, kind] = np.asarray(img.convert("RGB" if kind == "Color" else "L"), np.float32) / 255
    return _scans[name, kind]

def smooth(e0, e1, x):
    t = np.clip((x - e0) / (e1 - e0), 0, 1)
    return t * t * (3 - 2 * t)

def noise(h, w, cell, seed, octaves=3):
    """Soft noise 0..1, cell = the size of its biggest blobs in texels."""
    rng = np.random.default_rng(seed)
    out, amp = np.zeros((h, w), np.float32), 0
    for o in range(octaves):
        c = max(2, cell / 2 ** o)
        g = rng.random((int(h / c) + 4, int(w / c) + 4)).astype(np.float32)
        z = nd.zoom(g, (h / (g.shape[0] - 3), w / (g.shape[1] - 3)), order=3)[:h, :w]
        out += z / 2 ** o; amp += 1 / 2 ** o
    return np.clip(out / amp, 0, 1)

OLIVE, BROWN, GREEN, STEEL = (0.300, 0.264, 0.180), (0.300, 0.236, 0.162), (0.236, 0.236, 0.176), (0.245, 0.240, 0.208)
BRASS, YELLOW = (0.66, 0.46, 0.20), (0.62, 0.50, 0.13)

class Panel:
    """A picture w x h units. Shapes raise or cut its height map; finish() lights it from the upper left."""
    def __init__(self, w, h, seed=1, clear=False):
        self.w, self.h, self.seed = w, h, seed
        self.W, self.H = int(w * S), int(h * S)
        self.y, self.x = np.mgrid[0:self.H, 0:self.W].astype(np.float32)
        self.x = (self.x + 0.5) / S; self.y = (self.y + 0.5) / S
        self.z = np.zeros((self.H, self.W), np.float32)		# height, units
        self.rgb = np.zeros((self.H, self.W, 3), np.float32)
        self.a = np.zeros((self.H, self.W), np.float32) if clear else np.ones((self.H, self.W), np.float32)
        self.rough = np.ones((self.H, self.W), np.float32)	# how much of the scans' relief shows
        self.gloss = np.full((self.H, self.W), 0.25, np.float32)
        self.over = []	# drawn after the lighting: (box in texels, function)
        self.n = 0

    # ---- shapes: signed distance in units, negative inside ----
    def box(self, x, y, w, h, r=0):
        qx, qy = np.abs(self.x - x - w / 2) - w / 2 + r, np.abs(self.y - y - h / 2) - h / 2 + r
        return np.hypot(np.maximum(qx, 0), np.maximum(qy, 0)) + np.minimum(np.maximum(qx, qy), 0) - r

    def crt(self, x, y, w, h, r=16, bulge=6):
        """A screen's outline: rounded, its sides swelling a little."""
        u, v = np.clip((self.x - x - w / 2) / (w / 2), -1, 1), np.clip((self.y - y - h / 2) / (h / 2), -1, 1)
        qx = np.abs(self.x - x - w / 2) - w / 2 + r + bulge * v * v
        qy = np.abs(self.y - y - h / 2) - h / 2 + r + bulge * u * u
        return np.hypot(np.maximum(qx, 0), np.maximum(qy, 0)) + np.minimum(np.maximum(qx, qy), 0) - r

    def poly(self, pts):
        """Any outline, by its corners (units)."""
        img = Image.new("L", (self.W, self.H), 0)
        ImageDraw.Draw(img).polygon([(px * S, py * S) for px, py in pts], fill=255)
        m = np.asarray(img) > 127
        return (nd.distance_transform_edt(~m) - nd.distance_transform_edt(m)).astype(np.float32) / S

    # ---- materials ----
    def metal(self, d, tone=OLIVE, tone2=BROWN, rough=1.0, gloss=0.25, dark=1.0):
        """Paints old metal where d < 0: a scan's grain, two tones in soft blotches, specks of rust."""
        self.n += 1
        rng = np.random.default_rng(self.seed * 1000 + self.n)
        ys, xs = np.nonzero(d < 0.5)
        if not len(ys): return
        sl = np.s_[ys.min():ys.max() + 1, xs.min():xs.max() + 1]
        h, w = sl[0].stop - sl[0].start, sl[1].stop - sl[1].start
        oy, ox = rng.integers(0, 2048, 2)
        def tile(m):
            iy, ix = (np.arange(h) + oy) % 2048, (np.arange(w) + ox) % 2048
            return m[np.ix_(iy, ix)]
        lum = tile(scan("Metal025", "Color")).mean(2); lum = lum / lum.mean()
        lum2 = tile(scan("Metal024", "Color")).mean(2); lum2 = lum2 / lum2.mean()
        blot = noise(h, w, 130 * S / 2, int(rng.integers(1 << 30)))
        t = smooth(0.38, 0.62, blot)[..., None]
        base = np.array(tone, np.float32) * (1 - t) + np.array(tone2, np.float32) * t
        grn = smooth(0.56, 0.74, noise(h, w, 90 * S / 2, int(rng.integers(1 << 30))))[..., None] * 0.40
        base = base * (1 - grn) + np.array(GREEN, np.float32) * grn
        fine = noise(h, w, 7, int(rng.integers(1 << 30)), 2)
        col = base * (0.55 + 0.30 * lum + 0.15 * lum2)[..., None] * (0.86 + 0.28 * fine)[..., None]
        rust = smooth(0.64, 0.80, noise(h, w, 46, int(rng.integers(1 << 30)))) * 0.32
        col = col * (1 - rust[..., None]) + np.array((0.235, 0.125, 0.070), np.float32) * lum[..., None] * rust[..., None]
        m = np.clip(0.5 - d[sl] * S, 0, 1)[..., None]
        self.rgb[sl] = self.rgb[sl] * (1 - m) + col * dark * m
        self.rough[sl] = self.rough[sl] * (1 - m[..., 0]) + rough * m[..., 0]
        self.gloss[sl] = self.gloss[sl] * (1 - m[..., 0]) + gloss * m[..., 0]
        self.a[sl] = np.maximum(self.a[sl], m[..., 0])

    def tint(self, d, colour, k=1.0, soft=0.5):
        m = (np.clip(0.5 - d / soft, 0, 1) * k)[..., None]
        self.rgb = self.rgb * (1 - m) + np.array(colour, np.float32) * m

    # ---- parts ----
    def plate(self, d, height=3.0, bevel=3.0, seam=True, **material):
        """A plate laid on what is there: its own piece of metal, a rolled edge, a dark seam round it."""
        self.metal(d, **material)
        self.z += height * smooth(0, 1, -d / bevel)
        if seam: self.tint(np.abs(d + 0.2) - 0.9, (0.02, 0.018, 0.012), 0.75, 1.4)
        return d

    def roll(self, d, width=7.0, height=3.0):
        """A rounded rim lying along an outline, as round Fallout 1's screens."""
        t = np.clip(1 - np.abs(d - width / 2) / (width / 2), 0, 1)
        self.z += height * np.sqrt(t * (2 - t))
        self.gloss += 0.25 * (t > 0)

    def cut(self, d, depth=4.0, bevel=2.0, colour=None):
        self.z -= depth * smooth(0, 1, -d / bevel)
        if colour is not None: self.tint(d, colour)

    def screen(self, d, colour=(0.125, 0.125, 0.125), sheen=0.10, rim=7.0, glass=255, sheenbox=None):
        """Dark glass with the pale window-light across it that every screen of Fallout 1 has."""
        if rim: self.roll(d, rim, 3.2)
        self.z -= 5 * smooth(0, 1, -d / 3)
        self.tint(d - 1.2, (0.01, 0.01, 0.01))
        ys, xs = np.nonzero(d < 0)
        x0, x1, y0, y1 = xs.min() / S, xs.max() / S, ys.min() / S, ys.max() / S
        def paint(img, d=d):
            u, v = (self.x - x0) / (x1 - x0), (self.y - y0) / (y1 - y0)
            edge = smooth(0, 10, -d)
            lit = smooth(0.0, 0.02, v - 0.10 - 0.035 * np.sin(u * 3.1)) * smooth(0, 7, -d - 5)	# the reflection's outline
            lit = lit * (0.30 + 0.70 * smooth(0.45, 1.0, u + 0.25 * (1 - v)))
            shade = 1 - 0.55 * smooth(0.0, 0.16, 0.16 - np.minimum(u * 1.6, v))	# the rim's shadow, upper left
            c = (np.array(colour)[None, None] * (0.55 + 0.45 * edge[..., None]) + sheen * lit[..., None]) * shade[..., None]
            m = np.clip(0.5 - d * S, 0, 1)[..., None]
            img[..., :3] = img[..., :3] * (1 - m) + c * m
            if glass < 255: img[..., 3] = img[..., 3] * (1 - m[..., 0]) + glass / 255 * m[..., 0]
        self.over.append(paint)

    def lcd(self, d, colour=(0.012, 0.035, 0.010), glass=255):
        """The flat black-green readouts of the character sheet."""
        self.z -= 4 * smooth(0, 1, -d / 2)
        def paint(img, d=d):
            m = np.clip(0.5 - d * S, 0, 1)[..., None]
            sh = (0.45 + 0.55 * smooth(0, 9, -d))[..., None]
            img[..., :3] = img[..., :3] * (1 - m) + np.array(colour) * sh * m
            if glass < 255: img[..., 3] = img[..., 3] * (1 - m[..., 0]) + glass / 255 * m[..., 0]
        self.over.append(paint)

    def hole(self, d):
        """Clear glass: what is behind the picture shows, shaded at the edges."""
        def paint(img, d=d):
            m = np.clip(0.5 - d * S, 0, 1)
            sh = 0.75 * (1 - smooth(0, 22, -d))
            img[..., :3] = img[..., :3] * (1 - m[..., None])
            img[..., 3] = img[..., 3] * (1 - m) + sh * m
        self.over.append(paint)

    def slot(self, x, y, w, h, t=9, split=None):
        """A brass picture frame let into the panel, with a plate at its bottom (Fallout 1's item slots)."""
        out, inn = self.box(x, y, w, h), self.box(x + t, y + t, w - 2 * t, h - 2 * t)
        # lit from the upper left, an inward-sloping frame is dark on its top and left and bright at the bottom and right
        u = np.minimum(np.minimum(self.x - x, x + w - self.x), np.minimum(self.y - y, y + h - self.y))
        side = np.select([self.y - y <= u + 1e-4, y + h - self.y <= u + 1e-4, self.x - x <= u + 1e-4], [0.50, 1.55, 0.95], 0.62)
        grain = 0.86 + 0.28 * noise(self.H, self.W, 9, self.seed * 77 + self.n, 2)
        ring = (out < 0) & (inn >= 0)
        lip = 1 + 0.35 * smooth(1.6, 0.4, np.abs(u - 1.2))
        self.metal(inn, OLIVE, BROWN, rough=1.0)
        self.tint(inn, (0.0, 0.0, 0.0), 0.0)
        def paint(img):
            m = ring[..., None].astype(np.float32)
            c = np.array(BRASS)[None, None] * (side * grain * lip)[..., None]
            img[..., :3] = img[..., :3] * (1 - m) + c * m
            sh = np.clip(1 - 0.75 * np.maximum(smooth(9, 0, self.y - y - t), 0.7 * smooth(8, 0, self.x - x - t)), 0, 1)
            k = np.where(inn < 0, sh, 1)[..., None]
            line = (np.abs(inn) < 0.8)[..., None]
            img[..., :3] = np.where(line, 0.02, img[..., :3] * k)
            if split:
                b = self.box(split - 2, y + t, 4, h - 2 * t) < 0
                img[..., :3] = np.where(b[..., None], np.array((0.03, 0.025, 0.02)), img[..., :3])
        self.over.append(paint)

    def screw(self, cx, cy, r=5.5, slot=True):
        d = np.hypot(self.x - cx, self.y - cy)
        ang = (self.seed * 37 + cx * 13 + cy * 7) % 180 * np.pi / 180
        def paint(img):
            y0, y1, x0, x1 = int((cy - 2 * r) * S), int((cy + 2 * r) * S), int((cx - 2 * r) * S), int((cx + 2 * r) * S)
            sl = np.s_[max(0, y0):y1, max(0, x0):x1]
            dd = d[sl]; dx, dy = (self.x[sl] - cx) / r, (self.y[sl] - cy) / r
            sh = np.clip(1 - np.hypot(dx - 0.35, dy - 0.4) / 1.35, 0, 1)[..., None]
            img[sl][..., :3] *= 1 - 0.7 * sh
            nz = np.sqrt(np.clip(1 - dx * dx - dy * dy, 0, 1))
            l = np.clip(-0.55 * dx - 0.60 * dy + 0.58 * nz, 0, 1)
            c = 0.10 + 0.34 * l + 0.75 * l ** 9
            if slot: c = c * (1 - 0.7 * (np.abs(np.sin(ang) * dx - np.cos(ang) * dy) < 0.17))
            m = np.clip((r - dd) * S + 0.5, 0, 1)[..., None]
            img[sl][..., :3] = img[sl][..., :3] * (1 - m) + (c[..., None] * np.array((0.98, 0.99, 0.95))) * m
        self.over.append(paint)

    def lamp(self, cx, cy, r=13, lit=False, colour=(0.62, 0.03, 0.02)):
        """A round red push button in a metal collar."""
        d = np.hypot(self.x - cx, self.y - cy)
        def paint(img):
            sl = np.s_[max(0, int((cy - 1.8 * r) * S)):int((cy + 1.8 * r) * S), max(0, int((cx - 1.8 * r) * S)):int((cx + 1.8 * r) * S)]
            dd = d[sl]; dx, dy = (self.x[sl] - cx) / r, (self.y[sl] - cy) / r
            img[sl][..., :3] *= (1 - 0.65 * np.clip(1 - np.hypot(dx - 0.3, dy - 0.35) / 1.75, 0, 1) ** 0.7)[..., None]
            ring = np.clip((r * 1.36 - dd) * S + 0.5, 0, 1)[..., None]
            nx, ny = dx / np.maximum(np.hypot(dx, dy), 1e-3), dy / np.maximum(np.hypot(dx, dy), 1e-3)
            t = np.clip((dd / r - 1.18) / 0.18, -1, 1)
            l = np.clip(0.28 - 0.5 * t * (0.7 * nx + 0.72 * ny), 0.04, 1)
            img[sl][..., :3] = img[sl][..., :3] * (1 - ring) + l[..., None] * np.array((0.80, 0.80, 0.74)) * ring
            face = np.clip((r - dd) * S + 0.5, 0, 1)[..., None]
            nz = np.sqrt(np.clip(1 - 0.72 * (dx * dx + dy * dy), 0, 1))
            l = np.clip(-0.42 * dx - 0.50 * dy + 0.62 * nz, 0, 1)
            c = np.array(colour)[None, None] * (0.30 + 1.05 * l + (0.9 if lit else 0))[..., None]
            c = c + (0.75 * np.clip(l, 0, 1) ** 24)[..., None] + (np.array((0.55, 0.12, 0.05)) * np.clip(1 - np.hypot(dx, dy), 0, 1)[..., None] if lit else 0)
            c *= (1 - 0.6 * smooth(0.80, 1.0, np.hypot(dx, dy)))[..., None]
            img[sl][..., :3] = img[sl][..., :3] * (1 - face) + c * face
        self.over.append(paint)

    def led(self, cx, cy, r=5, colour=(0.05, 0.42, 0.10), on=True):
        d = np.hypot(self.x - cx, self.y - cy) / r
        def paint(img):
            dx, dy = (self.x - cx) / r, (self.y - cy) / r
            l = np.clip(-0.45 * dx - 0.5 * dy + 0.6, 0, 1)
            c = np.array(colour) * (0.35 + (1.1 if on else 0.3) * l)[..., None] + ((0.6 if on else 0.15) * l ** 14)[..., None]
            ring = np.clip((1.25 - d) * r * S, 0, 1)[..., None]; m = np.clip((1 - d) * r * S + 0.5, 0, 1)[..., None]
            img[..., :3] = img[..., :3] * (1 - ring) + 0.03 * ring
            img[..., :3] = img[..., :3] * (1 - m) + c * m
        self.over.append(paint)

    def words(self, text, x, y, size, face="label", colour=YELLOW, anchor="mm", wear=0.5, stretch=1.0, track=0.0, sink=0.5, k=0.92, angle=0):
        """Worn paint. x, y, size in units; stretch: taller; track: space between the letters, of the size."""
        f = font(face, int(size * S * 2))
        widths = [f.getlength(c) + track * size * S * 2 for c in text]
        W, H = int(sum(widths)) + 40, int(size * S * 3)
        img = Image.new("L", (W, H), 0)
        d, at = ImageDraw.Draw(img), 20
        for c, cw in zip(text, widths):
            d.text((at, H // 2), c, font=f, fill=255, anchor="lm"); at += cw
        box = img.getbbox()
        if not box: return
        img = img.crop(box)
        img = img.resize((max(1, img.width // 2), max(1, int(img.height * stretch / 2))), Image.LANCZOS)
        if angle: img = img.rotate(angle, Image.BICUBIC, expand=True)
        w, h = img.size
        px = int(x * S - {"l": 0, "m": w / 2, "r": w}[anchor[0]]); py = int(y * S - {"t": 0, "m": h / 2, "b": h}[anchor[1]])
        m = np.zeros((self.H, self.W), np.float32)
        y0, x0 = max(0, py), max(0, px); y1, x1 = min(self.H, py + h), min(self.W, px + w)
        m[y0:y1, x0:x1] = np.asarray(img, np.float32)[y0 - py:y1 - py, x0 - px:x1 - px] / 255
        if wear:
            wear *= 0.65	# whole letters scaled off at full wear
            self.n += 1
            n = noise(self.H, self.W, 26, self.seed * 991 + self.n, 4); fine = noise(self.H, self.W, 5, self.seed * 97 + self.n, 2)
            m = m * (1 - wear * smooth(0.52, 0.70, n)) * (1 - 0.55 * wear * smooth(0.50, 0.75, fine))
        self.z -= sink * m
        c = np.array(colour, np.float32) * (0.80 + 0.4 * noise(self.H, self.W, 12, 5, 2))[..., None]
        self.rgb = self.rgb * (1 - k * m[..., None]) + c * k * m[..., None]

    def hazard(self, d, x, y, stripe=20):
        t = ((self.x - x + self.y - y) / stripe) % 2 < 1
        n = noise(self.H, self.W, 22, self.seed * 17 + 3, 4)
        c = np.where(t[..., None], np.array((0.50, 0.39, 0.10)), np.array((0.045, 0.04, 0.035))) * (0.65 + 0.6 * n)[..., None]
        m = (np.clip(0.5 - d * S, 0, 1) * (1 - 0.75 * smooth(0.60, 0.74, n)))[..., None]
        self.rgb = self.rgb * (1 - m) + c * m

    def dymo(self, text, x, y, w, h=26, colour=(0.10, 0.17, 0.36)):
        """An embossed plastic label tape."""
        d = self.box(x, y, w, h, 1)
        self.tint(d, colour); self.z += 1.2 * smooth(0, 1, -d / 0.8)
        m = np.clip(0.5 - d * S, 0, 1); self.rough = self.rough * (1 - m) + 0.15 * m
        self.words(text, x + w / 2, y + h / 2, h * 0.62, "sans", (0.85, 0.88, 0.92), wear=0.25, track=0.12, sink=-0.6, k=0.95)

    def clip(self, x, y, w, h):
        """The clamp on top of a screen's frame."""
        self.plate(self.box(x, y, w, h, 3), 5, 4, tone=STEEL, tone2=OLIVE)
        self.plate(self.box(x + 6, y + h * 0.42, w - 12, h * 0.58, 2), 2, 2, tone=STEEL, tone2=OLIVE, seam=False)

    def cracks(self, d, amount=0.5):
        """Fallout 1's paint cracks: thin wandering ridges that catch the light."""
        self.n += 1
        a = noise(self.H, self.W, 70, self.seed * 313 + self.n, 5); b = noise(self.H, self.W, 200, self.seed * 131 + self.n, 2)
        line = smooth(0.012, 0.0, np.abs(a - 0.5)) * smooth(0.62 - 0.25 * amount, 0.75 - 0.2 * amount, b) * (d < -2)
        self.z += 1.5 * nd.gaussian_filter(line, 0.8); self.tint(np.where(line > 0.3, -1, 1), (0.42, 0.36, 0.25), 0.35)

    # ---- light ----
    def finish(self):
        chips = scan("PaintedMetal006", "Displacement"); grain = scan("Metal025", "Displacement")
        rep = lambda m: np.tile(m, (self.H // 2048 + 1, self.W // 2048 + 1))[:self.H, :self.W]
        relief = 1.5 * (rep(chips) - chips.mean()) + 1.1 * (rep(grain) - grain.mean())
        z = nd.gaussian_filter(self.z, 0.6) * S + relief * self.rough * S * 0.8
        gy, gx = np.gradient(z)
        nz = 1 / np.sqrt(1 + gx * gx + gy * gy); nx, ny = -gx * nz, -gy * nz
        L = np.array((-0.50, -0.62, 0.60)); L /= np.linalg.norm(L)
        dif = np.clip(nx * L[0] + ny * L[1] + nz * L[2], 0, None) / L[2]
        H = L + (0, 0, 1); H /= np.linalg.norm(H)
        spec = np.clip(nx * H[0] + ny * H[1] + nz * H[2], 0, 1)
        flat = H[2]
        spec = np.clip((spec ** 22 - flat ** 22), 0, None)
        # shadows: how far the ground towards the light stands above this texel's line of sight to it
        smoothz = nd.gaussian_filter(self.z, 0.8) * S
        shadow = np.zeros_like(z)
        for k in range(1, 15):
            step = 1.3 * k
            shifted = nd.shift(smoothz, (step * 0.78, step * 0.62), order=1, mode="nearest")
            shadow = np.maximum(shadow, shifted - smoothz - step * 0.62)
        lit = 1 - 0.62 * smooth(0.0, 3.0, shadow)
        ao = np.ones_like(z)
        for sig, k in ((3 * S, 0.075), (9 * S, 0.05)):
            ao -= k * np.clip(nd.gaussian_filter(self.z, sig) - self.z, 0, 6)
        wear = smooth(0.35, 1.3, self.z - nd.gaussian_filter(self.z, 2.2 * S)) * (0.35 + 0.65 * noise(self.H, self.W, 30, self.seed + 5, 4))
        rgb = self.rgb * (1 - 0.45 * wear[..., None]) + np.array((0.46, 0.42, 0.33)) * 0.45 * wear[..., None]
        out = rgb * (0.42 + 0.58 * dif * lit)[..., None] * np.clip(ao, 0.25, 1)[..., None]
        out += (spec * lit * self.gloss)[..., None] * np.array((0.95, 0.92, 0.82))
        img = np.dstack([out, self.a]).astype(np.float32)
        for paint in self.over: paint(img)
        return Image.fromarray((np.clip(img, 0, 1) * 255 + 0.5).astype(np.uint8), "RGBA")

# ---- The bottom bar: Fallout 1's, 640 x 99 pixels ---------------------------------------------------
BAR = (1280, 200)

def bar():
    p = Panel(*BAR, seed=3)
    p.metal(p.box(0, 0, *BAR), OLIVE, BROWN, dark=0.85)
    p.z += 3 * smooth(0, 5, -p.box(0, 0, *BAR))
    # the log's screen in its own housing
    h = p.plate(p.box(6, 6, 416, 190, 12), 3, 4, tone=BROWN, tone2=OLIVE, dark=0.8)
    p.cracks(h, 0.8)
    p.screen(p.crt(24, 22, 380, 160, 14, 5), rim=13)
    p.clip(180, 4, 58, 34)
    # the round button and the two under it
    p.plate(p.poly([(430, 8), (478, 8), (492, 22), (492, 50), (478, 66), (430, 66)]), 3, 3, tone=STEEL, tone2=OLIVE)
    p.lamp(460, 36, 20)
    p.plate(p.box(424, 74, 72, 120, 4), 1.5, 2, tone=BROWN, tone2=OLIVE, dark=0.8)
    # middle: the lights' strip and the weapon's slot
    p.cracks(p.box(500, 0, 440, 200), 0.6)
    p.plate(p.box(566, 12, 302, 30, 2), -2, 2, tone=BROWN, tone2=BROWN, dark=0.7)
    for i in range(12): p.led(586 + i * 24, 27, 6, (0.10, 0.12, 0.08), on=False)
    p.slot(518, 46, 400, 150, 10)
    # health and armour class
    p.words("HP", 984, 57, 18, "sans", stretch=0.85)
    p.words("AC", 984, 128, 18, "sans", stretch=0.85)
    for y in (74, 146):
        p.plate(p.box(950, y - 5, 70, 42, 3), 1.5, 2, tone=STEEL, tone2=BROWN)
        p.cut(p.box(955, y, 60, 32, 1), 4, 1.5, (0.015, 0.015, 0.015))
        for sx in (944, 1026): p.screw(sx, y - 6, 3); p.screw(sx, y + 38, 3)
    # right: the second round button with its label tape, three buttons, the end-of-turn box
    p.plate(p.poly([(1032, 8), (1046, 2), (1096, 2), (1096, 66), (1050, 66), (1032, 50)]), 3, 3, tone=STEEL, tone2=OLIVE)
    p.lamp(1068, 34, 20)
    p.plate(p.box(1100, 6, 174, 60, 3), 2.5, 3, tone=GREEN, tone2=OLIVE)
    p.dymo("1ST PERSON", 1112, 22, 150, 28)
    p.plate(p.box(1040, 72, 112, 124, 3), 1.5, 2, tone=BROWN, tone2=OLIVE, dark=0.8)
    for y in (90, 134, 178):
        p.screw(1047, y, 3); p.screw(1145, y, 3)
    p.plate(p.box(1158, 74, 116, 122, 4), 3, 3, tone=GREEN, tone2=STEEL)
    c = p.box(1168, 84, 96, 102, 2)
    p.cut(c, 4, 2)
    p.metal(c, BROWN, BROWN, dark=0.6)
    p.hazard(p.box(1168, 118, 96, 38), 1168, 118, 17)
    p.z -= 1.5 * smooth(1.2, 0, np.abs((p.x - 1216) + (p.y - 135) * 0.9) / 1.4) * (c < 0)	# the lid's seam
    for sx, sy in ((14, 14), (414, 14), (14, 188), (414, 188), (508, 14), (930, 14), (508, 190), (930, 190)): p.screw(sx, sy, 4)
    return p.finish()

def end_turn():
    """The end-of-turn box with its lid open, over the hazard stripes: shown while it is the player's turn."""
    p = Panel(100, 106, seed=8)
    p.metal(p.box(0, 0, 100, 106), BROWN, BROWN, dark=0.35)
    p.plate(p.box(4, 4, 92, 98, 3), 3, 3, tone=STEEL, tone2=OLIVE)
    p.lamp(50, 36, 17, lit=True, colour=(0.75, 0.05, 0.02))
    p.words("END", 50, 70, 17, "sans", track=0.06, wear=0.3)
    p.words("TURN", 50, 88, 17, "sans", track=0.06, wear=0.3)
    return p.finish()

def _plate_button(w, h, label, seed, face="sans", size=None, stretch=0.95, **kw):
    p = Panel(w, h, seed=seed)
    p.metal(p.box(0, 0, w, h), GREEN, OLIVE, dark=0.35)
    d = p.plate(p.box(2, 2, w - 4, h - 4, 2), 4, 4, tone=GREEN, tone2=OLIVE, gloss=0.3)
    if label: p.words(label, w / 2, h / 2, size or h * 0.56, face, stretch=stretch, track=0.03, wear=0.45, **kw)
    return p.finish()

# ---- The inventory: Fallout 1's window, 499 x 377 pixels ---------------------------------------------
INV = (1000, 756)
SLOTS = 6	# items shown at once, as in Fallout 1

def _housing(p, w, h, tone=OLIVE, tone2=BROWN, cracks=0.55):
    """The body of a window: a heavy plate with a thick rolled edge."""
    d = p.box(0, 0, w, h, 6)
    p.metal(d, tone, tone2)
    p.z += 7 * smooth(0, 1, -d / 10)
    p.z -= 2.5 * smooth(0, 1, -(d + 17) / 4)
    p.tint(np.abs(d + 17.5) - 1, (0.03, 0.025, 0.018), 0.6, 1.5)
    p.cracks(d + 20, cracks)
    return d

def _done(p, x, y, w=232, label="DONE", size=40):
    p.plate(p.box(x, y, w, 60, 3), 2.5, 2.5, tone=GREEN, tone2=OLIVE)
    p.words(label, x + (w - 60) / 2 + 8, y + 31, size, "sans", stretch=0.95, wear=0.65)
    p.lamp(x + w - 40, y + 30, 13)
    for sx in (x + 10, x + w - 10):
        for sy in (y + 10, y + 50): p.screw(sx, sy, 3.5)

def inventory():
    p = Panel(*INV, seed=11, clear=True)
    _housing(p, *INV)
    # the item list's screen
    p.plate(p.box(26, 22, 226, 706, 10), 3, 4, tone=GREEN, tone2=OLIVE)
    p.screen(p.crt(48, 52, 184, 650, 14, 4), rim=12)
    p.clip(112, 28, 60, 34)
    # the figure's screen
    p.plate(p.box(266, 22, 254, 270, 8), 3, 4, tone=GREEN, tone2=STEEL)
    d = p.crt(334, 48, 150, 226, 12, 4)
    p.screen(d, rim=12); p.hole(d)	# the player's figure, filmed by the plugin, shows through
    p.clip(382, 24, 54, 32)
    # the readout
    p.plate(p.box(534, 14, 446, 494, 8), 3, 4, tone=GREEN, tone2=OLIVE)
    p.screen(p.crt(562, 50, 386, 432, 18, 6), rim=14)
    p.clip(700, 22, 100, 38)
    # slots
    p.words("ARMOR", 392, 318, 34, "sans", stretch=0.95, wear=0.35)
    p.slot(290, 338, 206, 150, 10)
    p.words("ITEM1", 292, 520, 32, "sans", anchor="lm", stretch=0.95, wear=0.5)
    p.words("AMMO", 686, 520, 32, "sans", anchor="rm", stretch=0.95, wear=0.8)
    p.slot(290, 540, 398, 150, 10, split=489)
    vault_gear(p, 822, 566)
    _done(p, 706, 636)
    for x, y in ((38, 34), (240, 34), (38, 716), (240, 716), (278, 34), (508, 34), (278, 280), (508, 280), (546, 26), (968, 26), (546, 496), (968, 496)): p.screw(x, y, 6)
    return p.finish()

def vault_gear(p, cx, cy, k=1.0):
    """A wheel between three bars, embossed in the metal."""
    d = np.hypot(p.x - cx, p.y - cy)
    ring = np.clip(1 - np.abs(d - 33 * k) / (9 * k), 0, 1)
    hub = np.clip(1 - d / (11 * k), 0, 1)
    z = 7 * np.sqrt(ring * (2 - ring)) + 7 * np.sqrt(hub * (2 - hub))
    for dy, reach in ((-19, 78), (0, 108), (19, 78)):
        t = np.clip(1 - np.abs(p.y - cy - dy * k) / (4.5 * k), 0, 1) * smooth(reach * k, (reach - 14) * k, np.abs(p.x - cx)) * (d > 38 * k)
        z = np.maximum(z, 5 * np.sqrt(t * (2 - t)))
    p.z += z
    p.tint(np.where(z > 0.3, -1, 1), (0.26, 0.19, 0.125), 0.7)

def lamp(lit):
    p = Panel(32, 32, seed=2, clear=True)
    p.lamp(16, 16, 10.5, lit=lit)
    img = np.asarray(p.finish()).copy()
    d = np.hypot(p.x - 16, p.y - 16)
    img[..., 3] = (np.clip((14.3 - d) * S + 0.5, 0, 1) * 255).astype(np.uint8)
    return Image.fromarray(img)

def led():
    """One action point's light, lit."""
    p = Panel(16, 16, seed=2, clear=True)
    p.led(8, 8, 6, (0.10, 0.80, 0.12))
    img = np.asarray(p.finish()).copy()
    img[..., 3] = (np.clip((7.4 - np.hypot(p.x - 8, p.y - 8)) * S + 0.5, 0, 1) * 255).astype(np.uint8)
    return Image.fromarray(img)

def glow():
    """The light of a lamp under the pointer, laid over it."""
    p = Panel(48, 48)
    d = np.hypot(p.x - 24, p.y - 24) / 24
    img = np.zeros((p.H, p.W, 4), np.float32); img[..., :3] = (1, 0.55, 0.35); img[..., 3] = np.clip(1 - d, 0, 1) ** 1.2
    return Image.fromarray((img * 255).astype(np.uint8), "RGBA")

def flag():
    """The box over the bar that says SNEAK or RADIATED."""
    p = Panel(240, 44, seed=21)
    p.plate(p.box(0, 0, 240, 44, 3), 3, 3, tone=STEEL, tone2=OLIVE)
    p.lcd(p.box(10, 8, 220, 28, 2))
    return p.finish()

def arrow(way):
    """A small square button: an arrow, plus or minus."""
    p = Panel(32, 32, seed=31)
    p.metal(p.box(0, 0, 32, 32), GREEN, OLIVE, dark=0.35)
    p.plate(p.box(1, 1, 30, 30, 3), 3, 3, tone=GREEN, tone2=OLIVE)
    up = [(16, 7), (25, 21), (7, 21)]
    if way in ("plus", "minus"): d = np.minimum(p.box(7, 13, 18, 6), p.box(13, 7, 6, 18)) if way == "plus" else p.box(7, 13, 18, 6)
    else: d = p.poly({"up": up, "down": [(x, 32 - y) for x, y in up], "left": [(y, x) for x, y in up], "right": [(32 - y, x) for x, y in up]}[way])
    p.tint(d, YELLOW, 0.95)
    return p.finish()

def row_plate():
    """One line of a menu, a plate of its own (its lamp and word are drawn over it)."""
    p = Panel(400, 52, seed=33)
    p.metal(p.box(0, 0, 400, 52), GREEN, OLIVE, dark=0.35)
    p.plate(p.box(2, 2, 396, 48, 3), 2.5, 2.5, tone=GREEN, tone2=OLIVE)
    for x in (388,):
        for y in (12, 40): p.screw(x, y, 3)
    return p.finish()

# ---- Things behind the panels: valves, wires, cloth, paper ------------------------------------------------
def tube(p, cx, top, bottom, r):
    """A glowing valve in its ceramic socket."""
    h = bottom - top; base = bottom - h * 0.26
    def paint(img):
        sl = np.s_[max(0, int((top - 30) * S)):min(p.H, int((bottom + 6) * S)), max(0, int((cx - 2.4 * r) * S)):min(p.W, int((cx + 2.4 * r) * S))]
        x, y = p.x[sl], p.y[sl]; u = (x - cx) / r
        halo = np.exp(-((x - cx) / (1.5 * r)) ** 2 - ((y - top - h * 0.42) / (h * 0.42)) ** 2)[..., None]
        img[sl][..., :3] += halo * np.array((0.30, 0.13, 0.03)) * 0.8
        q = np.maximum(np.abs(x - cx) - r + r * 0.8, 0); v = np.maximum(top + r * 0.8 - y, 0)
        g = np.hypot(q, v) - r * 0.8	# the bulb: round at the top
        glass = np.clip(0.5 - g * S, 0, 1) * (y < base)
        t = (y - top) / (base - top)
        fire = np.exp(-(u / 0.42) ** 2) * smooth(0.12, 0.40, t) * smooth(1.05, 0.80, t)
        c = np.array((0.09, 0.075, 0.06)) + fire[..., None] * np.array((1.15, 0.62, 0.16)) + (np.exp(-(u / 0.13) ** 2) * smooth(0.25, 0.45, t) * smooth(0.95, 0.8, t))[..., None] * np.array((0.9, 0.75, 0.40))
        for at in (0.26, 0.55, 0.88): c = np.where((np.abs(t - at) < 0.022)[..., None] & (np.abs(u) < 0.70)[..., None], np.array((0.36, 0.33, 0.27)) * (1.2 - np.abs(u))[..., None], c)
        for at in (-0.52, 0.52): c = np.where((np.abs(u - at) < 0.055)[..., None] & (t > 0.24)[..., None], np.array((0.20, 0.16, 0.12)), c)
        shine = np.exp(-((u + 0.62) / 0.10) ** 2) * smooth(0.06, 0.2, t) + 0.45 * np.exp(-((u - 0.70) / 0.08) ** 2) * smooth(0.1, 0.3, t) + 0.6 * np.exp(-((u + 0.2) / 0.35) ** 2 - ((t - 0.045) / 0.03) ** 2)
        c = c + 0.75 * shine[..., None] - 0.05 * (np.abs(u) > 0.92)[..., None]
        img[sl][..., :3] = img[sl][..., :3] * (1 - glass[..., None]) + np.clip(c, 0, 1) * glass[..., None]
        k = (y - base) / (bottom - base); wide = np.select([k < 0.30, k < 0.62], [0.86, 1.02], 1.22)
        m = ((k >= 0) & (k <= 1) & (np.abs(u) < wide))[..., None]
        l = np.clip(0.60 - 0.55 * (u / wide) ** 2 - 0.35 * (u / wide), 0.05, 1) * (0.62 + 0.38 * smooth(0, 0.25, np.minimum(np.abs(k - 0.30), np.abs(k - 0.62)) * 8))
        img[sl][..., :3] = np.where(m, l[..., None] * np.array((0.80, 0.79, 0.74)), img[sl][..., :3])
    p.over.append(paint)

def wire(p, pts, colour, r=4):
    """A bundle's wire: a smooth curve through the points, round and lit from above."""
    pts = np.array(pts, np.float32); t = np.linspace(0, len(pts) - 1, 24 * len(pts))
    i = np.clip(t.astype(int), 0, len(pts) - 2); f = (t - i)[:, None]
    a, b, c, d = pts[np.maximum(i - 1, 0)], pts[i], pts[i + 1], pts[np.minimum(i + 2, len(pts) - 1)]
    path = 0.5 * (2 * b + (c - a) * f + (2 * a - 5 * b + 4 * c - d) * f ** 2 + (3 * b - a - 3 * c + d) * f ** 3)
    def paint(img):
        dark, line = Image.new("L", (p.W, p.H), 0), Image.new("L", (p.W, p.H), 0)
        ImageDraw.Draw(dark).line([(x * S + 5, y * S + 7) for x, y in path], fill=255, width=int(2 * r * S), joint="curve")
        ImageDraw.Draw(line).line([(x * S, y * S) for x, y in path], fill=255, width=int(2 * r * S), joint="curve")
        img[..., :3] *= (1 - 0.6 * nd.gaussian_filter(np.asarray(dark, np.float32) / 255, 4))[..., None]
        m = np.asarray(line, np.float32) / 255
        z = np.sqrt(np.clip(nd.distance_transform_edt(m > 0.5) / (r * S), 0, 1))
        gy, gx = np.gradient(nd.gaussian_filter(z, 1.2) * r * S)
        l = np.clip(0.42 + 0.55 * gx + 0.62 * gy, 0.06, 1.25)
        img[..., :3] = img[..., :3] * (1 - m[..., None]) + np.clip(np.array(colour) * l[..., None] + 0.35 * np.clip(l - 0.95, 0, 1)[..., None], 0, 1) * m[..., None]
    p.over.append(paint)

def paper(p, x, y, w, h, tone=(0.62, 0.48, 0.25), burnt=1.0, angle=0.0, seed=5, creased=False):
    """Old parchment, or with a turn and a pale tone a note: stained, its edges brown and torn."""
    ca, sa = np.cos(np.radians(angle)), np.sin(np.radians(angle))
    u, v = (p.x - x - w / 2) * ca + (p.y - y - h / 2) * sa, -(p.x - x - w / 2) * sa + (p.y - y - h / 2) * ca
    torn = 5 * (noise(p.H, p.W, 22, seed, 4) - 0.5)
    d = np.maximum(np.abs(u) - w / 2, np.abs(v) - h / 2) + torn + 2
    def paint(img):
        img[..., :3] *= (1 - 0.65 * np.clip(1 - nd.shift(np.maximum(d, 0), (5 * S, 4 * S), order=0, mode="nearest") / 9, 0, 1))[..., None]
        big, fine = noise(p.H, p.W, 150, seed + 1, 4), noise(p.H, p.W, 9, seed + 2, 3)
        fibre = nd.gaussian_filter(np.random.default_rng(seed).random((p.H, p.W)).astype(np.float32), (0.8, 9)); fibre = (fibre - fibre.mean()) / fibre.std()
        c = np.array(tone)[None, None] * (0.80 + 0.42 * big + 0.16 * (fine - 0.5) + 0.025 * fibre)[..., None]
        stain = smooth(0.56, 0.70, noise(p.H, p.W, 75, seed + 3, 4))[..., None] * 0.30
        c = c * (1 - stain) + np.array((0.36, 0.21, 0.09)) * stain
        edge = smooth(-26 * burnt, 0, d + 10 * (noise(p.H, p.W, 40, seed + 4, 3) - 0.5))[..., None] * 0.65
        c = c * (1 - edge) + np.array((0.20, 0.11, 0.05)) * edge
        if creased:
            for at in (-0.12, 0.22):
                k = v / h - at + 0.02 * np.sin(u / 30)
                c = c * (1 + 0.16 * np.exp(-(k / 0.012) ** 2) - 0.20 * np.exp(-((k - 0.02) / 0.016) ** 2))[..., None]
        m = np.clip(0.5 - d * S, 0, 1)[..., None]
        img[..., :3] = img[..., :3] * (1 - m) + np.clip(c, 0, 1) * m
    p.over.append(paint)

def ink(p, text, x, y, size, face="hand", colour=(0.05, 0.045, 0.06), angle=0, anchor="lm"):
    """Writing over everything else (on paper)."""
    f = font(face, int(size * S))
    def paint(img):
        l = Image.new("L", (int(f.getlength(text)) + 24, int(size * S * 1.8)), 0)
        ImageDraw.Draw(l).text((12, l.height // 2), text, font=f, fill=255, anchor="lm")
        l = l.rotate(angle, Image.BICUBIC, expand=True)
        px, py = int(x * S - (l.width / 2 if anchor[0] == "m" else 0)), int(y * S - l.height / 2)
        m = np.zeros((p.H, p.W), np.float32); y0, x0, y1, x1 = max(0, py), max(0, px), min(p.H, py + l.height), min(p.W, px + l.width)
        m[y0:y1, x0:x1] = np.asarray(l, np.float32)[y0 - py:y1 - py, x0 - px:x1 - px] / 255
        img[..., :3] = img[..., :3] * (1 - 0.9 * m[..., None]) + np.array(colour) * 0.9 * m[..., None]
    p.over.append(paint)

def lcd_plate(p, x, y, w, h, edge=18, tone=OLIVE, tone2=BROWN, screws=True, height=3):
    """A plate with a flat black-green readout in it, screwed on at the corners."""
    p.plate(p.box(x, y, w, h, 4), height, 3, tone=tone, tone2=tone2)
    p.lcd(p.box(x + edge, y + edge * 0.8, w - 2 * edge, h - 1.6 * edge, 3))
    if screws:
        for sx in (x + edge / 2, x + w - edge / 2):
            for sy in (y + 10, y + h - 10): p.screw(sx, sy, 4)

def counter(p, x, y, w, h):
    """The black hole the number wheels show in."""
    p.plate(p.box(x - 5, y - 5, w + 10, h + 10, 3), 1.5, 2, tone=STEEL, tone2=BROWN)
    p.cut(p.box(x, y, w, h, 1), 4, 1.5, (0.015, 0.015, 0.015))

def digit(n):
    """A number wheel's figure (34 x 48)."""
    p = Panel(34, 48, seed=2)
    v = (p.y - 24) / 24
    f = font("digits", int(42 * S)); l = Image.new("L", (p.W, p.H), 0)
    ImageDraw.Draw(l).text((p.W // 2, int(p.H * 0.52)), str(n), font=f, fill=255, anchor="mm")
    m = np.asarray(l, np.float32)[..., None] / 255
    drum = np.clip(1 - 0.85 * v * v, 0, 1)[..., None]
    c = (0.07 * (1 - m) + np.array((0.86, 0.86, 0.80)) * m) * drum * (0.86 + 0.28 * noise(p.H, p.W, 12, 40 + n, 3))[..., None]
    c = np.where((np.minimum(p.x, 34 - p.x) < 1.2)[..., None], 0.01, c)
    return Image.fromarray((np.dstack([np.clip(c, 0, 1), np.ones((p.H, p.W))]) * 255).astype(np.uint8), "RGBA")

# ---- The character screen, 640 x 480 pixels ---------------------------------------------------------------
STATS = ("ST", "PE", "EN", "CH", "IN", "AG", "LK")
def _tab(x, w, top, bottom, cut=18):
    return [(x, bottom), (x, top + cut), (x + cut, top), (x + w - cut, top), (x + w, top + cut), (x + w, bottom)]

def character():
    p = Panel(1280, 960, seed=61)
    p.metal(p.box(0, 0, 1280, 960), BROWN, OLIVE, dark=0.42)
    p.cracks(p.box(0, 0, 1280, 960), 0.6)
    for x, w in ((14, 296), (314, 152), (470, 170)): p.plate(p.poly(_tab(x, w, 2, 58)), 3, 4, tone=GREEN, tone2=OLIVE)
    p.plate(p.box(8, 62, 334, 474, 5), 2.5, 3, tone=OLIVE, tone2=BROWN, dark=0.9)
    for i, name in enumerate(STATS):
        y = 72 + 66 * i
        p.words(name, 62, y + 26, 58, "label", stretch=1.12, wear=0.6)
        p.z += 1.5 * smooth(1, 0, np.abs(p.y - y - 26) / 3) * (np.abs(p.x - 108) < 8)
        counter(p, 116, y + 2, 68, 48)
        p.slot(194, y, 140, 52, 6)
    lcd_plate(p, 14, 544, 324, 104, 20, GREEN, OLIVE)
    lcd_plate(p, 346, 62, 312, 254, 18, OLIVE, BROWN)
    lcd_plate(p, 346, 324, 312, 324, 18, OLIVE, BROWN)
    # skills
    p.plate(p.box(668, 0, 612, 516, 6), 3, 4, tone=OLIVE, tone2=GREEN)
    p.words("SKILLS", 800, 24, 34, "label", stretch=1.0, wear=0.5)
    p.lcd(p.box(722, 44, 520, 404, 3))
    p.plate(p.box(690, 456, 568, 54, 4), 2, 3, tone=GREEN, tone2=OLIVE)
    p.words("SKILL POINTS", 886, 484, 34, "label", stretch=1.0, wear=0.5)
    counter(p, 1040, 460, 68, 46)
    for x in (682, 1266):
        for y in (20, 240, 440): p.screw(x, y, 5)
    # the folder (its tabs are their own picture) and the card
    p.plate(p.box(10, 706, 648, 250, 8), 3, 4, tone=OLIVE, tone2=BROWN)
    p.lcd(p.box(40, 722, 588, 218, 8))
    for x, y in ((24, 722), (644, 722), (24, 942), (644, 942)): p.screw(x, y, 5)
    p.cut(p.box(672, 524, 604, 366, 3), 4, 3, (0.03, 0.025, 0.02))
    paper(p, 676, 528, 596, 358)
    p.over.append(lambda img: strokes(p, img, [(700, 598), (1246, 598)]))	# under the title
    for x, w in ((672, 200), (876, 200), (1080, 200)): p.plate(p.box(x, 896, w, 60, 3), 2.5, 3, tone=GREEN, tone2=OLIVE)
    return p.finish()

FOLDERS = ("STATUS", "PERKS", "KARMA")
def folder(on, names=FOLDERS):
    """The folder's three tabs, one of them in front."""
    p = Panel(648, 58, seed=66, clear=True)
    for i in [i for i in range(3) if i != on] + [on]:
        d = p.poly(_tab(4 + i * 208, 226, 4 if i == on else 8, 60, 26))
        p.metal(d, OLIVE if i == on else BROWN, BROWN, dark=1.0 if i == on else 0.55)
        if i == on: p.z = np.where(d < 0, 0, p.z)
        p.z += (4 if i == on else 2) * smooth(0, 1, -d / 4)
        p.tint(np.abs(d) - 0.9, (0.02, 0.018, 0.012), 0.8, 1.4)
        p.words(names[i], 117 + i * 208, 34, 32, "label", colour=YELLOW if i == on else (0.36, 0.29, 0.09), wear=0.45)
    return p.finish()

def _lamp_plate(label, w, h=60, seed=71, lit=False):
    """A lamp and its word on a plate of its own (PRINT, DONE, CANCEL)."""
    p = Panel(w, h, seed=seed + len(label))
    p.metal(p.box(0, 0, w, h), GREEN, OLIVE, dark=0.35)
    p.plate(p.box(2, 2, w - 4, h - 4, 3), 2.5, 2.5, tone=GREEN, tone2=OLIVE)
    size = h * 0.60
    p.words(label, h * 0.95 + (w - h * 0.95 - 14) / 2, h / 2 + 1, size, "label", colour=(0.98, 0.88, 0.40) if lit else YELLOW, wear=0.25 if lit else 0.45)
    p.lamp(h * 0.52, h / 2, h * 0.20, lit=lit)
    for sx in (9, w - 9):
        for sy in (9, h - 9): p.screw(sx, sy, 3)
    return p.finish()

def _lamp_plates(names, w, h=60):
    return {f"tab_{n.lower()}{x}": (lambda n=n, l=l: _lamp_plate(n, w, h, lit=l)) for n in names for x, l in (("", False), ("_on", True))}

# ---- The Pip-Boy, 640 x 480 pixels --------------------------------------------------------------------------
def mesh(p, x, y, w, h, step=34):
    """Expanded metal: a lattice of bright-edged strands."""
    def paint(img):
        sl = np.s_[int(y * S):int((y + h) * S), int(x * S):int((x + w) * S)]
        a, b = (p.x[sl] - x) / step, (p.y[sl] - y) / (step * 1.5)
        for k, sign in ((a + b, 1), (a - b, -1)):
            t = np.abs(k - np.round(k)) * step
            m = np.clip((3.2 - t) * S / 2, 0, 1)[..., None]
            l = 0.13 + 0.22 * smooth(3.0, 0.6, np.abs((k - np.round(k)) * step + 1.2))
            img[sl][..., :3] = img[sl][..., :3] * (1 - m) + l[..., None] * np.array((0.95, 0.93, 0.80)) * m
    p.over.append(paint)

def pipboy():
    p = Panel(1280, 960, seed=81)
    p.metal(p.box(0, 0, 1280, 960), BROWN, OLIVE, dark=0.30)
    # left: the date's strip, the name plate, the cage with its valves, the switches
    p.plate(p.box(4, 4, 432, 86, 6), 3, 4, tone=GREEN, tone2=OLIVE)
    p.plate(p.box(20, 22, 400, 50, 3), 1.5, 2, tone=STEEL, tone2=BROWN)
    p.cut(p.box(28, 28, 384, 38, 1), 4, 1.5, (0.015, 0.015, 0.015))
    p.plate(p.box(4, 96, 432, 262, 6), 2, 3, tone=(0.21, 0.17, 0.12), tone2=BROWN)
    p.words("Pip-Boy", 208, 142, 74, "script", colour=(0.44, 0.09, 0.05), angle=6, wear=0.35)
    for i in range(6): p.cut(p.box(352, 116 + i * 15, 60, 7, 3), 3, 2, (0.02, 0.02, 0.02))
    p.cut(p.box(12, 364, 420, 262, 4), 6, 4, (0.03, 0.022, 0.015))
    for cx, top in ((78, 398), (166, 382), (276, 392), (364, 402)): tube(p, cx, top, 612, 29)
    mesh(p, 12, 364, 420, 262)
    p.plate(p.box(0, 634, 440, 326, 6), 3, 4, tone=OLIVE, tone2=GREEN)
    p.hazard(p.box(22, 652, 34, 214, 1), 22, 652, 22)
    p.z -= 1.2 * smooth(0, 1, -p.box(22, 652, 34, 214, 1) / 1.5)
    p.plate(p.box(66, 648, 300, 222, 4), -1.5, 2, tone=OLIVE, tone2=BROWN, dark=0.85)
    # right: the big glass in its housing, the leads into it
    d = p.poly([(452, 40), (492, 8), (780, 8), (796, 0), (1010, 0), (1026, 8), (1240, 8), (1276, 44), (1276, 916), (1244, 954), (478, 954), (450, 918)])
    p.plate(d, 6, 9, tone=GREEN, tone2=OLIVE, dark=0.95)
    p.cracks(d + 8, 0.5)
    p.plate(p.box(372, 648, 60, 292, 4), 3, 3, tone=STEEL, tone2=BROWN)
    for i, c in enumerate(((0.16, 0.24, 0.52), (0.55, 0.16, 0.08), (0.15, 0.42, 0.16), (0.18, 0.26, 0.55), (0.55, 0.18, 0.08))):
        y = 676 + i * 58
        p.screw(396, y, 8)
        wire(p, [(402, y), (430, y - 9), (452, y + 5), (476, y + 2)], c, 4.5)
        p.plate(p.box(470, y - 7, 30, 18, 3), 5, 3, tone=STEEL, tone2=STEEL)
    p.screen(p.crt(496, 56, 734, 868, 34, 12), rim=22)
    p.clip(786, 6, 150, 58)
    for x, y in ((474, 60), (1256, 60), (474, 900), (1256, 900), (18, 14), (422, 14), (18, 80), (422, 80), (14, 946), (426, 946)): p.screw(x, y, 6)
    # the note
    paper(p, 86, 150, 268, 330, (0.80, 0.73, 0.52), 0.7, -3.5, seed=9, creased=True)
    ink(p, "Things to do !!!", 150, 190, 30, "script", (0.09, 0.08, 0.09), 3.5)
    p.over.append(lambda img: strokes(p, img, [(112, 184), (112, 206), (134, 205), (134, 183), (112, 184)], [(116, 192), (122, 201), (140, 176)]))
    return p.finish()

def strokes(p, img, *lines):
    """Pen strokes."""
    l = Image.new("L", (p.W, p.H), 0)
    for pts in lines: ImageDraw.Draw(l).line([(x * S, y * S) for x, y in pts], fill=255, width=5, joint="curve")
    m = nd.gaussian_filter(np.asarray(l, np.float32) / 255, 0.8)[..., None]
    img[..., :3] = img[..., :3] * (1 - 0.9 * m) + 0.06 * 0.9 * m

# ---- Talking and trading, 640 x 480 pixels: the top is the same ------------------------------------------------
def _low(p, y=0):
    """The panel under the talk's screen, bare."""
    p.metal(p.box(0, y, 1280, 380), OLIVE, GREEN, dark=0.8)
    p.z += 4 * smooth(0, 7, p.y - y)
    p.cracks(p.box(0, y, 1280, 380), 0.7)

def talk_top():
    p = Panel(1280, 580, seed=91)
    p.metal(p.box(0, 0, 1280, 580), BROWN, BROWN, dark=0.10)
    for y in range(0, 580, 26): p.z += 1.2 * smooth(3, 0, np.abs(p.y - y))
    # the left valves on their shelves, the right loudspeaker, the leads, the coil
    for y in (312, 566): p.plate(p.box(40, y, 220, 14, 2), 4, 3, tone=STEEL, tone2=BROWN, dark=0.6)
    for cx, a, b, r in ((130, 108, 312, 33), (214, 92, 312, 33), (112, 372, 568, 35), (212, 372, 568, 35)): tube(p, cx, a, b, r)
    p.plate(p.box(1048, 196, 232, 196, 6), 2, 4, tone=STEEL, tone2=BROWN, dark=0.35)
    d = np.hypot(p.x - 1168, p.y - 294)
    def speaker(img, d=d):
        ring = 0.5 + 0.5 * np.cos(np.clip(d, 0, 92) / 92 * 15 * np.pi)
        ang = ((p.x - 1168) * -0.55 + (p.y - 294) * -0.62) / np.maximum(d, 1)
        c = (0.05 + 0.055 * ring + 0.10 * np.clip(ang, 0, 1) * smooth(20, 92, d) + 0.16 * np.exp(-((d - 86) / 4.5) ** 2) * (0.6 + 0.6 * ang))
        c = np.where(d < 24, 0.05 + 0.20 * np.clip(1 - np.hypot(p.x - 1160, p.y - 285) / 26, 0, 1), c)
        m = np.clip((94 - d) * S, 0, 1)[..., None]
        img[..., :3] = img[..., :3] * (1 - m) + c[..., None] * np.array((1, 0.98, 0.94)) * m
    p.over.append(speaker)
    for sx, sy in ((1066, 212), (1268, 212), (1066, 378), (1268, 378)): p.screw(sx, sy, 5)
    for i, c in enumerate(((0.52, 0.16, 0.07), (0.17, 0.42, 0.16), (0.17, 0.25, 0.50), (0.50, 0.40, 0.12), (0.45, 0.14, 0.10), (0.13, 0.34, 0.30))):
        wire(p, [(1060 + i * 13, 208), (1066 + i * 12, 150), (1096 + i * 9, 104), (1140 + i * 15, 62 + i * 4), (1206 + i * 6, 30 + i * 9), (1282, 22 + i * 13)], c, 4)
    p.cut(p.box(1056, 412, 214, 160, 4), 4, 3, (0.025, 0.02, 0.018))
    def coil(img):
        m = (np.abs(p.x - 1150) < 46) & (np.abs(p.y - 500) < 48)
        l = 0.35 + 0.65 * np.abs(np.sin(p.y * np.pi / 5.4)); l = l * np.clip(1.15 - ((p.x - 1140) / 50) ** 2, 0.1, 1)
        img[..., :3] = np.where(m[..., None], np.array((0.52, 0.10, 0.06)) * l[..., None], img[..., :3])
        for y in (446, 550):
            e = np.clip(1 - np.maximum(np.abs(p.x - 1150) - 58, np.abs(p.y - y) - 7), 0, 1)[..., None]
            img[..., :3] = img[..., :3] * (1 - e) + (np.array((0.42, 0.40, 0.36)) * (0.6 + 0.5 * smooth(8, -8, p.y - y))[..., None]) * e
    p.over.append(coil)
    p.plate(p.box(1222, 470, 34, 76, 6), 8, 8, tone=(0.12, 0.26, 0.28), tone2=(0.12, 0.26, 0.28))
    wire(p, [(1196, 456), (1230, 440), (1240, 470)], (0.5, 0.4, 0.12), 3)
    # corner braces
    for flip in (1, -1):
        X = lambda x: x if flip > 0 else 1280 - x
        p.plate(p.poly([(X(0), 72), (X(72), 0), (X(116), 0), (X(0), 116)]), 5, 4, tone=STEEL, tone2=BROWN, dark=0.7)
        for sx, sy in ((24, 76), (50, 50), (76, 24)): p.screw(X(sx), sy, 6)
    # the picture tube, and the grille under it
    d = p.crt(256, 14, 778, 414, 78, 20)
    p.plate(d - 12, 6, 8, tone=STEEL, tone2=BROWN, dark=0.55)
    p.z -= 8 * smooth(0, 1, -d / 5)
    p.tint(d - 1, (0.01, 0.01, 0.01))
    p.hole(d)
    def glint(img, d=d):	# the thick glass catches light round its edge
        g = np.exp(-((d + 12) / 7) ** 2) * (0.35 + 0.65 * np.clip((p.x - 645) / 390 - (p.y - 220) / 210, 0, 1)) * 0.55
        g = g + np.exp(-((p.x - 940) / 50) ** 2 - ((p.y - 52) / 14) ** 2) * 0.30 * (d < -6)
        g = np.clip(g, 0, 0.85) * (d < 0)
        a = img[..., 3] + g * (1 - img[..., 3])
        img[..., :3] = np.where((d < 0)[..., None], (img[..., :3] * img[..., 3:4] + np.array((0.78, 0.76, 0.70)) * g[..., None]) / np.maximum(a, 1e-3)[..., None], img[..., :3])
        img[..., 3] = np.where(d < 0, a, img[..., 3])
    p.over.append(glint)
    d = p.box(266, 452, 770, 126, 3)
    p.plate(p.box(258, 446, 786, 134, 3), 2, 3, tone=STEEL, tone2=BROWN, dark=0.5)
    def grille(img, d=d):
        g = np.minimum(np.abs((p.x - 266) % 14 - 7), np.abs((p.y - 452) % 14 - 7))
        c = 0.085 + 0.055 * smooth(1.2, 0.2, g)
        m = np.clip(0.5 - d * S, 0, 1)[..., None]
        img[..., :3] = img[..., :3] * (1 - m) + (c * (0.75 + 0.35 * smooth(0, 14, -d)))[..., None] * m
    p.over.append(grille)
    return p.finish()

def talk_low():
    p = Panel(1280, 380, seed=95)
    _low(p)
    p.plate(p.box(8, 8, 158, 364, 6), 3, 4, tone=GREEN, tone2=OLIVE)
    p.plate(p.box(44, 54, 86, 162, 4), 2, 3, tone=OLIVE, tone2=STEEL)
    for i in range(4): p.cut(p.box(58, 142 + i * 17, 58, 8, 3), 3.5, 2, (0.02, 0.02, 0.02))
    p.words("K-37.004", 87, 100, 14, "sans", wear=0.4)
    p.plate(p.box(24, 280, 126, 72, 3), 3, 3, tone=STEEL, tone2=OLIVE)
    p.hazard(p.box(38, 292, 98, 48, 1), 38, 292, 20)
    d = p.poly([(178, 26), (206, 4), (1082, 4), (1110, 26), (1110, 352), (1082, 376), (206, 376), (178, 352)])
    p.plate(d, 4, 6, tone=OLIVE, tone2=GREEN)
    p.screen(p.crt(226, 50, 838, 288, 22, 7), rim=17)
    p.clip(590, 8, 86, 50)
    p.plate(p.box(1118, 8, 156, 364, 6), 3, 4, tone=GREEN, tone2=OLIVE)
    vault_gear(p, 1196, 316, 0.62)
    for y in (54, 146): p.plate(p.box(1150, y, 92, 64, 3), 2, 3, tone=STEEL, tone2=OLIVE); p.lamp(1196, y + 32, 15)
    for x, y in ((20, 22), (154, 22), (20, 358), (154, 358), (196, 34), (1092, 34), (196, 346), (1092, 346), (1130, 22), (1262, 22), (1130, 358), (1262, 358)): p.screw(x, y, 5)
    return p.finish()

def barter():
    """Trading's lower half: the two sides' goods, and the table between them."""
    p = Panel(1280, 380, seed=97)
    _low(p)
    wood = p.box(426, 8, 428, 364, 2)
    def table(img):
        plank = np.floor((p.x - 426) / 71.4); rng = np.random.default_rng(7).random(9)
        n = nd.zoom(np.random.default_rng(3).random((24, p.W // 6 + 2)).astype(np.float32), (p.H / 24, 6), order=1)[:p.H, :p.W]
        n2 = noise(p.H, p.W, 30, 12, 4)
        g = np.sin((p.x * 0.8 + 7 * n2 + 5 * n) * 1.35) * 0.5 + 0.5
        c = np.array((0.41, 0.29, 0.16))[None, None] * (0.60 + 0.34 * g + 0.40 * (n2 - 0.5) + 0.22 * rng[np.clip(plank, 0, 8).astype(int)])[..., None]
        gap = np.abs((p.x - 426) % 71.4 - 35.7) > 34.4
        c = np.where(gap[..., None], 0.03, c) * (0.45 + 0.55 * smooth(0, 16, -wood))[..., None] * 0.42	# dark: green words are read on it
        m = np.clip(0.5 - wood * S, 0, 1)[..., None]
        img[..., :3] = img[..., :3] * (1 - m) + c * m
    p.over.insert(0, table)
    for side in (0, 1):
        X = lambda x, w: x if not side else 1280 - x - w
        p.plate(p.box(X(6, 176), 8, 176, 364, 6), 3, 4, tone=GREEN, tone2=OLIVE)
        p.screen(p.crt(X(44, 100), 42, 100, 206, 12, 4), rim=10); p.clip(X(74, 40), 22, 40, 24)
        p.plate(p.box(X(188, 184), 4, 184, 372, 8), 4, 5, tone=OLIVE, tone2=GREEN)
        p.screen(p.crt(X(204, 152), 36, 152, 322, 14, 4), rim=11); p.clip(X(252, 56), 14, 56, 30)
        p.plate(p.box(X(377, 44), 96, 44, 90, 4), 2.5, 3, tone=STEEL, tone2=OLIVE)
        p.plate(p.box(X(14, 160), 304, 160, 60, 3), 2.5, 3, tone=GREEN, tone2=OLIVE)
        for x, y in ((18, 20), (170, 20), (18, 290), (170, 290)): p.screw(X(x, 0), y, 4)
    for x in (430, 822):
        for y in (40, 320): p.plate(p.box(x - 16, y, 52, 26, 3), 3, 3, tone=STEEL, tone2=BROWN); p.screw(x - 6, y + 13, 4); p.screw(x + 26, y + 13, 4)
    return p.finish()

# ---- Going through someone's things: 537 x 376 pixels -------------------------------------------------------------
def loot():
    W = 1160
    p = Panel(W, 752, seed=101, clear=True)
    _housing(p, W, 752)
    for side in (0, 1):
        X = lambda x, w: x if not side else W - x - w
        p.plate(p.box(X(296, 226), 22, 226, 706, 10), 3, 4, tone=GREEN, tone2=OLIVE)
        p.screen(p.crt(X(317, 184), 52, 184, 650, 14, 4), rim=12)
        p.clip(X(380, 60), 28, 60, 34)
        p.plate(p.box(X(26, 256), 22, 256, 60, 5), 2.5, 3, tone=STEEL, tone2=OLIVE)
        p.lcd(p.box(X(70, 168) if not side else W - 274, 32, 240 if side else 168, 40, 3))
        p.plate(p.box(X(530, 44), 320, 44, 90, 4), 2.5, 3, tone=STEEL, tone2=OLIVE)
    p.plate(p.box(26, 94, 256, 634, 8), 3, 4, tone=GREEN, tone2=STEEL)
    p.screen(p.crt(50, 122, 208, 578, 16, 4), rim=12); p.clip(124, 100, 60, 34)
    p.plate(p.box(W - 282, 94, 256, 300, 8), 3, 4, tone=GREEN, tone2=STEEL)
    vault_gear(p, W - 154, 244)
    for x, y in ((38, 106), (268, 106), (38, 716), (268, 716), (308, 34), (510, 34), (308, 716), (510, 716), (650, 34), (852, 34), (650, 716), (852, 716), (890, 106), (1122, 106), (890, 382), (1122, 382)): p.screw(x, y, 5)
    return p.finish()

# ---- Windows of any size: cut from these from the corners inwards (fo1_menus.py's window()) ------------------------
def panel():
    p = Panel(1000, 760, seed=111)
    _housing(p, 1000, 760, OLIVE, GREEN, 0.4)
    for x in (30, 970):
        for y in (30, 730): p.screw(x, y, 6)
    return p.finish()

def glass():
    p = Panel(920, 680, seed=113, clear=True)
    d = p.box(0, 0, 920, 680, 16)
    p.metal(d, STEEL, OLIVE)
    p.roll(d, 13, 5)
    p.lcd(p.box(12, 12, 896, 656, 8))
    return p.finish()

def listcard(w=1160, h=720):
    """Choosing (perks, skills to tag, ...): a list, a card that explains, lamps under it."""
    p = Panel(w, h, seed=117, clear=True)
    _housing(p, w, h)
    lcd_plate(p, 26, 24, 540, h - 48, 22, GREEN, OLIVE)
    p.cut(p.box(580, 30, w - 606, h - 200, 3), 4, 3, (0.03, 0.025, 0.02))
    paper(p, 584, 34, w - 614, h - 208, seed=15)
    p.plate(p.box(580, h - 160, w - 606, 136, 4), 2.5, 3, tone=GREEN, tone2=OLIVE)
    for x in (592, w - 38):
        for y in (h - 148, h - 36): p.screw(x, y, 4)
    return p.finish()

def strip():
    """The plate under a Pip-Boy page: kinds of thing, and the other pages."""
    p = Panel(1000, 138, seed=141, clear=True)
    _housing(p, 1000, 138, OLIVE, BROWN, 0.3)
    p.plate(p.box(24, 20, 952, 40, 3), -1.5, 2, tone=BROWN, tone2=OLIVE, dark=0.75)
    return p.finish()

def blank(): return Image.new("RGBA", (8, 8), (0, 0, 0, 0))

def _label_button(label, w, h, seed):
    """A button of the bar and the same with its words lit, for the pointer."""
    return {f"btn_{label.lower()}": lambda: _plate_button(w, h, label, seed, size=h * 0.62, stretch=1.0),
            f"btn_{label.lower()}_on": lambda: _plate_button(w, h, label, seed, size=h * 0.62, stretch=1.0, colour=(0.98, 0.90, 0.42))}

PIECES = {"bar": bar, "end_turn": end_turn, "inventory": inventory, "lamp": lambda: lamp(False), "lamp_lit": lambda: lamp(True), "led": led, "lamp_glow": glow, "flag": flag,
          **{f"arrow_{w}": (lambda w=w: arrow(w)) for w in ("up", "down", "left", "right", "plus", "minus")}, "row_plate": row_plate, "none": blank,
          **_label_button("INV", 64, 50, 41), **_label_button("OPT", 64, 50, 42), **_label_button("MAP", 80, 36, 43), **_label_button("CHA", 80, 36, 44), **_label_button("PIP", 80, 36, 45),
          "character": character, **{f"folder_{i}": (lambda i=i: folder(i)) for i in range(3)}, **{f"digit_{i}": (lambda i=i: digit(i)) for i in range(10)},
          **_lamp_plates(("STATS", "ITEMS", "DATA", "DONE"), 200), "pipboy": pipboy, "talk_top": talk_top, "talk_low": talk_low, "barter": barter, "loot": loot,
          "panel": panel, "glass": glass, "listcard": listcard, "strip": strip}

def _save(img, name):
    os.makedirs(OUT, exist_ok=True)
    w, h = img.size
    pad = Image.new("RGBA", ((w + 3) // 4 * 4, (h + 3) // 4 * 4), (0, 0, 0, 0)); pad.paste(img)	# DXT works in blocks of 4
    between = sum(pad.getchannel("A").histogram()[1:255])
    soft = between > (w * h / 1000 if w * h > 1e6 else 0)	# the few pixels of a big page's rounded corners are cut sharp
    path = os.path.join(OUT, name + ".dds")
    pad.save(path, pixel_format="DXT5" if soft else "DXT1")	# DXT1: the same colours in half the memory
    with open(path, "r+b") as f: f.seek(32); f.write(b"FO1C")	# the plugin's mark: made at its own size (fo1.cpp, MakeTexture)

if __name__ == "__main__":
    import time
    for name in sys.argv[1:] or PIECES:
        t = time.time()
        img = PIECES[name]()
        _save(img, name)
        if os.environ.get("FO1_PNG"): img.save(os.path.join(os.environ["FO1_PNG"], name + ".png"))
        print(f"{name}: {img.size[0]} x {img.size[1]}, {time.time() - t:.0f} s")
