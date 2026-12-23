// A coloured glow along each character's edges: cyan for the player (white vanished in daylight), green for the friendly and
// the neutral, red for the hostile. The glow is one of three effect shaders in Isometric.esp
// (tools/build_esp.py), put on with the game's script command PlayMagicShaderVisuals ("pms") and
// taken off with StopMagicShaderVisuals ("sms"). Console lines, so everything here runs on the tick.
#include "iso.h"
#include "fose/GameAPI.h"
#include "fose/GameMenus.h"
#include <algorithm>
#include <set>

// The three "hover" edges are brighter, pulsing versions for whatever is under the pointer.
enum { kNoEdge = -1, kPlayerEdge, kFriendEdge, kHostileEdge, kUseEdge, kUseHover, kFriendHover, kHostileHover, kEdges };
static UInt32 g_shader[kEdges];				// form ids of the shaders; 0 until found
static std::map<UInt32, int> g_wearing;		// reference id -> the edge it has on

// The esp's place in the load order is not known in advance. Its shaders have the local ids 0x800
// and up, so the first plugin that has effect shaders at all of them is taken to be it.
// shortcut: no check of the file name; another mod with shaders at exactly those ids would fool this.
static bool FindShaders()
{
	if (g_shader[0]) return true;
	for (UInt32 index = 1; index < 0xFF; ++index)
	{
		bool all = true;
		for (UInt32 i = 0; i < kEdges && all; ++i)
		{
			TESForm* form = LookupFormByID((index << 24) | (0x800 + i));
			all = form && form->typeID == kForm_EffectShader;
		}
		if (!all) continue;
		for (UInt32 i = 0; i < kEdges; ++i) g_shader[i] = (index << 24) | (0x800 + i);
		Log("outline: shaders found at load index %02X", index);
		return true;
	}
	return false;
}

static void Wear(TESObjectREFR* ref, int edge)
{
	int& now = g_wearing.insert({ ref->refID, kNoEdge }).first->second;
	if (now == edge) return;
	char line[32];
	if (now != kNoEdge) { sprintf(line, "sms %08X", g_shader[now]); RunConsoleLine(line, ref); }
	if (edge != kNoEdge) { sprintf(line, "pms %08X", g_shader[edge]); RunConsoleLine(line, ref); }
	if (ref == PlayerCharacter::GetSingleton()) Log("outline: player edge %d", edge);
	now = edge;
}

// Hostile: the game's own answers to "would this one attack the player" and "is its faction the
// player's enemy" (condition functions GetShouldAttack and GetFactionRelation, 1 = enemy), or its
// combat target is the player: a townsman the player shot is no enemy by faction (Lucas Simms set on
// the player: in combat, neither of the first two). The target is Actor's virtual at +0x420, what the
// script command GetCombatTarget calls (0x00529960). actor must be an NPC or a creature.
TESObjectREFR* CombatTargetOf(TESObjectREFR* actor)
{
	typedef TESObjectREFR* (__thiscall* GetCombatTarget)(TESObjectREFR*);
	return (*(GetCombatTarget**)actor)[G(0x420, 0x42C) / 4](actor);
}
bool Hostile(TESObjectREFR* actor, TESObjectREFR* player)
{
	return Condition("GetShouldAttack", actor, player) != 0 || Condition("GetFactionRelation", actor, player) == 1
		|| CombatTargetOf(actor) == player;
}

void OutlineReset() { g_wearing.clear(); }	// a save was loaded: nothing is known about anyone

// "sms" only marks an effect finished (byte +0x24); the game strips it from the 3D in its own update,
// which a menu pauses. For the talking head and the inventory figure the glow has to go at once, so
// our marked effects get the effect's own clean-up now (MagicShaderHitEffect vtable +0xC4, 0x006B5600,
// which clears its pointers, so the game's later pass over it does nothing twice).
// Effects live in ProcessLists (0x0107C0A0) +0x60, a list of { item, next }; target +0x1C, shader +0x30.
static void StripStoppedNow()
{
	struct Node { UInt8* item; Node* next; };
	typedef void* (__thiscall* RTTIFn)(void*);
	typedef void (__thiscall* CleanFn)(void*);
	for (Node* n = (Node*)(G(0x0107C0A0, 0x011E0E80) + 0x60); n; n = n->next)
	{
		UInt8* e = n->item;
		if (!e) continue;
		bool shaderEffect = false;
		for (UInt8* rtti = (UInt8*)((RTTIFn)(*(void***)e)[2])(e); rtti && !shaderEffect; rtti = *(UInt8**)(rtti + 4))
			shaderEffect = rtti == (UInt8*)G(0x010787C4, 0x011DC804);
		TESForm* shader = shaderEffect ? *(TESForm**)(e + 0x30) : nullptr;
		if (!shader || !e[0x24] || !*(void**)(e + 0x1C)) continue;	// not a glow, not stopped, or already clean
		if (std::find(g_shader, g_shader + kEdges, shader->refID) == g_shader + kEdges) continue;	// not ours
		((CleanFn)(*(void***)e)[G(0xC4, 0xC8) / 4])(e);	// New Vegas 0x00821BD0, ResetTargetPointer: its +0xC4 is Init
	}
}

// Who really wears which of our glows now: (reference, shader id) of every running effect of ours, from
// the game's own list (layout above). The game drops an effect without a word when a body is built anew
// (a door to another cell, an elevator, a change of clothes): after the Washington Monument's door the
// player went unlit for good, the plugin believing the glow was on (2026-11-24).
static std::set<std::pair<void*, UInt32>> Running()
{
	std::set<std::pair<void*, UInt32>> running;
	struct Node { UInt8* item; Node* next; };
	typedef void* (__thiscall* RTTIFn)(void*);
	int guard = 0;
	for (Node* n = (Node*)(G(0x0107C0A0, 0x011E0E80) + 0x60); n && guard < 2000 && !IsBadReadPtr(n, 8); n = n->next, ++guard)
	{
		UInt8* e = n->item;
		if (!e || IsBadReadPtr(e, 0x34)) continue;
		bool shaderEffect = false;
		for (UInt8* rtti = (UInt8*)((RTTIFn)(*(void***)e)[2])(e); rtti && !shaderEffect; rtti = *(UInt8**)(rtti + 4))
			shaderEffect = rtti == (UInt8*)G(0x010787C4, 0x011DC804);
		TESForm* shader = shaderEffect ? *(TESForm**)(e + 0x30) : nullptr;
		if (shader && !e[0x24] && *(void**)(e + 0x1C)) running.insert({ *(void**)(e + 0x1C), shader->refID });
	}
	return running;
}

// Debug ("!glow"): every shader effect in the game's list: its target, shader, whether stopped, age fields.
void OutlineDump()
{
	struct Node { UInt8* item; Node* next; };
	typedef void* (__thiscall* RTTIFn)(void*);
	Log("  glow: player %p", PlayerCharacter::GetSingleton());
	int guard = 0;
	for (Node* n = (Node*)(G(0x0107C0A0, 0x011E0E80) + 0x60); n && guard < 2000 && !IsBadReadPtr(n, 8); n = n->next, ++guard)
	{
		UInt8* e = n->item;
		if (!e || IsBadReadPtr(e, 0x40)) continue;
		bool shaderEffect = false;
		for (UInt8* rtti = (UInt8*)((RTTIFn)(*(void***)e)[2])(e); rtti && !shaderEffect; rtti = *(UInt8**)(rtti + 4))
			shaderEffect = rtti == (UInt8*)G(0x010787C4, 0x011DC804);
		if (!shaderEffect) continue;
		TESForm* shader = *(TESForm**)(e + 0x30);
		Log("  glow: effect %p vtable %08lX: +0x14 %.2f +0x18 %.2f target %p stopped %d +0x28 %08lX +0x2C %08lX shader %08lX", e, *(UInt32*)e, *(float*)(e + 0x14), *(float*)(e + 0x18),
			*(void**)(e + 0x1C), e[0x24], *(UInt32*)(e + 0x28), *(UInt32*)(e + 0x2C), shader && !IsBadReadPtr(shader, 0x10) ? shader->refID : 0);
	}
}

// On state changes (combat, highlight key, the thing under the pointer) and five times a second while the
// mode is on: outlines appear during combat and while holding the highlight key (Alt by default),
// ARPG-style. While Alt is held, usable loot, containers, doors, and dead bodies wear the "use" edge
// alongside living characters; during combat, characters and the hovered thing wear their edges.
// Otherwise only what is under the pointer glows, with its hover edge (user, 2026-12-16: "when you mouse
// over interactable they should highlight"). Whatever should no longer glow loses it at once.
void OutlineTick()
{
	static DWORD last = 0;
	static bool told = false;
	static bool wasInCombat = false, wasAltHeld = false;
	static TESObjectREFR* wasHovered = nullptr;
	DWORD now = GetTickCount();
	TESObjectREFR* player = PlayerCharacter::GetSingleton();
	if (!player || !player->parentCell) return;
	bool inCombat = CombatWalkBudget() >= 0 || Condition("IsInCombat", player) != 0;
	bool altHeld = HighlightKeyHeld();
	TESObjectREFR* hovered = CombatPointedAt() ? CombatPointedAt() : g_actionMode && g_playerTarget ? g_playerTarget : ExploreHovered();	// action mode: whoever the shots go at
	bool stateChanged = (inCombat != wasInCombat) || (altHeld != wasAltHeld) || hovered != wasHovered;
	if (!stateChanged && now - last < 200) return;
	last = now;
	wasInCombat = inCombat;
	wasAltHeld = altHeld;
	wasHovered = hovered;
	if (!FindShaders())
	{
		if (!told) Log("outline: Isometric.esp is not loaded, no edge glow");
		told = true;
		return;
	}
	std::map<UInt32, std::pair<TESObjectREFR*, int>> wanted;
	bool closeUp = MenuVisible(kMenuType_Dialog) || MenuVisible(kMenuType_Inventory) || MenuVisible(kMenuType_RaceSex);	// the face editor too (Pinkerton's surgery)
	auto isActor = [](TESObjectREFR* r) { return r->baseForm->typeID == kForm_NPC || r->baseForm->typeID == kForm_Creature; };
	// Someone else's things in the red of the hostile (symesad's idea, 2026-12-23).
	auto thingEdge = [&](TESObjectREFR* r) { return ExploreOwned(r) ? r == hovered ? kHostileHover : kHostileEdge : r == hovered ? kUseHover : kUseEdge; };
	if (g_iso && !closeUp && !inCombat && !altHeld && hovered && hovered->baseForm)	// exploring: only what is under the pointer
		wanted[hovered->refID] = { hovered, !isActor(hovered) || Condition("GetDead", hovered) != 0 ? thingEdge(hovered)
			: Hostile(hovered, player) ? kHostileHover : kFriendHover };
	if (g_iso && !closeUp && (inCombat || altHeld))	// no glow on a face or figure close up
	{
		if (altHeld)
			for (TESObjectREFR* thing : ExploreUsable())
				if (!isActor(thing) || Condition("GetDead", thing) != 0)
					wanted[thing->refID] = { thing, thingEdge(thing) };
		if (hovered && (!isActor(hovered) || Condition("GetDead", hovered) != 0))
			wanted[hovered->refID] = { hovered, thingEdge(hovered) };
		for (TESObjectREFR* a : NearbyActors())
			if (Condition("GetDead", a) == 0)
				wanted[a->refID] = { a, (Hostile(a, player) || CombatEnemy(a) ? kHostileEdge : kFriendEdge) + (a == hovered ? kFriendHover - kFriendEdge : 0) };
		wanted[player->refID] = { player, kPlayerEdge };
	}
	// Believed on but not running: forgotten, so that Wear puts it on again (once a second at most for one
	// reference: an effect just asked for may not be in the list yet).
	static std::map<UInt32, DWORD> retried;
	std::set<std::pair<void*, UInt32>> running = Running();
	for (auto& entry : wanted)
	{
		auto worn = g_wearing.find(entry.first);
		int edge = entry.second.second;
		if (worn == g_wearing.end() || worn->second != edge || edge == kNoEdge || running.count({ entry.second.first, g_shader[edge] })) continue;
		if (now - retried[entry.first] < 1000) continue;
		retried[entry.first] = now;
		worn->second = kNoEdge;
	}
	for (auto& entry : wanted) Wear(entry.second.first, entry.second.second);
	for (auto it = g_wearing.begin(); it != g_wearing.end();)
	{
		if (wanted.count(it->first)) { ++it; continue; }
		// No longer wanted: take the glow off if the reference still exists, then forget it.
		UInt32 id = it->first;
		int edge = it->second;
		it = g_wearing.erase(it);
		TESForm* form = edge != kNoEdge ? LookupFormByID(id) : nullptr;
		if (form)
		{
			char line[32];
			sprintf(line, "sms %08X", g_shader[edge]);
			RunConsoleLine(line, form);
		}
	}
	if (closeUp || (stateChanged && !inCombat && !altHeld)) StripStoppedNow();	// the glows just taken off, at once
}

void OutlineOffNow()
{
	if (FindShaders())
	{
		for (auto& entry : g_wearing)
		{
			if (entry.second == kNoEdge) continue;
			if (TESForm* form = LookupFormByID(entry.first))
			{
				char line[32];
				sprintf(line, "sms %08X", g_shader[entry.second]);
				RunConsoleLine(line, form);
			}
		}
	}
	g_wearing.clear();
	StripStoppedNow();
}
