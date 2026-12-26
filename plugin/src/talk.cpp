// Talking heads. Fallout 1 showed its important characters as animated faces in a window above the
// dialogue. Here the game's own face, expressions and lip-sync do that: while the player talks with a
// major character, the world camera moves to a close-up of that character's face (TalkCamera, used
// by the camera hook in main.cpp), framed above the game's own dialogue text.
// Major = has a voice of its own: a voice type whose editor id contains "Unique" (61 NPCs in
// Fallout3.esm: Moira Brown, Three Dog, Lucas Simms, Dad, Amata, ...), the fully voiced characters,
// as Fallout 1's heads were. Everyone else is talked to in the isometric view as before.
#include "iso.h"
#include "fose/GameMenus.h"
#include "fose/GameInterface.h"
#include "fose/GameTiles.h"
#include <string>
#include <algorithm>

// Where the face goes, in interface units (the screen is 960 high): centred across, from y 40 to 560,
// above the game's dialogue text at the bottom of the screen.
static const float kWindowTop = 40, kWindowBottom = 560;
// Fallout 1's heads look straight at the player: the camera is where the player's eyes would be, on
// the line from the character's face to the player, at the face's height (the character turns its
// head to the player, so it looks into the camera). A long lens, as in a portrait.
// The full Fallout 1 interface has the face in its talking screen's picture tube instead (tools/fo1_menus.py's
// dialog(), fo1_art.py's talk_top()): y 14 to 428, its middle 5 right of the screen's.
static const float kTubeTop = 14, kTubeBottom = 428, kTubeAcross = 5;
static const float kDistance = 140;		// camera to face, game units
static const float kVisible = 21;		// game units of height shown in the window: the head (about 16) fills
										// three quarters of it, the shoulders just show, as in Fallout 1
static const float kAimUp = 7;			// the point aimed at, above the head bone's origin (the face's middle is
										// about 9 up, so the face sits a little above the window's middle)

static TESObjectREFR* g_talkTo = nullptr;	// the major character being talked to; null = no head shown
static TESObjectREFR* g_talkNext = nullptr;	// one whose head is shown once they have turned to the player
static DWORD g_talkBegan = 0, g_talkStill = 0;	// since when, and since when they have not turned
static float g_talkYaw = 0;

// The voice type (TESActorBaseData at +0x30 of the base form, its voice type at +0x20) and that
// type's editor id, a string at +0x1C of BGSVoiceType.
static const char* VoiceName(TESObjectREFR* actor)
{
	TESForm* base = actor->baseForm;
	if (!base || base->typeID != kForm_NPC) return nullptr;
	UInt8* voice = *(UInt8**)((UInt8*)base + 0x50);
	if (!voice || IsBadReadPtr(voice, 0x24)) return nullptr;
	const char* name = *(const char**)(voice + 0x1C);
	return name && !IsBadStringPtrA(name, 64) ? name : nullptr;
}

// The pointer in interface units (960 high), or false.
static bool Pointer(float* x, float* y)
{
	POINT cursor;
	RECT client;
	if (!GetCursorPos(&cursor) || !ScreenToClient(g_hwnd, &cursor) || !GetClientRect(g_hwnd, &client) || client.bottom <= 0) return false;
	*x = cursor.x * 960.0f / client.bottom;
	*y = cursor.y * 960.0f / client.bottom;
	return true;
}

// The text of the topic under the pointer: the list item the game marks "mouseover".
static std::string HoveredTopic(Tile* branch)
{
	static UInt32 mouseover = Tile::TraitNameToID("mouseover");
	Tile* list = branch->GetChild("DM_TopicList");
	if (!list || Trait(list, kTileValue_visible) == 0) return "";
	for (tList<Tile::ChildNode>::Iterator it = list->childList.Begin(); !it.End(); ++it)
	{
		Tile* item = *it ? it->child : nullptr;
		Tile::Value* over = item ? item->GetValue(mouseover) : nullptr;
		Tile::Value* text = over && over->num != 0 ? item->GetValue(kTileValue_string) : nullptr;
		if (text && text->str) return text->str;
	}
	return "";
}

// For the tests: the replies on offer, top to bottom, logged when they change ("talk: replies: 1) ... | 2) ...").
static void LogReplies(Tile* branch)
{
	static std::string last;
	Tile* list = branch ? branch->GetChild("DM_TopicList") : nullptr;
	std::vector<std::pair<float, std::string>> rows;
	if (list && Trait(list, kTileValue_visible) != 0)
		for (tList<Tile::ChildNode>::Iterator it = list->childList.Begin(); !it.End(); ++it)
		{
			Tile* item = *it ? it->child : nullptr;
			Tile::Value* text = item ? item->GetValue(kTileValue_string) : nullptr;
			Tile::Value* index = item ? item->GetValue(kTileValue_listindex) : nullptr;
			if (text && text->str && text->str[0] && index && index->num >= 0) rows.push_back({ index->num, text->str });
		}
	std::sort(rows.begin(), rows.end());
	std::string now;
	for (size_t i = 0; i < rows.size(); ++i) now += (i ? " | " : "") + std::to_string(i + 1) + ") " + rows[i].second.substr(0, 60);
	if (now == last) return;
	last = now;
	if (!now.empty()) Log("talk: replies: %s", now.c_str());
}

// For the tests: the reply picked, logged when the player clicks one.
static void ChoiceTick(Tile* branch)
{
	LogReplies(branch);
	static bool downWas = false;
	bool down = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
	bool pressed = down && !downWas;
	downWas = down;
	std::string topic = pressed && branch ? HoveredTopic(branch) : "";
	if (!topic.empty()) Log("talk: chose \"%.100s\"", topic.c_str());
}

// Whether the player stands within 45 degrees of the way someone faces: well inside the 60 of CurrentShot, which measures from the head.
static bool FacesPlayer(TESObjectREFR* ref)
{
	PlayerCharacter* player = PlayerCharacter::GetSingleton();
	float x = player->posX - ref->posX, y = player->posY - ref->posY;
	return sinf(ref->rotZ) * x + cosf(ref->rotZ) * y >= 0.7f * sqrtf(x * x + y * y);
}

// One who has their back to the player turns round as the talk begins, and the head window's camera, in front of the
// face, went round with them: the room spun behind the head (CheerfulOptimist, 2026-12-26). So the head comes up once
// they face the player, or have stood still for a while (Doc Mitchell at his desk never turns); the world is seen until then.
static void HeadWindow()
{
	if (!g_talkNext) return;
	DWORD now = GetTickCount();
	if (fabsf(remainderf(g_talkNext->rotZ - g_talkYaw, 6.2831853f)) > 0.02f) { g_talkYaw = g_talkNext->rotZ; g_talkStill = now; }
	if (!FacesPlayer(g_talkNext) && now - g_talkStill < 600 && now - g_talkBegan < 3000) return;
	Log("talk: head window opens after %lu ms", now - g_talkBegan);
	g_talkTo = g_talkNext;
	g_talkNext = nullptr;
	if (UInt8* body = SceneNode(PlayerCharacter::GetSingleton())) *(UInt32*)(body + 0x30) |= 1;
}

void TalkTick()
{
	// The Pip-Boy blurs the world behind its pages (image space modifier PipBackgroundFX, 00096389): taken off for
	// the figure in the inventory, which has to be sharp.
	static bool figureWas = false;
	bool figure = FigureShown();
	if (figure && !figureWas) RunConsoleLine("rimod 00096389");
	if (figure) FigureTurn();
	figureWas = figure;
	static TESObjectREFR* partnerWas = nullptr;
	// Who the conversation is with: +0x80 of the dialogue menu object (its update, 0x0063F060, turns
	// the player's view to that actor every frame), from the start of the conversation to its end.
	UInt8* menu = g_iso && MenuVisible(kMenuType_Dialog) ? (UInt8*)InterfaceManager::GetMenuByType(kMenuType_Dialog) : nullptr;
	TESObjectREFR* partner = menu && !IsBadReadPtr(menu, 0x84) ? *(TESObjectREFR**)(menu + 0x80) : nullptr;
	if (partner && (IsBadReadPtr(partner, 0x60) || !partner->baseForm)) partner = nullptr;
	// What the NPC says: the reply text (DM_SpeakerText of the dialogue menu), logged when it changes,
	// so that tests can see a conversation move on.
	static std::string said;
	Tile* root = menu ? (Tile*)((Menu*)menu)->GN(tileMenu, tile) : nullptr;
	Tile* branch = root ? root->GetChild("NOGLOW_BRANCH") : nullptr;
	Tile* reply = branch ? branch->GetChild("DM_SpeakerText") : nullptr;
	Tile::Value* text = reply ? reply->GetValue(kTileValue_string) : nullptr;
	std::string now = text && text->str ? text->str : "";
	if (now != said && !now.empty()) Log("talk: says \"%.100s\"", now.c_str());
	said = now;
	ChoiceTick(branch);
	// The Fallout 1-style add-on's console under the head has a screen about 990 wide: the game's text box
	// (1080; the reply and the replies are laid out from it) is narrowed to fit it while the head is up.
	if (Tile* back = branch ? branch->GetChild("DM_TextBackground") : nullptr)
	{
		float width = (g_talkTo || g_talkNext) && Classic() ? 970.0f : 1080.0f;
		if (Trait(back, kTileValue_width) != width) SetNumber(back, kTileValue_width, width);
	}
	if (partner == partnerWas) { HeadWindow(); return; }
	partnerWas = partner;
	g_talkNext = nullptr;
	// The player's own body is not drawn while a head is up: the camera stands where its head is.
	UInt8* body = SceneNode(PlayerCharacter::GetSingleton());
	if (g_talkTo && body) *(UInt32*)(body + 0x30) &= ~1u;
	if (g_talkTo) Log("talk: head window closed");
	g_talkTo = nullptr;
	if (!partner) return;
	const char* voice = VoiceName(partner);
	bool major = voice && strstr(voice, "Unique");
	Log("talk: talking with %08X %s, voice %s%s", partner->refID, RefName(partner), voice ? voice : "(none found)",
		major ? ": head window" : "");
	if (major)
	{
		g_talkNext = partner;
		g_talkBegan = g_talkStill = GetTickCount();
		g_talkYaw = partner->rotZ;
		HeadWindow();
	}
}

bool TalkActive() { return g_talkTo != nullptr; }

// What the camera shows and where on screen: the talking head.
// aim: the point looked at; from: the direction the camera stands in, seen from aim (flat);
// distance, visible (units of height shown in the window), window top and bottom (interface units,
// 960 high) and its middle across (units right of the screen's middle).
// clear: how far in front of what is aimed at things are still drawn; anything nearer the camera is
// cut away by the near plane (in a cramped room a shelf or a machine would hide the figure). depth:
// how far behind it things are still drawn (the far plane); beyond, black.
struct Shot { float aim[3], from[2], distance, visible, top, bottom, across, clear, depth; };

// Fallout 1's inventory showed the character standing and turning: with the full Fallout 1 interface the camera films
// the player full length while the item page is open, going slowly round, framed in the page's middle screen
// (tools/fo1_menus.py's inventory(): that screen is 226 high from y 70, its middle 91 left of the page's).
static const float kFigureDistance = 220, kFigureVisible = 150, kFigureTurn = 0.5f;	// radians a second
static const float kFigureTop = 70, kFigureBottom = 296, kFigureAcross = -91;

// (The game holds first person while the Pip-Boy is up; main.cpp's ShowBodyInTalk draws the body anyway.)
bool FigureShown() { return Fo1() && g_iso && !g_talkTo && MenuVisible(kMenuType_Inventory); }

static bool CurrentShot(Shot* shot)
{
	PlayerCharacter* player = PlayerCharacter::GetSingleton();
	if (!player) return false;
	// The last shot of this talk: kept when the head bone is not found for a frame or two (the window showed the
	// isometric view for a moment during a reply of Doc Mitchell's, New Vegas, 2026-12-18).
	static TESObjectREFR* lastOf = nullptr;
	static Shot last;
	if (FigureShown())
	{
		float yaw = player->rotZ + GetTickCount() / 1000.0f * kFigureTurn;
		*shot = { { player->posX, player->posY, player->posZ + 64 }, { sinf(yaw), cosf(yaw) },
			kFigureDistance, kFigureVisible, kFigureTop, kFigureBottom, kFigureAcross, 60, 50 };	// on black, as in Fallout 1
		return true;
	}
	if (!g_talkTo) { lastOf = nullptr; return false; }
	UInt8* head = FindBone(SceneNode(g_talkTo), "Bip01 Head");
	const float* bone = head ? (const float*)(head + 0x8C) : nullptr;
	float toPlayer[2] = { bone ? player->posX - bone[0] : 0, bone ? player->posY - bone[1] : 0 };
	float length = sqrtf(toPlayer[0] * toPlayer[0] + toPlayer[1] * toPlayer[1]);
	if (!bone || length < 1)
	{
		if (lastOf != g_talkTo) return false;
		*shot = last;
		return true;
	}
	float from[2] = { toPlayer[0] / length, toPlayer[1] / length };
	// A character that does not turn to the player showed the back of its head (Doc Mitchell at his desk,
	// New Vegas, 2026-12-18): with the player more than 60 degrees off the way it faces, the camera stands in
	// front of it instead.
	float facing[2] = { sinf(g_talkTo->rotZ), cosf(g_talkTo->rotZ) };
	if (facing[0] * from[0] + facing[1] * from[1] < 0.5f) { from[0] = facing[0]; from[1] = facing[1]; }
	*shot = { { bone[0], bone[1], bone[2] + kAimUp }, { from[0], from[1] },
		kDistance, kVisible, Fo1() ? kTubeTop : kWindowTop, Fo1() ? kTubeBottom : kWindowBottom, Fo1() ? kTubeAcross : 0, 40, 20000 };
	last = *shot;
	lastOf = g_talkTo;
	return true;
}

bool TalkCamera(float pos[3], float dir[3], float right[3], float up[3])
{
	Shot shot;
	if (!CurrentShot(&shot)) return false;
	pos[0] = shot.aim[0] + shot.from[0] * shot.distance;
	pos[1] = shot.aim[1] + shot.from[1] * shot.distance;
	pos[2] = shot.aim[2];	// level with what it looks at
	float length = 0;
	for (int i = 0; i < 3; ++i) { dir[i] = shot.aim[i] - pos[i]; length += dir[i] * dir[i]; }
	length = sqrtf(length);
	for (int i = 0; i < 3; ++i) dir[i] /= length;
	float flat = sqrtf(dir[0] * dir[0] + dir[1] * dir[1]);
	right[0] = dir[1] / flat; right[1] = -dir[0] / flat; right[2] = 0;
	up[0] = right[1] * dir[2] - right[2] * dir[1];	// right x dir, as the isometric camera's axes are
	up[1] = right[2] * dir[0] - right[0] * dir[2];
	up[2] = right[0] * dir[1] - right[1] * dir[0];
	return true;
}

// A perspective frustum (tangents at distance 1) that shows `visible` units of height in the window
// and puts what is aimed at in the window's middle rather than the screen's: an off-centre frustum.
bool TalkFrustum(float heightOverWidth, float* left, float* right, float* top, float* bottom, float* nearPlane, float* farPlane)
{
	Shot shot;
	if (!CurrentShot(&shot)) return false;
	*nearPlane = shot.distance - shot.clear;
	*farPlane = shot.distance + shot.depth;
	float half = shot.visible / 2 * 960 / (shot.bottom - shot.top) / shot.distance;	// the whole screen's half height
	float middle = 1 - (shot.top + shot.bottom) / 960;	// the window's middle, -1 (bottom) to 1 (top)
	float across = shot.across * heightOverWidth / 480;	// and across, -1 (left) to 1 (right)
	*top = half * (1 - middle);
	*bottom = -half * (1 + middle);
	*right = half / heightOverWidth * (1 - across);
	*left = -half / heightOverWidth * (1 + across);
	return true;
}
