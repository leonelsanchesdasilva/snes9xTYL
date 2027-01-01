## Snes9xTYL Mod, by Leo

Super Nintendo emulator for PlayStation Portable. 

This is a fork of the best SNES emulator for PSP I could find around 2022~2023, Snes9xTYL, with some additional features and fixes. In my experience, this version runs faster than the original Snes9xTYL and has better compatibility with some games, without freezing the PSP (Ogre Battle is one of them). 

This version is focused on the PSP Media Engine, which allows for better audio performance, avoiding audio stuttering and lag in some games (around 1/3 of the performance is improved with this decision). I'm not focused on the PSVita here, although I might fork the project again to make it compatible with the Vita in the future.

It also includes a few other features, such as homehook support, which allows you to open the emulator menu with the HOME button, and adhoc support for Wi-Fi multiplayer.

### Help and Tips

- Some games run faster if "Ignore Palette writes" and/or "Simple Palette writes" are enabled on MISC->Hack/debug menu.
- If you get a black screen at loading a game, you can try to disable "Speed hacks" on MISC->Hack/debug menu, and then load the game again.

-------------------------------------------------------------------------------------------------------

### Features

- Standby/sleep mode on "me" version.
- Netplay (multiplayer) suppport.
- Zipped ROM support.
- IPS patch file (have to be the same name as game with .IPS extension : SOE.ZIP => SOE.IPS)
- Compressed Savestate with small screenshot.
- Auto save of SRAM on game change, exit & Snes reset so you should never lose them ;-).
- Autoskip.
- Gamma correction.
- VSync support.
- SDD1 encrypted roms (Star Ocean, Street Fight Alpha 2,...)
- SA1, SuperFX, C4, DSP1, DSP2, DSP3, DSP4 support.
- Multiple sound frequencies : 22Khz, 32Khz, 44Khz.
- Multiple stretching mode with or without smoothing
- Detailed Battery informations.
- 222, 266, 300 & 333Mhz PSP frequency.
- Snapshot based Icon per game. Take a snapshot while ingame (using GUI) & then you'll have it in file browser.
- All SNES Rendering modes:
	- Mode0: Optimized Snes9x
	- Mode1: Original Snes9x 
	- Mode2: Hardware accelerated (using PSP's GU)
	- Mode3: Adaptive rendering Mode 2 + Mode 1 (default)
	- Mode4: Adaptive rendering Mode 2 + Mode 0
  - Mode5: Adaptive rendering Mode 1 + Mode 0
  - Mode6: Adaptive rendering Mode 2 + Mode 1 + Mode 0
  - Mode7: Hardware accelerated (using PSP's GU) with Mode7 effects (rotation, scaling, etc.)

This version support nearly all the graphics effects of the SNES accelerated with PSP hardware. Priority and blending are fully emulated.

-------------------------------------------------------------------------------------------------------

### Install

`/PSP/GAME/snes9xTYL/` (or any other folder)

+ EBOOT.PBP
+ logo.bmp           

You can put the ROM files anywhere you want.

Once running, a "SAVES" subdirectory will be created in your install directory.

All savestate files, sram files & jpg snapshots will be written in the "SAVES" subdir.

-------------------------------------------------------------------------------------------------------

### Building

Compiled object files and intermediate artifacts are placed in `out/`, and the packaged `EBOOT.PBP` is written to `Releases/EBOOT.PBP`.

#### Targets (`makefile`)

- **Media Engine (`me` / standard)**:
  - `make me` — Media Engine (`ME_SOUND`) without homehook or adhoc
  - `make mehome` — Media Engine with homehook
  - `make mehomeadhoc` — Media Engine with homehook and adhoc
  - `make mefat` — Media Engine with homehook, adhoc, and FAT support (without `BUILD_PRX`)
- **User mode (`cm`)**, not maintained anymore:
  - `make cm` — user mode with Adhoc Wi-Fi and FAT support (default in `build_psp.ps1`)
  - `make user` — user mode without homehook or adhoc
  - `make home` — user mode with homehook
  - `make adhoc` — user mode with adhoc

On Windows with WSL (`Ubuntu-22.04` + `pspdev`) and [PPSSPP](https://www.ppsspp.org/):

```powershell
.\build_psp.ps1 cm -Clean -Run
```

- **User version**: runs in PSP user mode (compatible with HBL).
- **ME version**: offloads audio to the PSP Media Engine for better performance.
- **Homehook**: enables opening the emulator menu with the HOME button.
- **Adhoc**: enables Wi-Fi multiplayer.

-------------------------------------------------------------------------------------------------------

### Play

Default controls :

|PSP								|SNES		
|-------------------------------|-------------------|
|pad                |pad                            |
|LEFT TRIGGER + RIGHT TRIGGER	  | menu (cm version)	|
|CROSS							|A					|
|CIRCLE							|B					|
|SQUARE							|X					|
|TRIANGLE						|Y					|
|START							|START			|
|SELECT							|SELECT			|
|LEFT TRIGGER				|L				  |
|RIGHT TRIGGER			|R			    |

-------------------------------------------------------------------------------------------------------

### Documentation & Wiki

Additional documentation is maintained in the [Wiki](https://github.com/leonelsanchesdasilva/snes9xTYL/wiki):

- [Porting Guide](https://github.com/leonelsanchesdasilva/snes9xTYL/wiki/Porting)
- [SNES Hardware Reference](https://github.com/leonelsanchesdasilva/snes9xTYL/wiki/SNES-Hardware-Reference)
- [PSP Hardware Reference](https://github.com/leonelsanchesdasilva/snes9xTYL/wiki/PSP-Hardware-Reference)
- [PSP Hardware Optimizations](https://github.com/leonelsanchesdasilva/snes9xTYL/wiki/PSP-Hardware-Optimizations)
- [Benchmarks](https://github.com/leonelsanchesdasilva/snes9xTYL/wiki/Benchmarks)
- [Unexplored Optimizations](https://github.com/leonelsanchesdasilva/snes9xTYL/wiki/Unexplored-Optimizations)
- [Change History](https://github.com/leonelsanchesdasilva/snes9xTYL/wiki/Change-History)
- [Credits](https://github.com/leonelsanchesdasilva/snes9xTYL/wiki/Credits)

See also [CHANGELOG.md](CHANGELOG.md), [Todo.md](Todo.md), and [BENCHMARK.md](BENCHMARK.md).

-------------------------------------------------------------------------------------------------------

### License

Original modifications and additions in this repository are licensed under the [MIT License](LICENSE).

Upstream Snes9x and bundled third-party components remain under their respective licenses:
- **Snes9x**: Snes9x Non-Commercial License (personal, non-commercial use)
- **bapu S-DSP / OpenSPC++**: GNU Lesser General Public License (LGPL)
- **Danzeff OSK** (`src/danzeff/`): BSD License
- **zlib / MiniZip** (`src/zlib/`, `src/unzip/`): zlib License
