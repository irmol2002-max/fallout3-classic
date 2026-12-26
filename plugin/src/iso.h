// What main.cpp shares with combat.cpp.
#pragma once
#include "fose/GameObjects.h"
#include "forms.h"
#include <string>
#include <vector>

void Log(const char* fmt, ...);

// Runs one console line; onRef = the reference it runs on (null: the console's own selection).
// Main thread, between frames only (the timer tick), never from inside a hook.
void RunConsoleLine(const char* line, void* onRef = nullptr);

std::vector<TESObjectREFR*> NearbyActors();		// actors in the player's cell, nearest first
int AnimAction(TESObjectREFR* actor);			// -1 idle, 0 draw, 2 attack, 3 eject, 4 follow-through, 9 reload
float ActorValue(TESObjectREFR* actor, UInt32 code);	// current value: 6 Perception, 10 Agility, 16 Health

// Result of a game condition function (IsInCombat, GetDead, ...) for one reference, by script command name.
// arg: the function's first parameter when it takes one (GetShouldAttack and the like take a reference).
double Condition(const char* name, TESObjectREFR* ref, void* arg = nullptr);

void WalkStop();	// main.cpp: the player's walk order is dropped
bool WorldToScreen(const float worldPoint[3], POINT* out);	// false when isometric mode is off

bool MenuVisible(UInt32 menuType);		// main.cpp: is this menu (kMenuType_...) open
bool MenuMode();						// main.cpp: any menu, the console or dialogue has the screen
extern bool g_iso;							// isometric mode is on
extern bool g_flatPipboy;					// main.cpp: a Pip-Boy page is open and drawn flat
extern HWND g_hwnd;
extern std::string g_gameDir;				// main.cpp: the game folder, ending in a backslash
extern bool g_combatEnabled;				// false: fights are left to the game (debug)
extern bool g_actionMode;					// ini [Combat] Mode=Action: fights in real time, the keys move and the pointer aims
extern bool g_actionFire;					// action mode: the fire button is held (CombatTick presses Attack)
extern TESObjectREFR* g_playerTarget;		// the player's shots are steered to this actor; null = game's aim
bool CombatPlayerHasGun();	// combat.cpp: the player's weapon shoots or is thrown (not fists, a blade or a bat)

void IsoToggleFirstPerson(bool fromButton = false);	// switch between isometric mode and first-person navigation
bool IsoFirstPersonHint();					// true while in first-person navigation mode (not intro/F8-off)

// fo1.cpp: the full Fallout 1 interface, a separate download
bool Fo1();						// it is installed and switched on
void Fo1Install();				// at plugin load: the hooks that hand the game its files
std::string Counter(int value, int figures);	// figures for its counters, as number wheels
void Fo1Tick();					// timer tick: the item pictures and the readouts of its menus
const char* IconPath(TESForm* form);	// the picture the game's own menus show for an item; null = none

// hud.cpp, main.cpp: tiles of the game's menus
class Tile;
float Trait(Tile* tile, UInt32 id);
void SetNumber(Tile* tile, UInt32 id, float value);
void SetText(Tile* parent, const char* name, const std::string& text);	// a child's words, set only when they change
Tile* FindTile(Tile* tile, const char* name, int depth);	// under tile, ten levels less depth down; null = none

void HudText(int slot, const char* text);	// status line: slot 0 combat, slot 1 exploring

// explore.cpp
const char* RefName(TESObjectREFR* ref);
std::string ExploreLabel(TESObjectREFR* ref);	// the name for the bar; a door says where it leads
float PickRadius(UInt8 type);	// explore.cpp: 65 = a loose item, 0 = not usable
TESObjectREFR* ExploreHover(const float origin[3], const float dir[3], float maxZ, const float* surface, bool thingsOnly = false);	// usable thing under the cursor; surface: the point the pointer is on, or null; thingsOnly: no people (a fight's)
TESObjectREFR* ExploreHovered();		// what ExploreHover last found
bool ExploreHoverPoint(float out[3]);	// where the pointer's ray met its drawn shape; false if it was found another way
std::vector<TESObjectREFR*> ExploreUsable();	// every usable thing in the player's cell, people included
const std::vector<TESObjectCELL*>& ExploreCells();	// the player's cell, and outdoors the eight around it
bool HighlightKeyHeld();			// main.cpp: the "show everything usable" key is down
void ExploreKeypadPlace(TESObjectREFR* key, float out[3]);	// where the key is drawn
bool ExploreOwned(TESObjectREFR* ref);	// a loose item or container that is someone's: taking it, or from it, is stealing
bool ExploreTheft(TESObjectREFR* ref);	// such a loose item: a click would steal it
bool ExploreKeypadKey(TESObjectREFR* ref);	// a keypad's key: clicked, it is only walked up to; the keyboard presses it
void ExploreUse(TESObjectREFR* ref);	// activate it on the next tick
void ExploreTick();
void ExploreReset();		// a load or a cell change: forget every object pointer

// combat.cpp
void CombatStop();		// the mode is going off: end any fight and let everyone go
void CombatFrame();		// every frame, from the camera hook: watches actions and movement, spends AP
void CombatTick();		// timer tick: starts and ends fights and turns, runs the console lines they need
extern float g_clockRate;	// the game clock's rate as the fights have set it (SetClock); 1 = normal
void CombatLeftCell();	// the player went into or out of an interior without a load: the fight ends, everyone let go
void CombatReset();		// a save was loaded: forget everything without touching any actor
// The mouse was pressed (pressed = this frame) or is held on a ground point. Returns true when
// combat used or blocked the click, false when the player may walk there.
bool CombatClick(float hit[3], bool pressed);	// may move hit: a walk up to an enemy goes to the enemy
// Metres the player may still walk this turn; negative when not in a fight.
float CombatWalkBudget();

// The tactics mode (tactics_play.h, part of combat.cpp): fights on a hex grid by rules of its own.
extern bool g_tactics;	// it is on: ini [Combat] Mode=Tactics
bool CombatTactics(bool on);	// between fights; false = this game has no tactics mode yet
bool TacClick(const float hit[3]);	// the button pressed in the player's turn: true when it was an attack, or nothing may be ordered now
void TacWalkOrder(const float hit[3], TESObjectREFR* use);	// to the hex there, or up to a thing to use it
extern bool g_onInterface;	// the pointer is on the bar or the map: no hex of the world is pointed at
void TacExplore(float hit[3], bool order);	// outside a fight: shows the hex under the pointer; order: hit is moved to its middle
void TacPan(float across, float upward);	// the walking keys move the view in a fight
void TacFocus(float at[2]);	// every frame: where the view's middle goes, given the player's place
TESObjectREFR* TacShooter();	// whose attack is being played, and at whom: that one's shots are steered; null = nobody's
TESObjectREFR* TacShotAt();
bool TacLob(TESObjectREFR* thrower, TESObjectREFR* target, void* projectile, const float* from, float* aim);	// where to aim one that falls on its way; false when it flies straight
struct FloorVertex { float p[3]; DWORD colour; };
const std::vector<FloorVertex>& TacTiles();	// triangles lying in the world, for the picture
struct TacBar { POINT at; float part; bool foe, acting; };
int TacBars(TacBar* out, int most);	// health bars: window pixels, 0 to 1
void TacDebug(const char* what);	// "!tac auto|manual|end|go <dq> <dr>|point <dq> <dr>|strike <ref>|aim <ref> <row>|state"
struct NavPoint;
void WalkPath(const std::vector<NavPoint>& way);	// main.cpp: the player walks these points in turn
bool Walking();			// main.cpp: the player is on such a walk
float IsoYaw();			// main.cpp: the view's heading, degrees

// ray.cpp
struct RayHit { float pos[3]; TESObjectREFR* ref; UInt32 layer; };	// ref is null for the ground; layer = the Havok layer hit
bool RayCast(TESObjectCELL* cell, const float from[3], const float to[3], RayHit* hit);	// collision world; main thread only
// Finds what stands between the player and the camera (toCamera = unit vector); those objects are
// faded to a ghost and come back when they are out of the way. enable = false: all solid at once.
void OccludersUpdate(TESObjectREFR* player, const float toCamera[3], bool enable, float reach = 0);	// reach: how far back the camera stands (0 = no look at the drawn geometry)
bool OccludersGhosting();	// something is drawn as a ghost now
extern bool g_occludersDebug;	// "!fadedbg": the next update logs each drawn hit and what it did with it
void OccludersFrame();	// every frame: eases the fades
bool PickSurface(TESObjectCELL* cell, const float origin[3], const float dir[3], float topZ, float out[3]);
bool PickWalkSurface(TESObjectCELL* cell, const float origin[3], const float dir[3], float topZ, float out[3]);	// a walk order's point under the pointer (ray.cpp)
struct PickHit { UInt8* object; TESObjectREFR* ref; float distance; };	// a drawn object the ray meets, the reference it belongs to (or null)
std::vector<PickHit> PickDrawn(const float origin[3], const float dir[3], float reach, bool bothSides = false);	// against the drawn geometry, nearest first; main thread only

// hud.cpp: the mode's additions to the game's HUD
void HudLog(const char* line);		// an event for the bar's message log
int HudAmmo();	// rounds for the weapon in hand, loaded and in reserve; -1 = the game shows no count
void HudTick(const std::string& status);	// every tick: the bar, aim panel, rings, words over heads
void HudFloat(UInt32 speaker, const char* words);	// hud.cpp: these words over that one's head for a while
extern bool g_floatText;	// hud.cpp: what people say in passing is written over their heads
void IsoRingWanted(bool player, float reach);	// main.cpp: the rings to draw on the floor (reach 0 = no move ring)
void HudBeforeDraw();	// every frame, before the menus are drawn: hides the game's crosshair and its prompt
void HudDumpTree();	// debug: logs the HUD's tiles
void MenuDumpTile(UInt32 type, const char* name);	// debug "!tiles"
bool HudCovers(float x, float y);	// the bar lies over this point of the window (pixels)
bool HudPageStep(int way);	// the Pip-Boy page before (-1) or after (1) the open one; false: none is open
bool HudMouse(float x, float y, float clientHeight, bool pressed);	// true: the bar or the aimed-shot panel took the click

// combat.cpp, for the HUD
bool CombatState(float* ap, float* maxAP, bool* playersTurn);	// false when not in a fight
void CombatHover(const float hit[3], const float hex[3]);	// every frame in a fight: the first surface under the pointer; the point a walk order would go to
int CombatPlayerAC();	// Fallout 1's armour class: Agility + action points left unspent last turn
float CombatEnemyShot(TESObjectREFR* shooter, float* lift);	// an enemy fires: radians to turn the shot aside (0 = on target), and to raise it
float CombatShotDeflection(float* lift);	// radians to turn the player's next shot aside (a rolled miss) and to raise it; 0 = on target
bool CombatShotOnTarget();	// the player's round about to leave was rolled a hit (read before CombatShotDeflection takes it)
TESForm* CombatWeapon(TESObjectREFR* actor);	// the weapon it has in hand, or null
std::string CombatWeaponName(TESObjectREFR* actor);	// what it has in hand, "Unarmed" for nothing
void CombatLoadRules(const char* iniPath);	// isometric.ini [Combat]
bool CombatEnemy(TESObjectREFR* ref);	// in a running fight: one of those fighting the player or a friend of the player's
int CombatFoesOffScreen(POINT* at, bool* acting, int most);	// living enemies outside the window: their points (window pixels) and whose turn it is
TESObjectREFR* CombatPointedAt();	// the enemy under the pointer on the player's turn, in a fight
void CombatProvoke(TESObjectREFR* target);	// exploring: right-clicked twice, the player starts a fight with target
void CombatShootThing(TESObjectREFR* thing);	// right-clicked twice: the player fires at a thing (not a character)
float CombatAttackAP(TESObjectREFR* actor);	// what an attack with the weapon in hand costs
void CombatAimToggle();	// right-click in a fight: opens the aimed-shot panel for the enemy pointed at, or closes it
bool CombatAimPanel(std::string* title, std::vector<std::pair<std::string, int>>* rows);	// false: panel closed
void CombatAimChoose(int row);	// a body part in the panel was clicked: fire at it
void CombatAimCancel();
bool CombatAimPoint(float out[3]);	// the bone the player's current shot is aimed at; false = aim at the body
int CombatAimPart();	// that body part's slot (0 torso, 1 head, ...); -1 = the body
UInt8* SceneNode(TESObjectREFR* ref);	// ray.cpp: a reference's root scene node
UInt8* FindBone(UInt8* obj, const char* name, int depth = 0);	// ray.cpp: a named node under obj; null if none
void TalkTick();	// talk.cpp, timer tick: finds the major character the player is talking to
bool TalkActive();	// a talking head is shown
void FigureTurn();	// main.cpp: the next picture of that figure, a little further round
bool FigureShown();	// the full Fallout 1 interface's item page shows the player, turning (talk.cpp)
bool Classic();		// hud.cpp: the Fallout 1-style interface add-on is installed
bool TalkCamera(float pos[3], float dir[3], float right[3], float up[3]);	// the face close-up; false = none
bool TalkFrustum(float heightOverWidth, float* left, float* right, float* top, float* bottom, float* nearPlane, float* farPlane);
void CombatEndTurn();	// the player asks to end the turn (the bar's button; Space does the same)

// outline.cpp: the coloured edge glow on characters
void OutlineTick();
void OutlineOffNow();	// remove every glow at once when leaving isometric mode
void OutlineDump();	// debug: the game's list of shader effects
void OutlineReset();	// a save was loaded
TESObjectREFR* CombatTargetOf(TESObjectREFR* actor);	// whom an NPC or creature is fighting; null for nobody
bool Hostile(TESObjectREFR* actor, TESObjectREFR* player);	// would attack the player, or its faction is the player's enemy

// minimap.cpp: the map in the top right corner
struct RingVertex { float x, y, z, rhw; DWORD colour; };	// a point drawn straight in back-buffer pixels (rings, arrows, the minimap)
struct NavMeshView;
std::vector<NavMeshView> LoadedNavMeshes();	// main.cpp: the navigation meshes of ExploreCells
extern bool g_minimap;			// shown (ini [Minimap] Show, the N key)
extern float g_minimapRange;	// ini [Minimap] Range
void MinimapTick();		// timer tick: who and what is about
void MinimapReset();	// a load or a cell change: forget every object pointer
void MinimapToggle();
bool MinimapBuild(float width, float height, float yaw, std::vector<RingVertex>& out, RECT* clip);	// its triangles in back-buffer pixels; false = not shown
bool MinimapContains(float x, float y, float width, float height);	// the point (window pixels) is on the map
const float* MinimapBox();	// the map's place in fractions of the window (left, top, right, bottom); null = not shown
extern bool g_questLog;	// ini [Minimap] QuestLog: the quest tracker under the map
bool MinimapObjective(std::string* quest, std::string* objective, float* distance);	// the objective the game shows; distance -1 = no place known
void MinimapDebugQuest();	// "!questdbg"

// skin.cpp
void ApplySkin(const std::string& gameDir);	// at plugin load: the music pack in or out; old skin and font packs taken out
