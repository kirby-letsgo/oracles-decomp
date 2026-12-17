# The Legend of Zelda: Oracle of Ages & Oracle of Seasons

Play **Oracle of Ages** and **Oracle of Seasons** natively on macOS, Windows, Linux and Android. Both games run from C code rebuilt from the originals. You supply your own USA or European ROM for each game you want to play.

## Start playing

[![Install with Decomp Buddy](https://decompbuddy.com/install-button.svg)](https://decompbuddy.com/games/the-legend-of-zelda-oracle-of-ages-game-boy-color-kirby-letsgo?install)
[![Open in Quiver Launcher](https://img.shields.io/badge/Open_in-Quiver_Launcher-5B45AB?style=for-the-badge)](https://quiverlauncher.com/apps/the-legend-of-zelda-oracle-of-ages-oracle-of-seasons-oracles-decomp)
[![Install with Obtainium for Android](https://img.shields.io/badge/Android-Obtainium-17644B?style=for-the-badge)](https://apps.obtainium.imranr.dev/redirect?r=obtainium%3A%2F%2Fapp%2F%257B%2522id%2522%253A%2522org.oracles%2522%252C%2522url%2522%253A%2522https%253A%252F%252Fgithub.com%252Fkirby-letsgo%252Foracles-decomp%2522%252C%2522author%2522%253A%2522kirby-letsgo%2522%252C%2522name%2522%253A%2522Oracles%2522%257D)

1. [Download the latest release](https://github.com/kirby-letsgo/oracles-decomp/releases/latest) for your system and install it.
2. Open Oracles and select the **Ages** or **Seasons** tab.
3. Choose **Add ROM…** and select your ROM. Once imported, choose **Title screen** to start playing.

## Quality-of-life improvements

- **Widescreen (16:10 and 16:9)** — see the rooms around you, not just the one you're in
- **Save states** — 4 slots with thumbnails, plus a Resume state from wherever you last quit
- **Offline save transfers** — open either game’s **Save files** menu to import or export all three in-game slots as one `.sav` file, or transfer an individual save state and its preview as an `.orstate` file. Save states require the same game and ROM region
- **Save sync** — your saves and states follow you between desktop and phone, no passwords
- **[RetroAchievements](https://retroachievements.org/)** — earn softcore achievements in both games and check your badges under **Pause → Achievements** or on the companion screen. Sign in through **Settings** and start each game online once. After that, offline unlocks sync when you reconnect.
- **Remappable controls** — every button, for keyboard and gamepad
- **Fast-forward** — hold Tab, or the right trigger; 3x by default, 2x to 8x in Settings
- **Screen filters** — sharp, scanlines, LCD grid, CRT, or the xBRZ and hqx pixel-art scalers, and true Game Boy Color colours
- **Fast text and faster menus** — optional, off by default
- **Quick swap and up to 6 item slots** — optional, off by default
- **Mods** — Lua folder mods; see [MODDING.md](MODDING.md). The in-app Mods screen is
  hidden until the upcoming mods release.
- **Android dual-screen support** — use the second screen for touch inventory, maps, walkthroughs and achievements. Turn on **Settings → Dual screen** to reveal **Swap screens** and choose which display shows the game. Tap the gear on the companion screen to choose a preset or a custom RGB background and which tabs appear.
- **Desktop dual-screen support** — turn on **Settings → Dual screen** for a separate window with Inventory, Map and Achievements tabs. Drag it to a second monitor or keep it beside the game. Its **Settings** tab lets you choose a preset or a custom RGB background and which tabs appear.

## Player guides

- [Getting started](https://github.com/kirby-letsgo/oracles-decomp/wiki/Getting-started)
- [Controls and settings](https://github.com/kirby-letsgo/oracles-decomp/wiki/Controls-and-settings)
- [Saves and sync](https://github.com/kirby-letsgo/oracles-decomp/wiki/Saves-and-sync)
- [Android and dual-screen handhelds](https://github.com/kirby-letsgo/oracles-decomp/wiki/Android-and-dual-screen-handhelds)
- [Frontend setup](https://github.com/kirby-letsgo/oracles-decomp/wiki/Frontend-setup)
- [Troubleshooting](https://github.com/kirby-letsgo/oracles-decomp/wiki/Troubleshooting)

For build instructions, see [Development](DEVELOPMENT.md). For Lua mods, see [Modding](MODDING.md). To report a problem, [open an issue](https://github.com/kirby-letsgo/oracles-decomp/issues).

## AI DISCLOSURE

[![REAL Level 4 — Major AI (2026)](design/real-rating-4.png)](https://www.realgoodai.org/real-rating)

I use Astra or Claude Code to write the native game port. The Node.js save sync is the only part that is mostly written by me. I decide what to build, how it should feel to play, and when it’s ready to ship.

I test the port by hand on Android, macOS, and Linux. I don’t have a Windows computer, so I usually don’t test the Windows build myself.

If you don't want to use it for that I completely understand.

## Not affiliated with Nintendo

Oracles is an independent fan project. Nintendo and Capcom have no affiliation with the project and do not sponsor or endorse it. The Legend of Zelda and its game titles belong to their respective owners. The downloads include no ROMs or original game data.
