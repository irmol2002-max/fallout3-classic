// The tactics mode's own rules ([Combat] Mode=Tactics): the hex board, who can reach what, cover, the
// rolls, and what a computer fighter decides. No engine types, so tactics_test.cpp runs it alone.
// tactics.cpp plays the results out in the game.
#pragma once
#include "nav.h"
#include <climits>
#include <cstdlib>
#include <unordered_map>

namespace tac {

const float kHex = 70;			// between two hexes' middles, about a metre: one action point
const float kRow = kHex * 0.8660254f;
const float kSnap = kHex * 0.45f;	// a hex counts when the map comes this near its middle (a doorway seldom lies on one)
const float kStorey = 60;		// two floors of one hex are at least this far apart

struct Hex { int q, r; bool operator==(const Hex& o) const { return q == o.q && r == o.r; } };
static const Hex kSides[6] = { { 1, 0 }, { 0, 1 }, { -1, 1 }, { -1, 0 }, { 0, -1 }, { 1, -1 } };	// side n + 3 faces side n

inline NavPoint Centre(Hex h) { return { kHex * (h.q + h.r * 0.5f), kRow * h.r, 0 }; }
inline int Steps(Hex a, Hex b)
{
	int dq = a.q - b.q, dr = a.r - b.r;
	return (abs(dq) + abs(dr) + abs(dq + dr)) / 2;
}
inline Hex At(float x, float y)
{
	float r = y / kRow, q = x / kHex - r * 0.5f, s = -q - r;
	float rq = std::round(q), rr = std::round(r), rs = std::round(s);
	float dq = std::fabs(rq - q), dr = std::fabs(rr - r), ds = std::fabs(rs - s);
	if (dq > dr && dq > ds) rq = -rr - rs;
	else if (dr > ds) rr = -rq - rs;
	return { (int)rq, (int)rr };
}
inline float Flat(const NavPoint& a, const NavPoint& b) { return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y)); }

struct Node
{
	Hex hex;
	NavPoint at;	// where one stands on it: its middle, or the nearest spot of the map
	float off;		// how far that is from the middle
	int next[6];	// the node across each side, -1 = no way
	float up;		// how much higher than the map the ground there really lies (a rock slab over it), once looked at
};

class Board
{
public:
	std::vector<Node> nodes;

	// The hexes within `radius` of `middle` that the navigation map covers. shut: closed doors, not passed.
	void Build(const std::vector<NavMeshView>& meshes, const NavPoint& middle, int radius, const std::vector<NavPoint>& shut = {})
	{
		nodes.clear(); index_.clear(); bins_.clear(); tris_.clear();
		Hex mid = At(middle.x, middle.y);
		float reach = (radius + 1) * kHex;
		for (const NavMeshView& m : meshes)
			for (unsigned t = 0; t < m.numTris; ++t)
			{
				if (!nav_detail::Valid(m, m.tris[t])) continue;
				Tri tri = { { nav_detail::Vert(m, m.tris[t].v[0]), nav_detail::Vert(m, m.tris[t].v[1]), nav_detail::Vert(m, m.tris[t].v[2]) } };
				float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
				for (const NavPoint& p : tri.p) { x0 = (std::min)(x0, p.x); x1 = (std::max)(x1, p.x); y0 = (std::min)(y0, p.y); y1 = (std::max)(y1, p.y); }
				if (x1 < middle.x - reach || x0 > middle.x + reach || y1 < middle.y - reach || y0 > middle.y + reach) continue;
				int id = (int)tris_.size();
				tris_.push_back(tri);
				for (int by = Bin(y0); by <= Bin(y1); ++by)
					for (int bx = Bin(x0); bx <= Bin(x1); ++bx) bins_[Key(bx, by)].push_back(id);
				for (int r = (int)std::floor((y0 - kSnap) / kRow); r <= (int)std::ceil((y1 + kSnap) / kRow); ++r)
					for (int q = (int)std::floor((x0 - kSnap) / kHex - r * 0.5f); q <= (int)std::ceil((x1 + kSnap) / kHex - r * 0.5f); ++q)
						if (Steps({ q, r }, mid) <= radius) Offer({ q, r }, tri);
			}
		for (int i = 0; i < (int)nodes.size(); ++i)
			for (int side = 0; side < 3; ++side)
			{
				int best = -1;
				for (int j : On({ nodes[i].hex.q + kSides[side].q, nodes[i].hex.r + kSides[side].r }))
					if (best < 0 || std::fabs(nodes[j].at.z - nodes[i].at.z) < std::fabs(nodes[best].at.z - nodes[i].at.z)) best = j;
				if (best < 0 || !Open(nodes[i].at, nodes[best].at)) continue;
				bool door = false;
				for (const NavPoint& d : shut) door = door || (std::fabs(d.z - nodes[i].at.z) < 120 && Apart(d, nodes[i].at, nodes[best].at) < 45);
				if (door) continue;
				nodes[i].next[side] = best;
				nodes[best].next[side + 3] = i;
			}
	}

	// The node nearest a place on the same floor, no further than `most`; -1 = none. free: only one nobody is on.
	int Find(const NavPoint& p, float most = kHex * 0.7f, const std::vector<char>* taken = nullptr) const
	{
		int best = -1, rings = (int)std::ceil(most / kRow) + 1;
		float closest = 1e9f;
		Hex h = At(p.x, p.y);
		for (int dq = -rings; dq <= rings; ++dq)
			for (int dr = -rings; dr <= rings; ++dr)
				for (int i : On({ h.q + dq, h.r + dr }))
				{
					float d = Flat(nodes[i].at, p), dz = std::fabs(nodes[i].at.z - p.z);
					if (d > most || dz > 100 || (taken && (*taken)[i]) || d + dz >= closest) continue;
					closest = d + dz;
					best = i;
				}
		return best;
	}

	// Steps to every node from one, going round the taken ones; INT_MAX = out of reach.
	void Reach(int from, const std::vector<char>& taken, std::vector<int>& cost, std::vector<int>& came, int most = INT_MAX) const
	{
		cost.assign(nodes.size(), INT_MAX);
		came.assign(nodes.size(), -1);
		if (from < 0) return;
		std::vector<int> line(1, from);
		cost[from] = 0;
		for (size_t k = 0; k < line.size(); ++k)	// breadth first: every step costs the same
			for (int n : nodes[line[k]].next)
				if (n >= 0 && cost[n] == INT_MAX && !taken[n] && cost[line[k]] < most)
				{
					cost[n] = cost[line[k]] + 1;
					came[n] = line[k];
					line.push_back(n);
				}
	}
	static std::vector<int> Path(int to, const std::vector<int>& came)
	{
		std::vector<int> path;
		for (int n = to; n >= 0; n = came[n]) path.push_back(n);
		std::reverse(path.begin(), path.end());
		return path;
	}
	NavPoint Stand(int n) const { return { nodes[n].at.x, nodes[n].at.y, nodes[n].at.z + nodes[n].up }; }	// on the ground itself

	// The path as places to walk to: hexes in one straight open line are walked without the zigzag. fits(a, b): whether a body
	// passes between two places; via(a, b): the place to go round by from one node of the path to the next, or null.
	template <class Fits, class Via>
	std::vector<NavPoint> Walk(const NavPoint& from, const std::vector<int>& path, const std::vector<char>& taken, Fits fits, Via via) const
	{
		std::vector<NavPoint> way;
		NavPoint at = from, stand = from;
		if (path.size() > 1 && !fits(from, Stand(path[1]))) { at = nodes[path[0]].at; stand = Stand(path[0]); way.push_back(at); }
		for (size_t i = 1; i < path.size();)
		{
			size_t reach = i;
			for (size_t j = i + 1; j < path.size() && j < i + 8; ++j)
				if (Open(at, nodes[path[j]].at) && !Brushes(at, nodes[path[j]].at, taken) && fits(stand, Stand(path[j]))) reach = j;
			const NavPoint* round = reach == i ? via(path[i - 1], path[i]) : nullptr;
			if (round) way.push_back(*round);
			at = nodes[path[reach]].at;
			stand = Stand(path[reach]);
			way.push_back(at);
			i = reach + 1;
		}
		return way;
	}

	// The floor's height at a place near a known one; false (z left alone) where there is none.
	bool Height(float x, float y, float near_z, float* z) const { return Surface(x, y, near_z, z); }

	// Whether the straight line between two places stays on the map.
	bool Open(const NavPoint& a, const NavPoint& b) const
	{
		int n = (std::max)(2, (int)std::ceil(Flat(a, b) / 14));
		float z = a.z;
		for (int i = 1; i <= n; ++i)
		{
			float t = (float)i / n, x = a.x + (b.x - a.x) * t, y = a.y + (b.y - a.y) * t, on = 0;
			if (!Surface(x, y, z, &on) && !Surface(x + 6, y, z, &on) && !Surface(x - 6, y, z, &on) && !Surface(x, y + 6, z, &on) && !Surface(x, y - 6, z, &on)) return false;
			z = on;
		}
		return std::fabs(z - b.z) < 30;
	}

private:
	struct Tri { NavPoint p[3]; };
	std::vector<Tri> tris_;
	std::unordered_map<long long, std::vector<int>> index_, bins_;
	static long long Key(int a, int b) { return ((long long)a << 32) ^ (unsigned)b; }
	static int Bin(float v) { return (int)std::floor(v / 128); }
	const std::vector<int>& On(Hex h) const
	{
		static const std::vector<int> none;
		auto it = index_.find(Key(h.q, h.r));
		return it == index_.end() ? none : it->second;
	}
	static float HeightAt(const Tri& t, float x, float y)
	{
		const NavPoint& a = t.p[0], &b = t.p[1], &c = t.p[2];
		float nz = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
		if (std::fabs(nz) < 1e-3f) return a.z;
		float nx = (b.y - a.y) * (c.z - a.z) - (b.z - a.z) * (c.y - a.y), ny = (b.z - a.z) * (c.x - a.x) - (b.x - a.x) * (c.z - a.z);
		return a.z - (nx * (x - a.x) + ny * (y - a.y)) / nz;
	}
	static bool Inside(const Tri& t, float x, float y)
	{
		NavPoint p = { x, y, 0 };
		float a = nav_detail::Cross(t.p[0], t.p[1], p), b = nav_detail::Cross(t.p[1], t.p[2], p), c = nav_detail::Cross(t.p[2], t.p[0], p);
		return (a >= 0 && b >= 0 && c >= 0) || (a <= 0 && b <= 0 && c <= 0);
	}
	bool Surface(float x, float y, float z, float* on) const
	{
		auto it = bins_.find(Key(Bin(x), Bin(y)));
		if (it == bins_.end()) return false;
		float best = 36;	// a step's rise over 14 units of a steep stair, and some
		for (int i : it->second)
			if (Inside(tris_[i], x, y))
			{
				float h = HeightAt(tris_[i], x, y);
				if (std::fabs(h - z) < best) { best = std::fabs(h - z); *on = h; }
			}
		return best < 36;
	}
	static float Apart(const NavPoint& p, const NavPoint& a, const NavPoint& b)	// from the line a-b, seen from above
	{
		float vx = b.x - a.x, vy = b.y - a.y, len = vx * vx + vy * vy;
		float t = len > 0 ? ((p.x - a.x) * vx + (p.y - a.y) * vy) / len : 0;
		t = t < 0 ? 0 : t > 1 ? 1 : t;
		return Flat(p, { a.x + vx * t, a.y + vy * t, 0 });
	}
	bool Brushes(const NavPoint& a, const NavPoint& b, const std::vector<char>& taken) const
	{
		for (size_t i = 0; i < nodes.size(); ++i)
			if (taken[i] && std::fabs(nodes[i].at.z - a.z) < 100 && Apart(nodes[i].at, a, b) < 50) return true;
		return false;
	}
	void Offer(Hex h, const Tri& t)	// the triangle's nearest spot to the hex's middle
	{
		NavPoint c = Centre(h), p = c;
		if (!Inside(t, c.x, c.y))
		{
			float best = 1e9f;
			for (int e = 0; e < 3; ++e)
			{
				const NavPoint& a = t.p[e], &b = t.p[(e + 1) % 3];
				float vx = b.x - a.x, vy = b.y - a.y, len = vx * vx + vy * vy;
				float k = len > 0 ? ((c.x - a.x) * vx + (c.y - a.y) * vy) / len : 0;
				k = k < 0 ? 0 : k > 1 ? 1 : k;
				NavPoint on = { a.x + vx * k, a.y + vy * k, 0 };
				if (Flat(on, c) < best) { best = Flat(on, c); p = on; }
			}
			if (best > kSnap) return;
		}
		p.z = HeightAt(t, p.x, p.y);
		Node n = { h, p, Flat(p, c), { -1, -1, -1, -1, -1, -1 }, 0 };
		std::vector<int>& here = index_[Key(h.q, h.r)];
		for (int i : here)
			if (std::fabs(nodes[i].at.z - p.z) < kStorey)
			{
				if (n.off < nodes[i].off) nodes[i] = n;
				return;
			}
		here.push_back((int)nodes.size());
		nodes.push_back(n);
	}
};

// ---- the rolls -------------------------------------------------------------------------------

struct Rules
{
	float hitBase = 30, hitPerSkill = 1.2f, hitPerMetre = 1.5f;	// as the turn mode's (isometric.ini [Combat])
	float cover = 40;	// off the chance for a target of which nothing shows; in between by how much does
};

// Percent. seen: how much of the target shows, 0 (nothing: no shot) to 1. A blow has no distance or cover.
inline int HitChance(const Rules& r, float skill, float metres, float seen, float armour, float penalty, bool melee)
{
	if (!melee && seen <= 0) return 0;
	float c = r.hitBase + r.hitPerSkill * skill - armour - penalty - (melee ? 0 : r.hitPerMetre * metres + r.cover * (1 - seen));
	return (int)(c < 5 ? 5 : c > 95 ? 95 : c);
}

// ---- a computer fighter's turn ---------------------------------------------------------------

struct Fighter
{
	int team, node;		// node -1: stands off the board
	NavPoint at;
	bool alive, melee, still, timid;	// still: cannot walk (a turret); timid: runs when badly hurt
	float ap, attackCost, damage, skill, armour, health, maxHealth;
	bool blast;			// throws or launches what blows up: not at arm's length
	float reach = 1e9f;	// how far it throws
};
const float kBesideShows = 0.5f;	// of someone on the next hex at least this much shows, whatever a door post hides
const int kLongShot = 20;	// percent: below it, one who can walk goes nearer instead
struct Decision { enum Kind { Pass, Move, Attack } kind; int node, target; };

// In arm's reach: 2 on the next hex, with a way between; 1 as near as that, but there may be a wall between; 0 no.
inline int Beside(const Board& b, int node, const NavPoint& at, const Fighter& foe)
{
	if (node >= 0 && foe.node >= 0)
	{
		for (int n : b.nodes[node].next) if (n == foe.node) return 2;
	}
	return Flat(at, foe.at) < kHex * 1.6f && std::fabs(at.z - foe.at.z) < 60;
}

// One decision; asked again after each move and attack until it passes. sight(from, to) = how much of someone
// at `to` shows to someone at `from`, 0 to 1. Each place in reach is worth the harm that can be done from it
// with the points left, less what those who shoot can do to one standing there. taken: hexes nobody can enter
// (by node, 1 = closed), the fighters' own or not.
template <class Sight>
Decision Think(const Board& b, std::vector<char> taken, const std::vector<Fighter>& all, int self, const Rules& rules, Sight sight)
{
	const Fighter& me = all[self];
	Decision pass = { Decision::Pass, me.node, -1 };
	taken.resize(b.nodes.size(), 0);
	bool anyFoe = false;
	for (size_t i = 0; i < all.size(); ++i)
	{
		if (!all[i].alive || (int)i == self) continue;
		if (all[i].node >= 0) taken[all[i].node] = 1;
		anyFoe = anyFoe || all[i].team != me.team;
	}
	if (!anyFoe) return pass;
	std::vector<int> cost, came;
	int steps = me.still ? 0 : (int)me.ap;
	b.Reach(me.node, taken, cost, came, steps);

	bool run = me.timid && !me.still && me.health < me.maxHealth * 0.3f;
	float bestScore = -1e9f, hereScore = -1e9f;
	int bestNode = me.node, bestTarget = -1, hereTarget = -1, longShot = -1;
	auto look = [&](int node, const NavPoint& at, int walked) {
		float left = me.ap - walked, harm = 0, danger = 0, nearest = 1e9f;
		int attacks = (int)(left / me.attackCost), target = -1;
		for (size_t i = 0; i < all.size(); ++i)
		{
			const Fighter& foe = all[i];
			if (!foe.alive || foe.team == me.team) continue;
			nearest = (std::min)(nearest, Flat(at, foe.at));
			int beside = Beside(b, node, at, foe);
			if (attacks > 0 && (!me.melee || beside == 2 || (beside && sight(at, foe.at) > 0)) && (!me.blast || Flat(at, foe.at) > kHex * 5) && Flat(at, foe.at) <= me.reach)
			{
				int chance = HitChance(rules, me.skill, Flat(at, foe.at) / kHex, me.melee ? 1 : (std::max)(sight(at, foe.at), beside == 2 ? kBesideShows : 0), foe.armour, 0, me.melee);
				if (chance < kLongShot && !me.still) { if (node == me.node && chance > 0) longShot = (int)i; }	// nearer first, while there is a way
				else
				{
					float h = attacks * me.damage * chance / 100;
					h = (std::min)(h, foe.health) + (h >= foe.health ? me.damage : 0);	// a kill is worth more
					if (h > harm) { harm = h; target = (int)i; }
				}
			}
			if (!foe.melee && !me.melee) danger += foe.damage * sight(foe.at, at);	// what of me shows to them there
		}
		// Someone who shoots keeps out of arm's reach and in cover; one who strikes does not mind.
		float score = run ? nearest : harm - (me.melee ? 0 : danger * 0.35f + (nearest < kHex * 1.5f ? me.damage * 0.5f : 0)) - walked * me.damage * 0.02f;
		if (node == me.node) { hereScore = score; hereTarget = target; }
		if (score > bestScore) { bestScore = score; bestNode = node; bestTarget = target; }
	};
	look(me.node, me.at, 0);
	for (int n = 0; n < (int)b.nodes.size(); ++n)
		if (n != me.node && cost[n] != INT_MAX) look(n, { b.nodes[n].at.x, b.nodes[n].at.y, b.nodes[n].at.z + b.nodes[n].up }, cost[n]);

	float margin = run ? kHex : me.damage * 0.15f;
	if (bestNode != me.node && bestScore > hereScore + margin && (run || bestTarget >= 0 || hereTarget < 0) && (bestTarget >= 0 || run || !me.melee))
	{
		// Nothing to strike from anywhere, and the better place is only safer: taken when it hides, else one goes on toward the foe.
		if (bestTarget >= 0 || run || me.ap < me.attackCost) return { Decision::Move, bestNode, bestTarget };
	}
	if (hereTarget >= 0 && !run) return { Decision::Attack, me.node, hereTarget };
	if (longShot >= 0 && !run) pass = { Decision::Attack, me.node, longShot };	// better than nothing
	if (run || me.still || me.node < 0 || me.ap < 1 || me.ap < me.attackCost) return pass;

	// Nobody can be struck this turn: toward the foe with the shortest way.
	std::vector<int> way, back;
	b.Reach(me.node, taken, way, back);
	int goal = -1;
	for (const Fighter& foe : all)
	{
		if (!foe.alive || foe.team == me.team || foe.node < 0) continue;
		for (int n : b.nodes[foe.node].next)
			if (n >= 0 && way[n] != INT_MAX && (goal < 0 || way[n] < way[goal])) goal = n;
	}
	if (goal < 0)	// every hex beside a foe is taken or cut off: as near to one as there is a way
	{
		auto away = [&](const NavPoint& at) { float d = 1e9f; for (const Fighter& foe : all) if (foe.alive && foe.team != me.team) d = (std::min)(d, Flat(at, foe.at)); return d; };
		float best = away(me.at) - kHex;
		for (int n = 0; n < (int)b.nodes.size(); ++n)
			if (way[n] != INT_MAX && away(b.nodes[n].at) < best) { best = away(b.nodes[n].at); goal = n; }
	}
	if (goal < 0 || goal == me.node) return pass;
	std::vector<int> path = Board::Path(goal, back);
	return { Decision::Move, path[(std::min)(path.size() - 1, (size_t)steps)], -1 };
}

}
