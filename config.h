/*
 * Questo file fa parte del progetto Pi16.
 *
 * Copyright (C) 2026 Ivan Vettori
 *
 * Questo file è opera originale dell'autore e viene rilasciato
 * sotto licenza GNU General Public License v3.0.
 * Puoi ridistribuirlo e/o modificarlo secondo i termini della GPLv3.
 *
 * Questo programma è distribuito nella speranza che sia utile,
 * ma SENZA ALCUNA GARANZIA; senza neppure la garanzia implicita
 * di COMMERCIABILITÀ o IDONEITÀ PER UN PARTICOLARE SCOPO.
 * Vedi la licenza GPLv3 per maggiori dettagli.
 *
 * Pi16 - Commodore 16 / Plus4-family emulator for Raspberry Pi Pico (RP2040)
 * config.h : pin mapping, timing constants, build options
 */
#pragma once
#include <stdint.h>

// Serial diagnostics (115200 baud). Comment out for normal use.
#define PIC16_DEBUG

// ----------------------------------------------------------------------------
//  Placement in RAM of hot functions (avoids XIP cache misses on the RP2040)
// ----------------------------------------------------------------------------
#ifdef ARDUINO_ARCH_RP2040
  #include <Arduino.h>
  #define RAMFUNC(name) __not_in_flash_func(name)
#else
  #define RAMFUNC(name) name
#endif

// ----------------------------------------------------------------------------
//  Overclock (applied first thing in setup(), before SPI / I2S / TFT are initialised,
//  so every peripheral derives its dividers from the final clock)
// ----------------------------------------------------------------------------
#define CPU_KHZ            300000                 // system clock in kHz
#define CPU_VREG           VREG_VOLTAGE_1_30      // core voltage (needs hardware/vreg.h)
// 1 = also raise the QSPI flash divider at run time (only useful when the IDE "CPU Speed" menu is
// lower than CPU_KHZ; with the menu set to the same speed leave it at 0).
#define OC_PATCH_FLASH_DIV 0
#define OC_FLASH_MAX_KHZ   100000                 // flash clock ceiling used by the patch above
// 1 = also reconfigure clk_peri (SPI/UART clock) to follow clk_sys, which lets the TFT SPI exceed 24 MHz.
#define OC_PERI_FOLLOWS_SYS 1

// ----------------------------------------------------------------------------
//  Video standard: 1 = PAL (312 lines, ~50 Hz), 0 = NTSC (262 lines, ~60 Hz)
// ----------------------------------------------------------------------------
#define SYS_PAL            1

#if SYS_PAL
  #define CLK_SLOW_HZ      886724u     // TED single clock (PAL)
  #define TED_LINES        312
#else
  #define CLK_SLOW_HZ      894886u     // TED single clock (NTSC)
  #define TED_LINES        262
#endif

// Time base used everywhere in the emulator: 1 "tick" = half single-clock cycle
// (i.e. one cycle of the 1.77 MHz double clock). One raster line = 57 slow cycles.
#define TICKS_PER_LINE     114
#define TICK_HZ            (CLK_SLOW_HZ * 2u)
#define TICKS_PER_FRAME    (TICKS_PER_LINE * TED_LINES)

// Cycles stolen from the CPU by the TED on a "bad line" (character DMA), in slow cycles
#define BADLINE_STEAL_CYC  40
// Portion of a display line (in ticks) during which the CPU is forced to single clock
#define ACTIVE_TICKS       80

// ----------------------------------------------------------------------------
//  Memory: the machine runs as a C16 (16 KB, mirrored over the whole address space like the real
//  one) or as a Plus/4-style 64 KB machine. The choice is made at run time from the CONTROLS menu
//  (AUTO picks 64 KB for PRGs that do not fit in 16 KB). In 64 KB mode the second frame buffer is
//  reused as RAM, so the display runs single-buffered (a little tearing) to save memory.
// ----------------------------------------------------------------------------
#define RAM16_SIZE         16384
#define RAM64_SIZE         65536
#define DEFAULT_MEM_MODE   0                       // 0 = AUTO, 1 = always 16K, 2 = always 64K

// ----------------------------------------------------------------------------
//  Audio
// ----------------------------------------------------------------------------
#define AUDIO_RATE         48000
#define AUDIO_GAIN         1300       // per voice-level unit (vol 0..8, two voices -> max 16 units)
#define AUDIO_BUF_MAX      2048       // samples per frame, mono

// ----------------------------------------------------------------------------
//  Pins  (change to match your wiring)
// ----------------------------------------------------------------------------
// ILI9341: configured in TFT_eSPI's User_Setup.h

// SD card on SPI1
#define PIN_SD_SCK         10
#define PIN_SD_MOSI        11
#define PIN_SD_MISO        12
#define PIN_SD_CS          13

// I2S -> MAX98357  (LRCLK is automatically BCLK+1)
#define PIN_I2S_BCLK       26         // BCLK = GP26, LRCLK = GP27 (automatic)
#define PIN_I2S_DOUT       28

// PS/2 keyboard (needs 5V->3V3 level shifting or a 3V3 keyboard, pull-ups enabled in code)
#define PS2_CLOCK_PIN      15
#define PS2_DATA_PIN       14

// Passive controller (active low to GND, internal pull-ups)
#define PIN_JOY_UP         2
#define PIN_JOY_DOWN       3
#define PIN_JOY_LEFT       4
#define PIN_JOY_RIGHT      5
#define PIN_JOY_FIRE       6          // centre push of the 5-way switch
#define PIN_BTN_FIRE2      7          // second fire button (also fire)
#define PIN_BTN_SPACE      22         // sends SPACE
#define PIN_BTN_MENU       0          // opens the game menu

// ----------------------------------------------------------------------------
//  Display
// ----------------------------------------------------------------------------
#define TFT_ROTATION       1          // 1 or 3 = landscape 320x240
#define USE_TFT_DMA        1          // 1 = pushPixelsDMA (recommended), 0 = blocking pushPixels
#define FB_W               320
#define FB_H               200        // text/bitmap area; borders handled per row
#define SCREEN_H           240

// ----------------------------------------------------------------------------
//  File layout (on the SD card or in LittleFS)
//    /Pi16/rom/    basic.rom + kernal.rom   (or c16.rom, 32 KB)
//    /Pi16/games/  *.prg and *.d64 (auto start) + optional <name>.jpg previews (200x150) + noImage.jpg
//    /Pi16/disks/  *.d64 mounted from the menu in "BASIC mode" (LOAD"$",8 / LOAD"*",8)
// ----------------------------------------------------------------------------
#define DIR_ROOT           "/Pi16"
#define DIR_GAMES          DIR_ROOT "/games"
#define DIR_DISKS          DIR_ROOT "/disks"
#define DIR_ROMS           DIR_ROOT "/rom"
#define DIR_ROMS_ALT       "/c16/rom"              // older layout, tried when DIR_ROMS has no ROMs

#define MENU_MAX_FILES     128                     // max entries shown per folder
#define MENU_NAME_LEN      60                      // max file name length (including extension)
#define DEFAULT_CTRL_MODE  2                       // 0 = joystick ports, 1 = cursor keys + SPACE, 2 = both
#define BOOT_TO_MENU       1                       // 1 = show the main menu at power-up, 0 = start BASIC directly

// Frames of "turbo" (no pacing, no audio) used to skip the boot sequence
#define BOOT_FRAMES        150
