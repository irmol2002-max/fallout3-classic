// Turn-based combat: the glue between TurnScheduler and the game.
//
// The game keeps doing the fighting (AI, aiming, animation, damage). This file only decides who
// is free to act: everyone in the fight is held with SetRestrained except the one whose turn it
// is, and that one loses action points for what it is seen doing.
#include "iso.h"
#include "turns.h"
#include "fose/GameExtraData.h"
#include "fose/GameMenus.h"
#include "fose/GameSettings.h"
#include "fose_common/SafeWrite.h"
#include <d3d9types.h>
#include <tuple>
#include <algorithm>
#include <cstdarg>
#include <set>
#include <map>
#include <string>

bool g_combatEnabled = true;
bool g_tactics = false;

// tactics_play.h, at the end of this file: the tactics mode's own fight, on this file's roster and turn order.
static bool TacBlown();		// something went off in this attack, and not by what was fired
static bool TacFight();		// one is running
static bool TacInstall();	// its hooks; false: not in this game
static bool TacBusy();		// someone is walking or striking in it
static bool TacBegin();	// false: not a fight for it, and it is the turn mode's
static void TacJoin(TESObjectREFR* ref);
static void TacLetGo(TESObjectREFR* ref);
static void TacOver();
static void TacTick();
static void TacLaunched(bool onTarget);
static bool TacStrike(TESObjectREFR* ref, TESObjectREFR* target, int penalty, const char* part, const char* bone, float extra);
static int TacChance(TESObjectREFR* shooter, TESObjectREFR* target, int penalty);
static float TacSeen(TESObjectREFR* shooter, TESObjectREFR* target);
static void TacHover(const float hit[3]);

float g_clockRate = 1;

namespace {

// The rules' numbers. These are the defaults; isometric.ini [Combat] can change them (CombatLoadRules).
float kUnitsPerAP = 70;		// about one metre of movement per action point
// An attack costs the weapon's own VATS cost divided by this, rounded, kept between 2 and 6
// (10mm pistol 17 -> 2, hunting rifle 25 -> 3, minigun 30 -> 3, a sledge 38 -> 4). No weapon (a creature): 3.
// Was 6.5 (4 for an assault rifle burst, one a turn on 7 AP): a pack of dogs won easily (user, 2026-12-17).
float kVatsPerAP = 9;
float kReloadAP = 2;
float kInventoryAP = 4;		// opening the inventory on your turn, once a turn (Fallout 1 and 2: 4)
float kBaseAP = 5, kAPPerAgility = 0.5f;	// action points a turn: base + Agility x this, rounded down
float kHitBase = 30, kHitPerSkill = 1.2f, kHitPerMetre = 1.5f;	// chance to hit, see HitChance
float kACPerAP = 1;		// armour class for each action point the player leaves unspent (Fallout 1: 1)
float kCoverPenalty = 40;	// tactics mode: off the chance for a target that is all but covered; half of it, half covered
float kEnemyTurnSpeed = 1;	// game clock rate during enemy turns (console "sgtm"); 1 = normal (the default, user 2026-12-17), 2 = Fallout 1's quicker turns
float g_spareAP = 0;		// AP the player left at the end of their last turn: armour until their next
// Switching to first person (F / F8) stops the fight, and returning starts a fresh one; keeping the player's
// remaining AP for the same living enemies in the same cell closes the free AP refill loophole (2026-12-24).
static bool g_savedCombatAP = false;
static float g_savedPlayerAP = 0, g_savedSpareAP = 0;
static TESObjectCELL* g_savedCombatCell = nullptr;
static std::set<UInt32> g_savedCombatFoes;
const DWORD kTurnTimeoutMs = 8000;	// longest an NPC turn may last
const DWORD kIdleMs = 2000;			// an NPC that neither moves nor acts for this long ends its turn
const DWORD kOffscreenIdleMs = 600, kOffscreenTimeoutMs = 3000;	// the same for one the player cannot see
const DWORD kFinishGraceMs = 800;	// time allowed for a started attack to finish after AP runs out
const DWORD kBurstMs = 700;			// an attack held this long (automatic fire) counts as another attack
const float kJoinRadius = 4000;		// actors in combat within this distance of the player take part
const float kClickRadius = 90;		// a click this close to an enemy's feet targets it

TurnScheduler g_turns;
std::map<unsigned, TESObjectREFR*> g_refs;	// combatant id (the actor's ref id) -> actor
std::map<unsigned, float> g_health;			// combatant id -> health when last looked at, for the hit log
std::map<std::pair<unsigned, int>, float> g_limbs;	// (combatant id, limb) -> its condition when last looked at
float g_lift = 0;							// and radians it is raised (a miss up close goes over the target)
float g_deflect = 0;						// radians the player's next shot is turned aside; 0 = on target
// Fallout 1's burst: an attack with an automatic weapon fires for kBurstSeconds, as many rounds as the
// weapon gets out in that time (an assault rifle about three), each rolled by itself, for the one
// attack's action points. The game fires one round for each tap of Attack, so Attack is tapped every
// tick until g_burstUntil. Enemies need none of this: their AI holds the trigger.
float kBurstSeconds = 0.7f;
static DWORD g_burstUntil = 0;		// the player's burst is being fired until then; 0 = no burst
static bool g_burstCharged = false;	// its action points have been taken
static int g_shotChance = 0;		// the chance each round of it is rolled with
static int g_burstRounds = 0;
TESObjectREFR* g_pointedAt = nullptr;		// the enemy under the pointer on the player's turn
struct PendingLine { std::string line; TESObjectREFR* ref; DWORD due; UInt32 id; };	// id: the ref's form id, to find it still there when the line runs
std::vector<PendingLine> g_pending;	// console lines for a coming tick
unsigned g_currentId = 0;	// whose turn the game side has been set up for; 0 = nobody
DWORD g_turnStarted = 0, g_spentAt = 0, g_lastActive = 0, g_attackStarted = 0;
// Restrained actors drop out of the game's combat state, so "is it still fighting" can only be
// asked of an enemy during its own turn. A fight ends when the enemies have all had a turn since
// the player's last one and none of them was fighting during it.
int g_enemyTurns = 0;
bool g_enemyEngaged = false;
float g_lastPos[2];
int g_lastAction = -1, g_turnAttacks = 0, g_turnBlows = 0;	// blows: melee hits on the player landed this turn
static bool g_playerStruck = false;	// the player attacked since their turn began
float g_turnMoved = 0;
bool g_wantAttack = false, g_attackHold = false;
static DWORD g_thingShotAt = 0;	// when a thing was fired at outside a fight (CombatShootThing)
std::string g_status;
std::vector<TESObjectREFR*> g_thawed;	// enemies given their AI back so the player's shots can hurt them

TESObjectREFR* Player() { return PlayerCharacter::GetSingleton(); }
void Queue(const char* line, TESObjectREFR* ref, DWORD delayMs = 0)
{
	PendingLine p = { line, ref, GetTickCount() + delayMs, ref ? ref->refID : 0 };
	g_pending.push_back(p);
}

// Holding an actor between turns. SetRestrained alone leaves an armed NPC swaying in its aim pose,
// so once it has come to a stop its AI is switched off as well, which freezes it like a Fallout 1/2
// sprite. The player is only restrained.
// Catch: bullets do no damage to an actor whose AI is off (27 well-aimed shots, health unchanged,
// 2026-11-17). So an enemy the player attacks gets its AI back (still restrained) until the player's
// turn ends; see g_thawed.
// shortcut: stray shots and explosions still do nothing to the other frozen enemies.
// Where an actor stands (its reference) and where its body is drawn (its scene bound's middle), at the
// start and end of its turn: Security Chief Hannon's body stood beside the player while his reference was
// 500 away, and he was seen to teleport (user, 2026-12-16). Which one jumps.
static void LogPlace(const char* when, TESObjectREFR* ref)
{
	UInt8* node = ref ? SceneNode(ref) : nullptr;
	float* bound = node ? *(float**)(node + 0x20) : nullptr;
	if (bound) Log("combat:   %08X %s at (%.0f %.0f %.0f), drawn at (%.0f %.0f %.0f) r %.0f, AI %d", ref->refID, when, ref->posX, ref->posY, ref->posZ,
		bound[0], bound[1], bound[2], bound[3], *((UInt8*)ref + G(0xB4, 0xBC)));
}

// Where each held actor was stopped. While it waits, the game walks its reference back toward its post with
// its body frozen: Security Chief Hannon's body stood beside the player while his reference went 300 off,
// the player's shots flew to that empty spot, and at his turn his body jumped there and he ran back (seen
// as teleporting, user 2026-12-16). Put back where its body stands (CombatTick).
struct NavPointLite { float x, y, z; };
static std::map<UInt32, NavPointLite> g_heldAt;

void Hold(TESObjectREFR* ref)
{
	if (ref != Player()) g_heldAt[ref->refID] = { ref->posX, ref->posY, ref->posZ };
	Queue("SetRestrained 1", ref);
	if (ref != Player()) Queue("SetActorsAI 0", ref, 700);
}

// engage: an enemy starting its turn is told to fight the player at once. A frozen actor has left
// the game's combat state; without this it first walks back toward its post, and one far-off raider
// was seen pacing the same 309 units out and back every turn without ever arriving.
void Release(TESObjectREFR* ref, bool engage = false)
{
	// Drop a freeze that has not happened yet, or it would land in the middle of the turn.
	for (size_t i = g_pending.size(); i-- > 0;)
		if (g_pending[i].ref == ref) g_pending.erase(g_pending.begin() + i);
	g_heldAt.erase(ref->refID);
	if (ref != Player()) Queue("SetActorsAI 1", ref);
	Queue("SetRestrained 0", ref);
	if (engage) Queue("StartCombat player", ref);
}

// Enemies fight with a calm combat style while the turn system runs them. The stock raider style is
// 75% dodge and 40% attack, which in turns looks like running in circles. This one (the Mysterious
// Stranger's, form 0005AF91 in Fallout3.esm) is 0% dodge, 0% strafe, 100% attack.
// shortcut: the actor's own style is not put back afterwards, and melee fighters get the same one.
void CalmStyle(TESObjectREFR* ref) { Queue("SetCombatStyle 0005AF91", ref); }

void Status(const char* fmt, ...)
{
	char buf[200];
	va_list args;
	va_start(args, fmt);
	vsnprintf(buf, sizeof(buf), fmt, args);
	va_end(args);
	g_status = buf;
}

float Distance2D(const TESObjectREFR* a, float x, float y)
{
	return sqrtf((a->posX - x) * (a->posX - x) + (a->posY - y) * (a->posY - y));
}

// A rolled miss: the shot is turned 7 to 11 degrees to one side (the return, radians). Up close that is
// a hand's width and "misses" killed radroaches, so there it also goes over the target (*lift, radians
// up: it clears the aim point by 65 units). Over and not further aside: in Butch's quarters shots turned
// wide went past the roach towards his mother (2026-11-24).
static float MissAngle(float distance, float* lift)
{
	float angle = 0.12f + 0.07f * (rand() % 100) / 100, clear = atan2f(65.0f, distance > 1 ? distance : 1);
	*lift = clear > angle ? (clear < 1.0f ? clear : 1.0f) : 0;
	return (rand() % 2 ? 1 : -1) * angle;
}

bool Fighting(TESObjectREFR* a) { return Condition("IsInCombat", a) != 0 && Condition("GetDead", a) == 0; }

// Whose side someone in the fight is on. Everyone but the player is in the turn order as team 1; this says
// which of them fight the player. Until 2026-11-24 all of them were taken for enemies and each was told
// "StartCombat player" at the start of its turn: Megaton turned on the player over two raiders.
// An enemy is one the game calls hostile to the player (Hostile, outline.cpp), or one that is fighting
// a friend of the player's: the radroaches biting Butch's mother are after her, not the player, and took
// their turns as "allies" (2026-11-24). An actor held between turns has no combat target, so an enemy
// once seen is remembered until the fight is over; a friend the player shoots becomes one when it turns.
// A person (not a creature) neutral to the player who fights a faction friend is in a war of its own: in
// Anchorage's end battle the Chinese are the player's "friends" by faction only so that they leave the player
// be, and the neutral Americans fighting them were made enemies and told to fight the player (2026-11-25).
// Anyone fighting the player's follower is still an enemy.
static bool AttacksFriend(TESObjectREFR* ref)	// its target is the player's follower, or (a creature's) ally or friend by faction (2, 3)
{
	TESObjectREFR* target = CombatTargetOf(ref);
	if (!target || target == Player() || target == ref) return false;
	if (Condition("GetPlayerTeammate", target) != 0) return true;
	return ref->baseForm && ref->baseForm->typeID == kForm_Creature && Condition("GetFactionRelation", target, Player()) >= 2;
}
static std::set<UInt32> g_foes;
// A fight in which nobody can get at anybody is broken off, as Fallout 1 let a fight end with no enemy
// in reach: three rounds without a blow from either side. The Taft Tunnel's last Enclave soldier paced a
// catwalk he could not shoot from, the player could not reach him, and Doctor Li, who had a door to open,
// got her seconds a turn at a time: round 89 and counting (2026-11-24).
// No new fight then begins (g_truce) until blood is drawn (the player loses health, or is attacked), the player attacks,
// or the player has gone 1500 units from where it broke off. "Until someone has a clear line" was tried
// first: in Murder Pass's scaffolds a line came and went, and the fight broke off and began again every
// four rounds.
static int g_roundAttacks = 0, g_quietRounds = 0;
// And six rounds in which nobody lost any health: shots "on target" by the roll that the world stops (an
// Enclave scientist a floor below, every shot into the edge between: 70 rounds, 2026-11-25).
// shortcut: in god mode the player's health never drops, so hits on the player do not count as harm.
static int g_harmlessRounds = 0;
static bool g_roundHarm = false;
static bool g_truce = false;
static float g_truceHealth = 0, g_trucePos[2] = { 0, 0 };
static bool g_loaded = false;	// a save was loaded since the last look for leftovers
static DWORD g_loadedAt = 0;	// when (a loading screen showed)
// Actors the game itself keeps with their AI switched off, outside any fight of the mod's: a set piece its
// script runs (Broken Steel's Liberty Prime: SetActorsAI 0 and 1 between his stomps and strikes). They take
// no turns and are never held: in turns he stood through 46 rounds without a shot while the turrets he is
// there to flatten killed the player (2026-11-25). Seen off for 2 s outside a fight; forgotten at a load.
static std::map<UInt32, int> g_offSeen;
static std::set<UInt32> g_scripted;
// Still where the player is: among the actors of the player's cell (or the cells loaded round it, outdoors)
// and within twice the distance at which one joins a fight.
static bool StillNear(TESObjectREFR* ref)
{
	for (TESObjectREFR* a : NearbyActors())
		if (a == ref) return Distance2D(a, Player()->posX, Player()->posY) < 2 * kJoinRadius;
	return false;
}
// No aggression and no confidence (actor values 0 and 1, both 0): it attacks nobody and runs from everybody.
static bool Meek(TESObjectREFR* ref) { return ActorValue(ref, 0) <= 0 && ActorValue(ref, 1) <= 0; }
static bool Enemy(TESObjectREFR* ref)
{
	TESObjectREFR* player = Player();
	if (ref == player) return false;
	if (g_foes.count(ref->refID)) return true;
	if (!Hostile(ref, player) && !AttacksFriend(ref)) return false;
	TESObjectREFR* target = CombatTargetOf(ref);
	// Hostile by its faction alone, and busy fighting one who is after the player: on the player's side
	// for now. Tom Holden fights the guards in the escape from Vault 101; his faction reads "enemy" to the
	// player, so he took turns as an enemy, and a click meant for a guard killed him (user, 2026-12-16).
	// Not remembered: should he turn on the player, the next look finds him.
	if (target && target != player && target != ref && Condition("GetShouldAttack", ref, player) == 0 && Hostile(target, player))
		return false;
	Log("combat: %08X is an enemy (should attack %d, faction relation %d, target %08X)", ref->refID,
		(int)Condition("GetShouldAttack", ref, player), (int)Condition("GetFactionRelation", ref, player), target ? target->refID : 0);
	g_foes.insert(ref->refID);
	return true;
}

// The weapon an actor has in hand, or null (fists, or a creature's own attack). Found the way FOSE's
// GetEquippedObject does it: the worn entry of the inventory that is a weapon.
TESObjectWEAP* Weapon(TESObjectREFR* actor)
{
	struct IsWeapon : FormMatcher { bool Matches(TESForm* form) const override { return form && form->IsWeapon(); } } weapon;
	ExtraContainerChanges* changes = (ExtraContainerChanges*)actor->extraDataList.GetByType(kExtraData_ContainerChanges);
	return changes ? (TESObjectWEAP*)changes->FindEquipped(weapon).pForm : nullptr;
}

float AttackAP(TESObjectREFR* actor)
{
	TESObjectWEAP* weapon = Weapon(actor);
	float ap = weapon && weapon->AP > 0 ? floorf(weapon->AP / kVatsPerAP + 0.5f) : 3;
	return ap < 2 ? 2 : ap > 6 ? 6 : ap;
}

// Chance in percent that a shot of the player's hits: base (30) + 1.2 x skill with the weapon, less
// 1.5 for every metre to the target, less an aimed shot's penalty, kept between 5 and 95. 0 for a weapon
// that does not shoot (the game's own melee hit decides there). First numbers, to be tuned in play.
int HitChance(TESObjectREFR* player, TESObjectREFR* target, int penalty = 0)
{
	TESObjectWEAP* weapon = Weapon(player);
	if (!weapon || weapon->eWeaponType <= TESObjectWEAP::kWeapType_TwoHandMelee) return 0;
	if (TacFight()) return (std::max)(1, TacChance(player, target, penalty));
	float metres = Distance2D(target, player->posX, player->posY) / kUnitsPerAP;
	float chance = kHitBase + kHitPerSkill * ActorValue(player, weapon->weaponSkill) - kHitPerMetre * metres - penalty;
	return (int)(chance < 5 ? 5 : chance > 95 ? 95 : chance);
}

// Whether the pointer is on an actor's body as drawn: inside the upright box from its feet to its top
// on screen. The top is twice the height of its bounding sphere's centre (scene node +0x20), which sits
// at about half height (58 for a person, so 116), kept between 100 and 600; the box is 0.45 of that wide.
// *depth = the feet's height on screen: of two bodies under the pointer the lower one is in front.
static bool PointerOnBody(TESObjectREFR* ref, long* depth)
{
	POINT cursor, feet, top;
	if (!GetCursorPos(&cursor) || !ScreenToClient(g_hwnd, &cursor)) return false;
	UInt8* node = SceneNode(ref);
	float* bound = node ? *(float**)(node + 0x20) : nullptr;
	float height = bound ? 2 * (bound[2] - ref->posZ) : 116;
	height = height < 100 ? 100 : height > 600 ? 600 : height;
	float low[3] = { ref->posX, ref->posY, ref->posZ }, high[3] = { ref->posX, ref->posY, ref->posZ + height };
	if (!WorldToScreen(low, &feet) || !WorldToScreen(high, &top)) return false;
	long half = (std::max)(8L, (long)((feet.y - top.y) * 0.225f));
	*depth = feet.y;
	if (cursor.y >= top.y && cursor.y <= feet.y + half / 2 && labs(cursor.x - feet.x) <= half) return true;
	// A body knocked down lies away from where it stood, and is clicked where it lies: inside its drawn
	// bound as the screen shows it. Security Chief Hannon, a leg crippled by a critical, lay 300 pixels from
	// his feet and no click reached him (user, 2026-12-16). Only then: standing, the box above is the body.
	if (!bound || bound[3] <= 5 || hypotf(bound[0] - ref->posX, bound[1] - ref->posY) < 40) return false;
	POINT centre, ends[3];
	float at[3] = { bound[0], bound[1], bound[2] };
	if (!WorldToScreen(at, &centre)) return false;
	float sum = 0;	// a parallel view puts a sphere of radius r at sqrt((|x|^2 + |y|^2 + |z|^2) / 2) pixels from the three axes' r
	for (int i = 0; i < 3; ++i)
	{
		float end[3] = { at[0], at[1], at[2] };
		end[i] += bound[3];
		if (!WorldToScreen(end, &ends[i])) return false;
		sum += (float)((ends[i].x - centre.x) * (ends[i].x - centre.x) + (ends[i].y - centre.y) * (ends[i].y - centre.y));
	}
	float radius = sqrtf(sum / 2) * 0.8f, dx = (float)(cursor.x - centre.x), dy = (float)(cursor.y - centre.y);
	*depth = centre.y;
	return dx * dx + dy * dy <= radius * radius;
}

// The living enemy the pointer is on: its body as drawn, or else the nearest one within click reach of
// the ground point under the pointer (the body alone was not enough for one half behind a counter, and
// until 2026-11-23 the ground point was the only test: pointing at a raider's chest missed him).
// Something solid stands between the player's gun and the target: Fallout 1's "Your aim is blocked."
// Without it a wall-hidden radroach showed 35% to hit and every shot went into the wall (the corridor
// outside Butch's quarters, 2026-11-24). The collision world's answer from muzzle height (83) to the
// target's middle; people and creatures in the line do not count, nor what the ray meets within 70 of
// the target (the floor under a radroach, the target's own shape).
static char g_blockedBy[96];	// for the log: what the last blocked aim met
static bool LineBlocked(TESObjectREFR* shooter, TESObjectREFR* target, float from[3], const float to[3])
{
	float dir[3] = { to[0] - from[0], to[1] - from[1], to[2] - from[2] };
	float length = sqrtf(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
	if (length < 100 || !shooter->parentCell) return false;
	for (int step = 0; step < 6; ++step)
	{
		RayHit hit;
		if (!RayCast(shooter->parentCell, from, to, &hit)) return false;
		float left = sqrtf((to[0] - hit.pos[0]) * (to[0] - hit.pos[0]) + (to[1] - hit.pos[1]) * (to[1] - hit.pos[1]) + (to[2] - hit.pos[2]) * (to[2] - hit.pos[2]));
		if (left < 70 || hit.ref == target) return false;
		UInt8 type = hit.ref && hit.ref->baseForm ? hit.ref->baseForm->typeID : 0;
		// Only what stops a bullet: statics, moving statics, glass, clutter, trees, props, terrain, ground
		// (Havok layers 1-4, 9, 10, 13, 17). The rest are zones: a door's detection box (34) read as a wall.
		bool solid = hit.layer <= 4 ? hit.layer >= 1 : hit.layer == 9 || hit.layer == 10 || hit.layer == 13 || hit.layer == 17;
		if (solid && hit.ref != shooter && type != kForm_NPC && type != kForm_Creature)
		{
			sprintf(g_blockedBy, "%08X %s type %02X layer %u, %.0f short of the target at (%.0f %.0f %.0f)", hit.ref ? hit.ref->refID : 0, hit.ref ? RefName(hit.ref) : "",
				type, hit.layer, left, hit.pos[0], hit.pos[1], hit.pos[2]);
			return true;
		}
		for (int i = 0; i < 3; ++i) from[i] = hit.pos[i] + dir[i] / length * 8;	// past a body in the line
	}
	return false;
}
// The line to the target's middle; and when that is covered, the line to its head: Enclave soldiers on
// the Taft Tunnel's catwalks shot down at the player, who was refused every shot because the catwalk's
// edge covered them to the waist (2026-11-24). *head = the bone to aim at when only the head shows.
static bool AimBlocked(TESObjectREFR* shooter, TESObjectREFR* target, const char** head = nullptr)
{
	if (TacFight()) { if (head) *head = nullptr; return TacSeen(shooter, target) <= 0; }
	UInt8* node = SceneNode(target);
	float* bound = node ? *(float**)(node + 0x20) : nullptr;
	float from[3] = { shooter->posX, shooter->posY, shooter->posZ + 83 };
	float to[3] = { target->posX, target->posY, bound && bound[3] > 5 ? bound[2] : target->posZ + 60 };
	if (head) *head = nullptr;
	if (!LineBlocked(shooter, target, from, to)) return false;
	UInt8* bone = node ? FindBone(node, "Bip01 Head") : nullptr;
	if (!bone) return true;
	char middle[sizeof g_blockedBy];
	strcpy(middle, g_blockedBy);
	float again[3] = { shooter->posX, shooter->posY, shooter->posZ + 83 };
	if (LineBlocked(shooter, target, again, (float*)(bone + 0x8C))) { strcpy(g_blockedBy, middle); return true; }
	if (head) *head = "Bip01 Head";
	return false;
}

TESObjectREFR* EnemyAt(const float hit[3])
{
	TESObjectREFR* target = nullptr, *body = nullptr;
	float best = kClickRadius;
	long front = LONG_MIN;
	for (const Combatant& e : g_turns.All())
	{
		if (e.team == 0 || !e.alive) continue;
		TESObjectREFR* ref = g_refs[e.id];
		long depth;
		bool onBody = PointerOnBody(ref, &depth) && depth > front;
		float d = Distance2D(ref, hit[0], hit[1]);
		// Or from its drawn middle (a body knocked down lies away from its feet: PointerOnBody).
		UInt8* node = SceneNode(ref);
		float* bound = node ? *(float**)(node + 0x20) : nullptr;
		if (bound && bound[3] > 5) d = (std::min)(d, hypotf(bound[0] - hit[0], bound[1] - hit[1]));
		// Those fighting on the player's side take turns as everyone does but are not clicked as targets:
		// a click meant for a raider behind Dogmeat would be an attack on Dogmeat. Asked only for a candidate (two condition calls).
		if ((!onBody && d >= best) || !Enemy(ref)) continue;
		if (onBody) { front = depth; body = ref; }
		if (d < best) { best = d; target = ref; }
	}
	return body ? body : target;
}

// ---- aimed shots (Fallout 1's called shots) --------------------------------------------------
// Right-click an enemy on your turn: a panel lists its body parts with the chance to hit each, and a
// click on one fires at it for one action point more than a plain attack. The shot is steered at the
// part's bone (CombatAimPoint), so where it lands and what that does (more damage to the head, a
// crippled limb) is the game's own locational damage, as in VATS. The penalties are Fallout 1 and 2's;
// Fallout 3 has no eyes or groin to aim at. type = the part's slot in the body part data.
// The last is what they hold, as in V.A.T.S. (CheerfulOptimist's idea): a hit there wears the weapon down, a broken one is
// dropped, and a grenade or a mine goes off in the hand (all of it the game's own Actor::DamageEquipment).
const int kWeaponPart = 14;
struct AimPart { const char* name; int type; int penalty; };
const AimPart kAimParts[] = {
	{ "torso", 0, 0 }, { "head", 1, 40 }, { "left arm", 3, 30 }, { "right arm", 5, 30 }, { "left leg", 7, 20 }, { "right leg", 10, 20 },
	{ "weapon", kWeaponPart, 40 },
};
const float kAimedAP = 1;
TESObjectREFR* g_aimTarget = nullptr;	// the panel is open for this enemy; null = closed
std::vector<int> g_aimRows;				// the panel's rows: kAimParts indexes of the parts the target has
std::string g_aimNode;					// the bone the player's current attack is steered at; "" = the body
TESObjectWEAP* g_aimWeapon = nullptr;	// the weapon the player's current attack is aimed at
float g_aimWeaponLeft = 100;			// its condition when last looked at, in percent

// An actor's body part data (BPTD): virtual 96 of its base form (0x0054E910 for creatures, which keep
// it at +0x144; 0x0054A9B0 for NPCs, which share the game's default one; found through the vtables).
UInt8* BodyPartData(TESObjectREFR* actor)
{
	TESForm* base = actor ? actor->baseForm : nullptr;
	if (!base || (base->typeID != kForm_NPC && base->typeID != kForm_Creature)) return nullptr;
	typedef UInt8* (__thiscall* Get_t)(TESForm*);
	UInt8* data = ((Get_t)(*(void***)base)[96])(base);
	return data && !IsBadReadPtr(data, 0x74) ? data : nullptr;
}

// A body part's strings. The data holds its 15 parts by type at +0x34 (null where the body has none).
// A part starts with a vtable, then strings of 8 bytes (pointer, lengths): +0x04 its node, +0x0C the
// node VATS aims at, +0x1C its name ("Head", "Left Arm"). Read from memory 2026-11-18 (a raider, the
// default body: Bip01 Head, Bip01 L Forearm, Bip01 L Calf, ...).
const char* PartString(TESObjectREFR* actor, int type, int offset)
{
	UInt8* data = BodyPartData(actor);
	UInt8* part = data ? ((UInt8**)(data + 0x34))[type] : nullptr;
	if (!part || IsBadReadPtr(part, 0x24)) return nullptr;
	const char* text = *(const char**)(part + offset);
	return text && !IsBadStringPtrA(text, 64) && text[0] ? text : nullptr;
}

// The bone a shot at a body part is steered at: the one VATS uses, else the part's own node.
const char* PartNode(TESObjectREFR* actor, int type)
{
	if (type == kWeaponPart)	// as V.A.T.S.: not one built into the body (a robot's). Only in the hex mode, where TacHitWay makes the wear count
	{
		TESObjectWEAP* weapon = Weapon(actor);
		return TacFight() && weapon && !(((UInt8*)weapon)[0x100] & TESObjectWEAP::eFlag_EmbeddedWeapon) ? "Weapon" : nullptr;
	}
	const char* vats = PartString(actor, type, 0x0C);
	return vats ? vats : PartString(actor, type, 0x04);
}

static std::string PartName(TESObjectREFR* actor, const AimPart& part)	// the game's name for it
{
	if (part.type == kWeaponPart) return CombatWeaponName(actor);
	const char* own = PartString(actor, part.type, 0x1C);
	return own ? own : part.name;
}

static double GameSetting(const char* name, double otherwise)
{
	Setting* setting = nullptr;
	double value;
	GameSettingCollection* all = GameSettingCollection::GetSingleton();
	return all && all->GetGameSetting((char*)name, &setting) && setting && setting->Get(value) ? value : otherwise;
}

// The roll for a shot. A miss turns the projectile aside (MissAngle; main.cpp reads it).
static bool RollShot(TESObjectREFR* shooter, TESObjectREFR* target, int chance)	// true: a miss
{
	g_shotChance = chance;
	bool miss = chance > 0 && rand() % 100 >= chance;
	g_lift = 0;
	g_deflect = miss ? MissAngle(Distance2D(target, shooter->posX, shooter->posY), &g_lift) : 0;
	return miss;
}

// The player attacks: turns to the target, rolls the shot and presses Attack on the next tick.
// part = the body part aimed at (null for a plain attack), node = its bone.
void Attack(TESObjectREFR* target, int chance, const char* part, const char* node)
{
	TESObjectREFR* player = Player();
	player->rotZ = atan2f(target->posX - player->posX, target->posY - player->posY);
	player->rotX = 0;
	g_playerTarget = target;
	g_playerStruck = true;
	g_aimNode = node ? node : "";
	g_wantAttack = true;
	bool actor = target->baseForm && (target->baseForm->typeID == kForm_NPC || target->baseForm->typeID == kForm_Creature);
	if (actor && std::find(g_thawed.begin(), g_thawed.end(), target) == g_thawed.end())
	{
		Queue("SetActorsAI 1", target);
		g_thawed.push_back(target);
	}
	bool miss = RollShot(player, target, chance);
	Log("combat: player attacks %08X%s%s (bone %s), chance %d, %s", target->refID, part ? " in the " : "", part ? part : "",
		node ? node : "-", chance, miss ? "miss" : "on target");
	std::string name = RefName(target)[0] ? RefName(target) : "the enemy";
	std::string line = part ? (miss ? "You miss " : "You aim at ") + name + "'s " + part + "."
		: (miss ? "You miss " : "You attack ") + name + ".";
	HudLog(line.c_str());
}

Combatant MakeCombatant(TESObjectREFR* a, int team)
{
	// Fallout 1/2 rules: sequence = 2 x Perception, action points = 5 + Agility / 2.
	Combatant c = { a->refID, team, (int)(2 * ActorValue(a, 6)), floorf(kBaseAP + ActorValue(a, 10) * kAPPerAgility), 0, true };
	return c;
}

// The game clock's rate: faster through enemy turns, as Fallout 1's combat speed setting.
void SetClock(float rate)
{
	if (rate == g_clockRate) return;
	g_clockRate = rate;
	char line[32];
	sprintf(line, "sgtm %.2f", rate);
	RunConsoleLine(line);
	Log("combat: game clock x%.2f", rate);
}

// Whether the actor's feet are inside the game window (the player can watch its turn).
static bool OnScreen(TESObjectREFR* ref)
{
	float feet[3] = { ref->posX, ref->posY, ref->posZ };
	POINT at;
	RECT client;
	return WorldToScreen(feet, &at) && GetClientRect(g_hwnd, &client) && at.x >= 0 && at.y >= 0 && at.x < client.right && at.y < client.bottom;
}

// Where an actor outside the window is, for the status line ("" while it is in view): a fight takes in
// actors 4000 off, far past the screen's edges, and it was not always plain what the player was fighting
// (user, 2026-12-17).
static const char* OffScreenSide(TESObjectREFR* ref)
{
	float feet[3] = { ref->posX, ref->posY, ref->posZ };
	POINT at;
	RECT client;
	if (!WorldToScreen(feet, &at) || !GetClientRect(g_hwnd, &client)) return "";
	const char* v = at.y < 0 ? "top" : at.y >= client.bottom ? "bottom" : "";
	const char* h = at.x < 0 ? "left" : at.x >= client.right ? "right" : "";
	if (!*v && !*h) return "";
	static char text[40];
	sprintf(text, " - off screen, %s%s%s", v, *v && *h ? " " : "", h);
	return text;
}

void Sync();
static void BreakOff(const char* why)	// ends a fight in which nobody can get at anybody (see g_truce)
{
	Log("combat: %s; the fight is broken off", why);
	HudLog("Nobody can get at anybody. The fight breaks off.");
	g_quietRounds = g_harmlessRounds = 0;
	g_truce = true;
	g_truceHealth = ActorValue(Player(), 16);
	g_trucePos[0] = Player()->posX; g_trucePos[1] = Player()->posY;
	for (const Combatant& e : g_turns.All())
		if (e.team != 0 && e.alive) g_turns.Kill(e.id);
	Sync();
}

// Sets the game up for whoever the scheduler now says is acting, and holds whoever acted before.
void Sync()
{
	if (!g_turns.Active())
	{
		// Fight over: let everyone go.
		for (auto& r : g_refs) if (LookupFormByID(r.first) == r.second) Release(r.second);	// not one the game has removed (its memory is freed)
		TacOver();
		Log("combat: over after round %d", g_turns.Round());
		HudLog("Combat is over.");
		SetClock(1);
		g_turns.End();
		g_refs.clear();
		g_foes.clear();
		g_thawed.clear();
		g_currentId = 0;
		g_playerTarget = nullptr;
		Status("");
		return;
	}
	Combatant* c = g_turns.Current();
	if (c->id == g_currentId) return;
	if (c->team == 0)
	{
		if (g_enemyTurns > 0 && !g_enemyEngaged)
		{
			Log("combat: no enemy fought during its turn; they have lost the player");
			for (const Combatant& e : g_turns.All())
				if (e.team != 0 && e.alive) g_turns.Kill(e.id);
			Sync();	// now inactive: releases everyone
			return;
		}
		g_quietRounds = g_roundAttacks == 0 && g_enemyTurns > 0 ? g_quietRounds + 1 : 0;
		g_harmlessRounds = g_roundHarm ? 0 : g_harmlessRounds + 1;
		g_roundAttacks = 0;
		g_roundHarm = false;
		if (g_quietRounds >= 3 || g_harmlessRounds >= 6)
		{
			BreakOff(g_quietRounds >= 3 ? "nobody has struck for three rounds" : "nobody has been hurt for six rounds");
			return;
		}
		g_playerStruck = false;
		g_enemyTurns = 0;
		g_enemyEngaged = false;
		g_spareAP = 0;	// the player's own turn: the unspent points are spent on it now
	}
	else
		++g_enemyTurns;
	if (Combatant* before = g_turns.Find(g_currentId))
	{
		if (before->team == 0)
		{
			// The player's turn is over: freeze the enemies that were woken to be shot at.
			for (TESObjectREFR* t : g_thawed) Queue("SetActorsAI 0", t, 700);
			g_thawed.clear();
		}
		if (before->alive)
		{
			Hold(g_refs[before->id]);
			Log("combat:   %08X moved %.0f units and attacked %d time(s)", before->id, g_turnMoved, g_turnAttacks);
			LogPlace("ends", g_refs[before->id]);
		}
	}
	g_currentId = c->id;
	TESObjectREFR* ref = g_refs[c->id];
	bool enemy = c->team != 0 && Enemy(ref);
	Release(ref, enemy);
	if (c->team != 0 && !enemy)
	{
		// One on the player's side is sent at the nearest enemy that is its own enemy too, for the reason
		// Release gives; one with no such enemy is left to itself.
		TESObjectREFR* nearest = nullptr;
		for (const Combatant& e : g_turns.All())
			if (e.team != 0 && e.alive && Enemy(g_refs[e.id]) && Hostile(ref, g_refs[e.id]) && (!nearest || Distance2D(g_refs[e.id], ref->posX, ref->posY) < Distance2D(nearest, ref->posX, ref->posY)))
				nearest = g_refs[e.id];
		char line[32];
		sprintf(line, "StartCombat %08X", nearest ? nearest->refID : 0);
		if (nearest) Queue(line, ref);
	}
	SetClock(c->team == 0 ? 1 : kEnemyTurnSpeed);
	g_turnMoved = 0;
	g_turnAttacks = g_turnBlows = 0;
	g_turnStarted = g_lastActive = GetTickCount();
	g_spentAt = 0;
	g_lastPos[0] = ref->posX;
	g_lastPos[1] = ref->posY;
	g_lastAction = AnimAction(ref);
	Log("combat: round %d, turn of %08X (%s), %.0f AP", g_turns.Round(), c->id, c->team == 0 ? "player" : enemy ? "enemy" : "ally", c->ap);
	if (c->team != 0) LogPlace("starts", ref);
	if (c->team == 0) Log("combat:   player hp %.0f", ActorValue(ref, 16));
	if (c->team == 0)	// for tests that drive the mouse: where each enemy's feet are on screen
		for (const Combatant& e : g_turns.All())
			if (e.team != 0 && e.alive && Enemy(g_refs[e.id]))
			{
				TESObjectREFR* r = g_refs[e.id];
				float feet[3] = { r->posX, r->posY, r->posZ };
				POINT at;
				UInt8* node = SceneNode(r);
				float* bound = node ? *(float**)(node + 0x20) : nullptr;
				POINT middle = { 0, 0 };
				if (bound) WorldToScreen(bound, &middle);
				if (WorldToScreen(feet, &at)) Log("combat:   enemy %08X at screen %ld %ld (drawn middle %ld %ld), hp %.0f", e.id, at.x, at.y, middle.x, middle.y, ActorValue(r, 16));
			}
}

// Who belongs in the fight. Until 2026-11-24 it was everyone in combat within kJoinRadius: Officer
// O'Brian, shooting radroaches in the atrium a floor away, was in the fight at the Overseer's, was told
// to come for the player on his turns, and the fight went on for twenty rounds after the guards in the
// room were dead. Now: whoever is after the player, whoever attacks a friend of the player's near by
// and in the open (within 700 with no wall between: rooms away, or behind a wall, it put the player in
// turns in a corridor with nothing to do in them, and once in the middle of Butch's plea), and then
// whoever is after someone in the fight or is the one someone in it is after.
static bool After(TESObjectREFR* a)	// a's target is the player or is in the fight
{
	TESObjectREFR* target = CombatTargetOf(a);
	return target && (target == Player() || g_refs.count(target->refID));
}

static void HoldFighter(TESObjectREFR* ref)	// the turn mode's hold: until its turn
{
	if (ref != Player()) CalmStyle(ref);
	Hold(ref);
}

void StartCombat(bool playerFighting)
{
	std::vector<Combatant> list;
	TESObjectREFR* player = Player();
	g_refs.clear();
	std::vector<TESObjectREFR*> around;
	for (TESObjectREFR* a : NearbyActors())
		if (Distance2D(a, player->posX, player->posY) < kJoinRadius && Fighting(a) && (!Meek(a) || g_foes.count(a->refID)) && !g_scripted.count(a->refID)) around.push_back(a);	// one running away starts no fight, unless the player went for it
	for (TESObjectREFR* a : around)
		// Or one the player went for (CombatProvoke): Desmond, a friend by faction, took "StartCombat player" and
		// went on fighting the lab's robots, and no fight began (2026-11-26).
		if (CombatTargetOf(a) == player || g_foes.count(a->refID) || (Distance2D(a, player->posX, player->posY) < 700 && AttacksFriend(a) && !AimBlocked(player, a))) g_refs[a->refID] = a;
	// The player is in combat and nobody has the player as target this instant: the hostile ones near by.
	if (g_refs.empty() && playerFighting)
		for (TESObjectREFR* a : around)
			if (Distance2D(a, player->posX, player->posY) < 1500 && Hostile(a, player)) g_refs[a->refID] = a;
	if (g_refs.empty()) return;	// before the truce's look: with nobody about, "on again" was logged four times a second (2026-11-25)
	if (g_truce)	// broken off: begun again only by blood, the player's attack (CombatAttackOutside) or distance
	{
		bool hurt = ActorValue(player, 16) < g_truceHealth - 0.5f;
		// or swung at, harm or no harm (god mode, armour): a Brute stood swinging at the player in Murder Pass
		for (auto& r : g_refs) hurt = hurt || (AnimAction(r.second) == 2 && CombatTargetOf(r.second) == player);
		bool away = Distance2D(player, g_trucePos[0], g_trucePos[1]) > 1500;
		g_truceHealth = (std::max)(g_truceHealth, ActorValue(player, 16));	// healing does not count against later hurts
		if (!hurt && !away) { g_refs.clear(); return; }
		Log("combat: the broken-off fight is on again (%s)", hurt ? "the player was hurt" : "the player went elsewhere");
	}
	g_truce = false;
	g_quietRounds = g_roundAttacks = g_harmlessRounds = 0;
	for (int pass = 0; pass < 4; ++pass)	// the rest, a few links out
	{
		std::set<TESObjectREFR*> wanted;
		for (auto& r : g_refs) wanted.insert(CombatTargetOf(r.second));
		for (TESObjectREFR* a : around)
			if (!g_refs.count(a->refID) && (After(a) || wanted.count(a))) g_refs[a->refID] = a;
	}
	// Friends still in their own fight after the last enemy fell are not a fight of the player's.
	bool anyEnemy = false;
	std::map<std::string, int> named;	// the enemies by name, for the opening line
	for (auto& r : g_refs)	// every one is asked, while it still has its target
	{
		bool enemy = Enemy(r.second);
		anyEnemy = enemy || anyEnemy;
		if (enemy && RefName(r.second)[0]) ++named[RefName(r.second)];
		list.push_back(MakeCombatant(r.second, 1));
	}
	if (!anyEnemy) { g_refs.clear(); return; }
	list.push_back(MakeCombatant(player, 0));
	g_refs[player->refID] = player;
	for (auto& r : g_refs)
	{
		if (g_tactics) break;	// TacBegin
		HoldFighter(r.second);
	}
	g_turns.Begin(list);
	if (g_savedCombatAP)
	{
		bool sameFight = player->parentCell == g_savedCombatCell;
		if (sameFight)
		{
			sameFight = false;
			for (const auto& r : g_refs)
				if (g_savedCombatFoes.count(r.first)) { sameFight = true; break; }
		}
		if (sameFight)
		{
			if (Combatant* p = g_turns.Find(player->refID))
				p->ap = (std::min)(p->maxAP, g_savedPlayerAP);
			g_spareAP = g_savedSpareAP;
			Log("combat: resumed same fight; player AP kept at %.0f", g_savedPlayerAP);
		}
		g_savedCombatAP = false;
		g_savedCombatFoes.clear();
		g_savedCombatCell = nullptr;
	}
	g_currentId = 0;
	g_enemyTurns = 0;
	g_enemyEngaged = false;
	Log("combat: started with %d other(s)", (int)list.size() - 1);
	std::string begins = "Combat begins";	// "Combat begins: Raider (2), Vicious Dog."
	for (auto& n : named)
		begins += (begins.size() == 13 ? ": " : ", ") + n.first + (n.second > 1 ? " (" + std::to_string(n.second) + ")" : "");
	HudLog((begins + ".").c_str());
	g_health.clear();
	g_limbs.clear();
	if (!g_tactics || !TacBegin()) Sync();
}

void FinishTurn()
{
	if (Combatant* c = g_turns.Current())
		if (c->team == 0) g_spareAP = c->ap;
	g_turns.EndTurn();
	Sync();
}

bool g_endTurnAsked = false;	// the bar's End Turn button was clicked

}

// The living enemies outside the window, for the arrows at its edges (main.cpp): where their middles
// fall in window pixels (outside it), and whether it is that one's turn.
int CombatFoesOffScreen(POINT* at, bool* acting, int most)
{
	RECT client;
	if (!g_turns.Active() || !GetClientRect(g_hwnd, &client)) return 0;
	Combatant* now = g_turns.Current();
	int n = 0;
	for (auto& r : g_refs)
	{
		Combatant* c = g_turns.Find(r.first);
		if (n == most || !c || !c->alive || !g_foes.count(r.first)) continue;
		float middle[3] = { r.second->posX, r.second->posY, r.second->posZ + 60 };
		POINT p;
		if (!WorldToScreen(middle, &p) || (p.x >= 0 && p.y >= 0 && p.x < client.right && p.y < client.bottom)) continue;
		at[n] = p;
		acting[n++] = c == now;
	}
	return n;
}


bool CombatState(float* ap, float* maxAP, bool* playersTurn)
{
	if (!g_turns.Active()) return false;
	Combatant* c = g_turns.Current();
	*playersTurn = c->team == 0;
	if (Combatant* player = g_turns.Find(Player()->refID))
	{
		*ap = player->ap;
		*maxAP = player->maxAP;
	}
	return true;
}

void CombatEndTurn() { g_endTurnAsked = true; }

void CombatLoadRules(const char* iniPath)
{
	struct { const char* key; float* value; } rules[] = {
		{ "UnitsPerAP", &kUnitsPerAP }, { "VatsCostPerAP", &kVatsPerAP }, { "ReloadAP", &kReloadAP },
		{ "InventoryAP", &kInventoryAP }, { "BaseAP", &kBaseAP }, { "APPerAgility", &kAPPerAgility },
		{ "HitBase", &kHitBase }, { "HitPerSkill", &kHitPerSkill }, { "HitPerMetre", &kHitPerMetre },
		{ "ACPerAP", &kACPerAP }, { "CoverPenalty", &kCoverPenalty }, { "EnemyTurnSpeed", &kEnemyTurnSpeed }, { "BurstSeconds", &kBurstSeconds },
	};
	for (auto& rule : rules)
	{
		char text[32] = "";
		GetPrivateProfileStringA("Combat", rule.key, "", text, sizeof(text), iniPath);
		if (text[0] && atof(text) > 0) *rule.value = (float)atof(text);	// zero or junk keeps the default (several are divisors)
	}
}

TESForm* CombatWeapon(TESObjectREFR* actor) { return Weapon(actor); }

std::string CombatWeaponName(TESObjectREFR* actor)
{
	TESObjectWEAP* weapon = Weapon(actor);
	return weapon && weapon->fullName.name.m_data ? weapon->fullName.name.m_data : "Unarmed";
}

// Called for each projectile of the player's as it is made. In a burst the next round gets its own roll.
bool CombatShotOnTarget() { return g_deflect == 0; }	// the round about to leave was rolled a hit

float CombatShotDeflection(float* lift)
{
	float now = g_deflect;
	*lift = g_lift;
	if (TacFight()) TacLaunched(now == 0);
	TESObjectREFR* shooter = TacShooter() ? TacShooter() : Player(), *target = TacShooter() ? TacShotAt() : g_playerTarget;
	TESObjectWEAP* weapon = shooter != Player() ? Weapon(shooter) : nullptr;
	if (g_burstUntil || (weapon && weapon->IsAutomatic()))
	{
		// The burst's time runs from its first round: raising the weapon first can take longer than the
		// whole burst (the first attack of a fight fired one round, logged as "burst of 0").
		if (g_burstUntil && !g_burstRounds) g_burstUntil = GetTickCount() + (DWORD)(kBurstSeconds * 1000);
		++g_burstRounds;
		bool miss = g_shotChance > 0 && rand() % 100 >= g_shotChance;
		g_lift = 0;
		g_deflect = miss ? MissAngle(target ? Distance2D(target, shooter->posX, shooter->posY) : 600, &g_lift) : 0;
	}
	return now;
}

// Fallout 1's armour class: Agility, plus the action points left unspent at the end of the player's
// turn, which count until the player's next turn. (Fallout 3's armour has damage resistance instead.)
int CombatPlayerAC()
{
	TESObjectREFR* player = Player();
	return player ? (int)(ActorValue(player, 10) + kACPerAP * g_spareAP) : 0;
}

// An enemy's shot is rolled the way the player's is: base + skill with the weapon - distance, less
// the player's armour class, between 5 and 95; a miss is turned aside. Returns the radians to turn it.
// shortcut: the target is taken to be the player (the only one the enemies fight here).
float CombatEnemyShot(TESObjectREFR* shooter, float* lift)
{
	*lift = 0;
	TESObjectREFR* player = Player();
	if (!g_turns.Active() || TacFight() || !shooter || shooter == player || IsBadReadPtr(shooter, 0x40)) return 0;
	Combatant* c = g_turns.Find(shooter->refID);
	if (!c || c->team == 0 || !Enemy(shooter)) return 0;	// one on the player's side shoots at someone else: the game's own aim
	TESObjectWEAP* weapon = Weapon(shooter);
	float skill = weapon ? ActorValue(shooter, weapon->weaponSkill) : 50;	// a creature: no weapon skill
	float metres = Distance2D(player, shooter->posX, shooter->posY) / kUnitsPerAP;
	float chance = kHitBase + kHitPerSkill * skill - kHitPerMetre * metres - CombatPlayerAC();
	chance = chance < 5 ? 5 : chance > 95 ? 95 : chance;
	bool miss = rand() % 100 >= chance;
	static std::map<UInt32, DWORD> said;	// one line a second per shooter: automatic fire is many shots
	DWORD now = GetTickCount();
	if (now - said[shooter->refID] > 1000)
	{
		said[shooter->refID] = now;
		Log("combat: %08X shoots at the player, skill %.0f, AC %d, chance %.0f, %s", shooter->refID, skill, CombatPlayerAC(), chance, miss ? "miss" : "on target");
		if (miss) HudLog((std::string(RefName(shooter)[0] ? RefName(shooter) : "The enemy") + " misses.").c_str());
	}
	return miss ? MissAngle(metres * kUnitsPerAP, lift) : 0;
}
bool CombatEnemy(TESObjectREFR* ref) { return g_turns.Active() && g_foes.count(ref->refID) != 0; }
TESObjectREFR* CombatPointedAt() { return g_turns.Active() ? g_pointedAt : nullptr; }	// stale outside a fight

float CombatAttackAP(TESObjectREFR* actor) { return AttackAP(actor); }

// Fallout 1 let the player attack anyone. A right-click on a character asks first ("right-click again
// to attack ..."); a second one within three seconds makes the character fight the player
// (StartCombat), and the turns begin as with any fight.
void CombatProvoke(TESObjectREFR* target)
{
	static TESObjectREFR* asked = nullptr;
	static DWORD askedAt = 0;
	DWORD now = GetTickCount();
	if (g_turns.Active() || !target || Condition("GetDead", target) != 0) return;
	const char* name = RefName(target)[0] ? RefName(target) : "it";
	if (asked != target || now - askedAt > 3000)
	{
		asked = target;
		askedAt = now;
		HudLog((std::string("Right-click again to attack ") + name + ".").c_str());
		return;
	}
	asked = nullptr;
	Log("combat: the player attacks %08X %s outside a fight", target->refID, name);
	HudLog((std::string("You attack ") + name + "!").c_str());
	g_foes.insert(target->refID);
	g_truce = false;	// the player's own attack ends a breaking off
	// The game tells the friends of someone attacked when the first blow lands, but only if the victim is not fighting yet:
	// Vulpes' squad in Nipton walked away from his body (CheerfulOptimist, 2026-12-26). As the game, not for a creature.
	if (target->baseForm && target->baseForm->typeID == kForm_NPC) RunConsoleLine("SendAssaultAlarm", target);
	RunConsoleLine("StartCombat player", target);
}

// A thing can be shot too, as in Fallout 1: Point Lookout's Brain is an object a quest wants destroyed, and a
// click on a thing only used it (2026-11-26). Right-clicked: asked first, as for a character; the second
// right-click fires at it (a gun only). In the player's turn it is an attack like any, paid in action points.
// shortcut: no aimed-shot panel and no blocked-aim check for things; the shot goes where the gun can send it.
void CombatShootThing(TESObjectREFR* thing)
{
	static TESObjectREFR* asked = nullptr;
	static DWORD askedAt = 0;
	DWORD now = GetTickCount();
	TESObjectREFR* player = Player();
	if (!thing || !player) return;
	if (g_turns.Active())
	{
		Combatant* c = g_turns.Current();
		if (c->team != 0) return;
		if (c->ap < AttackAP(player)) { HudLog("Not enough action points."); return; }
	}
	const char* name = RefName(thing)[0] ? RefName(thing) : "it";
	if (asked != thing || now - askedAt > 3000)
	{
		asked = thing;
		askedAt = now;
		HudLog((std::string("Right-click again to fire at ") + name + ".").c_str());
		return;
	}
	asked = nullptr;
	int chance = HitChance(player, thing);
	if (chance == 0) { HudLog("Only a gun reaches it from here."); return; }
	Log("combat: the player fires at %08X %s", thing->refID, name);
	if (TacFight())
	{
		if (TacBusy()) return;
		g_turns.Spend(AttackAP(player));	// the turn mode takes it as the attack starts
	}
	if (!g_turns.Active()) g_thingShotAt = now;
	Attack(thing, chance, nullptr, nullptr);
}

void CombatAimToggle()
{
	if (g_aimTarget) { g_aimTarget = nullptr; return; }	// a second right-click closes the panel
	if (!g_turns.Active() || g_turns.Current()->team != 0 || !g_pointedAt) return;
	TESObjectREFR* target = g_pointedAt;
	if (HitChance(Player(), target) == 0) { HudLog("Aimed shots need a gun in hand."); Log("combat:   no gun in hand"); return; }
	g_aimRows.clear();
	UInt8* scene = SceneNode(target);
	for (int i = 0; i < (int)(sizeof(kAimParts) / sizeof(kAimParts[0])); ++i)
	{
		const char* node = PartNode(target, kAimParts[i].type);
		bool found = FindBone(scene, node) != nullptr;
		Log("combat: aim %s -> %s%s", kAimParts[i].name, node ? node : "(no such part)", node && !found ? " (bone not found)" : "");
		if (found) g_aimRows.push_back(i);
	}
	if (g_aimRows.empty()) { HudLog("There is nothing to aim at."); return; }
	g_aimTarget = target;
}

bool CombatAimPanel(std::string* title, std::vector<std::pair<std::string, int>>* rows)
{
	if (g_aimTarget && (!g_turns.Active() || g_turns.Current()->team != 0 || Condition("GetDead", g_aimTarget) != 0))
		g_aimTarget = nullptr;
	if (!g_aimTarget) return false;
	TESObjectREFR* player = Player();
	char line[96];
	sprintf(line, "Aimed shot at %s - %.0f AP", RefName(g_aimTarget)[0] ? RefName(g_aimTarget) : "the enemy", AttackAP(player) + kAimedAP);
	*title = line;
	rows->clear();
	for (int i : g_aimRows)
	{
		std::string name = PartName(g_aimTarget, kAimParts[i]);
		name[0] = (char)toupper(name[0]);
		rows->push_back({ name, HitChance(player, g_aimTarget, kAimParts[i].penalty) });
	}
	return true;
}

void CombatAimChoose(int row)
{
	TESObjectREFR* target = g_aimTarget;
	g_aimTarget = nullptr;
	if (!target || row < 0 || row >= (int)g_aimRows.size() || !g_turns.Active() || g_turns.Current()->team != 0) return;
	Combatant* c = g_turns.Current();
	TESObjectREFR* player = Player();
	const AimPart& part = kAimParts[g_aimRows[row]];
	if (HitChance(player, target) > 0 && AimBlocked(player, target))
	{
		Log("combat: aimed shot refused, the aim is blocked");
		HudLog("Your aim is blocked.");
		return;
	}
	if (c->ap < AttackAP(player) + kAimedAP)
	{
		Log("combat: aimed shot refused, %.1f AP left and it costs %.0f", c->ap, AttackAP(player) + kAimedAP);
		HudLog("Not enough action points.");
		return;
	}
	std::string name = PartName(target, part);
	if (TacFight() && TacBusy()) return;
	g_aimWeapon = part.type == kWeaponPart ? Weapon(target) : nullptr;
	g_aimWeaponLeft = g_aimWeapon ? Condition("GetWeaponHealthPerc", target) : 0;
	if (TacFight())
	{
		TacStrike(player, target, part.penalty, name.c_str(), PartNode(target, part.type), kAimedAP);
		return;
	}
	g_turns.Spend(kAimedAP);	// the attack's own cost is taken when the attack starts (CombatFrame)
	for (char& ch : name) ch = (char)tolower(ch);
	Attack(target, HitChance(player, target, part.penalty), name.c_str(), PartNode(target, part.type));
}

void CombatAimCancel() { g_aimTarget = nullptr; }

int CombatAimPart()	// its slot in the body part data; -1 = aimed at the body
{
	for (int type = 0; type < 15 && !g_aimNode.empty() && g_playerTarget; ++type)
		if (const char* node = PartNode(g_playerTarget, type)) if (g_aimNode == node) return type;
	return -1;
}

bool CombatAimPoint(float out[3])
{
	if (g_aimNode.empty() || !g_playerTarget) return false;
	UInt8* bone = FindBone(SceneNode(g_playerTarget), g_aimNode.c_str());
	if (!bone) return false;
	memcpy(out, bone + 0x8C, 12);
	return true;
}

static float g_hoverPoint[2] = { 0, 0 };	// the ground under the pointer

void CombatHover(const float hit[3], const float hex[3])
{
	TESObjectREFR* now = g_turns.Active() && g_turns.Current()->team == 0 ? EnemyAt(hit) : nullptr;
	if (now != g_pointedAt) Log("combat: pointing at %08X (ground point %.0f %.0f)", now ? now->refID : 0, hit[0], hit[1]);
	g_pointedAt = now;
	g_hoverPoint[0] = hit[0];
	g_hoverPoint[1] = hit[1];
	if (TacFight()) TacHover(hex);
}

bool CombatPlayerHasGun()	// not fists, not a blade or a bat
{
	TESObjectWEAP* weapon = Player() ? Weapon(Player()) : nullptr;
	return weapon && weapon->eWeaponType > TESObjectWEAP::kWeapType_TwoHandMelee;
}

float CombatWalkBudget()
{
	if (!g_turns.Active()) return -1;
	Combatant* c = g_turns.Current();
	if (TacFight()) return c->team == 0 ? 1.0f : 0.0f;	// it walks by hexes: only whose turn it is
	return c->team == 0 ? c->ap * kUnitsPerAP : 0;
}

// How far a fist or blade falls short of its target: 0 or less = it reaches. The engine's own test, as its
// melee code makes it (0x006F68D0 on): the attacker's reach (Actor's virtual at +0x37C) times its scale
// (0x004E6D80), against the distance the engine measures between the two (0x007B8C50, body to body, not
// centre to centre). The mod's own rule before 2026-11-24 (110 units past the target's half width) let
// swings through that met air: fourteen at Timmy Neusbaum from 95 away, none landed; from 48 they did.
static float MeleeGap(TESObjectREFR* attacker, TESObjectREFR* target)
{
	float reach = ((float (__thiscall*)(void*))(*(void***)attacker)[G(0x37C, 0x380) / 4])(attacker) * ((float (__thiscall*)(void*))G(0x004E6D80, 0x00567400))(attacker);
	return ((float (__cdecl*)(TESObjectREFR*, TESObjectREFR*, int))G(0x007B8C50, 0x009A64D0))(attacker, target, 0) - reach * 0.9f;	// a tenth kept back: the target may step off while the arm comes round
}
// The enemy the player is walking up to with a fist or blade, to strike on arrival (Fallout 1's way: a
// click on an enemy out of reach walks up to it, action points allowing). By id; 0 = nobody.
static UInt32 g_chase = 0;

bool CombatClick(float hit[3], bool pressed)
{
	if (!g_turns.Active()) return false;
	Combatant* c = g_turns.Current();
	if (c->team != 0) return true;	// not the player's turn: clicks do nothing
	if (!pressed) return g_attackHold || c->ap <= 0;

	// A click on or near an enemy attacks it; anywhere else is a walk order.
	TESObjectREFR* target = EnemyAt(hit);
	TESObjectREFR* player = Player();
	g_attackHold = target != nullptr;
	if (!target) return c->ap <= 0;
	if (c->ap < AttackAP(player))
	{
		Log("combat: attack refused, %.1f AP left and an attack costs %.0f", c->ap, AttackAP(player));
		HudLog("Not enough action points.");
		return true;
	}
	// An empty gun with nothing to reload: the click was taken as an attack, "You miss" was logged and
	// nothing fired (seen in Vault 101 with the 10mm pistol at 0/0, 2026-11-23).
	if (HitChance(player, target) > 0 && HudAmmo() == 0)
	{
		Log("combat: attack refused, no ammunition");
		HudLog("Out of ammunition.");
		return true;
	}
	const char* overCover = nullptr;	// the head's bone, when the head is all that shows
	if (HitChance(player, target) > 0 && AimBlocked(player, target, &overCover))
	{
		Log("combat: attack refused, the aim is blocked by %s", g_blockedBy);
		HudLog("Your aim is blocked.");
		return true;
	}
	// Fists and blades (no hit roll of ours: HitChance 0) only reach someone next to you (MeleeGap).
	if (HitChance(player, target) == 0 && MeleeGap(player, target) > 0)
	{
		// Out of reach: the click is a walk order to the enemy's feet, and CombatFrame strikes when the walk
		// has brought the player near enough. Not to the ground under the pointer: on the chest of someone
		// standing in front of the player that ground lies behind the player (Timmy Neusbaum, 2026-11-24).
		Log("combat: closing in on %08X, %.0f short of reach", target->refID, MeleeGap(player, target));
		hit[0] = target->posX; hit[1] = target->posY; hit[2] = target->posZ;
		g_chase = target->refID;
		g_attackHold = false;	// or the held button would cancel the walk
		return false;
	}
	Attack(target, HitChance(player, target), nullptr, overCover);
	return true;
}

static bool FightersTalk()	// anyone in the fight says something; looked at ten times a second
{
	static DWORD checked = 0;
	static bool talking = false;
	if (GetTickCount() - checked <= 100) return talking;
	checked = GetTickCount();
	talking = false;
	for (const Combatant& e : g_turns.All())
		if (e.alive && g_refs[e.id] && LookupFormByID(e.id) == g_refs[e.id] && g_refs[e.id]->baseForm && g_refs[e.id]->baseForm->typeID == kForm_NPC
			&& Condition("IsTalking", g_refs[e.id]) != 0) { talking = true; break; }
	return talking;
}

void CombatFrame()
{
	if (!g_turns.Active() || !g_currentId || TacFight()) return;
	Combatant* c = g_turns.Current();
	if (c->id != g_currentId) return;	// the tick has not set this turn up yet
	TESObjectREFR* ref = g_refs[c->id];
	DWORD now = GetTickCount();
	// A conversation stops the game and so the turn: its clocks are moved on by the time it took. (Butch's
	// thanks came up in a fight, and the enemy acting "ran out of time" behind the talking head, 2026-11-24.)
	static DWORD pausedAt = 0;
	if (MenuVisible(kMenuType_Dialog)) { if (!pausedAt) pausedAt = now; return; }
	if (pausedAt)
	{
		DWORD held = now - pausedAt;
		pausedAt = 0;
		g_turnStarted += held;
		g_lastActive += held;
		if (g_spentAt) g_spentAt += held;
		if (g_attackStarted) g_attackStarted += held;
	}
	// A line said in a fast enemy turn came out pitched up, the game clock's rate being the sound's too
	// ("NPCs on helium" in their combat taunts, a player's report 2026-12-16): normal time while anyone in
	// the fight is talking. People only: a creature's hisses and growls count as talking too, and a radroach's
	// turn ran at normal speed nearly throughout.
	if (c->team != 0 && kEnemyTurnSpeed != 1) SetClock(FightersTalk() ? 1 : kEnemyTurnSpeed);

	// Movement costs AP by distance. A jump of more than 500 units in a frame is a teleport, not a walk.
	float moved = Distance2D(ref, g_lastPos[0], g_lastPos[1]);
	if (moved > 0.5f)
	{
		if (moved < 500) { g_turns.Spend(moved / kUnitsPerAP); g_turnMoved += moved; }
		g_lastActive = now;
		g_lastPos[0] = ref->posX;
		g_lastPos[1] = ref->posY;
	}
	// Starting an attack or a reload costs AP once, when the animation action changes to it.
	// An attack that cannot be paid for ends the turn on the spot, so nobody shoots on credit.
	int action = AnimAction(ref);
	bool newAttack = action == 2 && (g_lastAction != 2 || now - g_attackStarted > kBurstMs);
	// The player's burst is one attack, however the animation action flickers between its rounds.
	if (newAttack && c->team == 0 && g_burstUntil)
	{
		if (g_burstCharged) newAttack = false;
		g_burstCharged = true;
	}
	if (action != g_lastAction && action == 9) g_turns.Spend(kReloadAP);
	g_lastAction = action;
	if (action != -1) g_lastActive = now;
	// Walking up to strike: arrived in reach, the walk stops and the blow is struck.
	if (g_chase && c->team == 0)
	{
		Combatant* chased = g_turns.Find(g_chase);
		TESObjectREFR* target = chased && chased->alive && g_refs.count(g_chase) ? g_refs[g_chase] : nullptr;
		if (!target) g_chase = 0;
		else if (MeleeGap(ref, target) <= 0)
		{
			g_chase = 0;
			WalkStop();
			if (c->ap >= AttackAP(ref)) Attack(target, 0, nullptr, nullptr);
			else { HudLog("Not enough action points."); Log("combat: in reach of %08X with %.1f AP, too few to strike", target->refID, c->ap); }
		}
	}
	else if (c->team != 0) g_chase = 0;	// the turn passed
	if (newAttack)
	{
		if (c->ap < AttackAP(ref))
		{
			Log("combat: %08X cannot afford another attack (%.1f AP)", c->id, c->ap);
			// The swing is stopped too: begun, it landed in the player's turn, and a dog's bite killed the
			// player 0.75 s into their own turn (user, 2026-12-17).
			if (c->team != 0) Queue("PlayGroup Idle 1", ref);
			FinishTurn();
			return;
		}
		g_turns.Spend(AttackAP(ref));
		++g_turnAttacks;
		// Swings at the dead keep no fight going: an Enclave soldier went on at a fallen paladin, every round
		// or two, and a fight in which nobody could reach the player ran 70 rounds (2026-11-25).
		TESObjectREFR* aim = c->team != 0 ? CombatTargetOf(ref) : nullptr;
		if (!aim || Condition("GetDead", aim) == 0) ++g_roundAttacks;
		g_attackStarted = now;
	}

	bool players = c->team == 0;
	if (players && g_pointedAt && HitChance(ref, g_pointedAt) > 0 && AimBlocked(ref, g_pointedAt))
		Status(Fo1() ? "%s - aim blocked" : "%s - your aim is blocked", RefName(g_pointedAt)[0] ? RefName(g_pointedAt) : "Enemy");
	else if (players && g_pointedAt && HitChance(ref, g_pointedAt) > 0)
		Status(Fo1() ? "%s - %d%%, %.0f AP" : "%s - %d%% to hit, %.0f AP", RefName(g_pointedAt)[0] ? RefName(g_pointedAt) : "Enemy", HitChance(ref, g_pointedAt), AttackAP(ref));
	else if (players && g_pointedAt)
		Status(MeleeGap(ref, g_pointedAt) > 0 ? Fo1() ? "%s - walk up, %.0f AP+" : "%s - walk up and attack, %.0f AP and the way" : "%s - attack, %.0f AP", RefName(g_pointedAt)[0] ? RefName(g_pointedAt) : "Enemy", AttackAP(ref));
	else if (players)
	{
		// What walking to the point under the pointer would cost, as Fallout 1 shows on its cursor.
		// shortcut: straight-line distance, so a route round a wall costs more than shown; use the
		// route's length (main.cpp plans it on the click) if that misleads in play.
		float cost = ceilf(Distance2D(ref, g_hoverPoint[0], g_hoverPoint[1]) / kUnitsPerAP);
		// Whole points left, as the lights show: 2.96 read "3 AP left" and a 3 point attack was refused.
		if (Fo1()) Status(cost > c->ap ? "Too far to walk" : "Walk here: %.0f AP", cost);	// a short line, and the points left are its lamps
		else if (cost > c->ap) Status("Your turn - %.0f AP left - too far to walk", floorf(c->ap));
		else Status("Your turn - %.0f AP left - walk here: %.0f", floorf(c->ap), cost);
	}
	else
	{
		TESObjectREFR* who = g_refs.count(c->id) ? g_refs[c->id] : nullptr;
		Status("Round %d - %s's turn%s", g_turns.Round(), who && RefName(who)[0] ? RefName(who) : "enemy", who ? OffScreenSide(who) : "");
	}

	// Out of AP: the turn ends once the current attack has had time to finish.
	if (g_turns.TurnSpent())
	{
		if (!g_spentAt) g_spentAt = now;
		if (action != 2 || now - g_spentAt > kFinishGraceMs) FinishTurn();	// the shot has left, or took too long
		return;
	}
	if (players)
	{
		static bool spaceWas = false;
		bool space = GetForegroundWindow() == g_hwnd && (GetAsyncKeyState(VK_SPACE) & 0x8000);
		if ((space && !spaceWas) || g_endTurnAsked) { Log("combat: player ends turn with %.1f AP", c->ap); FinishTurn(); }
		spaceWas = space;
		g_endTurnAsked = false;
	}
	else
	{
		// One out of sight has less time: nobody is watching it (Fallout 1 hurried those too).
		bool seen = OnScreen(ref);
		DWORD idle = seen ? kIdleMs : kOffscreenIdleMs, timeout = seen ? kTurnTimeoutMs : kOffscreenTimeoutMs;
		// One on the player's side out of sight passes at once: four of them on the floor above, 1500 off, ran
		// out their three seconds each while the player waited twelve to strike Hannon (user, 2026-12-16).
		if (!seen && !Enemy(ref)) timeout = idle = 0;
		if (now - g_turnStarted <= timeout && now - g_lastActive <= idle) return;
		Log("combat: %08X %s with %.1f AP%s", c->id, now - g_lastActive > idle ? "stood idle" : "ran out of time", c->ap, seen ? "" : " (off screen)");
		FinishTurn();
	}
}

// Blows at the player under Fallout 1's rules. Four dogs killed the player in four rounds: bites came two
// to an attack, and two, the last one too, in the player's own turn (user, 2026-12-17). The game strikes by
// itself, so a blow that should not have landed is given back as it is seen (RestoreAV): one in the
// player's own turn (an attack begun before), one more than the attacker can pay for, and one that misses
// on the roll shots get (CombatEnemyShot: chance less the player's AC). Melee only: shots are rolled as
// they leave. Returns why it was given back, or null.
// shortcut: after the fact, so a blow that kills is not undone; hook the game's melee hit to roll before it
// lands if that shows in play.
static const char* GiveBackBlow(Combatant* acting, TESObjectREFR* attacker, float lost)
{
	TESObjectREFR* player = Player();
	const char* why = nullptr;
	if (acting->team == 0)
	{
		if (GetTickCount() - g_turnStarted > 1500) return nullptr;	// later on it is something else: a mine, a fall
		for (const Combatant& e : g_turns.All())
		{
			TESObjectREFR* enemy = e.team != 0 && e.alive && g_refs.count(e.id) ? g_refs[e.id] : nullptr;
			TESObjectWEAP* weapon = enemy ? Weapon(enemy) : nullptr;
			if (enemy && (!weapon || weapon->eWeaponType <= TESObjectWEAP::kWeapType_TwoHandMelee) && Distance2D(enemy, player->posX, player->posY) < 300) why = "in the player's turn";
		}
	}
	else if (attacker && attacker != player)
	{
		TESObjectWEAP* weapon = Weapon(attacker);
		if (weapon && weapon->eWeaponType > TESObjectWEAP::kWeapType_TwoHandMelee) return nullptr;
		if (++g_turnBlows > g_turnAttacks)	// a second bite in one attack's animation: another attack
		{
			if (acting->ap >= AttackAP(attacker)) { g_turns.Spend(AttackAP(attacker)); ++g_turnAttacks; }
			else why = "not paid for";
		}
		if (!why)
		{
			float chance = kHitBase + kHitPerSkill * (weapon ? ActorValue(attacker, weapon->weaponSkill) : 50) - CombatPlayerAC();
			chance = chance < 5 ? 5 : chance > 95 ? 95 : chance;
			if (rand() % 100 >= chance) why = "missed on the roll";
		}
	}
	if (why)
	{
		char line[48];
		sprintf(line, "RestoreAV Health %.0f", lost);
		Queue(line, player);
	}
	return why;
}

void CombatTick()
{
	// Console lines asked for during frames run here, in order.
	DWORD tickNow = GetTickCount();
	for (size_t i = 0; i < g_pending.size();)
	{
		if (g_pending[i].due > tickNow) { ++i; continue; }
		PendingLine l = g_pending[i];
		g_pending.erase(g_pending.begin() + i);
		// The actor may be gone by now: Anchorage's simulation removes the dead at once, and the release
		// queued as a fight ended ran on a freed one and crashed the game (SetActorsAI, 2026-11-25).
		if (l.ref && (LookupFormByID(l.id) != l.ref || (l.ref->flags & 0x20)))
		{
			Log("combat: %08X is gone; \"%s\" not run", l.id, l.line.c_str());
			continue;
		}
		RunConsoleLine(l.line.c_str(), l.ref);
	}
	// Held actors whose reference has wandered from where they were stopped: put back (see g_heldAt).
	static DWORD heldChecked = 0;
	if (tickNow - heldChecked > 250)
	{
		heldChecked = tickNow;
		for (auto it = g_heldAt.begin(); it != g_heldAt.end();)
		{
			TESObjectREFR* ref = (TESObjectREFR*)LookupFormByID(it->first);
			if (!ref || !g_turns.Active() || (ref->flags & 0x20) || Condition("GetDead", ref) != 0) { it = g_heldAt.erase(it); continue; }
			const NavPointLite& at = it->second;
			// Only the long walk toward its post (300 in Hannon's case): a hit knocks a body back 50 or so, and
			// put back on the shot that killed him, he was flung across the room (user, 2026-12-16). Not one
			// being shot at this turn, nor one on the ground.
			if (it->first != g_currentId && hypotf(ref->posX - at.x, ref->posY - at.y) > 150
				&& std::find(g_thawed.begin(), g_thawed.end(), ref) == g_thawed.end() && Condition("GetKnockedState", ref) == 0)
			{
				Log("combat:   %08X wandered to (%.0f %.0f) while held; put back at (%.0f %.0f %.0f)", it->first, ref->posX, ref->posY, at.x, at.y, at.z);
				char line[48];
				sprintf(line, "SetPos x %.0f", at.x); RunConsoleLine(line, ref);
				sprintf(line, "SetPos y %.0f", at.y); RunConsoleLine(line, ref);
				sprintf(line, "SetPos z %.0f", at.z); RunConsoleLine(line, ref);
			}
			++it;
		}
	}
	// A thing fired at outside a fight is the target for that shot only, cleared once it is done: a stale
	// pointer would steer (and read) a later shot after the thing is gone.
	if (g_thingShotAt && !g_turns.Active() && !g_wantAttack && GetTickCount() - g_thingShotAt > 6000) { g_playerTarget = nullptr; g_thingShotAt = 0; }
	// Action mode: the fire button is held (main.cpp's ActionStance). A holstered weapon is drawn first. An
	// automatic has Attack given back and the left button held for it (256 in FOSE's numbers): pressed every
	// tick instead, an assault rifle fired 3 rounds a second, not 8 (2026-12-19). Anything else gets a press
	// every 150 ms: held, a gun fires once and a blade makes its power attack.
	{
		static DWORD drawAt = 0, pressAt = 0;
		static bool held = false;
		DWORD t = GetTickCount();
		bool firing = g_actionFire && g_iso && Player(), out = firing && Condition("IsWeaponOut", Player()) != 0;
		TESObjectWEAP* weapon = out ? Weapon(Player()) : nullptr;
		bool hold = weapon && weapon->IsAutomatic();
		if (hold != held)
		{
			held = hold;
			RunConsoleLine(hold ? "EnableControl 4" : "ReleaseKey 256");
			if (hold) RunConsoleLine("HoldKey 256");
			else if (g_iso && !MenuMode()) RunConsoleLine("DisableControl 4" PLAYER_ONLY);	// in a menu, and with the mode off, Attack is the game's again
		}
		if (firing && !out)
		{
			if (t - drawAt > 1500) { drawAt = t; RunConsoleLine("TapControl 7"); }
		}
		else if (firing && !hold && t - pressAt >= 150) { pressAt = t; RunConsoleLine("TapControl 4"); }
	}
	if (g_wantAttack)
	{
		// A holstered weapon is drawn first (control 7, Ready Item): pressing Attack would only draw it,
		// and an Attack pressed while the draw animation plays is dropped (seen 2026-11-18). So the
		// attack waits until the weapon is out and no animation action is running, 3 seconds at most.
		static DWORD orderedAt = 0;
		static bool drawAsked = false;
		DWORD t = GetTickCount();
		if (!orderedAt) orderedAt = t;
		bool out = Condition("IsWeaponOut", Player()) != 0;
		if ((!out || (drawAsked && AnimAction(Player()) != -1)) && t - orderedAt < 3000)
		{
			if (!out && !drawAsked) { RunConsoleLine("TapControl 7"); Log("combat: drawing the weapon before the attack"); }
			drawAsked = drawAsked || !out;
		}
		else
		{
			g_wantAttack = false;
			orderedAt = 0;
			drawAsked = false;
			RunConsoleLine("TapControl 4");	// the Attack control; the projectile hook steers the shot
			TESObjectWEAP* weapon = Weapon(Player());
			if (weapon && weapon->IsAutomatic())
			{
				g_burstUntil = GetTickCount() + 1500;	// at most this long for the first round to leave; then kBurstSeconds from it
				g_burstCharged = false;
				g_burstRounds = 0;
			}
		}
	}
	else if (g_burstUntil && GetTickCount() < g_burstUntil) RunConsoleLine("TapControl 4");
	else if (g_burstUntil && GetTickCount() > g_burstUntil + 400)	// the last round has left the barrel by now
	{
		Log("combat: burst of %d round(s)", g_burstRounds);
		g_burstUntil = 0;
	}
	if (TacFight()) TacTick();
	HudText(0, g_status.c_str());

	// Opening the inventory on your own turn costs action points, once a turn; with too few left it
	// takes what there is. (The game is paused while the inventory is open, so the charge is made here.)
	static bool inventoryWas = false;
	static DWORD chargedTurn = 0;
	bool inventory = MenuVisible(kMenuType_Inventory);
	if (inventory && !inventoryWas && g_turns.Active() && g_turns.Current()->team == 0 && chargedTurn != g_turnStarted)
	{
		chargedTurn = g_turnStarted;
		float cost = (std::min)(kInventoryAP, g_turns.Current()->ap);
		g_turns.Spend(cost);
		char line[48];
		sprintf(line, "Inventory: %.0f action points.", cost);
		HudLog(line);
		Log("combat: inventory opened, %.0f AP", cost);
	}
	inventoryWas = inventory;

	static DWORD nextCheck = 0;
	DWORD now = GetTickCount();
	if (!g_iso) SetClock(1);	// the mode went off during an enemy turn
	if (!g_iso || !g_combatEnabled || now < nextCheck || !Player()) return;
	nextCheck = now + 250;

	if (!g_turns.Active())
	{
		SetClock(1);	// no fight (one ended oddly, or the mode went off): normal time
		// Nobody is held outside a fight. A save made during one keeps the hold (AI off, restrained): loaded,
		// the Enclave soldiers of the Taft Tunnel stood frozen for good and no fight began (2026-11-24).
		// An actor's own AI switch is the byte at +0xB4 (0 = off; the console's SetActorsAI at 0x0052CF70
		// writes it, and no script can), so one found off was held by this mod. The player is only ever
		// restrained: let go once after a load. Only in the first seconds after a load, and each one once: the
		// game holds some itself (Broken Steel's Liberty Prime on his scripted march, its AI switch off), and
		// let go every quarter second he was 235 times in a minute (2026-11-25).
		static std::set<UInt32> letGo;
		if (g_loaded) letGo.clear();
		if (now - g_loadedAt < 4000)
			for (TESObjectREFR* a : NearbyActors())
				if (*((UInt8*)a + G(0xB4, 0xBC)) == 0 && Condition("GetDead", a) == 0 && letGo.insert(a->refID).second)
				{
					Log("combat: %08X %s was left held (a save made in a fight); let go", a->refID, RefName(a));
					Release(a);
				}
		if (now - g_loadedAt >= 4000)
			for (TESObjectREFR* a : NearbyActors())
			{
				int& seen = g_offSeen[a->refID];
				seen = *((UInt8*)a + G(0xB4, 0xBC)) == 0 ? seen + 1 : 0;
				if (seen == 8 && g_scripted.insert(a->refID).second) Log("combat: %08X %s is run by the game's script (AI off); left out of fights", a->refID, RefName(a));
			}
		if (g_loaded)
		{
			g_loaded = false;
			if (Condition("GetRestrained", Player()) != 0) { Log("combat: the player was left restrained by a save; let go"); Release(Player()); }
		}
		// The look for a friend's fight asks about everyone near: once a second is enough for that.
		static int look = 0;
		bool fighting = Condition("IsInCombat", Player()) != 0;
		// Not under a conversation: the game stands still there, and the turns would run on the clock.
		if (Condition("GetDead", Player()) == 0 && !MenuVisible(kMenuType_Dialog) && (fighting || ++look % 4 == 0)) StartCombat(fighting);
		return;
	}
	// One gone from the game altogether (Anchorage's simulation removes its dead at once) counts as dead
	// before anything below touches it.
	std::vector<UInt32> gone;
	for (const Combatant& c : g_turns.All())
		if (c.alive && c.team != 0 && (LookupFormByID(c.id) != g_refs[c.id] || (g_refs[c.id]->flags & 0x820))) gone.push_back(c.id);	// deleted, or disabled by a script
	for (UInt32 id : gone)
	{
		Log("combat: %08X is gone from the game; out of the fight", id);
		if (g_playerTarget == g_refs[id]) g_playerTarget = nullptr;
		g_thawed.erase(std::remove(g_thawed.begin(), g_thawed.end(), g_refs[id]), g_thawed.end());
		TacLetGo(g_refs[id]);
		if (LookupFormByID(id) == g_refs[id]) Release(g_refs[id]);	// a script may bring it back
		g_turns.Kill(id);
	}
	// Deaths, and whether the enemy now acting is really fighting.
	for (const Combatant& c : g_turns.All())
	{
		if (!c.alive) continue;
		TESObjectREFR* ref = g_refs[c.id];
		// Health lost since the last look goes into the bar's log. Whoever's turn it is gets the credit.
		// shortcut: no hit event from the game, so two hits inside a quarter second read as one, and
		// damage from a third party (a mine, a fall) is credited to the one acting.
		float health = ActorValue(ref, 16);
		auto before = g_health.find(c.id);
		if (before != g_health.end() && health < before->second - 0.5f)
		{
			g_roundHarm = true;
			Combatant* acting = g_turns.Current();
			const char* victim = RefName(ref)[0] ? RefName(ref) : "the enemy";
			TESObjectREFR* actor = acting && g_refs.count(acting->id) ? g_refs[acting->id] : nullptr;
			char line[96];
			const char* givenBack = c.team == 0 && acting && health > 0 && !TacFight() ? GiveBackBlow(acting, actor, before->second - health) : nullptr;
			if (givenBack) sprintf(line, "%s misses.", actor && actor != ref && RefName(actor)[0] ? RefName(actor) : "The enemy");
			else if (c.team == 0 && actor && actor != ref && RefName(actor)[0] && Enemy(actor)) sprintf(line, "%s hits you for %.0f.", RefName(actor), before->second - health);
			else if (c.team == 0) sprintf(line, "You are hit for %.0f.", before->second - health);	// it landed after the attacker's turn ended
			else if (acting && acting->team == 0 && ref == g_playerTarget) sprintf(line, "You hit %s for %.0f.", victim, before->second - health);	// only the one aimed at: Tom Holden, shot by guards a floor away, was "hit" by the player
			else sprintf(line, "%s is hit for %.0f.", victim, before->second - health);
			HudLog(line);
			if (TacFight())
			{
				char lost[16];
				sprintf(lost, "-%.0f", before->second - health);
				HudFloat(c.id, lost);
			}
			Log("combat: %s%s%s", line, givenBack ? " (given back: " : "", givenBack ? givenBack : "");	// for tests: the bar's log is not in the file
		}
		g_health[c.id] = health;
		// A limb whose condition reaches 0 is crippled (actor values 25 to 30: head, torso, arms, legs).
		static const char* kLimbs[] = { "head", "torso", "left arm", "right arm", "left leg", "right leg" };
		for (int limb = 0; limb < 6; ++limb)
		{
			float condition = ActorValue(ref, 25 + limb);
			auto was = g_limbs.find({ c.id, limb });
			if (was != g_limbs.end() && was->second > 0 && condition <= 0)
			{
				std::string line = c.team == 0 ? std::string("Your ") : std::string(RefName(ref)[0] ? RefName(ref) : "The enemy") + "'s ";
				HudLog((line + kLimbs[limb] + " is crippled.").c_str());
				Log("combat: %08X %s crippled", c.id, kLimbs[limb]);
			}
			g_limbs[{ c.id, limb }] = condition;
		}
		bool dead = Condition("GetDead", ref) != 0;
		if (g_aimWeapon && ref == g_playerTarget)
		{
			const char* name = RefName(ref)[0] ? RefName(ref) : "The enemy", *weapon = g_aimWeapon->fullName.name.m_data ? g_aimWeapon->fullName.name.m_data : "weapon";
			float left = dead ? 0 : Condition("GetWeaponHealthPerc", ref);
			bool worn = left < g_aimWeaponLeft - 0.5f;
			char line[128] = "";
			if (!g_turns.Active() || g_turns.Current()->team != 0) g_aimWeapon = nullptr;	// later on they put it away themselves
			else if (g_aimWeapon->eWeaponType >= TESObjectWEAP::kWeapType_OneHandGrenade)
			{
				if (TacBlown()) sprintf(line, "%.40s's %.40s blows up.", name, weapon);
			}
			else if (!dead && Weapon(ref) != g_aimWeapon) sprintf(line, "%.40s drops the %.40s.", name, weapon);
			else if (!dead && worn) sprintf(line, "You hit %.40s's %.40s (%.0f%% left).", name, weapon, left);
			if (line[0])
			{
				g_roundHarm = true;
				HudLog(line);
				Log("combat: %s", line);
				g_aimWeaponLeft = left;
				if (Weapon(ref) != g_aimWeapon || g_aimWeapon->eWeaponType >= TESObjectWEAP::kWeapType_OneHandGrenade) g_aimWeapon = nullptr;
			}
		}
		if (dead)
		{
			Log("combat: %08X died", c.id);
			if (g_refs.count(c.id) && RefName(g_refs[c.id])[0]) HudLog((std::string(RefName(g_refs[c.id])) + " dies.").c_str());
			if (ref == g_playerTarget) g_playerTarget = nullptr;
			g_thawed.erase(std::remove(g_thawed.begin(), g_thawed.end(), ref), g_thawed.end());
			// Its AI back at once: an actor held with its AI off runs no OnDeath block, and the game's death
			// scripts set quest stages (General Jingwei's "Kill General Jingwei" waited for the fight's end,
			// and Anchorage's dead dissolve before then, 2026-11-25).
			TacLetGo(ref);
			Release(ref);
			g_turns.Kill(c.id);
		}
		// One that will not fight (Meek) and was not struck this round has given up: Timmy Neusbaum, crying
		// after the player's punches, kept the fight going by running away (2026-11-24).
		// Nor does one left behind keep it going: the player went through a door (or was taken off by a
		// script) and the fight ran 92 rounds against a Super Mutant Brute in another cell (2026-11-24).
		else if (c.team != 0 && c.id == g_currentId && Condition("IsInCombat", ref) != 0 && (g_playerStruck || g_turnAttacks > 0 || !Meek(ref)) && StillNear(ref))
			g_enemyEngaged = true;
	}
	// No enemy left alive: the fight is over, though those on the player's side are still in the order.
	bool enemyLeft = false;
	for (const Combatant& c : g_turns.All()) enemyLeft = (c.team != 0 && c.alive && Enemy(g_refs[c.id])) || enemyLeft;	// every one is asked: whoever is acting has its target now
	if (g_turns.Active() && !enemyLeft)
	{
		for (const Combatant& c : g_turns.All())
			if (c.team != 0 && c.alive) g_turns.Kill(c.id);
		Sync();
		return;
	}
	// Late joiners: whoever is now after someone in the fight, and whoever the one acting is after.
	if (g_turns.Active())
	{
		Combatant* acting = g_turns.Current();
		TESObjectREFR* sought = acting && acting->team != 0 && acting->alive ? CombatTargetOf(g_refs[acting->id]) : nullptr;
		for (TESObjectREFR* a : NearbyActors())
			if (!g_turns.Find(a->refID) && !g_scripted.count(a->refID) && Distance2D(a, Player()->posX, Player()->posY) < kJoinRadius
				&& ((Fighting(a) && (After(a) || a == sought)) || (TacFight() && Condition("GetDead", a) == 0 && (Condition("GetPlayerTeammate", a) != 0 || (Fighting(a) && Hostile(a, Player()))))))	// held in a tactics fight, nobody takes a target by himself
			{
				g_turns.Add(MakeCombatant(a, 1));
				g_refs[a->refID] = a;
				Enemy(a);	// asked now, while it has its target
				if (TacFight()) TacJoin(a);
				else HoldFighter(a);
				Log("combat: %08X joins", a->refID);
				if (RefName(a)[0]) HudLog((std::string(RefName(a)) + " joins the fight.").c_str());
			}
	}
	if (!TacFight()) Sync();	// TacTick sets its own turns up
}

void CombatStop()
{
	g_wantAttack = false;
	g_burstUntil = 0;
	if (g_refs.empty()) return;
	if (g_turns.Active())
	{
		TESObjectREFR* player = Player();
		std::set<UInt32> livingFoes;
		for (const Combatant& c : g_turns.All())
			if (c.alive && g_foes.count(c.id)) livingFoes.insert(c.id);
		Combatant* p = player ? g_turns.Find(player->refID) : nullptr;
		if (p && !livingFoes.empty())
		{
			g_savedCombatAP = true;
			g_savedPlayerAP = p->ap;
			g_savedSpareAP = g_spareAP;
			g_savedCombatCell = player->parentCell;
			g_savedCombatFoes = std::move(livingFoes);
			Log("combat: paused with %.0f AP left (%d living foe(s))", g_savedPlayerAP, (int)g_savedCombatFoes.size());
		}
	}
	g_turns.End();
	Sync();	// inactive: releases everyone and clears the fight
}

// The player went into or out of an interior without a loading screen: the fight stays where it was.
// Everyone is let go. A Sentry Bot left behind in the launch platform base kept its turns in the satellite
// tower, and being told to fight from another cell crashed the game at its turn (2026-11-25).
void CombatLeftCell()
{
	TESObjectREFR* player = Player();
	if (g_savedCombatAP && player && player->parentCell != g_savedCombatCell)
	{
		g_savedCombatAP = false;
		g_savedCombatFoes.clear();
		g_savedCombatCell = nullptr;
	}
	if (!g_turns.Active()) return;
	Log("combat: the player left the fight's cell");
	g_turns.End();
	Sync();	// inactive: releases everyone and clears the fight
}

void CombatReset()
{
	g_savedCombatAP = false;
	g_savedCombatFoes.clear();
	g_savedCombatCell = nullptr;
	g_loaded = true;
	g_loadedAt = GetTickCount();
	g_offSeen.clear();
	g_scripted.clear();
	g_truce = false;
	g_quietRounds = g_roundAttacks = g_harmlessRounds = 0;
	g_chase = 0;
	g_foes.clear();
	g_turns.End();
	g_refs.clear();
	g_pending.clear();
	g_currentId = 0;
	g_playerTarget = nullptr;
	g_wantAttack = false;
	g_burstUntil = 0;
	g_thawed.clear();
	TacOver();
	Status("");
}

bool CombatTactics(bool on)	// ini [Combat] Mode=Tactics, between fights; false: not to be had
{
	g_tactics = on && TacInstall();
	if (!g_tactics) TacOver();
	return g_tactics == on;
}

#include "tactics_play.h"
