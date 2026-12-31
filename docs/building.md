# Build it yourself

You need Windows and Visual Studio 2022. The free [Build Tools](https://visualstudio.microsoft.com/downloads/#build-tools-for-visual-studio-2022) are enough.

1. In the Visual Studio Installer, tick **Desktop development with C++**. On the right side, make sure **vcpkg package manager** and **C++ CMake tools for Windows** are ticked too.
2. Download this repo (Code > Download ZIP) and unpack it.
3. Double-click `Build.cmd`.

The first build needs internet, because it downloads the source of the three libraries (Dear ImGui, MinHook and nlohmann/json) and builds them as well. After that you have `build\bin\XINPUT1_3.dll`. Copy it into the game folder like the one from the release.

`scripts\New-Package.ps1` makes the zip for a release.

## Comparing it with the release

`Build.cmd` prints the SHA-256 of your DLL at the end. The same source and the same compiler give the same file, no matter which folder it's in. For the one you downloaded:

```
certutil -hashfile XINPUT1_3.dll SHA256
```

If the two are different, it's most likely the compiler, since a newer Visual Studio makes slightly different code. That alone doesn't mean anything is wrong. If you want to be sure, just use the one you built.

You can play with people who use the release. The mod only checks if the versions fit together, not who built the DLL.

## Where to look first

- `src/dllmain.cpp`: what happens at the start, step by step
- `src/update/update.cpp`: the only code that uses the internet without Steam
- `src/net/steam.cpp` and `src/steam/steam.cpp`: everything that goes through Steam
- `src/game/save_redirect.cpp`: where the saves go
- `src/game/offsets.h`: every address in the game the mod uses, and how I found it
