# GiltUI

An interface overhaul for *Vampire: The Masquerade – Bloodlines*. GiltUI replaces the game's HUD, menus and
dialogue box with a new gothic look in gold, dark glass and blood, drawn sharply at any resolution. It is a
native plugin for the [Bloodlines Script Extender (BLSE)](https://github.com/bbnng/bloodlines-script-extender).

## What it changes

- **HUD:** glass vials for health and blood, the weapon in hand with its ammunition, the selected Discipline,
  a stealth eye at the crosshair, quest and item notices. It can hide itself while nothing happens.
- **Inventory, character sheet, journal and upgrades** in one set of menus, with sortable lists, search, item
  descriptions and a 3D preview.
- **Shops and containers:** a full buy and sell screen, and a small quick loot list at the crosshair.
- **Dialogue:** a new conversation box. Replies can be clicked, and Discipline and skill replies have a style of
  their own.
- **Character creation**, the **main menu**, the **Esc menu** and the **loading screens**.
- **Mod Configuration Menu (MCM):** settings of GiltUI and of your other mods, in the game.
- **Layout editor:** move and scale the parts of the interface, and save the result as a preset.
- **Small comforts:** dropped items land in front of you instead of shooting up into the air, and dropped
  stackable items stay on the ground until you pick them up.

Almost every part can be switched off on its own in the MCM. Two parts are off until you switch them on:

- **Head bob:** in first person, the view and hands move with every step.
- **Stained-glass character sheet** (Experimental): an early prototype, not recommended for normal play yet.

## Requirements

- *Vampire: The Masquerade – Bloodlines* with the **Unofficial Patch**.
- [BLSE](https://github.com/bbnng/bloodlines-script-extender) **0.8** or newer. Head bob and the stained-glass character
  sheet need **0.8.1**.

Works in single player and with Memory Limit Expansion's split mode. If Advanced Character Creation is
installed, its editor becomes a step of character creation.

## Installing

Download the zip from the [releases page](https://github.com/bbnng/gilt-ui/releases) and extract it into your game folder
(the one with `Vampire.exe`).

To remove it, delete `Bin\loader\blse\mods\giltui`. Your saves keep working without it.

## Settings

Open the Esc menu and choose Mod Configuration. The settings are kept in
`Bin\loader\blse\mods\giltui\giltui.ini`.

Console commands: `giltui_mcm` (the settings), `giltui_layout` (the layout editor), `giltui_toggle` (the HUD on or
off), `giltui_status` (what GiltUI sees; useful for a bug report, together with `Bin\loader\blse\blse.log`).

## Building

Needs Visual Studio with the C++ x86 tools.

```bat
build.cmd                  :: build giltui.dll and run the offline tests
build.cmd notest           :: build only
build.cmd "<game folder>"  :: build, test and install into that game folder
```

The plugin is written to `mod\giltui\blse\plugins\giltui.dll`, so `mod\giltui` is the finished mod folder. A few
tests can read the game's own data files: set `GILTUI_VTMB_UP_DIR` to your `Unofficial_Patch` folder for that.

| Path | What |
|---|---|
| `src/giltui.cpp` | The plugin: BLSE events, game hooks, settings |
| `src/ui_primitives.*`, `src/ui_kit.*` | Drawing on BLSE's HUD overlay |
| `src/hud_screen.*` | The HUD |
| `src/menu_suite.*`, `src/menu_data.*` | Inventory, character sheet, journal, upgrades |
| `src/rose_sheet.*` | The stained-glass character sheet |
| `src/barter_screen.*` | Shops, containers, quick loot |
| `src/dialog_box.*`, `src/creation.*`, `src/front_end.*`, `src/console_screen.*` | Dialogue, character creation, main menu and loading, console |
| `src/mcm.*`, `src/layout_*` | Mod Configuration Menu, layout editor |
| `include/blse_api.h` | BLSE's plugin header (from BLSE) |
| `mod/giltui/` | The mod folder as it is installed |
| `tests/` | Offline tests |
| `tools/package_release.py` | Makes the release zip (used by the GitHub workflow) |

## AI disclosure

Much of GiltUI's code was written with the help of AI, and most of its icons (such as the wax seals and the
menu icons) are AI-generated.

## Credits

- Fonts: Cinzel, Cinzel Decorative, Cormorant Garamond, Grenze Gotisch, Lacquer, Playball and Syne Tactile, under
  the SIL Open Font License (the license texts are in `mod/giltui/fonts`). The GiltUI fonts are modified versions
  of them.
- The emblems of the abilities in the stained-glass character sheet are by **Lorc** and **Delapouite** from
  [game-icons.net](https://game-icons.net), under [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/),
  recoloured and set in glass. The full list is in `mod/giltui/materials/giltui/sheet/credits.txt`.
- The pictures behind the main menu and the loading screens are artwork from *Vampire: The Masquerade – Coteries of New
  York* and *Shadows of New York*. The item pictures and the clan symbols come from Bloodlines itself. They belong to
  their respective owners.
- SkyUI for Skyrim, whose menus were the model for GiltUI's.
- The Unofficial Patch team, and Troika Games for the game. GiltUI is a fan project and is not affiliated with
  Troika, Activision or Paradox Interactive.

## License

GPL-3.0-only, with an attribution term; see [LICENSE](LICENSE) and [NOTICE](NOTICE).

Not covered by it:
- **BLSE plugin header** (`include/blse_api.h`): MIT License ([include/BLSE-LICENSE.txt](include/BLSE-LICENSE.txt))
- **Fonts** (`mod/giltui/fonts/`): SIL Open Font License 1.1
- **Ability emblems** (`mod/giltui/materials/giltui/sheet/`): based on icons under CC BY 3.0 (see Credits)
- **Pictures from the games** (see Credits)
