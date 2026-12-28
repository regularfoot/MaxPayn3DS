# Click-to-build tools

Double-click `Install-Windows.bat` (64-bit Windows) or `Install-macOS.command`
(Intel or Apple Silicon). Extract the entire project ZIP first and place your
installed Max Payne folder (Windows version) or one original Xbox image (.iso, .xiso
or .mdf) beside the launchers. The name can vary. If both are there, the folder is used.

The result is in `installed/3ds/maxpayne/`: `maxpayne.3dsx`, `maxpayne.smdh` and
`MaxPayn3DS-Mini.cia`, and a folder with the game data: `pc` from the Windows version,
`xbox` from an Xbox image. In it, `basic.dat` holds menus and basic graphics (a 3DSX
with RomFS, under another name so that the launcher does not list it) and `campaign`
holds the levels. Copy the `3ds` folder inside
`installed` to the SD root. Keep saves and settings. For [HOME Menu](../README.md#home-menu),
install the included Mini CIA via FBI. Keep the data folder at the path above on the SD
card. Mini reads its data and checks the interface language at startup. HBL
continues to work without installing Mini.

The launchers download uv 0.13.10 from its official GitHub release, verify the
archive SHA-256, and install a private Python 3.13 environment in `.installer/`.
They do not require administrator privileges or change system Python.
Pinned Python dependencies come from PyPI. FFmpeg comes from the imageio-ffmpeg
wheel; its license files remain in the installed package.

`sources.json` pins the same dade and max_payne_sdk source revisions used by
the source-build instructions, with archive checksums. Their original MIT
and GPLv3 license files are retained in `.installer/libraries/`. No Xbox data
is downloaded or uploaded by the builder. The original PAL and NTSC-U
fingerprints keep their existing conversion paths. Additional revisions need
the Max Payne title ID, matching animation routines after address normalization,
the same action IDs, and compatible RAS files. Only verified code fragments
are loaded into Unicorn for these revisions. Other localizations and modified
game data are not guaranteed to work.

`code/en/engine.bin` and `code/ru/engine.bin` are precompiled port-code inputs
without RomFS or Xbox assets. They are not the finished game and should not be
copied to the console. `code.json` records their hashes and source fingerprint.
The builder appends and verifies an ordinary embedded level-3 RomFS to make
`basic.dat`. The manual SDK build still makes one self-contained 3DSX, which works too. The two Mini CIAs in `code/en` and
`code/ru` use the same engine compiled with `MP_MINI_CIA`. The installer verifies
the matching CIA against `code.json` before copying it. Developers refreshing
both sets of binaries need the SDK and makerom 0.19.0 on PATH (or set `MAKEROM`
to its executable path). Players need neither tool.

The HOME Menu artwork and sound are in `home/`. The banner uses
[bannertool](https://github.com/Steveice10/bannertool) and its
[MIT license](home/bannertool-LICENSE.txt). To rebuild the installer binaries, run

```sh
make installer-code
```

Both launchers accept `--check-tools` to test their private tools without a disc.
Advanced users may pass `--image /path/to/disc.iso`, `--disc /path/to/folder-or-extracted-disc`,
or `--language en` / `--language ru`. Conversion steps are recorded privately;
rerunning after an interruption resumes completed steps. Errors are recorded
in `.installer/install.log`. The two reference Xbox revisions are listed in the
main README. First conversion needs at least 12 GiB free space and internet.

Download sources:

- uv: https://github.com/astral-sh/uv
- Python portable builds: https://github.com/astral-sh/python-build-standalone
- dade: https://github.com/Tatsh/dade
- max_payne_sdk: https://github.com/m0nstr0/max_payne_ldb_importer
- imageio-ffmpeg: https://github.com/imageio/imageio-ffmpeg
- FFmpeg: https://ffmpeg.org/

The image and all converted resources remain the user's private files.
`.installer/`, `installed/` and disc images are ignored by Git.


## Local compatibility tests

Run `python tests/test_installer_image.py` with the installer dependencies.
To compare both detection paths on your own extracted reference copies, run
`python tests/test_xbox_compat.py /path/to/pal /path/to/ntsc`. This checks
header changes, section relocation and rejection of changed instructions.
Temporary variants never overwrite the originals.
