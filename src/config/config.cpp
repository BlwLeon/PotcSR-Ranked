#include "config/config.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <mutex>
#include <utility>

#include "match/levels.h"

namespace potcsr::config {
namespace {

using json = nlohmann::json;

constexpr const char* kVSyncNames[] = {"off", "on", "30"};
constexpr std::pair<const char*, int Sounds::*> kSounds[] = {{"all", &Sounds::all}, {"found", &Sounds::found}, {"tick", &Sounds::tick},
                                                            {"go", &Sounds::go}, {"round", &Sounds::round}, {"match", &Sounds::match}};

std::mutex g_mutex;
Config g_config;
bool g_changed = false;

bool IsDevice(int device) { return device == kAutomatic || device == kKeyboard || (device >= 0 && device < kControllers); }

template <typename T>
void Read(const json& from, const char* name, T& to) {
  if (const auto found = from.find(name); found != from.end()) {
    try {
      to = found->get<T>();
    } catch (const json::exception&) {
    }
  }
}

}  // namespace

Level Config::Of(const std::string& area) const {
  const auto found = levels.find(area);
  return found == levels.end() ? Level{} : found->second;
}

Config Defaults(const Level& level) {
  Config config;
  for (const auto& info : match::AllLevels()) config.levels[info.area] = level;
  return config;
}

Config Load(const std::filesystem::path& file, Config config) {
  std::ifstream in(file, std::ios::binary);
  const json all = json::parse(in, nullptr, false);
  if (!all.is_object()) return config;
  int first = config.first_device, second = config.second_device;
  Read(all, "first_device", first);
  Read(all, "second_device", second);
  if (IsDevice(first)) config.first_device = first;
  if (IsDevice(second)) config.second_device = second;
  if (const auto room = all.find("room"); room != all.end() && room->is_object()) {
    std::string mode;
    Read(*room, "mode", mode);
    Read(*room, "to_win", config.room.to_win);
    Read(*room, "rounds", config.room.rounds);
    Read(*room, "in_order", config.room.in_order);
    Read(*room, "levels", config.room.levels);
    config.room.mode = mode == "points" ? match::Rules::Mode::Points : match::Rules::Mode::WinnerOnly;
    config.room = match::Cleaned(std::move(config.room));
  }
  if (const auto sounds = all.find("sounds"); sounds != all.end() && sounds->is_object()) {
    for (const auto& [name, field] : kSounds) {
      Read(*sounds, name, config.sounds.*field);
      config.sounds.*field = std::clamp(config.sounds.*field, 0, 100);
    }
  }
  const auto levels = all.find("levels");
  if (levels == all.end() || !levels->is_object()) return config;
  for (auto& [area, level] : config.levels) {
    const auto found = levels->find(area);
    if (found == levels->end() || !found->is_object()) continue;
    std::string vsync;
    Read(*found, "two_players", level.two_players);
    Read(*found, "fall_rescue", level.fall_rescue);
    Read(*found, "vsync", vsync);
    for (int i = 0; i < 3; ++i) if (vsync == kVSyncNames[i]) level.vsync = static_cast<VSync>(i);
  }
  return config;
}

bool Save(const std::filesystem::path& file, const Config& config) {
  json levels = json::object();
  for (const auto& [area, level] : config.levels) {
    levels[area] = {{"two_players", level.two_players}, {"vsync", kVSyncNames[static_cast<int>(level.vsync)]}, {"fall_rescue", level.fall_rescue}};
  }
  const json room = {{"mode", config.room.mode == match::Rules::Mode::Points ? "points" : "winner"}, {"to_win", config.room.to_win},
                     {"rounds", config.room.rounds}, {"in_order", config.room.in_order}, {"levels", config.room.levels}};
  json sounds = json::object();
  for (const auto& [name, field] : kSounds) sounds[name] = config.sounds.*field;
  // Not straight into the file: the game may end in the middle.
  auto part = file;
  part += ".new";
  {
    std::ofstream out(part, std::ios::binary);
    out << json{{"first_device", config.first_device}, {"second_device", config.second_device}, {"room", room}, {"sounds", std::move(sounds)}, {"levels", std::move(levels)}}.dump(2) << '\n';
    if (!out.flush()) return false;
  }
  std::error_code error;
  std::filesystem::rename(part, file, error);
  return !error;
}

int SecondDevice(int wanted, int first, unsigned connected) {
  const auto there = [&](int device) { return device >= kKeyboard || (device >= 0 && (connected >> device & 1)); };
  const bool first_on_keys = first >= kKeyboard;
  if (wanted != kAutomatic) return there(wanted) && (wanted != first || wanted == kKeyboard) ? wanted : -1;  // two fit on one keyboard
  for (int i = 0; i < kControllers; ++i) if (i != first && there(i)) return i;
  return first_on_keys ? -1 : kKeyboard;
}

Config Current() {
  const std::lock_guard lock(g_mutex);
  return g_config;
}

void Change(const Config& config) {
  const std::lock_guard lock(g_mutex);
  if (config == g_config) return;
  g_config = config;
  g_changed = true;
}

bool TakeChanged() {
  const std::lock_guard lock(g_mutex);
  return std::exchange(g_changed, false);
}

}  // namespace potcsr::config
