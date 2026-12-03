# OpenTESArena — Arena Gameplay Port (`arena-port`)

[![GitHub release](https://img.shields.io/github/v/release/gandreymaster/OpenTESArena?include_prereleases)](https://github.com/gandreymaster/OpenTESArena/releases)
[![MIT License](https://img.shields.io/badge/license-MIT-green)](LICENSE.txt)
[![Upstream](https://img.shields.io/badge/upstream-afritz1%2FOpenTESArena-blue)](https://github.com/afritz1/OpenTESArena)

> **About this fork:** This is an unofficial gameplay-focused fork of [**OpenTESArena**](https://github.com/afritz1/OpenTESArena) by Aaron Fritz (`afritz1`) and The OpenTESArena Developers.
>
> Upstream OpenTESArena provides a remarkable modern C++20 engine, renderer, audio system, physics, and asset loader for the 1994 DOS classic [*The Elder Scrolls: Arena*](https://en.wikipedia.org/wiki/The_Elder_Scrolls:_Arena), while many core RPG gameplay systems (the main quest, side quests, artifacts, spellcasting/spellmaker, equipment materials/durability, and saving/loading) remain works in progress.
>
> **The goal of this `arena-port` fork** is to make *The Elder Scrolls: Arena* **playable from start to finish** inside OpenTESArena today — faithfully replicating original `ACD.EXE` (CD version 1.07) gameplay mechanics on top of OpenTESArena's native C++ types, plus practical quality-of-life improvements. **No original Bethesda game assets or executables are distributed** — you must supply your own copy of *The Elder Scrolls: Arena* (available for free on Steam and GOG).

<br/>

![Preview](Preview.PNG)
<br/>

## What's Implemented in This Fork

Everything below is implemented and playable end-to-end on top of upstream OpenTESArena:

### Quests & Story
- **Complete Main Quest (Staff of Chaos):** All 8 staff pieces, Ria Silmane's dreams/visions, city contacts (palaces, Mages Guilds, temples), parchment and staff-piece dungeons, `*ITEM 13` quest objects, the Imperial Palace (`IMPPAL.MIF`) audience with Jagar Tharn (`MORPH.FLC`, `JAGAR.FLC`), the Stone of Fire finale, and the full ending cinematic sequence.
- **Artifact Quests & Artifacts:** Full rumor → tavern informant → `ARTFACT1`/`ARTFACT2` haggling → map dungeon → artifact chest chain. Artifacts are real equippable/usable inventory items with ebony recoloring, stat/combat bonuses, condition tracking, and castable/daily powers (Skeleton Key, Oghma Infinium, Ring of Khajiit, etc.).
- **Side Quests, Riddles & Ambushes:** City errands and province quests (fetch, rescue prisoner, guard/slay) with dormant quest monsters, surrendering human targets, quest deadlines, job rumors from citizens/bartenders, logbook tracking, timed quest ambushes, and interactive dungeon riddles (`^` triggers).

### Magic & Spellmaking
- **Full Spellcasting System:** Standard spellbook (`C`) and on-use items/potions/artifacts (`U`), projectile/touch/self/target/area spells, vertical + horizontal aimed spellcasting, and enemy spellcasters.
- **Spellmaker:** Create custom spells (up to 3 effects) at the Mages Guild, rename or delete spells from the spellbook, and persist custom/renamed spells across saves.
- **World & Status Effects:** Passwall, Create Wall, Create Floor, Destroy Floor, Levitation, Invisibility, Sanctuary, Shield / Force Wall (absorbs both magic and melee damage), Silence, Paralysis, Spell Resist / Absorb / Reflect, Detect Magic, Cure Disease / Poison / Curse, and Restore Attribute / Fatigue.

### Combat, RPG Systems & Economy
- **Classic 1.07 Combat Formulas:** Original `ACD.EXE` 1.07-aligned hit chance, Agility/Strength/Luck scaling, per-body-part armor class, ranged bow combat, fist damage tiers, critical hits, elemental resistances, and creature aura/disease ticks.
- **Equipment Materials & Durability:** Full material progression (Iron through Ebony/Mithril/Adamantium), creature weapon-material immunities, silver double damage vs. undead, item wear and breakage, and blacksmith repair queues (up to 5 active repair orders).
- **Shops, Haggling, Temples & Thieving:** Dynamic normal and magical shop/guild inventories (persisted per shop across visits and saves), full classic haggling, selling damaged/magical gear back to stores, temple healing, curing (disease, poison, curse), and blessings, Knight daily auto-repair, lockpicking, pickpocketing, shop/guild theft, and city guard response.

### Save / Load System (`SaveVersion 7`)
- **10 Save Slots (`OTESA_SAVE.00`–`09` + `NAMES.DAT`):** Full save/load from the Pause Menu and Main Menu, with overwrite confirmation, atomic temp-file writes (crash-safe), strict binary validation on load, and backwards compatibility with earlier fork save versions (v1–v6).
- **Full World & Floor Persistence:** Saves player stats, inventory, custom enchanted items, spells, repair jobs, quests, shop inventories, world map discoveries, failed lockpicks, and per-location/per-floor states (fog of war, automap notes, unlocked doors/chests, solved riddles, taken keys/quest items, cleared/created walls & floors, and looted chests/killed level enemies).

### Quality-of-Life & Engine Fixes
- **Auto Step-Up onto Raised Platforms/Niches:** Walk smoothly onto low dungeon niches and raised ledges without needing to jump every time.
- **Windows Built-in MIDI Music:** `.XMI` music plays out of the box on Windows via the system MIDI synth, and automatically switches to WildMIDI if `eawpats` is installed.
- **Audio & Renderer Fixes:** Audio anti-spam limiting (prevents rapid door/mob sound loops), accurate creature miss sounds, unshadowed water rendering, stable swinging-door hinge direction, and a clear startup dialog if `ARENA` game files are missing.

---

## Controls

| Action | Modern Mode | Classic Mode |
| --- | --- | --- |
| Move | `W` / `A` / `S` / `D` | `W` / `S`, hold `LCtrl` + `A` / `D` |
| Turn | Mouse look | `A` / `D` |
| Jump | `Space` | `Space` / `J` |
| Activate / Interact | `E` | Left Mouse Button |
| Draw / Sheathe Weapon | `F` | `F` |
| Attack | Right Mouse Button | Hold Right Mouse Button + drag mouse |
| Inspect | Left Mouse Button | Right Mouse Button |
| Cast Spell | `C` | `C` |
| Use Item / Potion / Artifact | `U` | `U` |
| Character Sheet & Inventory | `Tab` / `I` / `F1` | `Tab` / `I` / `F1` |
| Character Status | `V` | `V` |
| World Map / Local Automap | `M` / `N` | `M` / `N` |
| Logbook | `L` | `L` |
| Thieving (Lockpick / Steal) | `P` | `P` |
| Camp / Rest | `R` | `R` |
| Pause Menu (Save / Load / Options) | `Esc` | `Esc` |
| Player Position / Debug Overlay | `F2` / `F4` | `F2` / `F4` |
| Screenshot | `PrintScreen` | `PrintScreen` |

---

## Playing OpenTESArena (`arena-port`)

### Windows (Recommended — Portable Build)

No compiler, administrator privileges, or Visual C++ Redistributable installation required.

1. **Get *The Elder Scrolls: Arena* (free):**
   - [Steam](https://store.steampowered.com/app/1812290/The_Elder_Scrolls_Arena/)
   - [GOG](https://www.gog.com/en/game/the_elder_scrolls_arena)
   - [Bethesda Direct Archive (`Arena106Setup.zip`)](https://cdnstatic.bethsoft.com/elderscrolls.com/assets/files/tes/extras/Arena106Setup.zip)
2. **Download the latest Windows portable release:**
   - Go to [**Releases**](https://github.com/gandreymaster/OpenTESArena/releases) and download `OpenTESArena-<version>-Windows-x64.zip`.
   - Extract it anywhere (e.g. `C:\Games\OpenTESArena`).
3. **Provide Arena's game files:**
   - If *The Elder Scrolls: Arena* is already installed via Steam or GOG, the engine detects it automatically.
   - Otherwise, copy the contents of your `ARENA` folder (`ACD.EXE` / `A.EXE`, `GLOBAL.BSA`, etc.) into `data\ARENA\`.
4. **Run `otesa.exe`!**

<details>
<summary>Русская инструкция (Быстрый старт на Windows)</summary>

1. Скачайте бесплатную *The Elder Scrolls: Arena* в [Steam](https://store.steampowered.com/app/1812290/The_Elder_Scrolls_Arena/) или [GOG](https://www.gog.com/en/game/the_elder_scrolls_arena).
2. Скачайте последний архив `OpenTESArena-<version>-Windows-x64.zip` со страницы [Releases](https://github.com/gandreymaster/OpenTESArena/releases) и распакуйте в любую папку (например, `C:\Games\OpenTESArena`).
3. Если Arena уже установлена через Steam/GOG — движок найдёт её сам. Иначе скопируйте содержимое папки `ARENA` (`ACD.EXE` / `A.EXE`, `GLOBAL.BSA` и др.) в папку `data\ARENA\`.
4. Запустите `otesa.exe`. Сохранения (10 слотов) хранятся в `data\ArenaSaves\`, настройки — в `options\`.

</details>

<details>
<summary>Optional: Better MIDI Music (eawpats / SoundFonts)</summary>

On Windows, music works out of the box via the built-in MIDI synthesizer. For richer Gravis Ultrasound / SoundFont audio:
1. Download [eawpats](https://github.com/afritz1/OpenTESArena/releases/download/opentesarena-0.1.0/eawpats.zip).
2. Extract the `eawpats` folder into `data\eawpats\` (so `data\eawpats\gravis.cfg` or `timidity.cfg` exists).
3. You can also configure custom SoundFonts / `MidiConfig` in `options/options-default.txt`.

</details>

<details>
<summary>Linux / macOS</summary>

Pre-built binaries are currently published for Windows x64. On Linux and macOS, you can build this branch (`arena-port`) from source using the build instructions below and your own *The Elder Scrolls: Arena* data files.

Required packages on Debian/Ubuntu:
```bash
sudo apt-get install git g++ cmake libsdl2-dev libopenal-dev libvulkan-dev libwildmidi-dev
```

</details>

### Options & Save Locations
- **Portable Windows release:** settings live in `options/` (`options-changes.txt`), saves live in `data/ArenaSaves/`.
- **Standard installs:** user config is written to:
  - Windows: `%APPDATA%\OpenTESArena\options\`
  - Linux: `~/.config/OpenTESArena/options/`
  - macOS: `~/Library/Preferences/OpenTESArena/options/`

---

## Building from Source

### Dependencies
- [Git](https://git-scm.com/downloads)
- [CMake](https://cmake.org/download/)
- C++20 compiler (MSVC 2022+, GCC, or Clang)
- [SDL 2.0.12+](https://github.com/libsdl-org/SDL/releases)
- [OpenAL Soft 1.19.1+](https://openal-soft.org/#download)
- [Vulkan SDK](https://vulkan.lunarg.com/) (optional, for Vulkan renderer)
- [WildMIDI 0.5.0+](https://github.com/Mindwerks/wildmidi/releases) (optional on Windows; recommended on Linux/macOS for music)

### Clone & Build

```bash
git clone -b arena-port https://github.com/gandreymaster/OpenTESArena.git
cd OpenTESArena
mkdir build
cd build
cmake -DCMAKE_BUILD_TYPE=ReleaseGenericNoLTO ..
cmake --build . --config ReleaseGenericNoLTO --parallel
```

Supported `CMAKE_BUILD_TYPE` configurations:
- `Debug`
- `ReleaseGenericNoLTO` — fast builds for development/testing
- `ReleaseGeneric` — optimized portable release build
- `ReleaseNativeNoLTO` / `ReleaseNative` — optimized for your exact CPU (`-march=native`)

**Note on Jolt Physics CPU flags:** If you run into illegal instruction errors on older CPUs, pass:
```bash
-DUSE_SSE4_1=OFF -DUSE_SSE4_2=OFF -DUSE_AVX=OFF -DUSE_AVX2=OFF -DUSE_AVX512=OFF -DUSE_LZCNT=OFF -DUSE_TZCNT=OFF -DUSE_F16C=OFF -DUSE_FMADD=OFF
```

Windows setup guides:
- [Automated install & build with Visual Studio/CMake/Git/vcpkg](windows/setup_OpenTESArena.bat)
- [Building with Visual Studio (Windows)](docs/setup_windows.md)
- [Building with MSYS2 (Windows)](docs/setup_windows_msys2.md)

---

## Credits, Transparency & License

- **Upstream Engine:** Built on [**OpenTESArena**](https://github.com/afritz1/OpenTESArena) by Aaron Fritz (`afritz1`) and all [OpenTESArena Contributors](AUTHORS.md). Huge thanks to the upstream project for creating the engine foundation and documentation ([OpenTESArena Wiki](https://github.com/afritz1/OpenTESArena/wiki)).
- **Original Behavior Reference:** Original `ACD.EXE` 1.07 mechanics were cross-checked against reverse-engineering documentation and differential research (including `tes-arena-rs`), then re-implemented cleanly using OpenTESArena's own C++ codebase.
- **Development Note:** This fork was developed iteratively through AI-assisted C++ porting paired with extensive manual playtesting, bug hunting, and code audits. Feedback, bug reports, and pull requests are welcome!
- **Legal:** This is an unofficial fan project, not affiliated with or endorsed by Bethesda Softworks or ZeniMax Media. *The Elder Scrolls: Arena* and its assets are copyright Bethesda Softworks. No game assets are included in this repository or in any releases.
- **License:** [MIT License](LICENSE.txt).

## Resources
- [Upstream OpenTESArena Repository](https://github.com/afritz1/OpenTESArena) & [Wiki](https://github.com/afritz1/OpenTESArena/wiki)
- [Unofficial Elder Scrolls Pages (UESP) — Arena](https://en.uesp.net/wiki/Arena:Arena)
- [*The Elder Scrolls: Arena* Manual](https://en.uesp.net/wiki/Arena:Files#Official_Patches_and_Utilities)
