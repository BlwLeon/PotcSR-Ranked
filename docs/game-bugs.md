# Bugs in the game

This is what I found in LEGO Pirates while making the mod (PC version 1.1.0.0).

Most of it was tested with the mod's changes switched off, so the game behaved like the original. Where I'm not sure, I say so. Addresses are for people who want to look it up in a debugger.

| Bug | In the normal game? | With the mod |
|---|---|---|
| [Random crashes from broken memory lists](#random-crashes) | yes | fixed |
| [Animations slow down after hours of play](#long-sessions) | yes | not fixed |
| [Title screen ignores buttons](#title-screen) | yes | not fixed |
| [Crashes when a mod starts or restarts levels](#only-with-mods) | no | fixed |

## Random crashes

**What you see:** the game closes for no reason, often around a loading screen. The same spot works fine the next time.

**Why:** the game keeps its free memory in lists, and several threads use the same lists at the same time. Taking a block out of a list (`0x468D60`) goes like this:

1. look at the first block
2. look at which block comes after it
3. if the first block is still the first one, make the second one the new first

The check in step 3 isn't enough. Between 2 and 3 another thread can take both blocks and put the first one back. Then the first block looks untouched, but the second one is already in use somewhere else. The game hands it out again, two parts of the game write to the same memory, and it crashes a bit later somewhere completely different. (ABA Problem)

**How I checked it:**

- I called the game's own two functions with several threads on a separate list. With one thread, about 400 million blocks went fine. With two or more it broke in every single try, sometimes after a few thousand.
- In the running game I counted how often two threads get in each other's way on the same list. In three games of 12 minutes each it happened 7 times in about 8 million blocks. Every time it was in a section that had just been loaded, for example in Port Royal, The Black Pearl Attacks and The Dutchman's Secret. All 7 were harmless, the list didn't break. But it shows that the threads really do meet there while you play.
- I had one crash that looks like this with all changes of the mod off. A script was jumping from section to section, and it happened right after one in Isla Cruces was loaded. Two threads crashed at the same time, and one of them was in exactly this function with an address that makes no sense.

So it's rare, and that fits crashes that hit you once in a long run and never again in the same spot. What I can't prove is that this is behind every random crash people have had. I also couldn't trigger the crash in Isla Cruces a second time.

**VSync:** turning it off makes this more likely. The game takes blocks out of the lists every frame, so more FPS means more chances. In the same time it was two to three times as many with VSync off (200 to 500 FPS) as with 60.

**Fix:** only one thread at a time can take a block out. In the same test with 2 to 8 threads, about 300 million blocks went fine. The code is in [`src/game/blocks.cpp`](../src/game/blocks.cpp) and it's short, so feel free to use it in your own mod. It works in the whole game, not only in matches.



## Long sessions

**What you see:** after many hours without restarting the game, things that spin or bob get faster or slower and at some point stop.

**Why:** the game adds the length of every frame to a few clocks that run from start to exit. They are stored as 32-bit floats. The bigger the number gets, the less exact it is, and at some point one frame is so short that adding it changes nothing.

It depends on the FPS. I measured this at about 330 FPS, by setting the clocks ahead instead of waiting:

| Time since the game was started | Speed of the clocks |
|---|---|
| 11 hours | 16% too fast |
| 19 hours | 22% of normal |
| 39 hours | stopped |

With more FPS it happens earlier, with 1000 FPS about three times as early. With 60 FPS you won't notice it in any normal session.

As far as I can see this only affects how things look. The clocks for the level itself start at zero in every level. The mod doesn't fix it, because I don't know everything that uses these clocks.

**What helps:** restart the game before a long run.

## Title screen

Not crashes, just annoying:

- "Press any button" often misses short presses. Hold the button for a quarter of a second.
- If the window is in the background, it sometimes ignores the controller completely. (Borderless Window)
- After about 24 seconds a trailer starts. If a level is being loaded at that moment, the game forgets about it. You can only get there with a mod, and mine asks for the level again.

## Only with mods

The normal game always goes from the hub into a level and back. If you load levels directly, like this mod or a practice tool does, you run into things nobody ever tested. I hit all of these myself. They don't happen in the normal game, but if you're making a mod they might save you some time.

**Restarting a level from itself.** The game only cleans up if the new level is a different one. Otherwise finished goals, scripts and the state of each room stay. That gave me goals that were done right away, a character stuck in Singapore, and black screens and crashes in Smuggler's Den (`0x57CD7C`). The mod tells the game that the old level was a different one, so it cleans up everything. That's why a restart takes about 7.5 seconds.

**Loading a section again while its intro cutscene starts** crashes at `0x6DAF74`. Same reason and same fix.

**Two players, and a third character in the level** (Norrington's Choice, White Cap Bay). The game remembers who played which character. If you skip the hub, that's empty, and switching characters crashes at `0x7C046D`. The mod fills it in and skips the switch if there's nobody to switch with.

**Changing video settings in a level** crashes at `0x65F8A0` if the level was started from the title screen. The game thinks the title screen is still open and tries to tell it about the change.

**Starting a level while the "New Game" page is open** crashes at `0x75F8A5`, because the page sends a signal without data and the game uses it anyway.

**Changing VSync while something is loading** can freeze the game if you do it from the wrong place. The main thread waits for the loading thread and the other way round. The game's own menu doesn't have this problem. The mod did, until 0.6.


