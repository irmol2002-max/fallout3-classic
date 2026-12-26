// The full Fallout 1 interface, a separate download: every menu of the game laid out as Fallout 1's screens.
// Its menu files are in Data\menus\isometric\fo1 (tools/fo1_menus.py), its pictures in
// Data\textures\interface\isometric\fo1 (tools/fo1_art.py) and its fonts in Data\textures\fonts\fo1_*
// (tools/fo1_font.py). None of the game's files, or another interface mod's, is replaced: the game reads every
// menu through one function (Tile::ReadXML) and every font through another (Font's constructor), and with the
// add-on there and isometric.ini's [Interface] Fallout1Menus on, both are handed the add-on's file instead.
#include "iso.h"
#include "letters.h"
#include "fose/GameTiles.h"
#include "fose/GameMenus.h"
#include "fose/GameInterface.h"
#include "fose/GameRTTI.h"
#include "fose/GameExtraData.h"
#include <map>
#include <vector>
#include <d3d9.h>
#include "fose_common/SafeWrite.h"

static const char* kMenus = "Data\\menus\\isometric\\fo1\\";
static bool g_letters = true;	// the game's language is one the add-on's fonts have the letters of
static bool g_fo1 = false;	// installed, and isometric.ini [Interface] Fallout1Menus on: read once, as the game starts (its fonts and HUD are)

static bool Exists(const std::string& path) { return GetFileAttributesA((g_gameDir + path).c_str()) != INVALID_FILE_ATTRIBUTES; }

bool Fo1() { return g_fo1; }

// The game's path of a menu file, or the add-on's when it has that one. (Most menus are read each time they open; the
// HUD and the Pip-Boy's pages once, as the game starts. Those pages are laid out for the whole screen, not the 3D
// Pip-Boy's, so with the add-on they are drawn flat in first person too: main.cpp's g_flatPipboy.)
static const char* __cdecl MenuPath(const char* path)
{
	static std::string own;
	static const char kData[] = "Data\\Menus\\";
	if (!path || _strnicmp(path, kData, sizeof kData - 1)) return path;
	const char* name = path + sizeof kData - 1;
	own = kMenus + std::string(name);
	if (!Exists(own)) return path;
	Log("fo1: %s", name);
	return own.c_str();
}

// Fonts are read once, as the game starts. slot 1 to 8.
static const char* __cdecl FontPath(UInt32 slot, const char* path)
{
	static std::string own;
	char name[40];
	sprintf(name, "Textures\\Fonts\\fo1_%lu.fnt", slot);
	if (!g_letters || !Exists(std::string("Data\\") + name)) return path;
	own = name;
	Log("fo1: font %lu", slot);
	return own.c_str();
}

static UInt32 g_readBack, g_fontBack, g_readPush, g_fontPush;	// where the hooks go on, and the exception handlers their functions push

// Both functions begin "push -1 / push <handler>" in Fallout 3 (7 bytes) and "push ebp / mov ebp, esp / push -1" in
// New Vegas (5): replaced by a jump here, done again, and gone on after.
__declspec(naked) static void ReadXmlHook()
{
	__asm
	{
		push ecx
		push dword ptr [esp + 8]
		call MenuPath
		add esp, 4
		pop ecx
		mov [esp + 4], eax
#ifdef GAME_NV
		push ebp
		mov ebp, esp
		push -1
#else
		push -1
		push g_readPush
#endif
		jmp g_readBack
	}
}

__declspec(naked) static void FontHook()	// (this = ecx, slot, path, flag)
{
	__asm
	{
		push ecx
		push dword ptr [esp + 0xC]
		push dword ptr [esp + 0xC]
		call FontPath
		add esp, 8
		pop ecx
		mov [esp + 8], eax
#ifdef GAME_NV
		push ebp
		mov ebp, esp
		push -1
#else
		push -1
		push g_fontPush
#endif
		jmp g_fontBack
	}
}

static bool HookEntry(UInt32 at, void* hook, UInt32* back, UInt32* pushed, const char* what)
{
	const UInt8* code = (const UInt8*)at;
#ifdef GAME_NV
	bool known = *(UInt32*)code == 0x6AEC8B55 && code[4] == 0xFF;
	*back = at + 5;
#else
	bool known = code[0] == 0x6A && code[1] == 0xFF && code[2] == 0x68;
	*pushed = *(UInt32*)(code + 3);
	*back = at + 7;
#endif
	if (!known) { Log("fo1: %s hook NOT installed: unexpected code at %08lX", what, at); return false; }
	WriteRelJump(at, (UInt32)hook);
	return true;
}

// The game has every texture made in sides of a power of two, with all its smaller copies: a page of ours of 2560 x 1920
// took 4096 x 2048 and a third more, all of them together 37 MB, and New Vegas without the 4GB patch ran out of
// addresses going into the Bison Steve hotel (2026-12-22). Ours (marked in the file's header by tools/fo1_art.py) are
// made at their own size, and without the copies unless the screen is so low that they are drawn at a third of it.
typedef HRESULT (WINAPI* MakeTexture_t)(IDirect3DDevice9*, const void*, UINT, IDirect3DTexture9**);
typedef HRESULT (WINAPI* MakeTextureEx_t)(IDirect3DDevice9*, const void*, UINT, UINT, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, DWORD, DWORD, D3DCOLOR, void*, void*, IDirect3DTexture9**);
static MakeTexture_t g_makeTexture;
static MakeTextureEx_t g_makeTextureEx;
static HRESULT WINAPI MakeTexture(IDirect3DDevice9* device, const void* file, UINT size, IDirect3DTexture9** out)
{
	const UINT kDefault = (UINT)-1, kOwnSize = (UINT)-2;	// D3DX_DEFAULT, D3DX_DEFAULT_NONPOW2
	if (file && size > 128 && !memcmp(file, "DDS ", 4) && !memcmp((const UInt8*)file + 32, "FO1C", 4))
	{
		D3DSURFACE_DESC screen = {};
		IDirect3DSurface9* back = nullptr;
		if (SUCCEEDED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back)) && back) { back->GetDesc(&screen); back->Release(); }
		if (SUCCEEDED(g_makeTextureEx(device, file, size, kOwnSize, kOwnSize, screen.Height < 1000 ? kDefault : 1, 0, D3DFMT_UNKNOWN, D3DPOOL_MANAGED, kDefault, kDefault, 0, nullptr, nullptr, out))) return D3D_OK;
	}
	return g_makeTexture(device, file, size, out);
}

static void InstallMakeTexture()
{
	MakeTexture_t* slot = (MakeTexture_t*)G(0x00D9B3F0, 0x00FDF3FC);	// the game's import of D3DXCreateTextureFromFileInMemory
	HMODULE d3dx = GetModuleHandleA("d3dx9_38.dll");
	g_makeTextureEx = d3dx ? (MakeTextureEx_t)GetProcAddress(d3dx, "D3DXCreateTextureFromFileInMemoryEx") : nullptr;
	if (!g_makeTextureEx || *slot != (MakeTexture_t)GetProcAddress(d3dx, "D3DXCreateTextureFromFileInMemory")) { Log("fo1: textures' maker NOT hooked: our pictures take more memory"); return; }
	g_makeTexture = *slot;
	SafeWrite32((UInt32)slot, (UInt32)MakeTexture);
}

// The game makes the list of replies as high as its first three rows: with the add-on it keeps its own height, the glass's.
static void __fastcall RepliesHeight(Tile* list, void*, UInt32 id, float height, bool now)
{
	float own = Trait(list, Tile::TraitNameToID("_FixedHeight"));
	CALL_MEMBER_FN(list, SetFloatValue)(id, own > 0 ? own : height, now);
}

// Read from the game's own settings, the first thing in its data file.
// shortcut: a translation in a plugin file of its own is not seen; look through the load order when someone has one.
static bool WesternGame()
{
#ifdef GAME_NV
	FILE* file = fopen((g_gameDir + "Data\\FalloutNV.esm").c_str(), "rb");
#else
	FILE* file = fopen((g_gameDir + "Data\\Fallout3.esm").c_str(), "rb");
#endif
	if (!file) return true;
	UInt8 head[24] = {}, group[24] = {};
	std::vector<UInt8> data;
	if (fread(head, 24, 1, file) == 1 && !fseek(file, *(UInt32*)(head + 4), SEEK_CUR) && fread(group, 24, 1, file) == 1 && !memcmp(group + 8, "GMST", 4))
	{
		data.resize((std::min)(*(UInt32*)(group + 4), (UInt32)0x100000));
		data.resize(fread(data.data(), 1, data.size(), file));
	}
	fclose(file);
	return WesternText(SettingTexts(data.data(), data.size()));
}

void Fo1Install()
{
	bool found = Exists(std::string(kMenus) + "main\\hud_main_menu.xml");
	g_fo1 = found && GetPrivateProfileIntA("Interface", "Fallout1Menus", 1, (g_gameDir + PLUGIN_DIR "isometric.ini").c_str()) != 0;
	Log("fo1: full Fallout 1 interface %s", !found ? "not installed" : g_fo1 ? "on" : "installed, switched off in isometric.ini");
	if (!g_fo1) return;	// the game's code is left alone
	g_letters = WesternGame();
	if (!g_letters) Log("fo1: the game's language has letters our fonts do not: its own fonts are kept");
	HookEntry(G(0x00BF37B0, 0x00A01B00), ReadXmlHook, &g_readBack, &g_readPush, "menu file");
	HookEntry(G(0x00BF5400, 0x00A12020), FontHook, &g_fontBack, &g_fontPush, "font");
	InstallMakeTexture();
	UInt32 call = G(0x0063E54E, 0x00763F1D);
	if (*(UInt8*)call == 0xE8 && call + 5 + *(UInt32*)(call + 1) == G(0x00BEE190, 0x00A012D0)) WriteRelCall(call, (UInt32)RepliesHeight);
	else Log("fo1: replies' height NOT hooked: unexpected code at %08lX", call);
}

// ---- What its menus show that the game's do not ----------------------------------------------------------

const char* IconPath(TESForm* form)
{
	if (!form) return nullptr;
	TESIcon* icon = DYNAMIC_CAST(form, TESForm, TESIcon);	// weapons, ammunition, aid, books, misc
	if (!icon)
		if (TESBipedModelForm* worn = DYNAMIC_CAST(form, TESForm, TESBipedModelForm)) icon = worn->icon;	// clothes and armour: a man's and a woman's
	return icon && icon->ddsPath.m_data && icon->ddsPath.m_data[0] ? icon->ddsPath.m_data : nullptr;
}

static UInt32 TraitId(const char* name) { return Tile::TraitNameToID(name); }

static std::string String(Tile* tile, UInt32 id)
{
	Tile::Value* value = tile ? tile->GetValue(id) : nullptr;
	return value && value->str ? value->str : "";
}
// Set only when it changes: every set of a picture's name loads the picture again (set each tick, that used up the
// game's memory in 14 seconds). The game may keep the text in another form, so what it reads back as is compared.
static void SetString(Tile* tile, UInt32 id, const std::string& text)
{
	struct Set { std::string asked, kept; };
	static std::map<std::pair<Tile*, UInt32>, Set> sets;
	Set& set = sets[{ tile, id }];
	if (set.asked == text && String(tile, id) == set.kept) return;
	CALL_MEMBER_FN(tile, SetStringValue)(id, text.c_str(), true);
	set = { text, String(tile, id) };
}

// The rows of a list of items in a menu object, each with its item. The game keeps them in a ListBox
// (FOSE's GameMenus.h): a list of { row tile, { extra data, count, form } }, then the list's own tile at +0xC and its
// scroll bar at +0x14, which is how it is found here, the menus differing in where they hold it.
struct Entry { Tile* row; struct { void* extra; SInt32 count; TESForm* form; }* item; };
static UInt32* ListBoxOf(Menu* menu, Tile* list, UInt32 menuSize)
{
	Tile* bar = list ? list->GetChild("lb_scrollbar") : nullptr;
	for (UInt32 at = 0x28; bar && at + 0x30 <= menuSize; at += 4)
	{
		UInt32* box = (UInt32*)((UInt8*)menu + at);
		if (box[3] == (UInt32)list && box[5] == (UInt32)bar) return box;
	}
	return nullptr;
}

static std::vector<const Entry*> ItemRows(Menu* menu, Tile* list, UInt32 menuSize)
{
	std::vector<const Entry*> rows;
	if (UInt32* box = ListBoxOf(menu, list, menuSize))
		for (tList<Entry>::Iterator it = ((tList<Entry>*)(box + 1))->Begin(); !it.End(); ++it)
			if (*it && it->row && it->item && it->item->form) rows.push_back(*it);
	return rows;
}

// A list's rows get their item's picture (the row's _Icon, which its image shows) and their number, which the
// game writes behind the name: "10mm Round (24)". Returns the row the pointer is on.
static const Entry* DressRows(Menu* menu, Tile* list, UInt32 menuSize)
{
	static const UInt32 icon = TraitId("_Icon"), number = TraitId("_Number"), lit = TraitId("_highlight_y");
	const Entry* over = nullptr;
	float at = list ? Trait(list, lit) : -1;
	for (const Entry* entry : ItemRows(menu, list, menuSize))
	{
		const char* path = IconPath(entry->item->form);
		SetString(entry->row, icon, path ? path : "Interface\\Isometric\\Fo1\\none.dds");
		std::string name = String(entry->row, kTileValue_string);
		size_t open = name.rfind(" (");
		SetString(entry->row, number, open != std::string::npos && isdigit((UInt8)name[open + 2]) ? "x" + name.substr(open + 2, name.size() - open - 3) : "");
		if (Trait(entry->row, kTileValue_y) == at && Trait(entry->row, kTileValue_visible) != 0) over = entry;
	}
	return over;
}

// The pointer the game tests its menus with, in interface units (the screen is 960 high): its own in loot and trade, the
// Windows one copied into it on the Pip-Boy's pages (main.cpp's SyncMenuCursor, which has the addresses).
static bool Pointer(float* x, float* y)
{
	UInt8* manager = *(UInt8**)G(0x01075B24, 0x011D8A80);
	int height = *(int*)G(0x00F4CC50, 0x01189480);
	if (!manager || height <= 0) return false;
	*x = *(float*)(manager + 0x38) * 960 / height; *y = *(float*)(manager + 0x40) * 960 / height;
	return true;
}

// Whether the pointer is on a tile that is placed relative to the ones above it.
static bool Over(Tile* tile)
{
	float x, y;
	if (!tile || !Pointer(&x, &y)) return false;
	float w = Trait(tile, kTileValue_width), h = Trait(tile, kTileValue_height);
	for (Tile* t = tile; t; t = t->parent) { x -= Trait(t, kTileValue_x); y -= Trait(t, kTileValue_y); }
	return x >= 0 && y >= 0 && x <= w && y <= h;
}

static std::string Text(const char* format, ...)
{
	char text[256];
	va_list args;
	va_start(args, format);
	vsnprintf(text, sizeof(text), format, args);
	va_end(args);
	text[sizeof(text) - 1] = 0;
	return text;
}

struct WornSuit : FormMatcher
{
	bool Matches(TESForm* form) const override
	{
		if (!form || form->typeID != kForm_Armor) return false;
		TESBipedModelForm* biped = DYNAMIC_CAST(form, TESForm, TESBipedModelForm);
		return biped && (biped->partMask & TESBipedModelForm::eSlot_UpperBody);	// a suit, not a hat or the Pip-Boy
	}
};

// The inventory: pictures in the list, what is worn in the slots, and in the readout the item the pointer is on or,
// as in Fallout 1, the character's own numbers.
static void InventoryTick()
{
	Menu* menu = (Menu*)InterfaceManager::GetMenuByType(kMenuType_Inventory);
	Tile* root = menu ? (Tile*)menu->GN(tileMenu, tile) : nullptr;
	Tile* list = root ? FindTile(root, "IM_InventoryList", 6) : nullptr;
	Tile* page = root ? FindTile(root, "IM_Fo1", 6) : nullptr;	// absent in the game's own file (first person)
	TESObjectREFR* player = PlayerCharacter::GetSingleton();
	if (!page || !player) return;
	// The game lets go of an item when the pointer leaves its row (its own page has the keys R and X for what follows):
	// over REPAIR or MOD it is given back the last one pointed at, and the button answers.
	static Tile* last = nullptr;
	bool on = Over(FindTile(root, "IM_RepairButton", 6)) || Over(FindTile(root, "IM_ModButton", 6));
	UInt32* box = on ? ListBoxOf(menu, list, 0x100) : nullptr;
	if (box && (Tile*)box[4] != last)	// each tick: when the pointer jumps here from the row, the game lets go after us
		for (const Entry* entry : ItemRows(menu, list, 0x100))
			if (entry->row == last)
			{
				((void* (__thiscall*)(void*, Tile*))(*(void***)box)[0])(box, last);	// the list's first virtual function: select this row
				menu->HandleMouseover((UInt32)Trait(last, kTileValue_id), last);	// it looks the selected one up
				break;
			}
	const Entry* over = DressRows(menu, list, 0x100);
	bool look = over && (on || Over(list));
	if (look) last = over->row;
	static const UInt32 looking = TraitId("_Look"), value = TraitId("_Value");
	SetNumber(root, looking, look ? 1.0f : 0.0f);
	// The game puts an item's picture at its own page's place (New Vegas its size too), beside the readout.
	if (Tile* picture = FindTile(root, "IM_ItemIcon", 4))
	{
		static const std::pair<UInt32, float> kPlace[] = { { kTileValue_x, 690.0f }, { kTileValue_y, 104.0f }, { kTileValue_width, 130.0f }, { kTileValue_height, 130.0f } };	// as tools/fo1_menus.py has it
		for (auto& p : kPlace) if (Trait(picture, p.first) != p.second) SetNumber(picture, p.first, p.second);
	}
	// After the first-time help the game shows its item again with the pointer elsewhere, over the character's own numbers.
	if (!look)
		for (const char* name : { "IM_ItemInfoRect", "IM_ItemIconBadge", "IM_StrReq" })
			if (Tile* tile = FindTile(root, name, 6)) if (Trait(tile, kTileValue_visible)) SetNumber(tile, kTileValue_visible, 0);
	if (look) SetText(page, "name", String(over->row, kTileValue_string));
	else
	{
		const char* who = RefName(player);
		SetText(page, "name", who && who[0] ? who : "");
		std::string left, right;
		static const char* kNames[] = { "ST", "PE", "EN", "CH", "IN", "AG", "LK" };
		for (int i = 0; i < 7; ++i) left += Text("%s  %02.0f\n", kNames[i], ActorValue(player, 5 + i));
		auto card = [&](const char* tile) { return String(FindTile(root, tile, 4), value); };
		right = "Hit Points  " + card("IM_Headline_PlayerHPInfo") + Text("\nArmor Class  %d", CombatPlayerAC()) + "\nDmg. Resist.  " + card("IM_Headline_PlayerDRInfo")
			+ Text("\nPoison Res.  %.0f%%\nRad. Resist.  %.0f%%\nRads  %.0f", ActorValue(player, 19), ActorValue(player, 20), ActorValue(player, 54));
		SetText(page, "special", left);
		SetText(page, "derived", right);
		SetText(page, "low", CombatWeaponName(player) + "\nTotal Wt:  " + card("IM_Headline_PlayerWGInfo") + "\nCaps:  " + card("IM_Headline_PlayerCapsInfo"));
	}
	ExtraContainerChanges* changes = (ExtraContainerChanges*)player->extraDataList.GetByType(kExtraData_ContainerChanges);
	WornSuit armour;
	TESForm* weapon = CombatWeapon(player);
	BGSAmmoForm* takes = weapon ? DYNAMIC_CAST(weapon, TESForm, BGSAmmoForm) : nullptr;
	TESForm* ammo = takes ? (TESForm*)takes->ammo : nullptr;
	BGSListForm* kinds = ammo ? DYNAMIC_CAST(ammo, TESForm, BGSListForm) : nullptr;
	if (kinds) ammo = kinds->list.GetNthItem(0);	// New Vegas: every kind the weapon takes, the plain one first
	TESForm* forms[] = { changes ? changes->FindEquipped(armour).pForm : nullptr, weapon, ammo };
	const char* slots[] = { "armour", "weapon", "ammo" };
	for (int i = 0; i < 3; ++i)
		if (Tile* slot = page->GetChild(slots[i]))
		{
			const char* path = IconPath(forms[i]);
			SetString(slot, kTileValue_filename, path ? path : "Interface\\Isometric\\Fo1\\none.dds");
		}
}

// Figures as the counters' number wheels: the painted letters' font has them at 0x80 to 0x89 (tools/fo1_font.py).
std::string Counter(int value, int figures)
{
	std::string text = Text("%0*d", figures, (std::max)(0, value));
	if (g_letters) for (char& c : text) c += 0x50;
	return text;
}

static void Colour(Tile* tile, bool lit)	// a readout's line, or one that does not apply: there but dark, as in Fallout 1
{
	static const UInt32 red = TraitId("red"), green = TraitId("green");
	if (!tile || Trait(tile, green) == (lit ? 248 : 84)) return;
	SetNumber(tile, red, lit ? 60.0f : 20.0f);
	SetNumber(tile, green, lit ? 248.0f : 84.0f);
}

// The character screen shows all of the game's stats page at once. The game has it in five parts, one open at a
// time, each with its own list; every list is filled and drawn here (tools/fo1_menus.py), and the part the pointer
// is on is opened, so that pointing at a skill or an attribute describes it on the card.
static void StatsTick()
{
	Menu* menu = (Menu*)InterfaceManager::GetMenuByType(kMenuType_Stats);
	Tile* root = menu ? (Tile*)menu->GN(tileMenu, tile) : nullptr;
	Tile* page = root ? FindTile(root, "fo1_page", 8) : nullptr;
	TESObjectREFR* player = PlayerCharacter::GetSingleton();
	if (!page || !player) return;
	static const UInt32 folder = TraitId("_Folder"), lit = TraitId("_highlight_y");
	int part = (int)Trait(root, kTileValue_user0);	// 0 status, 1 attributes, 2 skills, 3 perks, 4 general
	int tab = part == 0 ? 0 : part == 3 ? 1 : part == 4 ? 2 : (int)Trait(root, folder);
	SetNumber(root, folder, (float)tab);
	static const struct { const char* list; const char* button; } kParts[] = { { "stats_status_container", "stats_tailline_status" }, { "stats_special_container", "stats_tailline_SPECIAL" },
		{ "stats_skills_container", "stats_tailline_skills" }, { "stats_perks_container", "stats_tailline_perks" }, { "stats_general_container", "stats_tailline_general" } };
	static bool opened = false;	// a part opened by the pointer: the game describes its first row, not the one pointed at
	std::string title;
	for (int i = 0; i < 5; ++i)
	{
		Tile* list = FindTile(root, kParts[i].list, 8);
		if (!list) continue;
		if (i != part && Trait(list, kTileValue_visible) != 0 && Over(list))
			if (Tile* button = FindTile(root, kParts[i].button, 8))
			{
				((void (__thiscall*)(Menu*, UInt32, Tile*))(*(void***)menu)[3])(menu, i, button);	// HandleClick; the buttons' ids are 0 to 4
				opened = true;
				break;
			}
		if (i != part || i == 0) continue;
		if (opened)
			for (tList<Tile::ChildNode>::Iterator it = list->childList.Begin(); !it.End(); ++it)
				if (*it && it->child && !String(it->child, kTileValue_string).empty() && Over(it->child))
				{
					if (UInt32* box = ListBoxOf(menu, list, 0x220)) ((void* (__thiscall*)(void*, Tile*))(*(void***)box)[0])(box, it->child);	// select it, as in InventoryTick
					menu->HandleMouseover((UInt32)Trait(it->child, kTileValue_id), it->child);
					break;
				}
		opened = false;
		float at = Trait(list, lit);
		for (tList<Tile::ChildNode>::Iterator it = list->childList.Begin(); !it.End(); ++it)
			if (*it && it->child && Trait(it->child, kTileValue_y) == at && !String(it->child, kTileValue_string).empty()) title = String(it->child, kTileValue_string);
	}
	Tile* icon = FindTile(root, "stats_icon", 7);
	if (Tile* card = icon ? icon->parent : nullptr) SetText(card, "fo1_title", Trait(icon, kTileValue_visible) != 0 ? title : "");

	const char* who = RefName(player);
	SetText(page, "name", std::string(who && who[0] ? who : "").substr(0, 18));
#ifdef GAME_NV	// the Courier's age is not told
	SetText(page, "age", Text("LVL %.0f", Condition("GetLevel", player)));
#else
	SetText(page, "age", "AGE 19");	// shortcut: from the day of the escape on; the childhood quests show it too
#endif
	SetText(page, "sex", Condition("GetIsSex", player, (void*)1) != 0 ? "FEMALE" : "MALE");
	static const char* kNames[] = { "ST", "PE", "EN", "CH", "IN", "AG", "LK" };
	static const char* kWords[] = { "Hopeless", "Very Bad", "Bad", "Poor", "Fair", "Average", "Good", "Very Good", "Great", "Excellent", "Heroic" };	// Fallout 1's
	for (int i = 0; i < 7; ++i)
	{
		int value = (std::max)(0, (std::min)(10, (int)ActorValue(player, 5 + i)));
		for (int d = 0; d < 2; ++d) SetString(page->GetChild(Text("%s%d", kNames[i], d).c_str()), kTileValue_filename, Text("Interface\\Isometric\\Fo1\\digit_%d.dds", d ? value % 10 : value / 10));
		SetText(page, Text("%sw", kNames[i]).c_str(), kWords[value]);
	}
	float rads = ActorValue(player, 54);
	const std::string status[] = { "Hit Points  " + String(root, kTileValue_user5), Text(rads >= 1 ? "Radiated  %.0f" : "Radiated", rads), "Crippled Head", "Crippled Torso",
		"Crippled Right Arm", "Crippled Left Arm", "Crippled Right Leg", "Crippled Left Leg" };
	static const int limbs[] = { 25, 26, 28, 27, 30, 29 };	// the limbs' conditions; none left = crippled
	for (int i = 0; i < 8; ++i)
	{
		std::string line = Text("hp%d", i);
		SetText(page, line.c_str(), status[i]);
		Colour(page->GetChild(line.c_str()), i == 0 || (i == 1 ? rads >= 1 : ActorValue(player, limbs[i - 2]) <= 0));
	}
	const struct { const char* name; std::string value; } derived[] = { { "Armor Class", Text("%d", CombatPlayerAC()) }, { "Action Points", Text("%.0f", ActorValue(player, 12)) },
		{ "Carry Weight", Text("%.0f", ActorValue(player, 13)) }, { "Melee Damage", Text("%.0f", ActorValue(player, 17)) }, { "Damage Res.", Text("%.0f%%", ActorValue(player, 18)) },
		{ "Poison Res.", Text("%.0f%%", ActorValue(player, 19)) }, { "Radiation Res.", Text("%.0f%%", ActorValue(player, 20)) }, { "Healing Rate", Text("%.0f", ActorValue(player, 15)) }, { "Critical Chance", Text("%.0f%%", ActorValue(player, 14)) } };
	for (int i = 0; i < 9; ++i) { SetText(page, Text("d%d", i).c_str(), derived[i].name); SetText(page, Text("v%d", i).c_str(), derived[i].value); }
	int have = 0, need = 0;
	sscanf(String(root, kTileValue_user7).c_str(), "%d/%d", &have, &need);	// the game's own "XP 120/200"
	SetText(page, "lv0", Text("Level:  %.0f", Condition("GetLevel", player)));
	SetText(page, "lv1", Text("Exp:  %d", have));
	SetText(page, "lv2", need ? Text("Next Level:  %d", need) : "");
}

// Going through a container, and trading: pictures in both lists, and the name of what is pointed at.
static void ListsTick(UInt32 type, const char* left, const char* right, UInt32 menuSize, const char* pageName)
{
	Menu* menu = (Menu*)InterfaceManager::GetMenuByType(type);
	Tile* root = menu ? (Tile*)menu->GN(tileMenu, tile) : nullptr;
	Tile* page = root ? FindTile(root, pageName, 8) : nullptr;
	if (!page) return;
	std::string name;
	for (const char* which : { left, right })
	{
		Tile* list = FindTile(root, which, 7);
		const Entry* over = DressRows(menu, list, menuSize);
		if (over && Over(list)) name = String(over->row, kTileValue_string);
	}
	SetText(page, "name", name);
}

void Fo1Tick()
{
	if (MenuVisible(kMenuType_Inventory)) InventoryTick();
	if (MenuVisible(kMenuType_Stats)) StatsTick();
	if (MenuVisible(kMenuType_Container)) ListsTick(kMenuType_Container, "CM_Items_InventoryList", "CM_Container_InventoryList", G(0xE8, 0xF8), "CM_Fo1");
	if (MenuVisible(kMenuType_Barter)) ListsTick(kMenuType_Barter, "BM_Items_InventoryList", "BM_Container_InventoryList", G(0x10C, 0x120), "BM_Fo1");
	auto tile = [](UInt32 type, const char* name) -> Tile*
	{
		Menu* menu = MenuVisible(type) ? (Menu*)InterfaceManager::GetMenuByType(type) : nullptr;
		Tile* root = menu ? (Tile*)menu->GN(tileMenu, tile) : nullptr;
		return root ? FindTile(root, name, 6) : nullptr;
	};
	if (Tile* page = tile(kMenuType_Map, "fo1_page"))	// the note on the Pip-Boy: what is to be done
	{
		std::string quest, objective;
		float distance;
		SetText(page, "note", MinimapObjective(&quest, &objective, &distance) ? objective.substr(0, 150) : "");
		// The game wraps a quest's objectives at the width its own page had for them.
		static const UInt32 wrap = TraitId("wrapwidth");
		if (Tile* list = tile(kMenuType_Map, "MM_QuestObjectivesList"))
			for (tList<Tile::ChildNode>::Iterator it = list->childList.Begin(); !it.End(); ++it)
				if (Tile* words = *it && it->child ? it->child->GetChild("ListItemText") : nullptr)
					if (Trait(words, wrap) != 586) SetNumber(words, wrap, 586);
		// The local map is built a piece at a time, and with each the game writes its own colour into the tile.
		static const struct { UInt32 id; float value; } kGreen[] = { { TraitId("red"), 150 }, { TraitId("green"), 620 }, { TraitId("blue"), 0 } };	// the letters' green, 2.5 times: its walls are two thirds see-through
		if (Tile* map = tile(kMenuType_Map, "MM_LocalMap_ParentImage"))
			for (const auto& c : kGreen) if (Trait(map, c.id) != c.value) SetNumber(map, c.id, c.value);
	}
	if (Tile* main = tile(kMenuType_Start, "main_container"))
	{
		// The game makes the menu as wide as its longest line: "Mod Configuration Menu" ran into the plate's edge.
		float wide = Trait(main, kTileValue_width);
		if (wide > 400 && wide < 446) SetNumber(main, kTileValue_width, 446);
		// Quitting's question: the game puts its answers against the menu, as wide as their words in its own font.
		if (Tile* answers = tile(kMenuType_Start, "confirm_container"))
		{
			float x = Trait(main, kTileValue_x) - 42 - 242 - 260;	// the box round them: tools/fo1_menus.py, start()
			if (Trait(answers, kTileValue_width) != 260) SetNumber(answers, kTileValue_width, 260);
			if (Trait(answers, kTileValue_x) != x) SetNumber(answers, kTileValue_x, x);
		}
	}
	if (Tile* counter = tile(kMenuType_Quantity, "fo1_counter"))
		if (Tile* chosen = tile(kMenuType_Quantity, "QM_AmountChosen"))
			SetText(counter, "count", Counter(atoi(String(chosen, kTileValue_string).c_str()), 4));
}
