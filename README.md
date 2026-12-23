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
- [BLSE](https://github.com/bbnng/bloodlines-script-extender) **0.8** or newer, **0.8.3** recommended: with an older one,
  costs, limits and the blood pool of other mods are not shown and the crosshair stays on in third person. Before 0.8.2, the
  main menu's buttons do nothing as soon as another mod gives them sounds. Head bob and the stained-glass character sheet
  need **0.8.1**.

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

## Languages

GiltUI comes in **English, German, Russian, Chinese (simplified) and Turkish**. It follows the language of your game. To
choose one yourself, open the settings and look for Text Language on the first page.

Only GiltUI's own texts are in it: menus, messages, the short objectives of the quest banner and the item
descriptions. Dialogue, quest texts and names come from the game, in the language of your game.

### Changing or adding a translation

No text is built into the plugin. Each language is one file in `Bin\loader\blse\mods\giltui\vdata\giltui\languages`, and
you can open it with Notepad:

```
"Inventory"  "Inventar"
"Raise to %d: %d XP"  "Auf %d steigern: %d EP"
```

On the left is the English text, on the right what GiltUI shows. Change only the right side. `%d` stands for a number and
`%s` for a name; keep as many of them as there are on the left, in the same order. In the lists of objectives and items,
the left side is the name of the quest or item instead. Save the file as UTF-8 and restart the game.

- **To correct a translation** and keep your version when GiltUI is updated, put it into a mod folder of its own:
  `Bin\loader\blse\mods\my_translation\vdata\giltui\languages\german.txt`. If two mods have the same file, the one
  that loads last is used. You can share that folder as a mod.
- **To add a language**, copy `english.txt`, give it the name of the language (`french.txt`) and translate it. Write the
  language's own name at the top, under `Language`. It then appears in the settings. Letters of Western and Central
  Europe, Turkish, Cyrillic and simplified Chinese are in the fonts.

A text that is missing in the file is shown in English. Corrections are welcome as an issue or a pull request.

## For mod authors: your mod in the settings menu

The Mod Configuration Menu shows the settings of every mod that has an `.ini` file. That works without any preparation:
each section becomes a page, `0` and `1` become switches, numbers become sliders, and the comments become descriptions.
With a file called `mcm.json` you decide yourself how the page looks. It is a plain text file, and no programming is needed.

### Where the file goes

| Your mod | The file |
|---|---|
| A BLSE mod folder | `Bin\loader\blse\mods\<your mod>\mcm.json` |
| A single Python script `myscript.py` in `Bin\loader\blse\scripts` | `myscript.mcm.json` next to it |
| A `.vtm` mod with its own `mymod.ini` in `Bin\loader` | `mymod.mcm.json` next to it |

A single script has no `.ini` file of its own. Give each of its settings a `python_var` (see below): the menu remembers the
value and sets it again every time the game starts.

### An example

This makes one page with a heading, a switch, a slider, a list, a key and a button:

```json
{
  "name": "Night Runner",
  "version": "1.0",
  "author": "You",
  "description": "Run faster at night.",
  "ini": "night_runner.ini",
  "pages": [
    {
      "name": "General",
      "controls": [
        { "type": "header", "label": "Running" },
        {
          "type": "toggle", "section": "Main", "key": "enabled",
          "label": "Enable Night Runner", "default": "1",
          "description": "Shown at the bottom of the menu while the mouse is on this line."
        },
        {
          "type": "slider", "section": "Main", "key": "speed",
          "label": "Speed", "min": 1.0, "max": 3.0, "step": 0.1, "decimals": 1, "suffix": "x", "default": "1.5"
        },
        {
          "type": "choice", "section": "Main", "key": "mode",
          "label": "When", "choices": ["night", "always"], "labels": ["Only at night", "Always"], "default": "night"
        },
        { "type": "hotkey", "section": "Main", "key": "run_key", "label": "Run Key", "default": "SHIFT" },
        { "type": "action", "label": "Reload Settings", "button": "RELOAD", "command": "night_runner_reload" }
      ]
    }
  ]
}
```

The menu writes what the player chooses into the `.ini` file named at the top, and leaves its comments alone:

```ini
[Main]
enabled = 1
speed = 1.5
```

### The parts

At the top of the file:

| Name | Meaning |
|---|---|
| `name`, `version`, `author`, `description` | What the menu shows about your mod |
| `ini` | The settings file, in your mod folder. Left out, it is `<your mod>.ini`, or else the first `.ini` in the folder |
| `pages` | The pages of your mod, each with a `name` and its `controls` |
| `live` | `true` if your mod notices changes while the game runs. Otherwise the menu tells the player to restart |
| `reload_command` | A console command that is run after every change, for example one that makes your mod read its settings again |

For every control:

| Name | Meaning |
|---|---|
| `type` | `header` (a heading), `toggle` (on or off), `slider`, `choice` (a list), `hotkey` (a key) or `action` (a button) |
| `section`, `key` | Where the value stands in the `.ini` file: `[section]` and `key = value` |
| `label`, `description` | The name of the setting, and the explanation at the bottom of the menu |
| `default` | The value before anyone changes it, and the one the Defaults button brings back. Write it in quotes, also for numbers |
| `min`, `max`, `step`, `decimals`, `suffix` | For a slider: its range, how far one click goes, digits after the point, and a unit such as `"x"` |
| `choices`, `labels` | For a choice: the values for the `.ini` file, and the names the player reads, in the same order |
| `button` | For an action: the text on the button |
| `column` | `0` for the left half of the page, `1` for the right half. Left out, the menu decides |
| `live` | `false` for a single setting that needs a restart although the rest of the mod does not |

### Changes while the game runs

A changed value is always saved. These make it count at once; all are optional and belong to a control:

| Name | What happens after a change |
|---|---|
| `cvar` | The game's console variable of this name gets the value |
| `command` | This console command is run. `{value}` in it becomes the new value: `"my_speed {value}"` |
| `python_var` | A variable of your Python script gets the value: `"night_runner.SPEED"`, or `"G.My_Flag"` for one that is saved with the game |
| `python` | This line of Python is run. `{py_value}` becomes the value the way Python writes it |

A Python script in a mod folder can also react by itself. Define one of these functions in it:

```python
def on_mcm_change(key, value):   # called with each changed setting
    ...

def on_mcm_reload():             # called after a change if there is no on_mcm_change
    ...
```

A C++ plugin subscribes to BLSE's message `mcm.changed`. It contains the mod's folder name, the section, the key and the
value, one after the other with a zero byte between them.

If the menu does not show your page, check the file with any JSON checker: a missing comma is the usual reason.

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
| `src/lang.*` | Texts in other languages |
| `include/blse_api.h` | BLSE's plugin header (from BLSE) |
| `mod/giltui/` | The mod folder as it is installed |
| `tests/` | Offline tests |
| `tools/package_release.py` | Makes the release zip (used by the GitHub workflow) |

## AI disclosure

Much of GiltUI's code was written with the help of AI, and most of its icons (such as the wax seals and the
menu icons) are AI-generated.

## Credits

- Fonts: Cinzel, Cinzel Decorative, Cormorant Garamond, Cormorant SC, Grenze Gotisch, Lacquer, Noto Serif SC, Playball
  and Syne Tactile, under the SIL Open Font License (the license texts are in `mod/giltui/fonts`). The GiltUI fonts are modified versions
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
