<p align="center">
  <img src="docs/assets/lamplight.jpg" alt="Ruina on a dual-screen handheld, a still from the port trailer" width="92%">
</p>

<h1 align="center">Ruina · 廃都の物語 on Nintendo 3DS</h1>

<p align="center"><em>Set out from Holm with a lamp and a blank map.</em></p>

<p align="center">
  <img alt="3DS and 2DS" src="https://img.shields.io/badge/Nintendo-3DS_%2F_2DS-923F35?style=flat-square">
  <img alt="C++17" src="https://img.shields.io/badge/C%2B%2B17-libctru_%2B_Citro2D-415D62?style=flat-square">
  <img alt="Japanese and Chinese" src="https://img.shields.io/badge/Text-JA_%2F_ZH_%2F_Dual-896439?style=flat-square">
  <a href="https://github.com/starrimly/ruina-3ds-port/releases/tag/v2.0"><img alt="v2.0" src="https://img.shields.io/badge/Release-v2.0-C9A765?style=flat-square"></a>
  <a href="LICENSE"><img alt="MIT code" src="https://img.shields.io/badge/Code-MIT-4B6449?style=flat-square"></a>
</p>

<p align="center"><strong>English</strong> · <a href="README.zh-CN.md">简体中文</a></p>

<p align="center">
  <a href="https://github.com/starrimly/ruina-3ds-port/releases/tag/v2.0">Download v2.0</a> ·
  <a href="docs/RELEASE_v2.0.md">Release notes</a> ·
  <a href="docs/BUILD.md">Build guide</a> ·
  <a href="translations/README.md">Chinese text</a> ·
  <a href="https://www.freem.ne.jp/win/game/2037">Original game</a>
</p>

---

A locked door is easy to forget. In *Ruina*, the way back to it might matter several evenings later.

On the 3DS, press **Y** to unfold the map. Circle the door with the stylus, put the pen away and keep walking. The mark will still be there when you return.

This unofficial port of **枯草章吉’s Ruina 廃都の物語**, based on Japanese version 1.21, runs on a native C++17 engine built with libctru and Citro2D. The upper screen carries the original illustrations and dialogue. The lower screen serves as a map, a party journal and a record of the last battle.

**Game text is available in Japanese, Simplified Chinese and a parallel Japanese–Chinese view.** This English guide covers installation and play.

## Start here

1. Download [ruina-3ds-v2.0.cia](https://github.com/starrimly/ruina-3ds-port/releases/download/v2.0/ruina-3ds-v2.0.cia). Compare the file with [SHA256SUMS.txt](SHA256SUMS.txt).
2. If you played a test build, back up the entire `/ruina3ds/` folder on your SD card first. Put the CIA in `/cias/` and use your usual installer on a system already configured for homebrew.
3. Highlight the icon in the HOME Menu to see the floating city and hear the short stereo theme. Start a new game or load a previous save. When upgrading, try an empty slot and reload it before replacing an older save.

The game has six save slots. Older builds may be unable to read later saves containing custom names or event state. To build a Homebrew Launcher **3DSX** from your own files, follow the [build guide](docs/BUILD.md).

## Out in the field

| Task | Controls |
| --- | --- |
| Investigate | Move the white cursor with the D-pad and press **A**. On the expanded map, tap once to move and again to investigate. |
| Draw on the map | Press **Y**, then **X**. Cycle through freehand, circle and eraser with **X**. Drag outwards from the centre of a circle. |
| Put away the pen | **SELECT** undoes the last stroke. **R** hides or shows the ink. **B** leaves writing mode. |
| Check the party | Open the menu with **B** or touch a journal shortcut. Equipment previews show four stat changes, including the cost of putting away a shield. |
| Find the field guide | Press **SELECT** while exploring. |
| Enter a name | **Y** changes pages, **B** erases and **START** confirms. The first two pages collect katakana. |

![The field journal, map and party](docs/assets/journal.png)

## Reading side by side

Press **L** during a conversation to cycle languages without advancing the scene. In parallel view, read Japanese above and Chinese below. **A** reveals or advances text. Hold **R** to move quickly.

Missed a name? Press **Y** for the reading log. Use Up and Down to change entries, then Left and Right to turn the pages of a long entry. A sideways swipe works too.

![Dialogue and parallel reading](docs/assets/reading.png)

## A moment to check the last hit

Tap an enemy once to preview the target. Tap it again or press **A** to commit. The upper screen follows the current strike while the journal tracks the party's HP and MP, the target and the two preceding actions. Heavy blows pause briefly on contact. A miss sends the target sidestepping.

Press **Y** or touch the upper-right corner of the journal to pause. The log holds the last 16 actions already shown. **B** or **Y** takes you back to the same frame. Tap **A** to skip one action or hold **A** or **R** to speed up the turn. After a fight, press **X** in the field guide or reading log to revisit it.

![Party status, battle commands and target selection](docs/assets/combat.png)

*The cover is a still from the port trailer. The screen pairs above come from development builds running in an emulator. Some labels and controls have since changed.*

## Choosing an upper display

| Mode | What changes |
| --- | --- |
| Standard · 400 × 240 | Fixed 2D. Use this on the original 2DS. |
| Wide · 800 × 240 | Higher horizontal sampling on supported systems. The map and touch coordinates stay the same. |
| Auto | On a stereoscopic 3DS, turn off Pure mode, select Soft or Standard depth and slowly raise the slider. |

In stereo, the backdrop sits behind the enemy ranks and each target cursor follows its subject. Depth eases back for reading. Text and damage numbers stay on the screen plane. Lower the slider completely for immediate 2D, or press **SELECT** alone at the title screen to restore Standard mode.

## Development and testing

The [engine](source_engine/) interprets the original events, resolves combat and manages saves. The [tools](tools/) build local game data and join it to the [Simplified Chinese catalog](translations/README.md). The repository contains the port code and translation files. The original game, RTP, font files and compiled media are separate inputs.

All four origins reached the true ending in fixed-seed runs without dedicated levelling loops. The runs covered 495 encounters and 2,436 rounds. These are scripted routes with known solutions. See [v1.0 test notes](docs/RELEASE_v1.0.md) for limits and remaining hardware checks.

To report a problem, include the console model, version, origin, location, party and the shortest sequence that reproduces it. Please hide plot details behind a spoiler warning.

## Thanks

Thank you to **枯草章吉** for *Ruina*, to the artists and musicians credited in the original game, and to the Chinese community whose guides and discussions have kept the game in circulation. Special thanks to **Gemini Neon** and **6.3 Astra** for their help with the port.

Original engine and tool code is available under the [MIT license](LICENSE). All original and third-party material belongs to its respective creators. This fan project is independent of the original author and Nintendo. See [credits and rights contacts](THIRD_PARTY.md).
