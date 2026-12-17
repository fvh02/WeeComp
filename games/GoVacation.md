# Go Vacation – Status

[← Back](../Compatibility.md)

🟢 Working > 🟡 Working with bugs > 🔵 Work in Progress > 🟣 Untested > 🔴 Not Working

| Feature | Status |
|---|---|
| Building IPAs | 🟢 Working |
| Pushing IPAs to AppleTV | 🟢 Working |
| Starting IPAs | 🟣 Untested |
| Wrist strap screen | 🟣 Untested |
| Air hockey | 🟣 Untested |
| Beach volleyball | 🟣 Untested |
| Clay shooting | 🟣 Untested |
| Shooting gallery | 🟣 Untested |
| Scuba diving | 🟣 Untested |
| Ski jumping | 🟣 Untested |
| Skydiving | 🟣 Untested |
| Snowboarding | 🟣 Untested |
| Tennis | 🟣 Untested |
| Water gun battle | 🟣 Untested |
| Saving | 🟣 Untested |
| 2 players | 🟣 Untested |

## Seed measurements

Server: Linux x86-64, dual core, unlimited speed.

Measured in speed, not FPS: when the emulation can't keep up, the whole Wii runs slower and the game goes into slow motion. Speed is emulated time divided by real time, 100 % is as fast as on a Wii, and it is comparable between games that render at 60, 30 or a changing frame rate. The speed limit is off during these tests only (the app keeps it on), so values above 100 % show the headroom.

| Version | Seed | Apple TV | Server |
|---|---|---|---|
| 1.1 | [`ced924f7b7dc`](../seeds/ced924f7b7dc.json) | untested | title screen 46 % (min 37 %), player registration 35–38 % (min 25 %); without AOT 26–27 % in player registration; ~36,000 blocks (0x802c–0x8058) not pre-translated, most of the game code |
