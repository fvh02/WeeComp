# Seed database

Every seed ever built, sorted by game. Newest first.

- **stable** / **experimental**: listed in [`seeds/index.json`](../seeds/index.json), shown in the app
- **test**: never pushed to the index, only built locally (file is kept in [`seeds/`](../seeds) so it can still be built by hash)

Server: Linux x86-64, dual core, unlimited speed, values are emulation speed (100 % = Wii speed).

## Mario Kart Wii (RMCP01)

| Seed | Type | Version | Based on | Date | Kit · profile | Changes | Server | Apple TV |
|---|---|---|---|---|---|---|---|---|
| [`9fa098d2c780`](../seeds/9fa098d2c780.json) | experimental | 3.0 | 2.3.1 | 2026-12-16 23:05 | lto-5ecfdc68d7dc · rmcp-1622547b71ee | floating-point registers as local variables, fast paired singles, exception check only after the slow memory path (generator option `fpr`); ahead-of-time vertex loaders for 150 recorded vertex formats (test seeds cpu-alpha-1.0.0 + gx-alpha-1.0.0 combined) | race 87–91 % (Ø 88.8 %) instead of 84–88 % (Ø 86.7 %) with 2.3.1, CPU thread −2.4 %; 125+ AOT vertex loaders, 0 differences, no Dolphin warnings | untested |
| [`e435cc04fdbc`](../seeds/e435cc04fdbc.json) | test | cpu-alpha-1.0.0 | 2.3.1 | 2026-12-16 23:02 | lto-5ecfdc68d7dc · rmcp-1622547b71ee | floating-point registers as local variables, fast paired singles, exception check only after the slow memory path (generator option `fpr`) | race 86–90 % (Ø 87.9 %) instead of 83–87 % (Ø 85.9 %), CPU thread −2.4 %; check mode: 325 million blocks, 0 differences | untested |
| [`663b514bcd8d`](../seeds/663b514bcd8d.json) | test | gx-alpha-1.0.0 | 2.3.1 | 2026-12-16 21:30 | lto-5ecfdc68d7dc · rmcp-1622547b71ee | ahead-of-time vertex loaders for 150 recorded vertex formats | check mode: 150 loaders, 0 differences to the software loader; no speed change | untested |
| [`5827f3909ac8`](../seeds/5827f3909ac8.json) | experimental | 2.3.1 | 2.3 | 2026-12-16 17:20 | lto-657a899ab147 · rmcp-1622547b71ee | 2.3 crash fix: Dolphin warnings (ASSERT) are logged instead of ending the app | – | untested |
| [`be5419029410`](../seeds/be5419029410.json) | experimental | 2.3 | 2.2 | 2026-12-15 19:41 | lto-aaa2aafd7636 · rmcp-1622547b71ee | new PGO profile recorded with the current code (race only) | race 119 % (88 % on 2.2), lowest drop 96–100 % (72–74 %), CPU thread −26 %; main menu 339 % (284 %); race type selection 285 % (229 %) | crashes when loading a race (ASSERT in the video thread) |
| [`eb1cbbd2d416`](../seeds/eb1cbbd2d416.json) | experimental | 2.2 | 2 | 2026-12-15 16:58 | lto-5ad5f1eb5ff9 · rmcp-0b612c26658c | shipped pipeline list, faster matrix functions, chaining after `mtmsr`, helper threads on efficiency cores, menu videos as still images, background stripes not animated | race: first 87.9 % (83.6 %), warm 87.7 % (85.4 %), lowest drop 73 % (54 %); main menu 260 % (144 %, single core, earlier build) | untested |
| [`bd6e5ce4db4b`](../seeds/bd6e5ce4db4b.json) | test | – | 2 | 2026-12-15 15:42 | lto-5ad5f1eb5ff9 · rmcp-0b612c26658c | first draft of 2.2: same switches, but menu videos still decoded natively and stripes animated | race: first 87.9 % (83.6 %), warm 87.7 % (85.4 %), lowest drop 73 % (54 %) | untested |
| [`daaa8776108a`](../seeds/daaa8776108a.json) | experimental | 2.1 | 2 | 2026-12-15 09:07 | lto-ac9e6d6bf86e · rmcp-0b612c26658c | menu videos as still images, background stripes not animated | – | untested |
| [`92f003bc349b`](../seeds/92f003bc349b.json) | **stable** | **2** | 1 | 2026-12-15 08:03 | lto-20fc7696134f · rmcp-0b612c26658c | menu videos (THP) decoded natively | main menu 146 % (62 % before) | very good |
| [`108afb024d33`](../seeds/108afb024d33.json) | test | – | 1 | 2026-12-15 07:51 | lto-20fc7696134f · rmcp-0b612c26658c | identical to 2 before it was marked tested; the first TV IPA of 2 carries this seed | main menu 146 % (62 % before) | = 2 |
| [`d61dfa7dfaed`](../seeds/d61dfa7dfaed.json) | **stable** | 1 | – | 2026-12-14 13:01 | lto-09827d02f194 · rmcp-0b612c26658c | LTO kit, race PGO profile | – | race 99–100 %, short drops to 96 %; menus 66–100 %; 2 players freeze after character selection |
| [`979bc3ed8005`](../seeds/979bc3ed8005.json) | test | – | – | 2026-12-14 22:17 | lto-90c769b13d27 · rmcp-0b612c26658c | 1 rebuilt with another LTO kit (branch mp-seeds), without performance overlay setting | – | untested |

## The Legend of Zelda: Twilight Princess (RZDP01)

| Seed | Type | Version | Based on | Date | Kit · profile | Changes | Server | Apple TV |
|---|---|---|---|---|---|---|---|---|
| [`b99ab9a147cd`](../seeds/b99ab9a147cd.json) | experimental | 1.2 | 1.1 | 2026-12-16 00:18 | lto-66faa2cc359f · rzdp-26651c21db8f | own PGO profile (opening scene, Ordon) | opening scene 162 % (min 151 %), Ordon 189 % (min 125 %); CPU thread −23 % / −24 % against 1.1 | untested |
| [`f1d9c3644f10`](../seeds/f1d9c3644f10.json) | experimental | 1.1 | all games 1 | 2026-12-15 22:23 | lto-5ad5f1eb5ff9 · rmcp-0b612c26658c | Wii Remote + Nunchuk, faster matrix functions, chaining after `mtmsr`, helper threads on efficiency cores; Mario Kart profile | opening scene 125 % (min 94 %), Ordon 142 % (min 115 %); without switches 123 % / 142 % | untested |

## Lego Batman 2: DC Super Heroes (S7APWR)

| Seed | Type | Version | Based on | Date | Kit · profile | Changes | Server | Apple TV |
|---|---|---|---|---|---|---|---|---|
| [`0332045e7d61`](../seeds/0332045e7d61.json) | experimental | 3.1 | 3.0 | 2026-12-20 09:16 | lto-16299f55a531 | PGO profile and vertex formats recorded in gameplay, button remapping in the settings | – | untested |
| [`cda364a9d14c`](../seeds/cda364a9d14c.json) | experimental | 3.0 | all games 1.1 | 2026-12-17 18:44 | lto-77c841b3129c | own PGO profile, CPU track (`fpr`), AOT vertex loaders, translated REL module | – | untested |
| [`ced924f7b7dc`](../seeds/ced924f7b7dc.json) | experimental | all games 1.1 | – | 2026-12-16 11:24 | lto-aaa2aafd7636 · rmcp-1622547b71ee | see all games | REL module translated (116,070 → 11 missing blocks): intro video 53 % median (31 % before, 25 % without AOT), CPU thread −60 %; intro 64 % (69 % without AOT, different scene timing) | untested |

## All games (general seeds)

| Seed | Type | Version | Based on | Date | Kit · profile | Changes | Server | Apple TV |
|---|---|---|---|---|---|---|---|---|
| [`504f897bfe40`](../seeds/504f897bfe40.json) | **stable** | **2** | Mario Kart 2 | 2026-12-17 09:50 | lto-3065d63b4378 · rmcp-0b612c26658c | build path of Mario Kart Wii 2 for every game; kit with the 2.3.1 crash fix and the 95% test value; controls per game | – | untested |
| [`e994c80f4f9d`](../seeds/e994c80f4f9d.json) | test | – | Mario Kart 2 | 2026-12-17 | lto-20fc7696134f · rmcp-0b612c26658c | first draft of 2 with the old Mario Kart 2 kit (no crash fix, no 95% value) | – | untested |
| [`ced924f7b7dc`](../seeds/ced924f7b7dc.json) | experimental | 1.1 | 1 | 2026-12-16 11:24 | lto-aaa2aafd7636 · rmcp-1622547b71ee | switches of Mario Kart 2.3 (matrix functions, chaining after `mtmsr`, helper threads), PGO profile recorded with the current code | per game, see below | untested |
| [`21c704ddbbb8`](../seeds/21c704ddbbb8.json) | experimental | 1 | – | 2026-12-14 13:01 | lto-09827d02f194 · rmcp-0b612c26658c | LTO kit and race PGO profile from Mario Kart Wii | – | untested |
| [`ddaf402c21c1`](../seeds/ddaf402c21c1.json) | test | – | – | 2026-12-14 22:17 | lto-90c769b13d27 · rmcp-0b612c26658c | 1 with another LTO kit (branch mp-seeds), without performance overlay setting | – | untested |

### Server results of all games 1.1 (`ced924f7b7dc`)

| Game | Server |
|---|---|
| FIFA 14 Legacy Edition | title screen 226 % (min 207 %), autosave dialog while loading 89 % (min 70 %); without AOT 179 % / 78 %; ~42,000 blocks not pre-translated |
| Go Vacation | title screen 46 % (min 37 %), player registration 35–38 % (min 25 %); without AOT 26–27 %; ~36,000 blocks (0x802c–0x8058) not pre-translated |
| Lego Batman: The Videogame | intro 111–166 % (min 70 % at start, 102 % in the intro); without AOT 18–19 % |
| Lego Harry Potter: Years 1–4 | loading 1438 %, intro 93–153 % (min 60 %); without AOT 81–86 %; 10 blocks not pre-translated |
| Lego Harry Potter: Years 5–7 | loading 822 %, title screen 122 % (min 109 %), intro 75 % (min 40 %); without AOT 37–52 % |
| Lego Star Wars: The Complete Saga | intro 114–115 % (min 104 %); without AOT 19–20 %; 9 blocks not pre-translated |
| Lego The Lord of the Rings | intro cutscene 32–43 % (min 16 %); without AOT 37–38 %; ~109,000 blocks not pre-translated |
| Mario Party 8 | minigame demo 165 % (min 134 %), title screen 173–178 % (min 145 %); without AOT 58–77 %; ~1,300 REL blocks not pre-translated |
| Mario Party 9 | demo 103 % (min 93 %), title intro 137 % (min 90 %), title screen 104 % (min 86 %); without AOT 35–36 %; ~10,000 REL blocks not pre-translated |
| Need for Speed Undercover | controller info screen 303 % (min 284 %); intro video 41–66 % (min 38 %); without AOT 101 % / 17–19 % |
| Spectrobes Origins | save file dialog 147–150 % (min 133 %); without AOT 31–32 % |
| Super Mario Galaxy 2 | title screen 136–137 % (min 121 %); without AOT 50 %; ~800 blocks not pre-translated |
| Zelda: Skyward Sword | Wii Remote dialog 865 % (min 782 %), file select 104–118 % (min 93 %); without AOT 309 % / 60 %; ~9,900 blocks not pre-translated |
