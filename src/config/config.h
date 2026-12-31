#pragma once
#include <filesystem>
#include <map>
#include <string>

#include "match/rules.h"

// What the players choose in the config window. Knows neither the game nor the picture.
namespace potcsr::config {

enum class VSync { Off, On, Half };  // the values of the game. Half: 30 pictures per second

struct Level {
  bool two_players = false;  // the second one is there from the start
  VSync vsync = VSync::On;
  bool fall_rescue = true;
  bool operator==(const Level&) const = default;
};

// Input devices as the game counts them: 0 to 3 are controllers, 10 is the keyboard.
inline constexpr int kAutomatic = -1, kKeyboard = 10, kControllers = 4;

// How loud the sounds of the mod are, in percent. 0: off
struct Sounds {
  int all = 100;
  int found = 100, tick = 100, go = 100, round = 100, match = 100;
  bool operator==(const Sounds&) const = default;
};

struct Config {
  int first_device = kAutomatic, second_device = kAutomatic;
  std::map<std::string, Level> levels;  // by area, all of them
  match::Rules room;  // of our own rooms for friends
  Sounds sounds;
  Level Of(const std::string& area) const;
  bool operator==(const Config&) const = default;
};

Config Defaults(const Level& level);  // the same for all levels
// What is missing or broken in the file is taken from `defaults`.
Config Load(const std::filesystem::path& file, Config defaults);
bool Save(const std::filesystem::path& file, const Config& config);

// Which device the second player gets, -1 if there is none. `first`: the one of the first player, `connected`: bit n for controller n.
int SecondDevice(int wanted, int first, unsigned connected);

// The config of this game, for every thread. Changes are saved by the main thread.
Config Current();
void Change(const Config& config);
bool TakeChanged();

}  // namespace potcsr::config
