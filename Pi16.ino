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
 *  Pi16 - Commodore 16 emulator for Raspberry Pi Pico (RP2040) - Arduino IDE
 *
 *  Board: Raspberry Pi Pico (earlephilhower arduino-pico core)
 *  Tools -> CPU Speed: 300 MHz (overclock), Optimize: -O3 (Fast), USB Stack: any
 *  Libraries: TFT_eSPI, SD / LittleFS / I2S (built into the core)
 *
 *  Core 0 : 8501 CPU + TED + sound generation + I2S output (audio clock paces the emulation)
 *  Core 1 : palette conversion and SPI/DMA flush of the frame to the ILI9341  
 */

#include <Arduino.h>
#include <I2S.h>
#include "config.h"
#include "c16.h"
#include "ted.h"
#include "display.h"
#include "storage.h"
#include "disk.h"
#include "ps2kbd.h"
#include "input.h"
#include "menu.h"
#include "overclock.h"
#include <strings.h>

#ifdef PIC16_DEBUG
extern uint32_t dbgFD30, dbgFF08, dbgIrqAck;
extern uint8_t  dbgLastRow;
void tedDebugPrint();

static void dumpScreen() {
  Serial.println("--- SCREEN RAM $0C00 (screen codes -> ASCII) ---");
  for (int r = 0; r < 25; r++) {
    char line[41];
    for (int c = 0; c < 40; c++) {
      uint8_t v = c16Ram[(0x0C00 + r * 40 + c) & c16RamMask] & 0x7F;
      line[c] = v == 0 ? '@' : (v <= 26 ? 'A' + v - 1 : ((v >= 32 && v < 64) ? v : '.'));
    }
    line[40] = 0;
    Serial.printf("%02d|%s|\n", r, line);
  }
  Serial.println("--- raw row 22/23/24, first 12 codes ---");
  for (int r = 22; r < 25; r++) {
    Serial.printf("row%d:", r);
    for (int c = 0; c < 12; c++) Serial.printf(" %02X", c16Ram[(0x0C00 + r * 40 + c) & c16RamMask]);
    Serial.println();
  }
}
#endif

static I2S i2s(OUTPUT);
static bool audioOk = false;

static const uint32_t FRAME_US = (uint32_t)(1000000ULL * TICKS_PER_FRAME / TICK_HZ);

enum JobKind { JOB_NONE, JOB_PRG, JOB_D64BOOT };
static struct { JobKind kind; char path[96]; } job = {JOB_NONE, ""};
static bool machineRunning = false;
static int turboFrames = 0;
static int16_t audioTmp[AUDIO_BUF_MAX];

// ---------------------------------------------------------------------------
static void say(const char* l1, const char* l2 = nullptr) {
  tft.fillScreen(TFT_BLACK);
  tft.setTextFont(1); tft.setTextSize(2);
  tft.setTextColor(TFT_CYAN, TFT_BLACK);
  tft.setCursor(8, 60);  tft.print(l1);
  if (l2) { tft.setTextSize(1); tft.setTextColor(TFT_WHITE, TFT_BLACK); tft.setCursor(8, 100); tft.print(l2); }
}

static void audioWrite(const int16_t* s, int n) {
  for (int i = 0; i < n; i++) i2s.write16(s[i], s[i]);   // mono -> L + R (blocks when the DMA buffers are full)
}

static void audioSilence(int n) {
  for (int i = 0; i < n; i++) i2s.write16(0, 0);
}

static void startMachine(bool fullReset = true) {
  if (fullReset) c16Reset();
  turboFrames = BOOT_FRAMES;
}

static bool isD64(const char* p) {
  int l = strlen(p);
  return l > 4 && strcasecmp(p + l - 4, ".d64") == 0;
}

static bool ram64 = false;

// Selects 16 KB or 64 KB RAM. Core 1 must be paused (called from runMenu only).
static void applyRam(bool want64) {
  if (want64 == ram64) return;
  c16SetRam(displaySetRam64(want64));
  ram64 = want64;
}

// Opens the main menu (blocking) and applies the choice. Disk mount/eject happens inside the menu.
static void runMenu() {
  if (audioOk) audioSilence(2048);
  displayPause();
  MenuResult r = menuRun(machineRunning);
  switch (r.act) {
    case MA_BASIC:
      job.kind = JOB_NONE;
      applyRam(gMemMode == 2);
      startMachine(true); machineRunning = true;
      break;
    case MA_GAME:
      if (isD64(r.path)) {
        if (!diskMount(r.path)) break;                 // mount failed: stay where we were
        job.kind = JOB_D64BOOT;
        applyRam(gMemMode == 2);
      } else {
        strncpy(job.path, r.path, sizeof(job.path) - 1); job.path[sizeof(job.path) - 1] = 0;
        job.kind = JOB_PRG;
        uint16_t st = 0; uint32_t en = 0;
        bool big = prgInfo(r.path, &st, &en) && en > RAM16_SIZE;      // does not fit in 16 KB
        applyRam(gMemMode == 2 || (gMemMode == 0 && big));
#ifdef PIC16_DEBUG
        Serial.printf("PRG %04X-%05X  RAM=%s\n", st, (unsigned)en, ram64 ? "64K" : "16K");
#endif
      }
      startMachine(true); machineRunning = true;
      break;
    default: break;                                    // MA_RESUME
  }
  if (machineRunning) displayResume();
}

// ---------------------------------------------------------------------------
void setup() {
  bool ocOk = overclockInit();                       // first: all peripherals derive from the final clock
#ifdef PIC16_DEBUG
  Serial.begin(115200);
  if (!ocOk) Serial.println("WARNING: requested CPU_KHZ not reachable, running at the default clock");
#endif
  (void)ocOk;
  tedInit();
  displayInit();
  say("PiC16", "Starting...");

  bool st = storageInit();
  if (!st) { say("No storage", "Insert SD card or upload LittleFS"); }
  while (!loadRoms()) {
    say("ROMs missing", "Put basic.rom + kernal.rom (16K each) in /c16/rom/ (SD or LittleFS)");
    delay(1500);
    storageInit();
  }

  ps2Init();
  inputInit();

  i2s.setBCLK(PIN_I2S_BCLK);
  i2s.setDATA(PIN_I2S_DOUT);
  i2s.setBitsPerSample(16);
  i2s.setBuffers(6, 256);
  audioOk = i2s.begin(AUDIO_RATE);

#ifdef PIC16_DEBUG
  overclockReport();
#endif
#if BOOT_TO_MENU
  while (!machineRunning) runMenu();                   // power-up menu: BASIC / GAMES / DISKS
#else
  startMachine(true); machineRunning = true; displayResume();
#endif
}

void loop() {
  uint32_t t0 = micros();
  static bool skip = false;
#ifdef PIC16_DEBUG
  static uint32_t tDbg = 0;
  if (millis() - tDbg > 1000) {
    tDbg = millis();
    Serial.printf("irqAck=%u fd30=%u ff08=%u lastRow=%02X kb:", (unsigned)dbgIrqAck, (unsigned)dbgFD30,
                  (unsigned)dbgFF08, dbgLastRow);
    for (int i = 0; i < 8; i++) Serial.printf(" %02X", kbMatrix[i]);
    Serial.println();
    tedDebugPrint();
    ps2DebugPrint();
    Serial.printf("AUDIO ok=%d underflow=%d RAM=%s\n", audioOk, audioOk ? (int)i2s.getUnderflow() : 0, ram64 ? "64K" : "16K");
  }
  if (ps2TakeDumpRequest()) dumpScreen();
#endif

  ps2Poll();
  inputPoll();
  c16InjectTick();

  tedRenderEnabled = !skip;
  c16RunFrame();
  uint32_t emuUs = micros() - t0;

  // ---- video hand-off (skip frames if we are running behind)
  if (turboFrames > 0) {
    if ((turboFrames & 7) == 0 && tedRenderEnabled) displayPublish();
  } else if (tedRenderEnabled) {
    displayPublish();
  }
  skip = (emuUs > FRAME_US) && !skip;

  // ---- audio: this is also the real-time pacing
  int n = tedAudioTake(audioTmp, AUDIO_BUF_MAX);
  if (turboFrames > 0) {
    turboFrames--;
  } else if (audioOk) {
    audioWrite(audioTmp, n);
  } else {
    while ((micros() - t0) < FRAME_US) { }
  }

  // ---- autostart once the machine has booted
  if (turboFrames == 0 && job.kind != JOB_NONE && !c16TypingBusy()) {
    if (job.kind == JOB_PRG) {
      uint16_t st = 0, en = 0;
      if (prgLoad(job.path, &st, &en)) c16AutoStart(st, en);
    } else if (job.kind == JOB_D64BOOT) {
      c16TypeText("LOAD\"*\",8\rRUN\r");              // first PRG of the mounted disk
    }
    job.kind = JOB_NONE;
  }

  // ---- hotkeys
  if (ps2TakeResetRequest()) { job.kind = JOB_NONE; startMachine(true); }
  if (ps2TakeMenuRequest() || inputMenuButton()) {
    runMenu();
    while (inputMenuButton()) delay(10);
  }
}

// ---------------------------------------------------------------------------
//  Core 1: display flush
// ---------------------------------------------------------------------------
void setup1() { }
void loop1()  { displayFlushLoop(); }
