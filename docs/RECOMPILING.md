# How a game is recompiled

[← Back](../README.md)

This is the full path from a Wii disc image to a fast Apple TV app, using Mario Kart Wii as the worked example.
Every build follows a **seed**: a small JSON file that pins down the path (kit, PGO profile, compiler, controls, app
settings). Same seed, same path.

## Seeds

- Seeds live in [`seeds/`](../seeds). The file name is the seed: the first 12 hex digits of the SHA-256 over the
  JSON (keys sorted, no whitespace, without `ergebnis`). Change anything about the path and you get a new seed; old
  seeds stay valid.
- [`seeds/index.json`](../seeds/index.json) sorts the seeds into two channels: **official** (tested and released)
  and **experimental** (untested). A seed lists the games it is for; a seed without a list applies to every game.
- WeeComp downloads the index and the seeds from this repository (`main` branch) and checks that every file matches
  its hash. Without internet it uses the seeds it shipped with.
- Each game gets a *Seed* list in WeeComp, official seeds first. The first one is the default.
- PGO profiles named by seeds are attached to the GitHub release
  [`seeds`](https://github.com/fvh02/WeeComp/releases/tag/seeds). WeeComp downloads a missing profile and checks
  its SHA-256.
- `ergebnis` holds measurements and notes. It is not part of the hash, so results can be added later.
- The seed used for a build is written into the app (`WRSeed`, `WRBausatz` in Info.plist) and shown in the app's
  settings under *System → Seed*.
- Command line: `weecomp --bauen game.rvz [gc|wiimote|seitlich] [--seed 979bc3ed8005]`
- New seed from a JSON file: `weecomp --seed-speichern my-seed.json` writes `seeds/<hash>.json`; add the hash to a
  channel in `index.json`.

| Seed | Channel | Games | Result |
|---|---|---|---|
| `979bc3ed8005` | official | Mario Kart Wii (RMCP01) | race 99–100 %, short drops to 96 % |
| `ddaf402c21c1` | experimental | all games | untested |

## The path

### 1. Read the game

The disc reader (RVZ, WIA, ISO, WBFS) loads `main.dol` and all `.rel` modules. REL modules are loaded by the game at
run time, so their load addresses are recorded once per game in
[`intern/analyse/module.go`](../intern/analyse/module.go) (Mario Kart: `StaticR.rel`).

### 2. Find code

Static analysis follows branches and jump tables from the entry points. Mario Kart: about 1.5 million
instructions, 29,163 entry points.

### 3. Translate

`weecomp-gen` turns every PowerPC function into C++ (Mario Kart: 30,582 functions in 157 files). Code that is not
found ahead of time still runs, in Dolphin's CachedInterpreter.

### 4. Compile and link with the kit

The kit (*Bausatz*) is Dolphin for tvOS, prebuilt: emulator core, graphics, audio and the app around it. There are two:

| Kit | Contents | Clang | Link time | Mario Kart race speed |
|---|---|---|---|---|
| `bausatz/` (normal) | machine code | 17 or newer | ~1 min | 50–60 % |
| `bausatz-lto/` | LLVM bitcode, ThinLTO + PGO | 23 or newer | ~25 min, ~10 GB RAM | 99–100 % |

With the LTO kit, the linker optimises Dolphin and the translated game code together (for example, the memory
access helpers the game calls millions of times per second get inlined into the game code), guided by the PGO
profile. Bitcode only works with the same or a newer LLVM, hence the minimum clang version in the seed. If the LTO
kit, a matching clang or the profile is missing, WeeComp builds with the normal kit and says so.

The object cache is keyed by source, compiler flags, profile and kit, so switching seeds recompiles what is needed.

### 5. App settings (fixed in the app, recorded in the seed)

- CachedInterpreter with the translated code, dual core, Metal, fastmem off
- Cached shaders are loaded before the game starts; asynchronous ubershaders are off (they cost a lot on the Apple TV)
- CPU and video threads run with the highest priority (QoS user-interactive)
- Controller *n* is player *n*

### 6. Package

Icon from the GameTDB cover, signing with your certificate and profile, IPA. A status page (`<game>.md`) is written
next to the IPA, see [`spiele/`](../spiele).

## PGO profile

The profile counts how often every function and branch runs while playing. It is recorded on a PC, not on the
Apple TV:

1. Build Dolphin for the PC with `-fprofile-generate` and with the translated game code (AOT on).
2. Play the scenes that should be fast. Mario Kart: load a save state on the starting grid, then a random driver
   steers for 90 seconds at unlimited speed.
3. Merge: `llvm-profdata merge -o game.profdata *.profraw`
4. Build the LTO kit with it: `LTO=1 werkzeuge/bausatz-bauen.sh <AppleTVOS.sdk> game.profdata`
5. Put the profile in `profile/<name>-<first 12 of sha256>.profdata` and write a seed that names it.

Lessons from Mario Kart:

- A profile that also covered the menus made the menus *slower* on the Apple TV. The race-only profile is better.
- Save states are not published (they contain game memory). Seeds describe the scenes instead.
- One kit is built with one profile. All games currently share the Mario Kart profile; a merged profile from several
  games is a possible next step.

## Not included

The tvOS SDK is part of Xcode and may not be redistributed. Download Xcode from Apple
(<https://developer.apple.com/download/all/?q=Xcode>) and point WeeComp to the SDK.
