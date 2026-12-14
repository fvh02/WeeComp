# WeeComp

Wii games → Apple TV apps. PowerPC is recompiled ahead of time to ARM64, runtime based on [Dolphin](https://dolphin-emu.org).

Not affiliated with Nintendo. No games, keys or firmware included. Use only games you own.

## Compatibility

[Compatibility list](Compatibility.md)

If you run into any bugs or crashes feel free to comment and I will try to fix it.

![Game list with a finished IPA](docs/games.png)

![Build in progress](docs/build.png)

![Setup](docs/setup.png)

Games and covers in the screenshots are made up.

## Recompiling

| Step | Mario Kart Wii |
|---|---|
| Read game: `main.dol`, `.rel` modules (RVZ, WIA; ISO and WBFS with disc key) | REL load address in `intern/analyse/module.go` |
| Choose seed, download missing PGO profile | `979bc3ed8005` |
| Find code | 1.5 M instructions, 29,163 entry points |
| Translate to C++ (`weecomp-gen`) | 30,582 functions, 157 files |
| Compile (Clang, `arm64-apple-tvos`) | |
| Link with the kit | LTO kit + PGO |
| Icon from GameTDB, sign, package `<game>.ipa` + `<game>.md` | |
| Install on the Apple TV over Wi-Fi (optional) | |

Code not found ahead of time runs in Dolphin's CachedInterpreter.

### Kits

| Kit | Contents | Clang | Link | Mario Kart race |
|---|---|---|---|---|
| `bausatz/` | machine code | ≥ 17 | ~1 min | 50–60 % |
| `bausatz-lto/` | LLVM bitcode, ThinLTO + PGO | ≥ 23 | ~25 min, ~10 GB RAM | 99–100 % |

Missing LTO kit, Clang ≥ 23 or profile → normal kit.

### Seeds

| Seed | Channel | Games | Result |
|---|---|---|---|
| `979bc3ed8005` | official | Mario Kart Wii (RMCP01) | race 99–100 %, drops to 96 % |
| `ddaf402c21c1` | experimental | all games | untested |

- Seed = first 12 hex digits of SHA-256 over the JSON in [`seeds/`](seeds) (sorted keys, no whitespace, without `ergebnis`)
- Channels in [`seeds/index.json`](seeds/index.json): `official`, `experimental`
- `spiele` empty = all games
- WeeComp loads index and seeds from `main`, checks the hashes, falls back to the bundled seeds
- PGO profiles: release [`seeds`](https://github.com/fvh02/WeeComp/releases/tag/seeds), SHA-256 checked
- Seed in the app: Info.plist `WRSeed`, `WRBausatz`; settings → System → Seed
- `weecomp --bauen game.rvz [gc|wiimote|seitlich] [--seed <seed>]`
- `weecomp --seed-speichern seed.json` → `seeds/<seed>.json`, then add it to `index.json`

### App settings (Mario Kart Wii seed)

- CachedInterpreter + AOT, dual core, Metal, fastmem off
- Cached shaders loaded before start, no asynchronous ubershaders
- CPU and video threads: QoS user-interactive
- Controller *n* = player *n*

### PGO profile

1. Dolphin for Linux with `-fprofile-generate` and the translated game code
2. Play the scenes to optimise (Mario Kart: save state on the starting grid, random driver, 90 s, unlimited speed)
3. `llvm-profdata merge -o game.profdata *.profraw`
4. `LTO=1 werkzeuge/bausatz-bauen.sh <AppleTVOS.sdk> game.profdata`
5. `profile/<name>-<sha256[:12]>.profdata` + seed

- Menus in the profile made the menus slower on the Apple TV: race only
- Save states are not published
- One kit = one profile

## Apple TV app

- GameCube controller, Wii Remote + Nunchuk, sideways Wii Remote
- Up to 4 players
- Mii editor
- Resolution, aspect ratio, frame rate, performance overlay

## Requirements

- Windows 10/11 x64 or Linux x64 (WebKitGTK 4.1)
- Clang with `ld64.lld`: ≥ 17, ≥ 23 for the LTO kit (download in the app)
- `rcodesign` (download in the app)
- tvOS SDK from [Xcode](https://developer.apple.com/download/all/?q=Xcode)
- tvOS provisioning profile and certificate
- LTO kit: ~10 GB RAM while linking

## Real Wii Remotes (experimental)

Untested. Needs a Raspberry Pi or other Linux device with Bluetooth near the TV.

1. On the Pi: `sudo sh werkzeuge/wiibruecke/installieren.sh`
2. Hostname `wiibruecke`, or set it in the app under Wiimote-Brücke
3. Build with **Real Wii Remote**
4. Press 1 and 2

Pointing needs a powered sensor bar.

## Build

Linux with Docker and Git.

```sh
werkzeuge/dolphin-holen.sh
werkzeuge/bausatz-bauen.sh /path/to/AppleTVOS.sdk
LTO=1 werkzeuge/bausatz-bauen.sh /path/to/AppleTVOS.sdk game.profdata
werkzeuge/bauen.sh
```

Output: `dist/`. PGO profiles: `profile/` (see [PGO profile](#pgo-profile)).

| Folder | Contents |
|---|---|
| `seeds` | Seeds, index |
| `spiele` | Status pages |
| `intern/disc` | Disc reader |
| `intern/analyse` | Code discovery, REL relocation |
| `intern/bau` | Compile, link, package, sign |
| `intern/seed` | Seeds |
| `intern/statusseite` | Status pages |
| `intern/appletv` | Pairing, install |
| `intern/symbol`, `intern/car` | Icon, Assets.car |
| `generator` | PowerPC → C++ |
| `runtime` | Runtime |
| `tvos` | tvOS app |
| `dolphin` | Dolphin base commit, patch |
| `ui` | Desktop UI |

## License

GPL-3.0-or-later, see `LICENSE`. Third-party components: `DRITTANBIETER.md`.
