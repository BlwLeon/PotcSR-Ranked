#include "game/sound.h"

#include <windows.h>
#include <mmreg.h>

#include <cstdint>
#include <cstring>
#include <map>
#include <string>

#include "core/log.h"
#include "game/game.h"
#include "game/offsets.h"

namespace potcsr::game {
namespace {

struct Sound {
  int number = -1;
  std::uintptr_t entry = 0;
  bool kept = false;
};

// The table is filled once while the game starts.
Sound* Find(const char* name) {
  static std::map<std::string, Sound> known;
  if (const auto it = known.find(name); it != known.end()) return &it->second;
  std::uintptr_t table = 0;
  int last = 0;
  if (!SafeRead(kSoundTable, &table, sizeof(table)) || !table || !SafeRead(kSoundCount, &last, sizeof(last))) return nullptr;
  for (int i = 0; i < last; ++i) {
    const std::uintptr_t entry = table + static_cast<std::uintptr_t>(i) * kSoundSize;
    std::uintptr_t text = 0;
    char own[64]{};
    if (!SafeRead(entry + kSoundName, &text, sizeof(text)) || !text || !SafeRead(text, own, std::strlen(name) + 1)) continue;
    if (std::strcmp(own, name) == 0) return &(known[name] = {.number = i, .entry = entry});
  }
  return nullptr;
}

// Only some scenes have an object for sounds, which ones changes with the level.
void* SoundManager() {
  std::uintptr_t scenes = 0;
  std::uintptr_t slots[kSceneSlots]{};
  unsigned type = 0;
  if (!SafeRead(kScenes, &scenes, sizeof(scenes)) || !scenes || !SafeRead(scenes + kFirstScene, slots, sizeof(slots)) || !SafeRead(kSoundManagerType, &type, sizeof(type))) return nullptr;
  for (const std::uintptr_t slot : slots) {
    std::uintptr_t scene = 0, manager = 0, kind = 0;
    if (!slot || !SafeRead(slot + kSceneOfSlot, &scene, sizeof(scene)) || !scene) continue;
    if (!SafeRead(scene + kSceneParts + type * 4, &manager, sizeof(manager)) || !manager) continue;
    if (SafeRead(manager, &kind, sizeof(kind)) && kind == kSoundManagerTable) return reinterpret_cast<void*>(manager);
  }
  return nullptr;
}

}  // namespace

bool SoundLoaded(const char* name) {
  const Sound* const sound = Find(name);
  std::uintptr_t sample = 0;
  int loaded = 0;
  return sound && SafeRead(sound->entry + kSoundSample, &sample, sizeof(sample)) && sample && SafeRead(sample + kSampleLoaded, &loaded, sizeof(loaded)) && loaded == 1;
}

bool KeepSoundLoaded(const char* name) {
  Sound* const sound = Find(name);
  if (!sound) return false;
  if (!sound->kept) reinterpret_cast<void(__cdecl*)(std::uintptr_t)>(kLoadSound)(sound->entry);
  return sound->kept = true;
}

std::optional<Wave> CopySound(const char* name) {
  if (!SoundLoaded(name)) return std::nullopt;
  const Sound* const sound = Find(name);
  const std::uintptr_t sample = *reinterpret_cast<std::uintptr_t*>(sound->entry + kSoundSample);
  const auto at = [&]<class T>(std::size_t offset, T) { return *reinterpret_cast<T*>(sample + offset); };
  const std::size_t size = at(kSampleSize, 0u);
  WAVEFORMATEX format{};
  if (!size || size > (4u << 20) || !SafeRead(at(kSampleFormat, std::uintptr_t{}), &format, 16)) return std::nullopt;
  if (format.wFormatTag != WAVE_FORMAT_PCM || format.nChannels != 1 || format.wBitsPerSample != 16) {
    log::Info("sound {}: another format", name);
    return std::nullopt;
  }
  Wave wave{.samples = std::vector<std::int16_t>(size / 2), .rate = static_cast<int>(format.nSamplesPerSec), .volume = *reinterpret_cast<float*>(sound->entry + kSoundVolume)};
  const auto handle = at(kSampleHandle, std::uintptr_t{});
  const bool locked = at(kSampleLocks, 0) != 0;
  const auto data = locked ? at(kSampleData, std::uintptr_t{}) : reinterpret_cast<std::uintptr_t(__cdecl*)(std::uintptr_t, int)>(kLockMemory)(handle, 0);
  const bool copied = data && SafeRead(data, wave.samples.data(), wave.samples.size() * 2);
  if (!locked && data) reinterpret_cast<void(__cdecl*)(std::uintptr_t)>(kUnlockMemory)(handle);
  if (!copied) return std::nullopt;
  return wave;
}

void SetGameVolume(float volume) {
  static std::optional<float> own;
  void* voice = nullptr;
  if (!SafeRead(kMasterVoice, &voice, sizeof(voice)) || !voice) return;
  // IXAudio2Voice of XAudio2_4.dll: SetVolume is number 12, GetVolume number 13 (by the size of their parameters)
  void** const functions = *static_cast<void***>(voice);
  if (!own) reinterpret_cast<void(__stdcall*)(void*, float*)>(functions[13])(voice, &own.emplace());
  reinterpret_cast<HRESULT(__stdcall*)(void*, float, UINT32)>(functions[12])(voice, *own * volume, 0);
}

}  // namespace potcsr::game
