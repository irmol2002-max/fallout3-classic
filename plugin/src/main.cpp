#include <functional>
// isometric.dll - FOSE plugin entry, log, main-thread tick and console autoexec.
#include <windows.h>
#include <tlhelp32.h>
#include "fose/PluginAPI.h"
#include "fose/GameAPI.h"
#include "fose/GameInterface.h"
#include "fose/GameMenus.h"
#include "fose/GameObjects.h"
#include "fose/GameExtraData.h"
#include "fose/GameSettings.h"
#include "fose_common/SafeWrite.h"
#ifdef GAME_NV
#include "fose/GameData.h"
#endif
#include <algorithm>
#include <cstdarg>
#include <string>
#include <map>
#include <intrin.h>
#include <d3d9.h>
#include <timeapi.h>
#pragma comment(lib, "winmm.lib")	// timeBeginPeriod: the frame cap's Sleep(1) is 1 ms, not 15
#include "watch.h"
#include "iso.h"
#include "nav.h"
#include "zoom.h"
#include "action.h"

static const UInt32 kPluginVersion = 1;
static const UINT_PTR kTimerId = 0x150;

std::string g_gameDir;	// the game folder, ending in a backslash
static FILE* g_log = nullptr;
static WNDPROC g_oldWndProc = nullptr;
static bool g_keepActive = false;	// tests only ("!keepactive"): hide focus loss from the game

void Log(const char* fmt, ...)
{
	if (!g_log) return;
	fprintf(g_log, "[%8lu] ", GetTickCount());
	va_list args;
	va_start(args, fmt);
	vfprintf(g_log, fmt, args);
	va_end(args);
	fputc('\n', g_log);
	fflush(g_log);
}

// ---- engine calls FOSE 1.3b2 does not provide (exe 1.7.0.3, Anniversary-patched) ----
// Each address was read from the exe on 2026-11-17; the comment says where.

// The engine's own menu test, called by the MenuMode script command (its eval at 0x0050EE80).
// FOSE's InterfaceManager::IsMenuVisible reads a table address that is wrong on this exe.
bool MenuVisible(UInt32 menuType)
{
	return ((bool (__cdecl*)(UInt32, UInt32))G(0x0061AC60, 0x00702680))(menuType, 0);
}

// Runs one line exactly as the console does for a typed line (sequence at 0x0062C783 in the
// console key handler 0x0062B620): temp Script, SetText, CompileAndRun in console mode.
// onRef: the reference the line runs on (as if selected in the console); null = the console's own selection.
// True while any menu, the console or dialogue has the screen (address from Fallout3-FLOW's notes).
bool MenuMode()
{
	// The face editor (Pinkerton's surgery, ShowRaceMenu) is not menu mode to the game: the mode's pointer
	// stayed and the left button was blocked over it (2026-12-03).
	return ((bool (__cdecl*)())G(0x00619160, 0x00702360))() || MenuVisible(kMenuType_RaceSex);
}

// The one-line status display. Slot 0 is combat, slot 1 is exploring; combat wins when both have text.
// shortcut: shown in the window title bar until the mod has a real HUD (Phase 5).
static std::string g_hudText[2], g_hudShown;
void HudText(int slot, const char* text)
{
	g_hudText[slot] = text;
}

#ifdef GAME_NV
// JIP LN NVSE (which Tale of Two Wastelands needs) puts its own DisableControl, EnableControl and TapControl over
// xNVSE's. Its DisableControl drops the "player's presses only" mask, so the Attack the plugin taps never fired (JIP
// 57.30, internal/patches_cmd.h; four players could not attack, 2026-12-21): the block on the plugin's own presses
// (mask 2) is lifted again from the control's key and mouse button. With a controller connected JIP's three act on
// the pad alone, which is what fires then (the game ignores the mouse), so the control lines themselves still run;
// EnableControl gives the keys back as well, in case the pad came after they were blocked.
static void AfterControlLine(const char* line)
{
	bool block = !_strnicmp(line, "DisableControl ", 15);
	if (!block && _strnicmp(line, "EnableControl ", 14) != 0) return;
	UInt32 control = atoi(line + (block ? 15 : 14));
	UInt8* input = *(UInt8**)0x011F35CC;	// OSInputGlobals: the controls' keys, then their mouse buttons, a byte each (0xFF = none)
	if (!input || control >= 28) return;
	UInt32 codes[2] = { input[0x1B94 + control], 256u + input[0x1BB0 + control] };
	for (UInt32 code : codes)
	{
		if ((code & 0xFF) == 0xFF) continue;
		char keyLine[32];
		sprintf(keyLine, block ? "EnableKey %u 2" : "EnableKey %u", code);
		RunConsoleLine(keyLine);
	}
}
#endif

void RunConsoleLine(const char* line, void* onRef)
{
	typedef void (__thiscall* ScriptFn)(void* script);
	typedef void (__thiscall* SetTextFn)(void* script, const char* text);
	typedef void (__thiscall* RunFn)(void* script, void* context, UInt32 mode, void* onRef);

	void* console = ConsoleManager::GetSingleton();
	void* selectedRef = onRef ? onRef : *(void**)((UInt8*)InterfaceManager::GetSingleton() + 0xF0);
	__declspec(align(16)) UInt8 script[0x200] = {};	// larger than the engine's Script object

	((ScriptFn)G(0x00517010, 0x005AA0F0))(script);							// Script::Script
	((ScriptFn)G(0x004553B0, 0x00484490))(script);							// mark as temporary form
	((SetTextFn)G(0x00517450, 0x005ABE50))(script, line);
	((RunFn)G(0x00518D30, 0x005AC400))(script, *(void**)console, 1, selectedRef);	// 1 = console compiler
	((ScriptFn)G(0x00519960, 0x005AA1A0))(script);							// Script::~Script
#ifdef GAME_NV
	AfterControlLine(line);
#endif
}

// ---- world camera (layout read from the BSSceneGraph constructor at 0x00AAF1A0) ----
// SceneGraph: NiNode, then NiCamera* at +0xAC, field of view at +0xBC. Global set at 0x006E9C51.
// NiAVObject: name +0x08, parent +0x18, local transform +0x34, world transform +0x68
// (each: 3x3 rotation, position, scale). NiCamera frustum +0xDC (l, r, t, b, near, far, ortho).
static UInt8* WorldCamera()
{
	UInt8* sceneGraph = *(UInt8**)G(0x0107A224, 0x011DEB7C);
	return sceneGraph ? *(UInt8**)(sceneGraph + 0xAC) : nullptr;
}

static void LogTransform(const char* what, const UInt8* object, UInt32 offset)
{
	const float* t = (const float*)(object + offset);
	Log("  %s '%s': rot [%.2f %.2f %.2f | %.2f %.2f %.2f | %.2f %.2f %.2f] pos (%.0f %.0f %.0f) scale %.2f",
		what, *(const char**)(object + 8) ? *(const char**)(object + 8) : "",
		t[0], t[1], t[2], t[3], t[4], t[5], t[6], t[7], t[8], t[9], t[10], t[11], t[12]);
}

// ---- isometric camera (spike S1) ----------------------------------------------
// The engine's camera update (0x0077D670) writes the camera node's local position and
// rotation, then calls NiAVObject::Update on the node at 0x0077E538. That call is redirected
// here, so the override lands after the engine's values and before they are propagated.
bool g_iso = false;
static float g_isoYaw = 45, g_isoPitch = 30, g_isoDistance = 1500;	// degrees, degrees, game units
float IsoYaw() { return g_isoYaw; }
static const float kTargetHeight = 90;	// aim at the player's chest, not the feet

static float g_isoBaseWidth = 0;	// base game units across the screen for the current cell
static float g_zoomFactor = 1.0f, g_zoomTarget = 1.0f;	// slight smooth zoom multiplier
static float g_isoOrthoWidth = 0;	// game units across the screen; 0 = keep the engine's perspective
HWND g_hwnd = nullptr;
static bool g_cursorWanted = false;

// The mod's own pointers (tools/build_menus.py draws them): an arrow, and a red reticle while the
// pointer is on an enemy in a fight, as Fallout 1 changed its pointer to aim. Loaded once, about a 27th
// of the window's height (40 at 1080), from 128 x 128 pictures; Windows' arrow if a file is missing.
static HCURSOR OwnCursor()
{
	static HCURSOR arrow = nullptr, target = nullptr;
	static bool loaded = false;
	RECT client;
	if (!loaded && GetClientRect(g_hwnd, &client) && client.bottom > 0)
	{
		loaded = true;
		int size = (std::max)(32L, client.bottom / 27);
		std::string folder = g_gameDir + "Data\\textures\\interface\\isometric\\";
		arrow = (HCURSOR)LoadImageA(nullptr, (folder + "arrow.cur").c_str(), IMAGE_CURSOR, size, size, LR_LOADFROMFILE);
		target = (HCURSOR)LoadImageA(nullptr, (folder + "target.cur").c_str(), IMAGE_CURSOR, size, size, LR_LOADFROMFILE);
		Log("cursor: own pointers %s, %d pixels", arrow && target ? "loaded" : "NOT found", size);
	}
	HCURSOR own = g_iso && (CombatPointedAt() || (g_actionMode && g_playerTarget)) && target ? target : arrow;
	return own ? own : LoadCursor(nullptr, IDC_ARROW);
}

// ---- mouse pick, path finding and walking ---------------------------------------
// With a parallel projection every pixel is a ray with the camera's direction, starting at
// camera position + right * x + up * y. The ground pick is where that ray meets a horizontal
// plane at the player's feet, or better, where it meets the collision world (PickSurface).
static bool g_wantForward = false;	// read by Tick, which holds or releases the Forward key
bool g_actionMode = false, g_actionFire = false;
static bool g_wantAction = false;	// what the ini asks for; taken up outside a fight (Tick)
static bool g_wantTactics = false;	// Mode=Tactics, likewise
static bool g_actionStance = false;	// action mode: facing the pointer, the keys go forward, back and sideways from there
static int g_wantStrafe = 0;		// bits for Backward, Strafe Left, Strafe Right: held by Tick as Forward is
static float g_actionAim[3];		// action mode: where a shot with nobody locked goes, and when that was set
static DWORD g_actionAimAt = 0;
static int g_actionShots = 0;		// rounds since the fire button went down (the log)
static float g_pad[4];				// the gamepad's sticks (PadTick): left x, y, right x, y, -1..1 past the dead zone
static bool g_padUse = false;		// action mode: the pad's A was pressed, use the nearest thing
static bool g_padOn = true;			// ini [Controls] Gamepad
static bool g_padTrigger = false;	// the pad's right trigger is down: the right button now is not a click at the pointer
static const float kArriveDistance = 45;
static const float kUseDistance = 190;	// close enough to activate something (the game's own reach is about 150 from the eyes)

// The game's navmeshes, straight from its memory. Layout found with "!navdump" (2026-11-18):
// cell +0x60 -> array object { vtable, NavMesh** data, count }; NavMesh +0x2C vertices (3 floats
// each), +0x30 their count, +0x3C triangles (16 bytes each, see nav.h), +0x40 their count, +0x4C links
// to neighbouring meshes (12 bytes each: 0, pointer to an info record that starts with that mesh's
// form id, triangle there), +0x50 their count. A triangle
// whose flags have bit 0, 1 or 2 set has, for that edge, an index into the links instead of a
// neighbour triangle.
static bool ReadMesh(UInt8* mesh, NavMeshView* view)
{
	if (!mesh || IsBadReadPtr(mesh, 0x54)) return false;
	*view = { *(const float**)(mesh + 0x2C), *(UInt32*)(mesh + 0x30), *(const NavTri**)(mesh + 0x3C), *(UInt32*)(mesh + 0x40) };
	return view->verts && view->tris && view->numVerts <= 65535 && view->numTris <= 32767
		&& !IsBadReadPtr(view->verts, view->numVerts * 12) && !IsBadReadPtr(view->tris, view->numTris * 16);
}

// The mesh under the player and the meshes linked to it, a few links out, copied into one mesh so a
// route can cross from one to the next (outdoors every cell has its own, Megaton several).
// shortcut: at most 64 meshes around the player; a goal further away ends at the nearest edge. Was 16: The Pitt's
// Steelyard has eleven small ones in one cell, and the yard next door, with the ingots, was never in (2026-11-25).
static std::vector<float> g_navVerts;
static std::vector<NavTri> g_navTris;

// Every mesh of the player's cell and, outdoors, of the eight cells around it, the player's own first.
static std::vector<UInt8*> CellMeshes()
{
	std::vector<UInt8*> meshes;
	for (TESObjectCELL* c : ExploreCells())
	{
		UInt32* h = c ? *(UInt32**)((UInt8*)c + G(0x60, 0x64)) : nullptr;
		if (!h || IsBadReadPtr(h, 12) || !h[1] || h[2] > 64 || IsBadReadPtr((void*)h[1], h[2] * 4)) continue;
		for (UInt32 i = 0; i < h[2]; ++i)
			if (UInt8* m = ((UInt8**)h[1])[i]) meshes.push_back(m);
	}
	return meshes;
}

std::vector<NavMeshView> LoadedNavMeshes()
{
	std::vector<NavMeshView> views;
	NavMeshView v;
	for (UInt8* m : CellMeshes())
		if (ReadMesh(m, &v)) views.push_back(v);
	return views;
}

static bool PlayerNavMesh(PlayerCharacter* player, NavMeshView* out, bool* offMapOut = nullptr)
{
	std::vector<UInt8*> candidates = CellMeshes();
	std::vector<UInt8*> meshes;
	NavMeshView view;
	for (size_t i = 0; i < candidates.size() && meshes.empty(); ++i)
		if (ReadMesh(candidates[i], &view) && NavFindTriangle(view, player->posX, player->posY, player->posZ, false) >= 0)
			meshes.push_back(candidates[i]);
	// Standing off the map (Anchorage's cliffs: the simulation sets the player down beside a small mesh,
	// and every walk there went in a straight line into a rock, 2026-11-25): the mesh with a triangle
	// nearest the feet, within 1000; the route starts from that triangle.
	float bestApart = 1000;
	bool offMap = meshes.empty();
	for (size_t i = 0; i < candidates.size() && offMap; ++i)
	{
		if (!ReadMesh(candidates[i], &view)) continue;
		int t = NavFindTriangle(view, player->posX, player->posY, player->posZ, true);
		if (t < 0) continue;
		const NavTri& tri = view.tris[t];
		float c[3] = { 0, 0, 0 };
		for (int k = 0; k < 3; ++k) for (int d = 0; d < 3; ++d) c[d] += view.verts[tri.v[k] * 3 + d] / 3;
		float apart = sqrtf((c[0] - player->posX) * (c[0] - player->posX) + (c[1] - player->posY) * (c[1] - player->posY) + (c[2] - player->posZ) * (c[2] - player->posZ));
		if (apart < bestApart) { bestApart = apart; meshes.assign(1, candidates[i]); }
	}
	if (meshes.empty()) return false;
	if (offMapOut) *offMapOut = offMap;
	void* meshVtable = *(void**)meshes[0];
	// The others too, whether or not a link leads to them: Anchorage's cliffs start on a 12-triangle
	// island with no edge leading out (2026-11-25). Edges lying on each other are joined below
	// (NavStitch); a mesh that meets none stays apart, as before.
	UInt32 vertsIn = 0, trisIn = 0;
	for (UInt8* m : candidates)
	{
		NavMeshView v;
		if (meshes.size() >= 64 || std::find(meshes.begin(), meshes.end(), m) != meshes.end() || IsBadReadPtr(m, 4) || *(void**)m != meshVtable || !ReadMesh(m, &v)) continue;
		if (vertsIn + v.numVerts + 20000 >= 65535 || trisIn + v.numTris + 10000 >= 32767) continue;
		vertsIn += v.numVerts; trisIn += v.numTris;
		meshes.push_back(m);
	}

	struct Link { size_t tri; int edge; UInt8* mesh; UInt32 triThere; };
	std::vector<Link> links;
	std::vector<size_t> triBase;
	g_navVerts.clear();
	g_navTris.clear();
	for (size_t m = 0; m < meshes.size(); ++m)	// grows while it runs: breadth first over the links
	{
		ReadMesh(meshes[m], &view);
		size_t vertBase = g_navVerts.size() / 3;
		triBase.push_back(g_navTris.size());
		g_navVerts.insert(g_navVerts.end(), view.verts, view.verts + view.numVerts * 3);
		const UInt32* linkData = *(const UInt32**)(meshes[m] + 0x4C);
		UInt32 linkCount = *(UInt32*)(meshes[m] + 0x50);
		if (!linkData || linkCount > 4096 || IsBadReadPtr(linkData, linkCount * 12)) linkCount = 0;
		for (unsigned t = 0; t < view.numTris; ++t)
		{
			NavTri tri = view.tris[t];
			for (int e = 0; e < 3; ++e)
			{
				tri.v[e] = (unsigned short)(tri.v[e] + vertBase);
				if (tri.flags & (1u << e))
				{
					// An edge into another mesh: remembered, and pointed at its triangle once that mesh is in.
					UInt32 k = (unsigned short)tri.edge[e];
					UInt32* info = k < linkCount ? (UInt32*)linkData[k * 3 + 1] : nullptr;	// its first field is the mesh's form id
					UInt8* other = info && !IsBadReadPtr(info, 4) ? (UInt8*)LookupFormByID(*info) : nullptr;
					tri.edge[e] = -1;
					if (!other || IsBadReadPtr(other, 4) || *(void**)other != meshVtable) continue;
					links.push_back({ g_navTris.size(), e, other, linkData[k * 3 + 2] & 0xFFFF });
					NavMeshView next;
					if (std::find(meshes.begin(), meshes.end(), other) == meshes.end() && meshes.size() < 64 && ReadMesh(other, &next)
						&& g_navVerts.size() / 3 + next.numVerts + 20000 < 65535 && g_navTris.size() + next.numTris + 10000 < 32767)
						meshes.push_back(other);
				}
				else if (tri.edge[e] >= 0) tri.edge[e] = (short)(tri.edge[e] + triBase[m]);
			}
			g_navTris.push_back(tri);
		}
	}
	for (const Link& link : links)
	{
		size_t m = std::find(meshes.begin(), meshes.end(), link.mesh) - meshes.begin();
		if (m >= triBase.size()) continue;	// that mesh was not taken in
		size_t there = triBase[m] + link.triThere;
		if (there < (m + 1 < triBase.size() ? triBase[m + 1] : g_navTris.size())) g_navTris[link.tri].edge[link.edge] = (short)there;
	}
	NavStitch(g_navVerts.data(), g_navTris);
	*out = { g_navVerts.data(), (unsigned)(g_navVerts.size() / 3), g_navTris.data(), (unsigned)g_navTris.size() };
	return true;
}

// Where the player is walking to. Set by a click; followed every frame until reached or given up.
struct WalkGoal
{
	bool active;
	float x, y, z;
	TESObjectREFR* use;			// activate this on arrival; null = just walk there
	std::vector<NavPoint> path;	// points still to walk to, in order; the last is the goal
	size_t next;
	DWORD lastProgress;			// last time the player got closer to its current way point
	float bestDistance;
	bool onMesh;				// false: no navmesh route, walking a straight line
	int replans;				// times a new route was planned after getting stuck
	bool atShape;				// the goal is the place clicked on the thing's shape, not its anchor (see UseGoal)
	std::vector<NavPoint> avoid;	// way points the walker stuck at on this order: the next plan goes another way
	bool exact;					// a way given point by point (WalkPath): walked as it is, to the last point's middle
};
static WalkGoal g_goal;
static DWORD g_messageShownAt = 0;	// when a message box last came up (a door that answers with one is not tried again)

static void ClearGoal() { g_goal.active = false; g_goal.use = nullptr; g_goal.path.clear(); }
void WalkStop() { ClearGoal(); }	// combat.cpp: the player has walked up to the enemy it means to strike
bool Walking() { return g_goal.active; }
void WalkPath(const std::vector<NavPoint>& way)
{
	ClearGoal();
	g_goal.avoid.clear();
	g_goal.path = way;
	g_goal.x = way.back().x; g_goal.y = way.back().y; g_goal.z = way.back().z;
	g_goal.next = 0;
	g_goal.replans = 3;	// no other way is looked for
	g_goal.lastProgress = GetTickCount();
	g_goal.bestDistance = 1e30f;
	g_goal.atShape = false;
	g_goal.active = g_goal.onMesh = g_goal.exact = true;
}

// Whether the character can walk from one point to the other in a straight line: ground all the way, no step up higher than
// a curb, no drop, and nothing at knee height across the width of the body.
static bool WalkableLine(TESObjectCELL* cell, const NavPoint& from, const NavPoint& to)
{
	const float kSample = 24, kStepUp = 24, kDrop = 60, kHalfBody = 24;
	float dx = to.x - from.x, dy = to.y - from.y, length = hypotf(dx, dy);
	if (!cell || length < 1) return false;
	int samples = (int)ceilf(length / kSample);
	float side[2] = { -dy / length * kHalfBody, dx / length * kHalfBody };
	NavPoint at = from;
	for (int i = 1; i <= samples; ++i)
	{
		NavPoint next = { from.x + dx * i / samples, from.y + dy * i / samples, at.z };
		RayHit hit;
		const float above[3] = { next.x, next.y, at.z + 45 }, below[3] = { next.x, next.y, at.z - kDrop };
		if (!RayCast(cell, above, below, &hit) || hit.pos[2] - at.z > kStepUp) return false;
		next.z = hit.pos[2];
		for (int k = -1; k <= 1; ++k)
		{
			const float a[3] = { at.x + side[0] * k, at.y + side[1] * k, at.z + 45 }, b[3] = { next.x + side[0] * k, next.y + side[1] * k, next.z + 45 };
			if (RayCast(cell, a, b, &hit)) return false;
		}
		at = next;
	}
	return fabsf(at.z - to.z) < 45;	// the same floor as the place asked for
}

static void SetGoal(PlayerCharacter* player, float x, float y, float z, TESObjectREFR* use, bool replan = false)
{
	if (!replan) { g_goal.avoid.clear(); g_goal.atShape = false; }
	g_goal.exact = false;
	g_goal.active = true;
	g_goal.x = x; g_goal.y = y; g_goal.z = z;
	g_goal.use = use;
	g_goal.next = 0;
	g_goal.replans = 0;
	g_goal.lastProgress = GetTickCount();
	g_goal.bestDistance = 1e30f;
	NavMeshView mesh = {};
	NavPoint start = { player->posX, player->posY, player->posZ }, end = { x, y, z };
	bool offMap = false;
	g_goal.onMesh = PlayerNavMesh(player, &mesh, &offMap) && NavFindPath(mesh, start, end, g_goal.path, &g_goal.avoid);
	// The stuck way point was the only way through (a cave's neck in the AntAgonizer's lair, rubble in
	// Grayditch, 2026-12-03): the same route again, side-stepping, not a straight line into the rock.
	if (!g_goal.onMesh && replan && !g_goal.avoid.empty() && mesh.numTris)
		g_goal.onMesh = NavFindPath(mesh, start, end, g_goal.path, nullptr);
	// The game's map often has no link across a curb, and a click on the other side of a street walked round the block
	// or stopped short (CheerfulOptimist, 2026-12-25). A way round loses to a straight line that can be walked, from here
	// or from a place further on along the way (the Super-Duper Mart's left door has such a curb 1000 long before it).
	if (g_goal.onMesh && !replan && !g_goal.path.empty())
	{
		auto apart = [](const NavPoint& a, const NavPoint& b) { return hypotf(a.x - b.x, a.y - b.y); };
		std::vector<NavPoint> way = { start };
		way.insert(way.end(), g_goal.path.begin(), g_goal.path.end());
		float left = 0;
		for (size_t i = 1; i < way.size(); ++i) left += apart(way[i - 1], way[i]);
		bool shortOf = apart(way.back(), end) > 70, cut = false;
		int tries = 0;	// a line of 1500 is some 250 rays
		for (size_t i = 1; i < way.size() && !cut; ++i)
		{
			float leg = apart(way[i - 1], way[i]);
			for (float gone = 0; (gone == 0 || gone < leg) && !cut && tries < 8; gone += 200)
			{
				float k = leg > 0 ? gone / leg : 0;
				NavPoint from = { way[i - 1].x + (way[i].x - way[i - 1].x) * k, way[i - 1].y + (way[i].y - way[i - 1].y) * k, way[i - 1].z + (way[i].z - way[i - 1].z) * k };
				float straight = apart(from, end), rest = left - gone;
				if (straight > 1500 || !(shortOf || rest > straight * 1.2f + 60)) continue;
				++tries;
				// A thing is walked up to, not into: a door's own leaf would stop the line.
				float keep = use && straight > 0 ? (std::max)(0.0f, straight - kUseDistance * 0.7f) / straight : 1;
				if (!WalkableLine(player->parentCell, from, { from.x + (end.x - from.x) * keep, from.y + (end.y - from.y) * keep, end.z })) continue;
				Log("walk:   the way by the map is %.0f from (%.0f %.0f)%s, the straight line %.0f: straight there", rest, from.x, from.y, shortOf ? " and stops short" : "", straight);
				g_goal.path.assign(way.begin() + 1, way.begin() + i);
				if (gone > 0) g_goal.path.push_back(from);
				g_goal.path.push_back(end);
				cut = true;
			}
			left -= leg;
		}
	}
	// Off the map and the place clicked in plain sight: straight there, as a player steers where there is
	// no map at all (Anchorage's cliff path, 3500 units with none). The route by the nearest mesh is for
	// when the line is blocked. In sight = nothing in the collision world between at knee height.
	if (g_goal.onMesh && offMap && player->parentCell && !replan)
	{
		float from[3] = { player->posX, player->posY, player->posZ + 45 }, to[3] = { x, y, z + 45 };
		RayHit hit;
		// Or the route by the mesh ends no nearer the place than the player stands now: on Anchorage's cliff
		// path a click ahead, behind a rock, walked the player back to the island the route starts on.
		bool nearer = !g_goal.path.empty() && hypotf(g_goal.path.back().x - x, g_goal.path.back().y - y) < hypotf(player->posX - x, player->posY - y) - 50;
		if (!RayCast(player->parentCell, from, to, &hit) || !nearer) g_goal.onMesh = false;
	}
	if (!g_goal.onMesh)
	{
		g_goal.path.clear();
		g_goal.path.push_back(end);
	}
	// The map ends before the point asked for (the Washington Monument's elevator has none, nor has many a
	// corner indoors), and from where the route ends the point is in plain sight: walked to in a straight
	// line from there. In sight = the collision world has nothing between the two at knee height.
	// shortcut: a gap in the floor between the two is not looked for; test the ground along the line if anyone falls.
	if (g_goal.onMesh && !g_goal.path.empty() && player->parentCell)
	{
		const NavPoint last = g_goal.path.back();
		float from[3] = { last.x, last.y, last.z + 45 }, to[3] = { x, y, z + 45 };
		RayHit hit;
		bool blocked = RayCast(player->parentCell, from, to, &hit);
		// What the line meets may be the thing to be used itself (a grate at the end of a pipe with no map
		// in it: the place clicked is on the grate's own bars), or stand within reach of the place: then
		// the walk goes up to 60 units short of it.
		bool own = blocked && use && (hit.ref == use || hypotf(hit.pos[0] - x, hit.pos[1] - y) < kUseDistance * 0.8f);
		if ((last.x - x) * (last.x - x) + (last.y - y) * (last.y - y) > 70 * 70 && fabsf(last.z - z) < 120 && (!blocked || own))
		{
			if (blocked)
			{
				// Met the thing itself: it may be all round the player (inside that pipe the line met the
				// pipe at once), so the place clicked is the mark, 100 short of it. Else 60 short of what was met.
				bool itself = hit.ref == use;
				float tx = itself ? x : hit.pos[0], ty = itself ? y : hit.pos[1], back = itself ? 100.0f : 60.0f;
				float dx = tx - last.x, dy = ty - last.y, length = hypotf(dx, dy);
				float keep = length > back ? (length - back) / length : 0;
				end.x = last.x + dx * keep; end.y = last.y + dy * keep;
			}
			g_goal.path.push_back(end);
		}
	}
	// The route ends at the nearest walkable spot; the real target may be a little further (a door in a wall).
	Log("walk: %s to (%.0f %.0f)%s%s, %d way point(s)", g_goal.onMesh ? "path" : "straight line", x, y,
		use ? " to use " : "", use ? RefName(use) : "", (int)g_goal.path.size());
	if (g_goal.onMesh) Log("walk:   map of %d triangle(s)", (int)mesh.numTris);
}


// Distance from (px, py) to the segment a-b, seen from above.
static float SegmentDistance(float px, float py, float ax, float ay, float bx, float by)
{
	float vx = bx - ax, vy = by - ay;
	float len2 = vx * vx + vy * vy;
	float t = len2 > 0 ? ((px - ax) * vx + (py - ay) * vy) / len2 : 0;
	t = t < 0 ? 0 : t > 1 ? 1 : t;
	float dx = ax + vx * t - px, dy = ay + vy * t - py;
	return sqrtf(dx * dx + dy * dy);
}

// A door on the next stretch of the route that is not open (state 3 closed, 2 opening, 4 closing),
// or null. The game's navmesh runs through doors, so the walker opens them itself, and from a
// distance: a door opened with the player standing against it shoved the player aside and left its
// open leaf between the player and the doorway (Super-Duper Mart back room, 2026-11-18).
static TESObjectREFR* DoorAhead(PlayerCharacter* player, int* state)
{
	for (auto it = player->parentCell->objectList.Begin(); !it.End(); ++it)
	{
		TESObjectREFR* ref = it.Get();
		if (!ref || !ref->baseForm || ref->baseForm->typeID != kForm_Door) continue;
		if (ref->extraDataList.HasType(kExtraData_Teleport)) continue;	// a door to another cell is used only when clicked
		// Not one switched off: Calvert Mansion's foyer has a locked door the game disables until the siege
		// (not drawn, no collision), and every walk into the foyer "stopped at a locked door" (2026-11-25).
		if ((ref->flags & 0x800) || Condition("GetDisabled", ref) != 0) continue;
		float dx = ref->posX - player->posX, dy = ref->posY - player->posY;
		if (dx * dx + dy * dy > 300 * 300 || fabsf(ref->posZ - player->posZ) > 150) continue;
		// Not one behind the player: the route's first stretch starts at the player, so a door the player
		// stands against was always "on the route". Leaving Raven Rock, the shut blast door at the player's
		// back stopped every walk away from it (2026-11-25).
		if (g_goal.next < g_goal.path.size() && dx * (g_goal.path[g_goal.next].x - player->posX) + dy * (g_goal.path[g_goal.next].y - player->posY) <= 0) continue;
		// On the route: near the line player -> next way point -> the two after it.
		float ax = player->posX, ay = player->posY;
		bool onRoute = false;
		for (size_t i = g_goal.next; i < g_goal.path.size() && i < g_goal.next + 3 && !onRoute; ++i)
		{
			onRoute = SegmentDistance(ref->posX, ref->posY, ax, ay, g_goal.path[i].x, g_goal.path[i].y) < 70;
			ax = g_goal.path[i].x; ay = g_goal.path[i].y;
		}
		if (!onRoute) continue;
		*state = (int)Condition("GetOpenState", ref);
		if (*state >= 2 && *state <= 4) return ref;
	}
	return nullptr;
}

// The order "walk up to this and use it". To its anchor point as a rule. A thing whose drawn shape is far
// from its anchor is walked up to where it was clicked: the Jefferson Memorial's pipe grates are a long
// pipe anchored 250 units off and 1400 up, and the player stood under the anchor and used nothing
// (2026-11-24).
static void UseGoal(PlayerCharacter* player, TESObjectREFR* thing)
{
	float at[3] = { thing->posX, thing->posY, thing->posZ }, shape[3];
	bool hit = ExploreHoverPoint(shape);
	bool apart = hit && (hypotf(shape[0] - at[0], shape[1] - at[1]) > 250 || fabsf(shape[2] - at[2]) > 250);
	// The point clicked is already in reach: used from where the player stands. Harold (Oasis) answers
	// only from a patch in front of his face, and every walk to his anchor went round into the tree and
	// off it ("Stand where I can see you", 2026-12-03).
	apart = apart || (hit && hypotf(shape[0] - player->posX, shape[1] - player->posY) < kUseDistance);
	// Harold is a person to the pick (no drawn point), 590 round: standing inside what is drawn of it is reach.
	UInt8* node = SceneNode(thing);
	float* b = node ? *(float**)(node + 0x20) : nullptr;
	if (!apart && b && b[3] > kUseDistance && hypotf(b[0] - player->posX, b[1] - player->posY) < b[3])
	{
		shape[0] = player->posX; shape[1] = player->posY; shape[2] = player->posZ;
		apart = true;
	}
	if (apart) memcpy(at, shape, sizeof at);
	SetGoal(player, at[0], at[1], at[2], thing);
	g_goal.atShape = apart;
	if (apart) Log("walk:   to where it was clicked (%.0f %.0f %.0f): its anchor is at (%.0f %.0f %.0f)", at[0], at[1], at[2], thing->posX, thing->posY, thing->posZ);
}

// Plans the walk again with this shut door and the next way point left out; false when it is the thing
// walked to, or three other ways have been tried already.
static bool PlanAround(PlayerCharacter* player, TESObjectREFR* door, const char* what)
{
	if (g_goal.use == door || g_goal.replans >= 3 || g_goal.next >= g_goal.path.size()) return false;
	int replans = g_goal.replans + 1;
	g_goal.avoid.push_back(g_goal.path[g_goal.next]);
	g_goal.avoid.push_back({ door->posX, door->posY, door->posZ });
	Log("walk: %s (%08lX %s) across the way; planning again another way (%d)", what, door->refID, RefName(door), replans);
	SetGoal(player, g_goal.x, g_goal.y, g_goal.z, g_goal.use, true);
	g_goal.replans = replans;
	return true;
}

// Steers the player along the goal's path. Called every frame while a goal is active.
static void FollowGoal(PlayerCharacter* player)
{
	DWORD now = GetTickCount();
	if (g_goal.use)
	{
		float dx = (g_goal.atShape ? g_goal.x : g_goal.use->posX) - player->posX, dy = (g_goal.atShape ? g_goal.y : g_goal.use->posY) - player->posY;
		if (dx * dx + dy * dy < kUseDistance * kUseDistance)
		{
			ExploreUse(g_goal.use);
			ClearGoal();
			return;
		}
		// Someone who walks on is followed: Sally ran up and down the Engineering Core while "Speak to Sally"
		// waited, and every walk up to her ended where she had been (Mothership Zeta, 2026-11-26).
		UInt8 type = g_goal.use->baseForm ? g_goal.use->baseForm->typeID : 0;
		static DWORD lastChase = 0;
		if ((type == kForm_NPC || type == kForm_Creature) && !g_goal.atShape && now - lastChase > 1000
			&& hypotf(g_goal.use->posX - g_goal.x, g_goal.use->posY - g_goal.y) > 150)
		{
			lastChase = now;
			SetGoal(player, g_goal.use->posX, g_goal.use->posY, g_goal.use->posZ, g_goal.use);
			return;
		}
	}
	// Doors: open the one ahead from a distance, and stand still until it has swung open.
	static DWORD lastDoorCheck = 0, lastDoorUse = 0;
	static bool waitForDoor = false;
	if (now - lastDoorCheck > 150)
	{
		lastDoorCheck = now;
		int state = 0;
		TESObjectREFR* door = DoorAhead(player, &state);
		waitForDoor = door != nullptr;
		// Locked, and the player has no key to it: with the key in the pocket the door is opened like any
		// other (the walk stopped at the Overseer's office with his key just handed over, 2026-11-24).
		ExtraLock* lock = door ? (ExtraLock*)door->extraDataList.GetByType(kExtraData_Lock) : nullptr;
		bool haveKey = lock && lock->data && lock->data->key && Condition("GetItemCount", player, lock->data->key) > 0;
		if (door && state == 3 && Condition("GetLocked", door) != 0 && !haveKey)
		{
			// Walk up to it and stop; clicking the door itself starts the lock picking as usual.
			float dx = door->posX - player->posX, dy = door->posY - player->posY;
			if (dx * dx + dy * dy < 170 * 170)
			{
				// Another way round first, when the door is only on the way (in Olney Powerworks one that wants a
				// key stood across the planned route, with a way round down the hall, 2026-11-25).
				if (PlanAround(player, door, "a locked door")) return;
				Log("walk: stopped at a locked door (%08lX %s)", door->refID, RefName(door));
				ClearGoal();
				return;
			}
			waitForDoor = false;
		}
		else if (door && state == 3 && now - lastDoorUse > 2500)
		{
			// A door that does not open to the player's hand (Vault 101's secret doors: a switch opens them)
			// is tried three times and then left: the walk stood at it for good, trying every 2.5 seconds.
			static TESObjectREFR* tried = nullptr;
			static int tries = 0;
			tries = door == tried ? tries + 1 : 1;
			// One that answered with a message box is done with: each try put "Room Must Be Pressurized" up
			// again (Mothership Zeta's decompression chamber, 2026-11-26).
			if (door == tried && g_messageShownAt > lastDoorUse) tries = 4;
			tried = door;
			// The thing clicked is just out of reach behind that door's wait (the switch beside the secret
			// door in the vault door's hall, 207 away with 190 the reach): once the door has been tried
			// and stayed shut, the thing is used from here.
			if (tries >= 2 && g_goal.use && g_goal.use != door)
			{
				float ux = g_goal.use->posX - player->posX, uy = g_goal.use->posY - player->posY;
				if (ux * ux + uy * uy < 320 * 320)
				{
					ExploreUse(g_goal.use);
					tries = 0;
					ClearGoal();
					return;
				}
			}
			if (tries > 3)
			{
				tries = 0;
				// The same way round as for a locked door: the Hangar's force-field doors open only from a Control
				// at the hall's far end, and every route ran into the first of them (Mothership Zeta, 2026-11-26).
				if (PlanAround(player, door, "a door that does not open")) return;
				Log("walk: the door ahead does not open");
				HudLog("The door does not open.");
				ClearGoal();
				return;
			}
			Log("walk: opening the door ahead");
			ExploreUse(door);
			lastDoorUse = now;
		}
	}
	if (waitForDoor)
	{
		g_goal.lastProgress = now;
		return;
	}
	while (g_goal.next < g_goal.path.size())
	{
		const NavPoint& p = g_goal.path[g_goal.next];
		bool last = g_goal.next + 1 == g_goal.path.size();
		float dx = p.x - player->posX, dy = p.y - player->posY;
		float distance = sqrtf(dx * dx + dy * dy);
		if (distance < (last ? g_goal.exact || (g_tactics && !g_goal.use) ? 12 : kArriveDistance : g_goal.exact ? 18 : 30))
		{
			++g_goal.next;
			g_goal.bestDistance = 1e30f;
			g_goal.lastProgress = now;
			continue;
		}
		if (distance < g_goal.bestDistance - 4) { g_goal.bestDistance = distance; g_goal.lastProgress = now; }
		// Stuck: side-step for a moment (alternating sides), and give up after three seconds of no progress.
		DWORD stalled = now - g_goal.lastProgress;
		// Boxed in with no jump (Space ends turns): pushed onto the Rangers' junk on the Statesman Hotel roof,
		// then into their sandbag fort, whose walls the map does not know (every route out ran into one, and
		// the routes planned round them ended inside), 2026-12-03. Outside a fight, a way point this near is
		// hopped onto, as Fallout's hexes never knew such pockets. Only with floor all round it: the map runs up to
		// the floor's edge by the Super-Duper Mart's inner door, and the player slid off and fell out of the world (2026-12-22).
		bool hop = stalled > 3000 && distance < 120 && fabsf(p.z - player->posZ) < 80 && (CombatWalkBudget() < 0 || g_tactics);
		RayHit floor;	// last the way point's own: the map can run under the floor, and the hop set the player into it
		for (int i = 0; hop && i < 5; ++i)
		{
			float x = p.x + (i == 0 ? 40 : i == 1 ? -40 : 0), y = p.y + (i == 2 ? 40 : i == 3 ? -40 : 0);
			const float above[3] = { x, y, p.z + 60 }, below[3] = { x, y, p.z - 60 };
			hop = RayCast(player->parentCell, above, below, &floor);
		}
		if (hop)
		{
			Log("walk: stuck %.0f from the next way point; a hop onto it at (%.0f %.0f %.0f), the floor at %.0f", distance, p.x, p.y, p.z, floor.pos[2]);
			char line[64];
			sprintf_s(line, "player.SetPos x %.0f", p.x); RunConsoleLine(line);
			sprintf_s(line, "player.SetPos y %.0f", p.y); RunConsoleLine(line);
			sprintf_s(line, "player.SetPos z %.0f", floor.pos[2] + 8); RunConsoleLine(line);
			g_goal.lastProgress = now;
			return;
		}
		if (stalled > 3000 && g_goal.replans < 3)
		{
			// Stuck (a corner the route cuts, someone in the way, a ledge the map calls walkable): a new
			// route from here that does not go by this way point, three times at most. (It planned the
			// same route again until 2026-11-24, and stood in a Springvale ruin under a way point 62 up.)
			int replans = g_goal.replans + 1;
			Log("walk: stuck %.0f units from the next way point; planning again another way (%d)", distance, replans);
			Log("walk:   player (%.0f %.0f %.0f), way point %d of %d (%.0f %.0f %.0f)", player->posX, player->posY, player->posZ,
				(int)g_goal.next, (int)g_goal.path.size(), p.x, p.y, p.z);
			g_goal.avoid.push_back(p);
			SetGoal(player, g_goal.x, g_goal.y, g_goal.z, g_goal.use, true);
			g_goal.replans = replans;
			return;
		}
		if (stalled > 3000)
		{
			Log("walk: gave up %.0f units from the next way point", distance);
			Log("walk:   player (%.0f %.0f %.0f), way point %d of %d (%.0f %.0f %.0f)", player->posX, player->posY, player->posZ,
				(int)g_goal.next, (int)g_goal.path.size(), p.x, p.y, p.z);
			ClearGoal();
			return;
		}
		float heading = atan2f(dx, dy);	// 0 = north (+Y), clockwise
		if (stalled > 500) heading += ((stalled / 700) % 2 ? -1.22f : 1.22f);
		player->rotZ = heading;
		g_wantForward = true;
		return;
	}
	Log("walk: arrived at (%.0f %.0f)", player->posX, player->posY);
	// As near as the map goes and the thing just past a counter: used all the same (the Soil Stradivarius
	// on its table behind the counter in Vault 92, 204 from the nearest floor, 2026-12-03). Farther than
	// that it is dropped.
	if (g_goal.use && hypotf(g_goal.use->posX - player->posX, g_goal.use->posY - player->posY) < 300) ExploreUse(g_goal.use);
	ClearGoal();
}

extern float g_isoCutHeight;
static bool g_fadeIndoors = true;	// ini [Camera] FadeIndoors

// Where the pointer's ray starts; false when the pointer is not over the game's window.
static bool CursorRay(const float* camPos, const float* right, const float* up, float origin[3], POINT* cursor, RECT* client)
{
	if (GetForegroundWindow() != g_hwnd || !GetCursorPos(cursor) || !ScreenToClient(g_hwnd, cursor) || !GetClientRect(g_hwnd, client)
		|| cursor->x < 0 || cursor->y < 0 || cursor->x >= client->right || cursor->y >= client->bottom) return false;
	float halfWidth = g_isoOrthoWidth / 2;
	float halfHeight = halfWidth * client->bottom / client->right;
	float sx = (cursor->x * 2.0f / client->right - 1) * halfWidth;
	float sy = (1 - cursor->y * 2.0f / client->bottom) * halfHeight;
	for (int i = 0; i < 3; ++i) origin[i] = camPos[i] + right[i] * sx + up[i] * sy;
	return true;
}

// ---- action mode (ini [Combat] Mode=Action): fights in real time, as a twin-stick shooter ---------------
// The keys move, the pointer aims, a held button fires: the right one always, the left one with the weapon
// out and the pointer not on something to use or talk to. While firing, and half a second after, the player
// faces the pointer and the keys go forward, back and sideways from there (true = that stance; the walk code
// is skipped). A shot goes at the enemy the pointer is on, else at the enemy nearest the pointer along the line
// of fire (g_playerTarget, as in a turn fight: the game's own aim follows the camera, into the floor), else
// along that line at chest height.
// shortcut: keyboard and mouse only, and the bar still shows the turn rules' numbers; a pad and its own
// read-outs come when the mode is kept.
static bool ActionStance(PlayerCharacter* player, const float* camPos, const float* dir, const float* right, const float* up, float across, float upward)
{
	static int button = 0;			// the mouse button that fires, while it is held
	static DWORD stanceUntil = 0, lockAt = 0;
	static bool leftWas = false, rightWas = false, stanceWas = false;
	bool left = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0, rightDown = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;
	bool leftPressed = left && !leftWas, rightPressed = rightDown && !rightWas;
	leftWas = left;
	rightWas = rightDown;
	DWORD now = GetTickCount();
	if (button && !(GetAsyncKeyState(button) & 0x8000)) { button = 0; Log("action: button up after %d round(s)", g_actionShots); }
	float origin[3], hit[3];
	POINT cursor;
	RECT client;
	bool stance = false;
	bool padAim = g_pad[2] != 0 || g_pad[3] != 0;	// the pad's right stick: facing that way, firing or not
	if ((button || leftPressed || rightPressed || padAim || now < stanceUntil) && CursorRay(camPos, right, up, origin, &cursor, &client))
	{
		float t = (player->posZ - origin[2]) / dir[2];
		for (int i = 0; i < 3; ++i) hit[i] = origin[i] + dir[i] * t;
		float cutZ = g_isoCutHeight > 0 ? player->posZ + g_isoCutHeight : 1e9f;
		bool onSurface = PickSurface(player->parentCell, origin, dir, cutZ, hit);
		TESObjectREFR* hover = ExploreHover(origin, dir, cutZ, onSurface ? hit : nullptr);
		// The pointer on an enemy: a friend under it is never locked (a companion crossing the line of fire, the
		// Protectron in its pod in the Super-Duper Mart, 2026-12-19); shots then go along the line as with nobody there.
		bool foe = hover && hover->baseForm && (hover->baseForm->typeID == kForm_NPC || hover->baseForm->typeID == kForm_Creature)
			&& Condition("GetDead", hover) == 0 && Hostile(hover, player);
		// Not for a click on the bar or the map. The pad's trigger fires wherever its pointer stands: aimed
		// down the screen, the pointer was on the bar and the trigger did nothing (2026-12-19).
		if (!button && (leftPressed || rightPressed)
			&& (g_padTrigger || (!HudMouse((float)cursor.x, (float)cursor.y, (float)client.bottom, false)
				&& !MinimapContains((float)cursor.x, (float)cursor.y, (float)client.right, (float)client.bottom))))
		{
			if (rightPressed) button = VK_RBUTTON;
			else if ((!hover || foe) && Condition("IsWeaponOut", player) != 0) button = VK_LBUTTON;
			if (button) { Log("action: firing with the %s button", button == VK_RBUTTON ? "right" : "left"); g_actionShots = 0; }
		}
		if (button || padAim) stanceUntil = now + 500;
		stance = now < stanceUntil;
		if (stance)
		{
			// The line of fire: from the player's chest to chest height over the point under the pointer.
			float chest[3] = { player->posX, player->posY, player->posZ + kTargetHeight };
			float to[3] = { hit[0] - chest[0], hit[1] - chest[1], hit[2] + kTargetHeight - chest[2] };
			float flat = hypotf(to[0], to[1]);
			if (flat < 250) to[2] = 0;	// a step beside the player is not a steep shot
			if (flat > 30)				// the pointer on the player itself: the line stays as it was
			{
				player->rotZ = atan2f(to[0], to[1]);
				for (int i = 0; i < 3; ++i) g_actionAim[i] = chest[i] + to[i] * (5000 / flat);
				g_actionAimAt = now;
			}
			if (now - lockAt > 150)	// asking the game about everyone near is not for every frame
			{
				lockAt = now;
				TESObjectREFR* lock = foe ? hover : nullptr;
				float ux = sinf(player->rotZ), uy = cosf(player->rotZ), best = 1e9f;
				if (!lock)
					for (TESObjectREFR* a : NearbyActors())
					{
						float dx = a->posX - player->posX, dy = a->posY - player->posY;
						float along = dx * ux + dy * uy, off = fabsf(dx * uy - dy * ux), toPointer = hypotf(a->posX - hit[0], a->posY - hit[1]);
						if (a == g_playerTarget) toPointer -= 120;	// the one locked stays unless another is clearly nearer the pointer
						if (a == player || along < 30 || along > 6000 || off > 100 + along * 0.18f || toPointer >= best) continue;
						if (Condition("GetDead", a) != 0 || !Hostile(a, player)) continue;
						// Not one behind a wall: the first thing between the two chests has to be it, or stand right by it.
						float there[3] = { a->posX, a->posY, a->posZ + kTargetHeight };
						RayHit met;
						if (RayCast(player->parentCell, chest, there, &met) && met.ref != a
							&& hypotf(met.pos[0] - there[0], met.pos[1] - there[1]) > 80) continue;
						best = toPointer;
						lock = a;
					}
				if (lock != g_playerTarget) Log("action: locked on %08lX %s", lock ? lock->refID : 0, lock ? RefName(lock) : "(nobody)");
				g_playerTarget = lock;
			}
		}
	}
	if (!stance)
	{
		button = 0;
		stanceUntil = 0;
		if (stanceWas) g_playerTarget = nullptr;	// a pointer kept would steer a later shot at someone long gone
		stanceWas = false;
		return false;
	}
	stanceWas = true;
	ClearGoal();
	g_actionStance = true;
	g_actionFire = button != 0;
	if (across != 0 || upward != 0)
	{
		// The keys' screen direction seen from where the player faces, eight ways: Forward, Backward, the strafes.
		int keys = StanceKeys(g_isoYaw * 3.14159265f / 180 + atan2f(across, upward) - player->rotZ);
		g_wantForward = (keys & 1) != 0;
		g_wantStrafe = keys >> 1;
	}
	return true;
}

static float g_cursorRay[6];	// the pointer's ray: origin, direction (debug "!drawn here")
static void MouseWalk(PlayerCharacter* player, const float* camPos, const float* dir, const float* right, const float* up)
{
	g_wantForward = false;
	g_wantStrafe = 0;
	g_actionStance = g_actionFire = false;
	// The right button's press, followed every frame so that a release outside a fight is not missed.
	static bool rightWas = false;
	bool rightDown = GetForegroundWindow() == g_hwnd && (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;
	bool rightPressed = rightDown && !rightWas;
	rightWas = rightDown;
	if (g_isoOrthoWidth <= 0 || MenuMode())
	{
		ClearGoal();
		return;
	}
	float budget = CombatWalkBudget();	// < 0: not in a fight
	if (budget == 0) ClearGoal();		// in a fight and not allowed to move

	// W, A, S, D walk up, left, down and right on the screen: the player turns that way and walks
	// forward (Forward stays the game's; the others are switched off in IsoSetup). Not in a fight
	// outside the player's turn.
	if (budget != 0 && GetForegroundWindow() == g_hwnd)
	{
		auto held = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) ? 1.0f : 0.0f; };
		float across = held('D') - held('A'), upward = held('W') - held('S');
		static float was[2] = { 0, 0 };	// for the log: a key change, with where the player is
		if (across != was[0] || upward != was[1])
		{
			Log("keys: walk %+.0f %+.0f; player at (%.0f %.0f), view yaw %.0f", across, upward, player->posX, player->posY, g_isoYaw);
			was[0] = across;
			was[1] = upward;
		}
		across += g_pad[0];	// the pad's left stick walks as the keys do, in any direction
		upward += g_pad[1];
		if (g_padUse)
		{
			// The pad's A in action mode, where the pointer aims: walk up to the nearest thing to use, or person to talk to.
			g_padUse = false;
			TESObjectREFR* nearest = nullptr;
			float best = 450;
			for (TESObjectREFR* thing : ExploreUsable())
			{
				float away = hypotf(thing->posX - player->posX, thing->posY - player->posY);
				bool person = thing->baseForm && (thing->baseForm->typeID == kForm_NPC || thing->baseForm->typeID == kForm_Creature);
				if (away >= best || thing->parentCell != player->parentCell || fabsf(thing->posZ - player->posZ) > 150) continue;
				if (person && Condition("GetDead", thing) == 0 && Hostile(thing, player)) continue;
				best = away;
				nearest = thing;
			}
			Log("pad: use, nearest %08lX %s", nearest ? nearest->refID : 0, nearest ? RefName(nearest) : "(nothing near)");
			if (nearest) { UseGoal(player, nearest); return; }
		}
		if (g_actionMode && budget < 0 && ActionStance(player, camPos, dir, right, up, across, upward)) return;
		if (g_tactics && budget > 0) { if (across != 0 || upward != 0) TacPan(across, upward); }	// in its fights the keys move the view
		else if (across != 0 || upward != 0)
		{
			ClearGoal();
			player->rotZ = g_isoYaw * 3.14159265f / 180 + atan2f(across, upward);	// screen up = the camera's heading
			g_wantForward = true;
			return;
		}
	}

	POINT cursor;
	RECT client;
	float origin[3], hit[3];
	if (CursorRay(camPos, right, up, origin, &cursor, &client))
	{
		float t = (player->posZ - origin[2]) / dir[2];	// dir[2] is never 0: pitch is below horizontal
		for (int i = 0; i < 3; ++i) hit[i] = origin[i] + dir[i] * t;
		// The real surface when the collision world has one there (slopes, stairs, upper floors).
		float cutZ = g_isoCutHeight > 0 ? player->posZ + g_isoCutHeight : 1e9f;
		bool onSurface = PickSurface(player->parentCell, origin, dir, cutZ, hit);
		// Where a walk order goes (PickWalkSurface, ray.cpp), worked out only for one: it picks the drawn scene.
		float ground[3];
		auto aim = [&]() { if (!onSurface || !PickWalkSurface(player->parentCell, origin, dir, cutZ, ground)) memcpy(ground, hit, sizeof ground); };
		memcpy(g_cursorRay, origin, sizeof origin);	// for "!drawn here"
		memcpy(g_cursorRay + 3, dir, 3 * sizeof(float));

		bool down = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
		static bool wasDown = false;
		static DWORD lastPlan = 0;
		static bool holdWalk = false;	// the press was a walk order on the ground: holding keeps walking at the cursor
		bool pressed = down && !wasDown;
		wasDown = down;
		DWORD now = GetTickCount();
		// A click on the bar or the aimed-shot panel is for them, not an order in the world.
		g_onInterface = HudMouse((float)cursor.x, (float)cursor.y, (float)client.bottom, pressed)
			|| MinimapContains((float)cursor.x, (float)cursor.y, (float)client.right, (float)client.bottom);
		if (g_onInterface) down = pressed = false;
		if (pressed)
			Log("pick: cursor (%ld %ld) -> world (%.0f %.0f %.0f); player (%.0f %.0f %.0f)",
				cursor.x, cursor.y, hit[0], hit[1], hit[2], player->posX, player->posY, player->posZ);

		// The hex pointed at: the point a walk order would go to, not the ray's first hit. By the Super-Duper Mart's
		// entrance something not drawn hangs over the floor, and half the board there took no pointer (2026-12-23).
		static float hex[3];
		static float hexRay[6];
		static DWORD hexAt = 0;
		if (g_tactics && !g_onInterface && (pressed || now - hexAt > 250 || (now - hexAt > 30 && memcmp(hexRay, g_cursorRay, sizeof hexRay))))
		{
			aim();
			memcpy(hex, ground, sizeof hex);
			memcpy(hexRay, g_cursorRay, sizeof hexRay);
			hexAt = now;
		}
		if (budget >= 0)
		{
			// In a fight a click is an attack order or a walk order, and only on the player's turn.
			CombatHover(hit, hex);
			// A usable thing under the pointer, people left to the fight: a click walks up and uses it, the
			// walk paid in action points as any walk. Anchorage's depot fight is fought round the fuel tanks
			// it asks the player to blow up, and a click on one only walked (2026-11-25).
			// shortcut: the use itself costs nothing; Fallout 1 charged action points for it.
			TESObjectREFR* thing = ExploreHover(origin, dir, cutZ, onSurface ? hit : nullptr, true);
			// Not a door to another place: Fallout 1 kept the player on the map until the fight was over. A click
			// beside an alien on the Bridge's arrival pad used its teleporter, and the fight went back and forth
			// between two cells (Mothership Zeta, 2026-12-03).
			if (thing && thing->baseForm && thing->baseForm->typeID == kForm_Door && thing->extraDataList.HasType(kExtraData_Teleport))
			{
				if (pressed) HudLog("You cannot leave during a fight.");
				thing = nullptr;
			}
			// Right button: the aimed-shot panel for the enemy under the pointer (Fallout 1's called shot).
			if (rightPressed && thing && CombatPointedAt() == nullptr) CombatShootThing(thing);	// a thing, no enemy: fire at it
			else if (rightPressed) CombatAimToggle();
			if (g_tactics) { if (pressed && !TacClick(hit)) TacWalkOrder(hex, thing); }
			else if (down && CombatClick(hit, pressed)) ClearGoal();
			else if (pressed && thing) { UseGoal(player, thing); lastPlan = now; }
			else if (pressed) { aim(); SetGoal(player, ground[0], ground[1], ground[2], nullptr); lastPlan = now; holdWalk = true; }
		}
		else
		{
			// Exploring: click a thing to walk up and use it, click or drag on the ground to walk there.
			TESObjectREFR* hover = ExploreHover(origin, dir, cutZ, onSurface ? hit : nullptr);
			if (g_tactics) TacExplore(hex, false);
			if (rightPressed) Log("right: pointer (%ld %ld) over %08lX", cursor.x, cursor.y, hover ? hover->refID : 0);
			// Right button on a character: attack it (asks once more first), as Fallout 1's attack cursor.
			if (rightPressed && hover && hover->baseForm && (hover->baseForm->typeID == kForm_NPC || hover->baseForm->typeID == kForm_Creature))
				CombatProvoke(hover);
			else if (rightPressed && hover) CombatShootThing(hover);
			// A nameless breakable thing (Warrington's electric boxes, moveable statics that blow): the first
			// drawn under the pointer, as the game's own crosshair would take it (Tenpenny Tower, 2026-12-03).
			else if (rightPressed)
				for (const PickHit& h : PickDrawn(origin, dir, 12000))
					if (h.ref && h.ref != player && h.ref->baseForm && h.ref->baseForm->typeID != kForm_Static)	// walls between are cut or faded
					{
						if (h.ref->baseForm->typeID == kForm_MoveableStatic) CombatShootThing(h.ref);
						break;
					}
			if (pressed)
			{
				float keypad[3];
				if (hover && ExploreKeypadKey(hover))
				{
					ExploreKeypadPlace(hover, keypad);
					SetGoal(player, keypad[0], keypad[1], keypad[2] - 90, nullptr);	// walked up to; the keyboard presses its keys
				}
				else if (hover && ExploreTheft(hover))
				{
					// Someone's: the first click only says so, a second within three seconds takes it.
					static UInt32 asked = 0;
					static DWORD askedAt = 0;
					if (asked == hover->refID && now - askedAt < 3000) { asked = 0; UseGoal(player, hover); }
					else { asked = hover->refID; askedAt = now; HudLog((std::string(RefName(hover)) + " is not yours. Click again to steal it.").c_str()); }
				}
				else if (hover) UseGoal(player, hover);
				else { aim(); if (g_tactics) TacExplore(ground, true); SetGoal(player, ground[0], ground[1], ground[2], nullptr); holdWalk = true; }
				lastPlan = now;
			}
		}
		// Holding the button on the ground keeps re-aiming the walk at the cursor. Outside a fight also after
		// a walk has ended (arrived, or given up at the foot of a stair): held, it stopped there for good, and
		// the stairs took clicking about (user, 2026-12-16).
		if (!down) holdWalk = false;
		bool walking = g_goal.active && !g_goal.use;
		if (down && !pressed && holdWalk && (walking || budget < 0) && now - lastPlan > 300)
		{
			aim();
			if (g_tactics) TacExplore(ground, true);
			lastPlan = now;
			float dx = ground[0] - (walking ? g_goal.x : player->posX), dy = ground[1] - (walking ? g_goal.y : player->posY);
			if (dx * dx + dy * dy > 80 * 80) SetGoal(player, ground[0], ground[1], ground[2], nullptr);
		}
	}
	if (g_goal.active) FollowGoal(player);
}

static void ActionsFrame();	// S6 logger, defined with the actor code below
static void HideLandLod(bool hide);	// below, by IsoOff
extern float g_isoCutHeight, g_isoCamPos[3], g_isoCutZ;	// S5, defined with the ceiling cut below
static float g_ghostFloorZ = -1e30f;	// a ghost's part below this (the player's feet) is drawn solid

// Where a world point appears in the game window, for the parallel projection. Used by tests and,
// later, by anything drawn over actors.
bool WorldToScreen(const float p[3], POINT* out)
{
	RECT client;
	if (!g_iso || g_isoOrthoWidth <= 0 || !GetClientRect(g_hwnd, &client)) return false;
	const float deg = 3.14159265f / 180;
	float sy = sinf(g_isoYaw * deg), cy = cosf(g_isoYaw * deg);
	float sp = sinf(g_isoPitch * deg), cp = cosf(g_isoPitch * deg);
	float right[3] = { cy, -sy, 0 }, up[3] = { sy * sp, cy * sp, cp };
	float d[3] = { p[0] - g_isoCamPos[0], p[1] - g_isoCamPos[1], p[2] - g_isoCamPos[2] };
	float halfWidth = g_isoOrthoWidth / 2, halfHeight = halfWidth * client.bottom / client.right;
	float x = (d[0] * right[0] + d[1] * right[1]) / halfWidth;
	float y = (d[0] * up[0] + d[1] * up[1] + d[2] * up[2]) / halfHeight;
	out->x = (LONG)((x + 1) / 2 * client.right);
	out->y = (LONG)((1 - y) / 2 * client.bottom);
	return true;
}

// ---- rooms and portals -------------------------------------------------------------------------
// Some interiors (Vault 101) are built from rooms joined by portals. Each frame the engine marks every
// room culled (0x00436B40), then a function of the scene root (ShadowSceneNode, 0x00AE4660: room,
// camera, ?, flag) opens the room it is handed, the one the camera is in, and what that room's portals
// show. Handed no room, it opens none. The isometric camera stands far back and high, outside the
// player's room (a box 376 high in the player's quarters), so the engine drew nothing of the world:
// 0 draw calls (2026-11-23; found with tools/passes.sh, "!rooms" and "!watchroom"). So while the mode is
// on that function is handed the room the player stands in, for the world camera.
// Layouts: scene root 0x0116EFB8, +0x1E0 portal graph, +0x20 its room list of { next, ?, room }; room
// +0xAC multibound, its +0x0C shape: cull result +0x08, and for a box (vtable 0x00DBEEF4) centre +0x0C
// and half extents +0x18 (f3_decomp's BSMultiBoundAABB, and the engine's own code at the addresses above).
// Calls f for every room of the scene: (room, its bound's shape). False from f ends the walk.
template <typename F> static void EachRoom(F f)
{
	UInt8* scene = *(UInt8**)G(0x0116EFB8, 0x011F91C8);
	UInt8* graph = scene ? *(UInt8**)(scene + 0x1E0) : nullptr;
	int guard = 0;
	for (UInt8** node = graph ? *(UInt8***)(graph + 0x20) : nullptr; node && guard < 500 && !IsBadReadPtr(node, 12); node = (UInt8**)node[0], ++guard)
	{
		UInt8* room = node[2];
		UInt8* bound = room && !IsBadReadPtr(room, 0xD4) ? *(UInt8**)(room + 0xAC) : nullptr;
		UInt8* shape = bound && !IsBadReadPtr(bound, 0x10) ? *(UInt8**)(bound + 0x0C) : nullptr;
		if (shape && !IsBadReadPtr(shape, 0x24) && !f(room, shape)) return;
	}
}

// The room to open for this camera: for the world camera while the mode is on, the one the player
// stands in (when the player is in one); otherwise the engine's own answer.
static void* __cdecl RoomForCamera(void* room, void* camera)
{
	PlayerCharacter* player = PlayerCharacter::GetSingleton();
	if (!g_iso || !player || camera != WorldCamera()) return room;
	// The close-up of a face (and the inventory's figure) is a camera that really stands where it looks
	// from: the engine's own answer is right for it. Handed the player's room, with the speaker in the
	// next one, the engine looked for him through a portal from the wrong side and drew nothing: Moriarty
	// walks to his back room while he talks, and his window went black (2026-11-24).
	float shot[3], axis[9];
	if (TalkCamera(shot, axis, axis + 3, axis + 6)) return room;
	// Occlusion planes are put in the world for an eye at street level: a plane in a building's floor says
	// "nothing under me is seen from above". The isometric camera is above: under such a floor in Chevy
	// Chase Lyons' Pride were not drawn at all, only their names on the bar (2026-11-24). Each occluder has
	// a state at +0x40 that the engine sets to 0 every frame (0x00436B40) and this function reads: 0 = to
	// be tested, 1 = in use, anything else = passed over (0x00AE4733). They are all marked passed over,
	// the scene's (portal graph +0x08) and each room's (+0xC0), for this camera.
	UInt8* scene = *(UInt8**)G(0x0116EFB8, 0x011F91C8);
	UInt8* graph = scene ? *(UInt8**)(scene + 0x1E0) : nullptr;
	auto passOver = [](UInt8** item)
	{
		for (int n = 0; item && n < 500 && !IsBadReadPtr(item, 12); item = (UInt8**)item[0], ++n)
			if (item[2] && !IsBadWritePtr(item[2] + 0x40, 4)) *(UInt32*)(item[2] + 0x40) = 2;
	};
	if (graph && !IsBadReadPtr(graph, 0x30)) passOver(*(UInt8***)(graph + 0x08));
	EachRoom([&](UInt8* candidate, UInt8*) { passOver(*(UInt8***)(candidate + 0xC0)); return true; });
	// The room the player stands in, else the nearest (not the room the far camera is in). Handed none, the
	// engine walks no portal, and what stands in the doorways between rooms (the pieces under each portal's
	// "Portal Shared Geometry": a hall's floor, a wall's end) is drawn only for a portal it walked through:
	// standing in a gap between the rooms' boxes, at Butch's mother's quarters, the halls around were black
	// (2026-12-16, found with "!portals" and "!drawn at").
	void* players = nullptr;
	float nearest = 1e30f;
	EachRoom([&](UInt8* candidate, UInt8* shape)
	{
		// shortcut: boxes only (every room seen so far is one); a room of another shape is never the answer.
		const float* c = (const float*)(shape + 0x0C);
		if (*(UInt32*)shape != G(0x00DBEEF4, 0x0101E8E4)) return true;
		float away = 0;	// squared distance from the box; 0 inside
		for (int i = 0; i < 3; ++i)
		{
			float out = fabsf((i == 0 ? player->posX : i == 1 ? player->posY : player->posZ + 60) - c[i]) - c[3 + i];
			if (out > 0) away += out * out;
		}
		if (away < nearest) { nearest = away; players = candidate; }
		return away > 0;
	});
	return players;	// a cell without rooms: none, as for a camera that stands there
}

// After the engine has opened the player's room and what its portals show: every room it left shut is
// opened too, the way the engine opens the camera's room (0x00AE47B4 on): a view frustum of its own made
// from the camera (allocated on the engine's heap; the reset at 0x00436B40 frees it next frame), and the
// cull result 1 on its bound and on the bounds listed at room +0xD0. From the player's room alone the
// engine opens only what the portals show to a camera that is not in the room, and a radroach in the
// next room was an enemy in the black (2026-11-23). A room marked open without a frustum crashes the
// renderer (0x00AE242B reads it), which is why this is done the engine's way and not by the mark alone.
// No occluders are added to these frustums: nothing in such a room is hidden behind another room.
static void OpenRoomsOriginal();
// The engine's function once more (not as the frame's first call, which resets scene +0x1DC).
static void CallOpenRooms(void* scene, void* room, void* camera, void* planes)
{
	__asm
	{
		push 0
		push planes
		push camera
		push room
		mov ecx, scene
		call OpenRoomsOriginal
	}
}

static void __cdecl OpenOtherRooms(void* scene, void* room, void* camera, void* planes)
{
	if (!g_iso || camera != WorldCamera()) return;
	// Handed no room, the engine marks the camera as outside every room (scene +0x1DC = 1, 0x00AE4949), and
	// what is in no room is drawn too. Handed the nearest room alone, Vault 101's diner by Butch's mother's
	// quarters was left out (2026-12-16).
	if (room) CallOpenRooms(scene, nullptr, camera, planes);
	// And handed each room with a portal it has not walked through (state 0 at portal +0x40): it walks only
	// what one room's portals show through the next one's, so the hall floors under the other portals' shared
	// geometry were black, a different patch wherever the player stood (2026-12-16). From each room its
	// portals are tested against the whole view; one that fails then is out of view.
	EachRoom([&](UInt8* other, UInt8*)
	{
		int n = 0;
		for (UInt8** item = *(UInt8***)(other + 0xB4); item && n < 500 && !IsBadReadPtr(item, 12); item = (UInt8**)item[0], ++n)
			if (item[2] && !IsBadReadPtr(item[2], 0x44) && *(UInt32*)(item[2] + 0x40) == 0)
			{
				CallOpenRooms(scene, other, camera, planes);
				break;
			}
		return true;
	});
	// A room the engine opened through a doorway has the doorway's outline for its frustum, and its bounds
	// outside that outline shut: Vault 101's diner beyond a hall was left out (2026-12-16). It is opened whole
	// the same way: its frustum made the camera's again, its bounds marked open.
	EachRoom([camera](UInt8* room, UInt8* shape)
	{
		void* frustum = *(void**)(room + 0xCC);
		if (!frustum && *(UInt32*)(shape + 8) == 1) return true;	// open already
		if (!frustum)
		{
			frustum = ((void* (__thiscall*)(void*, UInt32))G(0x0086B930, 0x00AA3E40))((void*)G(0x01090A78, 0x011F6238), 0xA4);
			if (!frustum) return true;
			frustum = ((void* (__thiscall*)(void*))G(0x00AA8410, 0x00C47660))(frustum);
			((void (__thiscall*)(void*, void*))G(0x004344F0, 0x0045C4E0))(room, frustum);
		}
		((void (__thiscall*)(void*, void*))G(0x00AA7C50, 0x00C47980))(frustum, camera);
		*(UInt32*)(shape + 8) = 1;
		int inner = 0;
		for (UInt8** item = *(UInt8***)(room + 0xD0); item && inner < 500 && !IsBadReadPtr(item, 12); item = (UInt8**)item[0], ++inner)
		{
			UInt8* other = item[2] && !IsBadReadPtr(item[2], 0x10) ? *(UInt8**)(item[2] + 0x0C) : nullptr;
			if (other && !IsBadWritePtr(other + 8, 4)) *(UInt32*)(other + 8) = 1;
		}
		return true;
	});
}

// The engine's function, entered past the two instructions the hook's jump replaced.
__declspec(naked) static void OpenRoomsOriginal()
{
	__asm
	{
		push -1
		push G(0x00C77F28, 0x00F279D8)
		push G(0x00AE4667, 0x00B5F177)
		ret
	}
}

// In place of the engine's function (thiscall: room, camera, ?, flag; returns with ret 0x10).
__declspec(naked) static void OpenRoomsHook()
{
	__asm
	{
		push ecx				// [esp] this, +4 return address, +8 room, +0C camera, +10 ?, +14 flag
		mov eax, [esp + 0x0C]
		push eax
		mov eax, [esp + 0x0C]	// the room (one push further down)
		push eax
		call RoomForCamera
		add esp, 8
		mov [esp + 8], eax		// the room the engine is to open
		mov eax, [esp + 0x14]	// the four arguments again, last first; each push moves the next one up
		push eax
		mov eax, [esp + 0x14]
		push eax
		mov eax, [esp + 0x14]
		push eax
		mov eax, [esp + 0x14]
		push eax
		mov ecx, [esp + 0x10]	// this
		call OpenRoomsOriginal	// takes its four arguments off the stack
		push eax				// its result, kept: [esp] result, +4 this, +8 return, +0C room, +10 camera, +14 ?
		push dword ptr [esp + 0x14]	// OpenOtherRooms(this, room, camera, ?), last first
		push dword ptr [esp + 0x14]
		push dword ptr [esp + 0x14]
		push dword ptr [esp + 0x10]
		call OpenOtherRooms
		add esp, 16
		pop eax
		pop ecx
		ret 0x10
	}
}

// Outdoors, under a roof: the ceiling cut comes on, as it is indoors. The door of Vault 101 opens into a
// cave mouth roofed with rock, and the player stood in it unseen from all four view directions
// (2026-11-24). A roof = the collision world has something within 300 units straight above the head
// (tree canopies have no collision, so they do not count). Three answers in a row decide, so that
// walking under a beam does not flick the cut on and off. The cut takes the hillside above that height
// away as well, and the sky shows where it was.
// Tried and dropped: ghosting or hiding only what the ray upward meets (one rock of several, and those
// rocks do not ghost at all); switching the sky off for a black surround ("ToggleSky": the scene went
// grey and the uncleared edge of the picture smeared).
static float g_roofCut = 160;		// the ini's CutHeight (LoadConfig sets it)
static bool g_roofCutOn = false;	// the cut is on because of a roof outdoors
// A canyon: the ground itself rises between the camera and the player. The Pitt's train yard lies in one, and
// its rim hid the player and Wernher (2026-11-25); the ground has no reference to ghost. The line from the
// chest to the camera is followed to the first landscape it meets; when that is well above the head the cut
// comes on just under it, which clears the line and keeps the ledges below. Any worldspace, unlike the roof.
// Ordinary slopes never meet the line: it climbs at the view's pitch (30 degrees).
static float g_rimCut = 0;	// that cut's height above the feet; 0 = none
static void RoofCut(bool on)
{
	if (on == g_roofCutOn) return;
	g_roofCutOn = on;
	g_isoCutHeight = on ? g_roofCut : g_rimCut;
}
static void RimTick(PlayerCharacter* player, const float toCamera[3])
{
	float rim = 0, from[3] = { player->posX, player->posY, player->posZ + 60 }, end[3];
	for (int i = 0; i < 3; ++i) end[i] = from[i] + toCamera[i] * 3000;
	for (int step = 0; step < 12; ++step)
	{
		RayHit hit;
		if (!RayCast(player->parentCell, from, end, &hit)) break;
		if (hit.layer == 13) { if (hit.pos[2] - player->posZ > 300) rim = hit.pos[2] - player->posZ - 40; break; }	// 13: terrain
		for (int i = 0; i < 3; ++i) from[i] = hit.pos[i] + toCamera[i] * 8;
	}
	static int agree = 0;	// three answers in a row switch it, as for the roof
	agree = (rim > 0) != (g_rimCut > 0) ? agree + 1 : 0;
	if (agree < 3 && !(rim > 0 && g_rimCut > 0)) return;
	if ((rim > 0) != (g_rimCut > 0)) Log("mode: %s: cut %s (%.0f above the feet)", rim > 0 ? "the ground rises between the camera and the player" : "the ground is clear again", rim > 0 ? "on" : "off", rim);
	agree = 0;
	g_rimCut = rim;
}
#ifdef GAME_NV
// Tale of Two Wastelands: the load index of its converted Fallout3.esm (06 in TTW's own order), 0xFF in plain New
// Vegas. A Fallout 3 record of it is (index << 24) | its id in that file. Asked only in game, after the load.
static UInt8 Fo3Index()
{
	static UInt8 index = 0;	// 0 is FalloutNV.esm's, so it means "not looked up yet"
	if (!index) { const ModInfo* mod = DataHandler::Get()->LookupModByName("Fallout3.esm"); index = mod ? mod->modIndex : 0xFF; }
	return index;
}
#endif
static void RoofTick(PlayerCharacter* player, const float toCamera[3])
{
	bool outdoors = !(*((UInt8*)player->parentCell + 0x24) & 1);
	if (!outdoors) { g_roofCutOn = false; g_rimCut = 0; return; }	// the cell's own set-up has the cut now
	RimTick(player, toCamera);
	// Only in the Wasteland itself (worldspace 0000003C; New Vegas's WastelandNV 000DA726; a cell's worldspace is at +0xC0). Megaton, a
	// world of its own, lies in a crater: under one of its roofs the cut took the whole town away and left
	// the sky (2026-11-24). The cut reads where the ground round the player is level or open on a side.
	// The add-ons' worlds too (load index above 00): The Pitt's gate lies under its street level, a slab
	// that covered everything but a hole round the player (2026-11-25).
	// Tale of Two Wastelands: Fallout 3's worlds are in its converted Fallout3.esm, which stands in for Fallout 3's
	// load index 00 here: the Capital Wasteland is its 07EA1F, Megaton and the D.C. worlds are left out as on Fallout 3.
	TESForm* world = *(TESForm**)((UInt8*)player->parentCell + 0xC0);
	UInt8 from = world ? world->refID >> 24 : 0;
	bool wasteland = world && (world->refID == G(0x0000003C, 0x000DA726) || GN(false, from == Fo3Index() && (world->refID & 0xFFFFFF) == 0x07EA1F));
	if (!wasteland && (!world || from == 0 || from == G(0, Fo3Index()))) { RoofCut(false); g_isoCutHeight = g_rimCut; return; }
	g_isoCutHeight = g_roofCutOn ? g_roofCut : g_rimCut;	// a cell change outdoors sets it to 0 by itself
	static int agree = 0;
	float head[3] = { player->posX, player->posY, player->posZ + 130 }, above[3] = { head[0], head[1], head[2] + 300 };	// low roofs only: a walkway far overhead (Megaton) should not cut the town
	RayHit roof;
	bool covered = RayCast(player->parentCell, head, above, &roof);
	agree = covered != g_roofCutOn ? agree + 1 : 0;
	if (agree < 3) return;
	agree = 0;
	RoofCut(covered);
	Log("mode: outdoors %s a roof (%08lX, %.0f above the head): ceiling cut %s", covered ? "under" : "out from under",
		covered && roof.ref ? roof.ref->refID : 0, covered ? roof.pos[2] - head[2] : 0.0f, covered ? "on" : "off");
}

static void NudgeZoom(float notches);

// In a talk or barter shown in the isometric view (no talking head) the game holds first person, and the
// body was not drawn: the player vanished for the whole conversation (user, 2026-12-16). The body is drawn
// anyway: its root node (the reference's loaded data +0x5C, its +0x14) let in (flags +0x30, bit 0 = left
// out), and the first-person one (PlayerCharacter +0x5F0) left out until the talk is over.
static void ShowBodyInTalk(PlayerCharacter* player, bool show)
{
	static UInt8* armsLeftOut = nullptr;
	if (!show)
	{
		if (armsLeftOut) *(UInt32*)(armsLeftOut + 0x30) &= ~1u;
		armsLeftOut = nullptr;
		return;
	}
	UInt8* loaded = *(UInt8**)((UInt8*)player + G(0x5C, 0x64));
	UInt8* body = loaded ? *(UInt8**)(loaded + 0x14) : nullptr;
	UInt8* arms = *(UInt8**)((UInt8*)player + G(0x5F0, 0x694));
	if (!body || body == arms) return;
	*(UInt32*)(body + 0x30) &= ~1u;
	if (FigureShown()) *(float*)(body + 0xB4) = *(float*)(body + 0xB8) = 1;	// a BSFadeNode: the Pip-Boy fades it out
	if (arms) { *(UInt32*)(arms + 0x30) |= 1; armsLeftOut = arms; }
}

// Outdoors the sun lights the view from behind the camera's left, at its real height in the sky. Fallout
// 3's sun shone into the camera in some of the four views, and every face turned to the player was in
// shade, lit only by the weather's ambient (dark teal in the Mall at 11:30, the light 160 degrees off the
// view; user, 2026-12-17). The sky is never in this view, so where the sun stands in it shows nowhere else.
// The sun: ShadowSceneNode (0x0116EFB8) +0xE0, its ShadowSceneLight +0xF8, an NiDirectionalLight (vtable
// 0x00E230BC) under an unturned node; its direction is its rotation's first column (local +0x34, world
// +0x68) and +0xF0. What the sky writes there is kept, and put back when the mode leaves the view.
static UInt8* SunLight()
{
	UInt8* scene = *(UInt8**)G(0x0116EFB8, 0x011F91C8);
	UInt8* holder = scene ? *(UInt8**)(scene + 0xE0) : nullptr;
	UInt8* light = holder ? *(UInt8**)(holder + 0xF8) : nullptr;
	return light && *(UInt32*)light == G(0x00E230BC, 0x0109D7B4) ? light : nullptr;
}

static void TurnLight(UInt8* light, const float d[3])	// d: the way it shines, of length 1, not straight down
{
	float* local = (float*)(light + 0x34);
	float* world = (float*)(light + 0x68);
	float flat = sqrtf(d[0] * d[0] + d[1] * d[1]);
	float side[3] = { -d[1] / flat, d[0] / flat, 0 };
	float up[3] = { d[1] * side[2] - d[2] * side[1], d[2] * side[0] - d[0] * side[2], d[0] * side[1] - d[1] * side[0] };
	for (int row = 0; row < 3; ++row)
	{
		local[row * 3] = world[row * 3] = d[row];
		local[row * 3 + 1] = world[row * 3 + 1] = side[row];
		local[row * 3 + 2] = world[row * 3 + 2] = up[row];
	}
	memcpy(light + 0xF0, d, 12);
}

static void SunFollowView(bool on)
{
	static UInt8* light = nullptr;
	static float real[9], written[3];
	static bool turned = false;
	UInt8* now = SunLight();
	if (!now) return;
	if (now != light) { light = now; turned = false; }
	float* local = (float*)(light + 0x34);
	float* world = (float*)(light + 0x68);
	float* worldDir = (float*)(light + 0xF0);
	if (!turned || fabsf(local[0] - written[0]) + fabsf(local[3] - written[1]) + fabsf(local[6] - written[2]) > 1e-4f)
		memcpy(real, local, sizeof(real));	// the sky moved the sun since the last write
	if (!on)
	{
		if (!turned) return;
		memcpy(local, real, sizeof(real));
		memcpy(world, real, sizeof(real));
		worldDir[0] = real[0]; worldDir[1] = real[3]; worldDir[2] = real[6];
		turned = false;
		return;
	}
	float yaw = (g_isoYaw + 45) * 3.14159265f / 180;	// travelling 45 degrees right of the view
	float down = real[6] < -0.34f ? real[6] : -0.34f;	// at least 20 degrees up, night and dawn too
	float flat = sqrtf(1 - down * down);
	float d[3] = { sinf(yaw) * flat, cosf(yaw) * flat, down };
	TurnLight(light, d);
	memcpy(written, d, sizeof(d));
	turned = true;
}

// The figure on the full Fallout 1 interface's item page stands in a light of its own, whatever the room or the hour:
// the same light, shining from over the camera's shoulder while the page is open. Its colours (NiLight): dimmer +0xC4,
// ambient +0xC8, diffuse +0xD4.
static void FigureLight(bool on)
{
	static UInt8* light = nullptr;	// the one changed, until it is put back
	static UInt8 real[4][0x24];
	static const int kParts[4][2] = { { 0x34, 0x24 }, { 0x68, 0x24 }, { 0xC4, 0x1C }, { 0xF0, 0xC } };
	UInt8* now = SunLight();
	if (light && now == light && !on) for (int i = 0; i < 4; ++i) memcpy(light + kParts[i][0], real[i], kParts[i][1]);
	if (now != light || !on) light = nullptr;
	if (!now || !on) return;
	float pos[3], dir[3], right[3], up[3];
	if (!TalkCamera(pos, dir, right, up)) return;
	float* colours = (float*)(now + 0xC4);
	if (!light)
	{
		for (int i = 0; i < 4; ++i) memcpy(real[i], now + kParts[i][0], kParts[i][1]);
		Log("figure: its light was dimmer %.2f, ambient %.2f %.2f %.2f, diffuse %.2f %.2f %.2f", colours[0], colours[1], colours[2], colours[3], colours[4], colours[5], colours[6]);
	}
	light = now;
	float d[3], length = 0;
	for (int i = 0; i < 3; ++i) { d[i] = dir[i] + right[i] * 0.6f - (i == 2 ? 0.6f : 0); length += d[i] * d[i]; }
	for (float& v : d) v /= sqrtf(length);
	TurnLight(light, d);
	static const float lit[7] = { 1, 0.65f, 0.65f, 0.65f, 1.3f, 1.25f, 1.15f };
	memcpy(colours, lit, sizeof lit);
	TESObjectCELL* cell = PlayerCharacter::GetSingleton()->parentCell;	// indoors the game brightens what is lit: face and hands burnt out to white
	if (cell && (*(UInt32*)((UInt8*)cell + 0x24) & 1)) for (int i = 4; i < 7; ++i) colours[i] *= 0.4f;
}
// And on black outdoors too: without the sky (its root node, Sky +4), and with the wipe before the world black (ClearHook).
static void FigureSky(bool hide)
{
	static UInt8* hidden = nullptr;
	UInt8* sky = *(UInt8**)G(0x0107A0E8, 0x011DEA20);
	UInt8* root = sky ? *(UInt8**)(sky + 4) : nullptr;
	if (hidden && !hide && hidden == root) *(UInt32*)(root + 0x30) &= ~1u;
	if (hide && root && !(*(UInt32*)(root + 0x30) & 1)) { *(UInt32*)(root + 0x30) |= 1; hidden = root; }
	else if (!hide || hidden != root) hidden = nullptr;
}

// The sky writes the sun's rotation into the light in the Sun's update (vtable 0x00DE804C, slot 3 =
// 0x00580050, thiscall with two arguments), after the camera's: turned from the camera hook, the light was
// put back before it was drawn (2026-12-17). So it is turned straight after that write.
static bool g_sunFollows = false;	// set by the camera hook each frame
static void __fastcall SunUpdateHook(void* sun, void*, void* a, void* b)
{
	((void (__thiscall*)(void*, void*, void*))G(0x00580050, 0x00641830))(sun, a, b);
	SunFollowView(g_sunFollows);
}

// The camera's node put where the close-up of a face or of the inventory's figure is filmed from, in perspective (talk.cpp).
static UInt8* g_cameraNode = nullptr;	// the player camera's, set by the hook below each frame
static bool CloseUp(UInt8* node)
{
	float face[3], faceDir[3], faceRight[3], faceUp[3];
	if (!TalkCamera(face, faceDir, faceRight, faceUp)) return false;
	float* rot = (float*)(node + 0x34);
	for (int row = 0; row < 3; ++row)
	{
		rot[row * 3 + 0] = faceRight[row];
		rot[row * 3 + 1] = faceDir[row];
		rot[row * 3 + 2] = faceUp[row];
	}
	memcpy(node + 0x58, face, sizeof(face));
	RECT client;
	UInt8* camera = WorldCamera();
	if (camera && GetClientRect(g_hwnd, &client) && client.right > 0)
	{
		float* f = (float*)(camera + 0xDC);
		TalkFrustum((float)client.bottom / client.right, &f[0], &f[1], &f[2], &f[3], &f[4], &f[5]);
		camera[0xF4] = 0;
	}
	return true;
}

static void UpdateNode(UInt8* node, void* updateData) { ((void (__thiscall*)(UInt8*, void*))G(0x008264C0, 0x00A59C60))(node, updateData); }

// Behind a menu the game shows one picture of the world, taken as the menu opens (Main::RenderMenuBackground), and moves no
// camera: the inventory's figure stood still. So each frame the camera goes on round it, and a byte of the game's asks for a new picture.
void FigureTurn()
{
	if (!g_cameraNode || !CloseUp(g_cameraNode)) return;
	float updateData[4] = {};	// NiUpdateData: the time and a few switches, all off
	UpdateNode(g_cameraNode, updateData);
	*(UInt8*)G(0x01075A0A, 0x011D890A) = 1;
}

static void __fastcall CameraNodeUpdateHook(UInt8* node, void*, void* updateData)
{
	g_cameraNode = node;
	ActionsFrame();
	CombatFrame();
	if (g_iso)
	{
		// The first-person crosshair means nothing in this view. The HUD shows it again on every mode
		// change, so it is hidden every frame. HUDMainMenu* 0x010762B4, crosshair tile +0x12C, trait
		// 0xFA3 = visible, Tile::GetValue 0x00BECF40 (all from Fallout3-FLOW's notes).
		UInt8* hud = *(UInt8**)G(0x010762B4, 0x011D96C0);
		Tile* crosshair = hud ? *(Tile**)(hud + 0x12C) : nullptr;
		if (crosshair && ((float (__thiscall*)(Tile*, UInt32))G(0x00BECF40, 0x00A011B0))(crosshair, 0xFA3) > 0)
			CALL_MEMBER_FN(crosshair, SetFloatValue)(0xFA3, 0, true);
	}
	PlayerCharacter* player = PlayerCharacter::GetSingleton();
	bool headShot = g_iso && player && !MenuVisible(kMenuType_RaceSex) && CloseUp(node);
	FigureSky(FigureShown());
	ShowBodyInTalk(player, player && (FigureShown() || (g_iso && !headShot && !player->bThirdPerson && (MenuVisible(kMenuType_Dialog) || MenuVisible(kMenuType_Barter)))));
	// Not in the face editor (Pinkerton's surgery): the game shows the face from the first-person camera and
	// puts the player in first person for it; the mode put third person back 147 times, the preview black
	// (2026-12-03). After it closes, third person is asked for again here.
	if (!headShot && g_iso && player && !MenuVisible(kMenuType_RaceSex))
	{
		// The game can put the player back into first person by itself (Operation Anchorage does for its
		// wake-up scene, 2026-11-23): the body is then not drawn, and the view shows only the ring. The
		// mode asks for third person again, at most twice a second (the switch takes a frame or two).
		// Not during a talk without a talking head: the game holds first person through it, and the request
		// went out twice a second for a whole conversation (274 times with an Enclave scientist, 2026-11-25).
		// Nor in a barter opened from a talk (Tobar's, 2026-11-25), or a repair (Moira's; menu 0x422, which FOSE has no name for).
		static DWORD lastAsked = 0;
		if (!player->bThirdPerson && !MenuVisible(kMenuType_Dialog) && !MenuVisible(kMenuType_Barter) && !MenuVisible(0x422) && GetTickCount() - lastAsked > 500)
		{
			lastAsked = GetTickCount();
			((bool (__thiscall*)(PlayerCharacter*, char))G(0x00775430, 0x00950110))(player, 0);
			Log("mode: the game went to first person; third person asked for again");
		}
		const float deg = 3.14159265f / 180;
		float sy = sinf(g_isoYaw * deg), cy = cosf(g_isoYaw * deg);
		float sp = sinf(g_isoPitch * deg), cp = cosf(g_isoPitch * deg);
		// Camera axes in world space; yaw 0 looks north (+Y), pitch is degrees below horizontal.
		float dir[3]   = { sy * cp, cy * cp, -sp };
		float right[3] = { cy, -sy, 0 };
		float up[3]    = { sy * sp, cy * sp, cp };
		// The node's columns are (right, direction, up): its child NiCamera looks along local +X
		// with the fixed local rotation [0 0 1 | 1 0 0 | 0 1 0] (seen in game 2026-11-17).
		float* rot = (float*)(node + 0x34);
		for (int row = 0; row < 3; ++row)
		{
			rot[row * 3 + 0] = right[row];
			rot[row * 3 + 1] = dir[row];
			rot[row * 3 + 2] = up[row];
		}
		float* pos = (float*)(node + 0x58);
		float back = g_isoDistance;
		float middle[2] = { player->posX, player->posY };
		TacFocus(middle);
		pos[0] = middle[0] - dir[0] * back;
		pos[1] = middle[1] - dir[1] * back;
		// The height the view follows eases after the player's, about a quarter second behind: following it
		// at once bobbed the whole picture over rocks, rubble and stairs (YouTube comment, 2026-12-18). A
		// change of more than 300 (a door, an elevator, a load) is taken at once.
		static float followZ = 0;
		static DWORD followedAt = 0;
		DWORD nowMs = GetTickCount();
		float step = (std::min)(1.0f, (nowMs - followedAt) / 250.0f);
		followZ = !followedAt || fabsf(player->posZ - followZ) > 300 ? player->posZ : followZ + (player->posZ - followZ) * step;
		followedAt = nowMs;
		pos[2] = followZ + kTargetHeight - dir[2] * back;
		for (int i = 0; i < 3; ++i) g_isoCamPos[i] = pos[i];
		g_isoCutZ = player->posZ + g_isoCutHeight;
		g_ghostFloorZ = player->posZ + 8;
		if (!MenuMode() && g_isoBaseWidth > 0)
		{
			// DirectInput mouse wheel delta (OSInputGlobals* 0x011795C4, DIMOUSESTATE2::lZ at +0x1B2C).
			// Fallout 3 acquires the mouse in DISCL_EXCLUSIVE by default, so WM_MOUSEWHEEL never arrives.
			UInt8* input = *(UInt8**)G(0x011795C4, 0x011F35CC);
			if (input && !IsBadReadPtr(input + 0x1B2C, 4))
			{
				SInt32 dz = *(SInt32*)(input + 0x1B2C);
				if (dz != 0)
				{
					*(SInt32*)(input + 0x1B2C) = 0;
					NudgeZoom((float)dz / 120.0f);
				}
			}
		}
		static DWORD lastZoomTick = 0;
		DWORD nowTick = GetTickCount();
		float dt = lastZoomTick ? (nowTick - lastZoomTick) * 0.001f : 0.016f;
		lastZoomTick = nowTick;
		if (dt < 0.001f) dt = 0.001f;
		if (dt > 0.1f) dt = 0.1f;
		if (g_isoBaseWidth > 0)
		{
			g_zoomFactor = SmoothZoom(g_zoomFactor, g_zoomTarget, dt);
			g_isoOrthoWidth = g_isoBaseWidth * g_zoomFactor;
		}
		// The engine does not set the frustum every frame in every situation (in Craterside Supply the
		// view stayed in perspective with only SetViewFrustumHook in place), so it is also written here.
		RECT client;
		UInt8* camera = WorldCamera();
		if (g_isoOrthoWidth > 0 && camera && GetClientRect(g_hwnd, &client) && client.right > 0)
		{
			float* f = (float*)(camera + 0xDC);	// left, right, top, bottom, near, far, then the ortho flag
			f[1] = g_isoOrthoWidth / 2;
			f[0] = -f[1];
			f[2] = f[1] * client.bottom / client.right;
			f[3] = -f[2];
			if (Fo1() && (MenuVisible(kMenuType_Dialog) || MenuVisible(kMenuType_Barter)))	// the player in the middle of the talking screen's picture tube, 259 of the screen's 960 up (talk.cpp's kTubeTop)
			{
				float up = f[2] * 259 / 480;
				f[2] -= up;
				f[3] -= up;
			}
			f[4] = 10;
			f[5] = g_isoDistance * 4;
			camera[0xF4] = 1;
		}
		// The player looks level, the way it walks: a look up or down kept from the first-person hop (F)
		// stayed on the body, which walked about gazing at the ceiling or its feet (user, 2026-12-16). The
		// mode's own shots are steered by their own pitch (the projectile hook).
		player->rotX = 0;
		MouseWalk(player, pos, dir, right, up);
		// Fade what hides the player, outdoors and in (indoors the ceiling cut takes what is above the
		// head; walls between the camera and the player are faded here).
		OccludersFrame();
		static DWORD lastOccluders = 0;
		if (GetTickCount() - lastOccluders > 100 && player->parentCell)
		{
			lastOccluders = GetTickCount();
			float toCamera[3] = { -dir[0], -dir[1], -dir[2] };
			OccludersUpdate(player, toCamera, g_fadeIndoors || !(*((UInt8*)player->parentCell + 0x24) & 1), g_roofCutOn ? 0 : g_isoDistance);	// under the roof cut the rocks are cut already
			HideLandLod(true);
			RoofTick(player, toCamera);
		}
	}
	g_sunFollows = g_iso && !headShot && player && player->parentCell && !(*((UInt8*)player->parentCell + 0x24) & 1) && !MenuVisible(kMenuType_RaceSex);
	UpdateNode(node, updateData);
}

// Replacement for NiCamera::SetViewFrustum (0x00839F90, a 0x94-byte leaf the engine calls about
// four times a frame). Same behaviour as the original, except that the world camera gets a
// parallel-projection frustum while iso mode asks for one.
struct CamFrustum { float left, right, top, bottom, nearPlane, farPlane; UInt8 ortho; };

static void __fastcall SetViewFrustumHook(UInt8* camera, void*, const CamFrustum* frustum)
{
	CamFrustum iso;
	if (g_iso && camera == WorldCamera() && !MenuVisible(kMenuType_RaceSex) && TalkFrustum(frustum->top / frustum->right, &iso.left, &iso.right, &iso.top, &iso.bottom, &iso.nearPlane, &iso.farPlane))
	{
		iso.ortho = 0;
		frustum = &iso;
	}
	else if (g_iso && g_isoOrthoWidth > 0 && camera == WorldCamera() && !MenuVisible(kMenuType_RaceSex))
	{
		float aspect = frustum->top / frustum->right;	// the engine's own height/width ratio
		iso.right = g_isoOrthoWidth / 2;
		iso.left = -iso.right;
		iso.top = iso.right * aspect;
		iso.bottom = -iso.top;
		iso.nearPlane = 10;
		iso.farPlane = g_isoDistance * 4;
		iso.ortho = 1;
		frustum = &iso;
	}
	float nearPlane = frustum->nearPlane;
	float farOverRatio = frustum->farPlane / *(float*)(camera + 0xFC);	// far / max far:near ratio
	if (farOverRatio > nearPlane) nearPlane = farOverRatio;
	float minNear = *(float*)(camera + 0xF8);
	if (minNear > nearPlane) nearPlane = minNear;
	CamFrustum* out = (CamFrustum*)(camera + 0xDC);
	out->left = frustum->left;
	out->right = frustum->right;
	out->top = frustum->top;
	out->bottom = frustum->bottom;
	out->nearPlane = nearPlane;
	out->farPlane = frustum->farPlane;
	out->ortho = frustum->ortho;
}

// ---- Pip-Boy pages as flat panels: the mouse -----------------------------------------------------
// On a flat page the game moves its own cursor but never draws it (showing its nodes just before the
// menus are drawn, in 0x006268D0, changed nothing). So the Windows pointer is shown instead, as in
// the isometric view, and its place is written into the interface manager every frame, where the
// game's hover and click test reads it (0x00624DE0: pixels at +0x38 and +0x40).
// Found in the cursor mover 0x0061F8C0: the cursor tile is the manager's +0x28, its node +0x2C, the
// node's local x and z (+0x58, +0x60) are menu units from the screen centre (the screen is 960 high),
// copies at manager +0x2C and +0x34, and +0xED says the mouse has moved.
// shortcut: while the mouse moves, the game adds that frame's movement before this overwrites it, so
// the tested point trails by a frame; exact once the mouse rests.
bool g_flatPipboy = false;	// a Pip-Boy page is open and drawn flat (set by Tick)
// A menu whose clicks follow the Windows pointer, copied into the game's cursor: the flat Pip-Boy pages
// and the dialogue screen, where the game's own cursor is not drawn (set by Tick).
static bool g_pointerMenu = false;
static bool g_gameCursorShown = false;	// such a menu, but one where the game draws its own cursor

// A tile anywhere under root, by name.
Tile* FindTile(Tile* tile, const char* name, int depth)
{
	if (!tile || depth > 12) return nullptr;
	if (tile->name.m_data && !strcmp(tile->name.m_data, name)) return tile;
	for (tList<Tile::ChildNode>::Iterator it = tile->childList.Begin(); !it.End(); ++it)
		if (*it && it->child)
			if (Tile* found = FindTile(it->child, name, depth + 1)) return found;
	return nullptr;
}

static void SyncMenuCursor()
{
	UInt8* manager = *(UInt8**)G(0x01075B24, 0x011D8A80);
	UInt8* tile = manager ? *(UInt8**)(manager + 0x28) : nullptr;
	UInt8* node = tile ? *(UInt8**)(tile + 0x2C) : nullptr;
	POINT cursor;
	RECT client;
	float width = (float)*(int*)G(0x00F4CC4C, 0x0118947C), height = (float)*(int*)G(0x00F4CC50, 0x01189480);	// the size the manager works in, pixels
	if (!g_pointerMenu || !node || width <= 0 || height <= 0 || !GetCursorPos(&cursor) || !ScreenToClient(g_hwnd, &cursor)
		|| !GetClientRect(g_hwnd, &client) || client.right <= 0 || client.bottom <= 0) return;
	float x = cursor.x * width / client.right, y = cursor.y * height / client.bottom;
	float menuX = (x - width / 2) * 960 / height, menuZ = (height / 2 - y) * 960 / height;
	*(float*)(node + 0x58) = menuX;
	*(float*)(node + 0x60) = menuZ;
	*(float*)(manager + 0x2C) = menuX;
	*(float*)(manager + 0x34) = menuZ;
	*(float*)(manager + 0x38) = x;
	*(float*)(manager + 0x40) = y;
	// The world map's marker hover reads its own copy, in pixels (MapMenu update 0x00666E00 through
	// 0x0063F530: +0x4AC x, +0x4B0 y).
	*(float*)(manager + 0x4AC) = x;
	*(float*)(manager + 0x4B0) = y;
	manager[0xED] = 1;
}

// The Pip-Boy's pages (1024 x 768 units each) are laid out for the 3D Pip-Boy's screen, from the top-left
// corner. Drawn flat while the mode is on they are centred on the screen instead, and put back for the
// 3D Pip-Boy (first person, F): centred in the menu files themselves, they slid off its screen there
// (a player's report, 2026-12-16). Units: the screen is 960 high and as wide as the window's shape says.
// Drawn flat, a page's own backdrop (a solid screen picture with dark edges: the monitor look) gives way
// to the faint black tint of the game's other menus (globals.xml _background_fill_alpha, 32), so the view
// shows through, as before 0.1 (user, 2026-12-16). Put back for the 3D Pip-Boy.
static void PlacePipboyPages()
{
	static const struct { UInt32 type; const char* backdrop; } pages[] = {
		{ kMenuType_Inventory, "IM_Background" }, { kMenuType_Stats, "background_layout" }, { kMenuType_Map, "MM_Background" },
		{ kMenuType_Repair, "RM_Background" },
#ifdef GAME_NV
		{ kMenuType_ItemMod, "WMM_Background" },
#endif
	};
	RECT client;
	float width = GetClientRect(g_hwnd, &client) && client.bottom > 0 ? client.right * 960.0f / client.bottom : 1280;
	for (const auto& page : pages)
	{
		Menu* menu = MenuVisible(page.type) ? (Menu*)InterfaceManager::GetMenuByType(page.type) : nullptr;
		Tile* root = menu ? (Tile*)menu->GN(tileMenu, tile) : nullptr;
		if (!root) continue;
		if (Fo1())	// laid out for the whole height of the screen, 1280 wide (tools/fo1_menus.py)
		{
			CALL_MEMBER_FN(root, SetFloatValue)(kTileValue_x, (width - 1280) / 2, true);
			CALL_MEMBER_FN(root, SetFloatValue)(kTileValue_y, 0, true);
			continue;
		}
		CALL_MEMBER_FN(root, SetFloatValue)(kTileValue_x, g_iso ? (width - 1024) / 2 : 0, true);
		CALL_MEMBER_FN(root, SetFloatValue)(kTileValue_y, g_iso ? (960 - 768) / 2.0f : 0, true);
		Tile* back = FindTile(root, page.backdrop, 10);	// two levels down at most: the search stays short on the map's many markers
		Tile::Value* file = back ? back->GetValue(kTileValue_filename) : nullptr;
		if (!file || (file->str && strstr(file->str, "solid_black")) == g_iso) continue;	// set only on a change: a new file is loaded each time
		CALL_MEMBER_FN(back, SetStringValue)(kTileValue_filename, g_iso ? "Interface\\Shared\\Background\\solid_black.dds" : "Interface\\Shared\\Background\\pipboy.dds", true);
		CALL_MEMBER_FN(back, SetFloatValue)(kTileValue_alpha, g_iso ? 32.0f : 255.0f, true);
	}
}

static void RingFrameEnd();	// the floor ring's frame is over (below)
static DWORD g_mainThread = 0;	// the game's main thread (set by the first Tick)

// Only on the main thread. A loading screen is drawn by the game's loading thread through the same call,
// and touching menu tiles there while the main thread loaded the world deadlocked the game for good on
// the loading screen after the ending (the menu thread waited on a tile lock, the main thread on the
// heap; found with the watchdog below, 2026-11-25).
static void BeforeMenus()
{
	if (GetCurrentThreadId() != g_mainThread) return;
	RingFrameEnd();
	SyncMenuCursor();
	PlacePipboyPages();
	HudBeforeDraw();
}

// Runs once a frame, just before the game draws its menus (the call at 0x0062714D), then goes on to
// the real function with the stack untouched.
__declspec(naked) static void DrawMenusHook()
{
	__asm
	{
		pushad
		call BeforeMenus
		popad
		mov eax, G(0x006268D0, 0x007134D0)
		jmp eax
	}
}

// ---- Pip-Boy pages as flat panels: clipping -------------------------------------------------------
// A menu piece clipped to a window (a scrolling list, a text box) is drawn with a Direct3D scissor
// rectangle. Every one is set through 0x00B0D970 (left, top, right, bottom, lock count), a cdecl
// function whose first instruction, "mov eax, [0x01175A98]", is five bytes: replaced by a jump here.
// On a flat Pip-Boy page the rectangles come out in the Pip-Boy screen's own space, the same at every
// window size: across, one pixel per menu unit (its 4:3 page, 1280 wide); down, 720 pixels for the
// screen's 960 units. The items list's left edge came out at 376 at 1280x720 and at 3840x2160 alike, and
// its top was right at 1280x720 (the list: 376, 165, 776, 516 at 4K; the page 341 units right of the
// screen's left edge and 96 down: 342 and 72 of those pixels further than on the 3D Pip-Boy).
// Drawn flat, a unit is height / 960 pixels both ways. (The 0.1 fix, width and height in a 4:3 ratio,
// was right at 1280x720 only: at 4K the rectangle sat in the top-left corner and the lists did not
// show at all, user 2026-12-16.)
// shortcut: measured at 16:9 (1280x720 and 3840x2160); other shapes follow the same rule untested.
static void __cdecl AdjustScissor(LONG* rect)
{
	float height = (float)*(int*)G(0x00F4CC50, 0x01189480);	// the size the manager works in, pixels
	if (!g_flatPipboy || height <= 0) return;
	float across = height / 960, down = height / 720;
	rect[0] = (LONG)(rect[0] * across);
	rect[1] = (LONG)(rect[1] * down);
	rect[2] = (LONG)(rect[2] * across + 0.5f);
	rect[3] = (LONG)(rect[3] * down + 0.5f);
}

// The rectangles are first cut off at 1280, that screen's width; a flat page 1280 wide in the middle of a wide screen
// reaches further (the full Fallout 1 interface's maps and skill numbers lost their right ends, 2026-12-21).
static float __cdecl FlatPageWidth()
{
	int width = *(int*)G(0x00F4CC4C, 0x0118947C), height = *(int*)G(0x00F4CC50, 0x01189480);
	return (g_iso || Fo1()) && height > 0 ? (std::max)(1280.0f, width * 960.0f / height) : 1280.0f;
}
// The same cut where a changed tile works its rectangle out again (a quest's objectives lost their ends).
static float __cdecl ClipScreen(float screen) { return screen == 1280 ? FlatPageWidth() : screen; }
#ifdef GAME_NV
__declspec(naked) static void ClipScreenHook()	// in place of "fld [ebp - 17Ch]", the screen's width
{
	__asm
	{
		push dword ptr [ebp - 0x17C]
		call ClipScreen
		add esp, 4
		ret
	}
}
#else
static float __cdecl ClipRight(float right, float screen) { return (std::min)(right, ClipScreen(screen)); }	// in place of the game's min()
#endif

__declspec(naked) static void ScissorHook()
{
	__asm
	{
		pushad
		lea eax, [esp + 0x24]	// the caller's five arguments: past the saved registers and the return address
		push eax
		call AdjustScissor
		add esp, 4
		popad
		mov eax, ds:[G(0x01175A98, 0x011FFA10)]	// the replaced instruction
		push G(0x00B0D975, 0x00B97D25)
		ret
	}
}

// The menu pick (0x00624DE0) tests the pointer against the same rectangles, kept in the tile's screen
// shape (+0x9C: left, top, right, bottom, ints): in the Pip-Boy screen's space on a flat page, the pointer
// in screen pixels. At 4K no list entry, tab or button of a page answered a click (user, 2026-12-16; at
// 1280x720 the two spaces agree). The test's "cmp byte [esp+0x17], 0" (5 bytes, 0x00625259), reached
// only with a rectangle, is replaced by a jump here: the rectangle on its stack is scaled as AdjustScissor
// scales the drawn one, then the instruction is repeated (its flags are the next jump's).
// The game then compares it with the pointer's place times the manager's +0x4D0 (4/3 at 16:9) when that byte is set:
// drawn flat, that is one screen, so a list answered only where the two overlap (2026-12-21).
static void __cdecl AdjustPickBounds(LONG* rect)
{
	AdjustScissor(rect);
	UInt8* manager = *(UInt8**)0x01075B24;
	if (g_flatPipboy && manager && ((UInt8*)rect)[0x17 - 0x20])
		for (int i = 0; i < 4; i += 2) rect[i] = (LONG)(rect[i] * *(float*)(manager + 0x4D0));
}

__declspec(naked) static void PickBoundsHook()
{
	__asm
	{
		pushad
		lea eax, [esp + 0x40]	// the rectangle at the caller's esp + 0x20, past the saved registers
		push eax
		call AdjustPickBounds
		add esp, 4
		popad
		cmp byte ptr [esp + 0x17], 0	// the replaced instruction
		push 0x0062525E
		ret
	}
}

#ifdef GAME_NV
// New Vegas's pools for short-lived memory (0x00AA5EC0, one for each path search at work) reserve 8 MB and never look
// whether they got it. Without the 4 GB patch a busy place can leave no such hole in the game's 2 GB: the next search
// then wrote to address 0 and the game was gone (0x00AA55A6, 2026-12-22). It gets the largest smaller piece instead.
// shortcut: a search that outgrows that piece still fails; the 4 GB patch is the full cure, and the readme asks for it.
// It asks through the game's own import slot, as the call it replaces does, so a heap replacer that took the slot over is
// still the one asked. (An import of our own also made Microsoft's scanner call the plugin a trojan, 2026-12-22.)
static LPVOID WINAPI ReservePool(LPVOID at, SIZE_T size, DWORD type, DWORD protect)
{
	static LONG told = 0;
	for (; size >= 0x100000; size /= 2)
		if (LPVOID p = (*(decltype(&VirtualAlloc)*)0x00FDF114)(at, size, type, protect))
		{
			if (size < 0x800000 && !InterlockedExchange(&told, 1)) Log("memory: no 8 MB free in one piece for a path search, it gets %lu MB (the 4 GB patch is missing)", (UInt32)size >> 20);
			return p;
		}
	return nullptr;
}
#endif

#ifdef GAME_NV
// New Vegas's pick (PickMenus 0x007126C0, built /Od) keeps the rectangle in locals, [ebp-0x94] on (left,
// top, right, bottom), and scales it itself only with an INI flag (0x011DB2CC, value at +4) and the
// manager's +0x170 both set; otherwise it stays in the Pip-Boy screen's space, as in Fallout 3. At 4K the
// quest list's rows answered neither hover nor click (2026-12-19). "cmp dword [ebp-0x94], 0" (7 bytes,
// 0x00712C1B), where both ways meet, is replaced by a jump here.
// It then compares them with the pointer's place times the manager's +0x4D0 (4/3 at 16:9) when the local byte at
// [ebp-0x7D] says so: drawn flat, that is one screen, so a list answered only where the two overlap (2026-12-21).
static void __cdecl AdjustPickBoundsNV(LONG* rect)
{
	UInt8* manager = *(UInt8**)0x011D8A80;
	if (*(UInt8*)(0x011DB2CC + 4) && manager && manager[0x170]) return;	// the game scaled it already
	AdjustScissor(rect);
	if (g_flatPipboy && manager && ((UInt8*)rect)[0x94 - 0x7D])
		for (int i = 0; i < 4; i += 2) rect[i] = (LONG)(rect[i] * *(float*)(manager + 0x4D0));
}

__declspec(naked) static void PickBoundsHookNV()
{
	__asm
	{
		pushad
		lea eax, [ebp - 0x94]
		push eax
		call AdjustPickBoundsNV
		add esp, 4
		popad
		cmp dword ptr [ebp - 0x94], 0	// the replaced instruction
		push 0x00712C22
		ret
	}
}
#endif

// ---- the game's corner messages go to the bottom bar's log ------------------------------------------
// The game shows "x was added", "you can't do that now" and the like through one function,
// QueueUIMessage (0x0061B850; cdecl: text, emotion, icon path, sound, seconds). While the mode is on
// the text goes to the bar's log and the corner box is not shown. The function starts with
// "push -1 / push 0x00C80228" (7 bytes), which the hook repeats before going on at 0x0061B857.
#ifdef GAME_NV
// lStewieAl's Tweaks (bRemoveDeadNPCCrippleCriticalMessages = 1) calls QueueUIMessage (0x007052F0) and then
// walks HUDMainMenu->queuedMessages (+0x18C) to its tail node to tag msg+0x414 = actor->refID and msg+0x410 = 1
// (RemoveDeadCrippleCriticalMessages.cpp:86). Swallowing the call without adding a node leaves ecx == 0 when the
// queue is empty and crashes at +0x414 (CheerfulOptimist, 2026-12-24). Detect that caller right after its call
// instruction, log the text to our bar, and let QueueUIMessage enqueue a silent zero-duration node.
static bool IsStewieCrippleMsgCaller(const void* caller)
{
	static const UInt8 kSig[12] = { 0x8B, 0x86, 0x90, 0x01, 0x00, 0x00, 0x8D, 0x8E, 0x8C, 0x01, 0x00, 0x00 };
	return caller && !IsBadReadPtr(caller, sizeof kSig) && !memcmp(caller, kSig, sizeof kSig);
}
#endif

static bool __cdecl OnUIMessage(UInt32* args, const void* caller)
{
	const char* text = (const char*)args[0];
	if (!g_iso || !text || !text[0] || IsBadReadPtr(text, 1)) return false;
	Log("message: %.120s", text);
	if (!strncmp(text, "To enter V", 10)) return true;	// the game's tip for a key the mode has switched off
	if (g_flatPipboy) return false;	// a page hides the bar: the game shows it in its corner, over the page
	HudLog(text);
#ifdef GAME_NV
	if (IsStewieCrippleMsgCaller(caller))
	{
		args[0] = (UInt32)" ";
		args[2] = 0;	// no icon
		args[3] = 0;	// no sound
		args[4] = 0;	// 0.0f seconds
		return false;
	}
#else
	(void)caller;
#endif
	return true;
}

__declspec(naked) static void UIMessageHook()
{
	__asm
	{
		pushad
		mov eax, [esp + 0x20]	// caller return address, past the saved registers
		push eax
		lea eax, [esp + 0x28]	// &args[0] (text), past the saved registers, return address, and pushed caller
		push eax
		call OnUIMessage
		add esp, 8
		test al, al
		popad					// leaves the flags alone
		jnz swallow
#ifdef GAME_NV
		push ebp				// New Vegas builds this function unoptimised: its first 5 bytes are these
		mov ebp, esp
		push -1
		push 0x007052F5
#else
		push -1
		push 0x00C80228
		push 0x0061B857
#endif
		ret
	swallow:
		mov eax, 1
		ret
	}
}

#ifndef GAME_NV
// A cell's encounter zone while a save loads: a thing whose contents are made before the game has linked its cell
// gets the zone's form number in place of the zone, and the game crashed reading it (0x004EC081, number 0x35AAA
// from the Super-Duper Mart's cell, 2026-12-22; seen once before, 2026-11). The number is looked up here.
static TESForm* __fastcall LinkedZone(TESObjectREFR* ref)
{
	TESForm* zone = ((TESForm*(__thiscall*)(TESObjectREFR*))0x004EBFC0)(ref);
	TESForm* linked = zone ? LookupFormByID((UInt32)zone) : nullptr;
	if (!linked || linked->typeID != kFormType_EncounterZone) return zone;
	Log("load: encounter zone %08lX was not linked yet", (UInt32)zone);
	return linked;
}
#endif

static void InstallCameraHook()
{
#ifdef GAME_NV
	// push ebp / mov ebp, esp / push -1: five bytes, all replaced by the jump
	if (*(UInt32*)0x007052F0 == 0x6AEC8B55 && *(UInt8*)0x007052F4 == 0xFF) WriteRelJump(0x007052F0, (UInt32)UIMessageHook);
	else Log("message hook NOT installed: unexpected code at 007052F0");
#else
	if (*(UInt32*)0x0061B850 == 0x2868FF6A && *(UInt32*)0x0061B853 == 0x00C80228)
	{
		WriteRelJump(0x0061B850, (UInt32)UIMessageHook);
		SafeWrite16(0x0061B855, 0x9090);
	}
	else Log("message hook NOT installed: unexpected code at 0061B850");
#endif
	if (*(UInt8*)G(0x00B0D970, 0x00B97D20) == 0xA1 && *(UInt32*)G(0x00B0D971, 0x00B97D21) == G(0x01175A98, 0x011FFA10))
		WriteRelJump(G(0x00B0D970, 0x00B97D20), (UInt32)ScissorHook);
	else Log("clip hook NOT installed: unexpected code at the scissor function");
	UInt32 cut = G(0x00BED63B, 0x00A07B47);	// "call <1280>" where a tile's clip rectangle is cut to its screen
	if (*(UInt8*)cut == 0xE8 && cut + 5 + *(UInt32*)(cut + 1) == G(0x0061A690, 0x00706E80)) WriteRelCall(cut, (UInt32)FlatPageWidth);
	else Log("clip width NOT patched: unexpected code at %08lX", cut);
#ifdef GAME_NV
	for (UInt32 at : { 0x00A06816, 0x00A06833 })	// "fld <the screen's width>", twice: compared, then taken
		if (*(UInt16*)at == 0x85D9 && *(UInt32*)(at + 2) == 0xFFFFFE84)
		{
			WriteRelCall(at, (UInt32)ClipScreenHook);
			SafeWrite8(at + 5, 0x90);
		}
		else Log("clip width NOT patched: unexpected code at %08lX", at);
#else
	if (*(UInt8*)0x00BF31E6 == 0xE8 && 0x00BF31EB + *(UInt32*)0x00BF31E7 == 0x0090D870) WriteRelCall(0x00BF31E6, (UInt32)ClipRight);
	else Log("clip width NOT patched: unexpected code at 00BF31E6");
#endif
#ifdef GAME_NV
	if (*(UInt32*)0x00AA5ED7 == 0xF11415FF && *(UInt16*)0x00AA5EDB == 0x00FD)	// "call [VirtualAlloc]"; a heap replacer's own code is left alone
	{
		WriteRelCall(0x00AA5ED7, (UInt32)ReservePool);
		SafeWrite8(0x00AA5EDC, 0x90);
	}
	if (*(UInt32*)0x00712C1B == 0xFF6CBD83 && *(UInt16*)0x00712C1F == 0xFFFF && *(UInt8*)0x00712C21 == 0)
	{
		WriteRelJump(0x00712C1B, (UInt32)PickBoundsHookNV);
		SafeWrite16(0x00712C20, 0x9090);
	}
	else Log("pick hook NOT installed: unexpected code at 00712C1B");
#else
	if (*(UInt8*)0x004EC070 == 0xE8 && 0x004EC075 + *(UInt32*)0x004EC071 == 0x004EBFC0) WriteRelCall(0x004EC070, (UInt32)LinkedZone);
	else Log("encounter zone guard NOT installed: unexpected code at 004EC070");
	if (*(UInt32*)0x00625259 == 0x17247C80 && *(UInt8*)0x0062525D == 0) WriteRelJump(0x00625259, (UInt32)PickBoundsHook);
	else Log("pick hook NOT installed: unexpected code at 00625259");
#endif
	if (*(UInt8*)G(0x0062714D, 0x007144D3) == 0xE8) WriteRelCall(G(0x0062714D, 0x007144D3), (UInt32)DrawMenusHook);
	else Log("menu drawing hook NOT installed: unexpected code at 0062714D");
	// expected bytes: call 008264C0 / mov edx,[esp+4]
	if (*(UInt32*)G(0x00DE8058, 0x0104F2A4) == G(0x00580050, 0x00641830)) SafeWrite32(G(0x00DE8058, 0x0104F2A4), (UInt32)SunUpdateHook);
	else Log("sun hook NOT installed: unexpected entry at 00DE8058");
	if (*(UInt8*)G(0x0077E538, 0x0094BE00) != 0xE8 || *(UInt32*)G(0x00839F90, 0x00A6FAF0) != 0x0424548B)
	{
		Log("camera hooks NOT installed: unexpected code at 0077E538 or 00839F90");
		return;
	}
	WriteRelCall(G(0x0077E538, 0x0094BE00), (UInt32)CameraNodeUpdateHook);
	WriteRelJump(G(0x00839F90, 0x00A6FAF0), (UInt32)SetViewFrustumHook);
	// The mod uses things through a console line ("Activate player 1"), and a console line turns on the
	// engine's debug printing for its thread (byte +0x250 of the thread's block). A conversation opened
	// by that activation runs its topics' tests with the printing on, and the test "is offering services"
	// (0x00512570) then prints the name of a speaker it has not got when the speaker is no actor: an
	// intercom in the Jefferson Memorial crashed the game (read of 0x1C at 0x004E9A10, 2026-11-24).
	// Its "printing on?" jump is made unconditional: that test never prints.
	// shortcut: this one test only, the one seen to crash; another test that prints through a missing
	// actor would need the same, or the activation made without the console.
	if (*(UInt8*)G(0x005125BC, 0x005A2B59) == 0x74) SafeWrite8(G(0x005125BC, 0x005A2B59), 0xEB);
	// The room-opening function starts "push -1 / push 0x00C77F28" (7 bytes): the hook repeats them.
	if (*(UInt16*)G(0x00AE4660, 0x00B5F170) == 0xFF6A && *(UInt8*)G(0x00AE4662, 0x00B5F172) == 0x68
		&& *(UInt32*)G(0x00AE4663, 0x00B5F173) == G(0x00C77F28, 0x00F279D8))
	{
		WriteRelJump(G(0x00AE4660, 0x00B5F170), (UInt32)OpenRoomsHook);
		SafeWrite16(G(0x00AE4665, 0x00B5F175), 0x9090);
	}
	else Log("rooms: hook NOT installed: unexpected code at the room-opening function");
}

// ---- interior ceiling cut (spike S5) -------------------------------------------
// A horizontal D3D clip plane a set height above the player's feet, switched on whenever the
// renderer is set up with the isometric camera and off for every other camera (menus, HUD).
// Renderer global 0x0108F048 (seen in SetCameraFOV at 0x00AAEB8C). Its camera-setup virtual is slot
// 0x63 -> 0x00871CA0 (pos, dir, up, right, frustum, viewport), which builds the D3D view and
// projection matrices and sets them on the device at +0x288. Confirmed by decompiling it.
float g_isoCutHeight = 0;	// game units above the player's feet; 0 = no cut
float g_isoCamPos[3];		// where the camera hook put the camera this frame
float g_isoCutZ = 0;
typedef void (__thiscall* SetupCamera_t)(void* renderer, const float* pos, const float* dir, const float* up,
	const float* right, const CamFrustum* frustum, const float* viewport);
static SetupCamera_t g_origSetupCamera = nullptr;
static bool g_cutOn = false;	// the cut's clip plane is switched on right now
static int g_camDebug = 0;		// camera set-ups still to log ("!camdbg")
static int g_passDraws = 0, g_passTriangles = 0, g_passBig = 0;	// draw calls since the last camera set-up, their triangles, and how many had 500 or more

// ---- the player's ring, on the floor ----------------------------------------------------------------
// Drawn into the world's own picture and tested against its depth, after the world and before the image
// space, so the player's legs and whatever stands in front hide it as they would a mark on the floor
// (user, 2026-12-16: "draw on the floor / under the player"; it was a HUD picture laid over the feet).
// The world's target and depth are the ones the isometric camera's first draw goes to. The ring goes in
// at the first of: the engine moving to another target, a copy out of the world's (with anti-aliasing
// the world is a multisampled surface, copied out for the image space), or a full-screen pass. The
// trace "!ringdbg" logs a few frames of it.
struct RingCamera { float pos[3], dir[3], up[3], right[3]; CamFrustum frustum; };
static RingCamera g_ringCam;		// the isometric camera as last set up
static bool g_isoCamOn = false;		// it is the camera set up right now
static bool g_depthReversed = false;	// depth is 1 at the near plane and 0 at the far one: the mod LOD Flicker Fix, in both games (2026-12-24)
static bool g_ringPlayer = false;	// wanted (hud.cpp, IsoRingWanted)
static float g_ringReach = 0;		// the move ring's radius; 0 = none
static int g_worldDraws = 0;		// draws with the isometric camera this frame
static IDirect3DSurface9* g_worldTarget = nullptr, *g_worldDepth = nullptr;	// not held: valid within the frame only
static bool g_ringDone = false;		// the frame's ring is in (or the moment for it has passed)
static int g_ringDebug = 0;			// frames still to trace ("!ringdbg")
// The slope under the player's ring: heights over the feet at kRingSamples points round it, and the
// plane through the feet that fits them best (g_ringTilt: the rise per unit of cos and sin of the angle,
// times the radius). The ring lies on that plane instead of sinking into a slope's upper side (the
// wasteland, 2026-12-16); point by point it copied every bump of rough ground as a step. Cast on the
// tick, not while the frame is drawn; again when the player has moved or 150 ms have passed. A cast that
// fails (a miss, or the game's casts for the frame used up) keeps the height it had. Followed 40 up or
// down: the bare ground and the thing the player stands on (a floor piece, a ramp). Another thing only
// level with the feet, within 4 (the floor's next piece): a rock beside the feet was climbed, with a
// step in the ring at its edge (2026-12-16); the ring passes under it at the feet's height, as paint on
// the floor would.
static const int kRingSamples = 24;
static float g_ringGround[kRingSamples], g_ringTilt[2];
void IsoRingWanted(bool player, float reach)
{
	g_ringPlayer = player;
	g_ringReach = reach;
	static float at[3];
	static DWORD when = 0;
	PlayerCharacter* p = PlayerCharacter::GetSingleton();
	if (!player || !p || !p->parentCell) return;
	float feet[3] = { p->posX, p->posY, p->posZ }, moved[3] = { feet[0] - at[0], feet[1] - at[1], feet[2] - at[2] };
	float apart = moved[0] * moved[0] + moved[1] * moved[1] + moved[2] * moved[2];
	DWORD now = GetTickCount();
	if (apart < 6 * 6 && now - when < 150) return;
	if (apart > 200 * 200) memset(g_ringGround, 0, sizeof g_ringGround);	// somewhere else: nothing kept
	memcpy(at, feet, sizeof at);
	when = now;
	RayHit under;
	float downFrom[3] = { feet[0], feet[1], feet[2] + 40 }, downTo[3] = { feet[0], feet[1], feet[2] - 60 };
	TESObjectREFR* floor = RayCast(p->parentCell, downFrom, downTo, &under) && under.ref != p ? under.ref : (TESObjectREFR*)-1;	// -1: not known
	for (int i = 0; i < kRingSamples; ++i)
	{
		float a = i * 6.2831853f / kRingSamples, x = feet[0] + cosf(a) * 34, y = feet[1] + sinf(a) * 34;
		float from[3] = { x, y, feet[2] + 40 }, to[3] = { x, y, feet[2] - 60 };
		RayHit hit;
		if (!RayCast(p->parentCell, from, to, &hit) || hit.ref == p) continue;
		float rise = hit.pos[2] - feet[2];
		g_ringGround[i] = !hit.ref || hit.ref == floor ? (std::max)(-40.0f, (std::min)(40.0f, rise)) : fabsf(rise) <= 4 ? rise : 0;
	}
	g_ringTilt[0] = g_ringTilt[1] = 0;
	for (int i = 0; i < kRingSamples; ++i)	// least squares over evenly spread points: twice the mean of h cos a and h sin a
	{
		float a = i * 6.2831853f / kRingSamples;
		g_ringTilt[0] += 2 * g_ringGround[i] * cosf(a) / kRingSamples;
		g_ringTilt[1] += 2 * g_ringGround[i] * sinf(a) / kRingSamples;
	}
}

// "World z <= top" for the isometric camera as a clip plane. With shaders D3D wants it in clip space; for a parallel
// projection a world point is cam + right*x + up*(middle + yc*halfHeight) + dir*(near + zc*(far-near)), so it is a plane in
// (yc, zc) only (right has no z). The middle is 0 but on the talking screen, whose picture is moved up into the tube: left
// out, the cut took the ground too, and the tube was white (user, 2026-12-25). Reversed, zc is 1 less the depth.
static void CutPlane(float top, float plane[4])
{
	const RingCamera& c = g_ringCam;
	const CamFrustum& f = c.frustum;
	plane[0] = 0;
	plane[1] = -c.up[2] * (f.top - f.bottom) / 2;
	plane[2] = -c.dir[2] * (f.farPlane - f.nearPlane);
	plane[3] = top - c.pos[2] - c.up[2] * (f.top + f.bottom) / 2 - c.dir[2] * f.nearPlane;
	if (g_depthReversed) { plane[3] += plane[2]; plane[2] = -plane[2]; }
}

static void __fastcall SetupCameraHook(void* renderer, void*, const float* pos, const float* dir, const float* up,
	const float* right, const CamFrustum* frustum, const float* viewport)
{
	bool figure = FigureShown();
	if (figure) ShowBodyInTalk(PlayerCharacter::GetSingleton(), true);	// again: the game leaves it out between the camera's update and here
	FigureLight(figure);
	g_origSetupCamera(renderer, pos, dir, up, right, frustum, viewport);
	IDirect3DDevice9* device = *(IDirect3DDevice9**)((UInt8*)renderer + 0x288);
	g_isoCamOn = g_iso && frustum->ortho && fabsf(pos[0] - g_isoCamPos[0]) < 1
		&& fabsf(pos[1] - g_isoCamPos[1]) < 1 && fabsf(pos[2] - g_isoCamPos[2]) < 1;
	if (g_isoCamOn)
	{
		memcpy(g_ringCam.pos, pos, sizeof g_ringCam.pos);
		memcpy(g_ringCam.dir, dir, sizeof g_ringCam.dir);
		memcpy(g_ringCam.up, up, sizeof g_ringCam.up);
		memcpy(g_ringCam.right, right, sizeof g_ringCam.right);
		g_ringCam.frustum = *frustum;
		bool reversed = *(float*)((UInt8*)renderer + 0x9E8) < 0;	// the renderer's projection, row 3 column 3 (same place in both games)
		if (reversed != g_depthReversed) Log("camera: depth runs %s", reversed ? "backwards (LOD Flicker Fix)" : "forwards");
		g_depthReversed = reversed;
	}
	if (g_ringDebug) Log("ringdbg camera set up: isometric %d, %d world draws so far", g_isoCamOn, g_worldDraws);
	bool cut = g_isoCamOn && g_isoCutHeight > 0;
	if (cut)
	{
		float plane[4];
		CutPlane(g_isoCutZ, plane);
		device->SetClipPlane(1, plane);
	}
	// Plane 1, and only its own bit: plane 0 and the other bits are left as the engine has them
	// (a cell with water renders reflection and refraction passes; not checked which planes those use).
	DWORD planes = 0;
	device->GetRenderState(D3DRS_CLIPPLANEENABLE, &planes);
	device->SetRenderState(D3DRS_CLIPPLANEENABLE, cut ? planes | D3DCLIPPLANE1 : planes & ~D3DCLIPPLANE1);
	g_cutOn = cut;
	int draws = g_passDraws, triangles = g_passTriangles, big = g_passBig;
	g_passDraws = g_passTriangles = g_passBig = 0;
	if (g_camDebug > 0)	// "!camdbg": the next camera set-ups, with the fog the device has at that moment
	{
		--g_camDebug;
		Log("camdbg   (the pass before this one: %d draws, %d triangles, %d draws of 500 or more)", draws, triangles, big);
		DWORD fogOn = 0, fogColour = 0, fogStart = 0, fogEnd = 0;
		device->GetRenderState(D3DRS_FOGENABLE, &fogOn);
		device->GetRenderState(D3DRS_FOGCOLOR, &fogColour);
		device->GetRenderState(D3DRS_FOGSTART, &fogStart);
		device->GetRenderState(D3DRS_FOGEND, &fogEnd);
		D3DVIEWPORT9 vp; device->GetViewport(&vp);
		Log("camdbg pos (%.0f %.0f %.0f) dir (%.2f %.2f %.2f) half width %.0f near %.1f far %.0f ortho %d cut %d (z %.0f) vp %lux%lu fog %lu colour %06lX %.0f to %.0f",
			pos[0], pos[1], pos[2], dir[0], dir[1], dir[2], frustum->right, frustum->nearPlane, frustum->farPlane, frustum->ortho,
			cut, g_isoCutZ, vp.Width, vp.Height, fogOn, fogColour & 0xFFFFFF, *(float*)&fogStart, *(float*)&fogEnd);
	}
}

typedef HRESULT (__stdcall* DrawPrimitive_t)(IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT, UINT);
typedef HRESULT (__stdcall* DrawIndexed_t)(IDirect3DDevice9*, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);
typedef HRESULT (__stdcall* DrawUP_t)(IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT, const void*, UINT);
typedef HRESULT (__stdcall* DrawIndexedUP_t)(IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT, UINT, UINT, const void*, D3DFORMAT, const void*, UINT);
static DrawPrimitive_t g_origDraw = nullptr;
static DrawIndexed_t g_origDrawIndexed = nullptr;
static DrawUP_t g_origDrawUP = nullptr;
static DrawIndexedUP_t g_origDrawIndexedUP = nullptr;
typedef HRESULT (__stdcall* SetRenderTarget_t)(IDirect3DDevice9*, DWORD, IDirect3DSurface9*);
typedef HRESULT (__stdcall* StretchRect_t)(IDirect3DDevice9*, IDirect3DSurface9*, const RECT*, IDirect3DSurface9*, const RECT*, D3DTEXTUREFILTERTYPE);
static SetRenderTarget_t g_origSetRenderTarget = nullptr;
static StretchRect_t g_origStretchRect = nullptr;
typedef HRESULT (__stdcall* Present_t)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);
static Present_t g_origPresent = nullptr;
static int g_maxFps = 60;	// ini [General] MaxFPS; 0 = no cap

// A point on the floor in the world's target: pixels across and down, and depth as the isometric
// camera's parallel projection gives it (0 at the near plane, 1 at the far one).
static RingVertex RingPoint(const float p[3], float width, float height, BYTE alpha)
{
	const RingCamera& c = g_ringCam;
	const CamFrustum& f = c.frustum;
	float rel[3] = { p[0] - c.pos[0], p[1] - c.pos[1], p[2] - c.pos[2] };
	float x = rel[0] * c.right[0] + rel[1] * c.right[1] + rel[2] * c.right[2];
	float y = rel[0] * c.up[0] + rel[1] * c.up[1] + rel[2] * c.up[2];
	float z = rel[0] * c.dir[0] + rel[1] * c.dir[1] + rel[2] * c.dir[2];
	float nx = (2 * x - (f.right + f.left)) / (f.right - f.left), ny = (2 * y - (f.top + f.bottom)) / (f.top - f.bottom);
	float deep = (z - f.nearPlane) / (f.farPlane - f.nearPlane);
	return { (nx + 1) / 2 * width - 0.5f, (1 - ny) / 2 * height - 0.5f, g_depthReversed ? 1 - deep : deep, 1, D3DCOLOR_ARGB(alpha, 70, 210, 255) };
}

// A soft band round the player's feet: clear at its inner and outer edge, alpha in the middle. Lifted 3
// units off the floor so the floor under it does not win the depth test; on the slope round the feet when
// given (g_ringTilt, for a ring of radius 34), else flat at the feet.
static void RingBand(IDirect3DDevice9* d, const float feet[3], float radius, float band, BYTE alpha, float width, float height, const float* tilt)
{
	const int kSteps = 72;
	RingVertex strip[2][(kSteps + 1) * 2];
	for (int i = 0; i <= kSteps; ++i)
	{
		float a = i * 6.2831853f / kSteps, c = cosf(a), s = sinf(a);
		for (int k = 0; k < 3; ++k)
		{
			float r = radius + (k - 1) * band / 2, rise = tilt ? (tilt[0] * c + tilt[1] * s) * r / 34 : 0;
			float p[3] = { feet[0] + c * r, feet[1] + s * r, feet[2] + 3 + rise };
			RingVertex v = RingPoint(p, width, height, k == 1 ? alpha : 0);
			if (k < 2) strip[0][i * 2 + k] = v;		// inner edge to middle
			if (k > 0) strip[1][i * 2 + k - 1] = v;	// middle to outer edge
		}
	}
	for (auto& part : strip) g_origDrawUP(d, D3DPT_TRIANGLESTRIP, kSteps * 2, part, sizeof(RingVertex));
}

static void DrawRing(IDirect3DDevice9* d, const char* when, bool rebind)
{
	g_ringDone = true;
	if (g_ringDebug) Log("ringdbg ring's moment: %s, after %d world draws (target %p depth %p; wanted %d, reach %.0f)", when, g_worldDraws, g_worldTarget, g_worldDepth, g_ringPlayer, g_ringReach);
	PlayerCharacter* player = PlayerCharacter::GetSingleton();
	D3DSURFACE_DESC desc;
	const std::vector<FloorVertex>& tiles = TacTiles();
	if (!g_iso || !player || (!g_ringPlayer && g_ringReach <= 0 && !g_actionStance && tiles.empty()) || !g_worldTarget || !g_worldDepth || FAILED(g_worldTarget->GetDesc(&desc))) return;
	IDirect3DStateBlock9* saved = nullptr;	// made and let go each time: a state block kept would stop the device's reset
	if (FAILED(d->CreateStateBlock(D3DSBT_ALL, &saved)) || !saved) return;
	IDirect3DSurface9* target = nullptr, *depth = nullptr;
	if (rebind)
	{
		d->GetRenderTarget(0, &target);
		d->GetDepthStencilSurface(&depth);
		g_origSetRenderTarget(d, 0, g_worldTarget);
		d->SetDepthStencilSurface(g_worldDepth);
	}
	D3DVIEWPORT9 view = { 0, 0, desc.Width, desc.Height, 0, 1 };
	d->SetViewport(&view);
	d->SetVertexShader(nullptr);
	d->SetPixelShader(nullptr);
	d->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
	for (DWORD i = 0; i < 8; ++i) d->SetTexture(i, nullptr);
	static const DWORD states[][2] = { { D3DRS_ZENABLE, D3DZB_TRUE }, { D3DRS_ZWRITEENABLE, FALSE },
		{ D3DRS_ALPHABLENDENABLE, TRUE }, { D3DRS_SRCBLEND, D3DBLEND_SRCALPHA }, { D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA },
		{ D3DRS_BLENDOP, D3DBLENDOP_ADD }, { D3DRS_SEPARATEALPHABLENDENABLE, FALSE }, { D3DRS_ALPHATESTENABLE, FALSE },
		{ D3DRS_CULLMODE, D3DCULL_NONE }, { D3DRS_LIGHTING, FALSE }, { D3DRS_FOGENABLE, FALSE }, { D3DRS_STENCILENABLE, FALSE },
		{ D3DRS_CLIPPLANEENABLE, 0 }, { D3DRS_SCISSORTESTENABLE, FALSE },
		{ D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE },
		{ D3DRS_SRGBWRITEENABLE, FALSE }, { D3DRS_FILLMODE, D3DFILL_SOLID }, { D3DRS_SHADEMODE, D3DSHADE_GOURAUD } };
	for (auto& st : states) d->SetRenderState((D3DRENDERSTATETYPE)st[0], st[1]);
	const DWORD inFront = g_depthReversed ? D3DCMP_GREATEREQUAL : D3DCMP_LESSEQUAL, behind = g_depthReversed ? D3DCMP_LESS : D3DCMP_GREATER;
	d->SetRenderState(D3DRS_ZFUNC, inFront);
	d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
	d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
	d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
	d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
	d->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
	d->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
	float feet[3] = { player->posX, player->posY, player->posZ };
	if (!tiles.empty())
	{
		// The tactics mode's hexes: paint on the floor, brought 10 nearer the camera so that the floor does not hide it.
		static std::vector<RingVertex> flat;
		flat.clear();
		for (const FloorVertex& v : tiles)
		{
			float p[3];
			for (int i = 0; i < 3; ++i) p[i] = v.p[i] - g_ringCam.dir[i] * 10;
			flat.push_back(RingPoint(p, (float)desc.Width, (float)desc.Height, 0));
			flat.back().colour = v.colour;
		}
		// Then once more, faint, where something is in front: a stone on rough ground, a counter, a tank.
		for (int hidden = 0; hidden < 2; ++hidden)
		{
			if (hidden) for (RingVertex& v : flat) v.colour = (v.colour & 0x00FFFFFF) | ((v.colour >> 24) * 2 / 5) << 24;
			d->SetRenderState(D3DRS_ZFUNC, hidden ? behind : inFront);
			for (size_t first = 0; first < flat.size(); first += 30000)
				g_origDrawUP(d, D3DPT_TRIANGLELIST, (UINT)((std::min)(flat.size() - first, (size_t)30000) / 3), &flat[first], sizeof(RingVertex));
		}
		d->SetRenderState(D3DRS_ZFUNC, inFront);
	}
	else if (g_ringPlayer) RingBand(d, feet, 34, 10, 235, (float)desc.Width, (float)desc.Height, g_ringTilt);
	// The move ring is not hidden by what stands in front: behind shelves and walls it showed only in
	// pieces, and it is there to be read (the fight in Super-Duper Mart's back room, 2026-12-16).
	d->SetRenderState(D3DRS_ZENABLE, D3DZB_FALSE);
	if (g_ringReach > 0) RingBand(d, feet, g_ringReach, 6, 170, (float)desc.Width, (float)desc.Height, nullptr);
	// Action mode: the line of fire, a sight's beam from the gun's muzzle (its "ProjectileNode"; else the hand's
	// "Weapon" node, else the chest) to the middle of whoever is locked on, else 1200 units along the aim, level as
	// the shots fly, and fading out. A soft strip four pixels wide (at 1080 lines), over everything like the move ring.
	// Not with fists or a blade: a line to someone across the room promised a hit a bat cannot make.
	if (g_actionStance && CombatPlayerHasGun())
	{
		float from[3] = { feet[0], feet[1], feet[2] + kTargetHeight }, to[3], along[3];
		UInt8* body = Condition("IsWeaponOut", player) != 0 ? SceneNode(player) : nullptr;	// holstered, the gun is at the hip
		UInt8* tip = FindBone(body, "ProjectileNode");
		if (!tip) tip = FindBone(body, "Weapon");
		if (tip) memcpy(from, tip + 0x8C, sizeof from);	// the node's place in the world
		TESObjectREFR* lock = g_playerTarget;
		UInt8* theirs = lock ? SceneNode(lock) : nullptr;
		const float* middle = theirs ? *(float**)(theirs + 0x20) : nullptr;	// its drawn bound: a gecko's middle is well under chest height
		for (int i = 0; i < 3; ++i)
			along[i] = lock ? (middle ? middle[i] : (&lock->posX)[i] + (i == 2 ? kTargetHeight : 0)) - from[i] : g_actionAim[i] - (feet[i] + (i == 2 ? kTargetHeight : 0));
		float length = sqrtf(along[0] * along[0] + along[1] * along[1] + along[2] * along[2]), reach = lock ? length : 1200;
		if (length > 20)
		{
			for (int i = 0; i < 3; ++i) to[i] = from[i] + along[i] * (reach / length);
			RingVertex ends[2] = { RingPoint(from, (float)desc.Width, (float)desc.Height, 210), RingPoint(to, (float)desc.Width, (float)desc.Height, lock ? 210 : 0) };
			float nx = ends[0].y - ends[1].y, ny = ends[1].x - ends[0].x, across = hypotf(nx, ny), half = 2.0f * desc.Height / 1080;
			if (across > 1)
				for (int side = -1; side <= 1; side += 2)
				{
					RingVertex strip[4] = { ends[0], ends[0], ends[1], ends[1] };	// the middle of the line, then its clear edge
					for (int i = 1; i < 4; i += 2) { strip[i].x += side * nx * half / across; strip[i].y += side * ny * half / across; strip[i].colour &= 0x00FFFFFF; }
					g_origDrawUP(d, D3DPT_TRIANGLESTRIP, 2, strip, sizeof(RingVertex));
				}
		}
	}
	if (rebind)
	{
		g_origSetRenderTarget(d, 0, target);
		d->SetDepthStencilSurface(depth);
		if (target) target->Release();
		if (depth) depth->Release();
	}
	saved->Apply();
	saved->Release();
}

// Every draw: the world's target and depth from the isometric camera's first, and the ring at the first
// full-screen pass after the world, if no earlier moment took it.
static void RingOnDraw(IDirect3DDevice9* d, UINT triangles)
{
	if (g_ringDone) return;
	if (triangles <= 2 && g_worldDraws >= 20)
	{
		DWORD depthTest = TRUE;
		d->GetRenderState(D3DRS_ZENABLE, &depthTest);
		if (!depthTest) { DrawRing(d, "first full-screen pass", true); return; }
	}
	if (!g_isoCamOn || (g_worldDraws && g_worldDraws++)) return;
	// Near water the same camera draws the water's own small picture first (Goodsprings' well: the ring and the
	// hexes went into that, and none were seen). The world's picture is the one as big as the window's.
	IDirect3DSurface9* s = nullptr, *back = nullptr;
	D3DSURFACE_DESC size = {}, window = {};
	if (SUCCEEDED(d->GetRenderTarget(0, &s)) && s) { s->GetDesc(&size); s->Release(); }
	if (SUCCEEDED(d->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back)) && back) { back->GetDesc(&window); back->Release(); }
	if (g_ringDebug) Log("ringdbg first world draw into %p, %u x %u, the window's %u x %u", s, size.Width, size.Height, window.Width, window.Height);
	if (!s || size.Width < window.Width || size.Height < window.Height) return;
	g_worldDraws = 1;
	g_worldTarget = s;
	s = nullptr;
	if (SUCCEEDED(d->GetDepthStencilSurface(&s)) && s) { g_worldDepth = s; s->Release(); }
}

// Before the menus: the world's part of the frame is over.
static void RingFrameEnd()
{
	if (!g_ringDone && g_ringDebug && (g_ringPlayer || g_ringReach > 0)) Log("ringdbg frame ended with no moment for the ring (%d world draws)", g_worldDraws);
	if (g_ringDebug && !--g_ringDebug) Log("ringdbg done");
	g_ringDone = false;
	g_worldDraws = 0;
	g_worldTarget = g_worldDepth = nullptr;
}

static HRESULT __stdcall SetRenderTargetHook(IDirect3DDevice9* d, DWORD index, IDirect3DSurface9* surface)
{
	if (g_ringDebug) Log("ringdbg target %lu -> %p (world's %p, %d world draws)", index, surface, g_worldTarget, g_worldDraws);
	IDirect3DSurface9* now = nullptr;
	if (!g_ringDone && index == 0 && g_worldTarget && surface != g_worldTarget && g_worldDraws >= 20 && SUCCEEDED(d->GetRenderTarget(0, &now)) && now)
	{
		bool world = now == g_worldTarget;
		now->Release();
		if (world) DrawRing(d, "move to another target", false);
	}
	return g_origSetRenderTarget(d, index, surface);
}

static HRESULT __stdcall StretchRectHook(IDirect3DDevice9* d, IDirect3DSurface9* from, const RECT* fromRect, IDirect3DSurface9* to, const RECT* toRect, D3DTEXTUREFILTERTYPE filter)
{
	if (g_ringDebug) Log("ringdbg copy %p -> %p (world's %p, %d world draws)", from, to, g_worldTarget, g_worldDraws);
	if (!g_ringDone && from && from == g_worldTarget && g_worldDraws >= 20) DrawRing(d, "copy out of the world's target", true);
	return g_origStretchRect(d, from, fromRect, to, toRect, filter);
}

// Red arrows at the screen's edges toward the enemies of a fight outside it, drawn over the finished frame
// (the HUD included) while no menu is up; the one whose turn it is larger. It was not always plain what the
// player was fighting: a fight takes in actors 4000 off (user, 2026-12-17). The arrows keep above the
// bottom bar (Fallout 1-style or the game's own), on the line from the screen's middle to the enemy.
// The minimap (minimap.cpp) goes under them, cut to its square.
static void DrawFoeArrows(IDirect3DDevice9* d)
{
	POINT at[32];
	bool acting[32];
	RECT client, clip;
	bool shown = g_iso && !MenuMode();
	int n = shown ? CombatFoesOffScreen(at, acting, 32) : 0;
	TacBar bars[32];
	int barCount = shown ? TacBars(bars, 32) : 0;
	IDirect3DSurface9* back = nullptr;
	D3DSURFACE_DESC desc;
	if (!shown || !GetClientRect(g_hwnd, &client) || client.right <= 0 || FAILED(d->GetRenderTarget(0, &back)) || !back) return;
	HRESULT got = back->GetDesc(&desc);
	back->Release();
	if (FAILED(got)) return;
	static std::vector<RingVertex> map;
	map.clear();
	bool mapShown = MinimapBuild((float)desc.Width, (float)desc.Height, g_isoYaw, map, &clip);
	if (!n && !mapShown && !barCount) return;
	IDirect3DStateBlock9* saved = nullptr;
	if (FAILED(d->CreateStateBlock(D3DSBT_ALL, &saved)) || !saved) return;
	float w = (float)desc.Width, h = (float)desc.Height, sx = w / client.right, sy = h / client.bottom;
	float cx = w / 2, cy = h / 2, margin = h * 0.04f, bottom = h * 0.78f, size = h * 0.024f;
	D3DVIEWPORT9 view = { 0, 0, desc.Width, desc.Height, 0, 1 };
	d->SetViewport(&view);
	d->SetVertexShader(nullptr);
	d->SetPixelShader(nullptr);
	d->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
	for (DWORD i = 0; i < 8; ++i) d->SetTexture(i, nullptr);
	static const DWORD states[][2] = { { D3DRS_ZENABLE, D3DZB_FALSE }, { D3DRS_ZWRITEENABLE, FALSE },
		{ D3DRS_ALPHABLENDENABLE, TRUE }, { D3DRS_SRCBLEND, D3DBLEND_SRCALPHA }, { D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA },
		{ D3DRS_BLENDOP, D3DBLENDOP_ADD }, { D3DRS_SEPARATEALPHABLENDENABLE, FALSE }, { D3DRS_ALPHATESTENABLE, FALSE },
		{ D3DRS_CULLMODE, D3DCULL_NONE }, { D3DRS_LIGHTING, FALSE }, { D3DRS_FOGENABLE, FALSE }, { D3DRS_STENCILENABLE, FALSE },
		{ D3DRS_CLIPPLANEENABLE, 0 }, { D3DRS_SCISSORTESTENABLE, FALSE },
		{ D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE },
		{ D3DRS_SRGBWRITEENABLE, FALSE }, { D3DRS_FILLMODE, D3DFILL_SOLID }, { D3DRS_SHADEMODE, D3DSHADE_FLAT } };
	for (auto& st : states) d->SetRenderState((D3DRENDERSTATETYPE)st[0], st[1]);
	d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
	d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
	d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
	d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
	d->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
	d->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
	if (mapShown && SUCCEEDED(d->BeginScene()))
	{
		d->SetScissorRect(&clip);
		d->SetRenderState(D3DRS_SCISSORTESTENABLE, TRUE);
		for (size_t first = 0; first < map.size(); first += 30000)	// at most 10,000 triangles a call
			g_origDrawUP(d, D3DPT_TRIANGLELIST, (UINT)((std::min)(map.size() - first, (size_t)30000) / 3), &map[first], sizeof(RingVertex));
		d->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
		d->EndScene();
	}
	RingVertex tris[32 * 6];
	int count = 0;
	for (int i = 0; i < n; ++i)
	{
		float dx = at[i].x * sx - cx, dy = at[i].y * sy - cy, length = sqrtf(dx * dx + dy * dy);
		if (length < 1) continue;
		// Where that line leaves the box the arrows keep to: its tip.
		float t = 1e9f;
		if (dx > 0) t = (std::min)(t, (w - margin - cx) / dx);
		if (dx < 0) t = (std::min)(t, (margin - cx) / dx);
		if (dy > 0) t = (std::min)(t, (bottom - cy) / dy);
		if (dy < 0) t = (std::min)(t, (margin - cy) / dy);
		float ux = dx / length, uy = dy / length, s = acting[i] ? size * 1.5f : size;
		float tip[2] = { cx + dx * t, cy + dy * t };
		for (int layer = 0; layer < 2; ++layer)	// a dark rim, then the red
		{
			float grow = layer ? 1 : 1.25f, back = s * 1.6f * grow, half = s * 0.75f * grow;
			float tx = tip[0] + ux * (grow - 1) * s, ty = tip[1] + uy * (grow - 1) * s;
			D3DCOLOR colour = layer ? D3DCOLOR_ARGB(235, 225, 35, 25) : D3DCOLOR_ARGB(200, 0, 0, 0);
			tris[count++] = { tx, ty, 0, 1, colour };
			tris[count++] = { tx - ux * back - uy * half, ty - uy * back + ux * half, 0, 1, colour };
			tris[count++] = { tx - ux * back + uy * half, ty - uy * back - ux * half, 0, 1, colour };
		}
	}
	if (count && SUCCEEDED(d->BeginScene()))
	{
		g_origDrawUP(d, D3DPT_TRIANGLELIST, count / 3, tris, sizeof(RingVertex));
		d->EndScene();
	}
	if (barCount && SUCCEEDED(d->BeginScene()))	// health over the heads of a tactics fight
	{
		static std::vector<RingVertex> boxes;
		boxes.clear();
		auto box = [&](float x0, float y0, float x1, float y1, D3DCOLOR colour) {
			RingVertex c[4] = { { x0, y0, 0, 1, colour }, { x1, y0, 0, 1, colour }, { x0, y1, 0, 1, colour }, { x1, y1, 0, 1, colour } };
			for (int i : { 0, 1, 2, 2, 1, 3 }) boxes.push_back(c[i]);
		};
		for (int i = 0; i < barCount; ++i)
		{
			float x = bars[i].at.x * sx, y = bars[i].at.y * sy, half = h * 0.024f, thick = h * 0.005f, rim = h * 0.0015f;
			box(x - half - rim, y - rim, x + half + rim, y + thick + rim, D3DCOLOR_ARGB(210, 0, 0, 0));
			box(x - half, y, x - half + 2 * half * bars[i].part, y + thick, bars[i].foe ? D3DCOLOR_ARGB(240, 225, 60, 40) : D3DCOLOR_ARGB(240, 60, 220, 90));
			if (bars[i].acting)	// a pointer over whoever's turn it is
			{
				float s = h * 0.009f, top = y - rim * 3 - s * 1.4f;
				for (const RingVertex& v : { RingVertex{ x - s, top, 0, 1, D3DCOLOR_ARGB(240, 255, 220, 90) }, RingVertex{ x + s, top, 0, 1, D3DCOLOR_ARGB(240, 255, 220, 90) }, RingVertex{ x, top + s * 1.4f, 0, 1, D3DCOLOR_ARGB(240, 255, 220, 90) } }) boxes.push_back(v);
			}
		}
		g_origDrawUP(d, D3DPT_TRIANGLELIST, (UINT)boxes.size() / 3, boxes.data(), sizeof(RingVertex));
		d->EndScene();
	}
	saved->Apply();
	saved->Release();
}

// The frame cap. Fallout 3's engine is made for 60 frames a second: faster, its animations, physics and
// scripted scenes go wrong (the opening's scenes, full screen on a 240 Hz screen with vsync on, 2026-12-16).
// Each frame waits here, before it is shown, until its time has come.
static UInt32 g_framesShown = 0;	// for "!fps"
// "!shake <ms>": how far the head, the right hand and the hips of everyone near move from frame to frame, for that long.
static DWORD g_shakeUntil = 0;
static void ShakeFrame()
{
	static const char* const kBones[] = { "Bip01 Head", "Bip01 R Hand", "Bip01 Pelvis" };
	struct Way { float last[3][3], sum[3], most[3]; int frames; };
	static std::map<UInt32, Way> ways;
	if (!g_shakeUntil) return;
	bool done = (int)(GetTickCount() - g_shakeUntil) >= 0;
	for (TESObjectREFR* a : NearbyActors())
	{
		UInt8* node = SceneNode(a);
		Way& w = ways[a->refID];
		for (int b = 0; node && b < 3; ++b)
			if (UInt8* bone = FindBone(node, kBones[b]))
			{
				float* at = (float*)(bone + 0x8C), step = w.frames ? sqrtf((at[0] - w.last[b][0]) * (at[0] - w.last[b][0]) + (at[1] - w.last[b][1]) * (at[1] - w.last[b][1]) + (at[2] - w.last[b][2]) * (at[2] - w.last[b][2])) : 0;
				w.sum[b] += step; w.most[b] = (std::max)(w.most[b], step);
				memcpy(w.last[b], at, 12);
			}
		++w.frames;
		if (done) Log("  shake %08lX %s: a frame, over %d: head %.2f (most %.1f), hand %.2f (%.1f), hips %.2f (%.1f); hp %.0f, action %d, knocked %.0f, dead %.0f", a->refID, RefName(a), w.frames,
			w.sum[0] / w.frames, w.most[0], w.sum[1] / w.frames, w.most[1], w.sum[2] / w.frames, w.most[2], ActorValue(a, 16), AnimAction(a), Condition("GetKnockedState", a), Condition("GetDead", a));
	}
	if (done) { ways.clear(); g_shakeUntil = 0; Log("  shake done"); }
}

static void KeepForward();
static HRESULT __stdcall PresentHook(IDirect3DDevice9* d, const RECT* fromRect, const RECT* toRect, HWND window, const RGNDATA* dirty)
{
	++g_framesShown;
	DrawFoeArrows(d);
	KeepForward();
	ShakeFrame();
	static LARGE_INTEGER freq, first, next;
	static int frames = 0;
	LARGE_INTEGER now;
	QueryPerformanceCounter(&now);
	if (!freq.QuadPart) { QueryPerformanceFrequency(&freq); timeBeginPeriod(1); first = next = now; }
	// Once, ten seconds in at 60: the rate the game ran at (158 uncapped on the 240 Hz screen, at the main menu).
	if (++frames == 600) Log("frames: %.0f a second (cap %d), thread %lu", 599.0 * freq.QuadPart / (now.QuadPart - first.QuadPart), g_maxFps, GetCurrentThreadId());
	if (g_maxFps > 0)
	{
		next.QuadPart += freq.QuadPart / g_maxFps;
		if (next.QuadPart < now.QuadPart) next = now;	// running late: no wait, and no rush to catch up
		for (LONGLONG left; QueryPerformanceCounter(&now), (left = next.QuadPart - now.QuadPart) > 0;)
			if (left > freq.QuadPart / 500) Sleep(1); else YieldProcessor();	// the last 2 ms spun: Sleep overshoots
	}
	return g_origPresent(d, fromRect, toRect, window, dirty);
}

// The engine's full-screen passes (image space, and in a cell with water the copies and blends it
// draws after setting the world camera up a second time) are rectangles of two triangles, drawn while
// the cut's clip plane is still switched on: they were clipped like ceilings, and the Jefferson
// Memorial's rotunda drew black (2026-11-23). So the cut is lifted for a draw of at most two triangles
// with the depth test off, and put back after it. Device vtable slots 81 to 84 (d3d9.h's order).
struct LiftCut
{
	IDirect3DDevice9* device; DWORD planes; bool lifted;
	LiftCut(IDirect3DDevice9* d, UINT triangles) : device(d), planes(0), lifted(false)
	{
		++g_passDraws; g_passTriangles += triangles; if (triangles >= 500) ++g_passBig;
		RingOnDraw(d, triangles);
		// Two triangles and no depth test: a full-screen rectangle. (Light shafts in a room are two
		// triangles too, with the depth test on: those stay cut, or they stand up out of the room.)
		DWORD depthTest = TRUE;
		if (g_cutOn && triangles <= 2) device->GetRenderState(D3DRS_ZENABLE, &depthTest);
		lifted = g_cutOn && triangles <= 2 && !depthTest;
		if (!lifted) return;
		device->GetRenderState(D3DRS_CLIPPLANEENABLE, &planes);
		device->SetRenderState(D3DRS_CLIPPLANEENABLE, planes & ~D3DCLIPPLANE1);
	}
	~LiftCut() { if (lifted) device->SetRenderState(D3DRS_CLIPPLANEENABLE, planes | D3DCLIPPLANE1); }
};
// The game's particles (fire, smoke, sparks: PARTICLE.vso in the shader packages) put each quad's corners
// in clip space as offset * ScaleAdjust (c14.xy) + the centre, and leave it to the divide by w (the depth) to
// shrink them with distance. The parallel projection has w = 1: a burning radroach's flames came out many
// screens across, and the empty space round the rooms washed white and yellow up to the ceiling cut's line,
// as the Underworld clinic's fire had (user, 2026-12-16). So with the isometric camera c14 is the
// projection's own scale before a particle draw: 2 / (right - left), 2 / (top - bottom).
typedef HRESULT (__stdcall* SetVertexShader_t)(IDirect3DDevice9*, IDirect3DVertexShader9*);
static SetVertexShader_t g_origSetVertexShader = nullptr;
static bool g_particleShader = false;	// the vertex shader set now is the particles'
static HRESULT __stdcall SetVertexShaderHook(IDirect3DDevice9* d, IDirect3DVertexShader9* shader)
{
	static std::map<IDirect3DVertexShader9*, bool> known;	// by its constant table's names, read once
	g_particleShader = false;
	if (shader)
	{
		auto it = known.find(shader);
		if (it == known.end())
		{
			UINT size = 0;
			std::string code;
			if (SUCCEEDED(shader->GetFunction(nullptr, &size)) && size > 0 && size < 0x10000)
			{
				code.resize(size);
				if (FAILED(shader->GetFunction(&code[0], &size))) code.clear();
			}
			bool particle = code.find("ScaleAdjust") != std::string::npos && code.find("InstanceData") != std::string::npos;
			it = known.emplace(shader, particle).first;
			if (particle) Log("renderer: the particles' vertex shader is %p", shader);
		}
		g_particleShader = it->second;
	}
	return g_origSetVertexShader(d, shader);
}
static void ParticleScale(IDirect3DDevice9* d)
{
	if (!g_particleShader || !g_isoCamOn) return;
	const CamFrustum& f = g_ringCam.frustum;
	float scale[4] = { 2 / (f.right - f.left), 2 / (f.top - f.bottom), 0, 0 };
	static bool logged = false;
	if (!logged)
	{
		float was[4] = {};
		d->GetVertexShaderConstantF(14, was, 1);
		Log("renderer: particle scale %.4f %.4f with the isometric camera (the game's %.4f %.4f)", scale[0], scale[1], was[0], was[1]);
		logged = true;
	}
	d->SetVertexShaderConstantF(14, scale, 1);
}

static HRESULT __stdcall DrawHook(IDirect3DDevice9* d, D3DPRIMITIVETYPE type, UINT start, UINT count)
{
	LiftCut lift(d, count);
	ParticleScale(d);
	return g_origDraw(d, type, start, count);
}
// A ghost must not write depth: the edge glow on the player (an effect drawn later, tested against the depth
// buffer) was thrown away behind a wall ghosted to 0.06, and at the top of the Washington Monument the player
// was a ring on the floor (2026-11-24). The shader property's own "ZBuffer write" flag changed nothing. So,
// while anything is ghosted, a blended draw that would write depth is drawn without: a ghost is the only
// big thing drawn so; the engine's own fading-in objects lose their depth for the half second they fade.
static int g_ghostDraws = 0;	// such draws since the last camera set-up (debug "!camdbg")
static HRESULT __stdcall DrawIndexedHook(IDirect3DDevice9* d, D3DPRIMITIVETYPE type, INT base, UINT minIndex, UINT vertices, UINT start, UINT count)
{
	LiftCut lift(d, count);
	ParticleScale(d);
	DWORD blend = FALSE, write = FALSE;
	if (g_iso && OccludersGhosting() && SUCCEEDED(d->GetRenderState(D3DRS_ALPHABLENDENABLE, &blend)) && blend
		&& SUCCEEDED(d->GetRenderState(D3DRS_ZWRITEENABLE, &write)) && write)
	{
		++g_ghostDraws;
		// Its part below the player's feet first, unfaded: Vault 101's rooms are built of kit pieces whose one
		// mesh is a wall and the floor before it, and a wall ghosted in front of the player took its floor
		// along: black patches round the player that moved as the player walked (2026-12-16). Below the feet
		// nothing hides the player from a camera above. The plane is the ceiling cut's (SetupCameraHook).
		// Unfaded, not with blending off: the blood on a ghosted pavement came out as black squares (2026-12-22).
		// The fade is the alpha of the lighting shaders' AmbientColor, pixel constant 1 (both games).
		if (g_isoCamOn)
		{
			float plane[4];
			CutPlane(g_ghostFloorZ, plane);
			DWORD planes = 0;
			float ambient[4] = {};
			d->GetRenderState(D3DRS_CLIPPLANEENABLE, &planes);
			d->GetPixelShaderConstantF(1, ambient, 1);
			float unfaded[4] = { ambient[0], ambient[1], ambient[2], 1 };
			d->SetClipPlane(2, plane);
			d->SetRenderState(D3DRS_CLIPPLANEENABLE, planes | D3DCLIPPLANE2);
			d->SetPixelShaderConstantF(1, unfaded, 1);
			g_origDrawIndexed(d, type, base, minIndex, vertices, start, count);
			d->SetPixelShaderConstantF(1, ambient, 1);
			d->SetRenderState(D3DRS_CLIPPLANEENABLE, planes);
		}
		d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
		HRESULT result = g_origDrawIndexed(d, type, base, minIndex, vertices, start, count);
		d->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
		return result;
	}
	return g_origDrawIndexed(d, type, base, minIndex, vertices, start, count);
}
static HRESULT __stdcall DrawUPHook(IDirect3DDevice9* d, D3DPRIMITIVETYPE type, UINT count, const void* data, UINT stride)
{
	LiftCut lift(d, count);
	return g_origDrawUP(d, type, count, data, stride);
}
static HRESULT __stdcall DrawIndexedUPHook(IDirect3DDevice9* d, D3DPRIMITIVETYPE type, UINT minIndex, UINT vertices, UINT count,
	const void* indices, D3DFORMAT format, const void* data, UINT stride)
{
	LiftCut lift(d, count);
	return g_origDrawIndexedUP(d, type, minIndex, vertices, count, indices, format, data, stride);
}

// The figure on the full Fallout 1 interface's item page stands on black outdoors too: the picture is wiped with the
// sky's colour before the world is drawn.
typedef HRESULT (__stdcall* Clear_t)(IDirect3DDevice9*, DWORD, const D3DRECT*, DWORD, D3DCOLOR, float, DWORD);
static Clear_t g_origClear = nullptr;
static HRESULT __stdcall ClearHook(IDirect3DDevice9* d, DWORD count, const D3DRECT* rects, DWORD flags, D3DCOLOR colour, float z, DWORD stencil)
{
	return g_origClear(d, count, rects, flags, FigureShown() && colour != 0xFFFFFFFF ? colour & 0xFF000000 : colour, z, stencil);	// white: a shadow's
}

// Called from Tick until the renderer exists. patch = false only logs what it found.
static bool InstallRendererHook(bool patch)
{
	void*** renderer = *(void****)G(0x0108F048, 0x011F4748);
	if (!renderer) return false;
	void** vtable = *renderer;
	void** device = *(void***)((UInt8*)renderer + 0x288);
	UInt32 entry = (UInt32)vtable[0x63];
	bool sane = entry > 0x00401000 && entry < G(0x00D90000, 0x00FDE58B) && device && (UInt32)*device > G(0x01200000, 0x01500000);
	Log("renderer %p vtable %p SetupCamera slot -> %08lX, device %p (vtable %p): %s", renderer, vtable, entry,
		device, device ? *device : nullptr, sane ? "looks right" : "NOT as expected");
	if (patch && sane && !g_origSetupCamera)
	{
		g_origSetupCamera = (SetupCamera_t)entry;
		SafeWrite32((UInt32)&vtable[0x63], (UInt32)SetupCameraHook);
		void** draw = (void**)*device;	// the device object's own vtable
		g_origDraw = (DrawPrimitive_t)draw[81];
		g_origDrawIndexed = (DrawIndexed_t)draw[82];
		g_origDrawUP = (DrawUP_t)draw[83];
		g_origDrawIndexedUP = (DrawIndexedUP_t)draw[84];
		SafeWrite32((UInt32)&draw[81], (UInt32)DrawHook);
		SafeWrite32((UInt32)&draw[82], (UInt32)DrawIndexedHook);
		SafeWrite32((UInt32)&draw[83], (UInt32)DrawUPHook);
		SafeWrite32((UInt32)&draw[84], (UInt32)DrawIndexedUPHook);
		g_origStretchRect = (StretchRect_t)draw[34];
		g_origSetRenderTarget = (SetRenderTarget_t)draw[37];
		SafeWrite32((UInt32)&draw[34], (UInt32)StretchRectHook);
		SafeWrite32((UInt32)&draw[37], (UInt32)SetRenderTargetHook);
		g_origClear = (Clear_t)draw[43];
		SafeWrite32((UInt32)&draw[43], (UInt32)ClearHook);
		g_origPresent = (Present_t)draw[17];
		SafeWrite32((UInt32)&draw[17], (UInt32)PresentHook);
		g_origSetVertexShader = (SetVertexShader_t)draw[92];
		SafeWrite32((UInt32)&draw[92], (UInt32)SetVertexShaderHook);
	}
	return true;
}

// ---- player shots go to the chosen target ------------------------------------------
// The game aims the player's shots along the camera, which in isometric view points at the ground.
// Weapon fire creates its projectile through one call at 0x004BF017 to 0x007C9D80
// (form, shooter, ?, ?, x, y, z, heading, pitch, ...; site and layout from Fallout3-FLOW, MIT).
// While the game builds the player's projectile it turns it to the direction of the gun's muzzle
// node and moves it to the muzzle: 0x007CA1C0, called once, from the projectile's set-up at
// 0x007CDCA4 (this is the "steady 10 degrees" and the jitter measured on 2026-11-17, which come from
// the arm's animation pose). The call is redirected so that, right after it, the shot is turned from
// where it now starts to the target: the chosen bone for an aimed shot, else the chest.
TESObjectREFR* g_playerTarget = nullptr;	// set by the combat code; null = leave the game's aim alone
typedef void* (__cdecl* CreateProjectile_t)(UInt32, UInt32, UInt32, UInt32, float, float, float, float, float,
	UInt32, UInt32, UInt32, UInt32, UInt32, UInt32, UInt32);
static bool g_steerShot = false;	// the projectile being created is the player's, to be steered at g_shotAim
static bool g_atMuzzle = false;	// it was moved to the muzzle, and counted there
static float g_shotAim[3];

static void __fastcall MuzzleAimHook(TESObjectREFR* projectile)
{
	((void (__fastcall*)(TESObjectREFR*))G(0x007CA1C0, 0x009BD860))(projectile);
	if (!g_steerShot) return;
	g_atMuzzle = true;
	float dx = g_shotAim[0] - projectile->posX, dy = g_shotAim[1] - projectile->posY, dz = g_shotAim[2] - projectile->posZ;
	static int shown = 0;
	if (shown++ < 12) Log("    muzzle (%.0f %.0f %.0f), to the aim point %.0f across %.0f up", projectile->posX, projectile->posY, projectile->posZ, sqrtf(dx * dx + dy * dy), dz);
	float lift = 0, aside = g_actionMode ? 0 : CombatShotDeflection(&lift);	// a rolled miss goes wide, and up close over the target; action mode rolls nothing
	projectile->rotZ = atan2f(dx, dy) + aside;
	projectile->rotX = -atan2f(dz, sqrtf(dx * dx + dy * dy)) - lift;	// positive pitch looks down
	// The visible bullet's node, built the way 0x007CA1C0 builds it: 0x00823930 makes a rotation
	// matrix from (z, x, y) angles (thiscall, matrix in ECX), copied to the node's local rotation.
	if (UInt8* node = SceneNode(projectile))
	{
		float m[9];
		((void (__thiscall*)(float*, float, float, float))G(0x00823930, 0x00A59660))(m, projectile->rotZ, projectile->rotX, projectile->rotY);
		memcpy(node + 0x34, m, sizeof(m));
	}
}

// Where a round rolled a hit strikes. When its ray meets something else first the game still counts it as the target's
// ("always hit"), but at the target's feet, and the bone nearest to that says which body part: a leg, for head shots too
// (CheerfulOptimist: "blows off a leg", 2026-12-24). It asks for the target's place there (Projectile::AddImpact), and
// gets the point the round was aimed at; and an aimed shot's body part is the one picked (the head's bone lies at the
// neck, and the torso's was nearer).
static struct { TESObjectREFR* target; float at[3]; int part; DWORD when; } g_rolledHit;
static bool RolledHit(TESObjectREFR* target) { return target == g_rolledHit.target && GetTickCount() - g_rolledHit.when < 5000; }
static const float* __fastcall HitPlaceHook(TESObjectREFR* target) { return RolledHit(target) ? g_rolledHit.at : &target->posX; }
static int __fastcall HitPartHook(TESObjectREFR* target, void*, void* bone)
{
	if (RolledHit(target) && g_rolledHit.part >= 0) return g_rolledHit.part;
	return ((int (__thiscall*)(void*, void*))G(0x006F8E30, 0x008B3EF0))(target, bone);	// Actor::GetDamageLocation
}

// A throw the roll calls a hit goes off at the one it is meant for. Outside V.A.T.S. the game lets a grenade pass through
// people and roll on (809 away for a raider at 703, and 1328 when it stopped, 2026-12-25); in V.A.T.S. it cuts the fuse
// short on touching the target (GrenadeProjectile::ReportCollision, 0x007C22A0), and so does this.
static struct { TESObjectREFR* ref; UInt32 id, target; float was[3]; } g_lob;
static void LobTick()
{
	if (!g_lob.ref) return;
	TESObjectREFR* target = (TESObjectREFR*)LookupFormByID(g_lob.target);
	UInt8* node = LookupFormByID(g_lob.id) == g_lob.ref && !(g_lob.ref->flags & 0x20) && target ? SceneNode(target) : nullptr;
	float* body = node ? *(float**)(node + 0x20) : nullptr;	// the bounding sphere: middle, radius
	if (!body) { g_lob.ref = nullptr; return; }
	const float now[3] = { g_lob.ref->posX, g_lob.ref->posY, g_lob.ref->posZ };
	float step[3], along = 0, length = 0, apart = 0;	// the nearest it came since the last frame: it flies 20 to 80 in one
	for (int i = 0; i < 3; ++i) { step[i] = now[i] - g_lob.was[i]; along += (body[i] - g_lob.was[i]) * step[i]; length += step[i] * step[i]; }
	along = length > 0 ? (std::min)(1.0f, (std::max)(0.0f, along / length)) : 0;
	for (int i = 0; i < 3; ++i) { float d = body[i] - g_lob.was[i] - along * step[i]; apart += d * d; }
	memcpy(g_lob.was, now, sizeof now);
	float& fuse = *(float*)((UInt8*)g_lob.ref + G(0xDC, 0xE4)), reach = (std::max)(70.0f, body[3]);
	if (apart > reach * reach) return;
	if (fuse > 0.01f) { Log("  the grenade reached %08X: fuse %.1f cut short", g_lob.target, fuse); fuse = 0.01f; }
	g_lob.ref = nullptr;
}

static void* __cdecl CreateProjectileHook(UInt32 form, UInt32 shooter, UInt32 a2, UInt32 a3, float x, float y, float z,
	float heading, float pitch, UInt32 a9, UInt32 a10, UInt32 a11, UInt32 a12, UInt32 a13, UInt32 a14, UInt32 a15)
{
	static int logged = 0;
	bool me = g_iso && shooter == (UInt32)PlayerCharacter::GetSingleton();
	TESObjectREFR* const target = TacShooter() ? TacShotAt() : g_playerTarget;
	bool mine = target && (me || (shooter && shooter == (UInt32)TacShooter()));	// the player's, or in a tactics fight whoever's attack it is
	bool level = me && !mine && g_actionMode;	// action mode with nobody locked: along the pointer's line
	static TESObjectREFR* loggedFor = nullptr;	// the shot log starts again for each new target
	if (mine && target != loggedFor) { loggedFor = target; logged = 0; }
	bool falls = false;	// thrown or lobbed, not shot
	float lobbed[3], strikes[3];	// strikes: the point meant, whatever way the round takes there (New Vegas's 10mm falls a little too)
	if (mine)
	{
		g_shotAim[0] = target->posX;
		g_shotAim[1] = target->posY;
		g_shotAim[2] = target->posZ + kTargetHeight;
		// A big body is aimed at higher: at the height of its bounding sphere's centre (scene node +0x20)
		// when that is above a person's chest. Chest height is knee height for a Behemoth, and whole
		// bursts went between its legs (2026-11-23). Never lower than the chest: for people the sphere's
		// centre is about 58 up, and shots at that height stopped in the crates and shelves beside the
		// target (0 hits in 11 in the Super-Duper Mart). Only the height is taken: at arm's length the
		// centre itself can lie almost on the muzzle, and a direction taken from that is noise.
		UInt8* targetNode = SceneNode(target);
		float* body = targetNode ? *(float**)(targetNode + 0x20) : nullptr;
		// A creature is aimed at its sphere's centre whatever the height: a radroach lies under 40 high, and
		// shots at chest height went over its back (5 on target, none hit, at Butch's mother, 2026-11-24).
		bool creature = target->baseForm && target->baseForm->typeID == kForm_Creature;
		if (body && (creature ? body[3] > 5 : body[3] > 20 && body[2] > g_shotAim[2])) g_shotAim[2] = body[2];
		// A thing (CombatShootThing) at the middle of what is drawn: the Brain's jar stands on a pedestal.
		bool thing = !creature && !(target->baseForm && target->baseForm->typeID == kForm_NPC);
		if (body && thing) memcpy(g_shotAim, body, 12);
		// And at its spine bone when it has one: a radroach's hit shape is a few units thick, and shots through
		// the middle of its sphere from above passed it on the bed in Butch's quarters (2026-11-24).
		UInt8* spine = creature ? FindBone(targetNode, "Bip01 Spine") : nullptr;
		if (spine) memcpy(g_shotAim, spine + 0x8C, 12);
		bool aimed = me && CombatAimPoint(g_shotAim);	// an aimed shot: at the body part's bone
		const float muzzle[3] = { x, y, z };
		memcpy(strikes, g_shotAim, sizeof strikes);
		falls = TacLob((TESObjectREFR*)shooter, target, (void*)form, muzzle, me ? g_shotAim : lobbed);
		if (logged < 12)
		{
			TESObjectREFR* from = (TESObjectREFR*)shooter;
			Log("  projectile: %s shot%s, aim point (%.0f %.0f %.0f), shooter (%.0f %.0f %.0f), target feet (%.0f %.0f %.0f) radius %.0f", me ? "player's" : "their", aimed ? ", aimed at a bone" : "",
				g_shotAim[0], g_shotAim[1], g_shotAim[2], from->posX, from->posY, from->posZ, target->posX, target->posY, target->posZ, body ? body[3] : 0);
		}
	}
	else if (level)
	{
		// The line ActionStance last set; one fired long after (a slow weapon, or by another way) goes level the way the player faces.
		PlayerCharacter* p = PlayerCharacter::GetSingleton();
		float ahead[3] = { p->posX + sinf(p->rotZ) * 5000, p->posY + cosf(p->rotZ) * 5000, p->posZ + kTargetHeight };
		memcpy(g_shotAim, GetTickCount() - g_actionAimAt < 1500 ? g_actionAim : ahead, sizeof g_shotAim);
	}
	else if (g_iso)
	{
		float lift;
		heading += CombatEnemyShot((TESObjectREFR*)shooter, &lift);	// enemies' shots are rolled too (Fallout 1's rules)
		pitch -= lift;
	}
	g_steerShot = mine || level;
	g_atMuzzle = false;
	if (me && g_actionMode) ++g_actionShots;
	// A round the roll calls a hit, at a person or creature, goes the way V.A.T.S. sends its hits: arg 10 the
	// target, arg 11 "always hit" (as Fire, 0x004BE1A0, passes them), so the first thing its ray meets counts
	// as the target. Rounds the roll called hits did no harm when the muzzle's line, lower and beside the
	// chest line the aim check tests, met a ledge's edge first (an alien above the Weapons Lab, 2026-11-26).
	if (mine && target->baseForm && (target->baseForm->typeID == kForm_NPC || target->baseForm->typeID == kForm_Creature) && !g_actionMode && CombatShotOnTarget())
	{
		a10 = (UInt32)target;
		a11 = 1;
		g_rolledHit = { target, { strikes[0], strikes[1], strikes[2] }, me ? CombatAimPart() : -1, GetTickCount() };
	}
	if (mine && !me)
	{
		// The muzzle step (MuzzleAimHook) is the player's only: another's round is turned, and counted, here.
		float dx = g_shotAim[0] - x, dy = g_shotAim[1] - y, dz = g_shotAim[2] - z, lift = 0;
		heading = atan2f(dx, dy) + CombatShotDeflection(&lift);
		if (*(float*)(form + 0x64) > 0) pitch -= lift;	// the projectile's gravity: a grenade keeps the arc the game threw it in
		else pitch = -atan2f(dz, sqrtf(dx * dx + dy * dy)) - lift;
	}
	// The player's throw is as strong as the button was held long (591 a second for the grenade's 1200, and it fell 160 short of
	// a raider at 422); the aim point is worked out for a full one. So a full one it is.
	float* held = (float*)((UInt8*)PlayerCharacter::GetSingleton() + G(0x68C, 0x730)), was = *held;	// the release timer
	if (me && falls) *held = 10;
	void* projectile = ((CreateProjectile_t)G(0x007C9D80, 0x009BCA60))(form, shooter, a2, a3, x, y, z, heading, pitch, a9, a10, a11, a12, a13, a14, a15);
	*held = was;
	// With somebody between the player's eyes and the muzzle (at arm's length) the game skips the muzzle step: the round strikes
	// at once. Not counted, five of a burst's six rounds were dropped as not rolled (2026-12-25).
	float unused;
	if (me && mine && !g_atMuzzle && !g_actionMode) CombatShotDeflection(&unused);
	if (falls && (a11 & 0xFF) && projectile) g_lob = { (TESObjectREFR*)projectile, ((TESObjectREFR*)projectile)->refID, target->refID, { x, y, z } };
	g_steerShot = false;
	if (mine && projectile && logged++ < 12)
	{
		TESObjectREFR* p = (TESObjectREFR*)projectile;
		Log("    starts at (%.0f %.0f %.0f), heading %.3f pitch %.3f", p->posX, p->posY, p->posZ, p->rotZ, p->rotX);
		// What the engine's ray hit: a hitscan round (5.56 and the like) decides its hit at creation, from the
		// muzzle, before the tracer is pushed out ("starts at" above). Projectile +0xCC = the range left to
		// the hit, +0x80 = its first impact { ref, point } (layouts from f3_decomp, checked on this exe).
		UInt8* impact = *(UInt8**)((UInt8*)p + G(0x80, 0x88));
		TESObjectREFR* struck = impact ? *(TESObjectREFR**)impact : nullptr;
		float* at = impact ? (float*)(impact + 4) : nullptr;
		Log("    %s; hit range %.0f, impact on %08lX %s at (%.0f %.0f %.0f)", a11 ? "always hit" : "on its own",
			*(float*)((UInt8*)p + 0xCC), struck ? struck->refID : 0, struck ? RefName(struck) : (impact ? "(the world)" : "none"),
			at ? at[0] : 0.0f, at ? at[1] : 0.0f, at ? at[2] : 0.0f);
	}
	return projectile;
}

// ---- the player's line of sight starts at the player's eyes --------------------------------------------
// GetLOS with the player as subject (handler 0x00515850) casts its rays from the world camera's position,
// set at 0x005159F8 by a call to 0x00469050 (thiscall, the ray query and one NiPoint3*). In the iso view
// the camera stands outside the roof, so every "Player.GetLOS" indoors was 0: Those!'s script never saw
// Fred Wilks's body a few steps away (Grayditch, 2026-12-03; 1 with the mode off). The start is moved to
// the player's eyes, at the height Actor::LineOfSight uses for the player (0x6FA060, or 0x6FB050 sneaking);
// the rest (on-screen test, three target heights, fallback) is the game's (from f3_decomp, checked on this exe).
static void __fastcall LosOriginHook(void* query, void*, const float* origin)
{
	float eye[3];
	if (g_iso)
	{
		UInt8* p = *(UInt8**)G(0x0107A104, 0x011DEA3C);
		const float* pos = (const float*)(p + G(0x2C, 0x30));
		bool sneak = ((bool (__thiscall*)(void*))G(0x0045C200, 0x004997B0))(p);
		float h = sneak ? ((float (__thiscall*)(void*, bool))G(0x006FB050, 0x008854D0))(p, true) : ((float (__thiscall*)(void*))G(0x006FA060, 0x008BE940))(p);
		eye[0] = pos[0]; eye[1] = pos[1]; eye[2] = pos[2] + h;
		origin = eye;
	}
	((void (__thiscall*)(void*, const float*))G(0x00469050, 0x004A3DA0))(query, origin);
}

static void InstallProjectileHook()
{
	if (*(UInt8*)G(0x005159F8, 0x0059CBDD) == 0xE8 && G(0x005159F8, 0x0059CBDD) + 5 + *(SInt32*)G(0x005159F9, 0x0059CBDE) == G(0x00469050, 0x004A3DA0)) WriteRelCall(G(0x005159F8, 0x0059CBDD), (UInt32)LosOriginHook);
	else Log("line-of-sight hook NOT installed: unexpected code at 005159F8");
	// expected: call 007C9D80, and call 007CA1C0
	if (*(UInt8*)G(0x004BF017, 0x005245BD) != 0xE8 || G(0x004BF017, 0x005245BD) + 5 + *(SInt32*)G(0x004BF018, 0x005245BE) != G(0x007C9D80, 0x009BCA60)
		|| *(UInt8*)G(0x007CDCA4, 0x009BDE43) != 0xE8 || G(0x007CDCA4, 0x009BDE43) + 5 + *(SInt32*)G(0x007CDCA5, 0x009BDE44) != G(0x007CA1C0, 0x009BD860))
	{
		Log("projectile hook NOT installed: unexpected code at 004BF017 or 007CDCA4");
		return;
	}
	WriteRelCall(G(0x004BF017, 0x005245BD), (UInt32)CreateProjectileHook);
	WriteRelCall(G(0x007CDCA4, 0x009BDE43), (UInt32)MuzzleAimHook);
	static const UInt8 place[] = { 0x8B, 0x82, 0xF4, 0x01, 0x00, 0x00, 0xFF, 0xD0 };	// mov eax, [edx+1F4]; call eax: the target's GetPos
	const UInt32 at = G(0x007CAA84, 0x009BF692), parts[] = { G(0x007CAB75, 0x009BF7A8), G(0x007CAC89, 0x009BF900) };
	bool same = !memcmp((void*)at, place, sizeof place);
	for (UInt32 p : parts) same = same && *(UInt8*)p == 0xE8 && p + 5 + *(SInt32*)(p + 1) == G(0x006F8E30, 0x008B3EF0);
	if (!same) { Log("hit place hook NOT installed: unexpected code at %08X", at); return; }
	WriteRelCall(at, (UInt32)HitPlaceHook);
	for (UInt32 p : parts) WriteRelCall(p, (UInt32)HitPartHook);
	SafeWrite8(at + 5, 0x90); SafeWrite8(at + 6, 0x90); SafeWrite8(at + 7, 0x90);
}

// ---- actors in the player's cell (spike S4) ----------------------------------
// Nearest first: the actors the game runs in full detail, indoors only those in the player's cell.
#include <algorithm>
std::vector<TESObjectREFR*> NearbyActors()
{
	// The game's own list of actors it runs in full detail, which is everyone near the player whatever
	// cell they stand in: the process manager at 0x0107C0A0, list at +0x80, each node { actor, next }
	// (layout from ButcherPeteFOSE's GameAPI.h). Outdoors the player's own cell is often not enough.
	std::vector<TESObjectREFR*> actors;
	PlayerCharacter* player = PlayerCharacter::GetSingleton();
	if (!player || !player->parentCell) return actors;
	struct Node { TESObjectREFR* actor; Node* next; };
	// Each interior has its own coordinates: a Sentry Bot still run in full detail in the launch platform
	// base read as 1500 away in the satellite tower, joined the fight there and crashed the game on its
	// turn, twice at the same turn (2026-11-25). Indoors the player's own cell only; outdoors no interior.
	auto interior = [](TESObjectCELL* cell) { return (*(UInt32*)((UInt8*)cell + 0x24) & 1) != 0; };
	bool inside = interior(player->parentCell);
	int guard = 0;
	for (Node* node = (Node*)(G(0x0107C0A0, 0x011E0E80) + 0x80); node && guard < 400 && !IsBadReadPtr(node, 8); node = node->next, ++guard)
	{
		TESObjectREFR* ref = node->actor;
		if (!ref || ref == player || IsBadReadPtr(ref, 0x60) || !ref->baseForm || !ref->parentCell || IsBadReadPtr(ref->parentCell, 0x28)) continue;
		if (inside ? ref->parentCell != player->parentCell : interior(ref->parentCell)) continue;
		if (ref->baseForm->typeID == kForm_NPC || ref->baseForm->typeID == kForm_Creature)
			actors.push_back(ref);
	}
	auto distance2 = [player](const TESObjectREFR* r) {
		float dx = r->posX - player->posX, dy = r->posY - player->posY, dz = r->posZ - player->posZ;
		return dx * dx + dy * dy + dz * dz;
	};
	std::sort(actors.begin(), actors.end(),
		[&](const TESObjectREFR* a, const TESObjectREFR* b) { return distance2(a) < distance2(b); });
	return actors;
}

// What an actor is doing right now (spike S6). BaseProcess virtual 248 (vtable +0x3E0) is
// GetAnimAction; the slot was counted in ButcherPeteFOSE's header and cross-checked against three
// offsets FLOW documents (0x400, 0x408, 0x450). The process pointer is at actor +0x60.
int AnimAction(TESObjectREFR* actor)
{
	void** process = *(void***)((UInt8*)actor + G(0x60, 0x68));
	if (!process) return -2;
	return ((SInt16 (__thiscall*)(void*))(*(void***)process)[G(0x3E0, 0x3E4) / 4])(process);
}

// "!actions N": for N seconds, log every change of animation action for the player and the three
// nearest actors. Called every frame from the camera hook.
static DWORD g_actionsUntil = 0;
static void ActionsFrame()
{
	if (!g_actionsUntil) return;
	if (GetTickCount() >= g_actionsUntil) { g_actionsUntil = 0; return; }
	static std::map<TESObjectREFR*, int> last;
	std::vector<TESObjectREFR*> actors = NearbyActors();
	if (actors.size() > 3) actors.resize(3);
	actors.push_back(PlayerCharacter::GetSingleton());
	for (TESObjectREFR* a : actors)
	{
		int action = AnimAction(a);
		auto it = last.find(a);
		if (it == last.end() || it->second != action)
			Log("  action %08lX: %d -> %d", a->refID, it == last.end() ? -9 : it->second, action);
		last[a] = action;
	}
}

// Tracking: once a second, how far each of the nearest actors moved and the player's health candidates.
static DWORD g_trackUntil = 0, g_trackNext = 0;
static std::map<TESObjectREFR*, std::vector<float>> g_trackLast;

static void TrackTick()
{
	if (!g_trackUntil || GetTickCount() < g_trackNext) return;
	g_trackNext += 1000;
	PlayerCharacter* player = PlayerCharacter::GetSingleton();
	std::string line;
	char buf[64];
	std::vector<TESObjectREFR*> actors = NearbyActors();
	for (size_t i = 0; i < actors.size() && i < 5; ++i)
	{
		TESObjectREFR* a = actors[i];
		std::vector<float>& last = g_trackLast[a];
		float moved = last.empty() ? 0 : sqrtf((a->posX - last[0]) * (a->posX - last[0]) + (a->posY - last[1]) * (a->posY - last[1]));
		last = { a->posX, a->posY };
		sprintf(buf, "%08lX moved %4.0f hp %4.0f  ", a->refID, moved, ActorValue(a, 16));
		line += buf;
	}
	// ActorValueOwner's 4th virtual (FOSE's Fn_03) returns the current value; 16 is Health.
	// Checked in game 2026-11-17: it fell as raiders hit the player.
	Log("  track: %s| player hp %.0f at (%.0f %.0f)", line.c_str(), ActorValue(player, 16), player->posX, player->posY);
	if (GetTickCount() >= g_trackUntil) g_trackUntil = 0;
}

// The player's look reads the mouse (or the pad's stick), then tests whether looking is switched off and throws
// the movement away if so: yes in the top-down view, where the mouse only points. The console's "DisableMouse"
// was to do this, but no script extender has that command: the mouse turned the character in both games
// (Nexus, 2026-12-21). Hooked at the test and not at the reading, which lStewieAl's Tweaks replaces.
#ifdef GAME_NV
static UInt32 g_lookDisabled = 0;
static bool __fastcall LookDisabledHook(void* player, void*, UInt32 flag)
{
	bool off = ((bool (__thiscall*)(void*, UInt32))g_lookDisabled)(player, flag);	// always asked: JIP LN runs its own cursor from it
	return off || g_iso;
}
#else
// In place of "test byte ptr [ebp+5DCh], 2"; the jump after it reads the zero flag, and nothing else may change.
static __declspec(naked) void LookDisabledHook()
{
	__asm
	{
		cmp byte ptr g_iso, 0
		jne off
		test byte ptr [ebp + 0x5DC], 2
		ret
	off:
		test esp, esp
		ret
	}
}
#endif

// Put in when the mode first starts and not as the plugin loads: JIP LN hooks New Vegas's call too, later than that.
static void InstallLookHook()
{
	static bool done = false;
	if (done) return;
	done = true;
#ifdef GAME_NV
	if (*(UInt8*)0x009459ED == 0xE8 && *(UInt32*)0x009459F2 == 0x85D0B60F)
	{
		g_lookDisabled = 0x009459F2 + *(SInt32*)0x009459EE;
		WriteRelCall(0x009459ED, (UInt32)LookDisabledHook);
		return;
	}
#else
	if (*(UInt32*)0x0077C285 == 0x05DC85F6 && *(UInt32*)0x0077C289 == 0x74020000)
	{
		WriteRelCall(0x0077C285, (UInt32)LookDisabledHook);
		SafeWrite16(0x0077C28A, 0x9090);
		return;
	}
#endif
	Log("look hook NOT installed: unexpected code at %08X", G(0x0077C285, 0x009459ED));
}

// Game-side switches isometric mode needs. Console lines, so call from the tick only.
static void IsoSetup()
{
	InstallLookHook();
	static const char* lines[] = {
		"DisableControl 4" PLAYER_ONLY,		// Attack: clicks are orders, the plugin presses Attack itself
		"DisableControl 12" PLAYER_ONLY,	// Jump: Space ends the turn (given back outside a fight, Tick)
#ifndef GAME_NV	// New Vegas will not open the Pip-Boy in third person with it off (seen 2026-12-18); the
		"DisableControl 13" PLAYER_ONLY,	// Toggle POV: first person makes no sense here
#endif					// camera goes back to third person by itself after a switch (CameraNodeUpdateHook)
		"DisableControl 6" PLAYER_ONLY,		// Aim: the right button opens the aimed-shot panel instead
		"DisableControl 16" PLAYER_ONLY,	// VATS: the turn-based fight and its aimed shots stand in for it
		"DisableControl 1" PLAYER_ONLY,		// Backward, Strafe Left, Strafe Right: S, A and D turn the player to a
		"DisableControl 2" PLAYER_ONLY,		// screen direction and walk forward instead (KeyWalk)
		"DisableControl 3" PLAYER_ONLY,
		"SetNumericGameSetting fAutoAimMaxDegrees 0",	// auto-aim bends shots toward the camera's idea of a target
		"SetNumericGameSetting fAutoAimMaxDistance 0",
		"SetNumericGameSetting fAutoAimScreenPercentage 0",
	};
	for (const char* line : lines) RunConsoleLine(line);
}

// ---- the mode: settings, switching on and off, per-cell setup -----------------------
struct IsoConfig
{
	bool enabled, classicLook;
	float yaw, pitch, distance, width, interiorDistance, interiorWidth, cutHeight;
	float zoomMin, zoomMax, zoomStep;
	int ambient[3];
	float fogNear, fogFar;
	int keyToggle, keyFirstPerson, keyLeft, keyRight, keyHighlight, keyZoomIn, keyZoomOut, keyMinimap;
};
static IsoConfig g_config;
static bool g_wantIso = false;		// what the player asked for (ini, then the toggle key)
static bool g_fpNavMode = false;	// true when switched into first person for tight-area navigation
static bool g_introRunning = false;	// opening quests CG00..CG03 still running
static bool g_lockKeys = false;
static bool g_attackBlocked = true;
static bool g_jumpBlocked = true;
static bool g_attackOnRelease = false;	// Attack is given back once the left button is up (the 1ST click would fire)
static bool g_firstOnRelease = false;	// first person is asked for once more when F is up
static bool g_forwardHeld = false;
// Every frame, at its end (Present): not in the camera hook, inside the scene's update, and not in the tick, which misses
// frames (four walks in the Super-Duper Mart with that mod: 6.1 s each, 7.7 from the tick, 2026-12-25).
// Animated Sprinting (Nexus fallout3/27716) lets go of W in every script tick that finds Forward down,
// and a walk stood still after five units (CheerfulOptimist, 2026-12-23). A tap counts at the next poll whatever is let
// go of before it. Always, without looking whether the key is up: reading the keyboard, asking for the window in front
// and pressing a key together made Microsoft's scanner call the dll Wacatac.B!ml (VirusTotal, 2026-12-23).
static void KeepForward()
{
	if (g_iso && g_forwardHeld && !MenuMode()) RunConsoleLine("TapKey 17");
}
static void* g_setupCell = nullptr;	// the cell the camera and light are currently set up for
// Interior lighting data we changed, with the original values. A cell has its own block (+0x44) and
// may also point at a shared lighting template (+0xD8, same layout at template +0x18); which of the two
// the renderer uses was not worked out, so both are changed and both are put back.
struct SavedLight { UInt8* data; UInt8 ambient[3]; UInt8 fogColour[3]; float fog[2]; };
static SavedLight g_savedLights[2];
static int g_numSavedLights = 0;

// A DirectInput scan code (FOSE's and the Mod Configuration Menu's key numbers; 256 and up are the mouse
// buttons) as the Windows key code GetAsyncKeyState takes. 0 = no key. Either Alt, Ctrl or Shift will do.
// shortcut: a US keyboard's key codes, so letters and punctuation follow the US layout, as [Keys] did up to
// 0.1.5. Asking Windows (MapVirtualKey) would follow the player's layout; left out since 0.1.6.1, when it was
// suspected in an antivirus false positive (it was not the cause).
static int VkFromScan(int scan)
{
	static const int mouse[] = { VK_LBUTTON, VK_RBUTTON, VK_MBUTTON, VK_XBUTTON1, VK_XBUTTON2 };
	if (scan >= 256) return scan < 261 ? mouse[scan - 256] : 0;
	static const struct { int first; const char* keys; } rows[] = { { 0x02, "1234567890" }, { 0x10, "QWERTYUIOP" }, { 0x1E, "ASDFGHJKL" }, { 0x2C, "ZXCVBNM" } };
	for (const auto& row : rows)
		if (scan >= row.first && scan < row.first + (int)strlen(row.keys)) return row.keys[scan - row.first];
	if (scan >= 0x3B && scan <= 0x44) return VK_F1 + scan - 0x3B;
	static const UInt8 other[][2] = {
		{ 0x47, VK_NUMPAD7 }, { 0x48, VK_NUMPAD8 }, { 0x49, VK_NUMPAD9 }, { 0x4B, VK_NUMPAD4 }, { 0x4C, VK_NUMPAD5 },
		{ 0x4D, VK_NUMPAD6 }, { 0x4F, VK_NUMPAD1 }, { 0x50, VK_NUMPAD2 }, { 0x51, VK_NUMPAD3 }, { 0x52, VK_NUMPAD0 },
		{ 0x53, VK_DECIMAL },
		{ 0x01, VK_ESCAPE }, { 0x0C, VK_OEM_MINUS }, { 0x0D, VK_OEM_PLUS }, { 0x0E, VK_BACK }, { 0x0F, VK_TAB },
		{ 0x1A, VK_OEM_4 }, { 0x1B, VK_OEM_6 }, { 0x1C, VK_RETURN }, { 0x1D, VK_CONTROL }, { 0x27, VK_OEM_1 },
		{ 0x28, VK_OEM_7 }, { 0x29, VK_OEM_3 }, { 0x2A, VK_SHIFT }, { 0x2B, VK_OEM_5 }, { 0x33, VK_OEM_COMMA },
		{ 0x34, VK_OEM_PERIOD }, { 0x35, VK_OEM_2 }, { 0x36, VK_SHIFT }, { 0x37, VK_MULTIPLY }, { 0x38, VK_MENU },
		{ 0x39, VK_SPACE }, { 0x3A, VK_CAPITAL }, { 0x45, VK_NUMLOCK }, { 0x46, VK_SCROLL }, { 0x4A, VK_SUBTRACT },
		{ 0x4E, VK_ADD }, { 0x56, VK_OEM_102 }, { 0x57, VK_F11 }, { 0x58, VK_F12 }, { 0x9C, VK_RETURN },
		{ 0x9D, VK_CONTROL }, { 0xB5, VK_DIVIDE }, { 0xB7, VK_SNAPSHOT }, { 0xB8, VK_MENU }, { 0xC5, VK_PAUSE },
		{ 0xC7, VK_HOME }, { 0xC8, VK_UP }, { 0xC9, VK_PRIOR }, { 0xCB, VK_LEFT }, { 0xCD, VK_RIGHT }, { 0xCF, VK_END },
		{ 0xD0, VK_DOWN }, { 0xD1, VK_NEXT }, { 0xD2, VK_INSERT }, { 0xD3, VK_DELETE }, { 0xDB, VK_LWIN },
		{ 0xDC, VK_RWIN }, { 0xDD, VK_APPS } };
	for (const auto& key : other)
		if (key[0] == scan) return key[1];
	return 0;
}

// reload: the ini changed while the game runs (WatchConfig). The camera's turn, F8's on/off and N's map stay
// as the player left them unless their own settings changed.
static void LoadConfig(bool reload = false)
{
	std::string path = g_gameDir + PLUGIN_DIR "isometric.ini";
	auto num = [&](const char* section, const char* key, float fallback) {
		char buf[32], def[32];
		sprintf(def, "%g", fallback);
		GetPrivateProfileStringA(section, key, def, buf, sizeof(buf), path.c_str());
		return (float)atof(buf);
	};
	// [Hotkeys] holds scan codes, as the Mod Configuration Menu writes them; an ini from before 0.1.6 has
	// [Keys] in Windows key codes instead.
	auto key = [&](const char* name, int vk) {
		int scan = (int)num("Hotkeys", name, -1);
		return scan >= 0 ? VkFromScan(scan) : (int)num("Keys", name, (float)vk);
	};
	IsoConfig before = g_config;
	g_config.enabled = num("General", "Enabled", 1) != 0;
	g_maxFps = (int)num("General", "MaxFPS", 60);
	if (g_maxFps != 0) g_maxFps = (std::max)(30, g_maxFps);
	g_config.yaw = num("Camera", "Yaw", 45);
	g_config.pitch = num("Camera", "Pitch", 30);
	char view[32];
	GetPrivateProfileStringA("Camera", "View", "Trimetric", view, sizeof(view), path.c_str());
	// The camera add-ons are small inis of their own next to this one: while one is there, its View wins,
	// the later one in this list over the earlier. The trimetric camera of 0.1.3 and 0.1.4 (the default since
	// 0.1.5), and since 0.1.5 the square isometric view of 0.1 to 0.1.4.
	for (const char* addOn : { "isometric_trimetric.ini", "isometric_square.ini" })
	{
		char found[32];
		GetPrivateProfileStringA("Camera", "View", view, found, sizeof(found), (g_gameDir + PLUGIN_DIR + addOn).c_str());
		strcpy_s(view, found);
	}
	if (_stricmp(view, "Trimetric") == 0)
	{
		// Fallout 1 and 2's own camera, from the 3ds Max setup their art was rendered with (Vault-Tec Labs,
		// "Generating images in 3ds Max"): orthographic, turned 30 degrees, tilted asin(cos 30 / 2) = 25.659.
		g_config.yaw = 30;
		g_config.pitch = asinf(0.8660254f / 2) * 180 / 3.14159265f;
	}
	g_config.distance = num("Camera", "Distance", 4000);
	g_config.width = num("Camera", "Width", 1600);
	g_config.interiorDistance = num("Camera", "InteriorDistance", 1500);
	g_config.interiorWidth = num("Camera", "InteriorWidth", 1500);
	g_config.cutHeight = num("Camera", "CutHeight", 160);
	g_config.zoomMin = (std::max)(0.4f, (std::min)(1.0f, num("Camera", "ZoomMin", 0.78f)));
	g_config.zoomMax = (std::max)(1.0f, (std::min)(2.5f, num("Camera", "ZoomMax", 1.45f)));
	if (g_config.zoomMax < g_config.zoomMin) g_config.zoomMax = g_config.zoomMin;
	g_config.zoomStep = (std::max)(0.02f, (std::min)(0.25f, num("Camera", "ZoomStep", 0.08f)));
	g_roofCut = g_config.cutHeight;
	g_config.ambient[0] = (int)num("Interior", "AmbientRed", 150);
	g_config.ambient[1] = (int)num("Interior", "AmbientGreen", 140);
	g_config.ambient[2] = (int)num("Interior", "AmbientBlue", 125);
	g_config.fogNear = num("Interior", "FogNear", 20000);
	g_config.fogFar = num("Interior", "FogFar", 60000);
	g_fadeIndoors = num("Camera", "FadeIndoors", 1) != 0;
	g_config.classicLook = num("Camera", "ClassicLook", 1) != 0;
	g_config.keyToggle = key("Toggle", VK_F8);
	g_config.keyFirstPerson = key("FirstPerson", 0x46);
	g_config.keyLeft = key("RotateLeft", VK_LEFT);
	g_config.keyRight = key("RotateRight", VK_RIGHT);
	g_config.keyHighlight = key("Highlight", VK_MENU);
	g_config.keyZoomIn = key("ZoomIn", VK_OEM_PLUS);
	g_config.keyZoomOut = key("ZoomOut", VK_OEM_MINUS);
	g_config.keyMinimap = key("Minimap", 'N');
	static bool mapShow;	// Show as last read
	bool show = num("Minimap", "Show", 1) != 0;
	if (!reload || show != mapShow) g_minimap = show;
	mapShow = show;
	g_minimapRange = (std::max)(500.0f, num("Minimap", "Range", 3000));
	g_questLog = num("Minimap", "QuestLog", 1) != 0;
	if (!reload || g_config.yaw != before.yaw || g_config.pitch != before.pitch)
	{
		g_isoYaw = g_config.yaw;
		g_isoPitch = g_config.pitch;
	}
	if (!reload) g_wantIso = g_config.enabled;	// Enabled is about loading a game
	g_floatText = num("Interface", "FloatText", 1) != 0;
	g_padOn = num("Controls", "Gamepad", 1) != 0;
	char mode[16];
	GetPrivateProfileStringA("Combat", "Mode", "Tactics", mode, sizeof(mode), path.c_str());
	g_wantAction = _stricmp(mode, "Action") == 0;
	g_wantTactics = _stricmp(mode, "Tactics") == 0;
	CombatLoadRules(path.c_str());
	Log("config: enabled %d, yaw %.0f pitch %.0f, outdoors %.0f/%.0f, indoors %.0f/%.0f cut %.0f, zoom %.2f..%.2f", g_config.enabled,
		g_config.yaw, g_config.pitch, g_config.distance, g_config.width, g_config.interiorDistance,
		g_config.interiorWidth, g_config.cutHeight, g_config.zoomMin, g_config.zoomMax);
}

// ---- the gamepad ------------------------------------------------------------------------------------
// One Xbox pad (XInput), through the game's own import of XInputGetState (xinput1_3's ordinal 2, slot
// 0x00D9B368; New Vegas 0x00FDF394), so the plugin imports no controller library of its own. The game itself is told there is no pad: it would walk and
// turn the player with it its own way. The pad then works the mode's own controls. The left stick walks (in a
// menu it moves the pointer). The right stick moves the pointer; in action mode it aims, the pointer on a ring
// round the player. The buttons press mouse buttons and keys (PadTick's table). With the mode off (first
// person) the left stick is W, A, S, D and the right one the mouse.
// shortcut: fixed bindings, default keys, the first pad only; an ini table when asked for.
struct PadState { DWORD packet; WORD buttons; BYTE lt, rt; SHORT lx, ly, rx, ry; };	// XINPUT_STATE
static DWORD (WINAPI* g_padGet)(DWORD, PadState*) = nullptr;	// the real XInputGetState

static DWORD WINAPI PadHidden(DWORD index, PadState* state)	// what the game is given
{
	if (!g_padOn) return ((DWORD (WINAPI*)(DWORD, PadState*))G(0x007F3746, 0x009F996E))(index, state);	// the game's own way, with whatever else hooks it
	// Except, in Fallout 3, when it asks on word that a controller came or went (0x006F3E75, in its notification handler
	// 0x006F3CC0): told "none" there, it stops the game to ask for the controller back (its flag +9, and a
	// "Turn off 360 Controller" box; plugging the pad in froze the mode, 2026-12-19). There: one at rest.
	if (_ReturnAddress() == (void*)G(0x006F3E7A, 0))	// New Vegas has no such call
	{
		memset(state, 0, sizeof *state);
		return ERROR_SUCCESS;
	}
	return ERROR_DEVICE_NOT_CONNECTED;
}

// The game's calls of XInputGetState (five; New Vegas four), each a call of its jump through the import slot. The calls
// are redirected, not the slot or that jump: Command Extender (a FOSE plugin many setups have) rewrites the
// jump to its own function, which went round a hook in the slot, and the game saw the pad (2026-12-19).
static void InstallPadHook()
{
	#ifdef GAME_NV
	static const UInt32 calls[] = { 0x00709FFB, 0x0070C525, 0x007D4399, 0x00A2304C };
#else
	static const UInt32 calls[] = { 0x00627691, 0x00629B2C, 0x0067F9EA, 0x006F3E75, 0x00BE9007 };
#endif
	const UInt32 jump = G(0x007F3746, 0x009F996E);
	UInt32 real = *(UInt32*)G(0x00D9B368, 0x00FDF394);
	bool asExpected = real < 0x00400000 || real >= 0x01200000;	// inside the exe: not bound, not an import
	for (UInt32 call : calls) asExpected = asExpected && *(UInt8*)call == 0xE8 && call + 5 + *(SInt32*)(call + 1) == jump;
	if (!asExpected) { Log("gamepad hook NOT installed: unexpected code at the XInputGetState calls"); return; }
	g_padGet = (DWORD (WINAPI*)(DWORD, PadState*))real;
	for (UInt32 call : calls) WriteRelCall(call, (UInt32)PadHidden);
}

static void PadSend(int what, bool down)	// what: a scan code; 0x1000 + a Windows key code (the mode's own keys); -1, -2 the left and right mouse buttons
{
	INPUT in = {};
	if (what < 0)
	{
		in.type = INPUT_MOUSE;
		in.mi.dwFlags = what == -1 ? (down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP) : (down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP);
	}
	else
	{
		in.type = INPUT_KEYBOARD;
		if (what & 0x1000) in.ki.wVk = (WORD)(what & 0xFFF);
		else { in.ki.wScan = (WORD)what; in.ki.dwFlags = KEYEVENTF_SCANCODE; }
		if (!down) in.ki.dwFlags |= KEYEVENTF_KEYUP;
	}
	SendInput(1, &in, sizeof in);
}

static void PadTick()
{
	static DWORD nextTry = 0, last = 0, sent = 0;
	static bool connected = false;
	static float carry[2];	// the pointer's fractions of a pixel
	DWORD now = GetTickCount();
	float seconds = (std::min)(0.1f, (now - last) / 1000.0f);
	last = now;
	PadState s = {};
	// Asking for a pad that is not there takes milliseconds: every two seconds is enough.
	bool have = g_padOn && g_padGet && GetForegroundWindow() == g_hwnd && (connected || now >= nextTry) && g_padGet(0, &s) == 0;
	if (!have && now >= nextTry) nextTry = now + 2000;
	if (have != connected && (have || GetForegroundWindow() == g_hwnd)) Log("pad: %s", have ? "connected" : "gone");
	connected = have;
	auto stick = [](SHORT x, SHORT y, float* out)	// a round dead zone, then 0..1
	{
		float fx = x / 32767.0f, fy = y / 32767.0f, size = hypotf(fx, fy);
		float scale = size < 0.24f ? 0 : (std::min)(1.0f, (size - 0.24f) / 0.7f) / size;
		out[0] = fx * scale;
		out[1] = fy * scale;
	};
	float left[2], right[2];
	stick(s.lx, s.ly, left);
	stick(s.rx, s.ry, right);
	bool menu = MenuMode(), play = g_iso && !menu;
	g_pad[0] = play ? left[0] : 0;
	g_pad[1] = play ? left[1] : 0;
	g_pad[2] = play ? right[0] : 0;
	g_pad[3] = play ? right[1] : 0;

	// Buttons, with the triggers and (in first person) the left stick's four ways as more bits.
	DWORD buttons = s.buttons | (s.lt > 60 ? 0x400 : 0) | (s.rt > 60 ? 0x800 : 0);
	if (!g_iso && !menu)
		buttons |= (left[1] > 0.4f ? 0x10000 : 0) | (left[1] < -0.4f ? 0x20000 : 0) | (left[0] < -0.4f ? 0x40000 : 0) | (left[0] > 0.4f ? 0x80000 : 0);
	g_padTrigger = (buttons & 0x800) != 0;
	const struct { DWORD button; int send; } map[] = {
		{ 0x1000, -1 },		// A: the left mouse button (action mode in play: use the nearest thing, below)
		{ 0x0800, -2 },		// right trigger: the right mouse button; action mode's fire
		{ 0x2000, 0x0F },	// B: Tab, the Pip-Boy, and out of most menus
		{ 0x4000, 0x13 },	// X: R, reload; held, the weapon away or out
		{ 0x8000, 0x39 },	// Y: Space, ends the turn
		{ 0x0010, 0x01 },	// Start: Esc
		{ 0x0040, 0x1D },	// left stick pressed: Ctrl, sneak
		{ 0x0080, 0x1000 | g_config.keyFirstPerson },	// right stick pressed: first person and back
		{ 0x0100, 0x1000 | g_config.keyLeft }, { 0x0200, 0x1000 | g_config.keyRight },	// shoulders: turn the camera (on a Pip-Boy page: the next one, below)
		{ 0x0001, 0x1000 | g_config.keyZoomIn }, { 0x0002, 0x1000 | g_config.keyZoomOut },	// pad up and down: zoom
		{ 0x0400, 0x1000 | g_config.keyHighlight },	// left trigger: show what can be used
		{ 0x10000, 0x11 }, { 0x20000, 0x1F }, { 0x40000, 0x1E }, { 0x80000, 0x20 },	// first person: W, S, A, D
	};
	bool useNearest = g_actionMode && play;
	for (const auto& m : map)
	{
		bool want = (buttons & m.button) != 0, is = (sent & m.button) != 0;
		if (want == is) continue;
		sent ^= m.button;
		if (m.send == -1 && useNearest && !is) g_padUse = true;	// its release goes out as a button up, which does nothing
		else if ((m.button & 0x300) && want && menu && HudPageStep(m.button == 0x200 ? 1 : -1)) {}	// (as is this one's)
		else PadSend(m.send, want);
	}
	if (!have) return;
	// In a menu the pad's up and down turn the mouse wheel: the list under the pointer scrolls.
	static DWORD wheelAt = 0;
	if (menu && (buttons & 3) && now - wheelAt > 120)
	{
		wheelAt = now;
		INPUT in = {};
		in.type = INPUT_MOUSE;
		in.mi.dwFlags = MOUSEEVENTF_WHEEL;
		in.mi.mouseData = (buttons & 1) ? WHEEL_DELTA : (DWORD)-WHEEL_DELTA;
		SendInput(1, &in, sizeof in);
	}

	// The pointer.
	POINT at;
	RECT client;
	if (!GetCursorPos(&at) || !GetClientRect(g_hwnd, &client)) return;
	float x = right[0], y = right[1];
	if (menu && x == 0 && y == 0) { x = left[0]; y = left[1]; }
	if (x == 0 && y == 0) return;
	float size = hypotf(x, y);
	auto mouse = [](int dx, int dy)
	{
		INPUT in = {};
		in.type = INPUT_MOUSE;
		in.mi.dwFlags = MOUSEEVENTF_MOVE;
		in.mi.dx = dx;
		in.mi.dy = dy;
		SendInput(1, &in, sizeof in);
	};
	if (!g_iso && !menu) mouse((int)(x * 900 * seconds), (int)(-y * 600 * seconds));	// first person: the stick is the mouse
	else if (g_actionMode && play)
	{
		// Action mode: the pointer stands the way the stick leans, nearer or farther with how far it leans.
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		float chest[3] = { player->posX, player->posY, player->posZ };
		POINT centre;
		if (!WorldToScreen(chest, &centre) || !ClientToScreen(g_hwnd, &centre)) return;
		float reach = (0.12f + 0.25f * size) * client.bottom / size;
		SetCursorPos(centre.x + (int)(x * reach), centre.y - (int)(y * reach));
	}
	else
	{
		// Elsewhere it moves like a mouse: slowly for a small lean, across the window in a second for a full one.
		// Most menus have the game's own pointer, which goes by the mouse's movement and not by where Windows has its
		// pointer: looting, trade, repair and the pause menu could not be used with the pad (2026-12-22).
		bool gamePointer = menu && !g_pointerMenu;
		// That one goes about four times as far for twice the movement, hence the root: the same speeds for the hand.
		float speed = (gamePointer ? 500.0f * sqrtf((0.25f + size) / size) : client.bottom * (0.25f + size)) * seconds;
		carry[0] += x * speed;
		carry[1] -= y * speed;
		int dx = (int)carry[0], dy = (int)carry[1];
		carry[0] -= dx;
		carry[1] -= dy;
		if ((dx || dy) && gamePointer) mouse(dx, dy);
		else if (dx || dy) SetCursorPos(at.x + dx, at.y + dy);
	}
}

static void NudgeZoom(float notches)
{
	g_zoomTarget = StepZoom(g_zoomTarget, g_config.zoomStep, notches, g_config.zoomMin, g_config.zoomMax);
	Log("camera: zoom %.2fx (target width %.0f)", g_zoomTarget, g_isoBaseWidth * g_zoomTarget);
}

void IsoToggleFirstPerson(bool fromButton)
{
	if (g_wantIso)
	{
		g_wantIso = false;
		g_fpNavMode = true;
		Log("mode: switched to first-person navigation (%s)", fromButton ? "HUD button" : "hotkey");
	}
	else
	{
		g_wantIso = true;
		g_fpNavMode = false;
		Log("mode: returning to isometric (%s)", fromButton ? "HUD button" : "hotkey");
	}
}

bool IsoFirstPersonHint()
{
	return !g_iso && g_fpNavMode && !g_introRunning;
}

bool HighlightKeyHeld()
{
	return GetForegroundWindow() == g_hwnd && (GetAsyncKeyState(g_config.keyHighlight) & 0x8000) != 0;
}

static void RestoreCellLight()
{
	for (int i = 0; i < g_numSavedLights; ++i)
	{
		SavedLight& l = g_savedLights[i];
		memcpy(l.data, l.ambient, 3);
		memcpy(l.data + 8, l.fogColour, 3);
		*(float*)(l.data + 12) = l.fog[0];
		*(float*)(l.data + 16) = l.fog[1];
	}
	g_numSavedLights = 0;
}

static void BrightenLight(UInt8* data)
{
	SavedLight& l = g_savedLights[g_numSavedLights++];
	l.data = data;
	memcpy(l.ambient, data, 3);
	memcpy(l.fogColour, data + 8, 3);
	l.fog[0] = *(float*)(data + 12);
	l.fog[1] = *(float*)(data + 16);
	Log("mode:   light was ambient %d %d %d, fog %.0f to %.0f", data[0], data[1], data[2], l.fog[0], l.fog[1]);
	for (int i = 0; i < 3; ++i) data[i] = (UInt8)g_config.ambient[i];
	memset(data + 8, 0, 3);	// fog colour is also what shows outside the rooms: black, as in Fallout 1 and 2
	*(float*)(data + 12) = g_config.fogNear;
	*(float*)(data + 16) = g_config.fogFar;
}

// Classic wasteland colour grading (IsoLookIMAD, local id 0x807 in Isometric.esp): desaturated cool-grey
// look outdoors, removing Fallout 3's green-yellow tint while keeping interiors and menus untouched.
static UInt32 g_lookImad = 0;
static bool g_lookOn = false;
static UInt32 FindLookImad()
{
	if (g_lookImad) return g_lookImad;
	for (UInt32 index = 1; index < 0xFF; ++index)
	{
		TESForm* sh = LookupFormByID((index << 24) | 0x800);
		TESForm* im = LookupFormByID((index << 24) | 0x807);
		if (sh && sh->typeID == kForm_EffectShader && im && im->typeID == kForm_ImageSpaceModifier)
		{
			g_lookImad = (index << 24) | 0x807;
			Log("mode: classic look IMAD found (%08X)", g_lookImad);
			return g_lookImad;
		}
	}
	return 0;
}
// IsoPluginRunning (GLOB, local id 0x808 in Isometric.esp) is set every frame: the ESP's IsoCheckQuest clears
// it every 8 seconds and warns the player when it stays clear, as when the game was started without FOSE.
static void MarkRunning()
{
	static TESForm* glob = nullptr;
	static DWORD searched = 0;
	if (!glob)
	{
		if (GetTickCount() - searched < 2000) return;	// the ESP is not active: look again now and then
		searched = GetTickCount();
		for (UInt32 index = 1; index < 0xFF && !glob; ++index)
		{
			TESForm* sh = LookupFormByID((index << 24) | 0x800);
			TESForm* g = LookupFormByID((index << 24) | 0x808);
			if (sh && sh->typeID == kForm_EffectShader && g && g->typeID == kForm_Global) glob = g;
		}
		if (!glob) return;
		Log("mode: IsoPluginRunning found (%08X)", glob->refID);
	}
	static_cast<TESGlobal*>(glob)->data = 1;
}
static void ApplyLook(bool on)
{
	UInt32 id = on ? FindLookImad() : g_lookImad;
	if (!id || on == g_lookOn) return;
	char line[32];
	// Always remove first: Fallout 3 keeps active IMADs across door/coc loading screens, so a second
	// "imod" without "rimod" would stack the effect (2x, 3x...) on every cell transition.
	sprintf(line, "rimod %08X", id);
	RunConsoleLine(line);
	if (on)
	{
		sprintf(line, "imod %08X", id);
		RunConsoleLine(line);
	}
	g_lookOn = on;
	Log("mode: classic look %s", on ? "on" : "off");
}

// Camera and light for the cell the player is in: indoors gets the ceiling cut, the close camera and
// brighter ambient light with the fog pushed away; outdoors gets the wide view and classic colour grading.
// Cell layout (ButcherPeteFOSE): flags +0x24, bit 0 = interior; lighting data pointer +0x44.
// Returns whether the cell counts as an interior.
static bool ApplyCellSettings(UInt8* cell)
{
	RestoreCellLight();
	UInt8* light = *(UInt8**)(cell + G(0x44, 0x48));
	bool interior = (*(UInt32*)(cell + 0x24) & 1) && light;
	if (interior)
	{
		BrightenLight(light);
		if (UInt8* lightTemplate = *(UInt8**)(cell + 0xD8)) BrightenLight(lightTemplate + 0x18);
	}
	g_isoDistance = interior ? g_config.interiorDistance : g_config.distance;
	g_isoBaseWidth = interior ? g_config.interiorWidth : g_config.width;
	g_isoOrthoWidth = g_isoBaseWidth * g_zoomFactor;
	g_isoCutHeight = interior ? g_config.cutHeight : 0;
	ApplyLook(g_config.classicLook && !interior);
	return interior;
}

// The Mod Configuration Menu (FO3MCM, Nexus Mods, Fallout 3, mod 27695) writes isometric.ini while the game
// runs, and so can anyone with a text editor: read it again when it changes, and redo the current cell's setup.
static void WatchConfig()
{
	static DWORD checkedAt = 0;
	static FILETIME written = {};
	if (GetTickCount() - checkedAt < 1000) return;
	checkedAt = GetTickCount();
	WIN32_FILE_ATTRIBUTE_DATA info;
	if (!GetFileAttributesExA((g_gameDir + PLUGIN_DIR "isometric.ini").c_str(), GetFileExInfoStandard, &info)) return;
	bool first = !written.dwLowDateTime && !written.dwHighDateTime;
	if (CompareFileTime(&info.ftLastWriteTime, &written) == 0) return;
	written = info.ftLastWriteTime;
	if (first) return;
	Log("config: isometric.ini changed, reading it again");
	LoadConfig(true);
	g_zoomTarget = (std::max)(g_config.zoomMin, (std::min)(g_config.zoomMax, g_zoomTarget));
	if (g_iso && g_setupCell) ApplyCellSettings((UInt8*)g_setupCell);
}

// New Vegas lights its houses with fake bounce light: glowing cards along the walls under the ceiling
// (UshomIntLight01) and light rays at the windows (IndFXLightRays...). With the ceiling cut they showed as glowing
// lines along every wall top (Goodsprings, 2026-12-18), so indoors they are left out while the mode is on. Put back
// by form id: a node is cleared only while its reference still has it (the cell's references go with the cell).
// Window walls carry their light ray as one more shape (NVCraftsmanRmCorInWindowR01B:10, Doc Mitchell's house): the
// one without flag 0x400000, which lit shapes get once drawn, so it is judged only after a sibling shape has it.
struct LightCard { UInt32 id; UInt8* root; UInt8* hidden; };
static std::vector<LightCard> g_lightCards;
static void LightCards(TESObjectCELL* hideIn)
{
#ifdef GAME_NV
	if (!hideIn)
	{
		for (const auto& [id, root, hidden] : g_lightCards)
			if (TESObjectREFR* ref = (TESObjectREFR*)LookupFormByID(id); ref && SceneNode(ref) == root) *(UInt32*)(hidden + 0x30) &= ~1u;
		g_lightCards.clear();
		return;
	}
	static DWORD scanned = 0;	// the cell's things get their scene nodes over a few frames after it loads
	if (GetTickCount() - scanned < 1000) return;
	scanned = GetTickCount();
	for (auto it = hideIn->objectList.Begin(); !it.End(); ++it)
	{
		UInt8* node = it.Get() ? SceneNode(it.Get()) : nullptr;
		const char* name = node && !IsBadReadPtr(node, 0x34) ? *(const char**)(node + 8) : nullptr;
		if (!name || IsBadStringPtrA(name, 64) || (*(UInt32*)(node + 0x30) & 1)) continue;
		if (strstr(name, "Window"))
		{
			UInt8** kids = *(UInt8***)(node + 0xA0);
			UInt16 count = *(UInt16*)(node + 0xA6);
			if (!kids || count > 64 || IsBadReadPtr(kids, count * 4)) continue;
			auto shape = [&](UInt16 i) { return kids[i] && !IsBadReadPtr(kids[i], 0x34) && (*(UInt32*)kids[i] == 0x0109CD44 || *(UInt32*)kids[i] == 0x0109D454); };
			bool drawn = false;
			for (UInt16 i = 0; i < count; ++i) drawn |= shape(i) && (*(UInt32*)(kids[i] + 0x30) & 0x400000);
			for (UInt16 i = 0; drawn && i < count; ++i)
				if (shape(i) && !(*(UInt32*)(kids[i] + 0x30) & 0x400001))
				{
					*(UInt32*)(kids[i] + 0x30) |= 1;
					g_lightCards.push_back({ it.Get()->refID, node, kids[i] });
					Log("mode: light card %08X %s:%d left out", it.Get()->refID, name, i);
				}
			continue;
		}
		if (!strstr(name, "IntLight") && !strstr(name, "FXLightRays")) continue;
		*(UInt32*)(node + 0x30) |= 1;
		g_lightCards.push_back({ it.Get()->refID, node, node });
		Log("mode: light card %08X %s left out", it.Get()->refID, name);
	}
#endif
}

static void SetupForCell(PlayerCharacter* player)
{
	UInt8* cell = (UInt8*)player->parentCell;
	if (cell != g_setupCell) LightCards(nullptr);
	if (cell && (*(UInt32*)(cell + 0x24) & 1)) LightCards(player->parentCell);
	if (cell == g_setupCell) return;
	static bool wasInterior = false;
	bool border = g_setupCell && !wasInterior && !(*(UInt32*)(cell + 0x24) & 1);
	g_setupCell = cell;
	ExploreReset();
	MinimapReset();
	if (border) return;	// walked over a cell border outdoors: same view and zoom, and a walk in progress goes on
	CombatLeftCell();	// into or out of an interior with no loading screen (moveto, some doors): the fight stays behind
	ClearGoal();
	bool interior = wasInterior = ApplyCellSettings(cell);
	Log("mode: set up for an %s cell; player at (%.0f %.0f %.0f)", interior ? "interior" : "exterior",
		player->posX, player->posY, player->posZ);
	Log("mode:   cell %08X", ((TESForm*)player->parentCell)->refID);
}

static void IsoSetup();

// The game's own frustum (perspective), kept so the picture can be put back when the mode goes off:
// the engine does not rewrite it every frame.
static UInt8 g_savedFrustum[0x1C];
static bool g_haveSavedFrustum = false;

static void IsoOn(PlayerCharacter* player)
{
	if (UInt8* camera = WorldCamera())
	{
		memcpy(g_savedFrustum, camera + 0xDC, sizeof(g_savedFrustum));
		g_haveSavedFrustum = true;
	}
	g_iso = true;
	g_fpNavMode = false;
	g_setupCell = nullptr;
	IsoSetup();
	g_attackBlocked = g_jumpBlocked = true;
	g_lockKeys = false;
	// The engine's own first/third-person switch (found with "!watchplayer 5A8": it writes the
	// wanted-state byte at +0x5AA; the camera update then sets bThirdPerson). 0 = third person.
	((bool (__thiscall*)(PlayerCharacter*, char))G(0x00775430, 0x00950110))(player, 0);
	Log("mode: on");
}

// The terrain LOD (scene root > "LODRoot" > "LandLOD") left out of the drawing while the mode is on. Its coarse
// slopes lie under the real ground, except in a steep canyon: in The Pitt's they stood between the camera and
// the player as striped walls (2026-11-25). An isometric view never reaches past the loaded cells, where it is
// needed. Only a flag the mode set itself is cleared again (flag bit 0 of the node, as "!occ" uses it).
static UInt8* ChildNamed(UInt8* node, const char* name)
{
	if (!node || IsBadReadPtr(node, 0xA8)) return nullptr;
	UInt8** children = *(UInt8***)(node + 0xA0);
	for (UInt16 i = 0, n = *(UInt16*)(node + 0xA6); children && i < n; ++i)
	{
		const char* own = children[i] && !IsBadReadPtr(children[i], 0x10) ? *(const char**)(children[i] + 8) : nullptr;
		if (own && !IsBadStringPtrA(own, 64) && !strcmp(own, name)) return children[i];
	}
	return nullptr;
}
static void HideLandLod(bool hide)
{
	static UInt8* hidden = nullptr;
	if (!hide)
	{
		if (hidden && !IsBadReadPtr(hidden, 0x34)) *(UInt32*)(hidden + 0x30) &= ~1u;
		hidden = nullptr;
		return;
	}
	UInt8* lod = ChildNamed(ChildNamed(*(UInt8**)G(0x0116EFB8, 0x011F91C8), "LODRoot"), "LandLOD");
	if (!lod || (*(UInt32*)(lod + 0x30) & 1)) return;	// gone, or already left out (by the mode, or by the game)
	*(UInt32*)(lod + 0x30) |= 1;
	if (lod != hidden) Log("mode: terrain LOD left out of the drawing");
	hidden = lod;
}

// shortcut: combat styles on enemies stay changed until the game restarts or cells reload.
static void IsoOff(PlayerCharacter* player)
{
	CombatStop();
	OutlineOffNow();
	ApplyLook(false);
	RestoreCellLight();
	float none[3] = {};
	OccludersUpdate(nullptr, none, false);	// draw everything again
	HideLandLod(false);
	LightCards(nullptr);
	RoofCut(false);
	g_wantForward = false;
	g_actionStance = g_actionFire = false;
	if (g_forwardHeld)
	{
		g_forwardHeld = false;
		RunConsoleLine("ReleaseKey 17");
	}
	g_iso = false;
	UInt8* hud = *(UInt8**)G(0x010762B4, 0x011D96C0);
	Tile* crosshair = hud ? *(Tile**)(hud + 0x12C) : nullptr;
	if (crosshair) CALL_MEMBER_FN(crosshair, SetFloatValue)(0xFA3, 1.0f, true);
	if (player) ((bool (__thiscall*)(PlayerCharacter*, char))G(0x00775430, 0x00950110))(player, 1);	// 1 = first person
	if (UInt8* camera = WorldCamera())
		if (g_haveSavedFrustum) memcpy(camera + 0xDC, g_savedFrustum, sizeof(g_savedFrustum));
	g_setupCell = nullptr;
	g_isoCutHeight = 0;
	g_isoBaseWidth = 0;
	g_isoOrthoWidth = 0;
	ClearGoal();
	ExploreReset();
	MinimapReset();
	HudText(0, "");
	HudText(1, "");
	for (const char* line : {
		"EnableControl 1", "EnableControl 2", "EnableControl 3",
		"EnableControl 6", "EnableControl 12", "EnableControl 13", "EnableControl 16",
		"SetNumericGameSetting fAutoAimMaxDegrees 20",
		"SetNumericGameSetting fAutoAimMaxDistance 2000",
		"SetNumericGameSetting fAutoAimScreenPercentage -0.6",
	})
		RunConsoleLine(line);
	// The bar's 1ST button switches on the press: in first person the same press, still held, was an attack
	// and shot at whatever was in front (2026-12-19 footage). Attack comes back when the button is up.
	g_attackOnRelease = true;
	g_firstOnRelease = true;
	g_attackBlocked = false;
	g_lockKeys = false;
	Log("mode: off (first person)");
}

// Shadows fade out from fShadowLODStartFade units off the camera (the game's shadow slider: 460 in the
// user's prefs, held to at most fShadowLODMaxStartFade, 1000). The camera stands 1500 off indoors and
// 4000 outdoors, so no shadow was ever drawn (user, 2026-12-16). While the mode is on both are pushed past
// the camera's distance; put back when it goes off.
static void ShadowFade(bool iso)
{
	static Setting* start = nullptr, *most = nullptr;
	static float startWas = 0, mostWas = 0;
	static bool saved = false;
	if ((!start && !GetIniSetting("fShadowLODStartFade:Display", &start)) || (!most && !GetIniSetting("fShadowLODMaxStartFade:Display", &most))) return;
	if (iso)
	{
		if (!saved) { startWas = start->data.f; mostWas = most->data.f; saved = true; Log("shadows: fade from %.0f (most %.0f) while the mode is on", g_isoDistance + 1500, mostWas); }
		float want = g_isoDistance + 1500;
		most->data.f = (std::max)(want, mostWas);
		start->data.f = (std::max)(want, startWas);
	}
	else if (saved)
	{
		start->data.f = startWas;
		most->data.f = mostWas;
		saved = false;
	}
}

// Bone LOD goes by the distance from the camera too (0x007348D0, every high-process actor each frame):
// distance * 12 / (iBoneLODDistMult * fLODFadeOutMultActors), and at 8 no bone is updated any more. With
// the camera 4000 back that came at 4000 (the user's fLODFadeOutMultActors 6): people on the upper part of
// the screen slid along frozen, more of them zoomed out (user, 2026-12-17). While the mode is on the
// multiplier (the Setting at 0x00F5E38C, read only at 0x007349A3) is 100 times the game's.
static void BoneLod(bool iso)
{
	static SInt32 was = 0;
	SInt32* mult = (SInt32*)G(0x00F5E38C, 0x011CCF8C);
	if (iso && !was) { was = *mult; *mult = was * 100; Log("actors: bone LOD multiplier %ld while the mode is on (was %ld)", *mult, was); }
	else if (!iso && was) { *mult = was; was = 0; }
}

// The game fades people, items and small objects out by their distance from the camera, at 1000 * the multiplier
// of their kind (its settings' sliders), and back in only once well inside it. With the camera 4000 back and the
// actors' at 6 that was out past 5100 and in again under 3900: when a fight's view swung to a far enemy the
// player faded out and stayed out (Mall, 2026-12-25). While the mode is on each is at least the sliders' top.
static void DistanceFade(bool iso)
{
	static float was[3] = {};
	float* mult = (float*)G(0x01067AF8, 0x011AD7BC);	// objects, items, actors (BSFadeNode's table by kind, from 1)
	for (int i = 0; i < 3; ++i)
	{
		if (iso && mult[i] < 15) { Log("fade: distance multiplier %d is 15 while the mode is on (was %.1f)", i + 1, mult[i]); was[i] = mult[i]; mult[i] = 15; }
		else if (!iso && was[i]) { mult[i] = was[i]; was[i] = 0; }
	}
}

// Timer tick: the toggle key, first-person nav key, switching on after a load, per-cell setup, camera rotation & zoom.
static void ModeTick()
{
	PlayerCharacter* player = PlayerCharacter::GetSingleton();
	bool inGame = player && player->parentCell && !MenuVisible(kMenuType_Start) && !MenuVisible(kMenuType_Loading);
	bool focused = GetForegroundWindow() == g_hwnd;
	static bool toggleWas = false, fpWas = false, leftWas = false, rightWas = false, zinWas = false, zoutWas = false, mapWas = false;
	bool toggle = focused && (GetAsyncKeyState(g_config.keyToggle) & 0x8000);
	bool fp = focused && (GetAsyncKeyState(g_config.keyFirstPerson) & 0x8000);
	bool left = focused && (GetAsyncKeyState(g_config.keyLeft) & 0x8000);
	bool right = focused && (GetAsyncKeyState(g_config.keyRight) & 0x8000);
	bool zin = focused && ((GetAsyncKeyState(g_config.keyZoomIn) & 0x8000) || (GetAsyncKeyState(VK_ADD) & 0x8000));
	bool zout = focused && ((GetAsyncKeyState(g_config.keyZoomOut) & 0x8000) || (GetAsyncKeyState(VK_SUBTRACT) & 0x8000));
	bool map = focused && (GetAsyncKeyState(g_config.keyMinimap) & 0x8000);
	if (toggle && !toggleWas && inGame && g_introRunning)
	{
		// The mode waits for the opening to end. The key did nothing one could see there, and each press quietly
		// turned "on" into "off" for afterwards (DrNewb, Nexus, 2026-12-20: "f8 does nothing").
		g_wantIso = true;
		Log("mode: the toggle key during the opening");
		((bool (__cdecl*)(const char*, UInt32, const char*, const char*, float, bool))G(0x0061B850, 0x007052F0))(
			GN("Fallout 3 Isometric Mod", "Fallout New Vegas Isometric Mod") ": the view comes on by itself when the opening is over.", 0, nullptr, nullptr, 5, false);
	}
	else if (toggle && !toggleWas) { g_wantIso = !g_wantIso; g_fpNavMode = false; }
	if (inGame && !g_introRunning && !MenuMode() && fp && !fpWas) IsoToggleFirstPerson(false);
	if (g_iso && !MenuMode())
	{
		// shortcut: the view snaps a quarter turn; ease it when the look is worked on.
		// Left turns the view the other way round since 0.1.6: Left turning it clockwise felt backwards
		// (CheerfulOptimist, Nexus, 2026-12-17).
		if (left && !leftWas) g_isoYaw += 90;
		if (right && !rightWas) g_isoYaw -= 90;
		if (zin && !zinWas) NudgeZoom(1.0f);
		if (zout && !zoutWas) NudgeZoom(-1.0f);
		if (map && !mapWas) MinimapToggle();
	}
	toggleWas = toggle; fpWas = fp; leftWas = left; rightWas = right; zinWas = zin; zoutWas = zout; mapWas = map;

	// The game's opening (birth, Baby Steps, Growing Up Fast, Future Imperfect: quests CG00 to CG03) is
	// staged for first person; the mode waits until the last of them is over (the escape, CG04, plays
	// isometric). Checked twice a second.
	static DWORD introChecked = 0;
	if (inGame && GetTickCount() - introChecked > 500)
	{
		introChecked = GetTickCount();
		bool now = false;
		// New Vegas: VCG01, Doc Mitchell's house; it stops itself at the door (stage 200). VCG00 is an unused
		// older opening that VCG01 stops at once; VCG02, Sunny Smiles's tutorial outside, plays isometric.
		// Tale of Two Wastelands has both openings: Fallout 3's CG00 to CG03 as well (two kept FalloutNV.esm's own
		// numbers, the leftover copies New Vegas still carries; two are in TTW's Fallout3.esm).
#ifdef GAME_NV
		std::vector<UInt32> quests = { 0x00104C1Cu };
		if (UInt32 fo3 = Fo3Index(); fo3 != 0xFF) quests.insert(quests.end(), { 0x0001F388u, fo3 << 24 | 0x014E83u, 0x00014E84u, fo3 << 24 | 0x014E85u });
#else
		std::vector<UInt32> quests = { 0x0001F388u, 0x00014E83u, 0x00014E84u, 0x00014E85u };
#endif
		for (UInt32 quest : quests)
			if (TESForm* form = LookupFormByID(quest)) now = now || Condition("GetQuestRunning", player, form) != 0;
		if (now != g_introRunning) Log("mode: the game's opening %s", now ? "is running: the mode waits" : "is over");
		g_introRunning = now;
	}
	bool want = g_wantIso && !g_introRunning;
	if (inGame && want && !g_iso) IsoOn(player);
	if (g_iso && !want) IsoOff(player);
	if (g_iso && inGame) SetupForCell(player);
	ShadowFade(g_iso);
	BoneLod(g_iso);
	DistanceFade(g_iso);
}

// ---- "!" debug commands in the autoexec file ---------------------------------
static DWORD g_watchStopAt = 0;
static DWORD g_npcLogUntil = 0;

static void NpcLogTick()
{
	static DWORD next = 0;
	DWORD now = GetTickCount();
	if (!g_npcLogUntil || now < next) return;
	next = now + 1000;
	if (now > g_npcLogUntil) g_npcLogUntil = 0;
	for (TESObjectREFR* a : NearbyActors())
	{
		float p[3] = { a->posX, a->posY, a->posZ + 60 };
		POINT at;
		if (WorldToScreen(p, &at)) Log("  npc '%s' at screen %ld %ld", RefName(a), at.x, at.y);
	}
}

static void DebugCommand(const char* command)
{
	int seconds = 0;
	float zoomArg = 1.0f;
	UInt32 offset = 0, length = 0;
	UInt8* camera = WorldCamera();
	PlayerCharacter* player = PlayerCharacter::GetSingleton();
	if (!strcmp(command, "renderer"))
		InstallRendererHook(false);
	else if (!strcmp(command, "combat off") || !strcmp(command, "combat on"))
		g_combatEnabled = command[8] == 'n';	// probes that script the actors by hand switch the turn system off
	else if (!strncmp(command, "tac ", 4))
		TacDebug(command + 4);
	else if (!strcmp(command, "look on") || !strcmp(command, "look off"))
		ApplyLook(command[5] == 'o' && command[6] == 'n');
	else if (sscanf(command, "iso %f %f %f %f %f", &g_isoYaw, &g_isoPitch, &g_isoDistance, &g_isoOrthoWidth, &g_isoCutHeight) >= 3)
	{
		// Test override of the ini's numbers; they hold until the player changes cell.
		g_wantIso = true;
		g_fpNavMode = false;
		if (player && !g_iso) IsoOn(player);
		sscanf(command, "iso %f %f %f %f %f", &g_isoYaw, &g_isoPitch, &g_isoDistance, &g_isoOrthoWidth, &g_isoCutHeight);
		if (g_isoOrthoWidth > 0) { g_isoBaseWidth = g_isoOrthoWidth; g_zoomFactor = g_zoomTarget = 1.0f; }
		if (player) g_setupCell = player->parentCell;
		if (player)
			Log("  iso on: yaw %.0f pitch %.0f distance %.0f; player at (%.0f %.0f %.0f) third person %d",
				g_isoYaw, g_isoPitch, g_isoDistance, player->posX, player->posY, player->posZ, player->bThirdPerson);
	}
	else if (!strcmp(command, "iso off"))
	{
		g_wantIso = false;
		g_fpNavMode = false;
	}
	else if (sscanf(command, "zoom %f", &zoomArg) == 1)
	{
		g_zoomTarget = ClampZoom(zoomArg, g_config.zoomMin, g_config.zoomMax);
		Log("camera: !zoom %.2fx (target width %.0f)", g_zoomTarget, g_isoBaseWidth * g_zoomTarget);
	}
	else if (sscanf(command, "shake %lx", &offset) == 1)	// in ms, hexadecimal
		g_shakeUntil = GetTickCount() + offset;
	else if (!strcmp(command, "fp"))
		IsoToggleFirstPerson(true);
	else if (sscanf(command, "where %lx", &offset) == 1)
	{
		// Where any reference is, by id (for tests that check whether something was moved).
		TESObjectREFR* ref = (TESObjectREFR*)LookupFormByID(offset);
		POINT at = { -1, -1 };
		float p[3] = { ref ? ref->posX : 0, ref ? ref->posY : 0, ref ? ref->posZ + 20 : 0 };
		if (ref) WorldToScreen(p, &at);
		if (ref) Log("  where %08lX '%s': (%.1f %.1f %.1f) at screen %ld %ld, flags %08lX", offset, RefName(ref), ref->posX, ref->posY, ref->posZ, at.x, at.y, ref->flags);
		else Log("  where %08lX: no such reference", offset);
	}
	else if (sscanf(command, "use %lx", &offset) == 1)
	{
		// Use a thing by id, as a click on it would. (The console's "prid" then "activate player" pair is
		// not reliable in scripts: other console lines run between the two and the selection can change.)
		if (TESObjectREFR* ref = (TESObjectREFR*)LookupFormByID(offset)) ExploreUse(ref);
	}
	else if (!strcmp(command, "census") && player && player->parentCell)
	{
		// How much the mode can see around the player: usable things (all cells looked in) and actors.
		int here = 0, elsewhere = 0, actorsHere = 0, actorsElsewhere = 0;
		for (TESObjectREFR* thing : ExploreUsable()) (thing->parentCell == player->parentCell ? here : elsewhere)++;
		for (TESObjectREFR* a : NearbyActors()) (a->parentCell == player->parentCell ? actorsHere : actorsElsewhere)++;
		Log("  census: usable things %d in the player's cell, %d in the cells around; actors %d and %d", here, elsewhere, actorsHere, actorsElsewhere);
	}
	else if (!strcmp(command, "things") && player)
	{
		// Debug: every usable thing the mode sees, with its kind and place (doors and terminals to steer a test by).
		for (TESObjectREFR* thing : ExploreUsable())
			Log("  thing %08lX %s type %02X at (%.0f %.0f %.0f)%s", thing->refID, ExploreLabel(thing).c_str(), thing->baseForm->typeID, thing->posX, thing->posY, thing->posZ,
				thing->extraDataList.GetByType(kExtraData_Teleport) ? " (leads elsewhere)" : "");
	}
	else if (!strncmp(command, "tiles ", 6))
	{
		char* name;
		UInt32 type = strtoul(command + 6, &name, 16);
		MenuDumpTile(type, *name ? name + 1 : name);
	}
	else if (!strcmp(command, "hudtree"))
		HudDumpTree();
	else if (!strcmp(command, "cursor"))	// where the game holds its own pointer: the drawn node (menu units from the middle) and the tested point (pixels)
	{
		UInt8* manager = *(UInt8**)G(0x01075B24, 0x011D8A80);
		UInt8* tile = manager ? *(UInt8**)(manager + 0x28) : nullptr;
		UInt8* node = tile ? *(UInt8**)(tile + 0x2C) : nullptr;
		Tile* over = manager ? *(Tile**)(manager + 0xCC) : nullptr;
		if (over) Log("  cursor: over %s", over->name.m_data);
		if (node) Log("  cursor: node (%.1f %.1f %.1f), manager units (%.1f %.1f), tested pixel (%.1f %.1f) of %d x %d", *(float*)(node + 0x58), *(float*)(node + 0x5C), *(float*)(node + 0x60),
			*(float*)(manager + 0x2C), *(float*)(manager + 0x34), *(float*)(manager + 0x38), *(float*)(manager + 0x40), *(int*)G(0x00F4CC4C, 0x0118947C), *(int*)G(0x00F4CC50, 0x01189480));
	}
	else if (!strcmp(command, "borderless"))
	{
		// Tests only: the game windowed at the screen's size without its frame. New Vegas's exclusive full
		// screen never came back from a device lost to a focus change (its loop waits for it, 2026-12-18).
		LONG style = GetWindowLongA(g_hwnd, GWL_STYLE);
		SetWindowLongA(g_hwnd, GWL_STYLE, (style & ~WS_OVERLAPPEDWINDOW) | WS_POPUP);
		SetWindowPos(g_hwnd, HWND_TOP, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), SWP_FRAMECHANGED | SWP_SHOWWINDOW);
		Log("  borderless: %d x %d", GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
	}
	else if (!strcmp(command, "menumusicoff"))
	{
		// Tests only: a save loaded by a console line at the main menu keeps New Vegas's title music playing (the
		// user heard it, 2026-12-18); the start menu stops it only when it loads a game itself. As its
		// destructor (0x007CB5B0) does: FalloutAudio::SetMainMenuMusic(false), FadeOutMedia(2000 ms, 0).
#ifdef GAME_NV
		((void (__cdecl*)(bool))0x00761460)(false);
		((void (__cdecl*)(int, int))0x00830680)(2000, 0);
		Log("  menumusicoff: title music faded out");
#endif
	}
	else if (!strcmp(command, "keepactive"))
	{
		// Tests only: other windows taking the foreground (other programs being tested on the same PC)
		// paused the game mid-test. From now on the game is not told that it lost the focus.
		g_keepActive = true;
		Log("  keepactive: focus-loss messages are no longer passed to the game");
	}
	else if (sscanf(command, "npcs %d", &seconds) == 1)
		g_npcLogUntil = GetTickCount() + seconds * 1000;	// log where each actor is on screen, once a second
	else if (sscanf(command, "walkto %f %f %f", &g_goal.x, &g_goal.y, &g_goal.z) == 3 && player)
		SetGoal(player, g_goal.x, g_goal.y, g_goal.z, nullptr);	// test: walk to a world position
	else if (!strcmp(command, "unlockdoors") && player && player->parentCell)
	{
		// Test helper: unlock every door in the cell.
		for (auto it = player->parentCell->objectList.Begin(); !it.End(); ++it)
			if (it.Get() && it.Get()->baseForm && it.Get()->baseForm->typeID == kForm_Door)
				RunConsoleLine("Unlock", it.Get());
	}
	else if (!strcmp(command, "navsave") && player)
	{
		// Debug: the walk map around the player (all meshes joined, as the planner sees it) to <game>\isometric_nav.bin:
		// vertex count, triangle count, vertices (3 floats each), triangles (16 bytes each, nav.h).
		NavMeshView mesh;
		FILE* f = PlayerNavMesh(player, &mesh) ? fopen((g_gameDir + "isometric_nav.bin").c_str(), "wb") : nullptr;
		if (f) { fwrite(&mesh.numVerts, 4, 1, f); fwrite(&mesh.numTris, 4, 1, f); fwrite(mesh.verts, 12, mesh.numVerts, f); fwrite(mesh.tris, 16, mesh.numTris, f); fclose(f); }
		Log("  navsave: %s, %u vertices, %u triangles", f ? "written" : "no map", mesh.numVerts, mesh.numTris);
	}
	else if (!strcmp(command, "navdump") && player && player->parentCell)
	{
		// Raw look at the cell's navmesh objects, to work out where things are kept.
		UInt32* holder = *(UInt32**)((UInt8*)player->parentCell + G(0x60, 0x64));
		if (holder && !IsBadReadPtr(holder, 12) && holder[1] && !IsBadReadPtr((void*)holder[1], holder[2] * 4))
			for (UInt32 m = 0; m < holder[2] && m < 12; ++m)
			{
				UInt32* mesh = ((UInt32**)holder[1])[m];
				if (!mesh || IsBadReadPtr(mesh, 0x108)) continue;
				Log("  mesh %d at %p, form %08lX: %lu vertices, %lu triangles", (int)m, mesh, mesh[3], mesh[0x30 / 4], mesh[0x40 / 4]);
				NavMeshView v;
				if (ReadMesh((UInt8*)mesh, &v) && v.numVerts)
				{
					float lo[3] = { 1e9f, 1e9f, 1e9f }, hi[3] = { -1e9f, -1e9f, -1e9f };
					for (unsigned i = 0; i < v.numVerts; ++i)
						for (int d = 0; d < 3; ++d) { lo[d] = (std::min)(lo[d], v.verts[i * 3 + d]); hi[d] = (std::max)(hi[d], v.verts[i * 3 + d]); }
					Log("    spans (%.0f %.0f %.0f) to (%.0f %.0f %.0f)", lo[0], lo[1], lo[2], hi[0], hi[1], hi[2]);
				}
				for (int row = 0; row < 0x108 / 4; row += 8)
					Log("    +%03X: %08lX %08lX %08lX %08lX %08lX %08lX %08lX %08lX", row * 4, mesh[row], mesh[row + 1],
						mesh[row + 2], mesh[row + 3], mesh[row + 4], mesh[row + 5], mesh[row + 6], mesh[row + 7]);
				// Triangles whose flags say an edge leads out of the mesh.
				const NavTri* tris = (const NavTri*)mesh[0x3C / 4];
				int shown = 0;
				for (UInt32 t = 0; tris && !IsBadReadPtr(tris, mesh[0x40 / 4] * 16) && t < mesh[0x40 / 4]; ++t)
					if ((tris[t].flags & 7) && shown++ < 6)
						Log("    triangle %lu: edges %d %d %d flags %08X", t, tris[t].edge[0], tris[t].edge[1], tris[t].edge[2], tris[t].flags);
				Log("    %d triangle(s) with an outside edge", shown);
				// What a link to a neighbouring mesh points at.
				UInt32* linkData = (UInt32*)mesh[0x4C / 4];
				for (UInt32 k = 0; linkData && k < mesh[0x50 / 4] && k < 23; k += 11)
				{
					UInt32* target = (UInt32*)linkData[k * 3 + 1];
					if (!target || IsBadReadPtr(target, 0x60)) continue;
					for (int row = 0; row < 0x60 / 4; row += 8)
						Log("    link %lu target %p +%02X: %08lX %08lX %08lX %08lX %08lX %08lX %08lX %08lX", k, target, row * 4, target[row],
							target[row + 1], target[row + 2], target[row + 3], target[row + 4], target[row + 5], target[row + 6], target[row + 7]);
				}
				// What the arrays after the triangles hold.
				for (int at = 0x48; at <= 0x98; at += 0x10)
				{
					UInt32* data = (UInt32*)mesh[(at + 4) / 4];
					UInt32 count = mesh[(at + 8) / 4];
					if (!data || !count || count > 100000 || IsBadReadPtr(data, 48)) continue;
					Log("    array +%02X (%lu): %08lX %08lX %08lX %08lX %08lX %08lX %08lX %08lX %08lX %08lX %08lX %08lX", at, count,
						data[0], data[1], data[2], data[3], data[4], data[5], data[6], data[7], data[8], data[9], data[10], data[11]);
				}
			}
	}
	else if (!strcmp(command, "inway") && player)
	{
		// Debug: everything whose bounding sphere the line from the player's chest to the camera crosses,
		// with how far along the line its centre is: what stands between the camera and the player.
		const float deg = 3.14159265f / 180;
		float back[3] = { -sinf(g_isoYaw * deg) * cosf(g_isoPitch * deg), -cosf(g_isoYaw * deg) * cosf(g_isoPitch * deg), sinf(g_isoPitch * deg) };
		for (TESObjectCELL* cell : ExploreCells())
			for (auto it = cell->objectList.Begin(); !it.End(); ++it)
			{
				TESObjectREFR* ref = it.Get();
				UInt8* node = ref && ref->baseForm && ref != player ? SceneNode(ref) : nullptr;
				float* bound = node ? *(float**)(node + 0x20) : nullptr;
				if (!bound) continue;
				float d[3] = { bound[0] - player->posX, bound[1] - player->posY, bound[2] - player->posZ - 60 };
				float along = d[0] * back[0] + d[1] * back[1] + d[2] * back[2];
				float across = sqrtf((std::max)(0.0f, d[0] * d[0] + d[1] * d[1] + d[2] * d[2] - along * along));
				if (along < -bound[3] || along > g_isoDistance + bound[3] || across > bound[3]) continue;
				Log("  inway %08lX base %08lX type %02X along %.0f across %.0f radius %.0f collision %d flags %lX fade %.2f", ref->refID,
					ref->baseForm->refID, ref->baseForm->typeID, along, across, bound[3], *(void**)(node + 0x1C) != nullptr,
					*(UInt32*)(node + 0x30), *(float*)(node + 0xB4));
			}
	}
	else if (!strcmp(command, "rooms") && player)
	{
		// Debug: the scene's rooms (ShadowSceneNode 0x0116EFB8 +0x1E0 = portal graph; its room list at +0x20,
		// nodes { next, ?, room }; room +0xAC = multibound, its +0x0C = shape: cull result +0x08, then for a
		// box the centre and half extents; layouts from f3_decomp and the reset function 0x00436B40), and
		// whether the player and the camera are inside each.
		UInt8* scene = *(UInt8**)G(0x0116EFB8, 0x011F91C8);
		UInt8* graph = scene ? *(UInt8**)(scene + 0x1E0) : nullptr;
		Log("  rooms: graph %p, %lu room(s); camera (%.0f %.0f %.0f), player (%.0f %.0f %.0f)", graph, graph ? *(UInt32*)(graph + 0x28) : 0, g_isoCamPos[0], g_isoCamPos[1], g_isoCamPos[2], player->posX, player->posY, player->posZ);
		int shown = 0;
		for (UInt8** node = graph ? *(UInt8***)(graph + 0x20) : nullptr; node && shown < 60 && !IsBadReadPtr(node, 12); node = (UInt8**)node[0], ++shown)
		{
			UInt8* room = node[2];
			UInt8* bound = room && !IsBadReadPtr(room, 0xD4) ? *(UInt8**)(room + 0xAC) : nullptr;
			UInt8* shape = bound && !IsBadReadPtr(bound, 0x10) ? *(UInt8**)(bound + 0x0C) : nullptr;
			if (!shape || IsBadReadPtr(shape, 0x24)) { Log("  room %p: no shape", room); continue; }
			float* c = (float*)(shape + 0x0C);
			auto inside = [c](float x, float y, float z) { return fabsf(x - c[0]) <= c[3] && fabsf(y - c[1]) <= c[4] && fabsf(z - c[2]) <= c[5]; };
			Log("  room %p shape vtable %08lX cull %lu frustum %p centre (%.0f %.0f %.0f) half (%.0f %.0f %.0f)%s%s", room, *(UInt32*)shape, *(UInt32*)(shape + 8),
				*(void**)(room + 0xCC), c[0], c[1], c[2], c[3], c[4], c[5], inside(player->posX, player->posY, player->posZ + 60) ? " PLAYER" : "",
				inside(g_isoCamPos[0], g_isoCamPos[1], g_isoCamPos[2]) ? " CAMERA" : "");
		}
	}
	else if (!strncmp(command, "portals", 7) && player)
	{
		// Debug: each room's portals (room +0xB4) as the last frame left them: the portal's state (+0x40), its
		// bound's cull result (+0xAC multibound, +0x0C shape, +0x08), its shared node (+0x104) with its flags and
		// its frustum (+0xAC: ready +0x00, count +0x28, skip-root +0xA0).
		// With each portal's test against the whole view (0x00AA7E80 on a frustum made from the world camera),
		// and the portal's quad as the test reads it (0x00A9DE50: 12 floats).
		UInt8* whole = (UInt8*)((void* (__thiscall*)(void*, UInt32))G(0x0086B930, 0x00AA3E40))((void*)G(0x01090A78, 0x011F6238), 0xA4);
		if (whole)
		{
			((void* (__thiscall*)(void*))G(0x00AA8410, 0x00C47660))(whole);
			((void (__thiscall*)(void*, void*))G(0x00AA7C50, 0x00C47980))(whole, WorldCamera());
			const float* pl = (const float*)(whole + 0x30);
			Log("  portals: whole view eye (%.0f %.0f %.0f), plane mask %lX", *(float*)(whole + 0x94), *(float*)(whole + 0x98), *(float*)(whole + 0x9C), *(UInt32*)(whole + 0x90));
			for (int i = 0; i < 6; ++i) Log("  portals: plane %d (%.3f %.3f %.3f) %.0f", i, pl[i * 4], pl[i * 4 + 1], pl[i * 4 + 2], pl[i * 4 + 3]);
		}
		int shown = 0;
		EachRoom([&](UInt8* room, UInt8* shape)
		{
			int n = 0;
			for (UInt8** item = *(UInt8***)(room + 0xB4); item && n < 20 && shown < 80 && !IsBadReadPtr(item, 12); item = (UInt8**)item[0], ++n, ++shown)
			{
				UInt8* p = item[2];
				if (!p || IsBadReadPtr(p, 0x108)) continue;
				if (whole)
				{
					float q[12];
					((void (__thiscall*)(void*, float*))G(0x00A9DE50, 0x00C35C10))(p, q);
					bool in = ((bool (__thiscall*)(void*, void*))G(0x00AA7E80, 0x00C49560))(whole, p);
					Log("  portal %p: whole-view test %d; quad %.0f %.0f %.0f | %.0f %.0f %.0f | %.0f %.0f %.0f | %.0f %.0f %.0f", p, in,
						q[0], q[1], q[2], q[3], q[4], q[5], q[6], q[7], q[8], q[9], q[10], q[11]);
				}
				UInt8* mb = *(UInt8**)(p + 0xAC);
				UInt8* ps = mb && !IsBadReadPtr(mb, 0x10) ? *(UInt8**)(mb + 0x0C) : nullptr;
				UInt8* sh = *(UInt8**)(p + 0x104);
				UInt8* f = sh && !IsBadReadPtr(sh, 0xC4) ? *(UInt8**)(sh + 0xAC) : nullptr;
				bool fok = f && !IsBadReadPtr(f, 0xA4);
				Log("  portal %p of room %p (cull %lu): state %lu, bound cull %ld; shared %p flags %lX children %u; frustum %p ready %u count %ld skip %u",
					p, room, *(UInt32*)(shape + 8), *(UInt32*)(p + 0x40), ps && !IsBadReadPtr(ps, 12) ? *(SInt32*)(ps + 8) : -1,
					sh, sh ? *(UInt32*)(sh + 0x30) : 0, sh ? *(UInt16*)(sh + 0xA8) : 0, f, fok ? *f : 0, fok ? *(SInt32*)(f + 0x28) : -1, fok ? f[0xA0] : 0);
			}
			return true;
		});
		if (whole)
		{
			((void (__thiscall*)(void*))G(0x00AA8280, 0x00C47770))(whole);
			((void (__thiscall*)(void*, void*))G(0x0086BA60, 0x00AA4060))((void*)G(0x01090A78, 0x011F6238), whole);
		}
	}
	else if (!strcmp(command, "pick") && player)
	{
		// Debug: what is drawn between the player's chest and the camera (PickDrawn in ray.cpp).
		const float deg = 3.14159265f / 180;
		float back[3] = { -sinf(g_isoYaw * deg) * cosf(g_isoPitch * deg), -cosf(g_isoYaw * deg) * cosf(g_isoPitch * deg), sinf(g_isoPitch * deg) };
		float chest[3] = { player->posX, player->posY, player->posZ + 90 };
		LARGE_INTEGER t0, t1, freq;
		QueryPerformanceFrequency(&freq);
		QueryPerformanceCounter(&t0);
		// From the camera to the player: the picker leaves out faces seen from behind, and what hides the
		// player is what faces the camera. (Outward from the player a roof overhead was not met.)
		float eye[3], toPlayer[3];
		for (int i = 0; i < 3; ++i) { eye[i] = chest[i] + back[i] * g_isoDistance; toPlayer[i] = -back[i]; }
		std::vector<PickHit> hits = PickDrawn(eye, toPlayer, g_isoDistance - 40, true);
		QueryPerformanceCounter(&t1);
		Log("  pick: %d hit(s) within %.0f, %.2f ms", (int)hits.size(), g_isoDistance, (t1.QuadPart - t0.QuadPart) * 1000.0 / freq.QuadPart);
		for (const PickHit& h : hits)
		{
			const char* name = h.object && !IsBadReadPtr(h.object, 12) ? *(const char**)(h.object + 8) : nullptr;
			Log("  pick: %.0f away, object %p '%s', ref %08lX type %02X%s", h.distance, h.object, name && !IsBadStringPtrA(name, 64) ? name : "",
				h.ref ? h.ref->refID : 0, h.ref && h.ref->baseForm ? h.ref->baseForm->typeID : 0, h.ref == player ? " (the player)" : "");
			// Its shader property (shape +0xA8): kind (+0x1C), the two flag words (+0x20), alpha and fade alpha (+0x28, +0x2C).
			UInt8* property = h.object && !IsBadReadPtr(h.object, 0xAC) ? *(UInt8**)(h.object + 0xA8) : nullptr;
			UInt8* alpha = h.object && !IsBadReadPtr(h.object, 0xAC) ? *(UInt8**)(h.object + 0x9C) : nullptr;
			if (property && !IsBadReadPtr(property, 0x30))
				Log("  pick:   shader vtable %08lX kind %ld flags %08lX %08lX alpha %.2f fade %.2f; alpha property %p flags %04X; shape flags %08lX", *(UInt32*)property, *(SInt32*)(property + 0x1C),
					*(UInt32*)(property + 0x20), *(UInt32*)(property + 0x24), *(float*)(property + 0x28), *(float*)(property + 0x2C), alpha, alpha && !IsBadReadPtr(alpha, 0x1C) ? *(UInt16*)(alpha + 0x18) : 0, *(UInt32*)(h.object + 0x30));
			else Log("  pick:   no shader property");
		}
	}
	else if (!strcmp(command, "rays") && player && player->parentCell)
	{
		// Debug: what the fade's two rays meet on the way from the player to the camera, hit by hit.
		const float deg = 3.14159265f / 180;
		float back[3] = { -sinf(g_isoYaw * deg) * cosf(g_isoPitch * deg), -cosf(g_isoYaw * deg) * cosf(g_isoPitch * deg), sinf(g_isoPitch * deg) };
		for (int ray = 0; ray < 2; ++ray)
		{
			float from[3] = { player->posX, player->posY, player->posZ + (ray ? 110.0f : 40.0f) }, end[3];
			for (int i = 0; i < 3; ++i) end[i] = from[i] + back[i] * 3000;
			for (int step = 0; step < 12; ++step)
			{
				RayHit hit;
				if (!RayCast(player->parentCell, from, end, &hit)) { Log("  ray %s: clear after %d hit(s)", ray ? "head" : "knee", step); break; }
				Log("  ray %s hit %d: layer %lu ref %08lX type %02X at (%.0f %.0f %.0f)", ray ? "head" : "knee", step, hit.layer,
					hit.ref ? hit.ref->refID : 0, hit.ref && hit.ref->baseForm ? hit.ref->baseForm->typeID : 0, hit.pos[0], hit.pos[1], hit.pos[2]);
				for (int i = 0; i < 3; ++i) from[i] = hit.pos[i] + back[i] * 8;
			}
		}
	}
	else if (!strcmp(command, "ringdbg"))
		g_ringDebug = 3;	// trace the next three frames: camera set-ups, target moves, copies, the ring's moment
	else if (!strcmp(command, "camdbg") && player)
	{
		// Debug: the player's draw state and the cell's light as the mode left it, then the next 16 camera set-ups.
		UInt8* node = SceneNode(player);
		UInt8* cell = (UInt8*)player->parentCell;
		UInt8* light = cell ? *(UInt8**)(cell + G(0x44, 0x48)) : nullptr;
		Log("  camdbg: third person %d, player node %p flags %lX fade %.2f, cell %08lX flags %lX", player->bThirdPerson, node,
			node ? *(UInt32*)(node + 0x30) : 0, node ? *(float*)(node + 0xB4) : -1, cell ? ((TESForm*)cell)->refID : 0, cell ? *(UInt32*)(cell + 0x24) : 0);
		Log("  camdbg: %d blended draw(s) kept from writing depth since the last look", g_ghostDraws);
		// The sky (Sky* at 0x0107A0E8; ButcherPeteFOSE's layout): its mode at +0xF8 (1 interior, 3 full), flags +0x118, colours +0x3C.
		if (UInt8* sky = *(UInt8**)G(0x0107A0E8, 0x011DEA20))
		{
			float* c = (float*)(sky + 0x3C);
			Log("  camdbg: sky fog %.0f to %.0f, height %.0f, power %.2f; fog colour %.2f %.2f %.2f", *(float*)(sky + 0xD4), *(float*)(sky + 0xD8), *(float*)(sky + 0xE4), *(float*)(sky + 0xE8), c[3], c[4], c[5]);
			Log("  camdbg: sky mode %lu flags %lX sun %p; colours %.2f %.2f %.2f | %.2f %.2f %.2f | %.2f %.2f %.2f | %.2f %.2f %.2f | %.2f %.2f %.2f", *(UInt32*)(sky + 0xF8),
				*(UInt32*)(sky + 0x118), *(void**)(sky + 0x28), c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7], c[8], c[9], c[10], c[11], c[12], c[13], c[14]);
		}
		g_ghostDraws = 0;
		// The engine's distance fade: the node's near and far distances squared, its kind (+0xC4), and the table of multipliers by kind (0x01067AF4).
		if (node) Log("  camdbg: player fade node near2 %.0f far2 %.0f last %.2f current %.2f kind %ld; multipliers %.1f %.1f %.1f %.1f %.1f %.1f %.1f", *(float*)(node + 0xAC), *(float*)(node + 0xB0),
			*(float*)(node + 0xB4), *(float*)(node + 0xB8), *(SInt32*)(node + 0xC4), ((float*)G(0x01067AF4, 0x011AD7B8))[0], ((float*)G(0x01067AF4, 0x011AD7B8))[1], ((float*)G(0x01067AF4, 0x011AD7B8))[2], ((float*)G(0x01067AF4, 0x011AD7B8))[3],
			((float*)G(0x01067AF4, 0x011AD7B8))[4], ((float*)G(0x01067AF4, 0x011AD7B8))[5], ((float*)G(0x01067AF4, 0x011AD7B8))[6]);
		if (light) Log("  camdbg: cell light ambient %d %d %d, fog colour %d %d %d, fog %.0f to %.0f", light[0], light[1], light[2],
			light[8], light[9], light[10], *(float*)(light + 12), *(float*)(light + 16));
		// The fog the shaders use: the engine's fog property (0x00ADB920 returns it for the index in the byte
		// at 0x0116EFB4; start and end at +0x2C and +0x30: BSFogProperty in f3_decomp).
		UInt8* fog = (UInt8*)((void* (__cdecl*)(int))G(0x00ADB920, 0x00B55520))(*(UInt8*)G(0x0116EFB4, 0x011F91C4));
		if (fog && !IsBadReadPtr(fog, 0x60)) Log("  camdbg: fog property %p index %d: start %.0f end %.0f, +34 %.0f +38 %.0f", fog, *(UInt8*)G(0x0116EFB4, 0x011F91C4),
			*(float*)(fog + 0x2C), *(float*)(fog + 0x30), *(float*)(fog + 0x34), *(float*)(fog + 0x38));
		g_camDebug = 16;
	}
	else if (!strcmp(command, "above") && player)
	{
		// Debug: what stands above the ceiling cut in the player's cell, and every big thing (bounding
		// sphere of 150 or more, scene node +0x20) that holds the player. Heights from the player's feet.
		for (TESObjectCELL* cell : ExploreCells())
			for (auto it = cell->objectList.Begin(); !it.End(); ++it)
			{
				TESObjectREFR* ref = it.Get();
				UInt8* node = ref && ref->baseForm ? SceneNode(ref) : nullptr;
				float* bound = node ? *(float**)(node + 0x20) : nullptr;
				if (!bound) continue;
				float dx = bound[0] - player->posX, dy = bound[1] - player->posY, dz = bound[2] - player->posZ;
				bool around = bound[3] >= 150 && dx * dx + dy * dy + dz * dz <= bound[3] * bound[3];
				if (!around && ref->posZ <= g_isoCutZ) continue;
				Log("  %s %08lX base %08lX type %02X '%s' origin +%.0f, bound centre +%.0f radius %.0f, collision %p", around ? "around" : "above",
					ref->refID, ref->baseForm->refID, ref->baseForm->typeID, RefName(ref), ref->posZ - player->posZ,
					bound[2] - player->posZ, bound[3], *(void**)(node + 0x1C));
			}
	}
	else if (!strcmp(command, "actors"))
	{
		for (TESObjectREFR* a : NearbyActors())
		{
			Log("  actor %08lX %s%s%s%s hp %.0f base %08lX type %02X at (%.0f %.0f %.0f), %.0f from player", a->refID, RefName(a),
				Hostile(a, player) ? " (hostile)" : "", Condition("IsInCombat", a) != 0 ? (ActorValue(a, 0) <= 0 && ActorValue(a, 1) <= 0 ? " (in combat, meek)" : " (in combat)") : "",
				Condition("GetDead", a) != 0 ? " (dead)" : "", ActorValue(a, 16), a->baseForm->refID, a->baseForm->typeID, a->posX, a->posY, a->posZ,
				sqrtf((a->posX - player->posX) * (a->posX - player->posX) + (a->posY - player->posY) * (a->posY - player->posY)));
			UInt8* node = SceneNode(a);
			if (float* b = node ? *(float**)(node + 0x20) : nullptr) Log("    drawn bound: centre (%.0f %.0f %.0f) radius %.0f", b[0], b[1], b[2], b[3]);
			// Whom it is fighting, where: an enemy too far off to be in the list above shows up here.
			TESObjectREFR* target = CombatTargetOf(a);
			if (target && !IsBadReadPtr(target, 0x60))
				Log("    its target: %08lX %s%s hp %.0f at (%.0f %.0f %.0f)", target->refID, RefName(target), Condition("GetDead", target) != 0 ? " (dead)" : "", ActorValue(target, 16), target->posX, target->posY, target->posZ);
		}
	}
	else if (!strncmp(command, "float ", 6))	// "!float <ref id> <words>": words over that one's head (the look, without waiting for speech)
	{
		char* words = nullptr;
		UInt32 id = strtoul(command + 6, &words, 16);
		while (words && *words == ' ') ++words;
		HudFloat(id, words ? words : "");
	}
	else if (!strncmp(command, "cond ", 5))
	{
		// Debug: a condition function's answer: "!cond GetStage 0 14E87" (name, reference id or 0, argument form id or 0).
		char name[64] = "";
		unsigned long refId = 0, argId = 0;
		if (sscanf(command + 5, "%63s %lx %lx", name, &refId, &argId) >= 1)
			Log("  cond %s %08lX %08lX = %g", name, refId, argId, Condition(name, refId ? (TESObjectREFR*)LookupFormByID(refId) : nullptr, argId ? LookupFormByID(argId) : nullptr));
	}
	else if (sscanf(command, "shapeinfo %lx", &offset) == 1)
	{
		// Debug: each object under a thing's scene node: vtable, name and flags (shapes are New Vegas's NiTriShape and
		// NiTriStrips vtables, 0x0109CD44 and 0x0109D454). Which of a window wall's shapes glows?
		std::function<void(UInt8*, int)> walk = [&](UInt8* o, int depth) {
			if (!o || depth > 6 || IsBadReadPtr(o, 0xC0)) return;
			UInt32 vtable = *(UInt32*)o;
			const char* name = *(const char**)(o + 8);
			bool shape = vtable == 0x0109CD44 || vtable == 0x0109D454;
			Log("  shapeinfo %*s%08lX '%s' flags %lX", depth * 2, "", vtable, name && !IsBadStringPtrA(name, 64) ? name : "?", *(UInt32*)(o + 0x30));
			UInt8** children = shape ? nullptr : *(UInt8***)(o + 0xA0);
			UInt16 count = *(UInt16*)(o + 0xA6);
			if (children && count < 256 && !IsBadReadPtr(children, count * 4))
				for (UInt16 i = 0; i < count; ++i) walk(children[i], depth + 1);
		};
		TESForm* form = LookupFormByID(offset);
		walk(form ? SceneNode((TESObjectREFR*)form) : nullptr, 0);
	}
	else if (sscanf(command, "shapes %lx", &offset) == 1)
	{
		// Debug: where each drawn shape of a thing is on the screen (its bound's centre): keys of a keypad that share one position.
		TESForm* form = LookupFormByID(offset);
		UInt8* node = form ? SceneNode((TESObjectREFR*)form) : nullptr;
		float* bound = node ? *(float**)(node + 0x20) : nullptr;
		POINT at;
		if (bound && WorldToScreen(bound, &at)) Log("  shapes %08lX %s: bound (%.0f %.0f %.0f) r %.0f at screen %ld %ld", offset, RefName((TESObjectREFR*)form), bound[0], bound[1], bound[2], bound[3], at.x, at.y);
		else Log("  shapes %08lX: no node or bound", offset);
	}
	else if (sscanf(command, "hide %lx", &offset) == 1)
	{
		// Debug: leave a thing out of the drawing, or put it back (its root node's flag bit 0): is it what covers something?
		TESForm* form = LookupFormByID(offset);
		UInt8* node = form ? SceneNode((TESObjectREFR*)form) : nullptr;
		if (node) { *(UInt32*)(node + 0x30) ^= 1; Log("  hide %08lX: now %s", offset, *(UInt32*)(node + 0x30) & 1 ? "left out" : "drawn"); }
	}
	else if (!strcmp(command, "fadedbg")) g_occludersDebug = true;
	else if (!strcmp(command, "questdbg")) MinimapDebugQuest();
	else if (!strcmp(command, "minimap")) MinimapToggle();
	else if (!strcmp(command, "fps"))
	{
		// The rate since the last "!fps", e.g. with the minimap on and then off at one spot.
		static UInt32 frames = 0;
		static DWORD since = 0;
		DWORD now = GetTickCount();
		if (since) Log("fps: %.1f a second over %.1f s", (g_framesShown - frames) * 1000.0 / (now - since), (now - since) / 1000.0);
		frames = g_framesShown;
		since = now;
	}
	else if (!strcmp(command, "scenedump"))	// debug: the scene root's children and theirs: name, flags (+0x30, bit 1 = left out), child count
	{
		std::function<void(UInt8*, int)> dump = [&](UInt8* node, int depth)
		{
			if (!node || IsBadReadPtr(node, 0xA8) || depth > 2) return;
			const char* name = *(const char**)(node + 8);
			UInt16 n = *(UInt16*)(node + 0xA6);
			Log("  scene: %*s%s flags %lX children %u", depth * 2, "", name && !IsBadStringPtrA(name, 64) ? name : "?", *(UInt32*)(node + 0x30), n);
			UInt8** children = *(UInt8***)(node + 0xA0);
			for (UInt16 i = 0; children && i < n && i < 40 && depth < 2; ++i) dump(children[i], depth + 1);
		};
		dump(*(UInt8**)G(0x0116EFB8, 0x011F91C8), 0);
	}
	else if (!strncmp(command, "cull ", 5))	// debug: "cull <name>" toggles "left out" on a node of that name two levels under the scene root
	{
		UInt8* root = *(UInt8**)G(0x0116EFB8, 0x011F91C8);
		UInt8* node = ChildNamed(root, command + 5);
		for (UInt16 i = 0, n = root ? *(UInt16*)(root + 0xA6) : 0; !node && i < n; ++i) node = ChildNamed((*(UInt8***)(root + 0xA0))[i], command + 5);
		if (node) { *(UInt32*)(node + 0x30) ^= 1; Log("  cull: %s now %s", command + 5, *(UInt32*)(node + 0x30) & 1 ? "left out" : "drawn"); }
		else Log("  cull: no node %s", command + 5);
	}
	else if (!strncmp(command, "cullidx ", 8))	// debug: "cullidx <n>" toggles "left out" on ObjectLODRoot's child n
	{
		UInt8* lod = ChildNamed(*(UInt8**)G(0x0116EFB8, 0x011F91C8), "ObjectLODRoot");
		int i = atoi(command + 8);
		UInt8* node = lod && i >= 0 && i < *(UInt16*)(lod + 0xA6) ? (*(UInt8***)(lod + 0xA0))[i] : nullptr;
		if (node && !IsBadReadPtr(node, 0x34)) { *(UInt32*)(node + 0x30) ^= 1; Log("  cullidx: %d (%p) now %s", i, node, *(UInt32*)(node + 0x30) & 1 ? "left out" : "drawn"); }
	}
	else if (!strncmp(command, "cut ", 4)) { g_isoCutHeight = (float)atof(command + 4); Log("  cut: %.0f above the feet", g_isoCutHeight); }	// debug: the ceiling cut's height, 0 = none
	else if (!strncmp(command, "pick ", 5) && player)
	{
		// Debug: why the pointer does or does not pick this reference (ExploreHover's last rule, explore.cpp).
		TESObjectREFR* ref = (TESObjectREFR*)LookupFormByID(strtoul(command + 5, nullptr, 16));
		bool listed = false;
		for (TESObjectCELL* cell : ExploreCells())
			for (auto it = cell->objectList.Begin(); !it.End(); ++it) listed = listed || it.Get() == ref;
		UInt8* node = ref ? SceneNode(ref) : nullptr;
		float* b = node ? *(float**)(node + 0x20) : nullptr;
		if (!ref || !ref->baseForm || !b) Log("  pick: no such reference, or nothing drawn");
		else
		{
			float p[3] = { b[0] - g_cursorRay[0], b[1] - g_cursorRay[1], b[2] - g_cursorRay[2] };
			float along = p[0] * g_cursorRay[3] + p[1] * g_cursorRay[4] + p[2] * g_cursorRay[5];
			float off[3] = { p[0] - g_cursorRay[3] * along, p[1] - g_cursorRay[4] * along, p[2] - g_cursorRay[5] * along };
			Log("  pick %08lX '%s': flags %08lX, listed in the cells %d, pick radius %.0f, z %.0f (cut at %.0f), off the pointer's ray %.0f",
				ref->refID, RefName(ref), ref->flags, listed, PickRadius(ref->baseForm->typeID), ref->posZ,
				g_isoCutHeight > 0 ? player->posZ + g_isoCutHeight : 1e9f, sqrtf(off[0] * off[0] + off[1] * off[1] + off[2] * off[2]));
			POINT cursor = {}, screen = {}, drawn = {};
			RECT client = {};
			GetCursorPos(&screen); cursor = screen; ScreenToClient(g_hwnd, &cursor); GetClientRect(g_hwnd, &client);
			WorldToScreen(b, &drawn);
			Log("  pick: cursor screen (%ld %ld) client (%ld %ld), client size %ld x %ld, foreground %d; its shape drawn at (%ld %ld)",
				screen.x, screen.y, cursor.x, cursor.y, client.right, client.bottom, GetForegroundWindow() == g_hwnd, drawn.x, drawn.y);
		}
	}
	else if (!strncmp(command, "drawn", 5) && player)
	{
		// Debug: what is drawn on the line from the camera to the player's chest ("!drawn"), or under the
		// pointer ("!drawn here"), nearest first.
		const float deg = 3.14159265f / 180;
		float toCamera[3] = { -sinf(g_isoYaw * deg) * cosf(g_isoPitch * deg), -cosf(g_isoYaw * deg) * cosf(g_isoPitch * deg), sinf(g_isoPitch * deg) };
		float eye[3] = { player->posX + toCamera[0] * g_isoDistance, player->posY + toCamera[1] * g_isoDistance, player->posZ + 90 + toCamera[2] * g_isoDistance };
		float toPlayer[3] = { -toCamera[0], -toCamera[1], -toCamera[2] };
		if (strstr(command, "here")) { memcpy(eye, g_cursorRay, sizeof eye); memcpy(toPlayer, g_cursorRay + 3, sizeof toPlayer); }
		// "!drawn down X Y Z": straight down from that point of the world.
		float down[3];
		if (sscanf(command, "drawn down %f %f %f", down, down + 1, down + 2) == 3) { memcpy(eye, down, sizeof eye); toPlayer[0] = toPlayer[1] = 0; toPlayer[2] = -1; }
		// "!drawn at X Y": down the view from that point of the window (client pixels), as WorldToScreen maps.
		long px = 0, py = 0;
		RECT client;
		float reach = g_isoDistance + 200;
		if (sscanf(command, "drawn at %ld %ld", &px, &py) == 2 && GetClientRect(g_hwnd, &client) && client.right > 0)
		{
			float sy = sinf(g_isoYaw * deg), cy = cosf(g_isoYaw * deg), sp = sinf(g_isoPitch * deg), cp = cosf(g_isoPitch * deg);
			float right[3] = { cy, -sy, 0 }, up[3] = { sy * sp, cy * sp, cp };
			float halfWidth = g_isoOrthoWidth / 2, halfHeight = halfWidth * client.bottom / client.right;
			float x = 2.0f * px / client.right - 1, y = 1 - 2.0f * py / client.bottom;
			for (int i = 0; i < 3; ++i) eye[i] = g_isoCamPos[i] + right[i] * x * halfWidth + up[i] * y * halfHeight;
			reach = g_isoDistance * 3;
			Log("  drawn at (%ld %ld): from (%.0f %.0f %.0f)", px, py, eye[0], eye[1], eye[2]);
		}
		for (const PickHit& h : PickDrawn(eye, toPlayer, reach, true))
		{
			UInt8* node = h.ref ? SceneNode(h.ref) : nullptr;
			float* b = node ? *(float**)(node + 0x20) : nullptr;
			std::string names;	// the object's name and its parents' (NiAVObject +0x08 name, +0x18 parent)
			for (UInt8* o = h.object; o && names.size() < 160 && !IsBadReadPtr(o, 0x1C); o = *(UInt8**)(o + 0x18))
			{
				const char* n = *(const char**)(o + 0x08);
				char tag[48];	// address, vtable and flags: tells a room or multibound node from a plain one, and shows a left-out one
				sprintf(tag, " {%p %lX %lX}", o, *(UInt32*)o, IsBadReadPtr(o, 0x34) ? 0 : *(UInt32*)(o + 0x30));
				names += std::string(n && !IsBadStringPtrA(n, 64) ? n : "?") + tag + " < ";
			}
			Log("  drawn: at %.0f, object %p ref %08lX %s type %02X radius %.0f: %s", h.distance, h.object, h.ref ? h.ref->refID : 0,
				h.ref ? RefName(h.ref) : "", h.ref && h.ref->baseForm ? h.ref->baseForm->typeID : 0, b ? b[3] : 0.0f, names.c_str());
		}
		Log("  drawn: from %.0f away", g_isoDistance);
	}
	else if (!strncmp(command, "occ", 3) && player)
	{
		// Debug: the occlusion planes and multibounds among the references around the player ("!occ"), and
		// with "!occ off" / "!occ on" their scene nodes left out of or put back into the scene (flag bit 0).
		bool off = strstr(command, "off") != nullptr, on = strstr(command, " on") != nullptr;
		if (strstr(command, "list"))
		{
			// The scene's occluders (portal graph +0x08: a list { head, tail, count } of nodes { next, ?, occluder }).
			UInt8* scene = *(UInt8**)G(0x0116EFB8, 0x011F91C8);
			UInt8* graph = scene ? *(UInt8**)(scene + 0x1E0) : nullptr;
			if (graph && !IsBadReadPtr(graph, 0x30))
			{
				int n = 0;
				for (UInt8** item = *(UInt8***)(graph + 0x08); item && n < 200 && !IsBadReadPtr(item, 12); item = (UInt8**)item[0], ++n)
				{
					UInt8* o = item[2];
					const float* at = o && !IsBadReadPtr(o, 0xA0) ? (const float*)(o + 0x8C) : nullptr;
					if (n < 30 && at) Log("  occ: occluder %p vtable %08lX at (%.0f %.0f %.0f) state %lu", o, *(UInt32*)o, at[0], at[1], at[2], *(UInt32*)(o + 0x40));
				}
				Log("  occ: %d occluder(s) in the scene's list (count field %lu)", n, *(UInt32*)(graph + 0x10));
			}
			return;
		}
		int planes = 0, bounds = 0, members = 0;
		for (TESObjectCELL* c : ExploreCells())
			for (auto it = c->objectList.Begin(); !it.End(); ++it)
			{
				TESObjectREFR* ref = it.Get();
				if (!ref) continue;
				bool plane = ref->extraDataList.HasType(kExtraData_OcclusionPlane) || ref->extraDataList.HasType(kExtraData_OcclusionPlaneRefData);
				bool bound = ref->extraDataList.HasType(kExtraData_MultiBound) || ref->extraDataList.HasType(kExtraData_MultiBoundData);
				members += ref->extraDataList.HasType(kExtraData_MultiBoundRef);
				if (!plane && !bound) continue;
				(plane ? planes : bounds)++;
				UInt8* node = SceneNode(ref);
				UInt8* mb = node && !IsBadReadPtr(node, 0xB0) ? *(UInt8**)(node + 0xAC) : nullptr;
				UInt8* shape = mb && !IsBadReadPtr(mb, 0x10) ? *(UInt8**)(mb + 0x0C) : nullptr;
				if (planes + bounds <= 12) Log("  occ: %08lX %s node %p (vtable %08lX) base type %02X at (%.0f %.0f %.0f); shape vtable %08lX cull %ld", ref->refID, plane ? "plane" : "multibound", node, node ? *(UInt32*)node : 0,
					ref->baseForm ? ref->baseForm->typeID : 0, ref->posX, ref->posY, ref->posZ, shape && !IsBadReadPtr(shape, 12) ? *(UInt32*)shape : 0, shape && !IsBadReadPtr(shape, 12) ? *(SInt32*)(shape + 8) : -1);
				if (node && (off || on)) *(UInt32*)(node + 0x30) = off ? *(UInt32*)(node + 0x30) | 1 : *(UInt32*)(node + 0x30) & ~1u;
			}
		Log("  occ: %d occlusion plane(s), %d multibound(s), %d reference(s) inside a multibound%s", planes, bounds, members, off ? "; nodes left out" : on ? "; nodes put back" : "");
	}
	else if (!strcmp(command, "glow"))
		OutlineDump();
	else if (sscanf(command, "bones %lx", &offset) == 1)
	{
		// Debug: an actor's scene nodes, four deep, with where each is in the world and its bound.
		TESForm* form = LookupFormByID(offset);
		struct Walk { static void Node(UInt8* n, int depth)
		{
			if (!n || depth > 4 || IsBadReadPtr(n, 0xA8)) return;
			const char* name = *(const char**)(n + 8);
			float* at = (float*)(n + 0x8C), *bound = *(float**)(n + 0x20);
			Log("  %*s%s at (%.0f %.0f %.0f) bound (%.0f %.0f %.0f) r %.0f", depth * 2, "", name && !IsBadStringPtrA(name, 64) ? name : "?", at[0], at[1], at[2],
				bound ? bound[0] : 0, bound ? bound[1] : 0, bound ? bound[2] : 0, bound ? bound[3] : 0);
			if (!((void* (__thiscall*)(void*))(*(void***)n)[3])(n)) return;
			UInt8** children = *(UInt8***)(n + 0xA0);
			for (UInt16 i = 0; children && i < *(UInt16*)(n + 0xA6); ++i) Node(children[i], depth + 1);
		} };
		if (form) { TESObjectREFR* r = (TESObjectREFR*)form; Log("  bones of %08lX at (%.0f %.0f %.0f)", offset, r->posX, r->posY, r->posZ); Walk::Node(SceneNode(r), 0); }
	}
	else if (sscanf(command, "face %lx", &offset) == 1 && player)
	{
		// Turn the player to face an actor in the cell and level the aim.
		for (TESObjectREFR* a : NearbyActors())
			if (a->refID == offset)
			{
				player->rotZ = atan2f(a->posX - player->posX, a->posY - player->posY);
				player->rotX = 0;
				g_playerTarget = a;
				Log("  facing %08lX at distance %.0f", a->refID, sqrtf((a->posX - player->posX) * (a->posX - player->posX)
					+ (a->posY - player->posY) * (a->posY - player->posY)));
			}
	}
	else if (!strncmp(command, "celllight ", 10) && player && player->parentCell)
	{
		// "!celllight r g b fogNear fogFar": rewrite the interior cell's ambient colour and fog range.
		// Layout from ButcherPeteFOSE: cell flags +0x24 (bit 0 = interior), lighting data pointer +0x44
		// (ambient RGBA, directional RGBA, fog RGBA, fog near, fog far).
		UInt8* cell = (UInt8*)player->parentCell;
		UInt8* light = *(UInt8**)(cell + G(0x44, 0x48));
		int r, g, b;
		float fogNear, fogFar;
		if ((*(UInt32*)(cell + 0x24) & 1) && light && sscanf(command + 10, "%d %d %d %f %f", &r, &g, &b, &fogNear, &fogFar) == 5)
		{
			Log("  cell light was: ambient %d %d %d, directional %d %d %d, fog %d %d %d near %.0f far %.0f",
				light[0], light[1], light[2], light[4], light[5], light[6], light[8], light[9], light[10],
				*(float*)(light + 12), *(float*)(light + 16));
			light[0] = (UInt8)r; light[1] = (UInt8)g; light[2] = (UInt8)b;
			*(float*)(light + 12) = fogNear;
			*(float*)(light + 16) = fogFar;
		}
		else
			Log("  not an interior cell, or bad arguments");
	}
	else if (sscanf(command, "actions %d", &seconds) == 1)
		g_actionsUntil = GetTickCount() + seconds * 1000;
	else if (sscanf(command, "track %d", &seconds) == 1)
	{
		g_trackLast.clear();
		g_trackNext = GetTickCount();
		g_trackUntil = g_trackNext + seconds * 1000;
	}
	else if (!strncmp(command, "nearest ", 8) || !strncmp(command, "all ", 4) || !strncmp(command, "ref ", 4))
	{
		// Run a console line on actors in the cell:
		//   "!nearest N <line>" the N nearest, "!all <line>" every one, "!ref <hex ref id> <line>" one by id.
		int count = 9999, used = 0;
		UInt32 refID = 0;
		const char* line = command + 4;
		if (command[0] == 'n')
		{
			sscanf(command + 8, "%d%n", &count, &used);
			line = command + 8 + used + 1;
		}
		else if (command[0] == 'r')
		{
			sscanf(command + 4, "%lx%n", &refID, &used);
			line = command + 4 + used + 1;
		}
		int ran = 0;
		for (TESObjectREFR* a : NearbyActors())
		{
			if (ran >= count) break;
			if (refID && a->refID != refID) continue;
			RunConsoleLine(line, a);
			++ran;
		}
		TESForm* far_ = refID && !ran ? LookupFormByID(refID) : nullptr;	// anywhere else in the world, disabled ones too
		if (far_ && far_->typeID >= 0x3A && far_->typeID <= 0x3C) { RunConsoleLine(line, far_); ++ran; }	// REFR, ACHR, ACRE
		Log("  ran '%s' on %d actor(s)", line, ran);
	}
	else if (sscanf(command, "watchroom %d", &seconds) == 1 && player)
	{
		// Which code writes the cull result of the room the player is in? (layouts: see "!rooms")
		UInt8* scene = *(UInt8**)G(0x0116EFB8, 0x011F91C8);
		UInt8* graph = scene ? *(UInt8**)(scene + 0x1E0) : nullptr;
		int guard = 0;
		for (UInt8** node = graph ? *(UInt8***)(graph + 0x20) : nullptr; node && guard < 500 && !IsBadReadPtr(node, 12); node = (UInt8**)node[0], ++guard)
		{
			UInt8* room = node[2];
			UInt8* bound = room && !IsBadReadPtr(room, 0xB0) ? *(UInt8**)(room + 0xAC) : nullptr;
			UInt8* shape = bound && !IsBadReadPtr(bound, 0x10) ? *(UInt8**)(bound + 0x0C) : nullptr;
			if (!shape || IsBadReadPtr(shape, 0x24)) continue;
			float* c = (float*)(shape + 0x0C);
			if (fabsf(player->posX - c[0]) > c[3] || fabsf(player->posY - c[1]) > c[4] || fabsf(player->posZ + 60 - c[2]) > c[5]) continue;
			Log("  watchroom: room %p shape %p", room, shape);
			WatchAdd(shape + 8, 4, "room.cull");
			WatchStart();
			g_watchStopAt = GetTickCount() + seconds * 1000;
			break;
		}
	}
	else if (sscanf(command, "watchplayer %lx %lx %d", &offset, &length, &seconds) == 3 && player)
	{
		// Which code writes this part of the player object? e.g. "!watchplayer 5A8 4 8"
		WatchAdd((UInt8*)player + offset, length, "player");
		WatchStart();
		g_watchStopAt = GetTickCount() + seconds * 1000;
	}
	else if (sscanf(command, "watchcam %d", &seconds) == 1 && camera)
	{
		// Which code moves the camera each frame?
		UInt8* node = *(UInt8**)(camera + 0x18);
		LogTransform("camera local", camera, 0x34);
		LogTransform("camera world", camera, 0x68);
		const float* f = (const float*)(camera + 0xDC);
		Log("  frustum l %.3f r %.3f t %.3f b %.3f near %.1f far %.0f ortho %d", f[0], f[1], f[2], f[3], f[4], f[5], camera[0xF4]);
		WatchAdd(camera + 0x34, 0x34, "camera.local");
		WatchAdd(camera + 0x68, 0x34, "camera.world");
		WatchAdd(camera + 0xDC, 0x1C, "camera.frustum");
		if (node)
		{
			LogTransform("parent local", node, 0x34);
			WatchAdd(node + 0x34, 0x34, "parent.local");
		}
		WatchStart();
		g_watchStopAt = GetTickCount() + seconds * 1000;
	}
	else
		Log("unknown debug command or no camera: %s", command);
}

float ActorValue(TESObjectREFR* actor, UInt32 code)
{
	return ((Actor*)actor)->avOwner.Fn_03(G((void*)code, code));	// current value; checked in game for Health (16)
}

// The game's own condition functions, called through FOSE's command table by script name.
static GN(FOSECommandTableInterface, NVSECommandTableInterface)* g_commands = nullptr;
// FOSE before 1.3 beta 1 has no command table interface (its fose_whatsnew.txt): every condition read 0, so
// no fight was ever seen and fights stayed real time (an Epic player on FOSE 1.2, Nexus 2026-12-19). Then
// the exe's own table of script functions, which holds these vanilla ones (1.7.0.3: FOSE's CommandTable.cpp).
static const CommandInfo* GameCommand(const char* name)
{
#ifndef GAME_NV
	static_assert(sizeof(CommandInfo) == 0x28, "the exe's table entry");
	for (const CommandInfo* c = (const CommandInfo*)0x00F54B78; c < (const CommandInfo*)0x00F5A438; ++c)
		if (c->longName && !_stricmp(c->longName, name)) return c;
#endif
	return nullptr;
}
double Condition(const char* name, TESObjectREFR* ref, void* arg)
{
	static std::map<std::string, const CommandInfo*> cache;
	const CommandInfo*& info = cache[name];
	if (!info && g_commands) info = g_commands->GetByName(name);
	if (!info && !g_commands && (info = GameCommand(name)) != nullptr) Log("condition %s: from the game's own table (no command table from the script extender)", name);
	double result = 0;
	if (info && info->eval) info->eval(ref, arg, nullptr, &result);
	return result;
}

// ---- autoexec: console lines run once the main menu is up -------------------
// Lines of Data\FOSE\Plugins\isometric_autoexec.txt. "wait N" pauses N seconds
// (cell loads are asynchronous); lines starting with ';' are comments.
static FILE* g_autoexec = nullptr;
static DWORD g_autoexecResumeAt = 0;
static bool g_autoexecOpened = false;

static void AutoexecTick()
{
	if (!g_autoexecOpened)
	{
		// Not IsMenuVisible: FOSE's g_MenuVisibilityArray address reads constant garbage on this exe
		// (seen 2026-11-17). The start menu object exists from UI init until a game is entered.
		if (!InterfaceManager::GetSingleton() || !InterfaceManager::GetMenuByType(kMenuType_Start))
			return;
		g_autoexecOpened = true;
		g_autoexec = fopen((g_gameDir + PLUGIN_DIR "isometric_autoexec.txt").c_str(), "r");
		Log("main menu reached; autoexec %s", g_autoexec ? "found" : "not present");
		g_autoexecResumeAt = GetTickCount() + 1000;
	}
	if (GetTickCount() < g_autoexecResumeAt)
		return;
	if (!g_autoexec)
	{
		// More lines for a game that is running (tools/more.sh): isometric_more.txt is taken and run the same way.
		std::string more = g_gameDir + PLUGIN_DIR "isometric_more.txt", taken = more + ".run";
		g_autoexecResumeAt = GetTickCount() + 500;
		remove(taken.c_str());
		if (rename(more.c_str(), taken.c_str()) || !(g_autoexec = fopen(taken.c_str(), "r")))
			return;
	}

	char line[512];
	if (!fgets(line, sizeof(line), g_autoexec))
	{
		fclose(g_autoexec);
		g_autoexec = nullptr;
		Log("autoexec done");
		return;
	}
	line[strcspn(line, "\r\n")] = 0;
	if (!line[0] || line[0] == ';')
		return;

	int seconds = 0;
	if (sscanf(line, "wait %d", &seconds) == 1)
	{
		g_autoexecResumeAt = GetTickCount() + seconds * 1000;
		return;
	}
	Log("autoexec: %s", line);
	if (line[0] == '!')
		DebugCommand(line + 1);
	else
		RunConsoleLine(line);
}

// ---- main-thread tick --------------------------------------------------------
// shortcut: a 16 ms window timer, not a per-frame hook, so it is not frame-exact
// and stops while a modal dialog owns the pump. Replace with a main-loop or
// Present hook when the camera work (spike S1) needs per-frame timing.
// A watchdog for hangs: the game hung for good on the loading screen after the ending, with the mode on only
// (2026-11-25; not responding, no CPU use). If the frame stops for 15 s it logs once where the main thread
// waits: its instruction pointer and the return addresses on its stack.
static void LogStackIntoExe(const UInt32* sp, const char* tag, const UInt32* top, bool plugin);	// below, by the crash logger
static volatile DWORD g_lastBeat = 0;
static DWORD WINAPI Watchdog(LPVOID)
{
	bool told = false;
	for (;;)
	{
		Sleep(2000);
		if (!g_mainThread || !g_lastBeat) continue;
		if (GetTickCount() - g_lastBeat < 15000) { told = false; continue; }
		if (told) continue;
		told = true;
		// Every thread of the game but this one (the main thread first): which holds what the main one waits for.
		Log("watchdog: no frame for %lu s", (GetTickCount() - g_lastBeat) / 1000);
		std::vector<DWORD> ids = { g_mainThread };
		HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
		THREADENTRY32 te = { sizeof te };
		for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te))
			if (te.th32OwnerProcessID == GetCurrentProcessId() && te.th32ThreadID != GetCurrentThreadId() && te.th32ThreadID != g_mainThread) ids.push_back(te.th32ThreadID);
		CloseHandle(snap);
		for (DWORD id : ids)
		{
			HANDLE t = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, id);
			if (!t) continue;
			SuspendThread(t);
			CONTEXT c = {};
			c.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
			if (GetThreadContext(t, &c))
			{
				Log("watchdog: thread %lu%s at eip %08lX esp %08lX", id, id == g_mainThread ? " (main)" : "", c.Eip, c.Esp);
				LogStackIntoExe((const UInt32*)c.Esp, "hang stack", (const UInt32*)(c.Esp + 0x8000), true);
			}
			ResumeThread(t);
			CloseHandle(t);
		}
	}
}

// A yes/no setting of the game's ini held at a value for as long as asked; then the player's own comes back.
struct HeldSetting
{
	const char* name;
	UInt32 to;
	bool held = false;
	UInt32 was = 0;
	HeldSetting(const char* n, UInt32 t) : name(n), to(t) {}
	void Hold(bool hold)
	{
		Setting* setting = nullptr;
		if (hold == held || !GetIniSetting(name, &setting) || !setting) return;
		held = hold;
		if (hold) was = setting->data.uint & 0xFF ? 1 : 0;
		char line[96];
		sprintf(line, "setini \"%s\" %lu", name, hold ? to : was);
		RunConsoleLine(line);
		Log("mode: %s", line);
	}
};

// A load: every actor and object pointer is stale, and the cell is set up afresh after it.
static void ForgetWorld()
{
	CombatReset();
	ExploreReset();
	MinimapReset();
	OutlineReset();
	g_lookOn = false;
	RestoreCellLight();
	ClearGoal();
	g_setupCell = nullptr;
}

// The game's own loader. A quick load inside the same cell never shows the Loading menu to Tick, and the old
// fight went on against people who were gone; every load, whatever asked for it, comes through this one call.
static bool __fastcall LoadGameHook(void* saves, void*, void* file, UInt32 ignoreMissing)
{
	Log("a save is loaded");
	ForgetWorld();
	return ((bool (__thiscall*)(void*, void*, UInt32))G(0x006D08A0, 0x00847DF0))(saves, file, ignoreMissing);
}

static void InstallLoadHook()
{
	const UInt32 call = G(0x006D5811, 0x00850846);
	if (*(UInt8*)call == 0xE8 && call + 5 + *(SInt32*)(call + 1) == G(0x006D08A0, 0x00847DF0)) WriteRelCall(call, (UInt32)LoadGameHook);
	else Log("load hook NOT installed: unexpected code at %08X", call);
}

// With bInvalidateOlderFiles=0 in its Fallout.ini, as a fresh Fallout 3 has it, the game takes a file its archives have
// from there, and looks for pictures nowhere else: no bar and no quest tracker, and "PipOS Error -26 [File Not Found]"
// all over the Fallout 1 interface (xFaLL3NighTx, 2026-12-23). This mod's own files are taken from the Data folder all
// the same; every other file goes the game's way.
static int __fastcall LookForFile(void* finder, void*, char* path, UInt32 flags, UInt32 types)
{
	auto look = (int (__thiscall*)(void*, char*, UInt32, UInt32))G(0x00BC7A40, 0x00AFE220);
	const char* name = _strnicmp(path, "Data\\", 5) ? path : path + 5;
	if (!_strnicmp(name, "Textures\\Interface\\Isometric\\", 29) || !_stricmp(name, "Menus\\main\\hud_main_menu.xml"))
		if (int found = look(finder, path, 1, types)) return found;	// 1: not in the archives
	return look(finder, path, flags, types);
}

static void InstallFileHook()
{
	const UInt32 finder = G(0x00BC7D50, 0x00AFE0D0), look = G(0x00BC7A40, 0x00AFE220);	// FileFinder's GetFileLocation calls LookForFile
	for (UInt32 call = finder; call < finder + 0x150; ++call)
		if (*(UInt8*)call == 0xE8 && call + 5 + *(SInt32*)(call + 1) == look) { WriteRelCall(call, (UInt32)LookForFile); return; }
	Log("file hook NOT installed: unexpected code at %08X", finder);
}

static void Tick()
{
	if (!g_mainThread) { g_mainThread = GetCurrentThreadId(); CloseHandle(CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr)); }
	g_lastBeat = GetTickCount();
	MarkRunning();
	// Menu transitions in the log give tests a timeline (and prove MenuVisible on this exe).
	static const UInt32 watched[] = { kMenuType_Start, kMenuType_Loading, kMenuType_HUDMain, kMenuType_Message, kMenuType_Dialog,	// Dialog: tools/talk.sh stops clicking when the talk is over
		kMenuType_Inventory, kMenuType_Stats, kMenuType_Map, kMenuType_LevelUp,	// the Pip-Boy pages and the level-up page (it blocks saving)
		kMenuType_Quantity, kMenuType_Tutorial };	// "how many?", the first-time help
	static bool was[_countof(watched)];
	for (int i = 0; i < _countof(watched); ++i)
	{
		bool now = MenuVisible(watched[i]);
		if (now != was[i])
		{
			Log("menu %lX %s", watched[i], now ? "shown" : "hidden");
			if (now && watched[i] == kMenuType_Message) g_messageShownAt = GetTickCount();
			if (now && watched[i] == kMenuType_Loading) ForgetWorld();
		}
		was[i] = now;
	}
	// The Pip-Boy's pages (items, stats, map) are drawn on the 3D Pip-Boy, which the isometric camera
	// never looks at: the screen went blank. With the game's own setting "bUsePipboyMode:Pipboy" off
	// (its value byte is at 0x01077610, found through the name string) they are plain panels over the
	// view, but then the HUD and every other menu stop drawing. So it is off only while a page is open.
	static const UInt8 pipboyModeDefault = *(UInt8*)G(0x01077610, 0x011DB2D0);
	bool page = MenuVisible(kMenuType_Inventory) || MenuVisible(kMenuType_Stats) || MenuVisible(kMenuType_Map)
		|| MenuVisible(kMenuType_Repair);	// the game's own list of Pip-Boy pages (0x0061EAD0)
#ifdef GAME_NV
	page |= MenuVisible(kMenuType_ItemMod);	// a weapon's mods: drawn nowhere before (2026-12-21)
#endif
	// A message box over a page (fast travel's "Do you want to travel to ...?") is not drawn while the
	// setting is off: the page gives way to it while it is open.
	// So is the pause menu, which Esc opens over a page: drawn nowhere, the game looked stuck under the
	// page until Tab (Germantown police station, Canterbury Commons, 2026-12-03).
	// The same for "how many?" (dropping a stack, right button): drawn nowhere while the setting is off.
	// And for the help the game shows the first time a page is opened: unseen, it kept Tab from closing the Pip-Boy (2026-12-21).
	g_flatPipboy = (g_iso || Fo1()) && page && !MenuVisible(kMenuType_Message) && !MenuVisible(kMenuType_Start) && !MenuVisible(kMenuType_Quantity) && !MenuVisible(kMenuType_Tutorial);
	// A message box by itself (the add-ons' notices on leaving Vault 101, 2026-11-23) follows the pointer
	// too, so that the arrow does not jump to wherever the game's own cursor last was; the game draws its
	// cursor there, so the Windows one is not shown on top of it (g_gameCursorShown).
	g_pointerMenu = g_flatPipboy || (g_iso && (MenuVisible(kMenuType_Dialog) || MenuVisible(kMenuType_Message) || MenuVisible(kMenuType_Quantity) || MenuVisible(kMenuType_Tutorial)));	// not the terminal: its entries did not answer a copied pointer (tried 2026-11-24); it keeps the game's own cursor
	g_gameCursorShown = g_iso && MenuVisible(kMenuType_Message) && !page && !MenuVisible(kMenuType_Dialog);
	// The lock's torque is W, S, A or D (its help says so), and the mode disables Backward and the two
	// strafes for its own walking: only W turned a lock (Anchorage's Field Storage, 2026-11-25). Given
	// back while the lock-picking screen is open.
	bool wantLockKeys = g_iso && MenuVisible(kMenuType_LockPick);
	if (wantLockKeys != g_lockKeys)
	{
		g_lockKeys = wantLockKeys;
		if (g_lockKeys || g_iso)
			for (const char* line : g_lockKeys ? std::initializer_list<const char*>{ "EnableControl 1", "EnableControl 2", "EnableControl 3" }
				: std::initializer_list<const char*>{ "DisableControl 1" PLAYER_ONLY, "DisableControl 2" PLAYER_ONLY, "DisableControl 3" PLAYER_ONLY })
				RunConsoleLine(line);
		Log("lock: torque keys %s", g_lockKeys ? "given back" : "taken again");
	}
	*(UInt8*)G(0x01077610, 0x011DB2D0) = g_flatPipboy ? 0 : pipboyModeDefault;
	// World map clicks: the map fast-travels only if its picture did not move between the button going
	// down and coming up (MapMenu click handler 0x00667730, case 0x16: picture x, y against +0x110,
	// +0x114). Its own press handler (0x0065D280), which stores them, is not reached on the flat page,
	// so the stale values made every click count as a drag. Stored here on the press instead.
	static bool mapPressWas = false;
	bool mapPress = g_iso && MenuVisible(kMenuType_Map) && !MenuVisible(kMenuType_Message) && (GetAsyncKeyState(VK_LBUTTON) & 0x8000);
	if (mapPress && !mapPressWas)
	{
		UInt8* menu = (UInt8*)InterfaceManager::GetMenuByType(kMenuType_Map);
		Tile* picture = menu ? FindTile((Tile*)((Menu*)menu)->GN(tileMenu, tile), "MM_WorldMap_ParentImage", 0) : nullptr;
		Tile::Value* x = picture ? picture->GetValue(kTileValue_x) : nullptr;
		Tile::Value* y = picture ? picture->GetValue(kTileValue_y) : nullptr;
		if (x && y)
		{
			*(float*)(menu + G(0x110, 0x120)) = x->num;
			*(float*)(menu + G(0x114, 0x124)) = y->num;
		}
	}
	// The flat page's click never reaches the map's travel step either: on the release, over a marker
	// (+0xC4) on the world map tab (+0x70 == 0x1D) with the picture where it was on the press, that step
	// (the click handler with code 0x16) is called here; it asks "Do you want to travel to ...?" itself
	// and gives the game's reasons when travel is not allowed.
	if (!mapPress && mapPressWas && !MenuVisible(kMenuType_Message))
	{
		UInt8* menu = (UInt8*)InterfaceManager::GetMenuByType(kMenuType_Map);
		Tile* picture = menu ? FindTile((Tile*)((Menu*)menu)->GN(tileMenu, tile), "MM_WorldMap_ParentImage", 0) : nullptr;
		Tile::Value* x = picture ? picture->GetValue(kTileValue_x) : nullptr;
		Tile::Value* y = picture ? picture->GetValue(kTileValue_y) : nullptr;
		if (x && y && *(UInt32*)(menu + G(0x70, 0x80)) == G(0x1D, 0x21) && *(UInt32*)(menu + G(0xC4, 0xD4))
			&& x->num == *(float*)(menu + G(0x110, 0x120)) && y->num == *(float*)(menu + G(0x114, 0x124)))
		{
			Log("map: travel asked for marker %08X", *(UInt32*)(menu + G(0xC4, 0xD4)));
			// The second argument is the hovered marker's tile, as the game's own click passes it (case 4).
			((void (__thiscall*)(void*, UInt32, void*))G(0x00667730, 0x00796FD0))(menu, G(0x16, 0x1A), *(void**)(menu + G(0xC4, 0xD4)));
		}
	}
	mapPressWas = mapPress;
	// Dropping from the flat items page. On a PC the right button drops the item under the pointer, but the
	// game makes it Drop only while the Pip-Boy is in its 3D mode (InterfaceManager: key 0x80000008 becomes
	// button 11 then), which the flat page turns off: nothing could be dropped (CheerfulOptimist, Nexus,
	// 2026-12-17). The page's own Drop (click code 7 of 0x00654750) is pressed here; for a stack it asks
	// "how many?" itself.
	static bool dropPressWas = false;
	bool dropPress = g_flatPipboy && MenuVisible(kMenuType_Inventory) && !MenuVisible(kMenuType_Quantity)
		&& GetForegroundWindow() == g_hwnd && (GetAsyncKeyState(VK_RBUTTON) & 0x8000);
	if (dropPress && !dropPressWas)
		if (Menu* items = (Menu*)InterfaceManager::GetMenuByType(kMenuType_Inventory))
		{
			Log("drop: right button on the items page");	// vtable slot 3 (+0xC): HandleClick
			((void (__thiscall*)(Menu*, UInt32, Tile*))(*(void***)items)[3])(items, 7, FindTile((Tile*)items->GN(tileMenu, tile), "IM_DropButton", 6));
		}
	dropPressWas = dropPress;

	if (g_watchStopAt && GetTickCount() >= g_watchStopAt)
	{
		g_watchStopAt = 0;
		WatchStop();
	}
	TrackTick();
	NpcLogTick();
	PadTick();
	ModeTick();
	static bool tacticsAsked = false;
	if (g_wantTactics != tacticsAsked && CombatWalkBudget() < 0)
	{
		tacticsAsked = g_wantTactics;
		bool had = CombatTactics(g_wantTactics);
		Log("mode: tactics %s", g_tactics ? "on" : had ? "off" : "not to be had here");
	}
	if (g_actionMode != g_wantAction && CombatWalkBudget() < 0)	// not in the middle of a turn fight: everyone held would stay held
	{
		g_actionMode = g_wantAction;
		g_combatEnabled = !g_actionMode;
		Log("mode: fights %s", g_actionMode ? "in real time (action)" : "in turns");
	}
	// Action mode: no hit blur. The game smears the whole screen each time the player is hit, which in a real-time
	// fight seen from above is most of the time (user, 2026-12-19; 4 frames in 8 blurred with two raiders close,
	// none with it off). The player's own setting comes back with the turns, or with the mode off.
	static HeldSetting blur("bDoRadialBlur:Imagespace", 0);
	blur.Hold(g_iso && g_actionMode);
	// After two minutes without a key the game sends its camera round the character. From above nothing shows it, but
	// no Pip-Boy page opens until the player moves: the bar's INV, CHA, MAP and PIP were dead (2026-12-22).
	static HeldSetting idleCamera("bDisableAutoVanityMode:General", 1);
	idleCamera.Hold(g_iso);
	CombatTick();
	// Who is hit flinches by the game's physics, which goes wild on a fast clock: from three times the normal rate on,
	// those a blast did not kill shook from the waist up, 25 units a frame (CheerfulOptimist, 2026-12-26).
	static HeldSetting flinch("bRagdollFeedback:RagdollAnim", 0);
	flinch.Hold(g_clockRate > 1);
	LobTick();
	ExploreTick();
	MinimapTick();
	WatchConfig();
	OutlineTick();
	const std::string& hud = g_hudText[0].empty() ? g_hudText[1] : g_hudText[0];
	TalkTick();
	HudTick(hud);
	if (hud != g_hudShown)
	{
		g_hudShown = hud;
		SetWindowTextA(g_hwnd, hud.empty() ? "Fallout3" : ("Fallout3 - " + hud).c_str());
	}
	static bool rendererHooked = false;
	if (!rendererHooked) rendererHooked = InstallRendererHook(true);
	// The game hides the Windows cursor during play. Isometric mode needs it, so keep it shown
	// while the mode is on (ShowCursor counts per thread, and this runs on the window's thread).
	// shortcut: the plain Windows arrow; a drawn cursor that changes per action comes in Phase 3.
	// "DisableControl 4" (Attack) takes the left mouse button away from the game, menus included:
	// nothing in a menu could be clicked. So it is lifted while a menu is open.
	// Not on the release itself: given back in the frame the button came up, a press held half a second still
	// fired once in Fallout 3 (12/188 to 11/188; a 150 ms click did not), so the button must stay up a while.
	static DWORD buttonUpSince = 0;
	if (GetAsyncKeyState(VK_LBUTTON) & 0x8000) buttonUpSince = 0;
	else if (!buttonUpSince) buttonUpSince = GetTickCount();
	if (g_attackOnRelease && (g_iso || (buttonUpSince && GetTickCount() - buttonUpSince > 300)))
	{
		if (!g_iso) RunConsoleLine("EnableControl 4");
		g_attackOnRelease = false;
	}
	// F is the game's own camera switch too: it answered the same press after IsoOff had asked for first person,
	// and left the camera behind the player (New Vegas, 2 of 6 and 5 of 6 presses, 2026-12-21).
	static DWORD firstUpSince = 0;
	if (GetAsyncKeyState(g_config.keyFirstPerson) & 0x8000) firstUpSince = 0;
	else if (!firstUpSince) firstUpSince = GetTickCount();
	if (g_firstOnRelease && (g_iso || (firstUpSince && GetTickCount() - firstUpSince > 100)))
	{
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!g_iso && player && player->bThirdPerson)
		{
			((bool (__thiscall*)(PlayerCharacter*, char))G(0x00775430, 0x00950110))(player, 1);
			Log("mode: the game's own camera switch put third person back; first person asked for again");
		}
		g_firstOnRelease = false;
	}
	bool blockAttack = !MenuMode();
	if (g_iso && blockAttack != g_attackBlocked) RunConsoleLine(blockAttack ? "DisableControl 4" PLAYER_ONLY : "EnableControl 4");
	g_attackBlocked = blockAttack;
	// Space ends the turn in a fight and jumps outside one (CheerfulOptimist, 2026-12-24); the press that ended the last turn does not jump.
	bool blockJump = CombatWalkBudget() >= 0 || (g_jumpBlocked && (GetAsyncKeyState(VK_SPACE) & 0x8000));
	if (g_iso && blockJump != g_jumpBlocked) RunConsoleLine(blockJump ? "DisableControl 12" PLAYER_ONLY : "EnableControl 12");
	g_jumpBlocked = blockJump;
	bool wantCursor = (g_iso && g_isoOrthoWidth > 0 && (!MenuMode() || (g_pointerMenu && !g_gameCursorShown))) || (g_flatPipboy && !g_iso);	// other menus draw their own cursor
	CURSORINFO info = { sizeof(info) };
	bool showing = GetCursorInfo(&info) && (info.flags & CURSOR_SHOWING);
	if (wantCursor && !showing)
		for (int i = 0; i < 16 && ShowCursor(TRUE) < 0; ++i) {}
	// Set here every tick as well as on WM_SETCURSOR: that message did not arrive in a test with the
	// pointer moved by SendInput (2026-11-23), and the pointer stayed whatever it last was.
	if (wantCursor && GetCursor() != OwnCursor()) SetCursor(OwnCursor());
	if (wantCursor != g_cursorWanted)
	{
		if (!wantCursor)
			for (int i = 0; i < 16 && ShowCursor(FALSE) >= 0; ++i) {}
		g_cursorWanted = wantCursor;
		Log("cursor %s (was showing: %d)", wantCursor ? "wanted" : "released", showing);
		// Why: the mode's state and the menus the game has open.
		std::string open;
		char one[8];
		for (UInt32 type = kMenuType_Min; type <= kMenuType_Max; ++type)
			if (MenuVisible(type)) { sprintf(one, " %lX", type); open += one; }
		Log("cursor:   mode %d, view width %.0f, menus open:%s", g_iso, g_isoOrthoWidth, open.c_str());
		// The game's menu mode (0x00619160) is the interface manager's +0xC not 1, or the object at 0x0107A81C
		// (its update at 0x006F3F70, switched on by the byte at 0x0107A820) busy: +0x34 = -1 and one of +8, +9,
		// +0x38. A pause after attacks took the pointer with no menu open (user, 2026-12-16): which of them.
		UInt8* manager = *(UInt8**)G(0x01075B24, 0x011D8A80);
#ifdef GAME_NV
		Log("cursor:   menu mode %d: interface +0xC %d", (int)MenuMode(), manager ? *(int*)(manager + 0xC) : -99);	// no such second object in New Vegas
#else
		UInt8* other = *(UInt8**)0x0107A81C;
		Log("cursor:   menu mode %d: interface +0xC %d; 0x0107A820 %d, object %p%s", (int)MenuMode(), manager ? *(int*)(manager + 0xC) : -99,
			*(UInt8*)0x0107A820, other, other ? "" : " (none)");
		if (other) Log("cursor:   object +8 %d +9 %d +0x34 %d +0x38 %d; window in front %d", other[8], other[9], *(int*)(other + 0x34), other[0x38], GetForegroundWindow() == g_hwnd);
#endif
	}
	// shortcut: Forward is held through FOSE's HoldKey script command (scancode 17 = W), which
	// assumes the default binding. Call the engine's movement input directly in Phase 2.
	if (g_iso && g_wantForward != g_forwardHeld)
	{
		g_forwardHeld = g_wantForward;
		RunConsoleLine(g_forwardHeld ? "HoldKey 17" : "ReleaseKey 17");
	}
	// Action mode's stance moves by Forward, Backward and the strafes, each as wanted. DisableControl shuts
	// out a held key too (2026-12-19: no HoldKey, TapKey or TapControl moved the player with the control off),
	// so one that is wanted is switched on and its key held (S, A, D; W above), and one that is not is switched
	// off: the key the player really has down means a screen direction, and must not count as a move of its own.
	// Outside the stance: Forward on, the others off, as IsoSetup leaves them.
	static int controlsOn = 1, keysHeld = 0;	// bit n = control n
	int wantOn = !g_iso ? controlsOn | 1 : g_actionStance ? (g_wantForward ? 1 : 0) | g_wantStrafe << 1 : g_tactics && CombatWalkBudget() >= 0 && !g_wantForward ? 0 : 1;	// a tactics fight: W moves the view
	int wantHeld = g_iso ? g_wantStrafe << 1 : 0;
	static const int scan[] = { 17, 31, 30, 32 };
	for (int n = 0; n < 4; ++n)
	{
		char line[24];
		if (((wantOn ^ controlsOn) >> n) & 1) { sprintf(line, (wantOn >> n) & 1 ? "EnableControl %d" : "DisableControl %d" PLAYER_ONLY, n); RunConsoleLine(line); }
		if (((wantHeld ^ keysHeld) >> n) & 1) { sprintf(line, "%sKey %d", (wantHeld >> n) & 1 ? "Hold" : "Release", scan[n]); RunConsoleLine(line); }
	}
	controlsOn = g_iso ? wantOn : 1;	// the mode off: IsoOff gave the others back, and IsoSetup takes them again
	keysHeld = wantHeld;
	AutoexecTick();
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
	static bool timerSet = false;
	if (!timerSet)
	{
		timerSet = true;
		SetTimer(hwnd, kTimerId, 16, nullptr);	// must be called on the window's own thread
		Log("tick timer set on thread %lu", GetCurrentThreadId());
	}
	if (g_keepActive && ((msg == WM_ACTIVATEAPP && !wp) || (msg == WM_ACTIVATE && LOWORD(wp) == WA_INACTIVE) || msg == WM_KILLFOCUS))
		return 0;
	if (msg == WM_TIMER && wp == kTimerId)
	{
		Tick();
		return 0;
	}
	if (msg == WM_MOUSEWHEEL && g_iso && g_isoBaseWidth > 0 && !MenuMode())
	{
		UInt8* input = *(UInt8**)G(0x011795C4, 0x011F35CC);
		bool hasDiMouse = input && !IsBadReadPtr(input + 0x30, 4) && *(void**)(input + 0x30) != nullptr;
		if (!hasDiMouse)
		{
			NudgeZoom((float)GET_WHEEL_DELTA_WPARAM(wp) / 120.0f);
			return 0;
		}
	}
	if (g_iso && g_config.keyHighlight == VK_MENU && msg == WM_SYSCOMMAND && (wp & 0xFFF0) == SC_KEYMENU)
		return 0;
	if (g_iso && g_config.keyHighlight == VK_MENU && (msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP) && wp == VK_MENU)
		return 0;
	if (msg == WM_SETCURSOR && g_cursorWanted && LOWORD(lp) == HTCLIENT)
	{
		SetCursor(OwnCursor());
		return TRUE;
	}
	return IsWindowUnicode(hwnd) ? CallWindowProcW(g_oldWndProc, hwnd, msg, wp, lp)
								 : CallWindowProcA(g_oldWndProc, hwnd, msg, wp, lp);
}

// The game's own window, by its class. Any visible window of the process used to do: another plugin's window
// shown first (a console, a splash) then got the tick timer instead, and the mode never ran while the
// dll had loaded ("not running" box with nvse.log saying it loaded, Nexus 2026-12-19). out[1] != 0 takes any.
static BOOL CALLBACK FindGameWindow(HWND hwnd, LPARAM out)
{
	DWORD pid = 0;
	GetWindowThreadProcessId(hwnd, &pid);
	if (pid != GetCurrentProcessId() || !IsWindowVisible(hwnd))
		return TRUE;
	char cls[64] = "";
	GetClassNameA(hwnd, cls, sizeof(cls));
	if (!((HWND*)out)[1] && strcmp(cls, G("Fallout3", "Fallout: New Vegas")))
	{
		static HWND told = nullptr;
		if (told != hwnd) { told = hwnd; Log("window %p class '%s' is not the game's, skipped", hwnd, cls); }
		return TRUE;
	}
	*(HWND*)out = hwnd;
	return FALSE;
}

static DWORD WINAPI HookWindowThread(LPVOID)
{
	HWND found[2] = {};	// the window; nonzero second: take any visible one
	for (int n = 0; !found[0]; ++n)
	{
		Sleep(100);
		found[1] = (HWND)(n >= 200);	// after 20 s without the game's class (renamed by some mod?): the old way
		EnumWindows(FindGameWindow, (LPARAM)found);
	}
	HWND hwnd = found[0];
	char cls[64] = "";
	GetClassNameA(hwnd, cls, sizeof(cls));
	Log("game window %p class '%s'", hwnd, cls);
	g_hwnd = hwnd;
	g_oldWndProc = (WNDPROC)(IsWindowUnicode(hwnd)
		? SetWindowLongPtrW(hwnd, GWLP_WNDPROC, (LONG_PTR)WndProc)
		: SetWindowLongPtrA(hwnd, GWLP_WNDPROC, (LONG_PTR)WndProc));
	return 0;
}

// ---- exit and crash trace ----------------------------------------------------
// Logs values on the current stack that look like return addresses into the game exe.
// The exe has no frame pointers, so this is a scan, not a walk: expect some stale entries.
// Return addresses on a stack from sp up (top: the stack's base; null = this thread's), into the exe's code
// or, with plugin set, into this plugin's code too.
static void LogStackIntoExe(const UInt32* sp, const char* tag, const UInt32* top, bool plugin)
{
	auto code = [](const UInt8* base, UInt32* lo, UInt32* hi) {
		const IMAGE_NT_HEADERS* nt = (const IMAGE_NT_HEADERS*)(base + ((const IMAGE_DOS_HEADER*)base)->e_lfanew);
		*lo = (UInt32)base + nt->OptionalHeader.BaseOfCode;
		*hi = *lo + nt->OptionalHeader.SizeOfCode;
	};
	UInt32 lo, hi, plo = 0, phi = 0;
	code((const UInt8*)GetModuleHandle(nullptr), &lo, &hi);
	HMODULE self = nullptr;
	if (plugin && GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)&LogStackIntoExe, &self)) code((const UInt8*)self, &plo, &phi);
	if (!top) top = (const UInt32*)((NT_TIB*)NtCurrentTeb())->StackBase;
	for (int n = 0; sp < top && n < 48 && !IsBadReadPtr(sp, 4); ++sp)
	{
		UInt32 v = *sp;
		if (v >= plo + 8 && v < phi) { Log("  %s %08lX (plugin +%lX)", tag, v, v - (UInt32)self); ++n; continue; }
		if (v < lo + 8 || v >= hi) continue;
		const UInt8* p = (const UInt8*)v;
		if (p[-5] == 0xE8 || (p[-6] == 0xFF && p[-5] == 0x15) || p[-2] == 0xFF || p[-3] == 0xFF)
		{
			Log("  %s %08lX", tag, v);
			++n;
		}
	}
}

// FOSE's prefix pins _WIN32_WINNT to Windows 2000, which hides this XP-era declaration.
extern "C" __declspec(dllimport) PVOID WINAPI AddVectoredExceptionHandler(ULONG first, LONG (CALLBACK* handler)(EXCEPTION_POINTERS*));

static LONG CALLBACK CrashLogger(EXCEPTION_POINTERS* e)
{
	if (WatchHandle(e))
		return EXCEPTION_CONTINUE_EXECUTION;
	static int count = 0;
	const EXCEPTION_RECORD* r = e->ExceptionRecord;
	if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && count++ < 3)
	{
		// Which module the fault is in, as module+offset (one at 734E4F96 outside the exe, 2026-11-25).
		HMODULE module = nullptr;
		char path[MAX_PATH] = "?";
		if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)r->ExceptionAddress, &module))
			GetModuleFileNameA(module, path, sizeof path);
		const char* name = strrchr(path, '\\') ? strrchr(path, '\\') + 1 : path;
		Log("access violation at eip %08lX (%s+%lX) %s address %08lX", (UInt32)r->ExceptionAddress, name,
			(UInt32)r->ExceptionAddress - (UInt32)module, r->ExceptionInformation[0] ? "writing" : "reading", (UInt32)r->ExceptionInformation[1]);
		LogStackIntoExe((const UInt32*)e->ContextRecord->Esp, "crash stack", nullptr, false);
	}
	return EXCEPTION_CONTINUE_SEARCH;
}

BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID processEnding)
{
	if (reason == DLL_PROCESS_DETACH && processEnding)
	{
		Log("process exiting on thread %lu", GetCurrentThreadId());
		if (!g_autoexecOpened)	// quit before the main menu: record who called exit
			LogStackIntoExe((const UInt32*)_AddressOfReturnAddress(), "exit stack", nullptr, false);
	}
	return TRUE;
}

// ---- FOSE entry points -------------------------------------------------------
extern "C" {

// One build per game: FOSE's entry points for Fallout 3 1.7.0.3, xNVSE's for New Vegas 1.4.0.525.
#ifdef GAME_NV
#define SE_INTERFACE NVSEInterface
#define SE_PLUGIN(name) NVSEPlugin_##name
#define SE_VERSION nvseVersion
#define SE_RUNTIME RUNTIME_VERSION
#else
#define SE_INTERFACE FOSEInterface
#define SE_PLUGIN(name) FOSEPlugin_##name
#define SE_VERSION foseVersion
#define SE_RUNTIME FALLOUT_VERSION
#endif

__declspec(dllexport) bool SE_PLUGIN(Query)(const SE_INTERFACE* se, PluginInfo* info)
{
	info->infoVersion = PluginInfo::kInfoVersion;
	info->name = "isometric";
	info->version = kPluginVersion;
	// Every engine address in this plugin is for this one exe build.
	return !se->isEditor && se->runtimeVersion == SE_RUNTIME;
}

__declspec(dllexport) bool SE_PLUGIN(Load)(const SE_INTERFACE* se)
{
	// The game folder. FOSEInterface::GetRuntimeDirectory came with FOSE 1.3: on an older FOSE that slot is past the
	// end of its interface, and calling it crashed Load ("disabled, fatal error occurred while loading plugin", a
	// GOG player's fose.log, Nexus 2026-12-18), so there the paths are relative to the working folder, the game's.
	// Not the exe's path from GetModuleFileName: that, at load, is what BitDefender's Gen:Variant.Jaik heuristic
	// took for malware in 0.1.6 and 0.1.6.1, and Nexus quarantined them (VirusTotal, 2026-12-19).
	const char* dir = G(se->SE_VERSION >= 0x01030020, true) ? se->GetRuntimeDirectory() : nullptr;	// FOSE 1.3 beta 2
	g_gameDir = dir ? dir : "";
	g_log = fopen((g_gameDir + "isometric.log").c_str(), "w");
	Log("isometric v%lu loaded (%s); script extender %08lX runtime %08lX imagebase %p",
		kPluginVersion, G("Fallout 3", "New Vegas"), se->SE_VERSION, se->runtimeVersion, GetModuleHandle(nullptr));

	AddVectoredExceptionHandler(1, CrashLogger);
	ApplySkin(g_gameDir);
	Fo1Install();
	InstallCameraHook();
	InstallProjectileHook();
	InstallLoadHook();
	InstallFileHook();
	InstallPadHook();
	g_commands = (GN(FOSECommandTableInterface, NVSECommandTableInterface)*)se->QueryInterface(kInterface_CommandTable);
#ifdef ISO_TEST_NO_COMMAND_TABLE
	g_commands = nullptr;	// test build only: as an older FOSE
#endif
	if (!g_commands) Log("no command table from the script extender (FOSE before 1.3 beta 1?): conditions from the game's own table");
	LoadConfig();
	CloseHandle(CreateThread(nullptr, 0, HookWindowThread, nullptr, 0, nullptr));
	return true;
}

}
