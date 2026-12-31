# How the mod works

## Getting into the game

The game loads `XINPUT1_3.dll` for controllers. Windows looks in the game folder first, so that's what the mod is called. It passes all controller calls on to the real one, so controllers work like before. (Transition layers can maybe break)

The first thing it does is check the SHA-256 of `LEGOPirates.exe`. All addresses are only right for version 1.1.0.0, so with anything else (e.g. steamless) it shows a message and does nothing.

The EXE is encrypted on disk by Steam's DRM. The mod doesn't touch that. It waits until the game runs normally and only changes things in memory. Nothing is written to the EXE or any other file of the game.

## Loading a level

The mod starts a level the same way "New Game" does, just with another level. That works for all 20, straight from the main menu, without the hub and without unlocking anything.

A level is made of up to five sections (`1-1PortRoyal_A`, `_B`, `_C`) and ends with a results screen (`1-1PortRoyal_Status`). The switch to that results screen is where the timer stops.

## Starting together

Everyone loads, then the mod holds the game. When all are ready, the host picks a start time 3 seconds ahead and sends it. The clocks of two PCs are never the same, so the games compare them with a few pings first.

With two games on one PC and a simulated bad connection (40 to 80 ms delay, 10 to 15% packet loss) the starts were at most 23 ms apart. I haven't measured it between two real PCs. (While testing America to Europe worked without a noticeable delay)

After the start everyone plays their own game. Nothing about your movement is sent, only when you finish, give up or get to another room. The host compares the measured times, so a slow connection doesn't cost you the win.

The timer doesn't stop for loading screens or restarts.

## Same level, same luck

The game uses two random number generators. The mod sets both to the same value for everyone whenever a section loads, and again at the start. Everything that's rolled while loading is the same for all. After that the games drift apart, because every frame uses up a different amount of random numbers. What enemies do later is not the same. (This is barely noticeable at all)

## What's different in a match

- Fall Rescue can be used. All other extras are off.
- Cutscenes can always be skipped, even if you've never seen them.
- Tutorial hints at the bottom are off.
- A restart really resets the level, see [game bugs](game-bugs.md).
- The game doesn't save.
- After you finish, the game is silent until the next countdown.

Two players are allowed, since the runs use one player with two controllers.

## Files

| Where | What |
|---|---|
| `%LOCALAPPDATA%\PotcSR\1\` | log, settings, match history, crash dumps |
| `%APPDATA%\PotcSR\Instance1\` | the saves the game uses while the mod is installed |
| game folder | only `XINPUT1_3.dll`. During an update there's also a `.new` or `.old` for a short time |

Your normal saves are in `%APPDATA%\DisneyInteractiveStudios\LEGOPirates` and stay as they are. Without the mod the game uses them again.

If you change your video settings, the game still writes them to its normal `pcconfig.txt`. When the mod switches VSync for a level, it doesn't.

## Internet

**Steam.** The mod uses the Steam you're already logged in to. Rooms are for friends only and are joined through a Steam invite. For ranked it opens a public Steam lobby with your Steam ID, your rating and the protocol version, which works like a notice board. Strangers are only connected through Valve's servers, so nobody sees your IP address.

**GitHub.** Once per start it asks GitHub for the latest release of this repo. If there's a newer one, you get a button in the menu. The file is only downloaded when you click it, and only used if its SHA-256 matches the one GitHub lists. While an update is waiting you can't play with others, because everyone needs the same version.

That's all. There's no server for this mod.

## Rating

Elo, starts at 1000, K = 32. There's no server, so your rating is just a file on your PC. You could edit it. Please don't, it's only for fun and for finding someone at your level.

## Sounds

The bell, the cannon and the drums are sounds of the game. The mod copies them out of the running game's memory and plays them itself, so they aren't in this repo.
