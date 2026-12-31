# Mewgenics Paged Storage

Organize items across numbered pages at home and use the same layout when choosing gear for an adventure.

**Windows · Steam · Mewgenics 1.2.21765 (build 27561992)**

[Download v0.2.19 for Steam](https://github.com/SeaHeart-lov3/Mewgenics-PagedStorage/releases/download/v0.2.19/PagedStorage-0.2.19-Steam.zip) · [English and Chinese instructions](package/README.txt)

## Install

1. Back up your saves. Exit the game and quit Steam from the system tray.
2. Extract the entire ZIP and run `Install.bat`. The installer locates the game, checks the executable, installs Mewjector and the mod, and adds its asset path to the game's Steam launch options.
3. Restart Steam and launch Mewgenics normally.

To remove the mod, quit the game and Steam and run `Uninstall.bat`. Saves and page layouts are preserved. The installer prompts and status messages are in Chinese.

## Upgrade

Exit the game and Steam. Run the new `Install.bat` directly. It backs up all page layouts and the files being replaced under `.PagedStorage-backups` in the game directory. Your existing page files and Steam launch options stay in place.

## Recover a layout

Version 0.2.19 fixes installation and removal when the game ID appears in other Steam configuration sections. Version 0.2.18 fixes grid alignment when switching storage views. Version 0.2.17 fixed a bug where opening the game's Quest Items view at home could replace your categories. Upgrade before switching views again. If you already reorganized your items, keep your layout by skipping recovery.

1. Close the game. Run Restore.bat from the extracted v0.2.19 folder.
2. Select the correct slot and backup date. Press Enter to cancel. Your current layout is backed up before recovery.
3. Open the ordinary home storage in that save. The mod matches items in your current inventory to the selected layout. Consumed items are skipped. Unmatched items go on a new last page. Identical copies may exchange positions.

Recovery only changes the layout, never the game save. It cannot restore lost game items or reconstruct categories without a backup. The mod keeps ten previous layouts per slot plus separate upgrade and pre-recovery backups.

## Using the mod

Click the two-rectangle button beside the four original sort buttons. Click a numbered tab to switch pages. At home, drag an item onto another to swap them, or drop it onto a tab to move it. Filling the last empty page creates another one. Pages share the game's storage limit.

Before an adventure, click gear to equip it. Unequipped items return to their slots. This view leaves your home layout unchanged. The star tab stays above the scrolling page numbers, even when there are no quest items. Use an original sort mode to interact with them.

## Build from source

Use Windows, PowerShell 7, Zig 0.15.2 on PATH, and the Python 3.11 launcher with NumPy and opencv-python installed. Run these commands from the repository root.

```powershell
./build.ps1
./package/build-package.ps1 -Loader 'C:\path\to\Mewjector\version.dll'
```

The first command builds the UI, runs the native tests and produces the development DLL. The second builds the Steam DLL and creates a ZIP in `dist/`. Supply the Mewjector 3.5 DLL from the release ZIP under `data/files/`. The packaging script checks its SHA-256 hash. The optional `package/test-package.ps1` tests the installer in an isolated directory using a local Steam copy of the supported game.

## Credits

Based on [Improved Inventory by anitosq](https://github.com/anitosq/mewgenics-mods/tree/main/mods/improved-inventory). The Windows release includes Mewjector. See [third-party notices](licenses/).
