# FIFA 14 Legacy Edition – Status

[← Back](../Compatibility.md)

🟢 Working > 🟡 Working with bugs > 🔵 Work in Progress > 🟣 Untested > 🔴 Not Working

| Feature | Status |
|---|---|
| Building IPAs | 🟢 Working |
| Pushing IPAs to AppleTV | 🟢 Working |
| Starting IPAs | 🟣 Untested |
| Wrist strap screen | 🟣 Untested |
| Title screen | 🟣 Untested |
| Main menu | 🟣 Untested |
| Options | 🟣 Untested |
| In game | 🟣 Untested |
| Pause menu | 🟣 Untested |
| Saving | 🟣 Untested |
| 2 players | 🟣 Untested |

## Seed measurements

Server: Linux x86-64, dual core, unlimited speed.

Measured in speed, not FPS: when the emulation can't keep up, the whole Wii runs slower and the game goes into slow motion. Speed is emulated time divided by real time, 100 % is as fast as on a Wii, and it is comparable between games that render at 60, 30 or a changing frame rate. The speed limit is off during these tests only (the app keeps it on), so values above 100 % show the headroom.

| Version | Seed | Apple TV | Server |
|---|---|---|---|
| 1.1 | [`ced924f7b7dc`](../seeds/ced924f7b7dc.json) | untested | title screen 226 % (min 207 %), autosave dialog while loading 89 % (min 70 %); without AOT 179 % / 78 %; ~42,000 blocks not pre-translated, most of the game code |
