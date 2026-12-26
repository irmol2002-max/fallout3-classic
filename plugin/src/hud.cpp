// The bottom bar, laid out like Fallout 1's and drawn in Fallout 3's HUD style: a message log, the
// action points as a row of lights, health, the weapon in hand, and buttons for the inventory, the
// character sheet, the map and for ending a turn. The game's own HUD parts are not drawn. Its layout is in the HUD's menu
// file (the "IsoBar" block that tools/build_menus.py adds to hud_main_menu.xml); this file fills it
// and handles the mouse on it. Positions are read back from the layout, so they live in one place.
#include "iso.h"
#include "fose/GameTiles.h"
#include "fose/GameMenus.h"
#include "fose/GameInterface.h"
#include <deque>
#include <set>
#include <map>
#include <vector>

// Engine: HUD menu object 0x010762B4 (its root tile at +4), Tile::GetValue 0x00BECF40 (see main.cpp).
static Tile* HudRoot()
{
	UInt8* hud = *(UInt8**)G(0x010762B4, 0x011D96C0);
	return hud ? *(Tile**)(hud + 4) : nullptr;
}

// The optional Fallout 1-style interface, a separate download: metal pictures alone in
// Data\textures\interface\isometric\classic. With them there the HUD file's metal blocks (IsoBarClassic,
// IsoAimClassic, IsoHeadClassic; their children have the plain ones' names) are used in place of the plain
// ones; deleting the folder brings the plain look back. Looked for once, at the first use.
bool Classic()
{
	static int found = -1;
	if (found < 0)
	{
		found = GetFileAttributesA((g_gameDir + "Data\\textures\\interface\\isometric\\classic\\bar.dds").c_str()) != INVALID_FILE_ATTRIBUTES;
		Log("hud: Fallout 1-style interface add-on %s", found ? "found: the metal bar, aim panel and head frame" : "not installed");
	}
	return found != 0;
}

// A part of the mod's in the look in use: the full Fallout 1 interface's (its HUD file alone has those), the metal
// add-on's or the plain one.
static Tile* Look(const char* part)
{
	Tile* root = HudRoot();
	return root ? root->GetChild((std::string(part) + (Fo1() ? "Fo1" : Classic() ? "Classic" : "")).c_str()) : nullptr;
}
static Tile* Bar() { return Look("IsoBar"); }
static Tile* Aim() { return Look("IsoAim"); }

// Fallout 3's own HUD parts that the bar replaces are not drawn while the mode is on: the health bar
// with its compass, the action point bar with the ammunition count, the "E) Open" prompt, the
// enemy's health bar, the crosshair, and the sneak, radiation and experience meters (the bar
// shows SNEAK and RAD, and its log reports experience gained). Called every frame just before the menus are drawn. It sets the "not drawn"
// bit of each part's scene node (tile +0x2C, node flags +0x30); the parts' own "visible" values are
// left alone, because on these the game keeps flags in them (seen with "!hudtree").
void HudBeforeDraw()
{
	static bool hiding = false;
	Tile* root = HudRoot();
	if (!root) return;
	if (Tile* hint = root->GetChild("IsoFpHint"))
		if (hint->GN(niNode, node) && Trait(hint, kTileValue_visible) != 0)
			*(UInt32*)((UInt8*)hint->GN(niNode, node) + 0x30) &= ~1u;
	if (!g_iso && !hiding) return;
	// From DDTIcon on, New Vegas's own (damage threshold icons by the old bars, the ammo type, the condition arrows);
	// its hardcore needs (HardcoreMode) stay, the bar has no place for them. The icons and the ammo type come back
	// as their visible trait has them (shown only now and then); the older parts have no such trait in the file.
	int i = 0;
	for (const char* name : { "HitPoints", "ActionPoints", "Info", "EnemyHealth", "ReticleCenter", "SneakMeter", "RadiationMeter", "XPMeter",
		"CNDArrows", "DDTIcon", "DDTIconAP", "DDTIconEnemy", "DDTIconEnemyAP", "AmmoTypeLabel" })
	{
		Tile* part = root->GetChild(name);
		UInt8* node = part ? (UInt8*)part->GN(niNode, node) : nullptr;
		if (++i, !node) continue;
		UInt32* flags = (UInt32*)(node + 0x30);
		*flags = g_iso || i > 9 && Trait(part, kTileValue_visible) == 0 ? *flags | 1 : *flags & ~1u;
	}
	// Opening the Pip-Boy sets the same bit on the bar's node, and the game only clears it again some
	// seconds after the Pip-Boy has closed (logged 2026-11-18: flags 8000E -> 8000F, traits unchanged).
	// Only while the bar is meant to be seen: hiding it (visible 0) sets the same bit.
	Tile* bar = g_iso ? Bar() : nullptr;
	if (bar && bar->GN(niNode, node) && Trait(bar, kTileValue_visible) != 0) *(UInt32*)((UInt8*)bar->GN(niNode, node) + 0x30) &= ~1u;
	hiding = g_iso;
	// The quest pop-ups and the place name go to the bar's log (HudCornerTick), as Fallout 1 printed
	// them there: their corners are not drawn while the mode is on.
	// So does the game's message box ("Messages"): most messages are caught before they reach it
	// (main.cpp's OnUIMessage), but some arrive another way ("Raider Torso Crippled", with the Vault Boy).
	// Over a Pip-Boy page the bar is hidden, and the box is left to the game.
	static bool cornersHidden = false;
	bool page = MenuVisible(kMenuType_Inventory) || MenuVisible(kMenuType_Stats) || MenuVisible(kMenuType_Map);
	for (const char* name : { "QuestReminder", "Region_Location", "Messages" })
	{
		Tile* corner = root->GetChild(name);
		if (corner && corner->GN(niNode, node) && (g_iso || cornersHidden))
		{
			bool hide = g_iso && !(page && !strcmp(name, "Messages"));
			UInt32* flags = (UInt32*)((UInt8*)corner->GN(niNode, node) + 0x30);
			*flags = hide ? *flags | 1 : *flags & ~1u;
		}
	}
	cornersHidden = g_iso;
}

// What the game's hidden parts would have shown: health as numbers, and the weapon in hand with its
// ammunition count, which is read from the game's own (hidden) text so that it is exactly what the
// game would show.
static std::string AmmoText()	// "8/36", or nothing
{
	Tile* root = HudRoot();
	if (Tile* points = root ? root->GetChild("ActionPoints") : nullptr)
		for (tList<Tile::ChildNode>::Iterator it = points->childList.Begin(); !it.End(); ++it)
		{
			Tile::Value* value = *it && it->child ? it->child->GetValue(kTileValue_string) : nullptr;
			Tile::Value* shown = value ? it->child->GetValue(kTileValue_visible) : nullptr;
			if (value && value->str && strchr(value->str, '/') && (!shown || shown->num != 0)) return value->str;
		}
	return "";
}

static std::string Stats(std::string* weapon)
{
	TESObjectREFR* player = PlayerCharacter::GetSingleton();
	Tile* root = HudRoot();
	if (!player || !root) return "";
	char text[64];
	float health = ActorValue(player, 16), share = (float)Condition("GetHealthPercentage", player);
	sprintf(text, g_actionMode ? "HP %.0f/%.0f" : "HP %.0f/%.0f  AC %d", health, share > 0.01f ? health / share : health, CombatPlayerAC());
	std::string stats = text;
	*weapon = CombatWeaponName(player).substr(0, 16);
	std::string ammo = AmmoText();
	if (!ammo.empty()) *weapon += " " + ammo;
	char cost[32] = "";
	if (!g_actionMode) sprintf(cost, "  (%.0f AP)", CombatAttackAP(player));	// Fallout 1's hand slot showed what using it cost
	*weapon += cost;
	return stats;
}

// Rounds the player has for the weapon in hand, in it and in reserve together, from the same hidden
// text ("8/36"); -1 when the game shows no count (fists, a blade).
int HudAmmo()
{
	int loaded = 0, reserve = 0;
	if (sscanf(AmmoText().c_str(), "%d/%d", &loaded, &reserve) != 2) return -1;
	return loaded + (std::max)(reserve, 0);	// the reserve can read negative ("12/-12" after the rounds were taken away by script)
}

float Trait(Tile* tile, UInt32 id) { return ((float (__thiscall*)(Tile*, UInt32))G(0x00BECF40, 0x00A011B0))(tile, id); }
void SetNumber(Tile* tile, UInt32 id, float value) { CALL_MEMBER_FN(tile, SetFloatValue)(id, value, true); }

// Text is set only when it changes: the game lays the text out again on every set.
void SetText(Tile* parent, const char* name, const std::string& text)
{
	static std::map<Tile*, std::string> shown;
	Tile* tile = parent->GetChild(name);
	if (!tile || shown.count(tile) && shown[tile] == text) return;
	shown[tile] = text;
	CALL_MEMBER_FN(tile, SetStringValue)(kTileValue_string, text.c_str(), true);
}

static std::deque<std::string> g_events;	// the last things that happened, newest last
// How many characters fit across the bar's log (about 700 units, up to the buttons) in the HUD's font.
// shortcut: a count of characters, not their real widths (the font is not monospaced): the limit leaves
// room for a line of wide letters. Measure the text if lines still run over or break too early.
static size_t BarChars() { return Fo1() ? 27 : Classic() ? 40 : 44; }	// the metal bar's log screen is narrower (about 550 units), Fallout 1's narrower still

// A message for the bar's log. One too long for the screen goes on to the next line, broken at a space
// (it ran on over the weapon's screen before, user 2026-11-23).
void HudLog(const char* text)
{
	static std::string last;
	if (last == text) return;
	last = text;
	std::string rest = text;
	// The game's texts use the typewriter's curly quotes and dashes (Windows-1252: "Dads holotapes"),
	// which the bar's fonts do not have: they drew as a box. Put as plain ones.
	for (char& c : rest)
	{
		unsigned char u = (unsigned char)c;
		c = u == '\n' ? ' ' :	// a hint's own line breaks are for its narrower box
			u == 0x91 || u == 0x92 ? 39 : u == 0x93 || u == 0x94 ? 34 : u == 0x96 || u == 0x97 ? '-' : u == 0x85 ? '.' : c;	// 39, 34: the plain quotes
	}
	const size_t limit = BarChars();
	while (!rest.empty())
	{
		size_t cut = rest.size();
		if (cut > limit)
		{
			cut = rest.rfind(' ', limit);
			if (cut == std::string::npos || cut < limit / 2) cut = limit;	// one long word: cut it
		}
		g_events.push_back(rest.substr(0, cut));
		if (g_events.size() > 6) g_events.pop_front();
		rest.erase(0, rest.find_first_not_of(' ', cut) == std::string::npos ? rest.size() : rest.find_first_not_of(' ', cut));
	}
}

// The live line is one line: a name too long for it is shortened ("Sergeant Benja... - click to walk up
// and use"), and what is still too long is cut.
static std::string FitStatus(std::string status)
{
	const size_t limit = BarChars();
	if (status.size() <= limit) return status;
	size_t dash = status.find(" - ");
	if (dash != std::string::npos && status.size() - dash + 6 <= limit)
		return status.substr(0, limit - (status.size() - dash) - 3) + "..." + status.substr(dash);
	return status.substr(0, limit - 3) + "...";
}

static const char* g_pending = nullptr;	// a button's console line, run on the next tick
static int g_dataPage = 1;				// the page the Data button is to open on (0 local map, 1 world map, 2 quests, 3 notes, 4 radio); -1 the last one

// A button of the bar and what it does. TapKey takes DirectInput key codes: 59 to 61 are F1 to F3,
// the game's own keys for the three Pip-Boy pages.
static const struct { const char* tile; const char* line; } kButtons[] = {
	{ "IsoBtnInv", "TapKey 60" },	// F2: items
	{ "IsoBtnCha", "TapKey 59" },	// F1: stats
	{ "IsoBtnMap", "TapKey 61" },	// F3: data
	{ "IsoBtnPip", "TapKey 61" },	// (the last three are only on Fallout 1's bar)
	{ "IsoBtnOpt", "TapKey 1" },	// Esc: the pause menu
	{ "IsoBtnReload", "TapKey 19" },	// R
	{ "IsoBtnFirst", nullptr },		// switch to first person for tight navigation
	{ "IsoBtnEnd", nullptr },		// end the turn
};

// Mouse at (x, y) in window pixels, the window clientHeight pixels high. True when the cursor is on
// the bar, so that the click is not also a walk or attack order.
// Which of a panel's buttons is at (ux, uy) in interface units, lighting it up; -1 for none.
// *onPanel: the point is on the panel at all.
static int ButtonAt(Tile* panel, const std::vector<std::string>& names, float ux, float uy, bool* onPanel)
{
	float bx = ux - Trait(panel, kTileValue_x), by = uy - Trait(panel, kTileValue_y);
	*onPanel = Trait(panel, kTileValue_visible) != 0 && bx >= 0 && by >= 0
		&& bx <= Trait(panel, kTileValue_width) && by <= Trait(panel, kTileValue_height);
	int at = -1;
	for (size_t i = 0; i < names.size(); ++i)
	{
		Tile* tile = panel->GetChild(names[i].c_str());
		if (!tile) continue;
		float tx = bx - Trait(tile, kTileValue_x), ty = by - Trait(tile, kTileValue_y);
		bool over = *onPanel && Trait(tile, kTileValue_visible) != 0 && tx >= 0 && ty >= 0
			&& tx <= Trait(tile, kTileValue_width) && ty <= Trait(tile, kTileValue_height);
		if (Tile* glow = tile->GetChild("over"))	// the button lights up under the pointer
			if ((Trait(glow, kTileValue_alpha) != 0) != over) SetNumber(glow, kTileValue_alpha, !over ? 0.0f : Fo1() ? 255.0f : 70.0f);
		if (over) at = (int)i;
	}
	return at;
}

static float g_clientHeight = 720;	// window height in pixels, last seen by the mouse code
static const int kAimRows = 6;

// The bar lies over this point of the window (pixels).
bool HudCovers(float x, float y)
{
	bool on = false;
	if (Tile* bar = Bar()) ButtonAt(bar, {}, x * 960 / g_clientHeight, y * 960 / g_clientHeight, &on);
	return on;
}

bool HudMouse(float x, float y, float clientHeight, bool pressed)
{
	Tile* bar = g_iso ? Bar() : nullptr;
	if (!bar || clientHeight <= 0) return false;
	g_clientHeight = clientHeight;
	float units = 960 / clientHeight;	// the interface is laid out 960 units high
	// The aimed-shot panel, while it is open, takes every click: a body part fires, anywhere else closes it.
	Tile* aim = Aim();
	if (aim && Trait(aim, kTileValue_visible) != 0)
	{
		static std::vector<std::string> rows;
		if (rows.empty()) for (int i = 0; i < kAimRows; ++i) rows.push_back("IsoAimRow" + std::to_string(i));
		bool onPanel;
		int row = ButtonAt(aim, rows, x * units, y * units, &onPanel);
		if (pressed && row >= 0) CombatAimChoose(row);
		else if (pressed) CombatAimCancel();
		return true;
	}
	if (Trait(bar, kTileValue_visible) == 0) return false;
	static std::vector<std::string> names;
	if (names.empty()) for (const auto& button : kButtons) names.push_back(button.tile);
	bool onBar;
	int at = ButtonAt(bar, names, x * units, y * units, &onBar);
	if (at >= 0 && pressed)
	{
		g_dataPage = !Fo1() ? 1 : !strcmp(kButtons[at].tile, "IsoBtnMap") ? 0 : 2;	// Fallout 1: MAP is the automap, PIP opens on the quests
		if (kButtons[at].line) g_pending = kButtons[at].line;
		else if (!strcmp(kButtons[at].tile, "IsoBtnFirst")) IsoToggleFirstPerson(true);
		else CombatEndTurn();
	}
	return onBar;
}

// Buttons under a flat Pip-Boy page for its three pages: another page is one click away instead of closing
// the Pip-Boy and opening it again (user, 2026-12-17). The game draws no HUD over a page, so they are their
// own menu file (tools/build_menus.py), read into each page as it opens by the game's own XML reader
// (Tile::ReadXML 0x00BF37B0, the one FOSE's GameTiles.cpp names), into its GLOW_BRANCH. They press the
// pages' own keys, as the bar's buttons do. The open page's button has a box round it, the one under the
// pointer a fainter one. Hidden on the 3D Pip-Boy, which has its own buttons.
static const struct { const char* tile; UInt32 page; const char* line; } kTabs[] = {
	{ "IsoTabStats", kMenuType_Stats, "TapKey 59" }, { "IsoTabItems", kMenuType_Inventory, "TapKey 60" }, { "IsoTabData", kMenuType_Map, "TapKey 61" },
	{ "IsoTabDone", 0, "TapKey 15" } };	// Tab puts the Pip-Boy away (the full Fallout 1 interface's DONE)

static void PipTabsTick()
{
	static bool wasDown = false;
	bool down = GetForegroundWindow() == g_hwnd && (GetAsyncKeyState(VK_LBUTTON) & 0x8000);
	bool pressed = down && !wasDown;
	wasDown = down;
	static Tile* failed = nullptr;	// the page the file could not be read into (not tried again, nor logged)
	for (const auto& page : kTabs)
	{
		Menu* menu = page.page && MenuVisible(page.page) ? (Menu*)InterfaceManager::GetMenuByType(page.page) : nullptr;
		Tile* root = menu ? (Tile*)menu->GN(tileMenu, tile) : nullptr;
		Tile* glow = root ? root->GetChild("GLOW_BRANCH") : nullptr;
		if (!glow) continue;
		Tile* tabs = glow->GetChild("IsoPipTabs");
		if (!tabs && g_flatPipboy && failed != glow)
		{
			((Tile* (__thiscall*)(Tile*, const char*))G(0x00BF37B0, 0x00A01B00))(glow, "Data\\Menus\\isometric\\pip_tabs.xml");
			tabs = glow->GetChild("IsoPipTabs");
			if (!tabs) failed = glow;
			Log("pip-boy: page buttons %s", tabs ? "read in" : "not read: Data\\Menus\\isometric\\pip_tabs.xml missing?");
		}
		if (!tabs) continue;
		if ((Trait(tabs, kTileValue_visible) != 0) != g_flatPipboy) SetNumber(tabs, kTileValue_visible, g_flatPipboy ? 1.0f : 0.0f);
		RECT client;
		POINT cursor;
		if (!g_flatPipboy || !GetClientRect(g_hwnd, &client) || client.bottom <= 0 || !GetCursorPos(&cursor) || !ScreenToClient(g_hwnd, &cursor)) continue;
		float units = 960.0f / client.bottom;	// the page's place is in units of a screen 960 high (main.cpp's PlacePipboyPages)
		float bx = cursor.x * units - Trait(root, kTileValue_x) - Trait(glow, kTileValue_x) - Trait(tabs, kTileValue_x);
		float by = cursor.y * units - Trait(root, kTileValue_y) - Trait(glow, kTileValue_y) - Trait(tabs, kTileValue_y);
		for (const auto& tab : kTabs)
		{
			Tile* button = tabs->GetChild(tab.tile);
			if (!button || Trait(button, kTileValue_visible) == 0) continue;
			float tx = bx - Trait(button, kTileValue_x), ty = by - Trait(button, kTileValue_y);
			bool over = tx >= 0 && ty >= 0 && tx <= Trait(button, kTileValue_width) && ty <= Trait(button, kTileValue_height);
			bool open = tab.page == page.page;
			float alpha = open ? 255.0f : over ? 120.0f : 0.0f;
			if (Tile* box = button->GetChild("box"))
				for (const char* side : { "top", "bottom", "left", "right" })
					if (Tile* line = box->GetChild(side))
						if (Trait(line, kTileValue_alpha) != alpha) SetNumber(line, kTileValue_alpha, alpha);
			if (Tile* lit = button->GetChild("over"))
				if ((Trait(lit, kTileValue_alpha) != 0) != (open || over)) SetNumber(lit, kTileValue_alpha, open || over ? 255.0f : 0.0f);
			if (over && pressed && !open)
			{
				Log("pip-boy: %s button", tab.tile);
				g_pending = tab.line;
				g_dataPage = Fo1() ? -1 : 1;
			}
		}
	}
}

// The pad's shoulders: from the open Pip-Boy page to the one before (-1) or after it (1). False: no flat page is open.
bool HudPageStep(int way)
{
	for (int i = 0; g_flatPipboy && i < 3; ++i)
	{
		if (!MenuVisible(kTabs[i].page)) continue;
		g_pending = kTabs[(i + way + 3) % 3].line;
		g_dataPage = Fo1() ? -1 : 1;
		return true;
	}
	return false;
}

// The aimed-shot panel (the "IsoAim" block of the HUD file): shown while the combat code has it open.
static void AimPanelTick()
{
	Tile* panel = Aim();
	if (!panel) return;
	std::string title;
	std::vector<std::pair<std::string, int>> rows;
	bool open = g_iso && CombatAimPanel(&title, &rows);
	bool was = Trait(panel, kTileValue_visible) != 0;
	SetNumber(panel, kTileValue_visible, open ? 1.0f : 0.0f);
	if (!open) return;
	static std::string wide;	// a title that ran past the panel ("Super Mutant Behemoth"): the name alone does
	SetText(panel, "IsoAimTitle", title == wide ? title.substr(strlen("Aimed shot at ")) : title);
	if (Tile* head = panel->GetChild("IsoAimTitle")) if (Trait(head, kTileValue_width) > Trait(panel, kTileValue_width) - 72) wide = title;	// 36 at each side
	float units = 960 / g_clientHeight;
	for (int i = 0; i < kAimRows; ++i)
	{
		Tile* row = panel->GetChild(("IsoAimRow" + std::to_string(i)).c_str());
		if (!row) continue;
		bool used = i < (int)rows.size();
		SetNumber(row, kTileValue_visible, used ? 1.0f : 0.0f);
		if (!used) continue;
		SetText(row, "part", rows[i].first);
		SetText(row, "hit", std::to_string(rows[i].second) + "%");
		if (!was)	// for tests that drive the mouse: where each row is in the window
			Log("aim panel: row %d %s %d%% at %.0f %.0f", i, rows[i].first.c_str(), rows[i].second,
				(Trait(panel, kTileValue_x) + Trait(row, kTileValue_x) + Trait(row, kTileValue_width) / 2) / units,
				(Trait(panel, kTileValue_y) + Trait(row, kTileValue_y) + Trait(row, kTileValue_height) / 2) / units);
	}
}

// The player's own ring, and in a fight on the player's turn a thin ring as far out as the action points
// left would carry them in a straight line (a walk round something costs more). main.cpp draws them on
// the floor. Only in a fight or while the highlight key is held (user, 2026-12-16).
static void RingTick(bool show)
{
	TESObjectREFR* player = PlayerCharacter::GetSingleton();
	float reach = CombatWalkBudget();	// game units; 0 on an enemy's turn, -1 outside a fight
	show = show && player && (reach >= 0 || HighlightKeyHeld() || Condition("IsInCombat", player) != 0);
	IsoRingWanted(show, show && reach > 34 ? reach : 0);
}

// Every tick: what the bar shows. status = the live line (whose turn it is, or what is under the cursor).
// The text a tile and its children show (visible ones only), in order. A run of one-letter children
// is one word drawn a letter at a time (the quest-added title types itself out): joined, not split.
static void ShownTexts(Tile* tile, std::vector<std::string>& out, int depth = 0)
{
	if (!tile || depth > 8) return;
	Tile::Value* shown = tile->GetValue(kTileValue_visible);
	if (shown && shown->num == 0) return;
	Tile::Value* text = tile->GetValue(kTileValue_string);
	if (text && text->str && text->str[0] && strcmp(text->str, " ")) out.push_back(text->str);
	std::string letters;
	for (tList<Tile::ChildNode>::Iterator it = tile->childList.Begin(); !it.End(); ++it)
	{
		if (!*it || !it->child) continue;
		std::vector<std::string> inner;
		ShownTexts(it->child, inner, depth + 1);
		Tile::Value* one = it->child->GetValue(kTileValue_string);
		if (inner.size() <= 1 && one && one->str && strlen(one->str) == 1)
		{
			// The letter tiles are kept from one title to the next: a shorter title leaves the longer
			// one's last letters in place with alpha 0 ("TAKE IT BACK! LIFE" after "THE WATERS OF LIFE").
			// So only letters that are showing count; a title fading in or out (all at 0) reads as nothing.
			Tile::Value* alpha = it->child->GetValue(kTileValue_alpha);
			if (!alpha || alpha->num > 0) letters.insert(0, one->str);	// the list runs last letter first
			continue;
		}
		if (!letters.empty()) { out.push_back(letters); letters.clear(); }
		out.insert(out.end(), inner.begin(), inner.end());
	}
	while (!letters.empty() && letters.back() == ' ') letters.pop_back();
	while (!letters.empty() && letters.front() == ' ') letters.erase(0, 1);
	if (!letters.empty()) out.push_back(letters);
}

// The quest pop-ups and the place name, to the bar's log: one line per corner ("Quest added: NAME"),
// logged once it has stayed the same for 0.7 s (the title types itself out first), and again only
// after it has gone.
static void HudCornerTick(Tile* root)
{
	struct Seen { DWORD since; bool logged; };
	static std::map<std::string, Seen> seen;
	DWORD now = GetTickCount();
	std::map<std::string, bool> lines;	// what is shown now; true = a quest reminder
	float ap, maxAP;
	bool playersTurn, fighting = CombatState(&ap, &maxAP, &playersTurn);
	bool page = MenuVisible(kMenuType_Inventory) || MenuVisible(kMenuType_Stats) || MenuVisible(kMenuType_Map);
	if (g_iso)
		for (const char* name : { "QuestReminder", "Region_Location", "Messages" })
			if (Tile* corner = strcmp(name, "Messages") || !page ? root->GetChild(name) : nullptr)
				for (tList<Tile::ChildNode>::Iterator it = corner->childList.Begin(); !it.End(); ++it)
				{
					std::vector<std::string> parts;
					if (*it && it->child) ShownTexts(it->child, parts);
					std::string line;
					for (const std::string& part : parts) line += (line.empty() ? "" : ": ") + part;
					// In a fight the combat code reports crippled limbs itself ("Raider's torso is crippled.").
					if (fighting && line.find("Crippled") != std::string::npos) continue;
					if (!line.empty()) lines[line] = !strcmp(name, "QuestReminder");
				}
	for (auto it = seen.begin(); it != seen.end();)
		it = lines.count(it->first) ? std::next(it) : seen.erase(it);
	for (const auto& shown : lines)
	{
		const std::string& line = shown.first;
		Seen& s = seen.insert({ line, Seen{ now, false } }).first->second;
		if (s.logged || now - s.since < 700) continue;
		s.logged = true;
		// Part of a line logged in the last 10 s (the title stays on after its "Quest added" heading goes).
		// A quest reminder is good for five minutes: with three objectives open the game shows them in
		// turn, each every 30 s, and they pushed everything else off the bar's four lines (Tranquility
		// Lane, 2026-11-24: "Find Dad." 52 times in an hour).
		static std::deque<std::pair<std::string, DWORD>> recent;	// line, good until
		for (auto it = recent.begin(); it != recent.end();) it = (int)(now - it->second) > 0 ? recent.erase(it) : std::next(it);
		bool repeat = false;
		for (auto& r : recent) repeat = repeat || r.first.find(line) != std::string::npos;
		if (repeat) continue;
		recent.push_back({ line, now + (shown.second ? 300000 : 10000) });
		Log("hud: corner text '%s'", line.c_str());
		HudLog(line.c_str());
	}
}

// ---- Speech over heads ---------------------------------------------------------------------------
// Fallout 1 wrote what people said in passing over their heads. The game has the words: with its
// general subtitles on, each such line goes to the HUD's Subtitles box ("justify_center_text", one line
// at a time). Each new line is taken from there and floated over its speaker ("IsoFloat0..3" in the HUD
// file) for a time that goes by its length; the game's own box is kept off screen. A line whose speaker
// is not found near by (a radio, an intercom) goes to the bar's log instead.
bool g_floatText = true;	// isometric.ini [Interface] FloatText
struct FloatLine { UInt32 speaker; std::string text; DWORD until; };
static FloatLine g_float[4];

// Who says it: the game writes "Name: words" for some lines and the bare words for others, so the one
// near by who is talking now (the game's own IsTalking), the name's owner first if there is a name.
static TESObjectREFR* Speaker(std::string* text)
{
	size_t colon = text->find(": ");
	std::string name = colon != std::string::npos && colon < 40 ? text->substr(0, colon) : "";
	TESObjectREFR* named = nullptr, *talking = nullptr;
	for (TESObjectREFR* a : NearbyActors())
	{
		// Within earshot only (2500 units): a loudspeaker's words were put over a captive 7000 units off who
		// happened to be talking, and showed nowhere (Project Purity, 2026-11-24).
		TESObjectREFR* player = PlayerCharacter::GetSingleton();
		if (hypotf(a->posX - player->posX, a->posY - player->posY) > 2500) break;	// nearest first: the rest are further
		bool isNamed = !name.empty() && name == RefName(a), talks = Condition("IsTalking", a) != 0;
		if (isNamed && talks) { named = a; break; }
		if (isNamed && !named) named = a;
		if (talks && !talking) talking = a;
	}
	if (named) text->erase(0, colon + 2);	// the name is over whose head it is
	return named ? named : name.empty() ? talking : nullptr;
}

void HudFloat(UInt32 speaker, const char* words)
{
	FloatLine* slot = &g_float[0];
	for (FloatLine& f : g_float)
	{
		if (f.speaker == speaker) { slot = &f; break; }
		if (f.until < slot->until) slot = &f;	// else the oldest
	}
	// Fallout 1 left a line up longer the longer it was.
	*slot = { speaker, words, GetTickCount() + (std::min)(9000UL, 2500UL + 60UL * (DWORD)strlen(words)) };
}

static void FloatTick(Tile* root, bool show)
{
	static bool asked = false;
	static float ownX = 0;
	static std::string last;
	Tile* box = root->GetChild("Subtitles");
	Tile* line = box ? box->GetChild("justify_center_text") : nullptr;
	DWORD now = GetTickCount();
	bool on = g_floatText && g_iso;
	// The game's setting "bGeneralSubtitles:GamePlay": its value byte, found through the name string as
	// the Pip-Boy one was (object 0x01075A24, set up at 0x00CE6710). The player's own choice is put back
	// when the mode goes off.
	UInt8* subtitles = (UInt8*)G(0x01075A28, 0x011D892C);
	static const UInt8 own = *subtitles;
	*subtitles = on ? 1 : own;
	// And "bDialogueSubtitles:GamePlay" (object 0x01075A30, set up at 0x00CE66F0): in a conversation
	// without a talking head the game's dialogue screen shows what the other one says only with it on.
	UInt8* dialogue = (UInt8*)G(0x01075A34, 0x011D8938);
	static const UInt8 ownDialogue = *dialogue;
	*dialogue = g_iso ? 1 : ownDialogue;
	if (on && !asked)
	{
		asked = true;
		if (box) ownX = Trait(box, kTileValue_x);
	}
	if (box && asked) SetNumber(box, kTileValue_x, on ? -5000.0f : ownX);
	Tile::Value* text = on && line ? line->GetValue(kTileValue_string) : nullptr;
	Tile::Value* visible = line ? line->GetValue(kTileValue_visible) : nullptr;
	std::string said = text && text->str && visible && visible->num != 0 ? text->str : "";
	while (!said.empty() && said.back() == ' ') said.pop_back();
	if (said != last)
	{
		last = said;
		if (!said.empty())
		{
			std::string words = said;
			TESObjectREFR* who = Speaker(&words);
			Log("float: '%s' by %08X %s", said.c_str(), who ? who->refID : 0, who ? RefName(who) : "(nobody near: to the bar)");
			if (!who) HudLog(said.c_str());
			else HudFloat(who->refID, words.c_str());
		}
	}
	RECT client;
	bool screen = show && on && GetClientRect(g_hwnd, &client) && client.bottom > 0;
	static int placedCount;	// lines placed this frame (see below)
	placedCount = 0;
	for (int i = 0; i < 4; ++i)
	{
		char name[16];
		sprintf(name, "IsoFloat%d", i);
		Tile* tile = root->GetChild(name);
		if (!tile) continue;
		FloatLine& f = g_float[i];
		TESForm* form = screen && f.speaker && (int)(f.until - now) > 0 ? LookupFormByID(f.speaker) : nullptr;
		TESObjectREFR* who = form ? (TESObjectREFR*)form : nullptr;
		UInt8* scene = who && who->parentCell == PlayerCharacter::GetSingleton()->parentCell ? SceneNode(who) : nullptr;
		POINT at;
		float top[3];
		if (scene)
		{
			// Over the head: the head bone if it has one, else twice the height of the bound's middle.
			UInt8* head = FindBone(scene, "Bip01 Head");
			float* bound = *(float**)(scene + 0x20);
			top[0] = who->posX; top[1] = who->posY;
			top[2] = head ? *(float*)(head + 0x94) + 22 : bound ? who->posZ + 2 * (bound[2] - who->posZ) : who->posZ + 120;
		}
		bool shown = scene && WorldToScreen(top, &at);
		char shadowName[24];
		sprintf(shadowName, "IsoFloatShadow%d", i);
		Tile* shadow = root->GetChild(shadowName);	// the same words in black, behind and a little down and right
		SetNumber(tile, kTileValue_visible, shown ? 1.0f : 0.0f);
		if (shadow) SetNumber(shadow, kTileValue_visible, shown ? 1.0f : 0.0f);
		if (!shown) { if (!form) f.speaker = 0; continue; }
		SetText(root, name, f.text);
		float units = 960.0f / client.bottom;
		float height = Trait(tile, kTileValue_height), x = at.x * units, y = at.y * units - height - 6;
		// Two speakers side by side: a line that would lie over one already placed this frame goes above it
		// (two Super Mutants' taunts printed over each other in Vault 87, 2026-11-24). Lines are centred and
		// at most 380 wide.
		static float placed[4][3];	// x, top, bottom of the lines placed so far this frame
		for (bool moved = true; moved;)
		{
			moved = false;
			for (int k = 0; k < placedCount; ++k)
				if (fabsf(placed[k][0] - x) < 380 && y < placed[k][2] + 2 && y + height > placed[k][1] - 2)
				{
					y = placed[k][1] - height - 4;
					moved = true;
				}
		}
		placed[placedCount][0] = x; placed[placedCount][1] = y; placed[placedCount][2] = y + height;
		++placedCount;
		SetNumber(tile, kTileValue_x, x);
		SetNumber(tile, kTileValue_y, y);
		if (shadow)
		{
			SetText(root, shadowName, f.text);
			SetNumber(shadow, kTileValue_x, x + 2);
			SetNumber(shadow, kTileValue_y, y + 2);
		}
	}
}

// The quest tracker under the minimap: the quest's name, its objective (a line in front, as a list),
// and how far its target is. The back and the lines follow the text's laid-out heights.
static void QuestLogTick(bool shown)
{
	Tile* log = HudRoot()->GetChild("IsoQuest");
	if (!log) return;
	std::string quest, objective;
	float distance;
	const float* box = MinimapBox();
	RECT client;
	shown = shown && g_questLog && box && MinimapObjective(&quest, &objective, &distance) && GetClientRect(g_hwnd, &client) && client.bottom > 0;
	SetNumber(log, kTileValue_visible, shown ? 1.0f : 0.0f);
	if (!shown) return;
	char far_[32] = "";
	if (distance >= 0)
		distance / 70 < 1000 ? sprintf(far_, "%.0f m", distance / 70) : sprintf(far_, "%.1f km", distance / 70000);
	SetText(log, "title", quest.empty() ? "Current objective" : quest);
	SetText(log, "goal", "- " + objective);
	SetText(log, "far", far_);
	Tile* title = log->GetChild("title"), *goal = log->GetChild("goal"), *away = log->GetChild("far");
	if (!title || !goal || !away) return;
	float y = 6 + Trait(title, kTileValue_height) + 4;
	SetNumber(goal, kTileValue_y, y);
	y += Trait(goal, kTileValue_height) + 2;
	SetNumber(away, kTileValue_y, y);
	float height = y + (far_[0] ? Trait(away, kTileValue_height) : 0) + 2;
	SetNumber(log, kTileValue_height, height);
	if (Tile* back = log->GetChild("back")) SetNumber(back, kTileValue_height, height);
	// Under the map, its right edge on the map's. Units: the screen is 960 high (as the bar's).
	float width = client.right * 960.0f / client.bottom;
	SetNumber(log, kTileValue_x, box[2] * width - Trait(log, kTileValue_width));
	SetNumber(log, kTileValue_y, box[3] * 960 + 8);
}

// What Fallout 1's bar shows its own way: the weapon's picture, cost and rounds in its slot, health and armour class
// on counters, and the boxes over the bar for sneaking and radiation.
static void Fo1Bar(Tile* bar)
{
	TESObjectREFR* player = PlayerCharacter::GetSingleton();
	if (!player) return;
	char text[24];
	SetText(bar, "IsoBarHP", Counter((std::min)(999, (int)ActorValue(player, 16)), 3));
	SetText(bar, "IsoBarAC", Counter((std::min)(999, CombatPlayerAC()), 3));
	sprintf(text, "AP %.0f", CombatAttackAP(player));
	SetText(bar, "IsoBarCost", g_actionMode ? "" : text);
	SetText(bar, "IsoBarAmmo", AmmoText());
	if (Tile* icon = bar->GetChild("IsoBarIcon"))
	{
		static std::string shown;
		const char* path = IconPath(CombatWeapon(player));
		std::string now = path ? path : "Interface\\Isometric\\Fo1\\none.dds";
		if (now != shown) CALL_MEMBER_FN(icon, SetStringValue)(kTileValue_filename, (shown = now).c_str(), true);
	}
	float rads = ActorValue(player, 54);
	const bool on[] = { Condition("IsSneaking", player) != 0, rads >= 1 };
	int at = 0;
	for (int i = 0; i < 2; ++i)
		if (Tile* flag = bar->GetChild(i ? "IsoBarFlags1" : "IsoBarFlags0"))
		{
			SetNumber(flag, kTileValue_visible, on[i] ? 1.0f : 0.0f);
			if (!on[i]) continue;
			SetNumber(flag, kTileValue_x, 246.0f * at++);	// side by side from the bar's left end, as in Fallout 2
			sprintf(text, i ? "RADIATED %.0f" : "SNEAK", rads);
			SetText(flag, "word", text);
		}
	// New Vegas's own warnings (H2O, FOD, SLP, RAD, LMB), which the game puts where its health bar was: on the log
	if (Tile* needs = HudRoot()->GetChild("HardcoreMode"))
	{
		SetNumber(needs, kTileValue_x, Trait(bar, kTileValue_x) + 246.0f * at + 74.0f);	// its words end at their x
		SetNumber(needs, kTileValue_y, Trait(bar, kTileValue_y) - 37.0f);	// 11 into its plate
	}
}

void HudTick(const std::string& status)
{
	if (g_pending)
	{
		// The Data page opens on the tab used last, the radio if need be: the one wanted is set first (InterfaceManager::SetMapPageNumber).
		if (g_dataPage >= 0 && !strcmp(g_pending, "TapKey 61")) ((void (__thiscall*)(void*, char))G(0x0061E040, 0x0070B870))(InterfaceManager::GetSingleton(), (char)g_dataPage);
		RunConsoleLine(g_pending);
		g_pending = nullptr;
	}
	PipTabsTick();
	if (Fo1()) Fo1Tick();
	Tile* bar = Bar();
	if (!bar) return;
	HudCornerTick(HudRoot());
	// Their boxes sit where the bar is (the pause menu's Back and Defaults buttons too; the bar showed through
	// the container window's lower panels, Raven Rock's locker, 2026-11-24).
	bool talking = MenuVisible(kMenuType_Dialog) || MenuVisible(kMenuType_Barter) || MenuVisible(kMenuType_Container) || MenuVisible(kMenuType_Start)
		|| MenuVisible(kMenuType_LevelUp) || MenuVisible(kMenuType_CharGen)	// CharGen: Intense Training's attribute page
		// and these fill the screen with the HUD left on: the ring lay on the Overseer's terminal (2026-11-24)
		|| MenuVisible(kMenuType_Computers) || MenuVisible(kMenuType_Hacking) || MenuVisible(kMenuType_LockPick) || MenuVisible(kMenuType_Book)
		|| MenuVisible(kMenuType_RaceSex)	// the face editor (Pinkerton's surgery)
		|| MenuVisible(1037);	// FO3MCM's page (mcm.xml's class): its help text lay on the bar
#ifdef GAME_NV
	// its own: a weapon's mods, then companion wheel, trait, crafting, slot machine, blackjack, roulette, caravan, traits (their numbers lay on the bar)
	talking |= MenuVisible(kMenuType_ItemMod);
	for (UInt32 type = kMenuType_CompanionWheel; type <= kMenuType_Trait; ++type) talking |= MenuVisible(type);
#endif
	SetNumber(bar, kTileValue_visible, g_iso && !talking ? 1.0f : 0.0f);
	FloatTick(HudRoot(), !talking);
	if (Tile* head = Look("IsoHead"))	// an add-on's frame round the talking head
		SetNumber(head, kTileValue_visible, TalkActive() ? 1.0f : 0.0f);
	AimPanelTick();
	RingTick(g_iso && !talking);
	QuestLogTick(g_iso && !talking && !MenuMode());	// as the minimap; the Mod Configuration Menu keeps the HUD up behind it
	if (Tile* hint = HudRoot()->GetChild("IsoFpHint"))
	{
		bool showHint = IsoFirstPersonHint() && !talking
			&& !MenuVisible(kMenuType_Inventory) && !MenuVisible(kMenuType_Stats)
			&& !MenuVisible(kMenuType_Map) && !MenuVisible(kMenuType_Repair)
			&& !MenuVisible(kMenuType_Message);
		SetNumber(hint, kTileValue_visible, showHint ? 1.0f : 0.0f);
		RECT client;
		if (showHint && GetClientRect(g_hwnd, &client) && client.bottom > 0)
		{
			float width = client.right * 960.0f / client.bottom;
			SetNumber(hint, kTileValue_x, width - Trait(hint, kTileValue_width) - 18.0f);
			SetNumber(hint, kTileValue_y, 16.0f);
		}
	}
	if (!g_iso) return;
	// The HUD's blocks are placed by the game's code, not by their layout, so the mod places its own: the
	// bar at the bottom middle, and the aim panel a little above the middle. Units: the screen is 960
	// high and as wide as the window's shape says.
	RECT client;
	if (GetClientRect(g_hwnd, &client) && client.bottom > 0)
	{
		float width = client.right * 960.0f / client.bottom;
		SetNumber(bar, kTileValue_x, (width - Trait(bar, kTileValue_width)) / 2);
		SetNumber(bar, kTileValue_y, 960 - Trait(bar, kTileValue_height) - (Fo1() ? 0 : 14));
		if (Tile* aim = Aim())
		{
			SetNumber(aim, kTileValue_x, (width - Trait(aim, kTileValue_width)) / 2);
			SetNumber(aim, kTileValue_y, (960 - Trait(aim, kTileValue_height)) / 2 - 60);
		}
	}

	// Three lines of events (six on Fallout 1's bar), the newest at the bottom, and under them the live line.
	char name[16];
	const int lines = Fo1() ? 6 : 3;
	for (int i = 0; i < lines; ++i)
	{
		int at = (int)g_events.size() - lines + i;
		sprintf(name, "IsoBarLine%d", i);
		SetText(bar, name, at >= 0 ? g_events[at] : "");
	}
	SetText(bar, "IsoBarStatus", FitStatus(status));
	std::string weapon;
	SetText(bar, "IsoBarStats", Stats(&weapon));
	SetText(bar, "IsoBarWeapon", Fo1() ? CombatWeaponName(PlayerCharacter::GetSingleton()).substr(0, 24) : weapon);
	if (Fo1()) Fo1Bar(bar);

	// What the hidden sneak, radiation and experience meters told: SNEAK and RAD at the right of the
	// live line, and a log line for experience gained. Actor values: 24 experience, 54 rads.
	// Nothing is logged across a load (interface manager +0xC is 4 while loading).
	TESObjectREFR* player = PlayerCharacter::GetSingleton();
	UInt8* manager = *(UInt8**)G(0x01075B24, 0x011D8A80);
	static float lastXP = -1;
	if (!player || !manager || *(int*)(manager + 0xC) == 4) lastXP = -1;
	else
	{
		float xp = ActorValue(player, 24), rads = ActorValue(player, 54);
		char flags[40] = "";
		if (Condition("IsSneaking", player) != 0) strcat(flags, "SNEAK ");
		if (rads >= 1) sprintf(flags + strlen(flags), "RAD %.0f", rads);
		SetText(bar, "IsoBarFlags", flags);
		if (lastXP >= 0 && xp > lastXP)
		{
			char line[48];
			sprintf(line, "You gain %.0f experience points.", xp - lastXP);
			HudLog(line);
		}
		lastXP = xp;
	}

	float ap = 0, maxAP = 0;
	bool playersTurn = false, fighting = CombatState(&ap, &maxAP, &playersTurn);
	if (Tile* row = bar->GetChild("IsoBarAP"))
	{
		SetNumber(row, kTileValue_visible, fighting ? 1.0f : 0.0f);
		for (int i = 0; i < 12; ++i)
		{
			sprintf(name, "IsoAP%d", i);
			Tile* light = row->GetChild(name);
			if (!light) continue;
			SetNumber(light, kTileValue_visible, i < (int)(maxAP + 0.5f) ? 1.0f : 0.0f);
			SetNumber(light, kTileValue_alpha, i < (int)ap ? 255.0f : 60.0f);	// lit while that point is still unspent
		}
	}
	if (Tile* end = bar->GetChild("IsoBtnEnd")) SetNumber(end, kTileValue_visible, fighting && playersTurn ? 1.0f : 0.0f);
}

// Debug ("!hudtree"): the HUD's tiles with their text, to find where the game keeps what it shows.
static void DumpTile(Tile* tile, int depth)
{
	Tile::Value* text = tile->GetValue(kTileValue_string);
	Tile::Value* visible = tile->GetValue(kTileValue_visible);
	Log("hud:%*s%s%s%s visible %.0f alpha %.0f at %.0f %.0f size %.0f %.0f user1 %.0f", depth * 2 + 1, "", tile->name.m_data ? tile->name.m_data : "?",
		text && text->str && text->str[0] ? " = " : "", text && text->str ? text->str : "", visible ? visible->num : -1.0f, Trait(tile, kTileValue_alpha), Trait(tile, kTileValue_x), Trait(tile, kTileValue_y),
		Trait(tile, kTileValue_width), Trait(tile, kTileValue_height), Trait(tile, kTileValue_user1));
	if (depth < 5)
		for (tList<Tile::ChildNode>::Iterator it = tile->childList.Begin(); !it.End(); ++it)
			if (*it && it->child) DumpTile(it->child, depth + 1);
}

void HudDumpTree()
{
	UInt8* hud = *(UInt8**)G(0x010762B4, 0x011D96C0);
	if (Tile* root = hud ? *(Tile**)(hud + 4) : nullptr) DumpTile(root, 0);
}

// "!tiles <menu type, hex> <tile>": the same for a tile of an open menu.
void MenuDumpTile(UInt32 type, const char* name)
{
	Menu* menu = MenuVisible(type) ? (Menu*)InterfaceManager::GetMenuByType(type) : nullptr;
	Tile* root = menu ? (Tile*)menu->GN(tileMenu, tile) : nullptr;
	if (Tile* from = root && *name ? FindTile(root, name, 9) : root) DumpTile(from, 0);
}
