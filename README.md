# Pi16
Pi16 is a Commodore 16 emulator developed for the Raspberry Pi Pico (RP2040) using the Arduino IDE environment.
The project integrates support for the ILI9341 SPI display, program and disk loading (.prg / .d64) from SD card or LittleFS, PS/2 keyboard input, a passive controller, and I2S audio output (MAX98357).

> Sibling project: [Pi64](https://github.com/ivanvddr/Pi64) — Commodore 64 emulator for the same hardware platform. Pi16 shares its menu look & feel.

# 🚀 Features
  -  Core: Emulation of the MOS 8501 CPU (6502 core + built-in I/O port at $00/$01) and the MOS 7360/8360 TED (video, timers, IRQ and 2-voice sound: square waves, with the second voice switchable to pseudo-noise).
  -  Memory: runs as a real Commodore 16 (16 KB RAM mirrored over the whole address space) or as a Plus/4-style 64 KB machine — selectable at run time; AUTO picks 64 KB only for PRGs that do not fit in 16 KB.
  -  Display: ILI9341 320×240 SPI, double-buffered 8-bit rendering with 128-colour palette; PAL (312 lines / ~50 Hz) or NTSC (262 lines / ~60 Hz) video standard.
  -  Storage: .prg programs and .d64 disk images from MicroSD (SPI1) with LittleFS fallback; KERNAL LOAD emulation (LOAD"$",8, LOAD"NAME",8, LOAD"*",8, ? and * wildcards, directory listing).
  -  Audio: TED 2-voice sound sampled at 48 kHz 16-bit and streamed over I2S to a MAX98357 amplifier; the audio stream also paces the emulation.
  -  Input: PS/2 keyboard (scan code set 2) with full C16 key mapping, plus a passive 5-way controller with FIRE, second FIRE, SPACE and MENU buttons.

# 🧠 Emulator Architecture
The emulator takes full advantage of the RP2040 dual-core design:

- Core 0: 8501 CPU + TED + sound generation + I2S output (the audio clock paces the emulation).
- Core 1: palette conversion and SPI/DMA flush of the frame to the ILI9341.

Other implementation details:

- Double-buffered 8-bit frame buffers (320×200 visible area, borders handled per row). In 64 KB mode the second buffer is reused as RAM, so the display runs single-buffered (a little tearing).
- TED "bad lines" steal 40 slow cycles from the CPU (character DMA), and the CPU is forced to single clock during the active part of each display line — cycle-exact behaviour like the real chip.
- ROM/RAM banking through the $FF3E / $FF3F switch is implemented; BASIC ROM at $8000–$BFFF, KERNAL ROM at $C000–$FFFF.
- Text injection through the key matrix: a loaded .prg is started automatically (RUN typed for you), while a .d64 selected from the browser types LOAD"*",8 + RUN to boot the first program on the disk.
- Frame skip: if a frame takes longer than its time slot, pixel generation is skipped to keep the emulation in real time; the boot sequence is accelerated with "turbo" frames.

# 🛠️ Hardware Requirements
To build the project, you will need the following components:

 - Microcontroller: Raspberry Pi Pico (RP2040).
       <!-- photo placeholder: Raspberry Pi Pico — replace with a GitHub user-attachments URL -->

 - Display: 2.8" ILI9341 SPI (320×240) with integrated SD reader.
       <!-- photo placeholder: ILI9341 2.8" SPI display — replace with a GitHub user-attachments URL -->

 - Audio: MAX98357 I2S amplifier + 4–8 Ω speaker.
       <!-- photo placeholder: MAX98357 module — replace with a GitHub user-attachments URL -->
       <!-- photo placeholder: speaker — replace with a GitHub user-attachments URL -->

 - Input:
    - PS/2 connector for a PC keyboard to use in BASIC mode.
          <!-- photo placeholder: PS/2 connector — replace with a GitHub user-attachments URL -->

    - Passive controller board: 5-way directional switch (centre push = FIRE) + FIRE2, SPACE and MENU buttons.
          <!-- photo placeholder: 5-way switch controller board — replace with a GitHub user-attachments URL -->

# 🔌 Wiring
The Raspberry Pi Pico is the core of the system. Below are the detailed connections, divided by module.

## 1. ILI9341 Display & SD Card

The display is driven by TFT_eSPI, so its GPIOs are configured in `User_Setup.h`. The pins below are the ones used by Pi64 with the same display module and work well as a default. The SD card sits on a dedicated SPI1 bus (fixed in `config.h`) to keep loading speed and video refresh rate high.

| Component | Module Pin | Pico Pin (GPIO) | Note |
|----------|-------------|------------------|------|
| Display  | VCC         | VSYS             | Powered directly from Pico |
|          | GND         | GND              | |
|          | SDO (MISO)  | GP16             | Set in User_Setup.h |
|          | LED         | 3V3              | |
|          | SCK         | GP18             | Set in User_Setup.h |
|          | SDI (MOSI)  | GP19             | Set in User_Setup.h |
|          | DC          | GP21             | Set in User_Setup.h |
|          | RESET       | GP20             | Set in User_Setup.h |
|          | CS          | GP17             | Set in User_Setup.h |
| SD Card  | SD_SCK      | GP10             | SPI1 |
|          | SD_MOSI     | GP11             | SPI1 |
|          | SD_MISO     | GP12             | SPI1 |
|          | SD_CS       | GP13             | SPI1 |

## 2. Audio (I2S + MAX98357)

Audio is generated by the TED sound chip and output as an I2S stream at 48 kHz, 16-bit, duplicated on both channels (mono).

| MAX98357 | Pico Pin (GPIO) | Note |
|----------|------------------|------|
| BCLK     | GP26             | LRCLK (LRC) is automatically GP27, i.e. BCLK+1 |
| DIN      | GP28             | |
| GND      | GND              | Common GND with the Pico |
| VIN      | 5V               | Can share the Pico's VSYS/5V |
| Speaker ±| 4–8 Ω speaker    | |

No external DAC or filter is needed: the MAX98357 performs the digital-to-analog conversion.

## 3. PS/2 Keyboard

The PS/2 keyboard is powered at 3.3V directly from the Pico; pull-ups are enabled in code.

| Device   | Function   | Pico Pin (GPIO) | Note |
|----------|------------|------------------|-----|
| Keyboard | PS2 DATA   | GP14 ||
|          | PS2 CLOCK  | GP15 ||

## 4. Controller (5-way switch + buttons)

The controller is passive and active-low: each contact closes to GND, with internal pull-ups enabled in code. FIRE is the centre push of the 5-way switch.

| GPIO | Function |
|------|----------|
| GP2  | UP       |
| GP3  | DOWN     |
| GP4  | LEFT     |
| GP5  | RIGHT    |
| GP6  | FIRE (centre push) |
| GP7  | FIRE2 (second fire button, also fire) |
| GP22 | SPACE    |
| GP0  | MENU (opens the main menu) |

# ⌨️ PS/2 Keyboard Mapping

| PC key      | Commodore 16 | Note |
|-------------|--------------|------|
| Esc         | RUN/STOP     | |
| Tab         | ESC          | |
| Alt         | C=           | |
| Ctrl        | CTRL         | |
| Backspace   | DEL          | |
| Insert      | INST         | |
| Home        | HOME         | |
| F4          | HELP         | |
| Arrow keys  | Cursor keys  | |
| F9          | —            | Machine reset |
| F10 / F12   | —            | Open the menu |
| F11         | —            | Screen dump to serial (debug build) |

In the menu the arrows navigate, Enter confirms, Esc or the MENU button goes back, PageUp/PageDown scroll the list by 10 entries.

# 📝 Technical Notes

- Power:<br/>
    Pico powered via USB.<br/>
    Display uses VSYS (5V required for SD reader).<br/>
    PS/2 keyboard must support 3.3V, otherwise use level shifters (5V → 3.3V).<br/>
    MAX98357 can share the Pico 5V supply.

- Memory modes:<br/>
    AUTO / always 16 KB / always 64 KB, selected in the SETTINGS menu and applied when BASIC or a game starts.<br/>
    AUTO picks 64 KB only for PRGs whose end address exceeds 16 KB.

- Clocks:<br/>
    The peripheral clock (clk_peri) is reconfigured to follow clk_sys, which lets the TFT SPI exceed 24 MHz.<br/>
    The debug build reports the resulting system/peripheral clocks and the real SPI baud rates on serial.

- Debug:<br/>
    `PIC16_DEBUG` is defined in `config.h`: serial diagnostics at 115200 baud (clocks, IRQ, keyboard matrix, audio underflow). Comment it out for normal use.

- If you notice graphical glitches, reduce the SPI frequency in `User_Setup.h`.

# 📂 Software Setup

The project is developed for Arduino IDE using the earlephilhower arduino-pico core (RP2040).<br/>
Board settings (Tools menu): **CPU Speed 300 MHz** (overclock), **Optimize -O3 (Fast)**, **USB Stack: any**.

## Required Libraries

Make sure you have installed:<br/>
    - TFT_eSPI (configured for ILI9341 on Pico)<br/>
    - TJpg_Decoder (for game previews)<br/>
    - SD, LittleFS and I2S (bundled with the arduino-pico core)

## TFT_eSPI Configuration

Replace `User_Setup.h` with:<br/>
    - Driver: ILI9341<br/>
    - Pins: the ones of the wiring table above<br/>
    - SPI Frequency: 80 MHz<br/>
    - DMA: Enabled<br/>
    - Rotation: 1 or 3 (landscape 320×240)

## ROM Files

The emulator does not include ROM images: dump them from your own Commodore 16 and place them on the storage:<br/>
    - `/Pi16/rom/basic.rom` + `/Pi16/rom/kernal.rom` (16 KB each), or<br/>
    - a single `/Pi16/rom/c16.rom` (32 KB, BASIC + KERNAL concatenated)<br/>
    - the older `/c16/rom` layout is also checked as a fallback.

## SD Card Structure

The emulator looks for files inside the /Pi16 directory.<br/>
Organize your SD card like this:<br/>

        Pi16/
        ├─ rom/
        │   ├─ basic.rom
        │   └─ kernal.rom
        ├─ games/
        │   ├─ pacman.prg
        │   ├─ pacman.jpg        (optional preview, 200×150, non-progressive)
        │   ├─ pacman.txt        (optional info page: controls, notes)
        │   ├─ zaxxon.d64        (boots the first program automatically)
        │   └─ noImage.jpg
        └─ disks/
            └─ workdisk.d64      (mounted on drive 8 from the DISKS menu)

Up to 128 files per folder are shown. Images must be 200×150 px jpg, no progressive format.

## Using LittleFS Instead of a Physical SD Card

Instead of using a physical SD card, you can store the entire Pi16 folder directly inside the Pico's onboard flash memory.<br/>
To do this, use the LittleFS Upload Tool for Arduino IDE, which uploads the contents of your local `/data` folder into the Pico's flash filesystem.<br/>
Official documentation:<br/>
Arduino-Pico LittleFS guide:<br/>
https://arduino-pico.readthedocs.io/en/latest/filesystems.html<br/>
LittleFS Upload Tool (arduino-littlefs-upload):<br/>
https://github.com/earlephilhower/arduino-littlefs-upload<br/>

# 🎮 Usage

1. **Startup**: On boot, the main menu appears with the Pi16 logo.<br/>
2. **Menu items**:<br/>
    **RESUME**: back to the running machine (shown only while a program is running).<br/>
    **START BASIC**: cold start into the standard BASIC 3.5 interpreter.<br/>
    **GAMES BROWSER**: file browser for .prg and .d64 in /Pi16/games.<br/>
    **DISKS**: disk manager for drive 8.<br/>
    **SETTINGS**: controller mode and memory size.<br/>
3. **Game Browser**: shows the JPG preview of each game with LEFT/RIGHT (or PGUP/PGDN to jump 10 entries); press UP for the info page (name.txt, plain text with controls and notes); press Fire to start.<br/>
4. **Disks**: mount or eject a .d64 on drive 8 without resetting the machine; then load from BASIC with LOAD"$",8 (directory), LOAD"NAME",8 or LOAD"*",8. The mounted disk is shown in the menu status bar.<br/>
5. **Settings**:<br/>
    **CONTROLLER**: JOYSTICK (PORTS 1+2) / CURSOR KEYS + SPACE / BOTH — if a game does not respond, change mode (BOTH works for most games).<br/>
    **MEMORY**: AUTO / 16 KB (COMMODORE 16) / 64 KB (PLUS/4).<br/>
6. **Hotkeys**: F9 resets the machine, F10/F12 or the MENU button (GP0) open the menu at any time.<br/>

# ⚡ Performance & Overclock

To achieve acceptable emulation speed, the Raspberry Pi Pico is pushed beyond its factory specifications.<br/>
In config.h:<br/>

            #define CPU_KHZ            300000                 // system clock in kHz
            #define CPU_VREG           VREG_VOLTAGE_1_30      // core voltage

The overclock is applied as the very first step of `setup()`, before SPI/I2S/TFT initialisation, so every peripheral derives its dividers from the final clock.<br/>
This frequency allows:<br/>
    - Real-time processing of the 8501 CPU and TED video/sound cycles<br/>
    - 48 kHz I2S audio output, which also paces the frame loop<br/>
You may still notice slowdowns in some games, occasional audio ticks, or slight tearing in 64 KB mode due to the single-buffered display.

# ⚠️ Disclaimer

This project is provided "as is", for hobby and experimental use.<br/>
Overclock: May reduce microcontroller lifespan or cause thermal instability (core voltage raised to 1.30 V).<br/>
ROMs: The emulator does not include BASIC/KERNAL ROM images; you must dump them from your own Commodore 16.<br/>
Hardware: The author is not responsible for damage to components (Pico, display, amplifier, keyboard), overheating, or malfunctions caused by incorrect wiring or use of the provided software.<br/>
Risks: Any hardware or software modification is performed at the user's own risk.

# 📜 License & Credits

**Author**: Ivan Vettori *ivanvddr*<br/>
**License**: GNU GPL v3.0<br/>
**Related project**: [Pi64](https://github.com/ivanvddr/Pi64) — Commodore 64 emulator for Raspberry Pi Pico<br/>

