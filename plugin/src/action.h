// action.h: the part of action mode ([Combat] Mode=Action) that needs no game, so it can be tested.
#pragma once
#include <cmath>

// The movement controls that take the player `turn` radians clockwise of where it faces, the nearest of
// eight ways. Bit n = the game's control n: Forward, Backward, Strafe Left, Strafe Right.
inline int StanceKeys(float turn)
{
	float ahead = cosf(turn), side = sinf(turn);
	return (ahead > 0.38f ? 1 : 0) | (ahead < -0.38f ? 2 : 0) | (side < -0.38f ? 4 : 0) | (side > 0.38f ? 8 : 0);
}
