# MaxPayn3DS

**MaxPayn3DS** is a fan-made native Max Payne port for **Old 3DS and New 3DS**, playable from the HOME Menu or the Homebrew Launcher. You need your own copy of the game: the Windows version (New 3DS only) or a supported Xbox version.

**0.4.7** fixes the decontamination chamber in Part III, Chapter 3. If the door stayed shut after the mines exploded, update and reload a save from before the shot. [Full changelog](CHANGELOG.md) · [Graphics roadmap](docs/graphics-roadmap.md)

[Download 0.4.7](https://github.com/regularfoot/MaxPayn3DS/archive/refs/tags/v0.4.7.zip) · [Build on Windows or macOS](#easy-build--windows-and-macos)

![MaxPayn3DS — a comic portrait of Max beside subway and shoot-dodge gameplay screenshots](docs/maxpayn3ds-poster.png)

This project is intended for personal use with data from your own copy of Max Payne for Windows or Xbox. Build locally from your installed Windows game folder or your original Xbox disc image. Keep the resulting game data and 3DSX for your own use.

## How it plays

The upper screen shows the third-person campaign, with optional stereoscopic 3D controlled by the console's slider. Move with the Circle Pad, slow down a firefight with Bullet Time, and press **L** while moving to shoot-dodge. The lower screen keeps health, ammunition, the Bullet Time meter, and your objective in view. Tap the weapon panel at the upper right to choose a weapon. The lower-left buttons control crouching and Bullet Time. The full-width objective strip supports two lines, and the enlarged health silhouette keeps its original proportions. Max's journal is available from the pause menu.

On **Old 3DS**, aim with the D-Pad or drag the stylus across the touch screen. Tap the Bullet Time meter to activate slow motion. On **New 3DS**, the C-Stick adds camera control and **ZL** toggles Bullet Time. The D-Pad and stylus also work on New 3DS.

On **New 3DS**, enable **Options → Controls → Swap Sticks** to move with the C-Stick and aim with the Circle Pad. You can switch during a pause. The choice is saved and only affects gameplay. Old 3DS keeps the standard layout even when using the same SD card.

On either model, select **Options → Presets → 5 Turok Style** to move with **X** (forward), **B** (back), **Y** (left) and **A** (right) while aiming with the **Circle Pad**. Press **L** to fire and **R** while moving to shoot-dodge. Use the D-Pad **Up** to interact or change scope zoom, **Right** to reload, **Left** to change weapons and **Down** to jump. Tap the Bullet Time meter to toggle slow motion. Switching back to another preset restores your previous Swap Sticks preference.

From the main menu, choose **New Game** to start the campaign or **Tutorial** to try the controls. The campaign supports autosaves and manual save slots. At the top of the pause menu, tap **Quicksave** or press **X** to write the quicksave slot. Tap **Quickload** or press **Y** to load it. You can also select either command with the D-Pad and **A**.

### Graphics and aiming

The game detects your console at launch. Each level loads the highest detail that fits the model's memory budget and the textures on your disc. The separate Graphics menu is gone. Older settings and `graphics.bin` can stay on your SD card.

| Model | Environment textures | Sky | Upper screen |
| --- | --- | --- | --- |
| Old 3DS | Up to 128 pixels | Up to 256 pixels | 400 × 240 per eye |
| New 3DS | Up to 512 pixels | Panoramas up to 2048 pixels wide | Adaptive 2× vertical supersampling in 2D, 400 × 240 per eye in stereo |

New 3DS lifts midtones in room lighting and adds depth to existing fog. Contact shadows follow the light direction, and gunshots briefly illuminate nearby characters. In 2D it renders at 400 × 480 and downscales to the screen. If GPU time rises, it switches to 400 × 240 until the load stays low. You can move the 3D slider at any time.

Both models reuse character vertices while the pose, equipment and lighting stay unchanged. Old 3DS can also use a larger animation cache when memory permits. The game can release that cache when textures or geometry need the space.

The shoulder camera turns with Max and smooths changes in height on stairs. During a death sequence the camera follows the falling character and checks for walls. Pausing eases into an orbit around Max. Resuming restores the original view and zoom.

Under **Options → Aim**, stick and touch aiming have separate horizontal and vertical sensitivity from **25% to 250%**, in steps of 5%. Gyroscope sensitivity remains independently adjustable on each axis from **25% to 200%**. **Options → Gyroscope → Dead Zone** adjusts drift suppression from **0 to 5 degrees/second**, in **0.5-degree** steps; the default is **1.5 degrees/second**. The dead zone is applied before sensitivity, so increasing sensitivity does not amplify motion below the threshold. If the camera drifts steadily with gyro aiming active, select **Calibrate Gyroscope**, place the console on a steady surface and leave it still until the check finishes (about three seconds). The saved calibration compensates sensor bias on all three axes; movement during the sample is rejected. Hold left or right to adjust repeatedly, use the touch-screen minus and plus buttons, or drag the slider. Existing sensitivity settings migrate when the updated configuration is first loaded.

### Touch menus and voice audio

The lower-screen menus use large touch tiles and a consistent **Back** button in the upper-right corner. Gameplay options and save slots show four compact rows per page. Loading progress, cutscene captions, notices, and journal text sit near the darker lower edge. Menu edges, hit areas, and lines use whole pixels on the native 320×240 display. Physical button navigation remains available.

Use the D-Pad or Circle Pad to move between tiles in their on-screen directions. Up/down continues through additional pages and skips unavailable entries. Left/right changes the value of a selected setting. Hold a direction to repeat, press **A** to activate, or **B** to return. The main menu starts on Continue when an autosave is available, otherwise New Game.

Text is antialiased at its final display size in both languages, including the closed weapon panel. The HUD uses a sharper health silhouette, larger chapter and painkiller labels, and left-aligned objectives centered vertically for either one or two lines. Reload and empty indicators keep the weapon icon in the same position and size.

Under **Options → Sound → Voice**, choose Russian or English when both audio sets were prepared from your own discs. Spoken lines and graphic-novel narration follow the selection; the interface, objectives, and original comic lettering keep the language of the base build. A line already playing finishes normally; subsequent sounds and the next comic page use the selected voice. Optional disc videos use an alternate version when supplied by the second disc. A single-language build keeps its original audio.

### Default campaign controls

| Action | Control |
| --- | --- |
| Move | Circle Pad |
| Aim and look | D-Pad, stylus drag, or C-Stick on New 3DS |
| Interact | A |
| Jump | B |
| Shoot-dodge | L while moving, with Bullet Time charge and a compatible weapon |
| Toggle Bullet Time | Touch-screen meter on Old 3DS or ZL on New 3DS |
| Fire | R, or ZR on New 3DS |
| Reload | X |
| Change weapon | Y or the touch-screen weapon picker |
| Crouch or stand | Touch-screen crouch button |
| Painkiller | SELECT |
| Pause | START |

### Graphic novel

Panels fade in with the narration using the timing from your Xbox copy. Press **A** or tap **Show Full Page** to reveal the rest without interrupting the audio. Once the full page is visible, **A** advances. **X** toggles zoom and the **D-Pad** pans while zoomed. **B** closes a single page or skips the sequence. The supported PAL disc defaults to a Russian interface. The supported English NTSC disc defaults to English.

## Easy build — Windows and macOS

The click-to-build scripts are in the **current repository ZIP**. They prepare a
private Python environment and conversion tools automatically, then build the
game for your SD card: a small `maxpayne.3dsx`, which is the program, and a folder
with the game data beside it, `pc` or `xbox`. Most updates replace only the small file.

1. [Download the current project ZIP](https://github.com/regularfoot/MaxPayn3DS/archive/refs/heads/main.zip) and **extract the entire folder**.
2. Put your copy of the game beside the launchers:
   - **Windows version (New 3DS only):** your installed `Max Payne` folder, with `maxpayne.exe` and the `x_*.ras` files. It is only read, never changed. A `maxpayne.exe` that a store has encrypted cannot be read. Only an English copy has been tried. If an Xbox image is there too, the folder is used.
   - **Xbox version (Old and New 3DS):** one uncompressed original Xbox image (**.iso**, **.xiso** or **.mdf**) beside the launchers. Any filename works. If several images are present, name just one `max_payne.iso`, `max_payne.xiso` or `max_payne.mdf` to select it. PlayStation images are not supported.
3. Double-click **`Install-Windows.bat`** on 64-bit Windows, or **`Install-macOS.command`** on macOS (Intel or Apple Silicon).
4. Wait for **Ready!** First launch downloads tools; the conversion can take a while. It needs an internet connection and at least 12 GiB free space. If interrupted, rerun the same launcher to resume completed conversion steps.
5. Copy the **`3ds` folder inside `installed`** to the **root of your SD card**. Keep your saves and settings. Launch through HBL or follow the HOME Menu instructions below.

The installer puts `maxpayne.3dsx`, `maxpayne.smdh`, the matching `MaxPayn3DS-Mini.cia` and the data folder in `3ds/maxpayne/`. HBL players can skip the CIA.

```
3ds/maxpayne/
  maxpayne.3dsx     the program
  pc/               Windows version: basic.dat, campaign/ and its saves
  xbox/             Xbox version: the same
```

To have both versions, run the installer once for each. The game then asks at the
start which one to play; with one folder it starts that one. Each version has its own
saves. Settings and unlocked modes are shared.

**From an earlier release:** a complete `maxpayne.3dsx` with the data inside still works.
You can also keep its data for the new program: copy that file to `3ds/maxpayne/xbox/basic.dat`.
At the first start the game copies your saves to the version they belong to. The
originals stay where they are.

The two [verified disc revisions](#build-and-install) keep their original defaults
(Russian for the tested PAL copy and English for NTSC-U). The installer also
recognizes other copies with compatible Xbox animation code and game archives.
For these copies the interface defaults to English unless the known Russian
archive is detected. You can [select the interface language manually](installer/README.md).

The image must contain an XDVDFS game partition with 2048-byte sectors.
If a revision is rejected, please report the exact error and the `default.xbe`
SHA-256 if shown. Keep the image and game files private.

The scripts keep tools and work files in `.installer/` beside the project. They
do not require administrator privileges or change system Python. Neither a
compiler nor the 3DS SDK needs to be installed by the player: audited precompiled
port code is included as a build input, without any game resources.

### HOME Menu

1. Keep the **`pc` or `xbox` folder**, or a complete 3DSX of an earlier release, in `/3ds/maxpayne/` on your SD card. Mini reads the game data directly from there.
2. On a 3DS with custom firmware, open **FBI → SD → 3ds → maxpayne** and install **MaxPayn3DS-Mini.cia**.
3. Return to the HOME Menu and launch MaxPayn3DS. Both launch methods share your saves and settings.

**Have a full 0.4.3–0.4.6 3DSX?** Keep it at the path above and update Mini to get the decontamination chamber fix when launching from the HOME Menu. Rebuild the 3DSX to update HBL, or to get the map fixes introduced in 0.4.6 if your 3DSX is older. Download [Mini EN](https://github.com/regularfoot/MaxPayn3DS/releases/download/v0.4.7/MaxPayn3DS-Mini-EN.cia) or [Mini RU](https://github.com/regularfoot/MaxPayn3DS/releases/download/v0.4.7/MaxPayn3DS-Mini-RU.cia) to your SD card and install it with FBI. Choose the **interface language** of your build, regardless of the selected voice track. Both use the same title ID, so install only one. Mini contains the engine and HOME Menu assets. It cannot run by itself. Launch from HOME Menu to use the updated engine. HBL uses the version in the 3DSX.

**Updating both launch methods** — Extract the latest release into a fresh folder and run the installer with your game. Copy the generated `3ds` folder over the old one, then reinstall Mini with FBI to update its engine. Keep your saves and settings in `3ds/maxpayne/`.

<a id="build-and-install"></a>

## Build and install from source

These steps are for the Xbox version. For the Windows version, use the installer above.

Install devkitARM, libctru, Citro3D, FFmpeg, liblz4, and Python 3.11 or newer with Pillow, NumPy, and Unicorn. Add the source directories of [dade](https://github.com/Tatsh/dade/tree/8fcd00aa194cfdbc1cee27fdf94c29502b012290) and [max_payne_sdk](https://github.com/m0nstr0/max_payne_ldb_importer/tree/708a64a3ff81c7ed645549ffcf3f451b91c5ba3d) to `PYTHONPATH`. Set `DEVKITPRO` to your SDK directory. On systems without a supported system font, set `MP_UI_FONT` to a TrueType font with Latin and Cyrillic glyphs.

The following two revisions have been tested directly. The extractor preserves the disc's original layout. The conversion tools find the RAS archives in the disc root or its `english/` directory. The animation packer reads the transition rules from the disc's `default.xbe` with Unicorn during asset preparation.

| Disc revision | `default.xbe` SHA-256 |
| --- | --- |
| Xbox PAL | `212c47d25f96b68996d085abf93cb43464b8cf34f156081b4919866a2be74102` |
| Xbox NTSC-U | `3e95f75a29bfd37b2d17d2ee8490fa2c4c516faf8b37a6b7ef5860fa83375b90` |

```sh
python3 scripts/extract_xiso.py /path/to/your-xbox-disc.iso game
python3 scripts/pack_native.py game build/native-assets
make campaign-assets
make native-full
make test
```

The extractor also accepts an MDF containing an XDVDFS image, using the same command. An already extracted disc can be placed in `game/` directly. Disc videos are included when the source contains the corresponding Bink files.

Use a separate checkout for each disc to keep the generated files separate. To choose the interface language explicitly, export `MP_LANG=en` or `MP_LANG=ru` before packing the assets and running Make. Objective text, narration, and comic pages use the data from your disc.

The campaign build writes `dist/native-full/3ds/maxpayne/maxpayne.3dsx`. Copy it to `3ds/maxpayne/maxpayne.3dsx` on your SD card and run it through the Homebrew Launcher. The game writes saves and settings beside the executable. Set `GAME_DISC` if you extracted the game to a different directory, and `ASSET_PYTHON` if your converters use a separate Python environment. The full 3DSX embeds your locally prepared game data.

For a manual upgrade from a version before 0.4.0, regenerate both the native assets and the campaign data in a fresh checkout using the commands above. If you use two voice languages, repeat the optional conversion below before the final build.

### Optional second voice language

To build a Russian interface and Russian comic pages with selectable English voices, first extract your Russian disc into `game/` and your English disc into a separate directory. Prepare the native assets from the base disc, then run:

```sh
export MP_LANG=ru
python3 scripts/pack_native.py game build/native-assets
make campaign-assets VOICE_DISC=/path/to/your-english-disc VOICE_LANGUAGE=en
make native-full
```

If your disc has English objective strings but you use a Russian interface, an optional private translation can be supplied with `MP_OBJECTIVE_TRANSLATION=/path/to/your-objectives.tsv` during `campaign-assets`. Use UTF-8 lines containing a disc string key, a tab, and the translated text. The packer validates keys against your disc; translation tables are not included here.

The second source must also be your own extracted Xbox copy. The voice packer converts its sound definitions and comic narration locally, adds language-marked audio variants, and deduplicates identical PCM data. No voice recordings, game tables, comics, or converted game data are supplied by this repository. For an English base with optional Russian speech, use `MP_LANG=en` and `VOICE_LANGUAGE=ru` with your Russian disc as `VOICE_DISC`. Re-run asset preparation when adding or changing a second voice source.

## Testing status

For 0.4.0, automated playthroughs on a computer reached the credits through all 67 campaign maps. These runs simulate game input and skip video and graphic novel playback. Separate checks cover map openings, save loading, movement, projectile physics and NPC escorts. Azahar runs cover Old and New 3DS rendering, stereo and the moving crane. Both nightmare sequences were checked in Azahar on Old 3DS and in stereo on New 3DS. A full playthrough of 0.4.0 on a physical console is still pending.

For 0.3.2, automated checks covered the graphics loader across all 69 maps, including reduced texture limits and low-memory fallback. Azahar checks covered all three presets and switching between 2D and stereo. Frame rates for the new presets on physical New 3DS hardware have not been measured.

For 0.3.1, automated tests covered 67 campaign transitions, all 69 map openings, 1,622 room portals and 15,306 animation endpoint cases. Save recovery tests simulated a damaged copy and a failed SD write in all 13 campaign slots. Both menu languages passed button and touch checks. Azahar replays covered the train chase, the manor, the ending, the Part II prologue, explosion camera movement and checkpoint recovery with the save thread disabled. This release still needs a complete playthrough on hardware.

For 0.3.0, the tester confirmed the bunker scientist reaches his destination on a physical 3DS. Azahar checks covered the training encounters, the manor cameras, the 90-degree camera roll in the Part II prologue and the M79 explosion. Host checks covered 67 campaign transitions and all 69 map openings. Physical-console checks for the new camera effects and rooftop footing are pending.

Script-transition tests use simplified movement and can reach a level exit before a companion arrives. They do not prove that every NPC route is traversable. `python3 tests/test_campaign_escorts.py /path/to/campaign` separately checks the subway cop, Mickey's laundromat route and the storage scientist against the original map collision at 20 and 60 Hz. It waits for their script outcomes without sweeping unrelated triggers. Combat, rendered animation and native locomotion still require emulator and console checks.

For 0.2.9, the tester confirmed the near-wall camera fix, immediate container contents, improved nightmare footing and the previously blocked exit after the fire valve on a physical 3DS. Azahar checks covered the exit from the console save on both Old and New profiles, near-wall views and the softened blood edges. Native checks cover three original floor-level exits, 67 campaign transitions, all 69 level openings and 15,306 animation-endpoint cases. The blood-edge appearance still needs physical-console confirmation; script checks do not establish the visual correctness of every cutscene. See the [changelog](CHANGELOG.md) for details.

For 0.2.8, automated checks cover all 67 campaign transitions, both nightmare trails and all 47 converted character bodies. Targeted Azahar replays also check frame timing and save restoration. Performance on a physical Old or New 3DS can differ. See the [changelog](CHANGELOG.md) for the scope of testing.

The Windows and macOS launchers were introduced after 0.2.7. [Earlier Windows/macOS checks](https://github.com/regularfoot/MaxPayn3DS/actions/runs/46630638238) covered tool setup and the builder. An NTSC conversion on macOS reproduced all 1,561 resources of the English 0.2.7 build.

For 0.2.7, the tester confirmed that the previously blocked Part II prologue scene completes on a physical 3DS. An Old 3DS profile in Azahar replayed the scene from a copy of the console save before the door through the next chapter’s opening and return of control; a save already stuck in the scene also progressed. Targeted native replays covered the train chase and both final rooftop cinematics. Automatic checks covered 15,306 forward/reverse animation-endpoint cases across all 69 maps, every level opening, the original event tables, and all 67 campaign transitions. Of 141 cinematic start points, 129 completed in isolation, eight more completed in their level openings, and three required native emulator context. One unreferenced original camera chain was left unchanged. These checks verify script progression and completion, not the visual correctness of every cutscene. Packaging now runs the endpoint and level-opening regressions automatically.

For 0.2.6, targeted Azahar checks on the Old 3DS profile covered Max and Vinnie landing on the Chapter 7 roof, the window-entry floor sensor, all four first-page manual save slots, a failed background checkpoint followed by a successful retry, and both washing-machine sound emitters. Standing and crouched contact checks also cover zero-thickness sensors; the campaign suite covers all 67 level transitions. Saving and loading are also confirmed working on a physical Old 3DS by the tester. The release retains detailed checkpoint/load logging for any further reports.

For 0.2.5, Azahar on the Old 3DS profile reproduced the wrong-chapter retry using a copy of console saves. The corrected build restored the exact position after death, followed a newly written background checkpoint, and loaded the same quicksave through Y and the Load Game menu. Save regression checks also cover legacy files, copied timestamps, failed writes, damaged banks and separate game modes. Physical-console verification is pending.

For 0.2.4, Azahar checks covered two stair flights on the Old 3DS profile, the broken-wall ramp on the New 3DS profile, and the train chase through both characters' landings and the return of player control. The latest stair and room-visibility changes are awaiting confirmation on a physical 3DS.

The release includes fixes for the reported transparency and flicker regressions: hardware-tested **Alpha Order**, corrected additive-particle fog blending, opaque explosion-square artifacts, shotgun mesh overlaps, and glass/splinter alpha masks. Campaign sky rendering retains its normal fog. Weapon smoke follows the authored muzzle sockets, including both Berettas.

The preceding combined gameplay fixes passed host checks, scripted progression through all 67 campaign transitions on PAL and NTSC data, and targeted Old/New profiles in Azahar. The new touch interface passed native hit-area, page navigation, settings migration, and fixed weapon-icon checks. Old 3DS emulator testing covered touch settings and loading a campaign save into the new HUD. Selectable voice audio has separate conversion and runtime checks.

The extinguisher effect and restored startup movies in 0.2.3 were confirmed on a physical 3DS. The quicksave row was tested with simulated touch and button input in both interface languages. This is an early-access release. Reports of remaining graphical artifacts and Xbox cutscene letterboxing are welcome.

## Credits

Thank you to Remedy Entertainment and the original Max Payne development team for creating the game.

The first 3DS prototype started from phobos665's Xbox recompilation project. That work used DirectXbox-Recomp and helped get the project running. The current 3DS release uses a native engine. [payne-recomp](https://github.com/phobos665/payne-recomp) · [DirectXbox-Recomp](https://github.com/phobos665/DirectXbox-Recomp)

Max Payne and Nintendo 3DS are trademarks of their respective owners. This project is independent of the original publishers.
