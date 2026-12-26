// Self-check for tactics.h on small hand-made floors. Built into the same test program as turns_test.
#include "../src/tactics.h"
#include <cstdio>

#define CHECK(x) do { if (!(x)) { printf("tactics_test FAILED line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

using namespace tac;

// Rectangles of floor, each two triangles; ones that touch share no vertices (the board does not care).
struct Floor
{
	std::vector<float> verts;
	std::vector<NavTri> tris;
	void Add(float x0, float y0, float x1, float y1, float z0 = 0, float z1 = 0)	// z0 at x0, z1 at x1
	{
		unsigned short n = (unsigned short)(verts.size() / 3);
		for (float v : { x0, y0, z0, x1, y0, z1, x1, y1, z1, x0, y1, z0 }) verts.push_back(v);
		NavTri a = { { n, (unsigned short)(n + 1), (unsigned short)(n + 2) }, { -1, -1, -1 }, 0 };
		NavTri b = { { n, (unsigned short)(n + 2), (unsigned short)(n + 3) }, { -1, -1, -1 }, 0 };
		tris.push_back(a);
		tris.push_back(b);
	}
	std::vector<NavMeshView> View() const { return { { verts.data(), (unsigned)verts.size() / 3, tris.data(), (unsigned)tris.size() } }; }
};

static int Cost(const Board& b, const NavPoint& from, const NavPoint& to, const std::vector<char>* taken = nullptr)
{
	std::vector<char> none(b.nodes.size(), 0);
	std::vector<int> cost, came;
	int a = b.Find(from), z = b.Find(to);
	CHECK(a >= 0 && z >= 0);
	b.Reach(a, taken ? *taken : none, cost, came);
	return cost[z];
}

int tactics_test()
{
	// The grid: a hex's middle is on it, and across each side is one step and kHex away.
	for (int q = -5; q <= 5; ++q)
		for (int r = -5; r <= 5; ++r)
		{
			NavPoint c = Centre({ q, r });
			CHECK((At(c.x, c.y) == Hex{ q, r }));
			CHECK((At(c.x + 30, c.y - 14) == Hex{ q, r }));
			for (int s = 0; s < 6; ++s)
			{
				Hex n = { q + kSides[s].q, r + kSides[s].r };
				CHECK(Steps({ q, r }, n) == 1 && std::fabs(Flat(c, Centre(n)) - kHex) < 0.1f);
				CHECK(kSides[s].q + kSides[(s + 3) % 6].q == 0 && kSides[s].r + kSides[(s + 3) % 6].r == 0);
			}
		}
	CHECK(Steps({ 0, 0 }, { 3, -1 }) == 3 && Steps({ 0, 0 }, { 2, 2 }) == 4);

	// Two rooms 600 square, a wall between them with a doorway 60 wide: the way goes through the door, and
	// round someone in it there is none.
	Floor rooms;
	rooms.Add(0, 0, 600, 600);
	rooms.Add(600, 270, 640, 330);
	rooms.Add(640, 0, 1240, 600);
	Board b;
	b.Build(rooms.View(), { 600, 300, 0 }, 14);
	CHECK(b.nodes.size() > 100);
	int straight = Cost(b, { 300, 300, 0 }, { 960, 300, 0 });
	CHECK(straight >= 9 && straight <= 12);
	CHECK(Cost(b, { 560, 40, 0 }, { 680, 40, 0 }) > 6);	// next to each other but for the wall
	std::vector<char> taken(b.nodes.size(), 0);
	for (size_t i = 0; i < b.nodes.size(); ++i)
		if (b.nodes[i].at.x >= 590 && b.nodes[i].at.x <= 650 && std::fabs(b.nodes[i].at.y - 300) < 40) taken[i] = 1;
	CHECK(Cost(b, { 300, 300, 0 }, { 960, 300, 0 }, &taken) == INT_MAX);
	Board shut;	// the same with the door closed
	shut.Build(rooms.View(), { 600, 300, 0 }, 14, { { 620, 300, 0 } });
	CHECK(Cost(shut, { 300, 300, 0 }, { 960, 300, 0 }) == INT_MAX);
	CHECK(Cost(shut, { 300, 300, 0 }, { 500, 300, 0 }) == Cost(b, { 300, 300, 0 }, { 500, 300, 0 }));

	// A straight way is walked straight, and never leaves the floor.
	{
		std::vector<char> none(b.nodes.size(), 0);
		std::vector<int> cost, came;
		int from = b.Find({ 100, 520, 0 }), to = b.Find({ 1100, 80, 0 });
		b.Reach(from, none, cost, came);
		std::vector<int> path = Board::Path(to, came);
		CHECK((int)path.size() == cost[to] + 1 && path.front() == from && path.back() == to);
		auto anywhere = [](const NavPoint&, const NavPoint&) { return true; };
		auto straight = [](int, int) { return (const NavPoint*)nullptr; };
		std::vector<NavPoint> way = b.Walk(b.nodes[from].at, path, none, anywhere, straight);
		CHECK(way.size() < path.size() && Flat(way.back(), b.nodes[to].at) < 0.1f);
		NavPoint at = b.nodes[from].at;
		for (const NavPoint& p : way) { CHECK(b.Open(at, p)); at = p; }
		// Where no body fits but from hex to hex, every hex is walked to, by the places to go round by.
		NavPoint round = { 1, 2, 3 };
		way = b.Walk(b.nodes[from].at, path, none, [](const NavPoint& p, const NavPoint& q) { return Flat(p, q) < kHex * 1.5f; }, [&](int one, int) { return one == path[1] ? &round : nullptr; });
		CHECK(way.size() == path.size() && way[1].z == 3 && Flat(way.back(), b.nodes[to].at) < 0.1f);
	}

	// A stair from one floor up to another over it: two nodes on one hex, joined only by the stair.
	Floor storeys;
	storeys.Add(0, 0, 800, 200);
	storeys.Add(800, 0, 1100, 200, 0, 200);
	storeys.Add(1100, 0, 1300, 500, 200, 200);
	storeys.Add(0, 200, 1100, 500, 200, 200);
	storeys.Add(0, 0, 780, 200, 200, 200);
	Board up;
	up.Build(storeys.View(), { 600, 200, 0 }, 14);
	int low = up.Find({ 200, 100, 0 }), high = up.Find({ 200, 100, 200 });
	CHECK(low >= 0 && high >= 0 && low != high && up.nodes[low].hex == up.nodes[high].hex);
	int climb = Cost(up, { 200, 100, 0 }, { 200, 100, 200 });
	CHECK(climb > 20 && climb != INT_MAX);

	// The rolls: nearer, better seen and better skilled are likelier; nothing seen is no shot; always 5 to 95.
	Rules rules;
	CHECK(HitChance(rules, 50, 5, 1, 0, 0, false) > HitChance(rules, 50, 15, 1, 0, 0, false));
	CHECK(HitChance(rules, 50, 5, 1, 0, 0, false) - HitChance(rules, 50, 5, 0.5f, 0, 0, false) == 20);
	CHECK(HitChance(rules, 50, 5, 0, 0, 0, false) == 0 && HitChance(rules, 50, 1, 0, 0, 0, true) == 90);
	CHECK(HitChance(rules, 100, 1, 1, 0, 0, false) == 95 && HitChance(rules, 5, 60, 1, 10, 40, false) == 5);

	// What a fighter does. One open floor with a wall (nobody sees through x = 500 below y = 400).
	Floor yard;
	yard.Add(0, 0, 1400, 900);
	Board field;
	field.Build(yard.View(), { 700, 450, 0 }, 16);
	auto sight = [](const NavPoint& a, const NavPoint& c) {
		if ((a.x < 500) == (c.x < 500)) return 1.0f;
		float y = a.y + (c.y - a.y) * (500 - a.x) / (c.x - a.x);
		return y < 400 ? 0.0f : 1.0f;
	};
	auto man = [&](int team, float x, float y, bool melee) {
		int n = field.Find({ x, y, 0 });
		CHECK(n >= 0);
		Fighter f = { team, n, field.nodes[n].at, true, melee, false, false, 9, 4, 12, 50, 5, 60, 60 };
		return f;
	};
	std::vector<char> crates(field.nodes.size(), 0);	// hexes a crate stands on
	auto play = [&](std::vector<Fighter>& all, int self) {	// a whole turn; returns the attacks made
		int attacks = 0;
		for (int i = 0; i < 10; ++i)
		{
			Decision d = Think(field, crates, all, self, rules, sight);
			if (d.kind == Decision::Pass) return attacks;
			if (d.kind == Decision::Attack)
			{
				CHECK(all[self].ap >= all[self].attackCost && all[d.target].team != all[self].team);
				CHECK(!all[self].melee || Beside(field, all[self].node, all[self].at, all[d.target]));
				all[self].ap -= all[self].attackCost;
				++attacks;
				continue;
			}
			std::vector<char> on = crates;
			for (size_t k = 0; k < all.size(); ++k) if ((int)k != self) on[all[k].node] = 1;
			std::vector<int> cost, came;
			field.Reach(all[self].node, on, cost, came);
			CHECK(d.node != all[self].node && !on[d.node] && cost[d.node] <= all[self].ap);
			all[self].ap -= cost[d.node];
			all[self].node = d.node;
			all[self].at = field.nodes[d.node].at;
		}
		CHECK(!"a turn that does not end");
		return 0;
	};
	std::vector<Fighter> all = { man(0, 1000, 450, false), man(1, 700, 450, false) };
	CHECK(play(all, 1) == 2);	// a clear shot, two attacks to pay for
	all = { man(0, 1000, 450, false), man(1, 700, 450, true) };
	CHECK(play(all, 1) == 1);	// walks up (three or four hexes) and strikes with the rest
	CHECK(Beside(field, all[1].node, all[1].at, all[0]));
	all = { man(0, 1300, 450, false), man(1, 200, 450, true) };
	float far = Flat(all[0].at, all[1].at);
	CHECK(play(all, 1) == 0 && far - Flat(all[0].at, all[1].at) > 7 * kHex);	// too far to strike: comes on with all it has
	all = { man(0, 1300, 450, false), man(1, 200, 450, false) };
	all[1].skill = 0;
	CHECK(play(all, 1) == 0 && far - Flat(all[0].at, all[1].at) > 7 * kHex);	// a hopeless shot: nearer first
	all = { man(0, 1300, 450, false), man(1, 200, 450, false) };
	all[1].skill = 0; all[1].still = true;
	CHECK(play(all, 1) == 2);	// unless it cannot walk
	all = { man(0, 700, 200, false), man(1, 300, 200, false) };
	CHECK(play(all, 1) >= 1);	// a wall between them: steps out to where it can shoot
	all = { man(0, 700, 200, false), man(1, 300, 200, false) };
	all[1].still = true;
	CHECK(play(all, 1) == 0);	// never at a wall, though it has nothing better
	for (size_t n = 0; n < crates.size(); ++n) crates[n] = field.nodes[n].at.x > 760 && field.nodes[n].at.x < 860 && field.nodes[n].at.y < 650;
	all = { man(0, 1000, 300, false), man(1, 700, 300, true) };
	int struck = 0;
	for (int turn = 0; turn < 4 && !struck; ++turn) { all[1].ap = 9; struck = play(all, 1); }
	CHECK(struck > 0);	// crates in a row between them: round their end, never into one (play checks each step)
	crates.assign(crates.size(), 0);
	all = { man(0, 1000, 450, false), man(1, 700, 450, false) };
	all[1].still = true; all[1].melee = true;
	CHECK(play(all, 1) == 0 && all[1].ap == 9);	// a thing that can neither walk nor reach passes
	all = { man(0, 700, 450, false), man(1, 560, 450, false) };
	all[1].blast = true;
	CHECK(play(all, 1) == 1 && Flat(all[0].at, all[1].at) > 5 * kHex);	// steps back before it throws
	all = { man(0, 1000, 450, false), man(1, 300, 450, false) };
	all[1].reach = 600;
	CHECK(play(all, 1) >= 1 && Flat(all[0].at, all[1].at) <= 600);	// too far to throw: nearer first
	all = { man(0, 700, 450, false), man(1, 630, 450, false) };
	all[1].timid = true; all[1].health = 10;
	far = Flat(all[0].at, all[1].at);
	play(all, 1);
	CHECK(Flat(all[0].at, all[1].at) > far + 3 * kHex);	// badly hurt and timid: runs
	all = { man(0, 1000, 450, false), man(1, 400, 450, true) };
	for (int n : std::vector<int>(field.nodes[all[0].node].next, field.nodes[all[0].node].next + 6)) all.push_back(man(1, field.nodes[n].at.x, field.nodes[n].at.y, true));
	far = Flat(all[0].at, all[1].at);
	CHECK(play(all, 1) == 0 && Flat(all[0].at, all[1].at) < far - 3 * kHex);	// no room beside the foe: closes up behind the others
	all = { man(1, 700, 450, false), man(1, 900, 450, false) };
	CHECK(play(all, 0) == 0);	// nobody to fight

	printf("tactics_test: all checks passed\n");
	return 0;
}
