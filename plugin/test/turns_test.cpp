// Self-check for TurnScheduler. Built and run with the plugin; a failed check stops the build.
#include "../src/turns.h"
#include "../src/zoom.h"
#include "../src/action.h"
#include "../src/letters.h"
#include <cstdio>
#include <cstdlib>

#define CHECK(x) do { if (!(x)) { printf("turns_test FAILED line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

int nav_test();	// nav_test.cpp
int tactics_test();	// tactics_test.cpp

static Combatant C(unsigned id, int team, int sequence, float ap) { return { id, team, sequence, ap, 0, false }; }

int main()
{
	TurnScheduler t;

	// Order: sequence first, player's side wins ties, AP filled.
	t.Begin({ C(10, 1, 12, 7), C(1, 0, 12, 8), C(11, 1, 14, 6) });
	CHECK(t.Active() && t.Round() == 1);
	CHECK(t.Current()->id == 11 && t.Current()->ap == 6);
	t.EndTurn();
	CHECK(t.Current()->id == 1);
	t.EndTurn();
	CHECK(t.Current()->id == 10);

	// Spending: clamps at zero, marks the turn spent.
	t.Spend(3);
	CHECK(t.Current()->ap == 4 && !t.TurnSpent());
	t.Spend(100);
	CHECK(t.Current()->ap == 0 && t.TurnSpent());

	// New round refills everyone.
	t.EndTurn();
	CHECK(t.Round() == 2 && t.Current()->id == 11 && t.Current()->ap == 6);
	CHECK(t.Find(10)->ap == 7);

	// The last member of a side dies out of turn: the fight is over at once.
	t.Kill(1);
	CHECK(t.Over() && !t.Active() && t.Current() == nullptr);

	// Death out of turn with the side still standing: the dead one is skipped from then on.
	t.Begin({ C(1, 0, 10, 8), C(2, 0, 9, 8), C(10, 1, 8, 7) });
	t.Kill(2);
	CHECK(t.Active() && t.Current()->id == 1);
	t.EndTurn();
	CHECK(t.Current()->id == 10);
	t.EndTurn();
	CHECK(t.Round() == 2 && t.Current()->id == 1);

	// Death during the dying combatant's own turn passes the turn on.
	t.Begin({ C(1, 0, 10, 8), C(10, 1, 9, 7), C(11, 1, 8, 7) });
	t.EndTurn();
	CHECK(t.Current()->id == 10);
	t.Kill(10);
	CHECK(t.Active() && t.Current()->id == 11);

	// Last enemy dies mid-turn: fight ends, no current combatant.
	t.Kill(11);
	CHECK(!t.Active() && t.Current() == nullptr);
	t.EndTurn();	// harmless when inactive
	t.Spend(1);

	// Joining late: acts at the end of the round, once.
	t.Begin({ C(1, 0, 10, 8), C(10, 1, 9, 7) });
	t.Add(C(12, 1, 99, 5));
	t.Add(C(12, 1, 99, 5));
	CHECK(t.All().size() == 3);
	t.EndTurn();
	t.EndTurn();
	CHECK(t.Current()->id == 12 && t.Current()->ap == 5 && t.Round() == 1);
	t.EndTurn();
	CHECK(t.Round() == 2 && t.Current()->id == 1);

	// A fight that starts with one side only is over at once.
	t.Begin({ C(1, 0, 10, 8) });
	CHECK(!t.Active());

	// Slight smooth zoom helpers: clamping, stepping, and exponential smoothing.
	CHECK(ClampZoom(0.50f, 0.72f, 1.35f) == 0.72f);
	CHECK(ClampZoom(2.00f, 0.72f, 1.35f) == 1.35f);
	CHECK(ClampZoom(1.05f, 0.72f, 1.35f) == 1.05f);
	CHECK(StepZoom(1.00f, 0.07f, 10.0f, 0.72f, 1.35f) == 0.72f);
	CHECK(StepZoom(1.00f, 0.07f, -10.0f, 0.72f, 1.35f) == 1.35f);
	float zIn = StepZoom(1.00f, 0.07f, 1.0f, 0.72f, 1.35f);
	CHECK(zIn > 0.92f && zIn < 0.94f);
	float zSmoothed = SmoothZoom(1.00f, zIn, 0.05f);
	CHECK(zSmoothed < 1.00f && zSmoothed > zIn);
	CHECK(SmoothZoom(1.00f, 1.0002f, 0.016f) == 1.0002f);

	// Action mode's stance: the four ways and the diagonals, and every direction moves, never two opposite ways at once.
	const float kPi = 3.14159265f;
	CHECK(StanceKeys(0) == 1 && StanceKeys(kPi) == 2 && StanceKeys(-kPi / 2) == 4 && StanceKeys(kPi / 2) == 8);
	CHECK(StanceKeys(kPi / 4) == 9 && StanceKeys(-3 * kPi / 4) == 6);
	for (int degrees = -360; degrees <= 360; ++degrees)
	{
		int keys = StanceKeys(degrees * kPi / 180);
		CHECK(keys != 0 && (keys & 3) != 3 && (keys & 12) != 12);
	}

	// The game's language: words read out of a settings group, and which letters they are in.
	const unsigned char settings[] = "GMST\x15\0\0\0................EDID\x03\0sA\0DATA\x06\0Hello\0" "GMST\x13\0\0\0................EDID\x03\0fB\0DATA\x04\0\1\2\3\4";
	CHECK(SettingTexts(settings, sizeof settings - 1) == std::string("Hello\0", 6));
	auto many = [](const char* words) { std::string all; for (int i = 0; i < 30; ++i) all += words; return all; };
	CHECK(WesternText("") && WesternText(many("You can leave now. ")));
	CHECK(WesternText(many("D\xE9j\xE0 vu, \x9C" "uvre. Stra\xDF" "e, \xFC" "bel. \xBFQu\xE9? \xCC" "l citt\xE0. N\xE3o, miss\xF5" "es.")));
	CHECK(!WesternText(many("\xCF\xF0\xE8\xE2\xE5\xF2, \xEC\xE8\xF0")));	// Russian
	CHECK(!WesternText(many("Za\xBF\xF3\xB3\xE6 g\xEA\x9Cl\xB9 ja\x9F\xF1")));	// Polish
	CHECK(!WesternText(many("P\xF8\xEDli\x9A \x9Elu\x9Dou\xE8k\xFD k\xF9\xF2")));	// Czech
	CHECK(!WesternText(many("er\xF5s h\xF3 \xFBz")));	// Hungarian

	printf("turns_test: all checks passed\n");
	return nav_test() || tactics_test();
}
