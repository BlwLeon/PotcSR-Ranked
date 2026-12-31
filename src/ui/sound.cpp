#include "ui/sound.h"

#include <windows.h>
#include <mmsystem.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <format>
#include <optional>
#include <utility>
#include <vector>

#include "config/config.h"
#include "core/log.h"
#include "game/game.h"
#include "game/pad.h"
#include "game/sound.h"
#include "game/watch.h"

namespace potcsr::ui {
namespace {

struct Sound {
  const char* name;  // in Audio\\samples.cfg
  int config::Sounds::*volume;
};

// In the order of Cue
constexpr Sound kSounds[] = {{"BellSml", &config::Sounds::found}, {"MenuMove", &config::Sounds::tick}, {"Brick_Score", &config::Sounds::go},
                             {"CannonLrg", &config::Sounds::round}, {"TruePirate_100pc", &config::Sounds::match}};

std::atomic<int> g_preview = -1;
bool g_muted = false;
float g_game_volume = 1;

// We play them ourselves: the game drops all its sounds when a level loads, and can be silent meanwhile.
std::array<std::optional<game::Wave>, std::size(kSounds)> g_waves;

struct WaveFile {
  char riff[4] = {'R', 'I', 'F', 'F'};
  std::uint32_t rest = 0;
  char wave[8] = {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '};
  std::uint32_t format_size = 16;
  std::uint16_t format = 1, channels = 1;
  std::uint32_t rate = 0, bytes_per_second = 0;
  std::uint16_t block = 2, bits = 16;
  char data[4] = {'d', 'a', 't', 'a'};
  std::uint32_t size = 0;
};
static_assert(sizeof(WaveFile) == 44);

// The game plays everything quieter than its samples are. Measured at the loudness Windows reports: 0.18 for the bell, the cannon and the drums.
constexpr float kLikeTheGame = 0.18f;

void PlayWave(const game::Wave& wave, float volume, double silence) {
  static std::vector<char> file;           // Windows reads it while it plays
  PlaySoundW(nullptr, nullptr, 0);         // so nobody may read it any more
  const auto before = static_cast<std::size_t>(silence * wave.rate);
  const auto size = static_cast<std::uint32_t>((before + wave.samples.size()) * 2);
  const auto rate = static_cast<std::uint32_t>(wave.rate);
  const WaveFile head{.rest = size + 36, .rate = rate, .bytes_per_second = rate * 2, .size = size};
  file.assign(sizeof(head) + size, 0);
  std::memcpy(file.data(), &head, sizeof(head));
  auto* const out = reinterpret_cast<std::int16_t*>(file.data() + sizeof(head)) + before;
  for (std::size_t i = 0; i < wave.samples.size(); ++i) out[i] = static_cast<std::int16_t>(std::clamp(static_cast<float>(wave.samples[i]) * volume, -32768.0f, 32767.0f));
  PlaySoundW(reinterpret_cast<const wchar_t*>(file.data()), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

void PlayAfter(Cue cue, double silence) {
  const auto number = static_cast<std::size_t>(cue);
  const auto volumes = config::Current().sounds;
  const int percent = volumes.all * (volumes.*kSounds[number].volume);  // of 100 * 100
  if (!percent) return;
  const auto& wave = g_waves[number];
  log::Info("sound {}{}", kSounds[number].name, wave ? std::format(", volume {:.2f}", percent / 10000.0) : ": not loaded");
  if (wave) PlayWave(*wave, wave->volume * kLikeTheGame * static_cast<float>(percent) / 10000, silence);
  else if (cue == Cue::Found) MessageBeep(MB_OK);  // for somebody who may not look at the screen
}

// Many of them are only loaded when we ask for it, and that takes a moment.
void CopySounds() {
  static bool asked = false;
  if (!asked) {
    const auto state = game::ReadState();
    if (state.level < 0 || state.loading) return;
    asked = true;
    for (const Sound& sound : kSounds) asked &= game::KeepSoundLoaded(sound.name);
  }
  for (std::size_t i = 0; i < g_waves.size(); ++i) if (!g_waves[i]) g_waves[i] = game::CopySound(kSounds[i].name);
}

}  // namespace

void Play(Cue cue) { PlayAfter(cue, cue == Cue::MatchEnd ? kDrums : 0); }

void Preview(Cue cue) { g_preview = static_cast<int>(cue); }

void MuteGame(bool mute) {
  if (mute != g_muted) log::Info("sounds of the game: {}", mute ? "off" : "on");
  g_muted = mute;
}

void TickSounds() {
  static int wait = 0;
  if (++wait % 30 == 0 && !std::ranges::all_of(g_waves, [](const auto& wave) { return wave.has_value(); })) CopySounds();
  if (const int cue = g_preview.exchange(-1); cue >= 0) PlayAfter(static_cast<Cue>(cue), 0);

  constexpr double kFadeIn = 1;
  static double last = 0;
  const double now = game::Now(), passed = std::min(now - std::exchange(last, now), 0.1);
  const float volume = g_muted ? 0 : std::min(1.0f, g_game_volume + static_cast<float>(passed / kFadeIn));
  if (volume != g_game_volume) game::SetGameVolume(g_game_volume = volume);
}

void BlinkInTaskBar() {
  if (game::InFront()) return;
  for (HWND window = nullptr; (window = FindWindowExW(nullptr, window, L"TTalesWindow", nullptr));) {
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    FLASHWINFO flash{.cbSize = sizeof(flash), .hwnd = window, .dwFlags = FLASHW_TRAY | FLASHW_TIMERNOFG, .uCount = 10};
    if (process == GetCurrentProcessId()) FlashWindowEx(&flash);
  }
}

}  // namespace potcsr::ui
