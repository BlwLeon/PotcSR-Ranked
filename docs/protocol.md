# Protocol

This is version 4 (`kProtocol` in `src/match/protocol.h`). The number goes up when an older version wouldn't understand a change.

A packet is one JSON object, and `t` says what kind it is. Times are in microseconds. Anything unknown or broken is ignored. Everything arrives in order, except `ping` and `pong`, because late ones are useless.

There's one host and up to three guests. Guests are only connected to the host. The host is player 0, and a guest gets the number of its connection. Numbers are never used twice in a room.

## A match

| Message | From | Meaning |
|---|---|---|
| `hello {protocol, version, name, rating}` | both | first packet. With a different protocol number they disconnect |
| `refused {reason}` | host | room is full, a match is running, or you were kicked |
| `members {you, members}` | host | everyone in the room, sent again after every change |
| `rules {points, to_win, rounds, in_order, levels}` | host | the rules of the room, guests only show them |
| `start {match, round, area, seed}` | host | load this level |
| `ping {time}`, `pong {time, other}` | guest, host | every 0.2 s while loading or waiting |
| `loaded {round}` | guest | ready |
| `go {round, time}` | host | start time on the host's clock, 3 s ahead |
| `place {round, place}` | guest | which room of the route you're in. The host passes it on with `who` |
| `finish {round, time, other}` | guest | own time since the start, and how much of it was loading screens |
| `giveup {round}` | guest | out of this round, passed on the same way |
| `left {who}` | host | someone is out of this match |
| `result {round, who, times, points, over}` | host | `who` is the winner, missing if there's a tie |
| `rematch {match}` | guest | the next match starts when everyone wants it |
| `bye {reason}` | both | a level didn't load within 90 s |

## Rules

- The host decides by the measured time, not by which packet comes first. After the first finish it waits 0.3 s for a better one.
- **Winner Only** (always used in ranked): one point for the first, then the round is over.
- **Points**: one point for everyone you beat. Finished players come first by time, then the ones still racing, then the ones who gave up or left. The round ends when only one is still racing, or when the host ends it.
- A round with exactly the same time doesn't give a point in Winner Only.
- If only one player is left, the match is over. If the host leaves, the room closes.
- After 10 s without any packet, a player counts as gone.

## Clock

The guest sends pings and uses the answer that came back fastest. It does this again for every round, because the clocks of two PCs slowly drift apart. It only reports `loaded` once it has at least one answer.

## Finding an opponent

Everyone who searches first looks for public Steam lobbies with `potcsr_queue` set to the same protocol number. If there's none, it opens its own and looks again every 5 s. With more than one, it takes the closest rating. There's no limit on how far apart the ratings can be.

If two people open a lobby at the same moment, the one with the higher lobby number goes to the other one. Someone who doesn't answer is skipped for 30 s. Once two are connected, both see a five second notice and then the match starts.

Leaving a ranked match counts as a loss. If the connection breaks or a level doesn't load, the match doesn't count for the one who's left.
