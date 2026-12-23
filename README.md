<p align="center">
  <img src="docs/assets/promo.png" alt="Ruina running on a New Nintendo 3DS XL by lamplight" width="92%">
</p>

<h1 align="center">Ruina · 廃都の物語 // 3DS</h1>

<p align="center">
  <em>Set out from Holm with a lamp and a blank map — rebuilt natively for Nintendo 3DS &amp; 2DS.</em>
</p>

<p align="center">
  <img alt="Platform: All 6 3DS/2DS Models" src="https://img.shields.io/badge/Platform-All%206%203DS%2F2DS%20Models-923F35?style=flat-square">
  <img alt="Engine: Custom C++17 & libctru" src="https://img.shields.io/badge/Engine-Custom%20C%2B%2B17%20%26%20libctru-415D62?style=flat-square">
  <img alt="Text: JA / ZH / Parallel" src="https://img.shields.io/badge/Text-JA%20%2F%20ZH%20%2F%20Parallel-896439?style=flat-square">
  <a href="https://github.com/starrimly/ruina-3ds-port/releases/tag/v2.0"><img alt="Release: v2.0" src="https://img.shields.io/badge/Release-v2.0-C9A765?style=flat-square"></a>
  <a href="LICENSE"><img alt="License: MIT (Code Only)" src="https://img.shields.io/badge/License-MIT%20%28Code%20Only%29-4B6449?style=flat-square"></a>
</p>

<p align="center">
  <strong>English</strong> · <a href="README.zh-CN.md">简体中文</a>
</p>

<p align="center">
  <a href="https://github.com/starrimly/ruina-3ds-port/releases/tag/v2.0">Download v2.0</a> ·
  <a href="docs/RELEASE_v2.0.md">v2.0 Notes</a> ·
  <a href="docs/BUILD.md">Build Guide</a> ·
  <a href="translations/README.md">Chinese Catalog</a> ·
  <a href="https://www.freem.ne.jp/win/game/2037">Original Game (Freem!)</a> ·
  <a href="#copyright-disclaimer--takedown">Copyright &amp; Takedown</a>
</p>

> [!IMPORTANT]
> **Unofficial, non-commercial fan port.** This Git repository contains **original engine source code, build/verification tooling, and a hash-indexed community Simplified Chinese catalog only** — no original game files, RPG Maker 2000 RTP, Japanese scripts, artwork, music, SoundFonts, or fonts are stored in the source tree. All original IP belongs to **枯草章吉** and the respective creators. **Rights holders:** if any material requires attribution correction or removal, please see [Copyright, Disclaimer &amp; Takedown](#copyright-disclaimer--takedown) for immediate priority removal.

---

A locked door is easy to forget. In *Ruina*, the way back to it might matter several evenings later.

On the Nintendo 3DS, press **Y** to unfold the dungeon map on the touch screen. Circle the door with the stylus, put the pen away, and keep walking — the ink stays saved to that map when you return.

This unofficial native port of **枯草章吉’s *Ruina 廃都の物語*** (based on Japanese v1.21) is **not an emulator or EasyRPG wrapper**. It compiles all 73 RPG Maker 2000 LCF data files into deterministic native binary tables and executes events, dungeon exploration, combat, and dual-screen rendering in a from-scratch **C++17 + `libctru` / `Citro2D`** engine. The upper screen frames the original illustrations, dialogue, and layered stereoscopic combat; the lower touch screen transforms into a tactile **parchment gamebook — writable dungeon map, party journal, parallel text pane, and pauseable battle log**.

> **In-game text** is available in **Japanese**, **Simplified Chinese**, and a **parallel Japanese–Chinese view**. This English README covers v2.0 highlights, architecture, controls, and building from your own copy.

## New in v2.0

- **Compact Opus Music (~60% Smaller CIA)** — 98 soundtrack pieces now stream via `libopus`, cutting the CIA footprint from `374,227,904 B` (v1.0) down to **`151,151,552 B` (144.1 MiB)**.
- **Richer Save, Battle & Shop Screens** — Continue screens display save slot, play time, and gold at a glance; the lower battle screen adds target preview & battle log integration; shops show gold balances before and after each transaction.
- **Revised Simplified Chinese Text** — Updated dialogue lines, monster names, and skill names across the catalog, instantly switchable via **L** (JA / ZH / Parallel).
- **Expanded Automated Regression** — 26 CTest suites covering core/display/audio lifecycle, all four True Ending routes, and 81 legacy save fixtures.

*Note: v2.0 ships the verified RC5 binary directly (so the in-game credits screen still reads `v2.0 RC5`). See [v2.0 Release Notes](docs/RELEASE_v2.0.md) for current verification scope and open hardware checks.*

## Why a Native Port? (Highlights)

- **Zero-Wrapper Native C++17 RM2k Engine** — Rather than wrapping an interpreter on a 268–804 MHz handheld, the offline toolchain compiles all 73 Japanese LCF files (`4,028` event pages across `64` maps) into deterministic binary containers executed at 60 Hz (`-Wall -Wextra -Werror`). Startup is instant, memory stays bounded on Old 3DS/2DS, and every UI screen is purpose-built for dual displays.
- **Stylus-Writable Dungeon Map (True Gamebook Feel)** — Press **Y** to unfold the map on the lower screen and **X** to pick up the pen: switch between freehand ink, drag-from-center circles, and eraser, undo strokes with **SELECT**, and toggle ink visibility with **R**. Every annotation persists per map alongside your journey.
- **Dual-Screen Live Battle Journal & Pauseable Action Replay** — Tap an enemy once to preview the target and tap again (or press **A**) to commit. The upper screen delivers combat with hit-stop on heavy blows and sidestep dodges on misses, while the lower journal tracks party HP/MP, target state, weaknesses, blocks, crits, and recent actions. Press **Y** mid-battle to pause, inspect the last **16** displayed actions, and resume on the exact same frame — or press **X** after the fight to revisit it.
- **Split-Screen Parallel Reading & Switchable Typography** — Press **L** during any conversation to cycle **Japanese**, **Simplified Chinese**, or **Parallel (Japanese top / Chinese bottom)** without advancing the line. Backed by **24,330** SHA-256-aligned entries (`23,952` event/DB + `378` dynamic aliases) with control-token validation, switchable **Sans / Mincho** fonts (`12 / 14 / 16 px`), and a swipeable dialogue backlog (**Y**).
- **4-Stat Equipment Preview, Shop Balance & Pure / Gamebook UI** — Equipment comparisons display Attack, Defense, Mind, and Agility deltas at once, automatically factoring in shield removal when testing two-handed weapons; shops show pre/post-purchase gold; toggle freely between the hand-drawn parchment gamebook UI and **Pure Mode**.
- **All 6 Hardware Models & 5-Plane Stereoscopic 3D** — Supports Standard `400 × 240` 2D (Old 2DS safe), Wide `800 × 240` 2D (higher horizontal resolution with identical touch coordinates), and **Auto Stereoscopic 3D** with five depth planes (backdrop, map paper, per-enemy Y-depth, weather foreground, and `0.0` screen-locked UI/text/damage numbers), slider hysteresis, and automatic depth easing while reading.
- **Threaded Dual-Backend Opus/IMA-ADPCM Audio & Atomic A/B Saves** — A background refill thread streams compact Opus BGM (`98` tracks) and low-latency sound effects (`199` SEs) over NDSP or CSND fallback, paired with a stereo HOME Menu chime (*Dawn over the Mist City*). Six save slots use **dual-generation A/B atomic writes with readback verification and automatic corruption recovery**.
- **Deterministic 4-Origin Full-Game Verification** — All four origins (**Knight**, **Outlaw**, **Sage**, **Temple**) complete fixed-seed no-grind runs from New Game through the True Ending and clear-save reload (**495 encounters**, **2,436 battle rounds**) across **26 CTest suites** plus 81 legacy save checks.

## Visual Tour

### Writable Map & Field Journal

Press **Y** to unfold the map and **X** to annotate landmarks, locked doors, or forks with the stylus; open party status, skills, inventory, and 4-stat equipment previews directly from the lower parchment shortcuts.

![The field journal, writable map and party](docs/assets/journal.png)

### Parallel Japanese–Chinese Reading

Press **L** at any line to cycle languages without skipping dialogue; in parallel mode, Japanese stays on the upper screen while Simplified Chinese appears cleanly below. Press **Y** for the swipeable reading backlog.

![Dialogue and parallel reading](docs/assets/reading.png)

### Live Battle Journal & Mid-Combat Pause

Preview targets by touch, watch hit-stop and dodge feedback on the upper screen, and press **Y** at any moment to pause and inspect the last 16 rendered battle actions before resuming on the exact same frame.

![Party status, battle commands and target selection](docs/assets/combat.png)

*The screen pairs above were captured from development builds in an emulator; minor labels and button positions were further refined for v2.0.*

## By the Numbers

| Area | Verified Scope (`v2.0` Standalone Tree) |
| --- | --- |
| **Custom Codebase** | **32,356 lines** across **109 files** — 50 C++17 engine files (`21,101` LOC), 3 PC driver files (`774` LOC), 35 build/baker/verification tools (`4,237` LOC), 21 C++/Python test suites (`6,244` LOC) |
| **Compiled World & Events** | **73** Japanese RM2k LCF files compiled into **4,028 event pages** across **64 maps** · **932** SHA-256 verified input assets |
| **Localization & Typography** | **24,330** catalogued entries (**23,952** event/DB + **378** aliases, hash-aligned) · Noto Sans SC / Noto Serif SC A8 atlases (`12 / 14 / 16 px`) |
| **Media & Compact Audio** | **98** Opus-encoded music tracks + **199** SEs (CIA shrunk from `356.9 MiB` to **`144.1 MiB`**) · **165** pictures · **150** monsters · **58** panoramas · **55** battle anims · **13** chipsets · stereo HOME chime |
| **Automated Verification** | **26 CTest suites** · **9** story-route replays including **4** fixed-seed no-grind True Ending runs (**495 encounters**, **2,436 rounds**) + **81** legacy save fixtures |

| Origin (Seed 42, No Grinding) | Encounters | Total Rounds | Final Boss Rounds | Outcome |
| --- | ---: | ---: | ---: | --- |
| **Knight** | 117 | 541 | 21 | True Ending + Clear-Save Reload |
| **Outlaw** | 115 | 571 | 21 | True Ending + Clear-Save Reload |
| **Sage** | 136 | 637 | 22 | True Ending + Clear-Save Reload |
| **Temple** | 127 | 687 | 21 | True Ending + Clear-Save Reload |

*Extended physical console endurance, sleep recovery, stereo comfort across hardware variants, HOME speaker playback, and independent human proofreading of the Simplified Chinese text remain open for community verification.*

## Controls (`v2.0`)

| Context | Controls |
| --- | --- |
| **Field Exploration** | **D-Pad** moves cursor & **A** investigates · On expanded map, tap once to move and tap again to investigate · **SELECT** opens field guide |
| **Map Annotation** | **Y** unfolds map · **X** enters drawing mode & cycles **freehand / circle / eraser** (drag outward from center for circles) · **SELECT** undoes stroke · **R** toggles ink visibility · **B** exits drawing |
| **Dialogue & Reading** | **A** reveals/advances line · **L** cycles **JA / ZH / Parallel** without advancing · Hold **R** fast-forwards · **Y** opens reading log (**Up/Down** entries, **Left/Right** or swipe long pages) |
| **Combat & Battle Log** | Tap enemy once to preview, tap again or **A** to confirm · **Y** (or top-right touch) pauses to browse last **16** actions (**B/Y** resumes exact frame) · **A** skips action · Hold **A/R** speeds up · **X** in guide/log replays last battle |
| **Party, Shop & Naming** | **B** or lower-screen shortcut opens party/bag/skills/equipment (4-stat preview & shop balance) · Name entry: **Y** flips pages (katakana on pages 1–2), **B** erases, **START** confirms |
| **Display & Recovery** | Choose **Standard (`400 × 240`)**, **Wide (`800 × 240`)**, or **Auto (3D)** in Settings · Lower 3D slider to 0 for instant 2D · Press **SELECT** alone at Title to restore Standard `400 × 240` |

> Exit the game and back up the entire `/ruina3ds/` directory on your SD card (saves, map annotations, gallery, and preferences) before upgrading. The game provides **6 save slots** with atomic A/B verification; save to an empty slot and reload after restarting first.

## Architecture

```
User-Supplied Ruina v1.21 (73 LCF files + media) + RPG Maker 2000 RTP + GM SoundFont
   │
   ├─► tools/prepare.py + lcf2xml.exe               Export 73 LCF files & verify 932 input SHA-256 hashes
   ├─► tools/bake_events / database / maps / boot   Compile 4,028 event pages & 64 maps into deterministic bins
   ├─► tools/compile_zh.py + translations/          Hash-join 24,330 ZH entries & verify control tokens
   └─► tools/bake_textures / font_bin / compact_music  Bake ETC1 .t3x, A8 fonts & compact Opus / IMA-ADPCM audio
          │
          ▼
   source_engine/ (Native C++17 · -Wall -Wextra -Werror · libctru · Citro2D · libopus · NDSP/CSND)
   ├─ core/          VM (60 Hz event/map/battle interpreter), Save (atomic A/B dual-generation recovery)
   ├─ presentation/  App, BilingualStore, Message pagination, Experience (5-plane 3D, Pure/Book UI), InputRouter
   └─ platform/3ds/  Renderer3DS (parchment map/journal + 3D), AudioMixer (Opus/ADPCM refill thread), Font3DS, TexCache3DS
```

## Build and Verify

The public source build target is a Homebrew Launcher **3DSX** (`dist/ruina-3ds.3dsx`). Original Japanese v1.21 game data, RPG Maker 2000 RTP, GM SoundFont, and fonts are **user-supplied inputs** excluded from this repository. See the full [Build Guide](docs/BUILD.md) for exact directory paths and prerequisites (Windows, Python 3.11+, CMake, Ninja, C++17 compiler, Docker Desktop with `devkitpro/devkitarm` + `3ds-opus`, host `libopus` via `RUINA_OPUS`, FluidSynth, and Noto CJK fonts).

```powershell
$env:PYTHONUTF8 = '1'
python -m pip install Pillow fonttools numpy
python -B -X utf8 tools/prepare.py
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DRUINA_LONG_TESTS=ON
cmake --build build -j3
ctest --test-dir build -R 'presentation|battle|story_.*_natural|save' -j3 --output-on-failure
```

Then bake handheld assets (including compact Opus audio) and cross-compile the 3DSX:

```powershell
python -B -X utf8 tools/bake_font_bin.py
python -B -X utf8 tools/bake_textures.py
python -B -X utf8 tools/bake_audio.py
python -B -X utf8 tools/compact_music.py
pwsh -NoProfile -File tools/bake_battle_paper.ps1
python -B -X utf8 tools/stage_romfs.py
docker run --rm -v "${PWD}:/repo" -w /repo devkitpro/devkitarm bash scripts/docker_build_3ds.sh
```

| Check | Command | What It Verifies |
| --- | --- | --- |
| **Core & Routes** | `ctest --test-dir build -R 'presentation\|battle\|story_.*_natural\|save' -j3 --output-on-failure` | Presentation, bilingual switching, battle rules, atomic saves, and all 4 natural True Ending routes |
| **Full 26-Test Suite** | `ctest --test-dir build -j3 --output-on-failure` | All 26 v2.0 CTest suites (after audio bake), including 9 story routes, display/audio lifecycle, playback clock, and Gate 2 stress (`build/gate2_runtime.json`) |
| **Route Trace Audit** | `python -X utf8 tools/audit_r29_routes.py work/traces` | Verifies zero wildcards, single clear-save reload, and True Ending flags across all 4 origins |
| **Stereo HOME Check** | `python -B tests/test_home_stereo.py` | Verifies stereo HOME chime write and channel readback integrity |

## Release File

[Download v2.0 CIA](https://github.com/starrimly/ruina-3ds-port/releases/download/v2.0/ruina-3ds-v2.0.cia) · [SHA256SUMS.txt](SHA256SUMS.txt) · [v2.0 Release Notes](docs/RELEASE_v2.0.md)

```text
ruina-3ds-v2.0.cia · 151,151,552 B
SHA256: 27302c20aee3b83cc2e5b527e34ac176d54c4284575c18241e4acdda8279f0d0
```

Verify with `Get-FileHash .\ruina-3ds-v2.0.cia -Algorithm SHA256` against [SHA256SUMS.txt](SHA256SUMS.txt) before installing to `/cias/` on a homebrew-enabled console. To report a bug, please include console model, version, origin, location, party, and minimal reproduction steps (wrap plot details in spoiler tags).

## Copyright, Disclaimer & Takedown

- **Non-Commercial Fan Project**: This is an independent, non-commercial fan preservation and porting project created out of admiration for *Ruina 廃都の物語*. It has no affiliation with, endorsement from, or sponsorship by **枯草章吉**, Gotcha Gotcha Games / RPG Maker, Freem!, or Nintendo.
- **Support & Respect Original Credits**: Please obtain the original game from its official [Freem! release page](https://www.freem.ne.jp/win/game/2037) and retain the original Japanese v1.21 readme (including its `使用素材` credits section) alongside your personal copy.
- **Strict Asset Separation**: This Git repository distributes **only** original C++17 engine code, offline build/test tools, and a hash-keyed community Simplified Chinese translation catalog (`translations/zh-CN.json`, which stores only SHA-256 hashes of the Japanese lines rather than the original script). No original game files, RTP assets, artwork, music, SoundFonts, or font binaries are hosted in the source tree.
- **No Commercial Use or Asset Extraction**: Commercial use, paid distribution, or extracting original artwork, music, or RTP assets from any release build for unrelated use is strictly prohibited.
- **Rights Holder Removal Notice (Takedown / 侵删)**: All original story, characters, illustrations, music, sound effects, and third-party materials remain the exclusive property of their respective copyright holders. If you are a copyright owner or authorized representative and wish to request attribution correction or removal of any file, translation, screenshot, or release artifact, please open an issue on [GitHub Issues](https://github.com/starrimly/ruina-3ds-port/issues) or contact the maintainer via [GitHub Profile](https://github.com/starrimly) stating the work title and affected file or release tag. **Upon verification, the affected content will be removed or corrected immediately with top priority.** Please do not attach private personal documents in public issues.

## Credits & License

- **Original Game**: Created by **枯草章吉**, along with every artist, composer, and material author credited in *Ruina 廃都の物語*.
- **Community & Assistance**: Thanks to the Chinese *Ruina* community whose terminology notes, guides, and discussions kept the work alive, and special thanks to **Gemini Neon** and **6.3 Astra** for their help with the port.
- **License**: Original engine and build tooling code are released under the [MIT License](LICENSE) (**code only**). Music decoding uses `libopus` ([libopus-COPYING.txt](libopus-COPYING.txt)). All original game content, RPG Maker 2000 RTP, artwork, music, fonts, and third-party materials belong to their respective owners. See [THIRD_PARTY.md](THIRD_PARTY.md) for full credits, toolchain licenses, and rights-holder contact details.
