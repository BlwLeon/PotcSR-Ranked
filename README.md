# PotcSR Ranked

A mod for LEGO Pirates of the Caribbean (Steam only) that lets you race other people through the story levels. The idea comes from MCSR Ranked for Minecraft.

Everyone gets the same random level at the same time. First to finish gets a point, first to 3 points wins.

This is a beta. Online matches with two and three players have worked, but there hasn't been much testing yet, so something will probably break.

## What's in it

- Ranked matches against anyone who is searching, with a rating
- Rooms for you and up to 3 friends, with your own rules
- Practice for any level or a single room, also while you wait for an opponent
- Settings per level: two players, VSync (60, 30 or off) and Fall Rescue
- Best times and match history
- English and German, whatever your game is set to

## Install

1. Download the zip from [Releases](../../releases).
2. In Steam, right-click the game > Manage > Browse local files.
3. Put `XINPUT1_3.dll` in that folder, next to `LEGOPirates.exe`. If Windows asks to replace a file, it's either an older version of this mod (fine) or another mod (Back up your stuff first. This will most likely break with other mods).
4. Start the game through Steam. There's a new "PotcSR Ranked" entry in the main menu.

To uninstall, close the game and delete `XINPUT1_3.dll`.

It only works with version 1.1.0.0 from Steam. With any other version (e.g. steamless) the mod tells you and stays off.

The [README in the zip](package/README.txt) explains rooms, rules and practice in more detail.

## Don't trust a random DLL?

Fair enough. The whole source is in this repo and you can [build it yourself](docs/building.md). It's one double click once Visual Studio is installed.

What the mod does and doesn't do on your PC:

- It runs inside the game and nowhere else. No installer, no service, nothing in autostart.
- It doesn't change any file of the game. The DLL is the only file it adds.
- It doesn't touch your normal saves. With the mod installed, the game uses its own save folder.
- It talks to Steam (friends, invites, lobbies, the connection between players) and asks GitHub once per start if there is a new version. There's no server of mine and no tracking.
- It only downloads an update if you click on it.

More about that in [how it works](docs/how-it-works.md).

## Docs

- [How the mod works](docs/how-it-works.md)
- [Bugs in the game](docs/game-bugs.md): what I found in the original game, what crashes and what I did about it
- [Build it yourself](docs/building.md)
- [Protocol](docs/protocol.md): what the games send each other

## Found a bug?

Open an issue and attach `%LOCALAPPDATA%\PotcSR\1\potcsr.log`. Grab it before you start the game again, because it gets overwritten (one older log is kept as `potcsr.prev.log`).

## Credits

- [pirates-tweaks](https://github.com/MathiusSolis/pirates-tweaks) by MathiusSolis: their notes on the menus saved me a lot of time. No code taken from there.
- [Biksell/asl](https://github.com/Biksell/asl): the LiveSplit script has the addresses for the current level and the loading screen.
- [Dear ImGui](https://github.com/ocornut/imgui), [MinHook](https://github.com/TsudaKageyu/minhook), [nlohmann/json](https://github.com/nlohmann/json), and the headers of [GameNetworkingSockets](https://github.com/ValveSoftware/GameNetworkingSockets)

[MIT license](LICENSE). Fan project, not affiliated with LEGO, Disney, TT Games or Valve. There are no game files in this repo.
