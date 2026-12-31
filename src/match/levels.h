#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace potcsr::match {

struct LevelInfo {
  const char* area;  // name in areas.txt
  const char* title;
  const char* route;  // the rooms (sections) in the order of a run, one can come twice. Shortcuts may leave some out
  const char* rooms;  // all that can be played, in the order of the files. The first one of 4-5 is only a film
};

const std::vector<LevelInfo>& AllLevels();  // in the order of the films
inline constexpr int kFilms = 4, kLevelsPerFilm = 5;
const char* FilmTitle(int film);
std::string TitleOf(const std::string& area);
const char* RouteOf(const std::string& area);
const char* RoomsOf(const std::string& area);
// How far a player is on the route after entering a section, `place`: before that, 0 at the start. Only goes up: rooms beside the
// route and ways back change nothing.
int NextPlace(const std::string& area, const std::string& section, int place);
std::vector<std::string> DefaultPool();  // all of them

// The same seed gives the same order on every computer.
std::vector<std::string> Shuffled(std::vector<std::string> pool, std::uint64_t seed);

}  // namespace potcsr::match
