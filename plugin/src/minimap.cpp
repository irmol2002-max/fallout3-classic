// The minimap: the ground around the player that can be walked on (the game's own navigation meshes,
// so it works indoors as well as out), in the HUD's colour and turned the way the view is turned, with
// the player, the people about, doors, places and the quest's target on it. main.cpp draws it over the
// finished frame (DrawOverlay); its shapes are worked out here.
#include "iso.h"
#include "nav.h"
#include "fose/GameExtraData.h"
#include <d3d9.h>
#include <cmath>
#ifdef GAME_NV
#include "nvse/GameSettings.h"
#endif

// The HUD's colour, which the map's lines and frame take: Fallout 3's green; in New Vegas the player's own HUD
// colour, uHUDColor (0xRRGGBBAA, amber unless changed in the display settings; read each frame, so a change
// shows at once). The user asked for New Vegas's colours, 2026-12-18.
struct Rgb { int r, g, b; };
static Rgb HudColour()
{
	if (Fo1()) return { 60, 248, 0 };	// the full Fallout 1 interface's letters
#ifdef GAME_NV
	static Setting* setting = nullptr;
	if (!setting) GetIniSetting("uHUDColor:Interface", &setting);
	if (setting) { UInt32 v = setting->data.uint; return { (int)(v >> 24), (int)(v >> 16 & 0xFF), (int)(v >> 8 & 0xFF) }; }
#endif
	return { 26, 255, 128 };
}

bool g_minimap = true;			// ini [Minimap] Show; the N key
float g_minimapRange = 3000;	// ini [Minimap] Range: game units from the map's middle to its edge outdoors (half indoors)
bool g_questLog = true;			// ini [Minimap] QuestLog: the quest tracker under the map (hud.cpp)

namespace {

enum Kind { kPerson, kFoe, kDoor, kPlace };
struct Blip { TESObjectREFR* ref; Kind kind; };
std::vector<Blip> g_blips;		// worked out four times a second (MinimapTick), drawn every frame
std::vector<NavPoint> g_targets;	// where the quest's targets are, or the doors toward them
float g_box[4];					// the map's place last drawn, in fractions of the window: left, top, right, bottom

TESWorldSpace* WorldOf(TESObjectCELL* cell)	// null indoors (cell +0xC0, see ExploreCells)
{
	return cell && !IsBadReadPtr(cell, 0xC4) ? *(TESWorldSpace**)((UInt8*)cell + 0xC0) : nullptr;
}

// A reference's cell. A persistent one out in a part of the world that is not loaded has none (a quest
// target in Big Town, the outside of a door, seen 2026-12-18); its home is then its persistent cell
// (extra data 0x0C, the cell at +0xC), which belongs to the same world.
TESObjectCELL* CellOf(TESObjectREFR* ref)
{
	if (ref->parentCell) return ref->parentCell;
	UInt8* extra = (UInt8*)ref->extraDataList.GetByType(kExtraData_PersistentCell);
	TESObjectCELL* cell = extra && !IsBadReadPtr(extra, 0x10) ? *(TESObjectCELL**)(extra + 0xC) : nullptr;
	return cell && !IsBadReadPtr(cell, 0xC4) ? cell : nullptr;
}

TESObjectREFR* FarDoor(TESObjectREFR* door)	// the door on the far side of a load door, or null
{
	ExtraTeleport* teleport = (ExtraTeleport*)door->extraDataList.GetByType(kExtraData_Teleport);
	TESObjectREFR* far_ = teleport && teleport->data ? teleport->data->linkedDoor : nullptr;
	return far_ && !IsBadReadPtr(far_, 0x60) && CellOf(far_) ? far_ : nullptr;
}

bool Reachable(TESObjectCELL* cell, TESObjectCELL* here)	// that cell is the player's, or out in the same world
{
	return cell == here || (WorldOf(here) && WorldOf(cell) == WorldOf(here));
}

// Where to go for a quest target: the target itself when it is in the player's cell or out in the same
// world, else the nearest door this side that leads toward it. Load doors are persistent, so the far
// cell's doors are known even when it is not loaded.
// shortcut: one door between the player and the target; a target two cells away (an interior off another
// interior) gets no marker until the player is one door from it.
bool TargetPlace(PlayerCharacter* player, TESObjectREFR* target, NavPoint* out)
{
	TESObjectCELL* there = CellOf(target), *here = player->parentCell;
	if (!there || !here) return false;
	if (Reachable(there, here)) { *out = { target->posX, target->posY, target->posZ }; return true; }
	float best = 1e30f;
	auto consider = [&](TESObjectREFR* door) {
		float dx = door->posX - player->posX, dy = door->posY - player->posY;
		if (dx * dx + dy * dy < best) { best = dx * dx + dy * dy; *out = { door->posX, door->posY, door->posZ }; }
	};
	// The doors of the target's cell whose far side is where the player is: the way in.
	for (auto it = there->objectList.Begin(); !it.End(); ++it)
		if (TESObjectREFR* door = it.Get())
			if (TESObjectREFR* far_ = FarDoor(door))
				if (Reachable(CellOf(far_), here)) consider(far_);
	// Indoors, with the target outside or in a place whose door is outside: the player's way out to that world.
	if (best == 1e30f && !WorldOf(here))
	{
		std::vector<TESWorldSpace*> worlds;
		if (WorldOf(there)) worlds.push_back(WorldOf(there));
		else
			for (auto it = there->objectList.Begin(); !it.End(); ++it)
				if (TESObjectREFR* door = it.Get())
					if (TESObjectREFR* far_ = FarDoor(door))
						if (WorldOf(CellOf(far_))) worlds.push_back(WorldOf(CellOf(far_)));
		for (auto it = here->objectList.Begin(); !it.End(); ++it)
			if (TESObjectREFR* door = it.Get())
				if (TESObjectREFR* far_ = FarDoor(door))
					if (WorldOf(CellOf(far_)) && std::find(worlds.begin(), worlds.end(), WorldOf(CellOf(far_))) != worlds.end())
						consider(door);
	}
	return best < 1e30f;
}

// The current quest objective's targets: PlayerCharacter +0x618 (FOSE) is the objective the game shows;
// its +0x14 is a list { target, next } of 0x10-byte targets with the reference at +0xC (the layout New
// Vegas, built on this engine, has; logged by "!questdbg"). A target's conditions are not checked.
// The objective the game shows. Fallout 3 keeps that one at PlayerCharacter +0x618. New Vegas keeps a
// list of every objective it has shown (+0x6BC): the one taken is the active quest's, displayed and not
// completed (status bits 1 and 2), with the highest index, the furthest along.
static UInt8* ShownObjective(PlayerCharacter* player)
{
#ifdef GAME_NV
	UInt8* best = nullptr;
	int guard = 0;
	for (auto* n = player->questObjectiveList.Head(); n && guard < 256; n = n->next, ++guard)
	{
		UInt8* o = (UInt8*)n->data;
		if (!o || IsBadReadPtr(o, 0x24) || *(TESQuest**)(o + 0x10) != player->quest || (*(UInt32*)(o + 0x20) & 3) != 1) continue;
		if (!best || *(UInt32*)(o + 4) > *(UInt32*)(best + 4)) best = o;
	}
	return best;
#else
	return (UInt8*)player->questObjective;
#endif
}

std::vector<TESObjectREFR*> QuestTargets(PlayerCharacter* player)
{
	std::vector<TESObjectREFR*> refs;
	UInt8* objective = ShownObjective(player);
	if (!objective || IsBadReadPtr(objective, 0x24)) return refs;
	struct Node { UInt8* target; Node* next; };
	int guard = 0;
	for (Node* n = (Node*)(objective + 0x14); n && guard < 16 && !IsBadReadPtr(n, 8); n = n->next, ++guard)
	{
		TESObjectREFR* ref = n->target && !IsBadReadPtr(n->target, 0x10) ? *(TESObjectREFR**)(n->target + 0xC) : nullptr;
		UInt8 type = ref && !IsBadReadPtr(ref, 0x60) ? ref->typeID : 0;
		if (type == kForm_Reference || type == kForm_ACHR || type == kForm_ACRE) refs.push_back(ref);
	}
	return refs;
}

}	// namespace

void MinimapReset() { g_blips.clear(); g_targets.clear(); }

void MinimapToggle()
{
	g_minimap = !g_minimap;
	Log("minimap: %s", g_minimap ? "shown" : "hidden");
}

// The map's place last drawn, in fractions of the window (left, top, right, bottom); null when it is not shown.
const float* MinimapBox() { return g_minimap && g_iso && g_box[2] > 0 ? g_box : nullptr; }

// For the quest tracker: the shown objective's quest name and text, and how far it is (game units) to its
// nearest target, or to the door toward it; -1 when no place is known. False when there is no objective.
bool MinimapObjective(std::string* quest, std::string* objective, float* distance)
{
	PlayerCharacter* player = PlayerCharacter::GetSingleton();
	UInt8* o = player ? ShownObjective(player) : nullptr;
	if (!o || IsBadReadPtr(o, 0x24)) return false;
	const char* text = *(const char**)(o + 8);
	*objective = text && !IsBadStringPtrA(text, 512) ? text : "";
	TESForm* form = *(TESForm**)(o + 0x10);
	TESFullName* name = form && !IsBadReadPtr(form, 0x18) && form->typeID == kForm_Quest ? form->GetFullName() : nullptr;
	*quest = name && name->name.m_data && !IsBadStringPtrA(name->name.m_data, 256) ? name->name.m_data : "";
	*distance = -1;
	for (const NavPoint& p : g_targets)
	{
		float dx = p.x - player->posX, dy = p.y - player->posY, d = sqrtf(dx * dx + dy * dy);
		if (*distance < 0 || d < *distance) *distance = d;
	}
	return !objective->empty();
}

bool MinimapContains(float x, float y, float width, float height)
{
	return g_minimap && g_iso && x >= g_box[0] * width && x < g_box[2] * width && y >= g_box[1] * height && y < g_box[3] * height;
}

// Who and what is about, four times a second: people (red for those after the player), load doors,
// places on the world map, and where the quest's targets are.
void MinimapTick()
{
	static DWORD last = 0;
	DWORD now = GetTickCount();
	if (now - last < 250) return;
	last = now;
	g_blips.clear();
	g_targets.clear();
	PlayerCharacter* player = PlayerCharacter::GetSingleton();
	if (!g_minimap || !g_iso || !player || !player->parentCell) return;
	float reach = (WorldOf(player->parentCell) ? g_minimapRange : g_minimapRange / 2) * 1.5f;	// a little past the map's corners
	for (TESObjectCELL* cell : ExploreCells())
		for (auto it = cell->objectList.Begin(); !it.End(); ++it)
		{
			TESObjectREFR* ref = it.Get();
			if (!ref || ref == player || !ref->baseForm || (ref->flags & 0x820)) continue;	// 0x820: deleted or disabled
			if (fabsf(ref->posX - player->posX) > reach || fabsf(ref->posY - player->posY) > reach) continue;
			UInt8 type = ref->baseForm->typeID;
			if (type == kForm_NPC || type == kForm_Creature)
			{
				if (Condition("GetDead", ref) == 0) g_blips.push_back({ ref, Hostile(ref, player) || CombatEnemy(ref) ? kFoe : kPerson });
			}
			else if (type == kForm_Door) { if (FarDoor(ref)) g_blips.push_back({ ref, kDoor }); }
			else if (ref->extraDataList.GetByType(kExtraData_MapMarker)) g_blips.push_back({ ref, kPlace });
		}
	NavPoint at;
	for (TESObjectREFR* target : QuestTargets(player))
		if (TargetPlace(player, target, &at)) g_targets.push_back(at);
}

// The map's triangles in back-buffer pixels (width x height), for the view turned yaw degrees; clip is
// the square they are to be cut to. False when it is not shown.
bool MinimapBuild(float width, float height, float yaw, std::vector<RingVertex>& out, RECT* clip)
{
	PlayerCharacter* player = PlayerCharacter::GetSingleton();
	if (!g_minimap || !g_iso || !player || !player->parentCell || width <= 0 || height <= 0) return false;
	bool indoors = !WorldOf(player->parentCell);
	float range = indoors ? g_minimapRange / 2 : g_minimapRange;
	float size = roundf(height * 0.26f), margin = roundf(height * 0.025f);
	float left = width - margin - size, top = margin, cx = left + size / 2, cy = top + size / 2, scale = size / 2 / range;
	*clip = { (LONG)left, (LONG)top, (LONG)(left + size), (LONG)(top + size) };
	g_box[0] = left / width; g_box[1] = top / height; g_box[2] = (left + size) / width; g_box[3] = (top + size) / height;
	float s = sinf(yaw * 3.14159265f / 180), c = cosf(yaw * 3.14159265f / 180), px = player->posX, py = player->posY, pz = player->posZ;
	// A world point on the map: screen up is the camera's heading (WorldToScreen's right and up, flattened).
	auto at = [&](float x, float y, float* mx, float* my) {
		float dx = x - px, dy = y - py;
		*mx = cx + (dx * c - dy * s) * scale;
		*my = cy - (dx * s + dy * c) * scale;
	};
	auto tri = [&](float ax, float ay, float bx, float by, float qx, float qy, DWORD colour) {
		out.push_back({ ax, ay, 0, 1, colour }); out.push_back({ bx, by, 0, 1, colour }); out.push_back({ qx, qy, 0, 1, colour });
	};
	auto rect = [&](float x0, float y0, float x1, float y1, DWORD colour) { tri(x0, y0, x1, y0, x1, y1, colour); tri(x0, y0, x1, y1, x0, y1, colour); };
	auto line = [&](float ax, float ay, float bx, float by, float half, DWORD colour) {
		float dx = bx - ax, dy = by - ay, length = sqrtf(dx * dx + dy * dy);
		if (length < 0.01f) return;
		float nx = -dy / length * half, ny = dx / length * half;
		tri(ax + nx, ay + ny, bx + nx, by + ny, bx - nx, by - ny, colour);
		tri(ax + nx, ay + ny, bx - nx, by - ny, ax - nx, ay - ny, colour);
	};
	auto shade = [](int r, int g, int b, float f, int a = 235) { return (DWORD)D3DCOLOR_ARGB(a, (int)(r * f), (int)(g * f), (int)(b * f)); };
	float px1 = (std::max)(1.0f, height / 720);	// a pixel at 720 lines
	const Rgb hud = HudColour();
	// The ground is the HUD colour, dark (Fallout 3's own pair kept as it was).
	const Rgb own = { (int)(hud.r * 0.3f), (int)(hud.g * 0.3f), (int)(hud.b * 0.3f) };
	const Rgb ground = G(Fo1() ? own : Rgb({ 20, 78, 44 }), own);

	rect(left, top, left + size, top + size, D3DCOLOR_ARGB(185, 0, 0, 0));

	// The ground. Away from the player's own height it fades: indoors the floors above and below go, outdoors
	// a hill or a walkway overhead only dims. Water is blue (triangle flag 0x200), and the edges where
	// the walkable ground ends are drawn in the HUD's colour: those are the walls, rocks and buildings.
	float far2 = range * 1.5f * range * 1.5f;
	for (const NavMeshView& mesh : LoadedNavMeshes())
		for (unsigned t = 0; t < mesh.numTris; ++t)
		{
			const NavTri& n = mesh.tris[t];
			const float* v[3] = { mesh.verts + n.v[0] * 3, mesh.verts + n.v[1] * 3, mesh.verts + n.v[2] * 3 };
			if (n.v[0] >= mesh.numVerts || n.v[1] >= mesh.numVerts || n.v[2] >= mesh.numVerts) continue;
			float mx = (v[0][0] + v[1][0] + v[2][0]) / 3 - px, my = (v[0][1] + v[1][1] + v[2][1]) / 3 - py;
			if (mx * mx + my * my > far2) continue;
			float dz = fabsf((v[0][2] + v[1][2] + v[2][2]) / 3 - pz), f = 1 - (std::min)(1.0f, (std::max)(0.0f, (dz - 150) / 300));
			if (indoors && f <= 0) continue;
			if (!indoors) f = (std::max)(f, 0.35f);
			float sx[3], sy[3];
			for (int k = 0; k < 3; ++k) at(v[k][0], v[k][1], &sx[k], &sy[k]);
			tri(sx[0], sy[0], sx[1], sy[1], sx[2], sy[2], (n.flags & 0x200) ? shade(30, 70, 120, f) : shade(ground.r, ground.g, ground.b, f));
			for (int e = 0; e < 3; ++e)
				if (!(n.flags & (1u << e)) && n.edge[e] < 0)
					line(sx[e], sy[e], sx[(e + 1) % 3], sy[(e + 1) % 3], px1 * 0.9f, shade(hud.r, hud.g, hud.b, f, 245));
		}

	// Places, doors and people, each on a dark rim.
	auto blob = [&](float x, float y, float r, DWORD colour, bool diamond) {
		for (int layer = 0; layer < 2; ++layer)
		{
			float q = layer ? r : r + px1 * 1.2f;
			DWORD col = layer ? colour : D3DCOLOR_ARGB(220, 0, 0, 0);
			if (diamond) { tri(x, y - q, x + q, y, x, y + q, col); tri(x, y - q, x, y + q, x - q, y, col); }
			else rect(x - q, y - q, x + q, y + q, col);
		}
	};
	for (int pass = 0; pass < 4; ++pass)	// places under doors under people under foes
		for (const Blip& b : g_blips)
		{
			if (b.kind != (Kind)(pass == 0 ? kPlace : pass == 1 ? kDoor : pass == 2 ? kPerson : kFoe)) continue;
			float x, y;
			at(b.ref->posX, b.ref->posY, &x, &y);
			if (x < left || y < top || x > left + size || y > top + size) continue;
			switch (b.kind)
			{
			case kPlace: blob(x, y, px1 * 4.5f, D3DCOLOR_ARGB(255, 235, 235, 225), true); break;
			// Doors orange, but pale blue in New Vegas, where orange is the HUD's own colour.
			case kDoor: blob(x, y, px1 * 2.5f, G(D3DCOLOR_ARGB(255, 255, 185, 50), D3DCOLOR_ARGB(255, 190, 225, 255)), false); break;
			case kPerson: blob(x, y, px1 * 2, D3DCOLOR_ARGB(255, 175, 255, 195), true); break;
			case kFoe: blob(x, y, px1 * 2.8f, D3DCOLOR_ARGB(255, 235, 40, 30), true); break;
			}
		}

	// The quest's targets: a marker on the map, or at its edge toward one further away.
	for (const NavPoint& p : g_targets)
	{
		float x, y;
		at(p.x, p.y, &x, &y);
		float dx = x - cx, dy = y - cy, edge = size / 2 - px1 * 9, out_ = (std::max)(fabsf(dx), fabsf(dy));
		float r = px1 * 5.5f;
		if (out_ > edge)
		{
			// At the edge, an arrowhead pointing out toward it.
			x = cx + dx * edge / out_; y = cy + dy * edge / out_;
			float length = sqrtf(dx * dx + dy * dy), ux = dx / length, uy = dy / length;
			for (int layer = 0; layer < 2; ++layer)
			{
				float q = layer ? r : r + px1 * 1.5f;
				DWORD col = layer ? D3DCOLOR_ARGB(255, 255, 240, 110) : D3DCOLOR_ARGB(230, 0, 0, 0);
				float tx = x + ux * q, ty = y + uy * q;
				tri(tx, ty, x - ux * q - uy * q, y - uy * q + ux * q, x - ux * q + uy * q, y - uy * q - ux * q, col);
			}
		}
		else
			for (int layer = 0; layer < 2; ++layer)	// a pin: a triangle pointing down at the spot
			{
				float q = layer ? r : r + px1 * 1.5f;
				DWORD col = layer ? D3DCOLOR_ARGB(255, 255, 240, 110) : D3DCOLOR_ARGB(230, 0, 0, 0);
				tri(x, y + (layer ? 0 : px1 * 1.5f), x + q, y - q * 1.7f, x - q, y - q * 1.7f, col);
			}
	}

	// The player: an arrow the way they face (rotZ: radians clockwise from north).
	{
		float a = player->rotZ - yaw * 3.14159265f / 180, ux = sinf(a), uy = -cosf(a), r = px1 * 6;
		for (int layer = 0; layer < 2; ++layer)
		{
			float q = layer ? r : r + px1 * 1.5f;
			DWORD col = layer ? D3DCOLOR_ARGB(255, 255, 255, 255) : D3DCOLOR_ARGB(230, 0, 0, 0);
			tri(cx + ux * q, cy + uy * q, cx - ux * q * 0.7f - uy * q * 0.75f, cy - uy * q * 0.7f + ux * q * 0.75f,
				cx - ux * q * 0.7f + uy * q * 0.75f, cy - uy * q * 0.7f - ux * q * 0.75f, col);
		}
	}

	// North: an "N" on the edge, the way north lies.
	{
		float nx = -s, ny = -c, edge = size / 2 - px1 * 10, out_ = (std::max)(fabsf(nx), fabsf(ny));
		float x = cx + nx * edge / out_, y = cy + ny * edge / out_, g = px1 * 5, w = px1 * 1.1f;
		DWORD green = D3DCOLOR_ARGB(255, hud.r, hud.g, hud.b);
		rect(x - g - px1 * 2, y - g - px1 * 2, x + g + px1 * 2, y + g + px1 * 2, D3DCOLOR_ARGB(220, 0, 0, 0));
		line(x - g * 0.6f, y + g * 0.8f, x - g * 0.6f, y - g * 0.8f, w, green);
		line(x - g * 0.6f, y - g * 0.8f, x + g * 0.6f, y + g * 0.8f, w, green);
		line(x + g * 0.6f, y + g * 0.8f, x + g * 0.6f, y - g * 0.8f, w, green);
	}

	// The frame, in the HUD's colour.
	DWORD frame = D3DCOLOR_ARGB(235, hud.r, hud.g, hud.b);
	float b = px1 * 1.5f;
	rect(left, top, left + size, top + b, frame);
	rect(left, top + size - b, left + size, top + size, frame);
	rect(left, top, left + b, top + size, frame);
	rect(left + size - b, top, left + size, top + size, frame);
	return true;
}

// "!questdbg": what the quest target reading sees, for checking its layout in a game.
void MinimapDebugQuest()
{
	PlayerCharacter* player = PlayerCharacter::GetSingleton();
	if (!player) return;
	TESForm* quest = (TESForm*)player->quest;
	UInt8* objective = ShownObjective(player);
	Log("questdbg: quest %p (type %02X id %08lX), objective %p", quest, quest && !IsBadReadPtr(quest, 0x18) ? quest->typeID : 0,
		quest && !IsBadReadPtr(quest, 0x18) ? quest->refID : 0, objective);
	if (!objective || IsBadReadPtr(objective, 0x24)) return;
	const UInt32* o = (const UInt32*)objective;
	const char* text = *(const char**)(objective + 8);
	Log("questdbg: objective %lu '%s', words %08lX %08lX %08lX %08lX %08lX %08lX %08lX %08lX", o[1],
		text && !IsBadStringPtrA(text, 200) ? text : "?", o[1], o[2], o[3], o[4], o[5], o[6], o[7], o[8]);
	struct Node { UInt8* target; Node* next; };
	int guard = 0;
	for (Node* n = (Node*)(objective + 0x14); n && guard < 16 && !IsBadReadPtr(n, 8); n = n->next, ++guard)
	{
		if (!n->target || IsBadReadPtr(n->target, 0x10)) { Log("questdbg:  node %d: target %p", guard, n->target); continue; }
		const UInt32* t = (const UInt32*)n->target;
		TESObjectREFR* ref = *(TESObjectREFR**)(n->target + 0xC);
		bool isRef = ref && !IsBadReadPtr(ref, 0x60);
		NavPoint at = {};
		bool placed = isRef && TargetPlace(player, ref, &at);
		Log("questdbg:  node %d: %08lX %08lX %08lX %08lX; ref type %02X id %08lX '%s' at (%.0f %.0f %.0f) cell %p; shown at %s (%.0f %.0f %.0f)",
			guard, t[0], t[1], t[2], t[3], isRef ? ref->typeID : 0, isRef ? ref->refID : 0, isRef ? RefName(ref) : "",
			isRef ? ref->posX : 0, isRef ? ref->posY : 0, isRef ? ref->posZ : 0, isRef ? CellOf(ref) : nullptr,
			placed ? "yes" : "no", at.x, at.y, at.z);
	}
	int counts[4] = {};
	for (const Blip& b : g_blips) ++counts[b.kind];
	Log("questdbg: blips: %d people, %d foes, %d doors, %d places; %zu targets", counts[0], counts[1], counts[2], counts[3], g_targets.size());
}
