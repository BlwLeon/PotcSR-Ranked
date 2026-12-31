#include "match/levels.h"

#include <utility>

namespace potcsr::match {

const std::vector<LevelInfo>& AllLevels() {
  static const std::vector<LevelInfo> levels = {
      {"1-1PortRoyal", "Port Royal", "ABC", "ABC"},
      {"1-2Tortuga", "Tortuga", "C", "CAB"},
      {"1-3PearlvInter", "The Black Pearl Attacks", "ABABD", "ABCD"},
      {"1-4JacksIsland", "Smuggler's Den", "ABCBA", "ABC"},
      {"1-5IslaDeMuerta", "Isla de Muerta", "ABD", "ABCD"},
      {"2-1Pelegosto", "Pelegosto", "ABC", "ABC"},
      {"2-2Upriver", "A Touch of Destiny", "ABC", "ABC"},
      {"2-3DutchmanKey", "The Dutchman's Secret", "ABAC", "ABCD"},
      {"2-4IslaCruces", "Isla Cruces", "ABDC", "ABCD"},
      {"2-5Kraken", "The Kraken", "BAC", "BAC"},
      {"3-1Singapore", "Singapore", "AB", "ABC"},
      {"3-2Locker", "Davy Jones' Locker", "ABC", "ABC"},
      {"3-3DutchmanEscape", "Norrington's Choice", "ABC", "ABCD"},
      {"3-4ShipwreckCove", "The Brethren Court", "AB", "ABC"},
      {"3-5Maelstrom", "The Maelstrom", "ABD", "ABD"},
      {"4-1London", "London Town", "ABCD", "ABCD"},
      {"4-2QueenAnn", "Queen Anne's Revenge", "BA", "BAC"},
      {"4-3WhiteCap", "White Cap Bay", "ABA", "AB"},
      {"4-4PoncedeLeon", "A Spanish Legacy", "ABC", "ABC"},
      {"4-5Fountain", "The Fountain of Youth", "BCDE", "BCDE"},
  };
  return levels;
}

const char* FilmTitle(int film) {
  constexpr const char* kTitles[kFilms] = {"The Curse of the Black Pearl", "Dead Man's Chest", "At World's End", "On Stranger Tides"};
  return kTitles[film];
}

std::string TitleOf(const std::string& area) {
  for (const auto& level : AllLevels()) {
    if (area == level.area) return level.title;
  }
  return area;
}

const char* RouteOf(const std::string& area) {
  for (const auto& level : AllLevels()) {
    if (area == level.area) return level.route;
  }
  return "";
}

const char* RoomsOf(const std::string& area) {
  for (const auto& level : AllLevels()) {
    if (area == level.area) return level.rooms;
  }
  return "";
}

int NextPlace(const std::string& area, const std::string& section, int place) {
  if (section.size() != area.size() + 2 || !section.starts_with(area)) return place;
  const std::string route = RouteOf(area);
  const auto now = static_cast<std::size_t>(place);
  if (now > 0 && now <= route.size() && route[now - 1] == section.back()) return place;  // back from a room beside the route
  const auto next = route.find(section.back(), now);
  return next == std::string::npos ? place : static_cast<int>(next) + 1;
}

std::vector<std::string> DefaultPool() {
  std::vector<std::string> pool;
  for (const auto& level : AllLevels()) pool.emplace_back(level.area);
  return pool;
}

std::vector<std::string> Shuffled(std::vector<std::string> pool, std::uint64_t seed) {
  // splitmix64 and Fisher-Yates by hand, std::shuffle is free to differ between libraries
  const auto next = [&seed] {
    std::uint64_t z = (seed += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
  };
  for (std::size_t i = pool.size(); i > 1; --i) std::swap(pool[i - 1], pool[static_cast<std::size_t>(next() % i)]);
  return pool;
}

}  // namespace potcsr::match
