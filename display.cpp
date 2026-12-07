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
 *  display.cpp : double-buffered 8-bit frame buffers, palette conversion and SPI/DMA flush on core 1
 */
#include <Arduino.h>
#include <hardware/sync.h>
#include "config.h"
#include "display.h"
#include "ted.h"

TFT_eSPI tft;

static uint8_t fb0[FB_W * FB_H];
// Second frame buffer in 16 KB mode; reused as the 64 KB RAM in 64 KB mode (display single-buffered then)
static uint8_t sharedMem[RAM64_SIZE];
static bool    doubleBuf = true;
static inline uint8_t* fbPtr(int i) { return i == 0 ? fb0 : sharedMem; }
static uint8_t borderBuf[2][SCREEN_H];
static uint16_t lineBuf16[2][FB_W * 8];

static volatile int backIdx = 0;
static volatile int pendingIdx = -1;
static volatile int showingIdx = -1;
static spin_lock_t* dispLock = nullptr;
volatile bool dispRun = false;
volatile bool core1Idle = true;

void displayInit() {
  tft.init();
  tft.setRotation(TFT_ROTATION);
  tft.fillScreen(TFT_BLACK);
#if USE_TFT_DMA
  tft.initDMA();
#endif
  dispLock = spin_lock_init(spin_lock_claim_unused(true));
  memset(fb0, 0, sizeof(fb0));
  memset(sharedMem, 0, sizeof(sharedMem));
  memset(borderBuf, 0, sizeof(borderBuf));
  backIdx = 0; pendingIdx = -1; showingIdx = -1;
  doubleBuf = true;
  tedSetTarget(fb0, borderBuf[0]);
}

void displayPublish() {
  uint32_t save = spin_lock_blocking(dispLock);
  if (!doubleBuf) {                                   // 64 KB mode: single buffer (tearing possible)
    if (showingIdx < 0) pendingIdx = 0;
    spin_unlock(dispLock, save);
    return;
  }
  int other = backIdx ^ 1;
  if (showingIdx == other || pendingIdx == other) { spin_unlock(dispLock, save); return; }
  pendingIdx = backIdx;
  backIdx = other;
  tedSetTarget(fbPtr(backIdx), borderBuf[backIdx]);
  spin_unlock(dispLock, save);
}

// Selects the memory layout. Core 1 must be paused. Returns the 64 KB block to use as RAM, or nullptr.
uint8_t* displaySetRam64(bool on) {
  uint32_t save = spin_lock_blocking(dispLock);
  doubleBuf = !on;
  backIdx = 0; pendingIdx = -1; showingIdx = -1;
  spin_unlock(dispLock, save);
  tedSetTarget(fb0, borderBuf[0]);
  return on ? sharedMem : nullptr;
}

static void flush(int idx) {
  const uint8_t* fb = fbPtr(idx);
  const uint8_t* bb = borderBuf[idx];
  const uint16_t* pal = tedPalette565;
  tft.startWrite();
  tft.setAddrWindow(0, 0, FB_W, SCREEN_H);
  int cur = 0;
  for (int y0 = 0; y0 < SCREEN_H; y0 += 8) {
    uint16_t* d = lineBuf16[cur];
    for (int r = 0; r < 8; r++) {
      int y = y0 + r;
      if (y < 20 || y >= 220) {
        uint16_t c = pal[bb[y] & 0x7F];
        for (int x = 0; x < FB_W; x++) d[x] = c;
      } else {
        const uint8_t* s = fb + (y - 20) * FB_W;
        for (int x = 0; x < FB_W; x++) d[x] = pal[s[x]];
      }
      d += FB_W;
    }
#if USE_TFT_DMA
    tft.pushPixelsDMA(lineBuf16[cur], FB_W * 8);
#else
    tft.pushPixels(lineBuf16[cur], FB_W * 8);
#endif
    cur ^= 1;
  }
#if USE_TFT_DMA
  tft.dmaWait();
#endif
  tft.endWrite();
}

void displayFlushLoop() {
  if (!dispRun) { core1Idle = true; delay(1); return; }
  core1Idle = false;
  uint32_t save = spin_lock_blocking(dispLock);
  int p = pendingIdx;
  if (p < 0) { spin_unlock(dispLock, save); delayMicroseconds(300); return; }
  pendingIdx = -1;
  showingIdx = p;
  spin_unlock(dispLock, save);
  flush(p);
  save = spin_lock_blocking(dispLock);
  showingIdx = -1;
  spin_unlock(dispLock, save);
}

void displayPause() {
  dispRun = false;
  while (!core1Idle) delay(1);
  delay(2);
}

void displayResume() {
  tft.fillScreen(TFT_BLACK);
  uint32_t save = spin_lock_blocking(dispLock);
  pendingIdx = -1; showingIdx = -1;
  spin_unlock(dispLock, save);
  dispRun = true;
}

// Scratch RAM for menus (JPG previews): frame buffer 0, which is never RAM. Only valid while core 1 is
// paused; the machine redraws it completely after displayResume().
uint8_t* displayScratch(size_t* size) {
  *size = sizeof(fb0);
  return fb0;
}
