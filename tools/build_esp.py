"""Builds Isometric.esp: the mod's own records, which a dll cannot create.
usage: python build_esp.py [--nv] [game folder]
A game folder with Data/FalloutNV.esm (New Vegas, or Tale of Two Wastelands, which runs on it) gets
esp_build_nv/Isometric.esp, mastered on FalloutNV.esm with New Vegas's header version 1.34; any other gets
esp_build/Isometric.esp on Fallout3.esm (0.94). --nv only picks New Vegas's Steam folder as the default.
Both hold the same records at the same form ids, so the plugin finds them unchanged in either game.

Content so far: four effect shaders (EFSH) that draw a coloured glow along the edges of a character
or a thing, used by plugin/src/outline.cpp. Form ids are fixed: 0x800 player (cyan), 0x801 friendly
or neutral (green), 0x802 hostile (red), 0x803 something usable (amber), 0x804 to 0x806 the brighter, pulsing
versions for what is under the pointer (usable thing, friend, hostile); the plugin finds them by those
numbers.

Each shader is the game's own "MQ11ff1" (an edge-only glow, read from Fallout3.esm at build time, so
none of the game's data is kept in this repository) with these fields changed. Offsets are into the
record's DATA, the same layout as in Oblivion for the first 96 bytes:
   0  flags            0x08 = no particle shader
  12  depth test       8 = always drawn, so the glow shows through walls (the game's value 3 hides it)
  16  fill colour      none
  52  edge fall-off    lower = a wider band along the edge
  56  edge colour      red, green, blue, 0
  60  edge fade in, full-alpha time, fade out (seconds); 72 persistent alpha ratio (1 = stays on)
  84  fill full-alpha ratio 0;  88 edge full-alpha ratio 1
FalloutNV.esm still carries MQ11ff1 and PipBackgroundFX from Fallout 3, byte for byte (same form ids and form
versions), and the EFSH and IMAD layouts are the same in both games (xEdit's definitions differ only by New
Vegas's optional intro/outro sound subrecords, which these records don't have), so New Vegas clones the same two.
"""
import os, struct, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from esm_efsh import records, subrecords

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STEAM = r"C:\Program Files (x86)\Steam\steamapps\common"
GAME = next((a for a in sys.argv[1:] if a != "--nv"), STEAM + (r"\Fallout New Vegas" if "--nv" in sys.argv else r"\Fallout 3 goty"))
NV = os.path.exists(os.path.join(GAME, "Data", "FalloutNV.esm"))
MASTER, HEDR_VERSION, OUT_DIR = ("FalloutNV.esm", 1.34, "esp_build_nv") if NV else ("Fallout3.esm", 0.94, "esp_build")
# name, colour, edge fall-off (lower = wider band), strength, pulse amplitude
SHADERS = [("IsoEdgePlayer", (70, 210, 255), 0.7, 1.0, 0.0), ("IsoEdgeFriend", (60, 255, 90), 1.0, 1.0, 0.0),
           ("IsoEdgeHostile", (255, 50, 40), 1.0, 1.0, 0.0),
           # doors, lockers: big flat faces, which lit up whole; a narrower, fainter band
           ("IsoEdgeUse", (255, 190, 50), 2.4, 0.35, 0.0),
           # under the pointer: brighter, wider and pulsing
           ("IsoHoverUse", (255, 210, 90), 1.4, 0.9, 0.35), ("IsoHoverFriend", (130, 255, 150), 0.6, 1.0, 0.35),
           ("IsoHoverHostile", (255, 110, 90), 0.6, 1.0, 0.35)]

PLAYER_FILL = 0.0	# fill full-alpha ratio for the player only (0.3 tried 2026-11-18: no visible change)

# Classic wasteland colour grading (IMAD 0x01000807, IsoLookIMAD): cloned from PipBackgroundFX (anim=0,
# all curves neutral except blur WNAM=0.7 which is zeroed). Values calibrated against ref/ (01 Big Town,
# 02 Paradise Falls, 03 Tenpenny Tower) via f3_decomp's TESImageSpaceModifier / ImageSpaceManager layout:
#   0x0BIAD = HDR Sunlight Dimmer Mult, 0x11IAD = Cinematic Saturation Mult,
#   0x13IAD = Cinematic Contrast Mult, 0x14IAD = Cinematic Brightness Mult,
#   TNAM    = Tint RGBA (cancels FO3's yellow-green outdoor tint into cool neutral grey-sepia).
LOOK_SCALARS = {
    b"WNAM":    0.0,    # remove PipBackgroundFX blur
    b"\x0bIAD": 0.85,   # HDR sunlight dimmer mult (softens harsh glare while keeping roof highlights)
    b"\x11IAD": 0.50,   # cinematic saturation mult (desaturated sepia with warm rust accents)
    b"\x13IAD": 1.08,   # cinematic contrast mult (deeper shadows under eaves/columns)
    b"\x14IAD": 0.90,   # cinematic brightness mult (matches ref/ midtone luminance without dimming)
}
LOOK_TINT = (0.74, 0.75, 0.84, 0.45)   # cool-neutral tint cancelling FO3's yellow-green wash

def sub(kind, data):
    return kind + struct.pack("<H", len(data)) + data

def record(kind, form_id, body, version=b"\x0f\x00\x00\x00"):
    return kind + struct.pack("<III", len(body), 0, form_id) + b"\0\0\0\0" + version + body

def template():
    for _, rec, data in records(os.path.join(GAME, "Data", MASTER), b"EFSH"):
        subs = dict(subrecords(data))
        if subs.get(b"EDID", b"").rstrip(b"\0") == b"MQ11ff1":
            return bytearray(subs[b"DATA"]), rec[20:24]
    sys.exit(f"MQ11ff1 not found in {MASTER}")

def imad_template():
    for _, rec, data in records(os.path.join(GAME, "Data", MASTER), b"IMAD"):
        subs = list(subrecords(data))
        edid = next((v.rstrip(b"\0") for k, v in subs if k == b"EDID"), b"")
        if edid == b"PipBackgroundFX":
            return subs, rec[20:24]
    sys.exit(f"PipBackgroundFX not found in {MASTER}")

def build_look_imad(form_id):
    subs, version = imad_template()
    body = b""
    for k, v in subs:
        if k == b"EDID":
            v = b"IsoLookIMAD\0"
        elif k in LOOK_SCALARS:
            val = LOOK_SCALARS[k]
            v = struct.pack("<4f", 0.0, val, 1.0, val)
        elif k == b"TNAM":
            r, g, b, a = LOOK_TINT
            v = struct.pack("<10f", 0.0, r, g, b, a, 1.0, r, g, b, a)
        body += sub(k, v)
    return record(b"IMAD", form_id, body, version)

# "The mod isn't running" warning. With FOSE missing (the game started without fose_loader.exe; xNVSE on
# New Vegas) or isometric.dll not loading, the ESP is all that runs, so it tells the player. IsoPluginRunning (GLOB 0x808)
# is set to 1 every frame by the dll; a start-game-enabled quest (QUST 0x80B, script SCPT 0x80A) clears it
# every 8 seconds and shows IsoNotRunningMsg (MESG 0x809) when the dll has not set it again since.
# The script is compiled here by hand (no GECK): the bytecode layout is the one in Fallout3.esm's own
# scripts (EvergreenMillsBehemothDoor02TrigSCRIPT, MQ04DiaryScript, BehemothAchievementSCRIPT).
CHECK_SOURCE = """scn IsoCheckScript

float timer
short warned

begin GameMode
	set timer to timer + GetSecondsPassed
	if timer > 8
		set timer to 0
		if IsoPluginRunning == 0
			if warned == 0
				ShowMessage IsoNotRunningMsg
				set warned to 1
			endif
		else
			set warned to 0
		endif
		set IsoPluginRunning to 0
	endif
end
"""
MOD_NAME = "Fallout New Vegas Isometric Mod" if NV else "Fallout 3 Isometric Mod"
NOT_RUNNING_TITLE = f"{MOD_NAME} is not running"
# New Vegas: the dll is plugin/CMakeLists.txt's isometric_nv target, loaded by xNVSE, which logs to nvse.log
NOT_RUNNING_TEXT = (f"{MOD_NAME} is installed, but its plugin (isometric_nv.dll) is not running, so "
                    "the mod does nothing.\n\nStart the game with xNVSE (nvse_loader.exe in the game folder; "
                    "the game's exe must be version 1.4.0.525). If you already do, open nvse.log in the game folder: "
                    "it should say that isometric_nv.dll loaded correctly. If it does and you still see this, please post "
                    "isometric.log from the game folder with a bug report.") if NV else (
                    "Fallout 3 Isometric Mod is installed, but its plugin (isometric.dll) is not running, so "
                    "the mod does nothing.\n\nStart the game with FOSE 1.3 beta 2: after the Anniversary Patcher that is "
                    "Fallout3.exe itself (fose_loader.exe then says the version is unknown); an unpatched 1.7.0.3 copy "
                    "starts with fose_loader.exe. If you already do, open fose.log in the game folder: "
                    "it should say that isometric.dll loaded correctly. If it does and you still see this, please post "
                    "isometric.log from the game folder with a bug report.")

def compile_check_script():
    """SCDA bytes of CHECK_SOURCE. Locals: 1 timer (float), 2 warned (short); refs: 1 the GLOB, 2 the MESG."""
    timer, warned, glob = b"f\x01\x00", b"s\x02\x00", b"G\x01\x00"
    seconds = b"X\x0c\x10\x00\x00"                          # GetSecondsPassed, no parameters
    expr = lambda *tokens: b"".join(b" " + t for t in tokens)
    set_ = lambda var, e: ("set", var + struct.pack("<H", len(e)) + e)
    body = [set_(timer, expr(timer, seconds, b"+")),
            ("if", expr(timer, b"8", b">")),
            set_(timer, expr(b"0")),
            ("if", expr(glob, b"0", b"==")),
            ("if", expr(warned, b"0", b"==")),
            ("call", struct.pack("<HHH", 0x1059, 11, 1) + b"r\x02\x00" + bytes(6)),   # ShowMessage, ref 2
            set_(warned, expr(b"1")),
            ("endif", b""), ("else", None),
            set_(warned, expr(b"0")),
            ("endif", b""),
            set_(glob, expr(b"0")),
            ("endif", b"")]
    def jump(i):    # statements between an if/else and its matching else/endif, which the engine skips
        depth = 0
        for j in range(i + 1, len(body)):
            kind = body[j][0]
            if depth == 0 and (kind == "endif" or (kind == "else" and body[i][0] == "if")):
                return j - i - 1
            depth += kind == "if"
            depth -= kind == "endif"
        raise ValueError("unmatched if")
    op = {"set": 0x15, "if": 0x16, "else": 0x17, "endif": 0x19}
    code = b""
    for i, (kind, payload) in enumerate(body):
        if kind == "call": code += payload; continue
        if kind == "if": payload = struct.pack("<HH", jump(i), len(payload)) + payload
        if kind == "else": payload = struct.pack("<H", jump(i))
        code += struct.pack("<HH", op[kind], len(payload)) + payload
    code += b"\x11\x00\x00\x00"                             # End
    begin = struct.pack("<HHHI", 0x10, 6, 0, len(code))      # Begin GameMode: block type 0, block length incl. End
    return b"\x1d\x00\x00\x00" + begin + code               # ScriptName first

def build_check(version):
    """GLOB, MESG, SCPT and QUST records of the not-running warning, each in its own top group."""
    glob = record(b"GLOB", 0x01000808, sub(b"EDID", b"IsoPluginRunning\0") + sub(b"FNAM", b"s") + sub(b"FLTV", struct.pack("<f", 0)), version)
    mesg = record(b"MESG", 0x01000809, sub(b"EDID", b"IsoNotRunningMsg\0") + sub(b"DESC", NOT_RUNNING_TEXT.encode() + b"\0")
                  + sub(b"FULL", NOT_RUNNING_TITLE.encode() + b"\0") + sub(b"INAM", bytes(4)) + sub(b"DNAM", struct.pack("<I", 1)), version)
    scda = compile_check_script()
    var = lambda i, is_int, name: sub(b"SLSD", struct.pack("<I", i) + bytes(12) + bytes([is_int]) + bytes(7)) + sub(b"SCVR", name + b"\0")
    scpt = record(b"SCPT", 0x0100080A, sub(b"EDID", b"IsoCheckScript\0")
                  + sub(b"SCHR", struct.pack("<IIIIHH", 0, 2, len(scda), 2, 1, 1))     # 2 refs, 2 locals, quest script, enabled
                  + sub(b"SCDA", scda) + sub(b"SCTX", CHECK_SOURCE.encode())
                  + var(1, 0, b"timer") + var(2, 1, b"warned")
                  + sub(b"SCRO", struct.pack("<I", 0x01000808)) + sub(b"SCRO", struct.pack("<I", 0x01000809)), version)
    # start game enabled + default script delay (5 s), as the game's own small dialogue quests
    qust = record(b"QUST", 0x0100080B, sub(b"EDID", b"IsoCheckQuest\0") + sub(b"SCRI", struct.pack("<I", 0x0100080A))
                  + sub(b"DATA", struct.pack("<BBHf", 0x11, 0, 0, 0.0)), version)
    return {b"GLOB": glob, b"SCPT": scpt, b"QUST": qust, b"MESG": mesg}

def grup(label, recs):
    return b"GRUP" + struct.pack("<I", 24 + len(recs)) + label + struct.pack("<III", 0, 0, 0) + recs

def build():
    base, version = template()
    shaders = b""
    for i, (name, (r, g, b), fall_off, strength, pulse) in enumerate(SHADERS):
        d = bytearray(base)
        d[0] = 0x08
        struct.pack_into("<I", d, 12, 8)
        d[16:20] = bytes(4)
        fill = PLAYER_FILL if name == "IsoEdgePlayer" else 0.0
        if fill: d[16:20] = bytes((r, g, b, 0))	# a light wash of the edge colour over the body: the edge alone vanished in daylight
        struct.pack_into("<f", d, 52, fall_off)
        d[56:60] = bytes((r, g, b, 0))
        struct.pack_into("<6f", d, 60, 0.3, 0.0, 0.3, 1.0, pulse, 1.5)   # fade in, full, fade out, persist, pulse amplitude and frequency
        struct.pack_into("<2f", d, 84, fill, strength)
        body = sub(b"EDID", name.encode() + b"\0") + sub(b"ICON", b"\0") + sub(b"ICO2", b"\0") + sub(b"NAM7", b"\0") + sub(b"DATA", bytes(d))
        shaders += record(b"EFSH", 0x01000800 + i, body, version)
    imad = build_look_imad(0x01000800 + len(SHADERS))
    check = build_check(version)
    # top groups in Fallout3.esm's order
    groups = [(b"GLOB", check[b"GLOB"]), (b"SCPT", check[b"SCPT"]), (b"QUST", check[b"QUST"]),
              (b"EFSH", shaders), (b"IMAD", imad), (b"MESG", check[b"MESG"])]
    num_records = len(SHADERS) + 1 + len(check)
    header = (sub(b"HEDR", struct.pack("<fII", HEDR_VERSION, num_records + len(groups), 0x800 + num_records))
              + sub(b"CNAM", b"isometric\0") + sub(b"MAST", MASTER.encode() + b"\0") + sub(b"DATA", bytes(8)))
    out = os.path.join(ROOT, OUT_DIR, "Isometric.esp")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out, "wb") as f:
        f.write(record(b"TES4", 0, header) + b"".join(grup(label, recs) for label, recs in groups))
    # Self-check: verify all effect shaders and the classic-look IMAD read back cleanly.
    back = [(dict(subrecords(data))[b"DATA"][56:59]) for _, _, data in records(out, b"EFSH")]
    assert back == [bytes(s[1]) for s in SHADERS], back
    imads = list(records(out, b"IMAD"))
    assert len(imads) == 1 and dict(subrecords(imads[0][2]))[b"EDID"] == b"IsoLookIMAD\0", imads
    sat = struct.unpack("<4f", dict(subrecords(imads[0][2]))[b"\x11IAD"])[1]
    assert abs(sat - LOOK_SCALARS[b"\x11IAD"]) < 1e-5, sat
    # The check script: header sizes agree with the code, and its first if (timer > 8) skips the 10
    # statements up to its endif, counted as the game's compiler counts them (an inner if..endif is 1 + its own).
    scpt = dict(subrecords(next(records(out, b"SCPT"))[2]))
    scda, schr = scpt[b"SCDA"], struct.unpack("<IIIIHH", scpt[b"SCHR"])
    assert schr[2] == len(scda) and schr[1] == 2 and schr[4] == 1, schr
    assert struct.unpack("<I", scda[10:14])[0] == len(scda) - 14, "block length"
    assert scda[14:17] == b"\x15\x00\x11" and scda[35:41] == b"\x16\x00\x0c\x00\x0a\x00", scda[:48].hex(" ")
    assert scda.endswith(b"\x19\x00\x00\x00\x11\x00\x00\x00")
    quest = dict(subrecords(next(records(out, b"QUST"))[2]))
    assert struct.unpack("<I", quest[b"SCRI"])[0] == 0x0100080A and quest[b"DATA"][0] & 1
    # The game takes the master list and header version from TES4, and the plugin looks for each record by its
    # local id under the esp's load index, which is 01 here because the esp has exactly one master.
    with open(out, "rb") as f:
        head = f.read(24)
        tes4 = list(subrecords(f.read(struct.unpack("<I", head[4:8])[0])))
    masters = [v.rstrip(b"\0").decode() for k, v in tes4 if k == b"MAST"]
    hedr = struct.unpack("<f", dict(tes4)[b"HEDR"][:4])[0]
    assert masters == [MASTER] and abs(hedr - HEDR_VERSION) < 1e-6, (masters, hedr)
    print(f"{out}: masters {masters}, header version {hedr:.2f}")
    found = {}
    for label, _ in groups:
        for form, _, data in records(out, label):
            subs = dict(subrecords(data))
            found[form] = label
            edid = subs[b"EDID"].rstrip(b"\0").decode()
            print(f"  {label.decode()} {form:08X} {edid:18s} {len(data):5d} bytes  "
                  + " ".join(f"{k.decode()} {len(subs[k])}" for k in (b"DATA", b"DNAM", b"SCDA", b"FLTV") if k in subs))
    want = {0x01000800 + i: b"EFSH" for i in range(len(SHADERS))}
    want.update({0x01000807: b"IMAD", 0x01000808: b"GLOB", 0x01000809: b"MESG", 0x0100080A: b"SCPT", 0x0100080B: b"QUST"})
    assert found == want, found
    print(f"Isometric.esp built: {len(SHADERS)} effect shaders + IsoLookIMAD (sat {sat:.2f}) + not-running check ({len(scda)} bytes of script)")

if __name__ == "__main__":
    build()
