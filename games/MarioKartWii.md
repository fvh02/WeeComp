# Mario Kart Wii – Status

[← Back](../Compatibility.md)

🟢 Working > 🟡 Working with bugs > 🔵 Work in Progress > 🟣 Untested > 🔴 Not Working

| Feature | Status |
|---|---|
| Building IPAs | 🟢 Working |
| Pushing IPAs to AppleTV | 🟢 Working |
| Starting IPAs | 🟢 Working |
| Wrist strap screen | 🟢 Working |
| Press A screen | 🟢 Working |
| Creating a licence | 🟡 Working with bugs (slowed down) |
| Selecting a licence | 🟡 Working with bugs (slowed down) |
| Main menu | 🟡 Working with bugs (slowed down) |
| Singleplayer race type screen | 🟡 Working with bugs (slowed down) |
| Grand Prix screen | 🟡 Working with bugs (slowed down) |
| In race | 🟡 80-100% Speed with few slowdowns to 40-60% |
| Time Trials | 🟣 Untested |
| VS Race | 🟣 Untested |
| Battle | 🟣 Untested |
| Multiplayer race type | 🟣 Untested |
| 2 players | 🔴 Not Working (picture freezes after both characters are chosen) |
| 3 players | 🟣 Untested |
| 4 players | 🟣 Untested |
| Award ceremony | 🟣 Untested |
| Mario Kart Channel | 🟣 Untested |
| Event screens | 🟣 Untested |
| Online (Wi-Fi) | 🟣 Untested |
| Options and data | 🟣 Untested |
| Unlock screens | 🟣 Untested |
| Saving | 🟣 Untested |

## Seed measurements

Server: Linux x86-64, dual core, unlimited speed.

Measured in speed, not FPS: when the emulation can't keep up, the whole Wii runs slower and the game goes into slow motion. Speed is emulated time divided by real time, 100 % is as fast as on a Wii, and it is comparable between games that render at 60, 30 or a changing frame rate. The speed limit is off during these tests only (the app keeps it on), so values above 100 % show the headroom.

| Version | Seed | Apple TV | Server |
|---|---|---|---|
| gx-alpha-1.0.0 | [`663b514bcd8d`](../seeds/663b514bcd8d.json) | untested | check mode: 150 ahead-of-time vertex loaders, 0 differences to the software loader; no speed change on the server (vertex loading is not the bottleneck there) |
| cpu-alpha-1.0.0 | [`e435cc04fdbc`](../seeds/e435cc04fdbc.json) | untested | race 86–90 % (Ø 87.9 %) instead of 83–87 % (Ø 85.9 %) with the 2.3.1 code, CPU thread −2.4 %; check mode: 325 million blocks, 0 differences |
| 3.0 | [`9fa098d2c780`](../seeds/9fa098d2c780.json) | untested | race 87–91 % (Ø 88.8 %) instead of 84–88 % (Ø 86.7 %) with 2.3.1, CPU thread −2.4 %; race start from class selection: 125+ ahead-of-time vertex loaders with 0 differences, no Dolphin warnings |
| 2.3.1 | [`5827f3909ac8`](../seeds/5827f3909ac8.json) | untested | – |
| 2.3 | [`be5419029410`](../seeds/be5419029410.json) | crashes when loading a race (Dolphin ASSERT in the video thread) | race 119 % (88 % on 2.2), lowest drop 96–100 % (72–74 %), CPU thread −26 %; main menu 339 % (284 %); race type selection 285 % (229 %) |
| 2.2 | [`eb1cbbd2d416`](../seeds/eb1cbbd2d416.json) | untested | race: first 88 % (84 % on 2), warm 88 % (85 %), lowest drop 73 % (54 %) |
| 2.1 | [`daaa8776108a`](../seeds/daaa8776108a.json) | untested | – |
| 2 | [`92f003bc349b`](../seeds/92f003bc349b.json) | very good | main menu 146 % (62 % before) |
| 1 | [`d61dfa7dfaed`](../seeds/d61dfa7dfaed.json) | race 99–100 %, short drops to 96 %; menus 66–100 %; 2 players freeze after character selection | – |
