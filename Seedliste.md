# Seed list

Files in [`seeds/`](seeds), channels in [`seeds/index.json`](seeds/index.json).
Version `n` = stable, `n.x` = experimental based on stable `n`. Newest first.

## Mario Kart Wii (RMCP01)

[Status page](games/MarioKartWii.md)

| | Version | Seed |
|---|---|---|
| Stable | 2 | [`92f003bc349b`](seeds/92f003bc349b.json) |
| Stable (iPhone and iPad) | iPad 1 | [`e62b640bba5b`](seeds/e62b640bba5b.json) |
| Newest experimental | 3.0 | [`9fa098d2c780`](seeds/9fa098d2c780.json) |

### iPhone and iPad

| Version | Seed | Date | iPad | Changes |
|---|---|---|---|---|
| **iPad 1** (current) | [`e62b640bba5b`](seeds/e62b640bba5b.json) | 2026-12-22 | 🟢 Ø 99 % (A16) | PGO profile and pipeline list recorded on all 32 courses, cpu-alpha (generator option `fpr`), kit for A14 and newer (`-mcpu=apple-a14`), app registers as a game (Game Mode) |

### Stable

| Version | Seed | Date | Apple TV | Changes |
|---|---|---|---|---|
| **2** (current) | [`92f003bc349b`](seeds/92f003bc349b.json) | 2026-12-15 08:03 | tested | menu videos decoded natively |
| 1 | [`d61dfa7dfaed`](seeds/d61dfa7dfaed.json) | 2026-12-14 13:01 | tested | LTO kit, race PGO profile |

### Experimental

| Version | Seed | Based on | Date | Apple TV | Changes |
|---|---|---|---|---|---|
| 3.0 | [`9fa098d2c780`](seeds/9fa098d2c780.json) | 2.3.1 | 2026-12-16 23:05 | untested | floating-point registers as local variables, fast paired singles, exception check only after the slow memory path (generator option `fpr`); ahead-of-time vertex loaders for 150 recorded vertex formats |
| 2.3.1 | [`5827f3909ac8`](seeds/5827f3909ac8.json) | 2.3 | 2026-12-16 17:20 | untested | 2.3.0 crash fix |
| 2.3 | [`be5419029410`](seeds/be5419029410.json) | 2.2 | 2026-12-15 19:41 | crashes when loading a race | new PGO profile recorded with the current code |
| 2.2 | [`eb1cbbd2d416`](seeds/eb1cbbd2d416.json) | 2 | 2026-12-15 16:58 | untested | shipped pipeline list, faster matrix functions, chaining after `mtmsr`, helper threads on efficiency cores, menu videos as still images, background stripes not animated |
| 2.1 | [`daaa8776108a`](seeds/daaa8776108a.json) | 2 | 2026-12-15 09:17 | untested | menu videos as still images, background stripes not animated |

## The Legend of Zelda: Twilight Princess (RZDP01)

| | Version | Seed |
|---|---|---|
| Stable | – | – |
| Newest experimental | 1.2 | [`b99ab9a147cd`](seeds/b99ab9a147cd.json) |

### Experimental

| Version | Seed | Based on | Date | Apple TV | Changes |
|---|---|---|---|---|---|
| 1.2 | [`b99ab9a147cd`](seeds/b99ab9a147cd.json) | 1.1 | 2026-12-16 00:20 | untested | own PGO profile (opening scene, Ordon) |
| 1.1 | [`f1d9c3644f10`](seeds/f1d9c3644f10.json) | all games 1 | 2026-12-15 21:40 | untested | Wii Remote + Nunchuk, faster matrix functions, chaining after `mtmsr`, helper threads on efficiency cores |

## Lego Batman 2: DC Super Heroes (S7APWR)

[Status page](games/LegoBatman2.md)

| | Version | Seed |
|---|---|---|
| Stable | – | – |
| Newest experimental | 3.1 | [`0332045e7d61`](seeds/0332045e7d61.json) |

### Experimental

| Version | Seed | Based on | Date | Apple TV | Changes |
|---|---|---|---|---|---|
| 3.1 | [`0332045e7d61`](seeds/0332045e7d61.json) | 3.0 | 2026-12-20 09:16 | untested | PGO profile and vertex formats recorded in gameplay instead of boot/intro/menus, button remapping in the settings |
| 3.0 | [`cda364a9d14c`](seeds/cda364a9d14c.json) | all games 1.1 | 2026-12-17 18:44 | untested | own PGO profile, floating-point registers as local variables, fast paired singles (generator option `fpr`), ahead-of-time vertex loaders, translated REL module |

## All games

### Stable

| Version | Seed | Date | Apple TV | Changes |
|---|---|---|---|---|
| **2** (current) | [`504f897bfe40`](seeds/504f897bfe40.json) | 2026-12-17 09:50 | untested | build path of Mario Kart Wii 2 (LTO kit, race PGO profile, native THP videos) for every game |

### Experimental

| Version | Seed | Date | Apple TV | Changes |
|---|---|---|---|---|
| 1.1 | [`ced924f7b7dc`](seeds/ced924f7b7dc.json) | 2026-12-16 11:20 | untested | faster matrix functions, chaining after `mtmsr`, helper threads on efficiency cores, PGO profile recorded with the current code |
| 1 | [`21c704ddbbb8`](seeds/21c704ddbbb8.json) | 2026-12-14 13:01 | untested | LTO kit and race PGO profile from Mario Kart Wii |
