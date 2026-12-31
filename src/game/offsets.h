#pragma once
#include <cstddef>
#include <cstdint>

// All addresses of the game live here. They are absolute and only valid for the EXE with this hash (no ASLR).
// "found": how to find them again. The code of the EXE is encrypted on disk, so look at the running game.
namespace potcsr::game {

inline constexpr char kExeSha256[] = "b6847508b286e9c049675f07d5a44491aca05842284df17335dcad223cb86dd0";

// --- Levels. A level is one section (1-1PortRoyal_A), an area is what players call a level (1-1PortRoyal).

// int, index of the level that is running, same order as levels.txt. found: Biksell/asl (MIT), potc.asl "roomId".
inline constexpr std::uintptr_t kCurrentLevel = 0xF791B4;
// Level*, count. found: LevelFindByName 0x7F1BD0 walks over them.
inline constexpr std::uintptr_t kLevels = 0xF79178;
inline constexpr std::uintptr_t kLevelCount = 0xF79184;
// Level* of the title screen. found: SetLevel 0x7CF680 refuses to replace it.
inline constexpr std::uintptr_t kTitleLevel = 0xF79190;
// Area*. found: "area_start" -> loader, used everywhere with stride 0x1458.
inline constexpr std::uintptr_t kAreas = 0xF6B1DC;
// int, area of the current level or -1. found: written next to kCurrentLevel in 0x7B1B50.
inline constexpr std::uintptr_t kCurrentArea = 0xE0BDE8;

// int __thiscall ChangeSection(object*, data*), once per change, after the old section is gone. It keeps the old area as the previous
// one, and about 30 places only clean up (goals, scripts and scenes of the area, state of its sections) if the two differ or there is
// none. found: the only code that moves kCurrentArea to 0xE0BDEC
inline constexpr std::uintptr_t kChangeSection = 0x7B1B50;
// void (Area*), frees what the area remembers about its sections. ChangeSection does it for the previous area, but not without one.
// found: crash in 3-1, the next section wrote into the freed memory (0x870459)
inline constexpr std::uintptr_t kForgetArea = 0x86FAE0;

// LevelLoader object, its field +0xC is the level to go to, -1 for none. found: "newlevel=" in the script action
// CompleteLevel (0x8E54C0) and every other place that changes levels ends in SetLevel.
inline constexpr std::uintptr_t kLevelLoader = 0xE13FB0;
inline constexpr std::uintptr_t kNextLevel = 0xE13FBC;
// bool __thiscall SetLevel(LevelLoader*, int level, int)
inline constexpr std::uintptr_t kSetLevel = 0x7CF680;

// int, 1 while a loading screen is up. found: Biksell/asl (MIT), potc.asl "loading".
inline constexpr std::uintptr_t kLoading = 0xE171A4;

// int, both 0 in story mode and 1 in free play. found: door of a level in the hub, story branch at 0x91DC9B.
inline constexpr std::uintptr_t kFreePlay = 0xF7765C;
inline constexpr std::uintptr_t kFreePlayParty = 0xF77648;
// int, the hub sets it to 1 after it asked for a story level (0x91DCB2).
inline constexpr std::uintptr_t kStoryStarted = 0xF77654;

// What "new game" on the title screen does after SetLevel (0x7F32B1).
// void SetTransition()
inline constexpr std::uintptr_t kSetTransition = 0x949C70;
// void __thiscall (object*, bool) with the object at kTitleFlow
inline constexpr std::uintptr_t kLeaveTitle = 0x65F900;
inline constexpr std::uintptr_t kTitleFlow = 0xF67788;

// --- Input devices

// {int device, bool active, bool} for each of the four players, device -1 is none. The page "press any key" clears it (0x6679E0)
// and fills it again when somebody presses something. found: compared the memory of a match with and without working input
inline constexpr std::uintptr_t kPlayerDevices = 0xE58550;
inline constexpr std::uintptr_t kPlayerActive = kPlayerDevices + 4;
// Devices 0 to 3 are the controllers of XInput. The flag "connected" (0xE54230 + 0x94 * device) is no help: for controllers it is
// only set while they belong to a player.
inline constexpr int kDeviceCount = 14;
// void (int player, int device). found: called when somebody presses a key on that page (0x671CCE)
inline constexpr std::uintptr_t kSetDevice = 0x472390;
inline constexpr int kFirstKeyboard = 10;  // 10 to 13 are the halves of the keyboard, kSetDevice picks the right one
// Input* [4], controllers that wait for a figure, and how many. 0x8800D0 adds one, a figure takes the first one (0x880525).
inline constexpr std::uintptr_t kWaitingQueue = 0xF7D4D4;
inline constexpr std::uintptr_t kWaitingPlayers = 0xF7D4F4;
// void (Input*, int device), what a button on a new controller does in a level: gives the device to the player and queues them (0x880B8E).
// Input** at kInputs, one for each player, its first int is the number of the player (0x6D8D31).
inline constexpr std::uintptr_t kJoin = 0x880150, kInputs = 0xF6CDE4;
// Places of the players at [kSeats] + kSeatSize * player, the first field is their Input* or nullptr. kFigureInput points to one of them.
inline constexpr std::uintptr_t kSeats = 0xF6D05C, kSeatSize = 0x68;
// void (), empties the queue. The game does this in every section but forgets the count, and then gives the second figure to nobody.
// found: the only code that writes the whole queue
inline constexpr std::uintptr_t kForgetWaitingPlayers = 0x87FF10;
// Character* [16], the first two belong to the players. found: 0x6B5DC0 looks there for the figure of a controller
inline constexpr std::uintptr_t kFigures = 0xF772F0;
inline constexpr std::uintptr_t kFigureFlags = 0x50;
inline constexpr unsigned kFigurePlayed = 0x400;
inline constexpr std::uintptr_t kFigureInput = 0x6C4;  // Input**, points to nullptr without a controller
// bool, for each of the first two figures: a player had it when the last section ended, 0x20 bytes apart. The figures of the next
// section start like that (0x8BEB59). "New game" sets the first one (0x89DCF3), a level that is started directly has to do it itself.
// Without the first one the player has no figure until a button is pressed, with a wrong second one it belongs to nobody.
inline constexpr std::uintptr_t kFigureWasPlayed = 0xF7734D;
// int (Character* from, Character* to, int, int), hands a figure over to another one, 0 if that is not possible. A third figure that
// wants to be played (0x880DB5) looks for one of the first two without a player. With two players there is none, and the game
// calls this with nullptr. found: crash dumps from 3-3 at 0x7C046D
inline constexpr std::uintptr_t kSwapFigure = 0x7C1D80;

// --- Cutscenes

// LegoCutscenes*. found: vtable 0xBED04C
inline constexpr std::uintptr_t kCutscenes = 0xE39FB8;
// bool at LegoCutscenes+0xA0, "lego.cutscenes.AlwaysAllowSkip" (0x6B6500): films can be skipped the first time too.
inline constexpr std::uintptr_t kAlwaysAllowSkip = 0xA0;
// First Film* at LegoCutscenes+0x28 (0x6DA4DD).
inline constexpr std::uintptr_t kFirstFilm = 0x28;
// bool __thiscall PlayFilm(LegoCutscenes*, const Film*, int level (-1), bool, void*), as in 0x7704D0
inline constexpr std::uintptr_t kPlayFilm = 0x7650A0;
// Two records of the films that were played. Which one counts depends on the film (0x6FF1B0). A section does not play
// its film again if it is on record, and an intro section without its film never ends. Both are written by 0x715CB0.
// PlayedFilm* at LegoCutscenes+0x8C, since the game was started
inline constexpr std::uintptr_t kFirstPlayedFilm = 0x8C;
// uint32[], one bit per film, bit number Film::number, part of the save game
inline constexpr std::uintptr_t kFilmsSeen = 0xF6D098;

// PlayingFilm* at LegoCutscenes+0x9C, the film on the screen, null without one (set 0x7B3084, cleared 0x7B3BC5).
inline constexpr std::uintptr_t kPlayingFilm = 0x9C;

// --- Pause

// Object*, its int at +0xF90 is 1 while the game is paused. The main loop (0x7B4090) then moves nothing. The start button
// flips it and also opens the menu, setting it alone only stops the world.
inline constexpr std::uintptr_t kPauseOwner = 0xF67A14;
inline constexpr std::uintptr_t kPaused = 0xF90;

// float, how much of the picture is still covered by the fade after a loading screen, 1 to 0. found: the only value that
// runs like that while a section fades in (memory compared 100 times per second).
inline constexpr std::uintptr_t kScreenFade = 0xE18008;

// float, seconds without input on the title screen. At [0xF7EA58] the trailer starts and swallows a level that is about to
// load. found: request of the film "attract", 0x91DD4A
inline constexpr std::uintptr_t kIdleTime = 0xF7EA5C;
// int, number of the film that is wanted or playing, 0 is the trailer, -1 none. found: 0x6CF110
inline constexpr std::uintptr_t kFullScreenFilm = 0xE19CDC;
// int KeepPlaying(), called for each picture of such a film. 2 ends it, after a button for example (0x85C768).
inline constexpr std::uintptr_t kKeepPlaying = 0x85C750;

// int KindOfGround(), of the last search for the ground. 3 is deadly, like a chasm. found: 0x81FC7A, asked at 0x8BD7EB
inline constexpr std::uintptr_t kKindOfGround = 0x823620;

// --- Extras

// ExtraList*. found: table of the names "CHEAT_..."
// const char*(int language), -1: the current one. "GERMAN", "ENGLISH" and so on. Found through the strings. The game reads it from
// the registry (0x52E060), where the install script of Steam puts the language that is set for the game in Steam.
inline constexpr std::uintptr_t kLanguageName = 0x471940;

inline constexpr std::uintptr_t kExtras = 0xE1882C;
// The kind CHEAT_DOOMEDRECOVERY, its translated name is the char* at +4.
inline constexpr std::uintptr_t kFallRescue = 0xE1B508;
// int SetExtra(const void* kind, int on), does not ask whether it was bought
inline constexpr std::uintptr_t kSetExtra = 0x8215D0;
// void ExtrasOff(int only_scores)
inline constexpr std::uintptr_t kExtrasOff = 0x8217D0;

// --- Menus. Most of it from pirates-tweaks, docs/RESEARCH.md 7.1 and 7.2, checked in the code.

// Page[], int
inline constexpr std::uintptr_t kPages = 0xDFF220;
inline constexpr std::uintptr_t kPageCount = 0xDFF1D0;
inline constexpr int kMaxPages = 128;
inline constexpr int kPausePage = 2;
// int, pages of a level that lie on top of each other, 0: no menu is open
inline constexpr std::uintptr_t kMenuDepth = 0xDFF1C8;
inline constexpr std::uintptr_t kPauseDraw = 0x9351A0;
inline constexpr std::uintptr_t kPauseUpdate = 0x934F20;
// void DrawRow(void* menu, const char* utf8)
inline constexpr std::uintptr_t kDrawRow = 0x7E0B60;
inline constexpr std::uintptr_t kRowColor = 0xF566A0;  // 3 bytes
// int, sound to play next and the one for "select"
inline constexpr std::uintptr_t kPendingSound = 0xDFF1C4;
inline constexpr std::uintptr_t kSelectSound = 0xDFF1D8;
// The object of a page. The row under the cursor is the int16 at kMenuRowNow (0x5A5B90), kMenuCursor gets a copy of it in every frame.
inline constexpr std::size_t kMenuRowNow = 0xA, kMenuFirstRow = 0xE, kMenuLastRow = 0x12, kMenuCursor = 0x34, kMenuSelect = 0x64, kMenuBack = 0x68, kMenuRowsDrawn = 0x8C;
// Translated texts, char** at +4 (0x81A650)
inline constexpr std::uintptr_t kTexts = 0xE177A0;
inline constexpr int kTextResume = 0x21, kTextOptions = 0x22, kTextDropOut = 0x25;
// "Drop out" in the pause menu is there with two players (0x935287) and logs out the one who opened the menu (0x935034).
// int (), figures that somebody plays
inline constexpr std::uintptr_t kCountPlayers = 0x7D20D0;
// int, 1 when the menu was opened with Escape, so by nobody in particular
inline constexpr std::uintptr_t kPausedByNobody = 0xF7F7B4;
// The game shows it in grey and refuses it while one of these says so (0x935290): bool __thiscall of [[0xE39F58]+0x28],
// slot 0x19C of the object at 0xF6CE1C, and an int. The meaning of each is not known.
inline constexpr std::uintptr_t kDropOutOwner = 0xE39F58, kDropOutBusy = 0x827F30, kDropOutGame = 0xF6CE1C, kDropOutLocked = 0xF79354;
inline constexpr std::size_t kDropOutChild = 0x28, kDropOutGameSlot = 0x19C;
// int, not 0: the menu has no row "extras", so "drop out" is one row higher
inline constexpr std::uintptr_t kNoExtrasRow = 0xF7771C;
// void DrawGreyRow(void* menu, const char* utf8, int alpha), alpha is the int at kMenuAlpha times the double at kGreyFactor (0x93523F)
inline constexpr std::uintptr_t kDrawGreyRow = 0x5B4520, kMenuAlpha = 0xF576D0, kGreyFactor = 0xA727B0;

// float, from one row of a GUIMenu to the next, 0.03 in the title menu. Measured: the field at +0xA4 of the rows is a multiple of it.
inline constexpr std::size_t kMenuRowDistance = 0x114;
// Slot of GUIMenu::OnEvent in the vtable 0xBC648C: int __thiscall (menu, int event, void* data)
inline constexpr std::uintptr_t kMenuEventSlot = 0xBC649C;
// GUIMenuEntry* __thiscall (menu, const char* name)
inline constexpr std::uintptr_t kFindMenuEntry = 0x5ABC20;
// GUIMenuEntry* __thiscall (menu, int row), -1 for the cursor
inline constexpr std::uintptr_t kEntryUnderCursor = 0x5B7370;
// void* (size_t)
inline constexpr std::uintptr_t kGuiAllocate = 0x5A5840;
// GUIMenuEntry* __thiscall (memory, const GUIMenuEntry* source)
inline constexpr std::uintptr_t kCopyMenuEntry = 0x5C1420;
inline constexpr std::size_t kMenuEntrySize = 0xC0;
// void* __thiscall (CString*, const char*)
inline constexpr std::uintptr_t kSetGuiText = 0x678BA0;
// void __thiscall (list, entry, after), after null: at the end
inline constexpr std::uintptr_t kInsertMenuEntry = 0x67A9D0;
// Widget* __thiscall (widget, const char* name)
inline constexpr std::uintptr_t kFindWidget = 0x5B0780;
// CString with the name of a widget, its characters are at [+0x10]+2
inline constexpr std::size_t kWidgetNameText = 0xC, kWidgetName = 0x10, kWidgetText = 0xF8;
inline constexpr std::size_t kMenuEntries = 0x78;
inline constexpr std::size_t kEntryPrevious = 4, kEntryPlatforms = 0x58, kEntryLabel = 0x78, kEntryPage = 0x80, kEntryVisual = 0x8C, kEntryOwned = 0xA0;
// First entry, and the next one of an entry
inline constexpr std::size_t kMenuFirstEntry = 0x7C, kEntryNext = 8;
inline constexpr std::size_t kMenuRow = 0x1D0;  // int, the cursor
// void __thiscall (menu, bool on, int row, 0, 0), look of a row, -1 for the cursor
inline constexpr std::uintptr_t kMarkEntry = 0x5C2CC0;
// void __thiscall (menu, int player, int row, bool absolute)
inline constexpr std::uintptr_t kSetMenuCursor = 0x5B75B0;

// The pages of the title screen. Object*, the list of open pages is a part of it.
inline constexpr std::uintptr_t kGui = 0xF57874;
inline constexpr std::size_t kOpenPages = 0x9A0;
// Page* __thiscall (open pages, const char* name)
inline constexpr std::uintptr_t kFindPage = 0x5B57F0;
// void __thiscall (open pages, page, int remember, int mode, int only_if_closed), lays the page out again
inline constexpr std::uintptr_t kShowPage = 0x5BD1B0;
// void __thiscall (open pages, int layer), -1: all of them
inline constexpr std::uintptr_t kClosePages = 0x5BD340;
// void __thiscall (title flow, int page), does nothing while another page is wanted (0x65F830)
inline constexpr std::uintptr_t kWantPage = 0x65F830;
// In the title flow: the page that is open, the wanted one or -1, and its object. 0: none, a level is played.
inline constexpr std::size_t kFlowPage = 0x418, kFlowWanted = 0x41C, kFlowWantedObject = 0x428, kFlowObjects = 0x310;
inline constexpr int kPageMainMenu = 5;
// bool __thiscall (saver), asked before nearly every save. found: the row "back" of the options in the pause menu saves (0x93664F),
// and without a chosen slot that opens page 25, the slots, over the level
inline constexpr std::uintptr_t kMaySave = 0x662A80;
// void __thiscall (title flow), tells the open page that a menu is done. found: crash at 0x65F8A0 after "Use current display mode" or
// "Revert" of the video settings in a level (0x5A9C70). There page 0 is open, which has no object.
inline constexpr std::uintptr_t kPageDone = 0x65F890;
// void __thiscall (receiver, signal*, data*), gets the signals of the title flow. found: crash at 0x75F8A5, once, when a match began
// while the page after "New Game" was open. Some callers of kSendSignal (0x65DFDB) have no data for kGameSignal, it sends kNoData
// then, and this function takes -1 out of it as an object. kTakeSignalBase is what it calls first, that one can stand it.
inline constexpr std::uintptr_t kTakeSignal = 0x75F830, kTakeSignalBase = 0x66EC70;
inline constexpr std::uintptr_t kGameSignal = 0xF67CBC, kNoData = 0xC943F4;
inline constexpr std::uintptr_t kSendSignal = 0x4714E0;  // void __thiscall (signal*, filter, data*)

// --- Sounds

// Table of all sounds from Audio\\samples.cfg, kSoundSize bytes each, and the number of the last one. found: the menus play their sounds
// with kPlaySound (0x5A6723), which looks up the number there.
inline constexpr std::uintptr_t kSoundTable = 0xF589C4, kSoundCount = 0xF589C8;
// In an entry: char* its name, NuSoundSample*. In the sample: int, 1 while it is loaded (0x511F60)
inline constexpr std::size_t kSoundSize = 0x80, kSoundName = 0x8, kSoundSample = 0xC, kSampleLoaded = 0x78;
// void __thiscall Play(SoundManager*, int16 number, const Vec* position, NuSoundHandle*, float volume, float pitch, int, int)
inline constexpr std::uintptr_t kPlaySound = 0x5CFD40;
// void __cdecl Load(entry), counts its users. The game does that at the start with all sounds that are always there (0x5D1870).
inline constexpr std::uintptr_t kLoadSound = 0x5D0A30;
// Copies of a sample. It has its size in bytes at kSampleSize, WAVEFORMATEX* at kSampleFormat and a handle of its memory at kSampleHandle.
// The game moves that memory around. void* __cdecl kLockMemory(handle, 0) holds it in place until void __cdecl kUnlockMemory(handle).
// It is locked already if the int at kSampleLocks is not 0, then the address is at kSampleData. found: how a voice gets its data (0x514BF0)
inline constexpr std::size_t kSampleSize = 0x8, kSampleFormat = 0x70, kSampleHandle = 0x40, kSampleData = 0x3C, kSampleLocks = 0x44;
inline constexpr std::uintptr_t kLockMemory = 0x4C1730, kUnlockMemory = 0x4C17E0;
// float in an entry, multiplied with the volume of kPlaySound (0x5CF945)
inline constexpr std::size_t kSoundVolume = 0x50;
// IXAudio2MasteringVoice*, everything the game plays goes through it. found: result of CreateMasteringVoice at 0x51562C
inline constexpr std::uintptr_t kMasterVoice = 0xF41920;
// EdSceneHelper*, its slots of scenes begin at kFirstScene (0x573F10). A scene has its parts in a list by type (0x65E560), the type of
// SoundManager is the int at kSoundManagerType.
inline constexpr std::uintptr_t kScenes = 0xF56210, kSoundManagerType = 0xE3A1E4, kSoundManagerTable = 0xBC8AD4;
inline constexpr std::size_t kFirstScene = 0x8, kSceneSlots = 300, kSceneOfSlot = 0x6C, kSceneParts = 0x44;

// --- Tutorial messages at the bottom of the screen ("HINT_TAG1" and so on). The pictures of buttons in the world are something else.

// void (void* section, Hint*, int, int), every way to show one ends here, nullptr takes it away. Which ones the player knows is part of
// the save game (32 bits at [0xF7795C]). found: table of the names -> 0x40F140 -> LegoHints (0x9587F0)
inline constexpr std::uintptr_t kShowHint = 0x7E2680;
// Hint*, the one on the screen
inline constexpr std::uintptr_t kHint = 0xF77954;

// --- Random numbers

// uint32, state of the generator that nearly everything uses (0x4611F0 and its neighbours, over 300 callers)
inline constexpr std::uintptr_t kRandom = 0xE49F4C;
// uint32, 16 bits of it used: the older generator of the characters (0x6AF410). 0x6AF430 sets both when the game starts.
inline constexpr std::uintptr_t kRandomOld = 0xE0C238;

// --- Font

// GameFont* (font.cpp), loaded by 0x5A8B00 and used by the text output 0x5A7A80. Layout from the loader 0x49EA20.
inline constexpr std::uintptr_t kFont = 0xF57828;
// int in the material of the font: number of its texture (0x49DBBF)
inline constexpr std::size_t kMaterialTexture = 0xDB0;
// GameTexture*[], int. The entry of a number is one before it (0x49B460).
inline constexpr std::uintptr_t kTextures = 0xE661E8;
inline constexpr std::uintptr_t kTextureCount = 0xE661F0;
// IDirect3DTexture9* in the resource of a texture, seen in the running game
inline constexpr std::size_t kResourceTexture = 0x2C;

// --- Files

// char*, "DisneyInteractiveStudios" and "LEGOPirates". 0x52ECC0 builds the folder of the save games from them on
// every access: %APPDATA%\<company>\<game>\SavedGames\Slot<n>.
inline constexpr std::uintptr_t kCompanyFolder = 0xDB7778;
inline constexpr std::uintptr_t kGameFolder = 0xDB777C;

// int, 0: the game stands still while its window is not in front (0x4C4A76), otherwise it only sleeps 1 ms per frame.
// The command line option -NoFocus_Process sets it (0x52E841).
inline constexpr std::uintptr_t kRunInBackground = 0xDB7770;

// bool, copied to D3DPRESENT_PARAMETERS::Windowed (0x535A65). Set at 0x537EE2 for the benchmark mode only, right before
// the window is created.
inline constexpr std::uintptr_t kWindowed = 0xF46570;
// int[2] each: size of the picture in full screen and in a window, from pcconfig.txt (functions 0x52D640 to 0x52D6A0)
inline constexpr std::uintptr_t kScreenSize = 0xDB7C4C, kWindowSize = 0xDB7C54;
// char[1024], path of pcconfig.txt, where the game also writes its settings. found: the text in memory, object at 0xDB7840
inline constexpr std::uintptr_t kSettingsPath = 0xDB7844;

// Free memory is kept in lists. void*(void** list) takes the first block out, void(void** list, void* block) puts one back.
// found: the import InterlockedCompareExchange (0xA3217C), these are the two short functions that use it.
inline constexpr std::uintptr_t kTakeBlock = 0x468D60;
inline constexpr std::uintptr_t kPutBlock = 0x468D30;

// The object behind the Direct3D device. int each: VSync as it is, and as it shall be. 0 off, 1 on, 2 waits for 30 pictures per second
// (0x53651A). found: "VerticalSync" in pcconfig.txt -> 0xDB7C68 -> the page with the video options (0x5A9400)
inline constexpr std::uintptr_t kDisplay = 0xF45F10, kVSyncNow = kDisplay + 0x604, kVSyncWanted = kDisplay + 0x668;
// void __thiscall (display, int 1), resets the device with what is wanted and writes pcconfig.txt
inline constexpr std::uintptr_t kApplyDisplay = 0x535A10;
// Three locks that the game holds while it handles the messages of its window (0x4C4A30), in the order in which it takes them: the
// critical section, void __cdecl to take it, void __cdecl to give it back. The options reset the device without them. With them the game
// can freeze: kApplyDisplay waits for the lock of the shaders (0xF157E8), a loading thread holds that one and waits for the last of these.
// found: stacks of a frozen game
struct FrameLock { std::uintptr_t section, take, give; };
inline constexpr FrameLock kFrameLocks[] = {{0xF237EC, 0x4C52F0, 0x4C5300}, {0xF42394, 0x517940, 0x517950}, {0xE68214, 0x4A0870, 0x4A08A0}};

// char*, title of the game. The lock against a second copy is the mutex "TTALES-{<title>}" (0x52EAC7).
inline constexpr std::uintptr_t kGameTitle = 0xDB7774;

// --- Imports of the EXE (address of the slot). found: pefile

inline constexpr std::uintptr_t kImportRegQueryValueExA = 0xA32000;  // 0x52E0D5 asks for "LanguageVal"
inline constexpr std::uintptr_t kImportPeekMessageA = 0xA32288;
inline constexpr std::uintptr_t kImportCreateWindowExA = 0xA322D4;
inline constexpr std::uintptr_t kImportXInputGetCapabilities = 0xA32330;
inline constexpr std::uintptr_t kImportXInputGetState = 0xA32334;

// --- Structures

#pragma pack(push, 1)
struct Film {  // found: 0x6DA4F0 (next, level), 0x6FF1CA (number), 0x7B2ECE (next_level)
  std::byte unknown0[0x4];
  const Film* next;
  std::byte unknown1[0x8];
  std::int16_t level;  // section it belongs to, -1 for none
  std::byte unknown2[0x4];
  std::uint16_t number;
  std::byte unknown3[0xC];
  std::int16_t next_level;  // where the game goes after the film
};
struct Level {  // found: 0x7F1BD0 (name, size), 0x7B1E36 (index, area), level loader 0x7F47D0 (flags)
  std::byte unknown0[0x48];
  const char* name;
  std::byte unknown1[0x10];
  std::int16_t index;
  std::int8_t episode;
  std::int8_t area;  // -1 for none
  std::byte unknown2[0x28];
  std::uint64_t flags;
  std::byte unknown3[0x8];
};
struct PlayingFilm {  // found: 0x6DAAD0, what the second button of "skip?" does
  std::byte unknown0[0x10];
  std::byte* scene;  // its flags at +0x8C
  std::byte unknown1[0x8];
  float skip_prompt;  // seconds left to confirm
  std::uint8_t flags;
};
inline constexpr std::uint8_t kFilmCanBeSkipped = 1, kFilmSkipped = 2;
inline constexpr std::uint32_t kSceneSkip = 0x1000;
struct Extra {  // found: 0x8215D0
  const void* kind;
  std::byte unknown0[0xF];
  std::uint8_t on;
  std::byte unknown1[0x4];
};
struct ExtraList {
  Extra* extras;
  int count;
};
struct Page {
  int id;
  void* open;
  void* draw;
  void* update;
  void* close;
  std::byte unknown0[0x8];
};
static_assert(sizeof(Extra) == 0x18 && offsetof(Extra, on) == 0x13 && sizeof(Page) == 28);
struct PlayedFilm {
  PlayedFilm* next;
  PlayedFilm* previous;
  const Film* film;
};
static_assert(offsetof(Film, level) == 0x10 && offsetof(Film, number) == 0x16 && offsetof(Film, next_level) == 0x24);
static_assert(offsetof(PlayingFilm, skip_prompt) == 0x1C && offsetof(PlayingFilm, flags) == 0x20);
static_assert(sizeof(Level) == 0x98);

struct Area {  // found: 0x6AA830 looks for the status level of an area
  std::byte unknown0[0x40];
  char file[0x20];           // "1-1PortRoyal"
  std::int16_t levels[0x30];  // in the order of areas.txt
  std::uint32_t flags;
  std::byte unknown1[0x2D];
  std::uint8_t level_count;
  std::byte unknown2[0x1366];
};
static_assert(sizeof(Area) == 0x1458);
#pragma pack(pop)

inline constexpr std::uint64_t kStatusLevel = 0x400;  // the results screen

}  // namespace potcsr::game
