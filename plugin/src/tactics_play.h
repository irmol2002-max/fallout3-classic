// The tactics mode (isometric.ini [Combat] Mode=Tactics): a turn-based fight of its own on a hex grid. The
// turn mode in combat.cpp lets the game's own fighters loose one at a time and takes points for what they are
// seen doing. Here nobody in a fight decides anything by himself: the game's combat thinking and walking are
// switched off for everyone, the rules in tactics.h say who goes where and strikes whom, and the game only
// plays it out: walks the way given, plays the attack, flies the bullet, takes the damage of a rolled hit.
//
// The end of combat.cpp, which includes it: who belongs in a fight, the turn order, the weapons, the names and
// the log are shared with the turn mode.
#pragma once
#include "tactics.h"

// Asked or hooked by address: Actor::ApplyHit (HitMe), the combat controller's aim point, the control poll, what is shouted in combat.
static const UInt32 kTacHit = G(0x0071C930, 0x0089A760), kTacAim = G(0x00798B10, 0x009807F0), kTacInput = G(0x00BE97A0, 0x00A24660), kTacTalk = G(0x0079CBC0, 0x009839B0);

static bool g_tacFight = false;	// this fight is played here (not one given over to the turn mode, TacGiveUp)
static bool TacFight() { return g_tacFight && g_turns.Active(); }

// ---- everyone but the player stands still unless told -----------------------------------------------
// Two of the game's functions are taken over for those held: Actor::UpdateCombat (0x006FD620, virtual +0x424:
// the fighting AI) does nothing, and ActorMover::Update (0x007E0D40: the walking AI) is replaced by TacSteer.
// The game's animations, body and collision go on as always, so a held fighter breathes, aims and falls.
// The hooks may be asked from the game's AI threads: what they read is behind g_tacLock.
extern "C" __declspec(dllimport) BOOL WINAPI InitializeCriticalSectionEx(LPCRITICAL_SECTION, DWORD, DWORD);	// the C runtime imports this one anyway: nothing new for virus scanners to frown at
struct TacGuard
{
	static CRITICAL_SECTION& Lock() { static CRITICAL_SECTION lock; static BOOL made = InitializeCriticalSectionEx(&lock, 0, 0); (void)made; return lock; }
	TacGuard() { EnterCriticalSection(&Lock()); }
	~TacGuard() { LeaveCriticalSection(&Lock()); }
};
static std::vector<TESObjectREFR*> g_tacHeld;
static struct
{
	TESObjectREFR* who;	// null = nobody walks
	std::vector<NavPoint> way;
	size_t next;
	DWORD waitUntil, nearerAt, dodgeUntil;
	float nearest;		// to the next point, so far
	int dodges;
} g_tacWalk;
static TESObjectREFR* g_tacTurner = nullptr;	// turns on the spot to g_tacHeading
static float g_tacHeading = 0;

static float TacApart(float a, float b) { return remainderf(a - b, 6.2831853f); }

// Turns a character toward a heading, by `most` radians at most; returns what is left.
static float TacTurn(TESObjectREFR* ref, float to, float most)
{
	float apart = TacApart(to, ref->rotZ), step = apart > most ? most : apart < -most ? -most : apart;
	((void (__thiscall*)(void*, float))(*(void***)ref)[0x2C4 / 4])(ref, ref->rotZ + step);	// Actor::SetHeading
	return fabsf(apart - step);
}

// One frame of a held character: the movement flags the game is to play (0 = stand). *left = how far the end
// of the way is when it is the next point, so that the step can be cut to stop on it.
static UInt32 TacSteer(TESObjectREFR* ref, float dt, float* left)
{
	*left = 1e9f;
	if (g_tacTurner == ref) { TacTurn(ref, g_tacHeading, 9 * dt); return 0; }
	if (g_tacWalk.who != ref || (int)(GetTickCount() - g_tacWalk.waitUntil) < 0) return 0;
	for (; g_tacWalk.next < g_tacWalk.way.size(); ++g_tacWalk.next)
	{
		const NavPoint& p = g_tacWalk.way[g_tacWalk.next];
		bool last = g_tacWalk.next + 1 == g_tacWalk.way.size();
		float dx = p.x - ref->posX, dy = p.y - ref->posY, away = hypotf(dx, dy);
		if (away < (last ? 9 : 16)) { g_tacWalk.nearest = 1e9f; continue; }
		if (away < tac::kHex / 2 && GetTickCount() - g_tacWalk.nearerAt > 300) { g_tacWalk.nearest = 1e9f; g_tacWalk.nearerAt = GetTickCount(); continue; }	// something keeps it from the very spot: good enough
		if (last) *left = away;
		// Clutter the navmesh does not know of: no nearer for a third of a second, and it goes round, left and right by turns, wider each time.
		DWORD now = GetTickCount();
		bool dodging = (int)(now - g_tacWalk.dodgeUntil) < 0;
		if (dodging) { g_tacWalk.nearest = 1e9f; g_tacWalk.nearerAt = now; }
		else if (away < g_tacWalk.nearest - 4) { g_tacWalk.nearest = away; g_tacWalk.nearerAt = now; }
		else if (now - g_tacWalk.nearerAt > 330) g_tacWalk.dodgeUntil = now + 200 + 100 * ++g_tacWalk.dodges;
		float aside = !dodging ? 0 : g_tacWalk.dodges % 2 ? 1.3f : -1.3f;
		return TacTurn(ref, atan2f(dx, dy) + aside, (dodging ? 25 : 10) * dt) > 0.6f ? 0 : 0x201;	// forward, running; a sharp turn is made standing
	}
	g_tacWalk.who = nullptr;	// there
	return 0;
}

static void __fastcall TacCombatHook(TESObjectREFR* actor)
{
	{
		TacGuard guard;
		if (std::find(g_tacHeld.begin(), g_tacHeld.end(), actor) != g_tacHeld.end()) return;
	}
	((void (__thiscall*)(TESObjectREFR*))G(0x006FD620, 0x008A03A0))(actor);
}

// The mover's own end of an update (0x007DDEE0) takes "forced" flags when +0x71 is set (+0x38: 1 forward, 0x200
// run), reads the step from the walk animation and leaves both for the actor to move by (+0x3C, +0x10).
static void __fastcall TacMoverHook(UInt8* mover, void*, float dt)
{
	TESObjectREFR* actor = *(TESObjectREFR**)(mover + 0x28);
	UInt32 flags = 0;
	float left = 1e9f;
	bool held;
	{
		TacGuard guard;
		held = std::find(g_tacHeld.begin(), g_tacHeld.end(), actor) != g_tacHeld.end();
		if (held) flags = TacSteer(actor, dt, &left);
	}
	if (!held) { ((void (__thiscall*)(UInt8*, float))G(0x007E0D40, 0x009DC120))(mover, dt); return; }
	if (flags) mover[0x70] = 0;	// set: a way the AI asked for before the fight is still being looked for, and the legs stand until it is there
	*(UInt32*)(mover + 0x38) = flags;
	mover[0x71] = 1;
	((void (__thiscall*)(UInt8*))G(0x007DDEE0, 0x009DDC00))(mover);
	mover[0x71] = 0;
	float* step = (float*)(mover + 0x10), length = hypotf(step[0], step[1]);	// this frame's step: right, forward
	// Who stands, stands: a run that dies away in the legs or a lunging blow carried a gecko off its hex and into the next.
	// The one striking may lunge until within arm's reach.
	if (!flags)
	{
		TESObjectREFR* target = TacShooter() == actor ? TacShotAt() : nullptr;
		left = target ? (std::max)(0.0f, Distance2D(target, actor->posX, actor->posY) - 50) : 0;
	}
	if (length > left) { step[0] *= left / length; step[1] *= left / length; }
}

// A grenade or a mini nuke falls on its way: true, and the point above the target that the game's own fighters throw at
// (CombatUtilities::GetProjectedPointForTarget; the projectile's gravity at +0x64, its speed at +0x68).
bool TacLob(TESObjectREFR* thrower, TESObjectREFR* target, void* projectile, const float* from, float* aim)
{
	if (!projectile || *(float*)((UInt8*)projectile + 0x64) <= 0) return false;
	((float* (__cdecl*)(float*, TESObjectREFR*, TESObjectREFR*, const float*, void*, float, UInt32))G(0x007B9E10, 0x009A8BF0))(aim, thrower, target, from, projectile, *(float*)((UInt8*)projectile + 0x68), 0);
	return true;
}

// Calls taken over: the hook's "Way" looks at the call (at[0]: the return address, then the arguments) and says where it
// goes on, or gives the answer itself. Going on is a jump with stack and registers as the game left them: another
// plugin's hook may have the call already (lStewieAl's Tweaks has 0x00949862 in New Vegas) and may read its caller's frame.
static std::vector<std::pair<UInt32, UInt32>> g_tacWas;	// return address, and where that call went before
static UInt64 TacWas(const UInt32* at, UInt32 own) { for (auto& w : g_tacWas) if (w.first == at[0]) return w.second; return own; }
static UInt64 TacAnswer(UInt32 value) { return (UInt64)value << 32; }	// (eax 0: no way on; edx: the answer)
#define TAC_HOOK(name, way, bytes) __declspec(naked) static void name() { __asm { \
	__asm push ecx __asm lea eax, [esp + 4] __asm push eax __asm push ecx __asm call way __asm add esp, 8 __asm pop ecx \
	__asm test eax, eax __asm jz mine __asm jmp eax __asm mine: __asm mov eax, edx __asm ret bytes } }

// TESObjectWEAP::Fire asks an NPC's combat controller where to aim (0x00798B10: aim point, muzzle), and fires
// nothing when that has nobody: held, it never has. In a strike the answer is the one struck at.
static UInt64 __cdecl TacAimWay(void* controller, UInt32* at)
{
	float* aim = (float*)at[1];
	const float* muzzle = (const float*)at[2];
	TESObjectREFR* target = TacShooter() ? TacShotAt() : nullptr;
	if (!target) return TacWas(at, kTacAim);
	if (Weapon(TacShooter()) && TacLob(TacShooter(), target, Weapon(TacShooter())->projectile, muzzle, aim)) return TacAnswer(1);
	aim[0] = target->posX; aim[1] = target->posY; aim[2] = target->posZ + 90;
	return TacAnswer(1);
}
TAC_HOOK(TacAimHook, TacAimWay, 8)

// ---- damage: only what was rolled ---------------------------------------------------------------------
static struct TacAct
{
	enum Kind { None, Walk, Strike } kind;
	UInt32 who, target;		// form ids; a walk's target is struck on arrival (0 = nobody)
	int node, first, step;	// where the walk goes, and the first hex on its way; how far the strike has got (TacStrikeStep)
	TESObjectREFR* use;		// a thing used on arrival
	DWORD stepAt, pressAt, firstAt;
	float at[2], from[2], cost;	// at: where the walker last got on; from: where it set out
	float length;			// of the way it goes
	bool melee, automatic, blast, blown, reloaded, held;	// held: an automatic's trigger
	int chance, launched, hits, landed;	// rounds away, how many of them the roll called hits, how many of those have done their damage
	int pressed;	// how often the player's automatic was started anew: once, unless its loop broke off (Nexus bug 1199807)
} g_act;
static int g_tacStalls = 0;	// how often this fight stood still for half a minute
static int g_lastStrike = 0;	// the round of the last attack
static bool TacBusy() { return g_act.kind != TacAct::None; }
static bool TacBlown() { return g_act.blown && !g_act.blast; }

// Every blow and bullet ends in Actor::ApplyHit (0x0071C930, six callers): the hit's attacker at +0, what did
// it at +8 (a projectile, an explosion), the damage worked out at +0x14. In a fight only a rolled hit counts,
// on the one it was rolled against: the damage is the game's own (skill, perks, armour, body part), whether
// it lands is not. Explosions keep their own say.
static UInt64 __cdecl TacHitWay(TESObjectREFR* target, UInt32* at)
{
	if (TacFight())
	{
		UInt8* hit = (UInt8*)at[1];
		TESObjectREFR* source = *(TESObjectREFR**)hit, *by = *(TESObjectREFR**)(hit + 8);
		bool blast = by && by->baseForm && by->baseForm->typeID == 0x51;	// an explosion
		if (blast) g_act.blown = true;
		else if (source && (source == Player() || g_turns.Find(source->refID)))
		{
			bool due = g_act.kind == TacAct::Strike && source->refID == g_act.who && target->refID == g_act.target && g_act.landed < g_act.hits;
			bool critical = (*(UInt32*)(hit + 0x58) & 4) != 0;
			Log("tactics:   %08X's blow at %08X, body part %d, %.1f damage, %.1f to the part%s: %s", source->refID, target->refID, *(int*)(hit + 0x10), *(float*)(hit + 0x14), *(float*)(hit + 0x20), critical ? ", critical" : "", due ? "counts" : "not rolled, dropped");
			if (!due) return TacAnswer(0);
			++g_act.landed;
			if (source == Player() && *(int*)(hit + 0x10) == kWeaponPart)
			{
				// An aimed shot stands in for V.A.T.S., where a weapon wears faster and a critical, which knocks it out of the hand, is likelier.
				*(float*)(hit + 0x20) *= (float)GameSetting("fVATSDamageToWeaponMult", 1);
				if (rand() % 100 < GameSetting("fVATSCriticalChanceBonus", 15)) *(UInt32*)(hit + 0x58) |= 4;
				Log("tactics:   at the weapon: %.1f%s", *(float*)(hit + 0x20), *(UInt32*)(hit + 0x58) & 4 ? ", out of the hand" : "");
			}
		}
	}
	return TacWas(at, kTacHit);
}
#ifdef GAME_NV	// one argument more: what a melee blow's effect is
TAC_HOOK(TacHitHook, TacHitWay, 8)
#else
TAC_HOOK(TacHitHook, TacHitWay, 4)
#endif

// The game's input code asks for the Attack control (4: 0 held, 1 just pressed, 2 just let go). While the player's
// burst is on, the answer is ours, whatever the mouse does and whether or not the window is in front.
static UInt64 __cdecl TacInputWay(void*, UInt32* at)
{
	int control = at[1], state = at[2];
	if (control != 4 || g_act.kind != TacAct::Strike || !g_act.held || !g_act.automatic || g_act.who != Player()->refID)
		return TacWas(at, kTacInput);
	bool press = state == 1 && AnimAction(Player()) == -1;
	g_act.pressed += press;
	return TacAnswer(state == 0 || press);
}
TAC_HOOK(TacInputHook, TacInputWay, 8)

// One whose own combat thinking stands still soon "loses" the target, and the combat group has such a one call out:
// "Where did you go?", at arm's length. That talk (type 4: searching) is left out for the held; pain and taunts stay.
static UInt64 __cdecl TacTalkWay(void*, UInt32* at)	// (actor, target, type, topic, interrupt, controller)
{
	if (at[3] == 4)
	{
		TacGuard guard;
		if (std::find(g_tacHeld.begin(), g_tacHeld.end(), (TESObjectREFR*)at[1]) != g_tacHeld.end()) return TacAnswer(0);
	}
	return TacWas(at, kTacTalk);
}
TAC_HOOK(TacTalkHook, TacTalkWay, 24)

// Puts the hooks in, once, when the mode is first switched on. False when the exe is not as expected.
static bool TacInstall()
{
	static int in = 0;
	if (in) return in > 0;
	in = -1;
	static const struct { UInt32 to, hook; std::vector<UInt32> calls; } calls[] = {
#ifdef GAME_NV
		{ kTacHit, (UInt32)TacHitHook, { 0x0087C4DA, 0x0089A738, 0x008B91E1, 0x009B0503, 0x009C1E96, 0x009CBDE8 } },
		{ kTacAim, (UInt32)TacAimHook, { 0x00523B62 } },	// in TESObjectWEAP::Fire
		{ kTacInput, (UInt32)TacInputHook, { 0x00941DBD, 0x00949169, 0x00949852, 0x00949862, 0x00949D9A, 0x00949DAA } },
		{ kTacTalk, (UInt32)TacTalkHook, { 0x00988BC4, 0x00988C62, 0x0098AD3A, 0x0098AD57, 0x0098D14B, 0x0098D16A } },	// the combat group's
#else
		{ kTacHit, (UInt32)TacHitHook, { 0x006F19D4, 0x0071E0FC, 0x0071E78B, 0x007BF510, 0x007CE948, 0x007D2917 } },
		{ kTacAim, (UInt32)TacAimHook, { 0x004BE782 } },	// in TESObjectWEAP::Fire
		{ kTacInput, (UInt32)TacInputHook, { 0x0077CB04, 0x0077CE60, 0x0077D2BC, 0x0077D2CA, 0x0077D443, 0x0077D452, 0x00789ACA } },
		{ kTacTalk, (UInt32)TacTalkHook, { 0x007A3325, 0x007A42ED, 0x007A6432 } },	// the combat group's
#endif
	};
	static const struct { UInt32 at, to, hook; } slots[] = {
		{ G(0x00E148A0, 0x01086E9C), G(0x006FD620, 0x008A03A0), (UInt32)TacCombatHook },	// Character's UpdateCombat
		{ G(0x00E14EA0, 0x010874DC), G(0x006FD620, 0x008A03A0), (UInt32)TacCombatHook },	// Creature's
		{ G(0x00E1E778, 0x01092250), G(0x007E0D40, 0x009DC120), (UInt32)TacMoverHook },		// ActorMover's Update
	};
	for (auto& c : calls) for (UInt32 at : c.calls) if (*(UInt8*)at != 0xE8) { Log("tactics: the exe differs at %08X", at); return false; }
	for (auto& s : slots) if (*(UInt32*)s.at != s.to) { Log("tactics: the exe differs at %08X", s.at); return false; }
	for (auto& c : calls) for (UInt32 at : c.calls)
	{
		UInt32 to = at + 5 + *(SInt32*)(at + 1);
		g_tacWas.push_back({ at + 5, to });
		if (to != c.to) Log("tactics: another plugin has the call at %08X; it goes on to that", at);
	}
	for (auto& c : calls) for (UInt32 at : c.calls) WriteRelCall(at, c.hook);
	for (auto& s : slots) SafeWrite32(s.at, s.hook);
	in = 1;
	return true;
}

// ---- the board and who stands on it -------------------------------------------------------------------
static tac::Board g_board;
static NavPoint g_boardAt = { 1e9f, 0, 0 };
static TESObjectCELL* g_boardCell = nullptr;
static std::vector<tac::Fighter> g_men;		// the living in the fight, in turn order
static std::vector<UInt32> g_menIds;
static std::vector<char> g_taken;			// by node: somebody else stands there
// Hexes something stands on that the navmesh does not know of, and the round until which each is closed: for good when
// a look at it showed that (TacLook; g_looked: those looked at, and how high the ground is), for a while when a walker only came to a stop there.
typedef std::tuple<int, int, int> TacSpot;	// the hex, and the storey: rooms lie over each other
static TacSpot TacSpotOf(const tac::Node& n) { return TacSpot(n.hex.q, n.hex.r, (int)floorf(n.at.z / 100)); }
static std::map<TacSpot, int> g_shutHexes;
static std::map<TacSpot, float> g_looked;
// How a body fits among the walls, which the navmesh does not say (its edge often lies nearer to them than one can stand), for as
// long as no door moves: the place to stand on each hex, and for each step between two (the hex, its side 0 to 2) whether there is
// a way at all and the place to go round a corner by.
struct TacStep { bool shut, bent; NavPoint via; };
static std::map<TacSpot, NavPoint> g_room;
static std::map<std::pair<TacSpot, int>, TacStep> g_steps;
static UInt32 g_doorsAt = 0;	// which doors stood open then (TacDoorsAt)
static std::vector<int> g_reach, g_came;	// from the one acting
static std::map<UInt32, float> g_tacSpare;	// points left unspent last turn: armour class, as Fallout 1's
static DWORD g_nextAct = 0;					// the next decision not before this
static int g_choices = 0;					// decisions made this turn
static int g_hoverNode = -1, g_tacPoint = -1;	// the hex pointed at; tests: that one whatever the mouse does ("!tac point")
static bool g_tacAuto = false;				// tests: the computer plays the player's turns too
static float g_look[2] = { 0, 0 }, g_pan[2] = { 0, 0 }, g_view[2] = { 0, 0 };	// the view's middle, off the player's place
static std::vector<FloorVertex> g_tiles;
static bool g_tilesStale = true;

static NavPoint TacAt(TESObjectREFR* ref) { return { ref->posX, ref->posY, ref->posZ }; }

static bool TacSwings(TESObjectREFR* ref)	// a door in the room, not one to elsewhere or switched off
{
	return ref && ref->baseForm && ref->baseForm->typeID == kForm_Door && !(ref->flags & 0x800) && !ref->extraDataList.HasType(kExtraData_Teleport);
}
static UInt32 TacDoorsAt()	// differs when another door stands open
{
	UInt32 sum = 0;
	for (TESObjectCELL* cell : ExploreCells())
		for (auto it = cell->objectList.Begin(); !it.End(); ++it)
			if (TacSwings(it.Get()) && Condition("GetOpenState", it.Get()) == 1) sum += it.Get()->refID * 2654435761u;
	return sum;
}
static const int kTacBoard = 60;	// hexes round the player: a little over kJoinRadius, so that whoever joins can come
static void TacBuild(TESObjectREFR* player, int radius)
{
	DWORD began = GetTickCount();
	std::vector<NavPoint> shut;	// locked doors; the others are opened on the way
	int locked = 0;
	for (TESObjectCELL* cell : ExploreCells())
		for (auto it = cell->objectList.Begin(); !it.End(); ++it)
		{
			TESObjectREFR* ref = it.Get();
			if (TacSwings(ref) && Condition("GetLocked", ref) != 0 && Condition("GetOpenState", ref) == 3)
			{
				++locked;
				shut.push_back(TacAt(ref));	// often the hinge: the middle of the leaf too, and both halves of a wide one
				UInt8* node = SceneNode(ref);
				float* bound = node ? *(float**)(node + 0x20) : nullptr;
				if (bound) for (float side : { -45.0f, 0.0f, 45.0f }) if (side == 0 || bound[3] > 100) shut.push_back({ bound[0] + cosf(ref->rotZ) * side, bound[1] - sinf(ref->rotZ) * side, ref->posZ });
			}
		}
	g_board.Build(LoadedNavMeshes(), TacAt(player), radius, shut);
	UInt32 doors = TacDoorsAt();
	if (doors != g_doorsAt) { g_room.clear(); g_steps.clear(); g_doorsAt = doors; }
	for (tac::Node& n : g_board.nodes)
	{
		TacSpot spot = TacSpotOf(n);	// before it moves
		auto seen = g_looked.find(spot);
		if (seen != g_looked.end()) n.up = seen->second;
		for (int side = 0; side < 3; ++side)
		{
			auto step = g_steps.find({ spot, side });
			if (step != g_steps.end() && step->second.shut && n.next[side] >= 0) { g_board.nodes[n.next[side]].next[side + 3] = -1; n.next[side] = -1; }
		}
	}
	if (!g_room.empty()) for (tac::Node& n : g_board.nodes) { auto room = g_room.find(TacSpotOf(n)); if (room != g_room.end()) n.at = room->second; }
	g_boardAt = TacAt(player);
	g_boardCell = player->parentCell;
	Log("tactics: board of %d hexes round (%.0f %.0f), %d locked door(s), %lu ms", (int)g_board.nodes.size(), player->posX, player->posY, locked, GetTickCount() - began);
}

static bool TacGun(TESObjectWEAP* weapon) { return weapon && weapon->eWeaponType > TESObjectWEAP::kWeapType_TwoHandMelee; }
static bool TacBlast(TESObjectWEAP* weapon) { return weapon && weapon->eWeaponType >= TESObjectWEAP::kWeapType_TwoHandLauncher; }	// a launcher, a grenade, a mine
// How far that weapon throws at something so much higher up: where a ball at 45 degrees comes down again. The world pulls with
// 686 units a second squared; the projectile has its share of that at +0x64 and its speed at +0x68. Endless for what flies straight.
static float TacReach(TESObjectWEAP* weapon, float up)
{
	UInt8* ball = weapon ? (UInt8*)weapon->projectile : nullptr;
	float pull = ball ? *(float*)(ball + 0x64) * 686 : 0, speed = ball ? *(float*)(ball + 0x68) : 0;
	return pull <= 0 ? 1e9f : 0.95f * speed / pull * sqrtf((std::max)(0.0f, speed * speed - 2 * pull * up));
}
static float TacSkill(TESObjectREFR* ref)
{
	TESObjectWEAP* weapon = Weapon(ref);
	if (weapon) return ActorValue(ref, weapon->weaponSkill);
	return ref->baseForm && ref->baseForm->typeID == kForm_Creature ? ((UInt8*)ref->baseForm)[G(0x12E, 0x12D)] : ActorValue(ref, 45);	// its combat skill; Unarmed
}
static float TacArmour(TESObjectREFR* ref)
{
	auto spare = g_tacSpare.find(ref->refID);
	return ActorValue(ref, 10) + kACPerAP * (spare == g_tacSpare.end() ? 0 : spare->second);
}
// About what one attack does when it hits: for the computer's choice, and for a rolled hit the game did not deliver.
static float TacDamage(TESObjectREFR* ref)
{
	TESObjectWEAP* weapon = Weapon(ref);
	if (!weapon) return (float)((int (__thiscall*)(void*))(*(void***)ref)[G(0x434, 0x444) / 4])(ref);
	return weapon->attackDmg.damage * (0.5f + TacSkill(ref) / 200);
}
static bool TacWall(TESObjectCELL* cell, NavPoint from, const NavPoint& to, float shy, bool body = false, NavPoint* where = nullptr);	// below
static UInt32 TacBaseFlags(TESObjectREFR* ref)
{
	bool actor = ref->baseForm && (ref->baseForm->typeID == kForm_NPC || ref->baseForm->typeID == kForm_Creature);
	return actor ? ((TESActorBase*)ref->baseForm)->baseData.flags : 0;
}
// Looks at a hex, once a fight: whether a thing the navmesh does not know of stands there (true: a crate, a table), and
// how high the ground really is (up): what a line straight down its middle meets first. Big pieces and the landscape are
// ground: in New Vegas rock slabs lie knee high over the map. shortcut: only the middle is looked at; what stands beside it is walked round (TacSteer).
static bool TacLook(tac::Node& n)
{
	float from[3] = { n.at.x, n.at.y, n.at.z + 105 }, to[3] = { n.at.x, n.at.y, n.at.z - 60 }, *used = (float*)G(0x010F2A84, 0x012677C4), was = *used;	// see TacWall
	bool clutter = false;
	n.up = 0;
	for (int step = 0; step < 4; ++step)
	{
		RayHit hit;
		*used = 0;
		if (!RayCast(Player()->parentCell, from, to, &hit)) break;
		UInt8 type = hit.ref && hit.ref->baseForm ? hit.ref->baseForm->typeID : 0;
		if (type == kForm_NPC || type == kForm_Creature || type == kForm_Door) { from[2] = hit.pos[2] - 8; continue; }	// who stands there now; a door opens
		UInt8* node = hit.ref ? SceneNode(hit.ref) : nullptr;
		float* bound = node ? *(float**)(node + 0x20) : nullptr, up = hit.pos[2] - n.at.z;
		clutter = up > (hit.layer == 13 || (bound && bound[3] > 400) ? 70 : 24);	// 13: the landscape
		if (!clutter) n.up = up;
		else Log("tactics:   hex (%d %d) is closed: %08X %s stands there, %.0f high", n.hex.q, n.hex.r, hit.ref ? hit.ref->refID : 0, hit.ref ? RefName(hit.ref) : "", up);
		break;
	}
	*used = was;
	return clutter;
}
static void TacGround(tac::Node& n)	// its height is known from here on
{
	if (!g_looked.count(TacSpotOf(n)) && TacLook(n)) g_shutHexes[TacSpotOf(n)] = INT_MAX;
	g_looked[TacSpotOf(n)] = n.up;
}
// shortcut: one width for everybody; a Behemoth still brushes the corners.
static const float kTacBody = 26;	// half the width of one who walks
static bool TacFits(const NavPoint& a, const NavPoint& b)	// a body from one place on the ground to the other
{
	float away = tac::Flat(a, b);
	if (away < 1) return true;
	float x = -(b.y - a.y) / away * (kTacBody - 4), y = (b.x - a.x) / away * (kTacBody - 4);
	for (float side : { 0.0f, 1.0f, -1.0f })
		for (float up : { 36.0f, 95.0f })
			if (TacWall(Player()->parentCell, { a.x + x * side, a.y + y * side, a.z + up }, { b.x + x * side, b.y + y * side, b.z + up }, 0, true)) return false;
	return true;
}
static void TacRoom(tac::Node& n)	// one stands clear of the walls
{
	TacSpot spot = TacSpotOf(n);
	if (g_room.count(spot)) return;
	NavPoint at = n.at;
	for (int pass = 0; pass < 4; ++pass)
	{
		float deepest = 1, ux = 0, uy = 0;
		for (int k = 0; k < 8; ++k)
			for (float up : { 36.0f, 95.0f })
			{
				float x = cosf(k * 0.7853982f), y = sinf(k * 0.7853982f);
				NavPoint from = { at.x, at.y, at.z + n.up + up }, met;
				if (!TacWall(Player()->parentCell, from, { from.x + x * kTacBody, from.y + y * kTacBody, from.z }, 0, true, &met)) continue;
				float deep = kTacBody - tac::Flat(from, met);
				if (deep > deepest) { deepest = deep; ux = x; uy = y; }
			}
		if (deepest <= 1) break;
		NavPoint to = { at.x - ux * deepest, at.y - uy * deepest, at.z };
		if (tac::Flat(to, n.at) > tac::kHex * 0.45f || !g_board.Height(to.x, to.y, at.z, &to.z)) break;
		at = to;
	}
	if (TacSpot(std::get<0>(spot), std::get<1>(spot), (int)floorf(at.z / 100)) != spot) at.z = n.at.z;	// the storey is part of its name
	g_room[spot] = n.at = at;
}
static TacStep& TacStepAt(int a, int b, bool* fresh = nullptr)	// two neighbours
{
	int side = 0;
	while (side < 6 && g_board.nodes[a].next[side] != b) ++side;
	if (side > 2) { std::swap(a, b); side = (side + 3) % 6; }
	auto made = g_steps.insert({ { TacSpotOf(g_board.nodes[a]), side % 3 }, {} });
	if (fresh) *fresh = made.second;
	return made.first->second;
}
static bool TacPass(int a, int b)	// whether there is a way from a hex to the next; the place to go round by is looked for the first time
{
	bool fresh;
	TacStep& step = TacStepAt(a, b, &fresh);
	if (!fresh) return !step.shut;
	NavPoint from = g_board.Stand(a), to = g_board.Stand(b);
	if (TacFits(from, to)) return true;
	float away = (std::max)(1.0f, tac::Flat(from, to)), x = -(to.y - from.y) / away, y = (to.x - from.x) / away;
	for (float aside : { 14.0f, -14.0f, 28.0f, -28.0f, 42.0f, -42.0f })
	{
		NavPoint via = { (from.x + to.x) / 2 + x * aside, (from.y + to.y) / 2 + y * aside, (from.z + to.z) / 2 };
		float ground;
		if (!g_board.Height(via.x, via.y, via.z, &ground) || !TacFits(from, via) || !TacFits(via, to)) continue;
		step.bent = true;
		step.via = via;
		return true;
	}
	// Tight, but nothing in the middle: they squeeze through, as they always did.
	step.shut = TacWall(Player()->parentCell, { from.x, from.y, from.z + 60 }, { to.x, to.y, to.z + 60 }, 0, true);
	return !step.shut;
}
static std::vector<NavPoint> TacWay(TESObjectREFR* ref, const std::vector<int>& path)
{
	return g_board.Walk(TacAt(ref), path, g_taken, TacFits, [](int a, int b) { TacStep& step = TacStepAt(a, b); return step.bent ? &step.via : nullptr; });
}
// Not dead, but out of it: knocked out, as those the story needs are instead of dying. Nobody's target, and no turn.
static bool TacDown(TESObjectREFR* ref) { return ActorValue(ref, 16) <= 0 || Condition("GetUnconscious", ref) != 0; }
// Asked after everything that moves someone: who stands where, and how far the one acting can go.
static void TacMuster()
{
	g_men.clear();
	g_menIds.clear();
	g_taken.assign(g_board.nodes.size(), 0);
	Combatant* now = g_turns.Current();
	auto stand = [](TESObjectREFR* ref) {	// one off the navmesh (on a car, on rubble) counts as on the nearest hex
		int n = g_board.Find(TacAt(ref), tac::kHex * 1.2f, &g_taken);
		if (n < 0) n = g_board.Find(TacAt(ref), tac::kHex * 4, &g_taken);
		if (n >= 0) g_taken[n] = 1;
		return n;
	};
	int mine = -1;
	for (const Combatant& c : g_turns.All())
	{
		TESObjectREFR* ref = c.alive ? g_refs[c.id] : nullptr;
		if (!ref) continue;
		TESObjectWEAP* weapon = Weapon(ref);
		float health = ActorValue(ref, 16), part = (float)Condition("GetHealthPercentage", ref);
		tac::Fighter f = { ref == Player() || !Enemy(ref) ? 0 : 1, stand(ref), TacAt(ref), !TacDown(ref), !TacGun(weapon),
			(TacBaseFlags(ref) & 0x800000) != 0, ActorValue(ref, 1) <= 1, c.ap, AttackAP(ref),
			TacDamage(ref) * (TacGun(weapon) && weapon->IsAutomatic() ? 3 : 1), TacSkill(ref), TacArmour(ref), health, part > 0.01f ? health / part : health, TacBlast(weapon), TacGun(weapon) ? TacReach(weapon, 0) : 1e9f };
		if (&c == now) mine = f.node;
		g_men.push_back(f);
		g_menIds.push_back(c.id);
	}
	for (TESObjectREFR* ref : NearbyActors()) if (!g_turns.Find(ref->refID) && Condition("GetDead", ref) == 0) stand(ref);	// bystanders are in the way too
	for (size_t n = 0; n < g_taken.size(); ++n)
	{
		auto shut = g_shutHexes.find(TacSpotOf(g_board.nodes[n]));
		if (shut != g_shutHexes.end() && shut->second >= g_turns.Round()) g_taken[n] = 1;
	}
	if (mine >= 0) { g_taken[mine] = 0; TacRoom(g_board.nodes[mine]); }
	for (bool again = true; again;)
	{
		again = false;
		g_board.Reach(mine, g_taken, g_reach, g_came);
		for (int n = 0; n < (int)g_reach.size(); ++n)
			if (g_reach[n] != INT_MAX && g_reach[n] <= now->maxAP && n != mine)
			{
				tac::Node& node = g_board.nodes[n];
				if (!g_looked.count(TacSpotOf(node)))
				{
					TacGround(node);
					if (g_shutHexes.count(TacSpotOf(node))) { g_taken[n] = 1; again = true; continue; }
				}
				int from = g_came[n];
				TacRoom(g_board.nodes[from]);
				TacRoom(node);
				if (TacPass(from, n)) continue;
				for (int& next : node.next) if (next == from) next = -1;
				for (int& next : g_board.nodes[from].next) if (next == n) next = -1;
				again = true;
			}
	}
	g_tilesStale = true;
}

// ---- what is seen from where ----------------------------------------------------------------------------
// Whether something that stops a bullet stands on the line (LineBlocked's list; people do not count: a
// board game has no "in the line of fire"). The game allows itself only so many casts a frame and answers
// "nothing met" beyond (0x008D6D50, the time used at 0x010F2A84): that count is put back round each.
// shy: what stands this close to the end is not in the way. body: for somebody walking, who opens a door that is shut (not a locked one). where: what was met.
static bool TacWall(TESObjectCELL* cell, NavPoint from, const NavPoint& to, float shy, bool body, NavPoint* where)
{
	float dir[3] = { to.x - from.x, to.y - from.y, to.z - from.z }, length = sqrtf(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
	if (length < 1) return false;
	float* used = (float*)G(0x010F2A84, 0x012677C4), was = *used;
	bool wall = false;
	for (int step = 0; step < 6 && !wall; ++step)
	{
		RayHit hit;
		*used = 0;
		if (!RayCast(cell, &from.x, &to.x, &hit)) break;
		if (hypotf(hypotf(to.x - hit.pos[0], to.y - hit.pos[1]), to.z - hit.pos[2]) < shy) break;
		UInt8 type = hit.ref && hit.ref->baseForm ? hit.ref->baseForm->typeID : 0;
		wall = ((hit.layer >= 1 && hit.layer <= 4) || hit.layer == 9 || hit.layer == 10 || hit.layer == 13 || hit.layer == 17) && type != kForm_NPC && type != kForm_Creature
			&& !(body && type == kForm_Door && Condition("GetOpenState", hit.ref) != 1 && Condition("GetLocked", hit.ref) == 0);
		if (wall && where) *where = { hit.pos[0], hit.pos[1], hit.pos[2] };
		from = { hit.pos[0] + dir[0] / length * 8, hit.pos[1] + dir[1] / length * 8, hit.pos[2] + dir[2] / length * 8 };
	}
	*used = was;
	return wall;
}

// How much of someone standing at `to` (height tall) shows to a gun held by someone at `from`: legs, middle and
// head, a third each. Remembered until somebody has moved.
static std::map<std::tuple<int, int, int, int, int, int, int>, float> g_seen;
static float TacSight(const NavPoint& from, const NavPoint& to, float height)
{
	auto r = [](float v) { return (int)floorf(v / 8); };
	auto key = std::make_tuple(r(from.x), r(from.y), r(from.z), r(to.x), r(to.y), r(to.z), r(height));
	auto known = g_seen.find(key);
	if (known != g_seen.end()) return known->second;
	int shows = 0;
	NavPoint gun = { from.x, from.y, from.z + 88 };
	for (float part : { 0.2f, 0.55f, 0.88f })
		if (!TacWall(Player()->parentCell, gun, { to.x, to.y, to.z + height * part }, 12)) ++shows;
	return g_seen[key] = shows / 3.0f;
}
static float TacTall(TESObjectREFR* ref)
{
	UInt8* node = SceneNode(ref);
	float* bound = node ? *(float**)(node + 0x20) : nullptr;
	float tall = bound ? 2 * (bound[2] - ref->posZ) : 116;
	return ref->baseForm && ref->baseForm->typeID == kForm_NPC ? 116 : tall < 25 ? 25 : tall > 300 ? 300 : tall;
}
static int TacBeside(TESObjectREFR* one, TESObjectREFR* other)	// tac::Beside, for two of the fight
{
	int a = -1, b = -1;
	for (size_t i = 0; i < g_menIds.size(); ++i) { if (g_menIds[i] == one->refID) a = (int)i; if (g_menIds[i] == other->refID) b = (int)i; }
	return a < 0 || b < 0 ? 0 : tac::Beside(g_board, g_men[a].node, g_men[a].at, g_men[b]);
}
static float TacSeen(TESObjectREFR* shooter, TESObjectREFR* target)
{
	return (std::max)(TacSight(TacAt(shooter), TacAt(target), TacTall(target)), TacBeside(shooter, target) == 2 ? tac::kBesideShows : 0.0f);
}

static tac::Rules TacRules() { tac::Rules r; r.hitBase = kHitBase; r.hitPerSkill = kHitPerSkill; r.hitPerMetre = kHitPerMetre; r.cover = kCoverPenalty; return r; }
static int TacChance(TESObjectREFR* shooter, TESObjectREFR* target, int penalty)
{
	bool gun = TacGun(Weapon(shooter));
	if (gun && Distance2D(target, shooter->posX, shooter->posY) > TacReach(Weapon(shooter), target->posZ - shooter->posZ)) return 0;
	return tac::HitChance(TacRules(), TacSkill(shooter), Distance2D(target, shooter->posX, shooter->posY) / tac::kHex, gun ? TacSeen(shooter, target) : 1, TacArmour(target), (float)penalty, !gun);
}

// ---- walking ------------------------------------------------------------------------------------------------
static void TacHalt()	// nobody walks or turns
{
	TacGuard guard;
	g_tacWalk.who = nullptr;
	g_tacTurner = nullptr;
}
static bool TacOnView(TESObjectREFR* ref)	// well inside the picture
{
	float feet[3] = { ref->posX, ref->posY, ref->posZ };
	POINT at;
	RECT client;
	return WorldToScreen(feet, &at) && GetClientRect(g_hwnd, &client) && at.x > client.right / 8 && at.x < client.right * 7 / 8 && at.y > client.bottom / 8 && at.y < client.bottom * 3 / 4;
}
static void TacLookAt(TESObjectREFR* ref)
{
	if (TacOnView(ref)) return;
	g_look[0] = ref->posX - Player()->posX;
	g_look[1] = ref->posY - Player()->posY;
}

// The one acting goes to a hex; the way is paid at once, a point a hex. then: struck on arrival; use: used.
static bool TacGo(TESObjectREFR* ref, int node, UInt32 then, TESObjectREFR* use = nullptr)
{
	Combatant* c = g_turns.Current();
	if (node < 0 || node >= (int)g_reach.size() || g_reach[node] == INT_MAX) { if (ref == Player()) HudLog("There is no way there."); return false; }
	if (g_reach[node] > c->ap) { if (ref == Player()) HudLog("Not enough action points."); return false; }
	std::vector<int> path = tac::Board::Path(node, g_came);
	std::vector<NavPoint> way = TacWay(ref, path);
	if (way.empty()) way.push_back(g_board.nodes[node].at);
	Log("tactics: %08X goes to hex (%d %d) at (%.0f %.0f %.0f), %d AP of %.0f, %d leg(s)", ref->refID, g_board.nodes[node].hex.q, g_board.nodes[node].hex.r, way.back().x, way.back().y, way.back().z,
		g_reach[node], c->ap, (int)way.size());
	g_turns.Spend((float)g_reach[node]);
	g_act = {};
	g_act.kind = TacAct::Walk;
	g_act.who = ref->refID;
	g_act.target = then;
	g_act.use = use;
	g_act.node = node;
	g_act.first = path[path.size() > 1 ? 1 : 0];
	g_act.stepAt = g_act.firstAt = GetTickCount();
	g_act.at[0] = g_act.from[0] = ref->posX; g_act.at[1] = g_act.from[1] = ref->posY;
	NavPoint last = TacAt(ref);
	for (const NavPoint& p : way) { g_act.length += tac::Flat(last, p); last = p; }
	if (ref == Player()) { g_pan[0] = g_pan[1] = 0; WalkPath(way); return true; }
	TacGuard guard;
	g_tacTurner = nullptr;
	g_tacWalk.way = way;
	g_tacWalk.next = 0;
	g_tacWalk.waitUntil = g_tacWalk.dodgeUntil = g_tacWalk.nearerAt = g_act.stepAt;
	g_tacWalk.nearest = 1e9f;
	g_tacWalk.dodges = 0;
	g_tacWalk.who = ref;
	return true;
}

// A shut door on the walker's next stretch is opened by the walker, who waits for it; true while one is there. (The player's walk has its own: FollowGoal.)
static bool TacDoors(TESObjectREFR* ref, DWORD now)
{
	bool shut = false;
	NavPoint next;
	{
		TacGuard guard;
		if (g_tacWalk.who != ref || g_tacWalk.next >= g_tacWalk.way.size()) return false;
		next = g_tacWalk.way[g_tacWalk.next];
	}
	for (auto it = ref->parentCell->objectList.Begin(); !it.End(); ++it)
	{
		TESObjectREFR* door = it.Get();
		if (!door || !door->baseForm || door->baseForm->typeID != kForm_Door || (door->flags & 0x800) || door->extraDataList.HasType(kExtraData_Teleport)) continue;
		float dx = door->posX - ref->posX, dy = door->posY - ref->posY, wx = next.x - ref->posX, wy = next.y - ref->posY, length = hypotf(wx, wy);
		if (hypotf(dx, dy) > 170 || fabsf(door->posZ - ref->posZ) > 120 || length < 1) continue;
		float along = (dx * wx + dy * wy) / length, off = fabsf(dx * wy - dy * wx) / length;
		if (along < 0 || along > length + 40 || off > 70) continue;
		int state = (int)Condition("GetOpenState", door);
		if (state != 3 && state != 2) continue;	// closed, or on its way open
		shut = true;
		static std::map<UInt32, DWORD> asked;
		if (state == 3 && now - asked[door->refID] > 3000 && now - g_act.firstAt < 6000)	// not for ever: one may be shut for good
		{
			asked[door->refID] = now;
			char line[32];
			sprintf(line, "Activate %08X", ref->refID);
			Queue(line, door);
			Log("tactics:   %08X opens the door %08X", ref->refID, door->refID);
		}
		if (now - asked[door->refID] > 2500) continue;	// it does not open: on, and the walk ends there
		TacGuard guard;
		g_tacWalk.waitUntil = g_tacWalk.nearerAt = now + 200;
		g_act.stepAt = now;
	}
	return shut;
}

// A door has swung since the way was planned, and its leaf stands somewhere else: the rest of the way is planned again.
static void TacReplan(TESObjectREFR* ref)
{
	NavPoint to = g_board.nodes[g_act.node].at;
	TacBuild(Player(), kTacBoard);
	TacMuster();
	g_act.node = g_act.first = (std::max)(0, g_board.Find(to));
	if (g_reach[g_act.node] == INT_MAX) return;	// on as it was meant
	std::vector<int> path = tac::Board::Path(g_act.node, g_came);
	std::vector<NavPoint> way = TacWay(ref, path);
	if (way.empty()) return;
	g_act.first = path[path.size() > 1 ? 1 : 0];
	Log("tactics:   %08X goes on by another way, %d leg(s): a door has moved", ref->refID, (int)way.size());
	if (ref == Player()) { WalkPath(way); return; }
	TacGuard guard;
	g_tacWalk.way = way;
	g_tacWalk.next = 0;
	g_tacWalk.nearest = 1e9f;
	g_tacWalk.nearerAt = GetTickCount();
}

static bool TacWalkStep(TESObjectREFR* ref, DWORD now)	// true: the walk is over
{
	bool player = ref == Player(), walking = Walking();
	if (!player) { TacGuard guard; walking = g_tacWalk.who == ref; }
	if (walking)
	{
		static DWORD doorsNext = 0;
		if ((int)(now - doorsNext) >= 0) { doorsNext = now + 200; if (TacDoorsAt() != g_doorsAt) TacReplan(ref); }
		if (Distance2D(ref, g_act.at[0], g_act.at[1]) > 12) { g_act.at[0] = ref->posX; g_act.at[1] = ref->posY; g_act.stepAt = now; }
		if (!player) { TacDoors(ref, now); TacLookAt(ref); }
		int action = AnimAction(ref);
		if ((action == 10 || action == 13) && now - g_act.firstAt < 6000) g_act.stepAt = now;	// staggered, or an idle playing out: its legs come free by themselves
		if (now - g_act.stepAt < (player ? 4000UL : 1500UL) && (player || g_tacWalk.dodges < 5)) return false;
	}
	if (walking && !player)
	{
		TacGuard guard;
		const NavPoint& p = g_tacWalk.way[(std::min)(g_tacWalk.next, g_tacWalk.way.size() - 1)];
		Log("tactics:   stopped at (%.0f %.0f %.0f) heading %.2f, leg %d of %d to (%.0f %.0f %.0f), action %d, sitting %.0f, knocked %.0f", ref->posX, ref->posY, ref->posZ, ref->rotZ, (int)g_tacWalk.next, (int)g_tacWalk.way.size(),
			p.x, p.y, p.z, AnimAction(ref), Condition("GetSitting", ref), Condition("GetKnockedState", ref));
	}
	// Wedged into clutter, a rock, and hardly got off the spot (no door's doing): set on the first hex of its way.
	const tac::Node& first = g_board.nodes[g_act.first];
	NavPoint on = { first.at.x, first.at.y, first.at.z + first.up };
	if (Distance2D(ref, g_act.from[0], g_act.from[1]) < 45 && Distance2D(ref, g_board.nodes[g_act.node].at.x, g_board.nodes[g_act.node].at.y) > 45 && AnimAction(ref) == -1 && Condition("GetKnockedState", ref) == 0
		&& (player ? !TacWall(ref->parentCell, { ref->posX, ref->posY, ref->posZ + 60 }, { on.x, on.y, on.z + 60 }, 0) : !TacDoors(ref, now)))
	{
		char line[64];
		sprintf(line, "SetPos x %.0f", on.x); RunConsoleLine(line, ref);
		sprintf(line, "SetPos y %.0f", on.y); RunConsoleLine(line, ref);
		sprintf(line, "SetPos z %.0f", on.z + 8); RunConsoleLine(line, ref);
		Log("tactics:   was wedged in; now at (%.0f %.0f %.0f)", ref->posX, ref->posY, ref->posZ);
	}
	if (player) WalkStop(); else TacHalt();
	const tac::Node& to = g_board.nodes[g_act.node];
	float off = Distance2D(ref, to.at.x, to.at.y);
	Log("tactics:   %08X %s, %.0f from the hex's middle; %.0f units in %.1f s, %d dodge(s)", ref->refID, walking ? "is stuck" : "is there", off, g_act.length, (now - g_act.firstAt) / 1000.0f, player ? 0 : g_tacWalk.dodges);
	if (off > (walking ? tac::kHex / 2 : 45))
	{
		// Something the map does not know stood in the way: the points for the rest of it come back, and the
		// hex it stands on is closed for three rounds.
		Combatant* c = g_turns.Current();
		g_choices += 3;	// one more try, not a whole turn of them
		c->ap = (std::min)(c->maxAP, c->ap + tac::Steps(tac::At(ref->posX, ref->posY), to.hex));
		NavPoint p = to.at;
		if (!player) { TacGuard guard; p = g_tacWalk.way[(std::min)(g_tacWalk.next, g_tacWalk.way.size() - 1)]; }
		float heading = atan2f(p.x - ref->posX, p.y - ref->posY);
		for (float ahead : { 45.0f, 85.0f })
		{
			int n = g_board.Find({ ref->posX + sinf(heading) * ahead, ref->posY + cosf(heading) * ahead, ref->posZ }, tac::kHex * 0.6f);
			if (n < 0 || g_board.nodes[n].hex.q == tac::At(ref->posX, ref->posY).q && g_board.nodes[n].hex.r == tac::At(ref->posX, ref->posY).r) continue;	// not the one stood on
			int& until = g_shutHexes[TacSpotOf(g_board.nodes[n])];
			until = (std::max)(until, g_turns.Round() + 2);
			break;
		}
		return true;
	}
	++g_roundAttacks;	// coming nearer counts as fighting: no truce over it
	if (g_act.use) { ExploreUse(g_act.use); return true; }
	if (g_act.target)
	{
		TESObjectREFR* target = g_refs.count(g_act.target) ? g_refs[g_act.target] : nullptr;
		g_seen.clear();
		TacMuster();
		return !target || !TacStrike(ref, target, 0, nullptr, nullptr, 0);	// goes on as a strike
	}
	return true;
}

// ---- striking -------------------------------------------------------------------------------------------------
static void TacFace(TESObjectREFR* ref, TESObjectREFR* target)
{
	TacGuard guard;
	g_tacHeading = atan2f(target->posX - ref->posX, target->posY - ref->posY);
	if (ref == Player()) { ref->rotZ = g_tacHeading; ref->rotX = 0; }
	else g_tacTurner = ref;
}

// The attack is paid for and rolled here; the rest is show (TacStrikeStep).
static bool TacStrike(TESObjectREFR* ref, TESObjectREFR* target, int penalty, const char* part, const char* bone, float extra)
{
	Combatant* c = g_turns.Current();
	bool player = ref == Player();
	TESObjectWEAP* weapon = Weapon(ref);
	float cost = AttackAP(ref) + extra;
	if (c->ap < cost) { if (player) HudLog("Not enough action points."); return false; }
	int chance = TacChance(ref, target, penalty);
	if (chance == 0) { if (player) HudLog(TacSeen(ref, target) > 0 ? "Too far to throw." : "Your aim is blocked."); return false; }
	if (player && TacGun(weapon) && HudAmmo() == 0) { HudLog("Out of ammunition."); return false; }
	g_turns.Spend(cost);
	++g_roundAttacks;
	g_lastStrike = g_turns.Round();
	g_act = {};
	g_act.kind = TacAct::Strike;
	g_act.who = ref->refID;
	g_act.target = target->refID;
	g_act.cost = cost;
	g_act.chance = chance;
	g_act.melee = !TacGun(weapon);
	g_act.automatic = weapon && weapon->IsAutomatic();
	g_act.blast = TacBlast(weapon);
	g_act.stepAt = GetTickCount();
	RollShot(ref, target, chance);
	if (g_act.melee) g_act.hits = g_deflect == 0;
	TacFace(ref, target);
	Log("tactics: %08X attacks %08X%s%s, %d%% (%.0f%% shows), %.0f AP: %s", ref->refID, target->refID, part ? " in the " : "", part ? part : "", chance, TacGun(weapon) ? TacSeen(ref, target) * 100 : 100, cost, g_deflect == 0 ? "hit" : "miss");
	if (player)
	{
		g_playerTarget = target;
		g_playerStruck = true;
		g_aimNode = bone ? bone : "";
	}
	return true;
}

// A round of the strike leaves the barrel (CombatShotDeflection, called for each as it is made).
static void TacLaunched(bool onTarget)
{
	if (g_act.kind != TacAct::Strike) return;
	if (!g_act.launched++) g_act.firstAt = GetTickCount();
	if (onTarget) ++g_act.hits;
}
TESObjectREFR* TacShooter() { return TacFight() && g_act.kind == TacAct::Strike && g_refs.count(g_act.who) ? g_refs[g_act.who] : nullptr; }
TESObjectREFR* TacShotAt() { return g_refs.count(g_act.target) ? g_refs[g_act.target] : nullptr; }

static UInt8* TacProcess(TESObjectREFR* ref) { return *(UInt8**)((UInt8*)ref + G(0x60, 0x68)); }
static bool TacDrawn(TESObjectREFR* ref)	// the process's GetWeaponDrawn, which an attack asks for, fists and claws too
{
	UInt8* process = TacProcess(ref);
	return process && ((bool (__thiscall*)(void*))(*(void***)process)[G(0x450, 0x454) / 4])(process);
}
static void TacUnholster(TESObjectREFR* ref, bool out = true) { ((void (__thiscall*)(void*, bool))G(0x006FEF60, 0x008A6840))(ref, out); }

// Actor::QueueAttack (0x0070E560), the player's strikes too (it has a branch for the player; a tapped Attack
// control is lost while the window is not in front): the attack animation the game's own AI would start, and its choice of group
// (0x00731080): by the way the weapon is aimed (0x0045D9E0 on the actor's animations, virtual +0x1E4), else the
// weapon's own. An automatic is held as that AI holds it, once a frame: the process counts the rounds now due
// (+0x434), is told them (+0x438), and the same attack asked for again fires them; +0x430 is the trigger.
// The player's automatic is the exception: the game's input code stops the loop in every frame the Attack
// control is up, so there that code is told the control is down (TacInputHook).
static void TacTrigger(TESObjectREFR* ref, bool held)
{
	if (ref == Player()) return;
	if (UInt8* process = TacProcess(ref)) ((void (__thiscall*)(void*, bool))(*(void***)process)[G(0x430, 0x434) / 4])(process, held);
}
static bool TacPress(TESObjectREFR* ref)
{
	UInt8* process = TacProcess(ref);
	if (!process) return false;
	if (ref == Player() && g_act.automatic) return g_act.held = true;	// TacInputHook does the rest
	TESObjectWEAP* weapon = Weapon(ref);
	char due = 1;
	if (g_act.held) due = ((char (__thiscall*)(void*, void*))(*(void***)process)[G(0x434, 0x438) / 4])(process, ref);
	if (!due) return false;
	((void (__thiscall*)(void*, char))(*(void***)process)[G(0x438, 0x43C) / 4])(process, due);
	int group = 32;	// AttackRight
	if (TacGun(weapon))
	{
		void* anims = ((void* (__thiscall*)(void*))(*(void***)ref)[0x1E4 / 4])(ref);
		int own = ((UInt8*)weapon)[0x11D];
#ifdef GAME_NV
		switch (anims ? ((char (__thiscall*)(void*, int))0x00495E40)(anims, 0) : 0)
#else
		switch (anims ? ((char (__thiscall*)(void*))0x0045D9E0)(anims) : 0)
#endif
		{
			case 51: group = 38; break; case 52: group = 44; break; case 53: group = 50; break; case 54: group = 56; break;
			case 55: group = 62; break; case 56: group = 68; break; case 108: group = 26; break; default: if (own != 255) group = own;
		}
	}
	else if ((GetTickCount() - g_act.stepAt) % 1200 > 600) group = 26;	// AttackLeft: not every creature has both
	bool taken = ((bool (__thiscall*)(void*, int))G(0x0070E560, 0x008935F0))(ref, group);
	static int shown = 0;
	if (shown < 40 && ++shown) Log("tactics:   attack group %d for %08X with %s: %s (action %d, drawn %d, %d due)", group, ref->refID, CombatWeaponName(ref).c_str(), taken ? "taken" : "refused", AnimAction(ref), TacDrawn(ref), due);
	if (taken && g_act.automatic) { TacTrigger(ref, true); g_act.held = true; }
	if (!taken && TacGun(weapon) && !g_act.reloaded && !g_act.held && AnimAction(ref) != 9 && TacDrawn(ref))
	{
		g_act.reloaded = true;	// an empty gun: Actor::ReloadWeapon, once
		g_act.stepAt = GetTickCount();
#ifdef GAME_NV	// one argument more (the weapon's mods count): without it the stack was off by one, and the game crashed
		((bool (__thiscall*)(void*, void*, int, bool))(*(void***)ref)[0x3E8 / 4])(ref, weapon, 1, false);
#else
		((bool (__thiscall*)(void*, void*, int))(*(void***)ref)[0x3E4 / 4])(ref, weapon, 1);
#endif
	}
	return taken;
}

static bool TacStrikeStep(TESObjectREFR* ref, DWORD now)	// true: the strike is over
{
	TESObjectREFR* target = TacShotAt();
	bool player = ref == Player();
	int action = AnimAction(ref);
	const char* name = RefName(ref)[0] ? RefName(ref) : "The enemy";
	auto next = [&](int step) { g_act.step = step; g_act.stepAt = now; return false; };
	switch (g_act.step)
	{
	case 0:	// faces the target, weapon out
		if (!TacDrawn(ref) && now - g_act.pressAt > 700)
		{
			if (g_act.pressAt) TacUnholster(ref, false);	// one whose grenade went off in the hand counts as drawn already, and is not: down first
			g_act.pressAt = now;
			TacUnholster(ref);
		}
		if ((!TacDrawn(ref) || fabsf(TacApart(g_tacHeading, ref->rotZ)) > 0.1f) && now - g_act.stepAt < 2500) return false;
		g_act.pressAt = 0;
		return next(1);
	case 1:	// attacks, until the attack has begun
		if (action == 2 || action == 5 || action == 6 || g_act.launched) { g_act.firstAt = now; return next(2); }
		// A press while the attack plays starts it over, and it never gets to its shot. An idle or a flinch (10, 13) is waited for.
		if (action == 9) g_act.stepAt = now;	// reloading
		if (action == 10 || action == 13) { if (now - g_act.pressAt > 3000) g_act.pressAt = g_act.stepAt = now; }
		else if (action == -1 && now - g_act.pressAt > 150) { g_act.pressAt = now; TacPress(ref); }
		if (now - g_act.stepAt < 3500) return false;
		Log("tactics:   %08X's attack did not start (action %d, drawn %d); its points come back", ref->refID, action, TacDrawn(ref));
		if (player) { Combatant* c = g_turns.Current(); c->ap = (std::min)(c->maxAP, c->ap + g_act.cost); }
		else g_turns.Current()->ap = 0;
		return true;
	case 2:	// swings or fires
		if (g_act.held)
		{
			// Fallout 1's burst: kBurstSeconds from its first round (two seconds at most for that one to come).
			if (g_act.launched ? now - g_act.firstAt < kBurstSeconds * 1000 : now - g_act.stepAt < 2000) { TacPress(ref); return false; }
			TacTrigger(ref, false);
			g_act.held = false;
		}
		if (action >= 2 && action <= 6 && now - g_act.stepAt < 5000) return false;	// 5 and 6: a throw
		return next(3);
	default:	// what is still in the air comes down
		{
			DWORD flight = !target ? 0 : g_act.blast ? 6000 : (DWORD)(Distance2D(target, ref->posX, ref->posY) / 3) + 200;
			if (g_act.launched && (g_act.blast ? !g_act.blown : g_act.landed < g_act.hits) && now - g_act.stepAt < flight) return false;
		}
	}
	bool alive = target && Condition("GetDead", target) == 0;
	std::string whom = !target ? "" : target == Player() ? "you" : RefName(target)[0] ? RefName(target) : "the enemy";
	Log("tactics:   %d round(s), %d on target, %d did their damage%s", g_act.launched, g_act.hits, g_act.landed, g_act.blast ? g_act.blown ? ", and it blew up" : ", no explosion seen" : "");
	if (player && g_act.automatic) Log("tactics:   the trigger was pressed %d time(s), %d round(s) left", g_act.pressed, HudAmmo());
	if (alive && g_act.hits > 0 && g_act.landed == 0 && !g_act.blast)
	{
		// Rolled a hit, and the body the game drew did not get there (a ledge's edge, a fist a hand short): the dice are right.
		float resist = ActorValue(target, 18), damage = TacDamage(ref) * (g_act.automatic ? g_act.hits : 1) * (1 - (resist < 0 ? 0 : resist > 85 ? 85 : resist) / 100);
		Log("tactics:   dealt by hand: %.1f", damage);
		((bool (__thiscall*)(void*, float, float, void*))(*(void***)target)[0x338 / 4])(target, damage, 0, ref);	// Actor::DoDamage
	}
	else if (target && g_act.hits == 0 && !g_act.blast)
	{
		HudLog(player ? ("You miss " + whom + ".").c_str() : (std::string(name) + " misses " + whom + ".").c_str());
		HudFloat(target->refID, "Miss");
	}
	return true;
}

// ---- the turns ------------------------------------------------------------------------------------------------
static void TacEndTurn()
{
	Combatant* c = g_turns.Current();
	g_tacSpare[c->id] = c->ap;
	if (c->team == 0) g_spareAP = c->ap;	// the bar's armour class
	Log("tactics: %08X ends its turn with %.0f AP", c->id, c->ap);
	g_act = {};
	TacHalt();
	g_turns.EndTurn();
}

// Something this mode has no answer to: the rest of the fight is played as the turn mode plays it.
static void TacGiveUp(const char* why)
{
	Log("tactics: this fight goes on in the turn mode: %s", why);
	TacOver();
	SetClock(1);
	for (auto& r : g_refs) HoldFighter(r.second);
	g_currentId = 0;
	Sync();
}

// The game clock's rate in this turn. The more of them there are, the brisker: twenty raiders at the normal rate took over two minutes a round.
static float TacPace()
{
	int foes = 0;
	for (const Combatant& c : g_turns.All()) foes += c.team != 0 && c.alive;
	// A frag grenade lies seven seconds before it goes off: over them quickly, whoever threw it.
	if (g_act.kind == TacAct::Strike && g_act.blast && g_act.launched && !g_act.blown && g_act.step == 3 && GetTickCount() - g_act.stepAt > 700) return 4;
	if (g_turns.Current()->team == 0 || FightersTalk()) return 1;
	return (std::min)(4.0f, kEnemyTurnSpeed * (foes <= 3 ? 1 : (std::min)(3.0f, 1 + (foes - 3) * 0.2f)));
}

// One with empty hands takes the best weapon they carry (Actor::GetBestWeapon, any type), as the game's own fighters do:
// a raider whose rifle was shot out of the hands came with bare fists, a pistol in the pocket.
static void TacRearm(TESObjectREFR* ref)
{
	if (Weapon(ref)) return;
	UInt8* item = ((UInt8* (__thiscall*)(void*, int))(*(void***)ref)[G(0x3B8, 0x3BC) / 4])(ref, G(5, 6));
	TESForm* weapon = item ? *(TESForm**)(item + 8) : nullptr;
	if (!weapon) return;
	char line[32];
	sprintf(line, "equipitem %08X", weapon->refID);
	RunConsoleLine(line, ref);
	Log("tactics: %08X takes %08X from the pack", ref->refID, weapon->refID);
}

static void TacBeginTurn(Combatant* c)
{
	TESObjectREFR* ref = g_refs[c->id], *player = Player();
	g_currentId = c->id;
	g_act = {};
	TacHalt();
	if (c->team == 0)
	{
		g_quietRounds = g_roundAttacks == 0 && g_turns.Round() > 1 ? g_quietRounds + 1 : 0;
		g_roundAttacks = 0;
		if (g_quietRounds >= 3) { BreakOff("nobody has struck or come nearer for three rounds"); return; }
		if (g_turns.Round() - g_lastStrike > 10) { BreakOff("nobody has struck for ten rounds"); return; }
		g_spareAP = 0;
		g_pan[0] = g_pan[1] = g_look[0] = g_look[1] = 0;
	}
	g_tacSpare[c->id] = 0;
	g_seen.clear();
	g_tacPoint = -1;
	g_choices = 0;
	if (c->team != 0) TacRearm(ref);
	TacBuild(player, kTacBoard);
	TacMuster();
	for (size_t i = 0; i < g_men.size(); ++i) if (g_menIds[i] == player->refID && g_men[i].node < 0) { TacGiveUp("no navmesh where the player stands"); return; }
	if (c->team != 0) TacLookAt(ref);
	g_turnStarted = GetTickCount();
	g_nextAct = g_turnStarted + (c->team == 0 ? 0 : 300);
	Log("tactics: round %d, turn of %08X %s (%s), %.0f AP, health %.0f, at (%.0f %.0f %.0f)", g_turns.Round(), c->id, RefName(ref), c->team == 0 ? "player" : Enemy(ref) ? "enemy" : "friend", c->ap,
		ActorValue(ref, 16), ref->posX, ref->posY, ref->posZ);
	if (c->team == 0)	// for tests that drive the mouse
		for (const Combatant& e : g_turns.All())
			if (e.team != 0 && e.alive && Enemy(g_refs[e.id]))
			{
				TESObjectREFR* r = g_refs[e.id];
				float middle[3] = { r->posX, r->posY, r->posZ + TacTall(r) / 2 };
				POINT at = { 0, 0 };
				WorldToScreen(middle, &at);
				Log("tactics:   enemy %08X at screen %ld %ld, health %.0f, %.0f away, %d%% to hit", e.id, at.x, at.y, ActorValue(r, 16), Distance2D(r, player->posX, player->posY), TacChance(player, r, 0));
			}
}

static void TacChoose(TESObjectREFR* ref)	// the computer plays the one acting
{
	Combatant* c = g_turns.Current();
	int self = -1;
	for (size_t i = 0; i < g_menIds.size(); ++i) if (g_menIds[i] == c->id) self = (int)i;
	if (self < 0 || ++g_choices > 8 || !g_men[self].alive || (ref != Player() && Meek(ref))) { TacEndTurn(); return; }	// Meek: one who will not fight
	LARGE_INTEGER from, to, freq;
	QueryPerformanceCounter(&from);
	tac::Decision d = tac::Think(g_board, g_taken, g_men, self, TacRules(), [](const NavPoint& a, const NavPoint& b) { return TacSight(a, b, 116); });
	QueryPerformanceCounter(&to);
	QueryPerformanceFrequency(&freq);
	Log("tactics: %08X decides: %s (%.0f AP, %.1f ms, %d sights known)", c->id, d.kind == tac::Decision::Move ? "move" : d.kind == tac::Decision::Attack ? "attack" : "done", c->ap,
		(to.QuadPart - from.QuadPart) * 1000.0 / freq.QuadPart, (int)g_seen.size());
	bool done = d.kind == tac::Decision::Pass;
	if (d.kind == tac::Decision::Move)
		done = !TacGo(ref, d.node, 0);
	if (d.kind == tac::Decision::Attack) done = !TacStrike(ref, g_refs[g_menIds[d.target]], 0, nullptr, nullptr, 0);
	if (done) TacEndTurn();
}

static void TacStatus(Combatant* c)
{
	TESObjectREFR* player = Player();
	if (c->team != 0)
	{
		TESObjectREFR* who = g_refs[c->id];
		Status("Round %d - %s's turn%s", g_turns.Round(), RefName(who)[0] ? RefName(who) : "enemy", OffScreenSide(who));
	}
	else if (TacBusy()) Status("Your turn - %.0f AP left", floorf(c->ap));
	else if (g_pointedAt)
	{
		const char* name = RefName(g_pointedAt)[0] ? RefName(g_pointedAt) : "Enemy";
		bool gun = TacGun(Weapon(player));
		float seen = gun ? TacSeen(player, g_pointedAt) : 1;
		if (seen <= 0) Status(Fo1() ? "%s - aim blocked" : "%s - your aim is blocked", name);	// (Fallout 1's bar has a narrow screen: short lines, and the points are its lamps)
		else if (!TacChance(player, g_pointedAt, 0)) Status(Fo1() ? "%s - too far" : "%s - too far to throw", name);
		else Status(Fo1() ? "%s - %d%%, %.0f AP" : "%s - %d%% to hit, %.0f AP%s", name, TacChance(player, g_pointedAt, 0), AttackAP(player), seen > 0.9f ? "" : seen > 0.5f ? ", half cover" : ", behind cover");
	}
	else if (g_hoverNode >= 0 && g_reach[g_hoverNode] != INT_MAX && g_reach[g_hoverNode] <= c->ap)
	{
		if (Fo1()) Status("Walk here: %d AP", g_reach[g_hoverNode]);
		else Status("Your turn - %.0f AP left - walk here: %d", floorf(c->ap), g_reach[g_hoverNode]);
	}
	else if (Fo1()) Status(g_hoverNode >= 0 ? "Too far to walk" : "Your turn");
	else Status("Your turn - %.0f AP left%s", floorf(c->ap), g_hoverNode >= 0 ? " - too far to walk" : "");
}

static void TacPaint();	// the board's picture, below

static void TacTick()	// every tick of a fight, after the console lines and the player's trigger
{
	static DWORD menuSince = 0, idleAt = 0;	// idleAt: when nothing was being played last
	DWORD now = GetTickCount();
	if (MenuMode()) { if (!menuSince) menuSince = now; return; }	// the game stands still, and so do the clocks
	if (menuSince)
	{
		DWORD held = now - menuSince;
		menuSince = 0;
		g_act.stepAt += held; g_act.pressAt += held; g_act.firstAt += held;
		g_nextAct += held;
		idleAt += held;
	}
	Combatant* c = g_turns.Current();
	if (c->id != g_currentId)
	{
		TESObjectREFR* who = g_refs[c->id];
		bool behind = c->team != 0 && !StillNear(who);	// the player went through a door, or far away
		if (behind || (c->team != 0 && !TacDown(who) && Enemy(who) && Condition("IsInCombat", who) == 0))	// or a script has made its peace
		{
			Log("tactics: %08X %s", c->id, behind ? "is left behind" : "is not fighting any more");
			g_foes.erase(c->id);
			TacLetGo(g_refs[c->id]);
			g_turns.Kill(c->id);
			if (!g_turns.Active()) Sync();
			return;
		}
		TacBeginTurn(c);
		if (!TacFight()) return;
	}
	TESObjectREFR* ref = g_refs[c->id];
	int action = AnimAction(ref);
	if (action == 9 && g_lastAction != 9) g_turns.Spend(kReloadAP);	// a reload, asked for or not
	g_lastAction = action;
	TacStatus(c);
	TacPaint();
	SetClock(TacPace());
	if (!TacBusy())
		for (size_t i = 0; i < g_men.size(); ++i)	// a script moved someone: the board is laid, and everyone placed, again
		{
			TESObjectREFR* moved = g_refs.count(g_menIds[i]) ? g_refs[g_menIds[i]] : nullptr;
			if (!moved || (hypotf(moved->posX - g_men[i].at.x, moved->posY - g_men[i].at.y) < tac::kHex && fabsf(moved->posZ - g_men[i].at.z) < 60)) continue;
			Log("tactics: %08X is suddenly elsewhere, at (%.0f %.0f %.0f)", moved->refID, moved->posX, moved->posY, moved->posZ);
			g_seen.clear();
			TacBuild(Player(), kTacBoard);
			TacMuster();
			break;
		}
	if (!TacBusy()) idleAt = now;
	else if (now - idleAt > 30000)	// nothing here takes that long: whatever holds it up, the fight goes on
	{
		Log("tactics: %08X has been at it for half a minute (kind %d, step %d, action %d)", c->id, g_act.kind, g_act.step, action);
		if (c->team == 0) WalkStop();
		g_act = {};
		if (++g_tacStalls > 1) TacGiveUp("it stalled twice"); else TacEndTurn();
		return;
	}
	if (TacBusy())
	{
		if (!(g_act.kind == TacAct::Walk ? TacWalkStep(ref, now) : TacStrikeStep(ref, now))) return;
		g_act = {};
		TacHalt();
		g_seen.clear();
		TacMuster();
		g_nextAct = now + 300;	// CombatTick looks for the dead four times a second
		return;
	}
	if ((int)(now - g_nextAct) < 0) return;
	static bool spaceWas = false;
	bool space = GetForegroundWindow() == g_hwnd && (GetAsyncKeyState(VK_SPACE) & 0x8000), asked = (space && !spaceWas) || g_endTurnAsked;
	spaceWas = space;
	g_endTurnAsked = false;
	if (c->team == 0 && !g_tacAuto) { if (asked || c->ap < 1) TacEndTurn(); }
	else if (now - g_turnStarted < 8000 && Condition("GetKnockedState", ref) != 0) return;	// flat on the ground: up first
	else TacChoose(ref);
}

static void TacHold(TESObjectREFR* ref)
{
	if (ref == Player()) return;
	TacGuard guard;
	if (std::find(g_tacHeld.begin(), g_tacHeld.end(), ref) == g_tacHeld.end()) g_tacHeld.push_back(ref);
}
static void TacLetGo(TESObjectREFR* ref)
{
	TacGuard guard;
	g_tacHeld.erase(std::remove(g_tacHeld.begin(), g_tacHeld.end(), ref), g_tacHeld.end());
	if (g_tacWalk.who == ref) g_tacWalk.who = nullptr;
	if (g_tacTurner == ref) g_tacTurner = nullptr;
}
static void TacJoin(TESObjectREFR* ref)
{
	TacHold(ref);
	TacUnholster(ref);
	if (g_currentId) TacMuster();	// one who comes late, in somebody's turn: seen and in the way at once
}

// StartCombat has the roster and the order: from here the fight is this file's. Those who only stand by go about their business, as in the turn mode.
static bool TacBegin()
{
	TacBuild(Player(), kTacBoard);
	if (g_board.Find(TacAt(Player()), tac::kHex * 4) < 0)
	{
		TacGiveUp("no navmesh where the player stands");
		return true;
	}
	g_tacFight = true;
	g_tacStalls = g_lastStrike = 0;
	g_act = {};
	g_tacSpare.clear();
	g_shutHexes.clear();
	g_looked.clear();
	g_room.clear();
	g_steps.clear();
	WalkStop();
	for (auto& r : g_refs) if (r.second != Player()) TacJoin(r.second);
	Log("tactics: a fight of %d", (int)g_refs.size());
	return true;
}

static void TacOver()	// the fight is over, however it ended; no actor is touched (a load may have freed them)
{
	TacHalt();
	g_tacFight = false;
	{ TacGuard guard; g_tacHeld.clear(); }
	g_act = {};
	g_men.clear();
	g_menIds.clear();
	g_seen.clear();
	g_tiles.clear();
	g_hoverNode = -1;
	g_boardCell = nullptr;	// it may be another place: built again when asked for
	g_look[0] = g_look[1] = g_pan[0] = g_pan[1] = 0;
}

// ---- the player's orders ------------------------------------------------------------------------------------------
bool g_onInterface = false;
static int TacNodeAt(const float hit[3]) { return g_board.Find({ hit[0], hit[1], hit[2] }, tac::kHex * 0.7f); }

static void TacHover(const float hit[3])	// every frame in a fight
{
	int node = g_tacPoint >= 0 ? g_tacPoint : g_pointedAt || g_onInterface ? -1 : TacNodeAt(hit);
	if (node != g_hoverNode) { g_hoverNode = node; g_tilesStale = true; }
}

// The pointer pressed on the board or on someone in the player's turn. False: nothing of the fight's was there.
bool TacClick(const float hit[3])
{
	Combatant* c = g_turns.Current();
	TESObjectREFR* player = Player();
	if (c->team != 0 || c->id != g_currentId || TacBusy() || (int)(GetTickCount() - g_nextAct) < 0) return true;
	if (TESObjectREFR* target = EnemyAt(hit))
	{
		if (!TacGun(Weapon(player)))
		{
			// A fist or blade reaches the next hex: farther off, the click walks up first.
			int self = -1, foe = -1, beside = -1;
			for (size_t i = 0; i < g_menIds.size(); ++i) { if (g_menIds[i] == c->id) self = (int)i; if (g_menIds[i] == target->refID) foe = (int)i; }
			if (self < 0 || foe < 0) return true;
			int near_ = TacBeside(player, target);
			if (!near_ || (near_ == 1 && TacSeen(player, target) <= 0))
			{
				if (g_men[foe].node >= 0)
					for (int n : g_board.nodes[g_men[foe].node].next)
						if (n >= 0 && g_reach[n] != INT_MAX && (beside < 0 || g_reach[n] < g_reach[beside])) beside = n;
				if (beside >= 0 && g_reach[beside] + AttackAP(player) > c->ap) HudLog("Not enough action points to get there and strike.");
				else TacGo(player, beside, target->refID);
				return true;
			}
		}
		TacStrike(player, target, 0, nullptr, nullptr, 0);
		return true;
	}
	return false;
}
// A walk order, or a walk up to a thing to use it.
void TacWalkOrder(const float hit[3], TESObjectREFR* use)
{
	Combatant* c = g_turns.Current();
	if (c->team != 0 || c->id != g_currentId || TacBusy()) return;
	TESObjectREFR* player = Player();
	if (use && Distance2D(use, player->posX, player->posY) < 150) { ExploreUse(use); return; }
	int node = use ? -1 : TacNodeAt(hit);
	if (use)	// the hex nearest it that can be got to
		for (int n = 0; n < (int)g_board.nodes.size(); ++n)
			if (g_reach[n] != INT_MAX && fabsf(g_board.nodes[n].at.z - use->posZ) < 150 && Distance2D(use, g_board.nodes[n].at.x, g_board.nodes[n].at.y) < 150 && (node < 0 || g_reach[n] < g_reach[node])) node = n;
	if (node >= 0 && g_reach[node] == 0) return;	// where the player stands
	TacGo(player, node, 0, use);
}

// Exploring: the hex under the pointer is shown, and a walk order goes to its middle (hit is moved there).
void TacExplore(float hit[3], bool order)
{
	TESObjectREFR* player = Player();
	if (g_boardCell != player->parentCell || hypotf(player->posX - g_boardAt.x, player->posY - g_boardAt.y) > 700 || fabsf(player->posZ - g_boardAt.z) > 400) TacBuild(player, 34);
	int node = g_onInterface ? -1 : TacNodeAt(hit);
	if (node != g_hoverNode) { g_hoverNode = node; g_tilesStale = true; }
	if (order && node >= 0) memcpy(hit, &g_board.nodes[node].at, 12);
	TacPaint();
}

// ---- the picture: hexes on the floor, bars over heads, the view's middle -----------------------------------------------
// Triangles in the world, drawn into the world's picture by main.cpp (DrawRing). Two zones as in the new XCOM and
// Wasteland: green-blue, from where the points left still pay for an attack; amber, a walk and nothing more.
static void TacQuad(const NavPoint& a, const NavPoint& b, float width, DWORD colour)	// a line on the floor
{
	float dx = b.x - a.x, dy = b.y - a.y, length = hypotf(dx, dy);
	if (length < 1) return;
	float nx = -dy / length * width / 2, ny = dx / length * width / 2;
	FloorVertex v[4] = { { { a.x + nx, a.y + ny, a.z }, colour }, { { a.x - nx, a.y - ny, a.z }, colour }, { { b.x + nx, b.y + ny, b.z }, colour }, { { b.x - nx, b.y - ny, b.z }, colour } };
	for (int i : { 0, 1, 2, 2, 1, 3 }) g_tiles.push_back(v[i]);
}
static NavPoint TacCorner(const tac::Node& n, int corner, float size)	// corner k is between sides k - 1 and k
{
	float a = (corner * 60 - 30) * 3.14159265f / 180;
	NavPoint c = tac::Centre(n.hex), p = { c.x + cosf(a) * tac::kHex * 0.57735f * size, c.y + sinf(a) * tac::kHex * 0.57735f * size, n.at.z };
	g_board.Height(p.x, p.y, n.at.z, &p.z);
	p.z += n.up;
	return p;
}
static void TacHexFill(const tac::Node& n, float size, DWORD colour)
{
	NavPoint middle = tac::Centre(n.hex);
	middle.z = n.at.z + n.up;
	for (int k = 0; k < 6; ++k)
	{
		NavPoint a = TacCorner(n, k, size), b = TacCorner(n, k + 1, size);
		for (const NavPoint& p : { middle, a, b }) g_tiles.push_back({ { p.x, p.y, p.z }, colour });
	}
}
static void TacHexLine(const tac::Node& n, float size, float width, DWORD colour)
{
	for (int k = 0; k < 6; ++k) TacQuad(TacCorner(n, k, size), TacCorner(n, k + 1, size), width, colour);
}
// Shields on the sides of a hex something stands at that a bullet does not pass, turned to the viewer: knee high half cover, over the head full.
static void TacShields(tac::Node n)
{
	n.at.z += n.up;
	float yaw = IsoYaw() * 3.14159265f / 180, wx = cosf(yaw) * 13, wy = -sinf(yaw) * 13;
	for (int side = 0; side < 6; ++side)
	{
		float a = side * 60 * 3.14159265f / 180, ux = cosf(a), uy = sinf(a);
		auto wall = [&](float up) { return TacWall(Player()->parentCell, { n.at.x, n.at.y, n.at.z + up }, { n.at.x + ux * 72, n.at.y + uy * 72, n.at.z + up }, 0); };
		if (!wall(38)) continue;
		float top = wall(92) ? 74.0f : 40.0f, ex = n.at.x + ux * 30, ey = n.at.y + uy * 30;
		DWORD colour = D3DCOLOR_ARGB(170, 120, 215, 255);
		FloorVertex v[5] = { { { ex - wx, ey - wy, n.at.z + top }, colour }, { { ex + wx, ey + wy, n.at.z + top }, colour },
			{ { ex - wx, ey - wy, n.at.z + 18 }, colour }, { { ex + wx, ey + wy, n.at.z + 18 }, colour }, { { ex, ey, n.at.z + 4 }, colour } };
		for (int i : { 0, 1, 2, 2, 1, 3, 2, 3, 4 }) g_tiles.push_back(v[i]);
	}
}

// A number standing in the world, turned to the viewer, in seven strokes a digit as on a pocket calculator (the
// game's fonts are for the HUD): what a walk costs, on its hex as Fallout 1 had it, and the chance to hit, over a head.
static void TacNumber(const NavPoint& at, int number, bool percent, float tall, DWORD colour)
{
	static const UInt8 strokes[] = { 0x77, 0x24, 0x5D, 0x6D, 0x2E, 0x6B, 0x7B, 0x25, 0x7F, 0x6F };	// bits: top, left and right above, middle, left and right below, foot
	char digits[8];
	sprintf(digits, "%d", number);
	const float yaw = IsoYaw() * 3.14159265f / 180, wide = tall * 0.5f, pen = tall * 0.15f, step = wide + pen * 2.2f;
	const int n = (int)strlen(digits);
	float x = -(n * step + (percent ? wide + pen : 0) - pen * 1.2f) / 2;
	for (int pass = 0; pass < 2; ++pass)	// a dark edge first, to be read on any floor
	{
		const float edge = pass ? 0 : pen * 0.55f;
		const DWORD ink = pass ? colour : D3DCOLOR_ARGB(210, 0, 0, 0);
		auto box = [&](float x0, float y0, float x1, float y1, float slant = 0) {
			auto p = [&](float px, float py) { return FloorVertex{ { at.x + cosf(yaw) * px, at.y - sinf(yaw) * px, at.z + py }, ink }; };
			FloorVertex v[4] = { p(x0 - edge, y0 - edge), p(x1 + edge, y0 - edge), p(x0 - edge + slant, y1 + edge), p(x1 + edge + slant, y1 + edge) };
			for (int i : { 0, 1, 2, 2, 1, 3 }) g_tiles.push_back(v[i]);
		};
		float left = x;
		for (int i = 0; i < n; ++i, left += step)
		{
			const UInt8 on = strokes[digits[i] - '0'];
			const float r = left + wide, m = tall / 2, h = pen / 2;
			if (on & 0x01) box(left, tall - pen, r, tall);
			if (on & 0x02) box(left, m, left + pen, tall);
			if (on & 0x04) box(r - pen, m, r, tall);
			if (on & 0x08) box(left, m - h, r, m + h);
			if (on & 0x10) box(left, 0, left + pen, m);
			if (on & 0x20) box(r - pen, 0, r, m);
			if (on & 0x40) box(left, 0, r, pen);
		}
		if (!percent) continue;
		box(left, tall * 0.72f, left + pen * 1.4f, tall * 0.72f + pen * 1.4f);
		box(left + wide - pen * 0.6f, tall * 0.08f, left + wide + pen * 0.8f, tall * 0.08f + pen * 1.4f);
		box(left, 0, left + pen * 0.8f, tall, wide);
	}
}

static void TacPaint()
{
	static DWORD drawn = 0;
	DWORD now = GetTickCount();
	if (!g_tilesStale && now - drawn < 120) return;
	bool fight = TacFight();
	if (!g_tilesStale && !fight) return;
	drawn = now;
	g_tilesStale = false;
	g_tiles.clear();
	const int hover = g_hoverNode >= 0 && g_hoverNode < (int)g_board.nodes.size() ? g_hoverNode : -1;
	if (hover >= 0) TacGround(g_board.nodes[hover]);
	if (!fight)
	{
		if (hover >= 0) TacHexLine(g_board.nodes[hover], 0.92f, 4, D3DCOLOR_ARGB(170, 90, 230, 120));
		return;
	}
	Combatant* c = g_turns.Current();
	bool mine = c->team == 0 && c->id == g_currentId && !TacBusy();
	if (mine && g_reach.size() == g_board.nodes.size())
	{
		const float cost = AttackAP(Player());
		auto zone = [&](int n) { return n < 0 || g_reach[n] == INT_MAX || g_reach[n] > c->ap ? 0 : g_reach[n] + cost <= c->ap ? 2 : 1; };
		static const DWORD fill[] = { 0, D3DCOLOR_ARGB(34, 255, 190, 70), D3DCOLOR_ARGB(34, 70, 210, 235) }, line[] = { 0, D3DCOLOR_ARGB(190, 255, 190, 70), D3DCOLOR_ARGB(190, 70, 210, 235) };
		for (int n = 0; n < (int)g_board.nodes.size(); ++n)
		{
			int z = zone(n);
			if (!z) continue;
			TacHexFill(g_board.nodes[n], 0.93f, fill[z]);
			for (int side = 0; side < 6; ++side)
				if (zone(g_board.nodes[n].next[side]) < z) TacQuad(TacCorner(g_board.nodes[n], side, 1), TacCorner(g_board.nodes[n], side + 1, 1), 3, line[z]);
		}
		if (hover >= 0 && (!g_pointedAt || g_tacPoint >= 0))
		{
			bool can = zone(hover) != 0;
			DWORD colour = can ? D3DCOLOR_ARGB(230, 235, 255, 235) : D3DCOLOR_ARGB(200, 235, 70, 50);
			TacHexLine(g_board.nodes[hover], 0.9f, 4, colour);
			if (can)
			{
				NavPoint from = TacAt(Player());
				for (NavPoint p : TacWay(Player(), tac::Board::Path(hover, g_came)))
				{
					int on = g_board.Find(p);
					if (on >= 0) p.z += g_board.nodes[on].up;
					TacQuad(from, p, 5, D3DCOLOR_ARGB(150, 235, 255, 235));
					from = p;
				}
			}
			TacShields(g_board.nodes[hover]);
			if (can && g_reach[hover]) TacNumber({ g_board.nodes[hover].at.x, g_board.nodes[hover].at.y, g_board.nodes[hover].at.z + g_board.nodes[hover].up + 6 }, g_reach[hover], false, 26, colour);
		}
	}
	if (mine && g_pointedAt && g_tacPoint < 0 && !g_aimTarget && g_refs.count(g_pointedAt->refID))
	{
		int chance = TacChance(Player(), g_pointedAt, 0);
		TacNumber({ g_pointedAt->posX, g_pointedAt->posY, g_pointedAt->posZ + TacTall(g_pointedAt) + 34 }, chance, true, 26, chance >= 60 ? D3DCOLOR_ARGB(255, 120, 240, 140) : chance >= 30 ? D3DCOLOR_ARGB(255, 255, 205, 90) : D3DCOLOR_ARGB(255, 240, 90, 70));
	}
	for (size_t i = 0; i < g_men.size(); ++i)	// everyone's own hex; where they are now, a walker too
	{
		TESObjectREFR* ref = g_refs.count(g_menIds[i]) ? g_refs[g_menIds[i]] : nullptr;
		Combatant* m = ref ? g_turns.Find(g_menIds[i]) : nullptr;
		if (!m || !m->alive) continue;
		int n = g_board.Find(TacAt(ref), tac::kHex);
		if (n < 0) continue;
		TacGround(g_board.nodes[n]);
		bool acting = m == c;
		DWORD rgb = g_men[i].team ? 0x00E6412D : 0x0046DC5A;
		TacHexFill(g_board.nodes[n], 0.85f, rgb | (acting ? 0x46000000 : 0x23000000));
		TacHexLine(g_board.nodes[n], 0.85f, acting ? 5.0f : 3.0f, rgb | (ref == g_pointedAt || acting ? 0xF0000000 : 0x96000000));
	}
}
const std::vector<FloorVertex>& TacTiles()
{
	static const std::vector<FloorVertex> none;
	return g_tactics && g_iso && !MenuMode() ? g_tiles : none;
}

// A bar of health over each fighter in the picture.
int TacBars(TacBar* out, int most)
{
	if (!TacFight() || g_aimTarget) return 0;	// the aimed-shot panel is in front
	int n = 0;
	for (size_t i = 0; i < g_men.size() && n < most; ++i)
	{
		Combatant* c = g_turns.Find(g_menIds[i]);
		TESObjectREFR* ref = c && c->alive && g_refs.count(c->id) ? g_refs[c->id] : nullptr;
		if (!ref) continue;
		float top[3] = { ref->posX, ref->posY, ref->posZ + TacTall(ref) + 22 };
		float part = g_men[i].maxHealth > 0 ? ActorValue(ref, 16) / g_men[i].maxHealth : 0;
		if (!WorldToScreen(top, &out[n].at) || HudCovers((float)out[n].at.x, (float)out[n].at.y)) continue;	// (drawn after the bar: it lay on it)
		out[n].part = part < 0 ? 0 : part > 1 ? 1 : part;
		out[n].foe = g_men[i].team != 0;
		out[n++].acting = c == g_turns.Current();
	}
	return n;
}

void TacPan(float across, float upward)	// the walking keys, in a fight: they move the view (screen directions, each frame they are held)
{
	static DWORD last = 0;
	DWORD now = GetTickCount();
	float step = (std::min)(50UL, now - last) * 0.8f, yaw = IsoYaw() * 3.14159265f / 180;
	last = now;
	g_pan[0] += (across * cosf(yaw) + upward * sinf(yaw)) * step;
	g_pan[1] += (upward * cosf(yaw) - across * sinf(yaw)) * step;
	float out = hypotf(g_pan[0], g_pan[1]);
	if (out > 2500) { g_pan[0] *= 2500 / out; g_pan[1] *= 2500 / out; }
}
void TacFocus(float at[2])	// every frame: the view goes to whoever acts out of the picture, and glides back
{
	static DWORD last = 0;
	DWORD now = GetTickCount();
	float part = 1 - expf(-(int)(std::min)(100UL, now - last) * 0.007f);
	last = now;
	for (int i = 0; i < 2; ++i)
	{
		g_view[i] += (g_look[i] + g_pan[i] - g_view[i]) * part;
		if (fabsf(g_view[i]) < 0.5f && g_look[i] + g_pan[i] == 0) g_view[i] = 0;
		at[i] += g_view[i];
	}
}

// Tests without the mouse: "!tac ..." in the autoexec.
void TacDebug(const char* what)
{
	int q, r;
	UInt32 id;
	Combatant* c = g_turns.Current();
	bool mine = TacFight() && c->team == 0 && c->id == g_currentId && !TacBusy();
	if (!strcmp(what, "auto") || !strcmp(what, "manual")) g_tacAuto = what[0] == 'a';
	else if (!strcmp(what, "end")) g_endTurnAsked = true;
	else if ((sscanf(what, "go %d %d", &q, &r) == 2 || sscanf(what, "point %d %d", &q, &r) == 2) && mine)	// so many hexes from where the player stands
	{
		tac::Hex at = tac::At(Player()->posX, Player()->posY);
		NavPoint to = tac::Centre({ at.q + q, at.r + r });
		float hit[3] = { to.x, to.y, Player()->posZ };
		if (what[0] == 'g') TacWalkOrder(hit, nullptr); else g_tacPoint = TacNodeAt(hit);
	}
	else if (sscanf(what, "strike %x", &id) == 1 && mine && g_refs.count(id))
	{
		float hit[3] = { g_refs[id]->posX, g_refs[id]->posY, g_refs[id]->posZ };
		TacClick(hit);
	}
	else if (sscanf(what, "aim %x %d", &id, &q) == 2 && mine && g_refs.count(id))	// the aimed-shot panel's row
	{
		g_pointedAt = g_refs[id];
		CombatAimToggle();
		CombatAimChoose(q);
	}
	else if (!strcmp(what, "state"))
	{
		Log("tactics: %s, round %d, %s, board %d hexes, %d tile corners", g_tactics ? "on" : "off", g_turns.Round(), TacFight() ? c->team ? "their turn" : "the player's turn" : "no fight", (int)g_board.nodes.size(), (int)g_tiles.size());
		for (size_t i = 0; i < g_men.size() && TacFight(); ++i)
		{
			TESObjectREFR* ref = g_refs[g_menIds[i]];
			Log("tactics:   %08X %s side %d node %d at (%.0f %.0f %.0f) health %.0f/%.0f %s AP %.0f, attack %.0f AP for %.0f, skill %.0f, armour %.0f%s%s", g_menIds[i], RefName(ref), g_men[i].team, g_men[i].node, ref->posX, ref->posY, ref->posZ,
				ActorValue(ref, 16), g_men[i].maxHealth, g_men[i].melee ? "melee" : "gun", g_turns.Find(g_menIds[i])->ap, g_men[i].attackCost, g_men[i].damage, g_men[i].skill, g_men[i].armour, g_men[i].still ? ", still" : "", g_men[i].timid ? ", timid" : "");
		}
	}
	else Log("tactics: \"%s\" not done (%s)", what, mine ? "?" : "not the player's turn");
}
