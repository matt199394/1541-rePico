# 1541-rePico
replacement of analog-part of Commodore 1541-Floppy devices based on Pi-Pico(2)

> **Fork note** — this repository is a fork of
> [fook42/1541-rePico](https://github.com/fook42/1541-rePico) maintained by
> [matt199394](https://github.com/matt199394). It adds support for the original
> **Raspberry Pi Pico 1 (RP2040)** on **PCB v1.6** (see
> [Improvements in this fork](#improvements-in-this-fork)). The fork is released
> under the same license as the original project (GNU GPL v3, see `LICENSE`).

## Improvements in this fork

### Pico 1 (RP2040) / PCB v1.6 port

- **New CMake preset `pico1_v16`** (`firmware/CMakePresets.json`):
  `PICO_BOARD=pico`, `PCB_VERSION=16` (SPI CS on GP17, no sound output).
- **New memory layout for RP2040 (256 kB SRAM):** the complete GCR image of all
  42 tracks (~333 kB) does not fit on Pico 1. This fork keeps a raw D64 image in
  RAM (`d64_image_buffer`, ~205 kB, used for D64 files and generated virtual
  images: selector/menu/TXT/PRG), streams G64 images track-by-track from the SD
  card, and keeps only the active GCR track (`gcr_track_active`) plus a scratch
  buffer (`gcr_track_work`) in RAM. GCR <-> D64 conversion was verified
  bit-identical to the original implementation on all 42 tracks.
- **FatFS synchronization between cores:** new recursive mutex wrappers
  (`fs_lock.c` / `fs_lock.h`) protect SD-card access shared between core 0
  (drive timing) and core 1 (GUI/menu/display).
- **15x2 / 16x2 LCD (HD44780 on PCF8574) support:** `LCD_COLS=16`, `LCD_ROWS=2`,
  `display_is_lcd()` helper, menu/file-browser layout adapted to 16 columns
  (cursor column 0 with `>`, text from column 1), circular navigation
  (wrap-around) in menus and file browser. 16x4 and 20x4 configurations remain
  available as commented options in `include/lcd.h`.
- **Communication/SYNC fixes:**
  - `SOE_GA` (gate-array SOE) is driven low as early as possible in `main()`,
    with the output level set before enabling the output driver, so the gate
    array stays disabled during boot.
  - `SYNC` is driven high before output is enabled and kept high when the drive
    is idle or in write mode.
  - the "previous GCR byte" used for SYNC detection is reset on every
    `start_bytetimer()`, avoiding a false SYNC on the first byte after mounting
    an image or changing track.
- **Rotary encoder (KY-040) rewritten:** full quadrature decoding on both
  channels (interrupt on both edges, Gray-code transition table, accumulator
  with detent threshold), no fixed 200 ms lockout, separate debounce for the
  push button, and a 16-entry FIFO between the ISR (core 0) and the GUI
  (core 1) so fast rotations are not lost. Slow rotations no longer skip
  entries or move backwards due to contact bounce.
- **Menu/UI fixes:** leaving the info screen with a short button press
  (0.1–1 s) returns to the menu; long press (> 1 s) loads the next image;
  long-press progress bar adapted to 16x2 displays.

Tested on a **1541-II (ASSY 340503)** with **PCB v1.6** and a Pico 1: reading
directories (`LOAD"$",8`), single-load and multi-load games from D64 images
work. Build output: ~165 kB flash and ~244 kB RAM of the RP2040.

### Build (Pico 1 / PCB v1.6)

```
cd firmware
export PICO_SDK_PATH=$HOME/pico-sdk
cmake --preset pico1_v16
cmake --build --preset pico1_v16 -j
# output: firmware/build-pico1/1541-rePico.uf2
```

Flash: copy `1541-rePico.uf2` to the `RPI-RP2` drive while the Pico is in
BOOTSEL mode (hold BOOTSEL while plugging USB, or run `stty -F /dev/ttyACM0 1200`
while the firmware is running).

## preface/credits ##
this project was derived from the original 1541-rebuild from Thorsten Kattanek (https://github.com/ThKattanek/1541-rebuild) !
parts of his code were taken from there and adopted for Raspberry Pico and modified to handle disk images differently. Thanks!

the C64/C16 selector-programm was developed and implemented by [PeiselUlli](https://github.com/peiselulli69) !

thanks to [BensonRSI](https://github.com/BensonRSI) for adding debugging documentation, dev-containers and github-magic !

## Features ##

latest version:
- software: 1.7.4
- hardware: 1.7.0

### Hardware ###

single board, size 59mm x 60 mm

- Raspberry Pico2 socket/solder-pads
- VIA 40pin socket
- levelshifter (BSS138 & 74LVC4245) for stable signals
- connectors for
  - I2C Display
  - SPI SD-Card adapter
  - Rotary-Encoder + Switch (KY-040 compatible)
  - Write-Protect-Signal
  - passive Buzzer

one size fits for all 1541 models.

## how to build ##

-> [interactive BOM](/hardware/bom/ibom.html)

-> [step-by-step guide](/doc/HWSetup.md)

### Software ###

#### Pico2 Firmware (default) / Pico 1 on PCB v1.6 (this fork) ####

- mounting of D64 & G64 & PRG Files
- 35 & 42 track image files supported
- read and write access for both D64 & G64
- sd-card hotswap feature (refresh of directory content)

#### C64/C16/VC20 Image Selector ####

- browsing through sd-card content via "virtual disk-image"
  - subdirectory support
  - 4 way scrolling
  - usage of joystick for browsing possible
- highlighting and selecting of different file-types (D64,G64,PRG,Folder)
- shows TXT files onscreen
- simple mounting and also fastloading of selected entry
- supports C64-PAL, C64-NTSC, VC20 and C16 computers

## how to build ##

### prepare tools (linux) ###

```
sudo apt install cmake libusb-1.0-0-dev build-essential pkg-config python3 xxd gcc-arm-none-eabi libnewlib-arm-none-eabi libstdc++-arm-none-eabi-newlib acme
```

### pico-sdk ###

from : <https://github.com/raspberrypi/pico-sdk>

- clone this repo
- create a environment variable called "PICO_SDK_PATH" which points to this repo
- place a "export PICO_SDK_PATH= <path to your pico-sdk>" at the end of your .profile script
- then cd into this repo-folder and initialize the mbedtls submodule (picotool mentiones this)

all in one:
```
git clone https://github.com/raspberrypi/pico-sdk.git
export PICO_SDK_PATH=$(pwd)/pico-sdk
echo "export PICO_SDK_PATH=$PICO_SDK_PATH" >> ~/.profile"
cd pico-sdk
git submodule update --init lib/mbedtls
```

### picotool ###

from : <https://github.com/raspberrypi/picotool>

- clone this repo
- install the picotool as described in README.md and BUILDING.md file there

```
git clone https://github.com/raspberrypi/picotool.git
```

### build steps ###

make sure submodules are initialized and up-to-date (like NoOS-Fat-lib)

```
git submodule update --init
git pull --recurse-submodules
```

prepare build-folder / configure Ninja for build the cmake project

```
cd firmware
mkdir build
cd build
cmake .. -D BUILD_MENUPRG=OFF -D COMPRESS_MENUPRG=ON -D PCB_VERSION=17
```

optional cmake variables are:

| Variable | Values | Description |
| :--- | :---: | :--- |
| BUILD_MENUPRG | ON*/OFF | let ACME compile the provided menu.asm-code. Otherwise the shipped, precompiled "menu.prg" will be used. |
| BUILD_SELECTORPRG | ON*/OFF | let PETCAT convert the boot-selector basic code to PRG. Otherwise the shipped, precompiled "selector.prg" will be used. |
| COMPRESS_MENUPRG | ON*/OFF | uses dali binary compression to generate a smaller menu-prg object |
| PCB_VERSION | 0..17* | defines which PCB version is used -> enables specific code features according to pcb-layout (like sound output) |

(* is default)



now trigger a build

```
make -j
```

### build for Pico 1 (RP2040) on PCB v1.6 ###

The firmware also builds for the original Raspberry Pi Pico (RP2040) with
PCB version 1.6. A dedicated CMake preset is provided:

```
cd firmware
cmake --preset pico1_v16
cmake --build --preset pico1_v16 -j
```

This uses `PICO_BOARD=pico` and `PCB_VERSION=16` (SPI chip-select on GP17,
no sound output). Flash size usage is about 160 kB of the 2 MB Pico 1 flash;
RAM usage is about 244 kB of the 256 kB RP2040 main SRAM.

Memory layout difference compared to the Pico 2 port: instead of keeping the
complete GCR image of all 42 tracks in RAM (~333 kB, which does not fit on
RP2040), D64 and generated virtual images (selector/menu/TXT/PRG) are stored
as a raw D64 image (~205 kB) and G64 images are streamed track-by-track from
the SD card. Only the active GCR track is kept in RAM.

### static code analysis ###

run static code analysis manually:

```
bash tools/analyze.sh --all
```

in VS Code/devcontainer you can also run the task:

`Static Code Analysis`

the script uses `PICO_SDK_PATH` and falls back to `build/pico-sdk` if the variable is not set.
it configures CMake first and then runs cppcheck/clang-tidy using the generated compilation database.

the GitHub workflow `Static Code Analysis` can also be started manually via
`Actions -> Static Code Analysis -> Run workflow`.


## howto flash ##

connect your pico2 via USB cable and use picotool to flash the firmware

```
picotool load -t uf2 1541-rePico.uf2 -x -f
```


## debugging with OpenOCD ##

### prerequisites ###

- **CMSIS-DAP Compatible Debugger** (e.g., Raspberry Pi Debug Probe, STLink, or SEGGER J-Link) 
get binaries for a pico here : https://github.com/raspberrypi/debugprobe
- **OpenOCD** installed ( built in devcontainer or  with "build_openocd.sh")
- **gdb-multiarch** for GDB debugging ( preinstalled in devcontainer )

### setup ###

1. Connect your debugger to the Pico using the SWD pins:
   - SWCLK → GPIO 24 (or pin 20)
   - SWDIO → GPIO 25 (or pin 21)
   - GND → GND

2. Ensure the debugger is connected via USB to your development machine

### starting OpenOCD ###

Start OpenOCD in a terminal:

```
openocd -f interface/cmsis-dap.cfg -f target/rp2350.cfg
```

OpenOCD will listen on port 3333 for GDB connections.

### debugging in VS Code ###

VS Code launch configurations are available:

**Pico Debug (Cortex-Debug)** - Integrated debugging with OpenOCD

#### using Cortex-Debug (recommended) ####

Press `F5` or select "Pico Debug (Cortex-Debug)" from the Run menu. This will:
- Start OpenOCD automatically
- Load your firmware
- Break at `main()`
- Allow step debugging, breakpoints, and variable inspection

#### using external OpenOCD ####

1. Start OpenOCD in a terminal (see above)
2. Select "Pico Debug (Cortex-Debug with external OpenOCD)" from Run menu
3. VS Code will connect to the running OpenOCD instance

### useful GDB commands ###

When debugging, common GDB commands include:

```
continue         # Resume execution
step             # Step into function
next             # Step over function
break <func>     # Set breakpoint at function
break <file>:<line>  # Set breakpoint at file:line
print <var>      # Print variable value
display <var>    # Show variable on each step
backtrace        # Show call stack
```

### troubleshooting ###

**"Device not found"**: 
- Check CMSIS-DAP debugger is connected
- Verify SWD pin connections
- Try `openocd -d` for debug output
- Connect the USB for the targetdevice, then the USB for debugprobe
( to keep correct order of /dev/ttyACMx )

**GDB connection failed**: 
- Ensure OpenOCD is running on port 3333
- Check firewall settings

# documentation #

## project documentation ##

t.b.d.

## supported disk formats ##

currently [D64](/doc/D64.TXT) and [G64](/doc/G64.TXT) are supported as for reading and writing.  
as bonus, **PRG** files can be loaded by an on-the-fly routine that creates a valid D64 image out of it.

additionaly a small tool [conv_x64](/tools) is provided that allows easy conversion from one to the other on you linux-pc.

## Pictures ##

impressions of current setup and PCB can be found [here](/doc/pictures).

## Links ##

- great collection of basics about disk-image-formats can be found here:  
<https://ist.uwaterloo.ca/~schepers/formats.html>

- forum64 project discussion thread (base of 1541-rebuild and 1541-rePico)  
<https://www.forum64.de/index.php?thread/59884-laufwerk-der-1541-emulieren>

## license ##

This project is licensed under the **GNU General Public License v3.0**
(see [LICENSE](LICENSE)).

Credits and authorship:
- original 1541-rePico by F00K42 (https://github.com/fook42/1541-rePico);
- derived from 1541-rebuild by Thorsten Kattanek
  (https://github.com/ThKattanek/1541-rebuild);
- C64/C16 selector by PeiselUlli (https://github.com/peiselulli69);
- debugging documentation, dev-containers and GitHub workflows by BensonRSI;
- Pico 1 / PCB v1.6 port and fixes in this fork by matt199394.

All upstream copyright notices and the original license are retained.
Modifications in this fork are released under the same GPL-3.0 license.
