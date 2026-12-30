# Credits

**RESON8** is by r0dian / qu0ne, released under the GNU General Public License v3.0 ([LICENSE](LICENSE)).

## Built on

- **[Kitten Rack](https://github.com/BlackKittenDevices/kitten-rack)** by Black Kitten Devices, GPL-3.0. RESON8 uses its FM-1 drivers, flash and USB layers, update loader and build script, at commit `40cc0f68ebf7b28609de290c704ed8277b57c17d`. The build downloads it and lays `reson8-files/` over it. `reson8-files/firmware/src/usb.c` is Kitten Rack's USB stack with RESON8's names, device revision and 8-channel USB audio added.
- **JieLi AC79** toolchain and SDK tools, downloaded by the build.

## Fonts

The screen fonts are rendered into the firmware from:

- Agdasima, Audiowide, Nova Square and Turret Road: SIL Open Font License 1.1 (`LICENSES/OFL-*.txt`).
- DejaVu Sans Mono: Bitstream Vera licence (`LICENSES/DejaVu-Bitstream-Vera-LICENSE.txt`).

## Sounds

RESON8 carries no samples or recordings. Every sound is synthesized. The starter project and default patches in `defaults/` were made by r0dian / qu0ne on RESON8.
