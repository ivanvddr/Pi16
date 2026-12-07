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
 */
#include <Arduino.h>
#include <string.h>
#include "config.h"
#include "ps2kbd.h"
#include "c16.h"
#include "c16keys.h"

// ---------------------------------------------------------------------------
//  Low level receiver (interrupt on the falling clock edge)
//  Every frame is validated (start bit, odd parity, stop bit). A frame that stalls for more
//  than PS2_RESYNC_US is abandoned, so a missed edge can only damage one byte, not the stream.
// ---------------------------------------------------------------------------
#define PS2_RESYNC_US   300      // bit period is 60..100 us: a longer pause inside a frame = lost edge
#define PS2_MIN_EDGE_US 25       // real clock edges are >= 60 us apart: anything closer is a glitch
#define PS2_STUCK_MS    1200     // typematic delay is at most 1 s

static volatile uint8_t  rxBuf[64];
static volatile uint8_t  rxHead = 0, rxTail = 0;
static volatile uint8_t  bitCount = 0, shiftReg = 0, parityBit = 0;
static volatile uint32_t lastEdge = 0;

uint32_t dbgPs2Par = 0, dbgPs2Stop = 0, dbgPs2Tmo = 0, dbgPs2Ovf = 0, dbgPs2Wd = 0, dbgPs2Glitch = 0;

static void RAMFUNC(ps2Isr)() {
  uint32_t now = micros();
  // Glitch filter (EMI from the fast SPI display lines can couple onto the PS/2 wires):
  //  - the clock must still be low: a pulse that is already over is noise
  //  - edges closer than PS2_MIN_EDGE_US to the previous accepted one are ringing / noise
  if (digitalRead(PS2_CLOCK_PIN)) { dbgPs2Glitch++; return; }
  if ((now - lastEdge) < PS2_MIN_EDGE_US) { dbgPs2Glitch++; return; }
  if (bitCount != 0 && (now - lastEdge) > PS2_RESYNC_US) { dbgPs2Tmo++; bitCount = 0; }
  lastEdge = now;
  uint8_t d = (digitalRead(PS2_DATA_PIN) + digitalRead(PS2_DATA_PIN) + digitalRead(PS2_DATA_PIN)) >= 2;  // majority of 3
  if (bitCount == 0) {
    if (d == 0) { bitCount = 1; shiftReg = 0; }       // start bit
  } else if (bitCount <= 8) {
    shiftReg |= d << (bitCount - 1);
    bitCount++;
  } else if (bitCount == 9) {
    parityBit = d;
    bitCount++;
  } else {                                            // stop bit
    bool parityOk = ((__builtin_parity(shiftReg) ^ parityBit) & 1) == 1;
    if (!parityOk) dbgPs2Par++;
    else if (d != 1) dbgPs2Stop++;
    else {
      uint8_t n = (rxHead + 1) & 63;
      if (n != rxTail) { rxBuf[rxHead] = shiftReg; rxHead = n; } else dbgPs2Ovf++;
    }
    bitCount = 0;
  }
}

void ps2Init() {
  pinMode(PS2_CLOCK_PIN, INPUT_PULLUP);
  pinMode(PS2_DATA_PIN, INPUT_PULLUP);
  attachInterrupt(PS2_CLOCK_PIN, ps2Isr, FALLING);
}

// ---------------------------------------------------------------------------
//  Key map: PC scan code (0x100 = E0 prefix) -> C16 key. flags: 1 = also press SHIFT
// ---------------------------------------------------------------------------
struct KeyMap { uint16_t sc; uint8_t key; uint8_t flags; };
static const KeyMap kmap[] = {
  {0x1C,K_A,0},{0x32,K_B,0},{0x21,K_C,0},{0x23,K_D,0},{0x24,K_E,0},{0x2B,K_F,0},{0x34,K_G,0},
  {0x33,K_H,0},{0x43,K_I,0},{0x3B,K_J,0},{0x42,K_K,0},{0x4B,K_L,0},{0x3A,K_M,0},{0x31,K_N,0},
  {0x44,K_O,0},{0x4D,K_P,0},{0x15,K_Q,0},{0x2D,K_R,0},{0x1B,K_S,0},{0x2C,K_T,0},{0x3C,K_U,0},
  {0x2A,K_V,0},{0x1D,K_W,0},{0x22,K_X,0},{0x35,K_Y,0},{0x1A,K_Z,0},
  {0x16,K_1,0},{0x1E,K_2,0},{0x26,K_3,0},{0x25,K_4,0},{0x2E,K_5,0},{0x36,K_6,0},{0x3D,K_7,0},
  {0x3E,K_8,0},{0x46,K_9,0},{0x45,K_0,0},
  {0x29,K_SPACE,0},{0x5A,K_RETURN,0},{0x15A,K_RETURN,0},{0x66,K_DEL,0},{0x171,K_DEL,0},
  {0x170,K_DEL,1},                      // Insert -> INST (SHIFT+DEL)
  {0x76,K_STOP,0},                      // Esc -> RUN/STOP
  {0x0D,K_ESC,0},                       // Tab -> ESC
  {0x12,K_SHIFT,0},{0x59,K_SHIFT,0},
  {0x14,K_CTRL,0},{0x114,K_CTRL,0},
  {0x11,K_CBM,0},{0x111,K_CBM,0},       // Alt -> Commodore key
  {0x41,K_COMMA,0},{0x49,K_PERIOD,0},{0x4A,K_SLASH,0},{0x4C,K_SEMI,0},
  {0x4E,K_MINUS,0},{0x55,K_EQUAL,0},{0x52,K_7,1},   // ' -> SHIFT+7
  {0x5D,K_STAR,0},{0x0E,K_POUND,0},{0x54,K_AT,0},{0x5B,K_PLUS,0},
  {0x05,K_F1,0},{0x06,K_F2,0},{0x04,K_F3,0},{0x0C,K_HELP,0},
  {0x175,K_UP,0},{0x172,K_DOWN,0},{0x16B,K_LEFT,0},{0x174,K_RIGHT,0},{0x16C,K_HOME,0},
};
static const int NKEYS = sizeof(kmap) / sizeof(kmap[0]);
static bool kdown[NKEYS];

static uint16_t evq[16];
static uint8_t  evHead = 0, evTail = 0;
static bool     reqMenu = false, reqReset = false, reqDump = false;
static bool     gotE0 = false, gotF0 = false;
static uint32_t lastByteMs = 0;

static bool padSpace = false;
static uint8_t padKeys = 0;                 // controller as keys: bit0 up, 1 down, 2 left, 3 right, 4 fire(SPACE)

static void rebuild() {
  memset(kbMatrix, 0xFF, 8);
  if (padSpace) kbMatrix[K_SPACE >> 3] &= ~(1 << (K_SPACE & 7));
  {
    static const uint8_t pk[5] = {K_UP, K_DOWN, K_LEFT, K_RIGHT, K_SPACE};
    for (int i = 0; i < 5; i++) if (padKeys & (1 << i)) kbMatrix[pk[i] >> 3] &= ~(1 << (pk[i] & 7));
  }
  for (int i = 0; i < NKEYS; i++) {
    if (!kdown[i] || kmap[i].key == K_NONE) continue;
    uint8_t k = kmap[i].key;
    kbMatrix[k >> 3] &= ~(1 << (k & 7));
    if (kmap[i].flags & 1) kbMatrix[K_SHIFT >> 3] &= ~(1 << (K_SHIFT & 7));
  }
}

static void handleKey(uint16_t sc, bool make) {
  if (make) {
    uint8_t n = (evHead + 1) & 15;
    if (n != evTail) { evq[evHead] = sc; evHead = n; }
    if (sc == 0x09 || sc == 0x07) reqMenu = true;       // F10 / F12
    if (sc == 0x01) reqReset = true;                    // F9
    if (sc == 0x78) reqDump = true;                     // F11: debug screen dump
  }
  bool changed = false;
  for (int i = 0; i < NKEYS; i++)
    if (kmap[i].sc == sc && kdown[i] != make) { kdown[i] = make; changed = true; }
  if (!changed) return;                                 // typematic repeat or stray break: nothing to do
  rebuild();
#ifdef PIC16_DEBUG
  Serial.printf("KEY %03X %s kb:", sc, make ? "down" : "up");
  for (int i = 0; i < 8; i++) Serial.printf(" %02X", kbMatrix[i]);
  Serial.println();
#endif
}

static bool isModifierKey(int i) {
  return kmap[i].key == K_SHIFT || kmap[i].key == K_CTRL || kmap[i].key == K_CBM;
}

void ps2Poll() {
  while (rxTail != rxHead) {
    uint8_t b = rxBuf[rxTail];
    rxTail = (rxTail + 1) & 63;
    lastByteMs = millis();
    if (b == 0xE0) { gotE0 = true; continue; }
    if (b == 0xF0) { gotF0 = true; continue; }
    if (b == 0xAA || b == 0xFA || b == 0xFE || b == 0xE1) { gotE0 = gotF0 = false; continue; }
    handleKey(b | (gotE0 ? 0x100 : 0), !gotF0);
    gotE0 = gotF0 = false;
  }

  // Safety net: a held key makes the keyboard repeat its make code every ~100 ms (after at most 1 s).
  // If a non-modifier key is "down" but the keyboard has been silent for PS2_STUCK_MS, its break code
  // was lost: release it. Modifiers (Shift/Ctrl/C=) do not auto-repeat, so they are left alone.
  bool changed = false;
  if (millis() - lastByteMs > PS2_STUCK_MS) {
    for (int i = 0; i < NKEYS; i++)
      if (kdown[i] && !isModifierKey(i)) { kdown[i] = false; changed = true; }
    if (changed) { dbgPs2Wd++; rebuild(); }
  }
}

uint16_t ps2PopEvent() {
  if (evHead == evTail) return 0;
  uint16_t e = evq[evTail];
  evTail = (evTail + 1) & 15;
  return e;
}
bool ps2TakeMenuRequest()  { bool r = reqMenu;  reqMenu = false;  return r; }
bool ps2TakeResetRequest() { bool r = reqReset; reqReset = false; return r; }

void ps2SetPadSpace(bool on) { if (on != padSpace) { padSpace = on; rebuild(); } }
bool ps2TakeDumpRequest()  { bool r = reqDump;  reqDump = false;  return r; }

#ifdef PIC16_DEBUG
void ps2DebugPrint() {
  Serial.printf("PS2 errors: parity=%u stop=%u timeout=%u overflow=%u stuckRelease=%u glitchFiltered=%u\n",
    (unsigned)dbgPs2Par, (unsigned)dbgPs2Stop, (unsigned)dbgPs2Tmo, (unsigned)dbgPs2Ovf, (unsigned)dbgPs2Wd, (unsigned)dbgPs2Glitch);
}
#endif

void ps2SetPadKeys(uint8_t mask) { if (mask != padKeys) { padKeys = mask; rebuild(); } }
