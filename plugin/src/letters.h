#pragma once
#include <cstring>
#include <string>

// Whether a game speaks a language our letters have. The add-on's fonts have the Western letters (code page 1252); a
// Russian, Polish or Czech game puts other letters on the same numbers and brings fonts of its own. Pure logic: turns_test.

// The words among the game's settings: a data file's first group, GMST, from the end of its 24 byte header.
inline std::string SettingTexts(const unsigned char* data, size_t size)
{
	std::string all;
	for (size_t at = 0; at + 24 <= size;)
	{
		size_t p = at + 24, end = p + *(const unsigned*)(data + at + 4);
		if (end > size) break;
		bool words = false;	// a setting whose name begins with s
		while (p + 6 <= end)
		{
			const unsigned char* field = data + p;
			size_t length = *(const unsigned short*)(field + 4);
			if ((p += 6 + length) > end) break;
			if (!memcmp(field, "EDID", 4)) words = length && field[6] == 's';
			else if (words && !memcmp(field, "DATA", 4)) all.append((const char*)field + 6, length);
		}
		at = end;
	}
	return all;
}

inline bool WesternText(const std::string& text)
{
	unsigned count[256] = {}, latin = 0, high = 0;
	for (unsigned char c : text) { ++count[c]; latin += c >= 'a' && c <= 'z'; high += c >= 0xC0; }
	if (high * 3 > latin) return false;	// Russian, Greek
	// Polish l with a stroke and a with a tail, Czech r with a hook, Hungarian long o (which is Portuguese o with a tilde, but that has the a too)
	return count[0xB3] + count[0xA3] + count[0xB9] + count[0xA5] + count[0xF8] + count[0xD8] + (count[0xE3] ? 0 : count[0xF5]) < 20;
}
