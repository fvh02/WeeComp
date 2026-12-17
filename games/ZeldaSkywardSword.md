# Zelda: Skyward Sword – Status

[← Back](../Compatibility.md)

🟢 Working > 🟡 Working with bugs > 🔵 Work in Progress > 🟣 Untested > 🔴 Not Working

| Feature | Status |
|---|---|
| Building IPAs | 🟢 Working |
| Pushing IPAs to AppleTV | 🟣 Untested |
| Starting IPAs | 🟣 Untested |
| Wrist strap screen | 🟣 Untested |
| Title screen | 🟣 Untested |
| File select | 🟣 Untested |
| Opening scene | 🟣 Untested |
| Sword fighting (MotionPlus) | 🟣 Untested |
| Skyloft | 🟣 Untested |
| Flying | 🟣 Untested |
| Item wheel | 🟣 Untested |
| Map | 🟣 Untested |
| Saving | 🟣 Untested |
| 2 players | 🟣 Untested |

## Seed measurements

Server: Linux x86-64, dual core, unlimited speed.

Measured in speed, not FPS: when the emulation can't keep up, the whole Wii runs slower and the game goes into slow motion. Speed is emulated time divided by real time, 100 % is as fast as on a Wii, and it is comparable between games that render at 60, 30 or a changing frame rate. The speed limit is off during these tests only (the app keeps it on), so values above 100 % show the headroom.

| Version | Seed | Apple TV | Server |
|---|---|---|---|
| 1.1 | [`ced924f7b7dc`](../seeds/ced924f7b7dc.json) | untested | Wii Remote dialog 865 % (min 782 %), file select 104–118 % (min 93 %); without AOT 309 % / 60 %; ~9,900 blocks not pre-translated |
