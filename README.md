# WeeComp

Ahead-of-time recompiler for Wii games: PowerPC → ARM64, packaged as a signed Apple TV app.
Runtime based on [Dolphin](https://dolphin-emu.org).

Not affiliated with Nintendo. No games, keys or firmware included. Use only games you own.

## Kompatibilität

🟢 Working > 🟡 Working with bugs > 🔵 Work in Progress > 🟣 Untested > 🔴 Not Working

| Spiel | Status |
|---|---|
| Mii creation | 🔵 Work in Progress |
| Wii Sports | 🟣 Untested |
| Mario Kart Wii | [🟡 Playable (Controller)](MarioKartWii.md) |
| Wii Sports Resort | 🟣 Untested |
| New Super Mario Bros. Wii | 🟣 Untested |
| Wii Play | 🟣 Untested |
| Wii Fit | 🟣 Untested |
| Wii Fit Plus | 🟣 Untested |
| Super Smash Bros. Brawl | 🟣 Untested |
| Super Mario Galaxy | 🟣 Untested |
| Wii Party | 🟣 Untested |
| Mario Party 8 | 🟣 Untested |
| Super Mario Galaxy 2 | 🟣 Untested |
| Just Dance 3 | 🟣 Untested |
| Just Dance 2 | 🟣 Untested |
| Donkey Kong Country Returns | 🟣 Untested |
| The Legend of Zelda: Twilight Princess | 🟣 Untested |
| Mario & Sonic at the Olympic Games | 🟣 Untested |
| Just Dance 4 | 🟣 Untested |
| Zumba Fitness | 🟣 Untested |
| Link's Crossbow Training | 🟣 Untested |
| Wii Play: Motion | 🟣 Untested |
| Mario & Sonic at the Olympic Winter Games | 🟣 Untested |
| Kirby's Epic Yarn | 🟣 Untested |
| Animal Crossing: City Folk | 🟣 Untested |
| The Legend of Zelda: Skyward Sword | 🟣 Untested |
| Kirby's Return to Dream Land | 🟣 Untested |
| Mario Party 9 | 🟣 Untested |
| Metroid Prime 3: Corruption | 🟣 Untested |
| Mario Strikers Charged | 🟣 Untested |
| Super Paper Mario | 🟣 Untested |
| Spectrobes Origins | 🟣 Untested |
| Zelda: Twilight Princess | 🟣 Untested |
| Mario Party 9 | 🟣 Untested |
| Need for Speed Undercover | 🟣 Untested |
| Zelda: Skyward Sword | 🟣 Untested |

If you run into any bugs or crashes feel free to comment and I will try to fix it. 

![Game list with a finished IPA](docs/games.png)

![Build in progress](docs/build.png)

![Setup](docs/setup.png)

Games and covers in the screenshots are made up.

## Steps

1. **Read game.** RVZ and WIA are read directly. ISO and WBFS need the disc key, entered in the settings. Reads the game ID, `main.dol` and all `.rel` modules.
2. **Find code.** Static analysis of `main.dol` and the REL modules; the game is not run. Output: instructions and entry points (`statisch.bin`).
3. **Translate.** `weecomp-gen` generates C++ for every code block, about 150 source files per game.
4. **Compile.** Clang for `arm64-apple-tvos`, one job per CPU core. Unchanged files are skipped on the next run.
5. **Link.** Object files plus the kit (`bausatz/`, Dolphin built for tvOS), linked with `ld64.lld`.
6. **Icon.** Cover from GameTDB → app icon, Top Shelf image and launch image in `Assets.car`.
7. **Package.** Bundle ID and team from the provisioning profile, signed with `rcodesign`, saved as `<game>.ipa` in the output folder. With "Spiel in die IPA packen" on, the disc image is copied into the app.

## Requirements

- Windows 10/11 x64 or Linux x64 (WebKitGTK 4.1)
- Clang ≥ 17 with `ld64.lld` (can be downloaded from the app)
- `rcodesign` (can be downloaded from the app)
- tvOS SDK (`AppleTVOS.sdk` or `.tar.gz`)
- tvOS provisioning profile (`.mobileprovision`) and certificate (`.p12`)

## Real Wii Remotes (experimental)

Not tested with a real Wii Remote yet. Needs a Raspberry Pi (or other Linux device with Bluetooth) near the TV.

1. On the Pi: `sudo sh werkzeuge/wiibruecke/installieren.sh`
2. Hostname of the Pi: `wiibruecke`, or enter its name or IP in the app under Wiimote-Brücke
3. Build the game with **Real Wii Remote**
4. Press 1 and 2 on the Wii Remote

Pointing needs a powered sensor bar.

## Build

Linux with Docker and Git.

```sh
werkzeuge/dolphin-holen.sh
werkzeuge/bausatz-bauen.sh /path/to/AppleTVOS.sdk
werkzeuge/bauen.sh
```

Packages are written to `dist/`.

| Folder | Contents |
|---|---|
| `intern/disc` | RVZ, WIA, ISO, WBFS reader |
| `intern/analyse` | Code discovery, REL relocation |
| `intern/bau` | Compile, link, package, sign |
| `intern/symbol`, `intern/car` | Icon, Assets.car |
| `generator` | PowerPC → C++ (`weecomp-gen`) |
| `runtime` | Runtime for translated code |
| `tvos` | tvOS app, CMake toolchain |
| `dolphin` | Dolphin base commit and patch |
| `ui` | Desktop UI |

## License

GPL-3.0-or-later, see `LICENSE`. Third-party components: `DRITTANBIETER.md`.
