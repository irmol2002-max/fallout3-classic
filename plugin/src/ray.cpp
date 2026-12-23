// The game's own collision ray cast, and the two things the isometric view needs it for: the real
// surface under the cursor, and whatever stands between the camera and the player.
#include "iso.h"
#include "fose/GameAPI.h"
#include "fose/GameRTTI.h"
#include <algorithm>
#include <map>
#include <set>
#include <vector>

// Found in Ghidra 2026-11-18 (exe 1.7.0.3), starting from the cast at 0x0046B830:
//   0x00468F40                the ray record's constructor (0xB0 bytes, 16-byte aligned)
//   0x00469050 / 0x00469BD0   set the ray's start / end from game units
//   record +0x24              collision filter: the ray's layer in the low 7 bits
//   0x004371B0                a cell's collision world (interior: its own, exterior: the shared one)
//   world vtable slot 50      (0x008D6D50, "TtPickObject") casts the ray; false on a miss, and also
//                             when the game's per-frame time budget for casts has run out
//   record +0x40              how far along the ray the hit is (0..1); +0x80 the Havok body hit,
//                             whose own filter is at +0x1C
//   0x004780D0                Havok body -> scene node; 0x004E7B90 scene node -> reference
static bool CastOnce(TESObjectCELL* cell, const float from[3], const float to[3], RayHit* hit)
{
	__declspec(align(16)) UInt8 record[0xB0];
	((void (__thiscall*)(UInt8*))G(0x00468F40, 0x004A3C20))(record);
	((void (__thiscall*)(UInt8*, const float*))G(0x00469050, 0x004A3DA0))(record, from);
	((void (__thiscall*)(UInt8*, const float*))G(0x00469BD0, 0x004A3EB0))(record, to);
	*(UInt32*)(record + 0x24) = 35;	// layer CAMERAPICK: what the game's own third-person camera collides with
	void* world = cell ? ((void* (__thiscall*)(TESObjectCELL*))G(0x004371B0, 0x004543C0))(cell) : nullptr;
	if (!world) return false;
	if (!((bool (__thiscall*)(void*, UInt8*))(*(void***)world)[50])(world, record)) return false;
	UInt8* body = *(UInt8**)(record + 0x80);
	if (!body) return false;
	float fraction = *(float*)(record + 0x40);
	for (int i = 0; i < 3; ++i) hit->pos[i] = from[i] + (to[i] - from[i]) * fraction;
	hit->layer = *(UInt32*)(body + 0x1C) & 0x7F;
	void* node = ((void* (__cdecl*)(UInt8*))G(0x004780D0, 0x00C7FA90))(body);
	hit->ref = node ? ((TESObjectREFR* (__cdecl*)(void*))G(0x004E7B90, 0x0056F930))(node) : nullptr;
	return true;
}

// The first real surface: not the volumes that only mark a place (Havok layers 12 trigger, 21 acoustic space, 22 actor zone,
// 23 projectile zone, 31 avoid box). An actor zone stands in the yard of Vault 3 in New Vegas, never drawn: the hexes
// under it took no pointer (2026-12-23).
bool RayCast(TESObjectCELL* cell, const float from[3], const float to[3], RayHit* hit)
{
	float start[3] = { from[0], from[1], from[2] };
	for (int zone = 0; zone < 8; ++zone)
	{
		if (!CastOnce(cell, start, to, hit)) return false;
		if (hit->layer != 12 && hit->layer != 31 && (hit->layer < 21 || hit->layer > 23)) return true;
		float d[3] = { to[0] - hit->pos[0], to[1] - hit->pos[1], to[2] - hit->pos[2] }, left = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
		if (left < 1) return false;
		for (int i = 0; i < 3; ++i) start[i] = hit->pos[i] + d[i] / left * 0.5f;	// on from just inside it
	}
	return false;
}

// ---- things that hide the player ---------------------------------------------------------------
// A wall or a roof between the camera and the player is faded to a ghost (it still
// collides) for as long as it is in the way, and comes back when it no longer is.
// The fade is the engine's own: a reference's root node is a BSFadeNode, which the game fades in
// and out by distance; its "last" and "current" fade are the floats at +0xB4 and +0xB8, 1 = solid
// (layout from ButcherPeteFOSE's netimmerse.h; the game left a value written there alone in the
// Megaton test of 2026-11-18).
// shortcut: the whole object fades, not only the part in the way.
// How solid something in the way is drawn. It depends on how many layers lie over the player (g_layers:
// the drawn surfaces the pick met, or the things in the way), so that together they cover about a third:
// one wall 0.3, Lucas Simms's house (four layers) 0.1, Megaton's gate and wall at night (seven) 0.06, where
// at a fixed 0.15 each the player was a faint shape in the murk (2026-11-24).
static int g_layers = 1;
static float Ghost() { float g = 1 - powf(0.65f, 1.0f / (g_layers > 0 ? g_layers : 1)); return g < 0.05f ? 0.05f : g > 0.3f ? 0.3f : g; }
struct Occluder { DWORD lastInTheWay; float fade; };
static std::map<UInt32, Occluder> g_hidden;	// reference id -> its state; kept until it is solid again

// True while a reference is ghosted: a click then goes through it to what is behind.
static bool Hidden(TESObjectREFR* ref)
{
	auto it = ref ? g_hidden.find(ref->refID) : g_hidden.end();
	return it != g_hidden.end() && it->second.fade < 0.9f;
}

// The reference's scene node: virtual 0x1D0, as the game calls it in 0x00574540. Whether it takes an
// argument was not settled, so one is pushed and the stack pointer is put back either way.
UInt8* SceneNode(TESObjectREFR* ref)
{
	void* fn = (*(void***)ref)[0x1D0 / 4];
	UInt8* node;
	__asm
	{
		mov esi, esp
		push 0
		mov ecx, ref
		call fn
		mov esp, esi
		mov node, eax
	}
	return node;
}

// A named object in a scene graph. NiAVObject: name at +0x08, world position at +0x8C; NiNode: children
// at +0xA0 (array) and +0xA6 (count); NiObject virtual 3 returns the object if it is a node (layouts
// from Fallout3-FLOW, MIT, and ButcherPeteFOSE).
UInt8* FindBone(UInt8* obj, const char* name, int depth)
{
	if (!obj || !name || depth > 40 || IsBadReadPtr(obj, 0xA8)) return nullptr;
	const char* own = *(const char**)(obj + 8);
	if (own && !IsBadStringPtrA(own, 64) && _stricmp(own, name) == 0) return obj;
	typedef void* (__thiscall* IsNode_t)(void*);
	if (!((IsNode_t)(*(void***)obj)[3])(obj)) return nullptr;
	UInt8** children = *(UInt8***)(obj + 0xA0);
	UInt16 count = *(UInt16*)(obj + 0xA6);
	for (UInt16 i = 0; children && i < count; ++i)
		if (UInt8* found = FindBone(children[i], name, depth + 1)) return found;
	return nullptr;
}

// A big effect object: a moveable static or a light whose mesh is in the game's Effects folder (fog,
// steam, glows: the purifier's tank fog is the light PPurityFXTankFog01Light with the mesh
// Effects\PPurityFX\PPurityFXTankFog01.NIF), with no collision of its own (root node +0x1C, NiAVObject's
// collision object in f3_decomp) and a bounding sphere of 500 or more. The folder is what tells it from a
// lamp: a street light is a light with a mesh too, and its bound is the light's reach (2600 in Springvale).
// shortcut: collision is looked for on the root node only.
static bool EffectMesh(TESObjectREFR* ref)	// its mesh is in the Effects folder, whatever kind of object it is
{
	TESModel* model = DYNAMIC_CAST(ref->baseForm, TESForm, TESModel);
	const char* mesh = model ? model->nifPath.m_data : nullptr;
	return mesh && !_strnicmp(mesh, "Effects\\", 8);
}
static bool EffectType(TESObjectREFR* ref)
{
	UInt8 type = ref->baseForm ? ref->baseForm->typeID : 0;
	return (type == kForm_MoveableStatic || type == kForm_Light) && EffectMesh(ref);
}
static bool Effect(TESObjectREFR* ref, UInt8* node)
{
	float* bound = node ? *(float**)(node + 0x20) : nullptr;
	return EffectType(ref) && bound && bound[3] >= 500 && !*(void**)(node + 0x1C);
}

// References made while playing (ids FF......: projectiles' beams, dropped items, placed effects) are never
// ghosted: the game deletes them at will. Liberty Prime's "Laser Beam" was faded and then deleted by its
// script mid-fade, and the next fade step crashed in the engine's fade (0x00AEEF04, 2026-11-25).
static bool Lasting(TESObjectREFR* ref) { return ref && (ref->refID >> 24) != 0xFF; }

static void SetFade(UInt32 refID, float fade)
{
	TESForm* form = LookupFormByID(refID);	// null once the reference is gone (its cell was unloaded)
	UInt8* node = form ? SceneNode((TESObjectREFR*)form) : nullptr;
	if (!node) return;
	*(float*)(node + 0xB4) = *(float*)(node + 0xB8) = fade;
	// The two floats are the fade node's own record; what is drawn reads the alpha in each shape's shader
	// property, which the engine sets from them with 0x00AEEEC0 (node, alpha) only when its own fade moves.
	// Without this call a ghost showed on some objects and not on others (2026-11-24).
	((void (__cdecl*)(UInt8*, float))G(0x00AEEEC0, 0x00B6BB30))(node, fade);
	// Trees ignore the fade (the SpeedTree drawing does not read it): they are left out of the
	// drawing instead (node flags +0x30, bit 0), from the moment they start to fade until fully back.
	TESObjectREFR* ref = (TESObjectREFR*)form;
	if (ref->baseForm && (ref->baseForm->typeID == kForm_Tree || Effect(ref, node)))	// effects (fog, beams) do not fade either
	{
		UInt32* flags = (UInt32*)(node + 0x30);
		*flags = fade < 1.0f ? *flags | 1 : *flags & ~1u;
	}
}

// Every frame: moves each object's fade towards ghost or solid, about a fifth of a second either way.
bool OccludersGhosting() { return !g_hidden.empty(); }
bool g_occludersDebug = false;

void OccludersFrame()
{
	static DWORD last = GetTickCount();
	DWORD now = GetTickCount();
	float step = (now - last) * 0.004f;
	last = now;
	for (auto it = g_hidden.begin(); it != g_hidden.end();)
	{
		Occluder& o = it->second;
		float wanted = now - o.lastInTheWay < 400 ? Ghost() : 1.0f;	// a short memory, so an edge does not flicker
		o.fade = wanted < o.fade ? (std::max)(wanted, o.fade - step) : (std::min)(wanted, o.fade + step);
		SetFade(it->first, o.fade);
		// wanted too: a new one starts at 1 and stays there for a frame when the clock has not moved (above 64 frames a second)
		if (wanted >= 1.0f && o.fade >= 1.0f) it = g_hidden.erase(it); else ++it;
	}
}

void OccludersUpdate(TESObjectREFR* player, const float toCamera[3], bool enable, float reach)
{
	DWORD now = GetTickCount();
	TESObjectCELL* cell = player ? player->parentCell : nullptr;
	if (enable && cell)
	{
		// Never what the player stands on (a walkway with a railing would go, and the player would float).
		float feet[3] = { player->posX, player->posY, player->posZ + 60 }, below[3] = { feet[0], feet[1], feet[2] - 200 };
		RayHit floor;
		TESObjectREFR* standingOn = RayCast(cell, feet, below, &floor) ? floor.ref : nullptr;

		// Two rays from the player towards the camera, at knee and at head height. Each is followed
		// through everything it hits, until it is clear or meets the ground.
		// Indoors only the head ray: the knee ray there mostly meets shelves and clutter, while what
		// hides the player is a wall, which the head ray meets too.
		bool indoors = (*((UInt8*)cell + 0x24) & 1) != 0;
		int picked = 0;
		for (int ray = indoors ? 1 : 0; ray < 2; ++ray)
		{
			float from[3] = { player->posX, player->posY, player->posZ + (ray ? 110.0f : 40.0f) }, end[3];
			for (int i = 0; i < 3; ++i) end[i] = from[i] + toCamera[i] * 3000;
			for (int step = 0; step < 12; ++step)
			{
				RayHit hit;
				if (!RayCast(cell, from, end, &hit) || hit.layer == 13 || hit.layer == 17 || !hit.ref) break;	// 13 terrain, 17 ground
				UInt8 type = hit.ref->baseForm ? hit.ref->baseForm->typeID : 0;
				// Not characters, and not loose items (PickRadius 65): too small to hide anyone.
				if (hit.ref != player && hit.ref != standingOn && Lasting(hit.ref) && type != kForm_NPC && type != kForm_Creature && PickRadius(type) != 65)
				{
					auto found = g_hidden.insert({ hit.ref->refID, Occluder{ now, 1.0f } });
					found.first->second.lastInTheWay = now;
					if (found.second) Log("fade: %08X %s (%s)", hit.ref->refID, RefName(hit.ref), ray ? "head" : "knee");
				}
				float left = 0;
				for (int i = 0; i < 3; ++i)
				{
					from[i] = hit.pos[i] + toCamera[i] * 8;	// go on from just past the hit
					left += (end[i] - from[i]) * toCamera[i];
				}
				if (left < 20) break;
			}
		}
		// Outdoors, what is drawn between the camera and the player (PickDrawn), whatever its collision:
		// the shacks of Megaton and the rocks at Vault 101's door hid the player where the rays above met
		// nothing or one thing of several (2026-11-24). What the player stands on is ghosted too when it
		// is found here: downtown the floor and the walls of a ruin are one mesh. Not the ground (it has
		// no reference), not people, not effects (dust, light beams: see-through already), not things under 60 across.
		if (!indoors && reach > 0)
		{
			float eye[3], toPlayer[3];
			for (int i = 0; i < 3; ++i)
			{
				eye[i] = (i == 2 ? player->posZ + 90 : i ? player->posY : player->posX) + toCamera[i] * reach;
				toPlayer[i] = -toCamera[i];
			}
			int surfaces = 0;
			for (const PickHit& h : PickDrawn(eye, toPlayer, reach - 40, true))
			{
				UInt8 type = h.ref && h.ref->baseForm ? h.ref->baseForm->typeID : 0;
				UInt8* node = h.ref ? SceneNode(h.ref) : nullptr;
				float* bound = node ? *(float**)(node + 0x20) : nullptr;
				if (g_occludersDebug) Log("  fadedbg: at %.0f ref %08X type %02X radius %.0f", h.distance, h.ref ? h.ref->refID : 0, type, bound ? bound[3] : 0.0f);
				if (!Lasting(h.ref) || h.ref == player || type == kForm_NPC || type == kForm_Creature || PickRadius(type) == 65 || EffectMesh(h.ref)) continue;
				if (!bound || bound[3] < 30) continue;
				auto found = g_hidden.insert({ h.ref->refID, Occluder{ now, 1.0f } });
				found.first->second.lastInTheWay = now;
				if (found.second) Log("fade: %08X %s (drawn in the way, radius %.0f)", h.ref->refID, RefName(h.ref), bound[3]);
				++surfaces;
			}
			picked = surfaces;
		}
		// Tree canopies have no collision, so the rays above pass through them (Tranquility Lane's
		// trees hid the player). Each tree's bounding sphere (scene node +0x20 -> { x, y, z, radius },
		// NiAVObject's layout in f3_decomp) is tested against the line from the player's chest to the camera.
		// Indoors, a big effect object (Effect above) whose sphere holds the player goes the same way: the
		// purifier's tank fog lay over the control room like a lid (2026-11-23). Outdoors the wasteland's dust
		// and haze are such objects too (22 round the player in Springvale) and are left as they always were.
		// shortcut: a sphere, not the object's shape; use the leaves node (BSTreeNode::GetLeavesNode) if trees go that should not.
		float chest[3] = { player->posX, player->posY, player->posZ + 60 };
		for (TESObjectCELL* c : ExploreCells())
			for (auto it = c->objectList.Begin(); !it.End(); ++it)
			{
				TESObjectREFR* thing = it.Get();
				if (!thing || !thing->baseForm) continue;
				bool tree = !indoors && thing->baseForm->typeID == kForm_Tree;
				if (!Lasting(thing) || (!tree && (!indoors || !EffectType(thing)))) continue;
				UInt8* node = SceneNode(thing);
				float* bound = node ? *(float**)(node + 0x20) : nullptr;
				if (!bound || (!tree && !Effect(thing, node))) continue;
				float d[3] = { bound[0] - chest[0], bound[1] - chest[1], bound[2] - chest[2] };
				float along = d[0] * toCamera[0] + d[1] * toCamera[1] + d[2] * toCamera[2];
				float distance2 = d[0] * d[0] + d[1] * d[1] + d[2] * d[2], across2 = distance2 - along * along;
				float reach = bound[3] * 0.8f;	// Tranquility Lane's oaks: radius 1300 to 1650, centre about 380 above the trunk's foot
				bool inTheWay = tree && along > 0 && across2 <= reach * reach;	// not behind the player, nor beside the line
				// Once taken out it stays out until the player is clear of it by a seventh: an effect whose
				// sphere breathes (719 to 753 in the Taft Tunnel) came and went 107 times in a few minutes.
				float hold = bound[3] * (g_hidden.count(thing->refID) ? 1.15f : 1.0f);
				bool around = !tree && distance2 <= hold * hold;
				if (!inTheWay && !around) continue;
				auto found = g_hidden.insert({ thing->refID, Occluder{ now, 1.0f } });
				found.first->second.lastInTheWay = now;
				if (found.second) Log("fade: %08X %s (radius %.0f)", thing->refID, tree ? "tree" : "effect", bound[3]);
			}
		int inTheWay = 0;
		for (auto& entry : g_hidden) inTheWay += entry.second.lastInTheWay == now;
		g_layers = (std::max)(picked, inTheWay);
		if (g_occludersDebug) Log("  fadedbg: indoors %d, reach %.0f, %d in the way", indoors, reach, inTheWay);
		g_occludersDebug = false;
	}
	if (!enable)
	{
		// The mode went off: everything solid again at once.
		for (auto& entry : g_hidden) SetFade(entry.first, 1.0f);
		g_hidden.clear();
	}
}

// ---- a ray against what is drawn (Gamebryo's NiPick) ------------------------------------------------
// The collision world is simpler than the picture: rocks round Vault 101's door and Megaton's shacks
// hide the player where no collision ray meets anything. NiPick tests a ray against the triangles of the
// scene graph. The engine's own use of it (0x00697B20) gives the calls and the layout:
//   constructor 0x007FBB00 (this, 0, 8), SetTarget 0x004345E0 (this, root), PerformPick 0x007FBA00
//   (this, origin, direction, append), destructor 0x007FBB80; +0x11 = leave out what is switched off,
//   +0x1C = array of records { object, ?, point[3], distance, ... }.
// Each hit's object is walked up to a reference's root node; hits belong to that reference.
// How many records there are: the engine reads only the first; taken here as the 16-bit size of a
// Gamebryo array at +0x22 (NiTArray: vtable +0x18, base +0x1C, max +0x20, size +0x22).
std::vector<PickHit> PickDrawn(const float origin[3], const float dir[3], float reach, bool bothSides)
{
	std::vector<PickHit> hits;
	UInt8* root = *(UInt8**)G(0x0116EFB8, 0x011F91C8);	// the scene root
	if (!root) return hits;
	// Root nodes of the references near the player, to name what a hit belongs to.
	std::map<UInt8*, TESObjectREFR*> owners;
	for (TESObjectCELL* c : ExploreCells())
		for (auto it = c->objectList.Begin(); !it.End(); ++it)
			if (TESObjectREFR* ref = it.Get())
				if (UInt8* node = ref->baseForm ? SceneNode(ref) : nullptr) owners[node] = ref;
	if (TESObjectREFR* player = PlayerCharacter::GetSingleton()) if (UInt8* node = SceneNode(player)) owners[node] = player;

	UInt8 pick[0x40] = {};
	((void* (__thiscall*)(void*, UInt32, UInt32))G(0x007FBB00, 0x00E98F20))(pick, 0, 8);
	// +0x10 = only triangles that face the ray. A slab drawn on both sides and seen from its back (the
	// rubble-strewn floor over the arcade where Lyons' Pride waits, seen from above) is met only with
	// this off: it covered the squad and the pick did not know of it (2026-11-24).
	pick[0x10] = bothSides ? 0 : 1;
	pick[0x11] = 0;	// things switched off count too: what this hides must go on being found, or it would come back and flicker
	((void (__thiscall*)(void*, void*))G(0x004345E0, 0x00705FC0))(pick, root);
	if (((bool (__thiscall*)(void*, const float*, const float*, bool))G(0x007FBA00, 0x00E98E20))(pick, origin, dir, false))
	{
		UInt8** records = *(UInt8***)(pick + 0x1C);
		UInt32 count = *(UInt16*)(pick + 0x22);
		for (UInt32 i = 0; i < count && i < 64 && records && !IsBadReadPtr(records + i, 4); ++i)
		{
			UInt8* record = records[i];
			if (!record || IsBadReadPtr(record, 0x18)) continue;
			PickHit hit = { *(UInt8**)record, nullptr, *(float*)(record + 0x14) };
			if (hit.distance > reach) continue;
			int depth = 0;
			for (UInt8* node = hit.object; node && depth < 40 && !IsBadReadPtr(node, 0x1C); node = *(UInt8**)(node + 0x18), ++depth)
			{
				auto owner = owners.find(node);
				if (owner != owners.end()) { hit.ref = owner->second; break; }
			}
			hits.push_back(hit);
		}
	}
	((void (__thiscall*)(void*))G(0x007FBB80, 0x00E98FA0))(pick);
	std::sort(hits.begin(), hits.end(), [](const PickHit& a, const PickHit& b) { return a.distance < b.distance; });	// the engine gives them so already; made sure of
	return hits;
}

// The surface under the cursor: the first thing the cursor's ray meets that is still drawn, below
// topZ (the height the ceiling cut removes everything above). False when the ray meets nothing.
void WalkPoint(TESObjectCELL* cell, const float dir[3], const float hit[3], float out[3]);

// The floor a walk order on the pointer means: the collision world's first surface along the ray below the
// ceiling cut (as PickSurface), but not one nearer than the first thing drawn there. A wall drawn as a ghost
// or taken by the cut still stands in the collision world: holding the button down a hallway past one, the
// ray met it every other look and walked the player back into the room before it (user, 2026-12-16). Drawn
// = PickDrawn's nearest hit of a reference below the cut that is not ghosted, a person, the player or an
// effect (glow cards); null-reference hits (the sky dome, the ground) are left out. Then WalkPoint.
bool PickWalkSurface(TESObjectCELL* cell, const float origin[3], const float dir[3], float topZ, float out[3])
{
	TESObjectREFR* player = PlayerCharacter::GetSingleton();
	float drawn = 0;
	for (const PickHit& h : PickDrawn(origin, dir, 12000, true))
	{
		UInt8 type = h.ref && h.ref->baseForm ? h.ref->baseForm->typeID : 0;
		if (!h.ref || h.ref == player || type == kForm_NPC || type == kForm_Creature || EffectMesh(h.ref)) continue;
		if (origin[2] + dir[2] * h.distance > topZ) continue;
		auto ghost = g_hidden.find(h.ref->refID);
		if (ghost != g_hidden.end() && ghost->second.fade < 1) continue;
		drawn = h.distance;
		break;
	}
	float skip = origin[2] > topZ && dir[2] < 0 ? (topZ - origin[2]) / dir[2] : 0, from[3], end[3];
	for (int i = 0; i < 3; ++i) { from[i] = origin[i] + dir[i] * skip; end[i] = from[i] + dir[i] * 12000; }
	for (int step = 0; step < 12; ++step)
	{
		RayHit hit;
		if (!RayCast(cell, from, end, &hit)) return false;
		float along = (hit.pos[0] - origin[0]) * dir[0] + (hit.pos[1] - origin[1]) * dir[1] + (hit.pos[2] - origin[2]) * dir[2];
		if (!Hidden(hit.ref) && along >= drawn - 30)
		{
			WalkPoint(cell, dir, hit.pos, out);
			return true;
		}
		for (int i = 0; i < 3; ++i) from[i] = hit.pos[i] + dir[i] * 8;
	}
	return false;
}

// Where a walk order on a point of the surface goes: the point itself on a floor or a step, the floor at its
// foot on something upright (a wall, a rail, a riser). Round the top of Vault 101's stairs the clicks met a
// wall at 7860 to 8070 over a floor at 7937, and every walk stopped at the wall (user, 2026-12-16). Upright:
// straight down from 16 in front of it (towards the camera) the floor is more than 24 lower. Then that
// floor when it is less than 200 lower; else (a rail at a walkway's edge, the drop before it) the floor 16
// behind it.
void WalkPoint(TESObjectCELL* cell, const float dir[3], const float hit[3], float out[3])
{
	for (int i = 0; i < 3; ++i) out[i] = hit[i];
	float flat = sqrtf(dir[0] * dir[0] + dir[1] * dir[1]);
	if (!cell || flat < 1e-3f) return;
	for (int side = -1; side <= 1; side += 2)	// -1 in front, +1 behind
	{
		float from[3] = { hit[0] + side * dir[0] / flat * 16, hit[1] + side * dir[1] / flat * 16, hit[2] + 8 }, to[3] = { from[0], from[1], hit[2] - 400 };
		RayHit floor;
		if (!RayCast(cell, from, to, &floor)) continue;
		float drop = hit[2] - floor.pos[2];
		if (side < 0 && drop <= 24) return;
		if (drop < 200)
		{
			for (int i = 0; i < 3; ++i) out[i] = floor.pos[i];
			return;
		}
	}
}

bool PickSurface(TESObjectCELL* cell, const float origin[3], const float dir[3], float topZ, float out[3])
{
	float from[3], end[3];
	float skip = origin[2] > topZ && dir[2] < 0 ? (topZ - origin[2]) / dir[2] : 0;
	for (int i = 0; i < 3; ++i)
	{
		from[i] = origin[i] + dir[i] * skip;
		end[i] = from[i] + dir[i] * 12000;
	}
	for (int step = 0; step < 12; ++step)
	{
		RayHit hit;
		if (!RayCast(cell, from, end, &hit)) return false;
		if (!Hidden(hit.ref))
		{
			for (int i = 0; i < 3; ++i) out[i] = hit.pos[i];
			return true;
		}
		for (int i = 0; i < 3; ++i) from[i] = hit.pos[i] + dir[i] * 8;
	}
	return false;
}
