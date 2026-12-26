# WeeComp

Wii games → Apple TV, iPhone and iPad apps. PowerPC is recompiled ahead of time to ARM64, runtime based on [Dolphin](https://dolphin-emu.org).

Not affiliated with Nintendo. No games, keys or firmware included. Use only games you own.

## Compatibility

[Compatibility list](Compatibility.md)

If you run into any bugs or crashes feel free to comment and I will try to fix it.

![Game list with a finished IPA](docs/games.png)

![Build in progress](docs/build.png)

![Setup](docs/setup.png)

Games and covers in the screenshots are made up.

## Recompiling

1. Read game: `main.dol`, `.rel` modules (RVZ, WIA; ISO and WBFS with disc key)
2. Choose seed, download missing PGO profile
3. Find code (static analysis, REL load addresses in `intern/analyse/module.go`)
4. Translate to C++ (`weecomp-gen`)
5. Compile (Clang, `arm64-apple-tvos`)
6. Link with the kit
7. Icon from GameTDB, sign, package `<game>.ipa` + status page `<game>.md` (see [games/](games))

Code not found ahead of time runs in Dolphin's CachedInterpreter.

### Kits

| Kit | Contents | Clang | Link |
|---|---|---|---|
| [`bausatz/`](bausatz/) | machine code | ≥ 17 | ~1 min |
| `bausatz-lto/` | LLVM bitcode, ThinLTO + PGO | ≥ 23 | ~25 min, ~10 GB RAM |

Missing LTO kit, Clang ≥ 23 or profile → normal kit.

### Seeds

[Seed list](Seedliste.md)

- Seed = first 12 hex digits of SHA-256 over the JSON in [`seeds/`](seeds) (sorted keys, no whitespace, without `ergebnis`)
- Channels in [`seeds/index.json`](seeds/index.json): `official`, `experimental`
- `spiele` empty = all games
- `umgebung`: environment variables the app sets before starting the game
- WeeComp loads index and seeds from `main`, checks the hashes, falls back to the bundled seeds
- PGO profiles: release [`seeds`](https://github.com/fvh02/WeeComp/releases/tag/seeds), SHA-256 checked
- Seed in the app: Info.plist `WRSeed`, `WRBausatz`; settings → System → Seed
- `weecomp --bauen game.rvz [gc|wiimote|seitlich] [--seed <seed>]`
- `weecomp --seed-speichern seed.json` → `seeds/<seed>.json`, then add it to `index.json`

### App settings

- CachedInterpreter + AOT, dual core, Metal, fastmem off
- Cached shaders loaded before start, no asynchronous ubershaders
- CPU and video threads: QoS user-interactive
- Controller *n* = player *n*

### PGO profile

1. Dolphin for Linux with `-fprofile-generate` and the translated game code
2. Play the scenes to optimise (save state + scripted input, unlimited speed)
3. `llvm-profdata merge -o game.profdata *.profraw`
4. `LTO=1 werkzeuge/bausatz-bauen.sh <AppleTVOS.sdk> game.profdata`
5. `profile/<name>-<sha256[:12]>.profdata` + seed

- Save states are not published
- One kit = one profile

## Install on the Apple TV

1. Setup → Apple TV → Pair Apple TV, enter the code shown on the TV
2. Game → Install on Apple TV

## iPhone and iPad

1. Setup → iOS SDK (`iPhoneOS.sdk` from Xcode), iPad profile (development profile for iOS)
2. Game → Device → iPad → Build IPA
3. Connect the iPad by cable, unlock it, tap Trust; Developer Mode on
4. Game → Install on iPad

- Windows: needs the Apple Devices app (or iTunes); Linux: `usbmuxd`
- `USBMUXD_SOCKET_ADDRESS` (e.g. netmuxd) for Wi-Fi
- `weecomp --bauen game.rvz --ios` → `<game> iPad.ipa`
- Kit: `PLATTFORM=ios werkzeuge/bausatz-bauen.sh <iPhoneOS.sdk>` → `bausatz-ios/`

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
2. Hostname `wiibruecke`, or set it in the app under Wii Remote bridge
3. Build with **Real Wii Remote**
4. Press 1 and 2

Pointing needs a powered sensor bar.

### With a Mayflash DolphinBar

No Raspberry Pi needed: the DolphinBar pairs the Wii Remotes and is the sensor bar, a Windows or Linux PC on the same network passes them on to the Apple TV, iPhone or iPad. Untested with real hardware.

1. DolphinBar in mode 4, plugged into the PC, sensor bar at the screen; pair the Wii Remotes (sync button on the DolphinBar, then 1 and 2)
2. Run `dolphinbar-bridge.exe` (Windows, allow it on private networks) or `dolphinbar-bridge` (Linux, once: `sudo cp 99-dolphinbar.rules /etc/udev/rules.d/ && sudo udevadm trigger`)
3. In the app: Controls **Real Wii Remote**, Wii Remote bridge = the address the bridge prints

### DolphinBar directly on the iPhone or iPad

One Wii Remote, no Nunchuk, no motion. DolphinBar in mode 1 (mouse and keyboard), plugged into the iPhone or iPad with a USB adapter. In the app: Controls **DolphinBar (USB)**, then Button mapping: tap a button and press it on the Wii Remote. The pointer follows the mouse movement. Untested.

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
| [`seeds`](seeds) | Seeds, index |
| [`games`](games) | Status page per game |
| [`intern/disc`](intern/disc) | Disc reader |
| [`intern/analyse`](intern/analyse) | Code discovery, REL relocation |
| [`intern/bau`](intern/bau) | Compile, link, package, sign |
| [`intern/seed`](intern/seed) | Seeds |
| [`intern/statusseite`](intern/statusseite) | Status pages |
| [`intern/appletv`](intern/appletv) | Pairing, install |
| [`intern/symbol`](intern/symbol), [`intern/car`](intern/car) | Icon, Assets.car |
| [`generator`](generator) | PowerPC → C++ |
| [`runtime`](runtime) | Runtime |
| [`tvos`](tvos) | tvOS app |
| [`dolphin`](dolphin) | Dolphin base commit, patch |
| [`ui`](ui) | Desktop UI |
| [`werkzeuge`](werkzeuge) | Build scripts, kit, Wii Remote bridge, test tools |
| [`docker`](docker) | Build container |
| [`docs`](docs) | Screenshots |

## License

GPL-3.0-or-later, see [LICENSE](LICENSE). Third-party components: [THIRD_PARTY.md](THIRD_PARTY.md).

Button icons in the app: [PS4 Pixel Controller Buttons FREE](https://narehop.itch.io/ps4-controller-buttons-free) by Narehop.
