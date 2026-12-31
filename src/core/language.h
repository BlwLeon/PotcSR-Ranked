// The mod speaks German if the game does, otherwise English. Both texts stand side by side where they are used.
#pragma once
#include <string>

namespace potcsr {

void SetGerman(bool german);  // once, before the first text. Default: English
bool German();

inline const char* Say(const char* german, const char* english) { return German() ? german : english; }
inline std::string Say(std::string german, std::string english) { return German() ? std::move(german) : std::move(english); }

}  // namespace potcsr
