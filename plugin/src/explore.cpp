// Exploring outside combat: what is under the cursor, and walking up to use it.
#include "iso.h"
#include "fose/GameExtraData.h"
#include <string>

namespace {

TESObjectREFR* g_pendingUse = nullptr;	// activated on the next tick (console line)
TESObjectREFR* g_hover = nullptr;

}	// namespace

// How close the cursor's ray must pass to count as pointing at the thing, by kind. 0 = not usable.
float PickRadius(UInt8 type)
{
	switch (type)
	{
	case kForm_NPC: case kForm_Creature: return 55;
	case kForm_Door: return 80;
	case kForm_Container: case kForm_Terminal: case kForm_Activator:
	case kForm_TalkingActivator: return 60;	// furniture is left out: most of it is invisible idle markers
	case kForm_Weapon: case kForm_Ammo: case kForm_Armor: case kForm_Clothing:
	case kForm_Misc: case kForm_AlchemyItem: case kForm_Book: case kForm_Note:
	case kForm_Key: return 65;	// small things: a generous radius, they were fiddly to hit at 35
	}
	return 0;
}

namespace {

// Something the player can use: a kind with a pick radius, named, and present.
bool Usable(TESObjectREFR* ref)
{
	if (!ref || !ref->baseForm || (ref->flags & 0x820)) return false;	// 0x820: deleted or initially disabled
	return PickRadius(ref->baseForm->typeID) != 0 && RefName(ref)[0];	// unnamed things are scenery or markers
}

}

// The cells to look in: the player's own, and outdoors the eight around it, so that a door or an
// item across a cell border can be pointed at. Cell +0xC0 = its worldspace (null indoors), +0x44 =
// pointer to its grid x and y; worldspace +0x30 = map from (x << 16 | y & 0xFFFF) to cell: a hash
// table { vtable, bucket count, buckets, items } of chained { next, key, cell } (layouts from
// ButcherPeteFOSE). Worked out again twice a second.
const std::vector<TESObjectCELL*>& ExploreCells()
{
	static std::vector<TESObjectCELL*> cells;
	static DWORD last = 0;
	static TESObjectCELL* lastCell = nullptr;
	PlayerCharacter* player = PlayerCharacter::GetSingleton();
	TESObjectCELL* own = player ? player->parentCell : nullptr;
	DWORD now = GetTickCount();
	if (own == lastCell && now - last < 500) return cells;
	last = now;
	lastCell = own;
	cells.clear();
	if (!own) return cells;
	cells.push_back(own);
	UInt8* world = *(UInt8**)((UInt8*)own + 0xC0);
	SInt32* coords = *(SInt32**)((UInt8*)own + G(0x44, 0x48));
	UInt32* map = world && !IsBadReadPtr(world, 0x34) ? *(UInt32**)(world + 0x30) : nullptr;
	if (!map || !coords || IsBadReadPtr(coords, 8) || IsBadReadPtr(map, 16) || !map[1] || IsBadReadPtr((void*)map[2], map[1] * 4)) return cells;
	struct Entry { Entry* next; UInt32 key; TESObjectCELL* cell; };
	for (int dx = -1; dx <= 1; ++dx)
		for (int dy = -1; dy <= 1; ++dy)
		{
			if (!dx && !dy) continue;
			UInt32 key = ((UInt32)(coords[0] + dx) << 16) | ((UInt32)(coords[1] + dy) & 0xFFFF);
			int guard = 0;
			for (Entry* e = ((Entry**)map[2])[key % map[1]]; e && guard < 64 && !IsBadReadPtr(e, 12); e = e->next, ++guard)
				if (e->key == key && e->cell) { cells.push_back(e->cell); break; }
		}
	return cells;
}

TESObjectREFR* ExploreHovered() { return g_hover; }

std::vector<TESObjectREFR*> ExploreUsable()
{
	std::vector<TESObjectREFR*> things;
	PlayerCharacter* player = PlayerCharacter::GetSingleton();
	if (!player || !player->parentCell) return things;
	for (TESObjectCELL* cell : ExploreCells())
		for (auto it = cell->objectList.Begin(); !it.End(); ++it)
			if (it.Get() != player && Usable(it.Get())) things.push_back(it.Get());
	return things;
}

const char* RefName(TESObjectREFR* ref)
{
	TESFullName* full = ref && ref->baseForm ? ref->baseForm->GetFullName() : nullptr;
	return full && full->name.m_data ? full->name.m_data : "";
}

// What a thing is called on the bar: its name, and for a door that leads to another place, where to
// ("Door to Moriarty's Saloon"), as the game's own prompt has it. The place is the cell of the door on
// the far side; outdoors that cell has no name and the door keeps its own.
std::string ExploreLabel(TESObjectREFR* ref)
{
	std::string name = RefName(ref);
	ExtraTeleport* teleport = ref ? (ExtraTeleport*)ref->extraDataList.GetByType(kExtraData_Teleport) : nullptr;
	TESObjectREFR* far_ = teleport && teleport->data ? teleport->data->linkedDoor : nullptr;
	TESObjectCELL* cell = far_ && !IsBadReadPtr(far_, 0x60) ? far_->parentCell : nullptr;
	const char* place = cell && !IsBadReadPtr(cell, 0x30) ? cell->fullName.name.m_data : nullptr;
	if (place && !IsBadStringPtrA(place, 80) && place[0]) name += std::string(" to ") + place;
	return name;
}

// The usable thing the cursor's ray passes closest to, relative to its pick radius.
// shortcut: distance from the ray to one point per object, not its real shape, so big or oddly centred
// objects pick badly. Replace with a collision ray cast (ray.cpp has one).
static float g_hoverPoint[3];		// where the ray met the hovered thing's drawn shape
static bool g_hoverByShape = false;	// the hover came from that pick
bool ExploreHoverPoint(float out[3])
{
	if (g_hoverByShape) memcpy(out, g_hoverPoint, sizeof g_hoverPoint);
	return g_hoverByShape;
}

// How far along the ray it first meets a living person's body (feet to 100 up, 28 round), or 1e9.
static float PersonAlong(const float origin[3], const float dir[3], TESObjectREFR* player)
{
	float best = 1e9f, flat = dir[0] * dir[0] + dir[1] * dir[1];
	if (flat < 1e-6f) return best;
	for (TESObjectCELL* cell : ExploreCells())
		for (auto it = cell->objectList.Begin(); !it.End(); ++it)
		{
			TESObjectREFR* ref = it.Get();
			UInt8 type = ref && ref->baseForm ? ref->baseForm->typeID : 0;
			if (ref == player || !Usable(ref) || (type != kForm_NPC && type != kForm_Creature)) continue;
			float t = ((ref->posX - origin[0]) * dir[0] + (ref->posY - origin[1]) * dir[1]) / flat;
			float dx = origin[0] + dir[0] * t - ref->posX, dy = origin[1] + dir[1] * t - ref->posY, up = origin[2] + dir[2] * t - ref->posZ;
			// Where the ray enters the body, not where it passes the axis: a desk Desmond stood against was
			// hit inside the half of him nearest the camera and took the click (2026-11-26).
			float enter = t - sqrtf((std::max)(0.0f, 28 * 28 - dx * dx - dy * dy) / flat);
			if (dx * dx + dy * dy < 28 * 28 && up > 0 && up < 100 && enter < best && Condition("GetDead", ref) == 0) best = enter;
		}
	return best;
}

// How near the ray passes to one of a body's bones (squared), or -1 when it has none of them. The dead lie
// where the physics threw them, and their reference and bound can stay where they fell from: Security
// Chief Hannon was flung 800 units and no click reached his body to loot it (user, 2026-12-16).
static float BoneRay(UInt8* node, const float origin[3], const float dir[3], float maxZ)
{
	static const char* const kBones[] = { "Bip01 Head", "Bip01 Spine2", "Bip01 Spine", "Bip01 Pelvis", "Bip01 L Thigh", "Bip01 R Thigh", "Bip01 L Calf", "Bip01 R Calf" };
	float nearest = -1;
	for (const char* name : kBones)
	{
		UInt8* bone = node ? FindBone(node, name) : nullptr;
		if (!bone) continue;
		const float* b = (const float*)(bone + 0x8C);	// its world position
		if (b[2] > maxZ) continue;
		float v[3] = { b[0] - origin[0], b[1] - origin[1], b[2] - origin[2] };
		float along = v[0] * dir[0] + v[1] * dir[1] + v[2] * dir[2];
		float off = v[0] * v[0] + v[1] * v[1] + v[2] * v[2] - along * along;
		if (nearest < 0 || off < nearest) nearest = off;
	}
	return nearest;
}

TESObjectREFR* ExploreHover(const float origin[3], const float dir[3], float maxZ, const float* surface, bool thingsOnly)
{
	PlayerCharacter* player = PlayerCharacter::GetSingleton();
	g_hover = nullptr;
	if (!player || !player->parentCell) return nullptr;
	// First the thing whose drawn shape is under the pointer (PickDrawn, ray.cpp): the purifier's keypad is
	// eleven keys at one and the same position, and only their shapes tell them apart (2026-11-24). The
	// nearest drawn hit that belongs to a usable thing, below the ceiling cut; people and creatures are
	// left to the rule below (their drawn shape is skinned, the pick tests it where it is not). Looked for
	// ten times a second, and kept by id in between: the reference may be gone by the next frame.
	// Not a thing behind someone standing in front of it: a fire hose box on the wall behind Marco took
	// the click meant for him (2026-11-25), a bottle cap on the desk behind Desmond (2026-11-26).
	float person = thingsOnly ? 1e9f : PersonAlong(origin, dir, player);
	static UInt32 exactId = 0;
	static DWORD exactAt = 0;
	g_hoverByShape = false;
	DWORD now = GetTickCount();
	if (now - exactAt >= 100)
	{
		exactAt = now;
		exactId = 0;
		for (const PickHit& h : PickDrawn(origin, dir, 12000))
		{
			UInt8 type = h.ref && h.ref->baseForm ? h.ref->baseForm->typeID : 0;
			if (h.distance > person) break;
			if (h.ref == player || !Usable(h.ref) || type == kForm_NPC || type == kForm_Creature || origin[2] + dir[2] * h.distance > maxZ) continue;
			// Not a thing the person under the pointer stands inside: Bryan Wilks in his Pulowski shelter
			// could not be talked to, its roof was always met first (2026-12-03).
			UInt8* node = person < 1e9f ? SceneNode(h.ref) : nullptr;
			if (float* b = node ? *(float**)(node + 0x20) : nullptr)
			{
				float d[3] = { origin[0] + dir[0] * person - b[0], origin[1] + dir[1] * person - b[1], origin[2] + dir[2] * person - b[2] };
				if (d[0] * d[0] + d[1] * d[1] + d[2] * d[2] < b[3] * b[3]) continue;
			}
			exactId = h.ref->refID;
			for (int i = 0; i < 3; ++i) g_hoverPoint[i] = origin[i] + dir[i] * h.distance;
			break;
		}
	}
	if (TESForm* exact = exactId ? LookupFormByID(exactId) : nullptr)
	{
		g_hover = (TESObjectREFR*)exact;
		g_hoverByShape = true;
		return g_hover;
	}
	// Then a thing the point under the pointer lies on: a wall panel or switch the shape pick does
	// not meet (no drawn shape of its own, or seen from behind). The rule below gave the purifier's airlock
	// panel, 15 units across, to Sarah standing in front of it (2026-11-25). Up to 150 across, the
	// bigger ones only above their base (see below). Not through a person's
	// body: the pointer on Scribe Rothchild's chest took the Squirrel Stew on the table behind him. The panel
	// was behind Sarah's head, so a person's body here is feet to 100 up and 28 round, without the head.
	// shortcut: a standing body; one lying or a big creature is still taken as this cylinder.
	bool onPerson = false;
	float flat = dir[0] * dir[0] + dir[1] * dir[1];
	for (TESObjectCELL* cell : surface && flat > 1e-6f ? ExploreCells() : std::vector<TESObjectCELL*>())
		for (auto it = cell->objectList.Begin(); !it.End() && !onPerson; ++it)
		{
			TESObjectREFR* ref = it.Get();
			UInt8 type = ref && ref->baseForm ? ref->baseForm->typeID : 0;
			if (ref == player || !Usable(ref) || (type != kForm_NPC && type != kForm_Creature)) continue;
			float t = ((ref->posX - origin[0]) * dir[0] + (ref->posY - origin[1]) * dir[1]) / flat;	// nearest to its axis, seen from above
			float dx = origin[0] + dir[0] * t - ref->posX, dy = origin[1] + dir[1] * t - ref->posY, up = origin[2] + dir[2] * t - ref->posZ;
			onPerson = dx * dx + dy * dy < 28 * 28 && up > 0 && up < 100;
			// A body lying dead under the pointer is the one meant, not the rifle it dropped beside it: the
			// standing cylinder misses one lying flat, and Ramsey's could not be searched (2026-11-25).
			// shortcut: its drawn bound taken as a flat disc at most 60 round.
			UInt8* node = thingsOnly ? nullptr : SceneNode(ref);
			float* b = node ? *(float**)(node + 0x20) : nullptr;
			if (b && b[3] > 0)
			{
				float r = b[3] < 60 ? b[3] : 60, ex = surface[0] - b[0], ey = surface[1] - b[1];
				if (ex * ex + ey * ey < r * r && fabsf(surface[2] - b[2]) < 60 && Condition("GetDead", ref) != 0) return g_hover = ref;
			}
			// Or the ray within 28 of one of its bones, wherever the body lies (BoneRay).
			if (node && !onPerson && Condition("GetDead", ref) != 0)
			{
				float near2 = BoneRay(node, origin, dir, maxZ);
				if (near2 >= 0 && near2 < 28 * 28) return g_hover = ref;
			}
		}
	float nearest = 1e9f;
	if (surface && !onPerson)
		for (TESObjectCELL* cell : ExploreCells())
		for (auto it = cell->objectList.Begin(); !it.End(); ++it)
		{
			TESObjectREFR* ref = it.Get();
			UInt8 type = ref && ref->baseForm ? ref->baseForm->typeID : 0;
			if (ref == player || !Usable(ref) || type == kForm_NPC || type == kForm_Creature || ref->posZ > maxZ) continue;
			UInt8* node = SceneNode(ref);
			float* bound = node ? *(float**)(node + 0x20) : nullptr;
			if (!bound || bound[3] <= 0 || bound[3] > 150) continue;
			// A bigger one (the Satellite Uplink Terminal, 94, seen from its back) only above its base: its
			// sphere also holds the floor in front of it, where a click is a walk.
			if (bound[3] > 40 && surface[2] < ref->posZ + 30) continue;
			float d[3] = { surface[0] - bound[0], surface[1] - bound[1], surface[2] - bound[2] };
			float apart = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
			if (apart <= bound[3] + 8 && apart < nearest) { nearest = apart; g_hover = ref; }
		}
	if (g_hover) return g_hover;
	float best = 1;
	for (TESObjectCELL* cell : ExploreCells())
	for (auto it = cell->objectList.Begin(); !it.End(); ++it)
	{
		TESObjectREFR* ref = it.Get();
		if (ref == player || !Usable(ref) || ref->posZ > maxZ) continue;	// not usable, or above the ceiling cut
		float radius = PickRadius(ref->baseForm->typeID);
		bool actor = ref->baseForm->typeID == kForm_NPC || ref->baseForm->typeID == kForm_Creature;
		if (actor && thingsOnly) continue;
		// Nothing drawn, nothing to point at: The Pitt's "Gas Valve" activators have no model, and one took
		// the click meant for the train yard's gate, another the one for a dead slave (2026-11-25).
		UInt8* node = SceneNode(ref);
		float* drawn = node ? *(float**)(node + 0x20) : nullptr;
		if (!drawn || drawn[3] <= 0) continue;
		// Aimed at the middle of what is drawn, not at the reference's position: 60 above the feet missed a dead
		// slave sitting against the pen's fence, and the train yard's gate turns on a post 190 from its middle
		// (2026-11-25).
		float at[3] = { drawn[0], drawn[1], drawn[2] };
		if (ExploreKeypadKey(ref)) ExploreKeypadPlace(ref, at);	// drawn far from its position
		// With the point under the pointer known, only a thing that point lies by: the ray's 60 to 80
		// round alone took containers and items a few steps off a click on open floor (user, 2026-12-16).
		// By it: within what is drawn, across (at least 24, so small things stay easy to hit), and on one
		// bigger than 40 above its base, as above: the floor in front of it is a walk.
		if (!actor && surface)
		{
			float ex = surface[0] - at[0], ey = surface[1] - at[1], reach = (std::max)(drawn[3], 24.0f);
			if (ex * ex + ey * ey > reach * reach || (drawn[3] > 40 && surface[2] < ref->posZ + 30)) continue;
		}
		// Someone: the ray through the body, an upright cylinder about as wide as what is drawn (a radroach 24
		// round, a person 35) from the feet to twice the height of its middle, not within 55 of the middle: a
		// click on the floor beside a radroach took the radroach (user, 2026-12-16).
		if (actor)
		{
			float flat = dir[0] * dir[0] + dir[1] * dir[1];
			if (flat < 1e-6f) continue;
			float round = (std::min)(35.0f, (std::max)(20.0f, drawn[3] * 0.6f)), tall = (std::min)(140.0f, (std::max)(20.0f, 2 * (at[2] - ref->posZ)));
			float t = ((at[0] - origin[0]) * dir[0] + (at[1] - origin[1]) * dir[1]) / flat;	// nearest to its axis, seen from above
			float dx = origin[0] + dir[0] * t - at[0], dy = origin[1] + dir[1] * t - at[1], across = dx * dx + dy * dy;
			if (across >= round * round) continue;
			// The heights at which the ray goes in and comes out of the cylinder must reach the body's.
			float half = sqrtf((round * round - across) / flat), in = origin[2] + dir[2] * (t - half) - ref->posZ, out = origin[2] + dir[2] * (t + half) - ref->posZ;
			if ((std::max)(in, out) < 0 || (std::min)(in, out) > tall) continue;
			float score = sqrtf(across) / round;
			if (score < best) { best = score; g_hover = ref; }
			continue;
		}
		float p[3] = { at[0] - origin[0], at[1] - origin[1], at[2] - origin[2] };
		float along = p[0] * dir[0] + p[1] * dir[1] + p[2] * dir[2];
		if (along > person) continue;
		float off[3] = { p[0] - dir[0] * along, p[1] - dir[1] * along, p[2] - dir[2] * along };
		float score = sqrtf(off[0] * off[0] + off[1] * off[1] + off[2] * off[2]) / radius;
		if (score < best) { best = score; g_hover = ref; }
	}
	return g_hover;
}

// Taking it, or from it, would be stealing: a loose item or a container that belongs to someone (the owner on
// the thing, or else on its cell: a person, or a faction the player is not in). The game shows this with a red prompt.
bool ExploreOwned(TESObjectREFR* ref)
{
	PlayerCharacter* player = PlayerCharacter::GetSingleton();
	if (!ref || !ref->baseForm || !player || (PickRadius(ref->baseForm->typeID) != 65 && ref->baseForm->typeID != kForm_Container)) return false;
	ExtraOwnership* own = (ExtraOwnership*)ref->extraDataList.GetByType(kExtraData_Ownership);
	if (!own && ref->parentCell) own = (ExtraOwnership*)ref->parentCell->extraDataList.GetByType(kExtraData_Ownership);
	TESForm* owner = own ? own->owner : nullptr;
	if (!owner || IsBadReadPtr(owner, 0x18)) return false;
	if (owner->typeID == kForm_Faction) return Condition("GetInFaction", player, owner) == 0;
	return owner != player->baseForm;
}

// A click on it would steal at once, so it is asked for twice: the mode took a cup off Three Dog's table on a
// stray click and he drew on the player (2026-11-24). A container only opens.
bool ExploreTheft(TESObjectREFR* ref) { return ExploreOwned(ref) && ref->baseForm->typeID != kForm_Container; }

// A key of a keypad: a usable thing named with one digit, or "Enter". The purifier's keypad is eleven
// such things at one position, their shapes 6 units apart: four pixels on the screen at the nearest
// zoom, too small to click. So a click on any of them only walks up to the keypad, and with the pointer
// on it the keyboard's digits and Enter press the keys (ExploreTick).
bool ExploreKeypadKey(TESObjectREFR* ref)
{
	const char* name = ref ? RefName(ref) : "";
	return ref && ref->baseForm && ref->baseForm->typeID == kForm_Activator && ((isdigit((unsigned char)name[0]) && !name[1]) || !_stricmp(name, "Enter"));
}

// Where a key is: the middle of its drawn shape (the purifier's keys all have one position, 300 units
// from where they are drawn); its position when it has no shape.
void ExploreKeypadPlace(TESObjectREFR* key, float out[3])
{
	UInt8* node = SceneNode(key);
	float* bound = node ? *(float**)(node + 0x20) : nullptr;
	out[0] = bound && bound[3] > 0 ? bound[0] : key->posX;
	out[1] = bound && bound[3] > 0 ? bound[1] : key->posY;
	out[2] = bound && bound[3] > 0 ? bound[2] : key->posZ;
}

void ExploreUse(TESObjectREFR* ref)
{
	g_pendingUse = ref;
}

void ExploreTick()
{
	if (g_pendingUse)
	{
		TESObjectREFR* ref = g_pendingUse;
		g_pendingUse = nullptr;
		// A pile of several (loose ammunition, a dropped stack) is one thing with a count.
		ExtraCount* pile = (ExtraCount*)ref->extraDataList.GetByType(kExtraData_Count);
		int count = pile && pile->count > 1 ? pile->count : 1;
		Log("use: %08X %s%s", ref->refID, RefName(ref), count > 1 ? (" x" + std::to_string(count)).c_str() : "");
		TESForm* base = ref->baseForm;
		std::string name = RefName(ref);	// a taken pile may be gone once activated
		bool item = PickRadius(base->typeID) == 65;
		TESObjectREFR* player = PlayerCharacter::GetSingleton();
		double had = item ? Condition("GetItemCount", player, base) : 0;
		// The same as the player pressing Activate on it. The 1 runs the thing's own OnActivate script, as
		// a press does; without it the script is passed over, and Vault 101's door control pod (its script
		// sets the quest stage and opens the door) did nothing on a click (2026-11-24).
		RunConsoleLine("Activate player 1", ref);
		// The game takes an item without a word when it is activated this way; the bar's log says it.
		int got = item ? (int)(Condition("GetItemCount", player, base) - had + 0.5) : 0;
		if (got > 0)
		{
			// Activated by a script, the game takes one of a pile: a clip of 5.56mm gave one round
			// (CheerfulOptimist, Nexus, 2026-12-17). The rest are added here.
			// shortcut: the rest of an owned pile is not marked stolen; take it with E in first person for that.
			if (got < count)
			{
				char line[64];
				sprintf_s(line, "player.AddItem %08X %d 1", base->refID, count - got);
				RunConsoleLine(line);
				Log("use: took %d of the pile, added the other %d", got, count - got);
			}
			HudLog(("You take " + name + (count > 1 ? " (" + std::to_string(count) + ")" : "") + ".").c_str());
		}
	}
	static TESObjectREFR* logged = nullptr;
	if (g_hover != logged)
	{
		logged = g_hover;
		if (g_hover) Log("hover: %08X %s", g_hover->refID, RefName(g_hover));
		else Log("hover: none");
	}
	if (ExploreKeypadKey(g_hover))
	{
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		float place[3];
		ExploreKeypadPlace(g_hover, place);
		float dx = place[0] - player->posX, dy = place[1] - player->posY;
		bool near_ = dx * dx + dy * dy < 250 * 250;
		HudText(1, near_ ? Fo1() ? "Type the code, then Enter" : "Keypad - type the code, then Enter" : "Keypad - click to walk up");
		// Each key of the keyboard on its press: the row of digits, the number pad, Enter.
		static bool was[21];
		for (int k = 0; k < 21; ++k)
		{
			int vk = k < 10 ? '0' + k : k < 20 ? VK_NUMPAD0 + k - 10 : VK_RETURN;
			bool down = GetForegroundWindow() == g_hwnd && (GetAsyncKeyState(vk) & 0x8000) != 0;
			bool pressed = down && !was[k];
			was[k] = down;
			if (!pressed || !near_) continue;
			char wanted[8] = "Enter";
			if (k < 20) sprintf(wanted, "%d", k % 10);
			for (TESObjectREFR* key : ExploreUsable())
				if (ExploreKeypadKey(key) && !_stricmp(RefName(key), wanted) && fabsf(key->posX - g_hover->posX) < 60 && fabsf(key->posY - g_hover->posY) < 60)
				{
					HudLog((std::string("Keypad: ") + wanted).c_str());
					ExploreUse(key);
					break;
				}
		}
		return;
	}
	bool owned = ExploreOwned(g_hover);	// Fallout 1's bar has room for little more than the name (the click itself warns of theft); before " - " the bar shortens it
	HudText(1, g_hover ? (ExploreLabel(g_hover) + (Fo1() ? owned ? " - not yours" : "" : ExploreTheft(g_hover) ? " - not yours: click twice to steal" : owned ? " - not yours: taking is stealing" : " - click to walk up and use")).c_str() : "");
}

void ExploreReset()
{
	g_pendingUse = nullptr;
	g_hover = nullptr;
}
