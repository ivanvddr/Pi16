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
 * c16.cpp : memory map, I/O, keyboard/joystick, KERNAL LOAD hooks, main frame loop
 */

#include <string.h>
#include <stdio.h>
#include "config.h"
#include "c16.h"
#include "c16keys.h"
#include "ted.h"
#include "disk.h"

static uint8_t ram16[RAM16_SIZE];
uint8_t*  c16Ram = ram16;
uint16_t  c16RamMask = RAM16_SIZE - 1;

void c16SetRam(uint8_t* ram64) {
  if (ram64) { c16Ram = ram64; c16RamMask = RAM64_SIZE - 1; }
  else       { c16Ram = ram16; c16RamMask = RAM16_SIZE - 1; }
}
uint8_t romBasic[16384];
uint8_t romKernal[16384];
bool    romOn = true;

uint8_t kbMatrix[8] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
static uint8_t injMatrix[8] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
uint8_t joyBits = 0;

#ifdef PIC16_DEBUG
uint32_t dbgFD30 = 0, dbgFF08 = 0, dbgIrqAck = 0;
uint8_t  dbgLastRow = 0xFF;
#endif

static uint8_t kbRowSel = 0xFF;
static uint8_t portDDR = 0, portData = 0;

// ---------------------------------------------------------------------------
//  Keyboard / joystick latch
// ---------------------------------------------------------------------------
uint8_t c16KeyLatch(uint8_t v) {
  uint8_t r = 0xFF;
  for (int i = 0; i < 8; i++)
    if (!(kbRowSel & (1 << i))) r &= kbMatrix[i] & injMatrix[i];
  if (!(v & 0x04)) {                       // joystick port 1 (fire on bit 6)
    r &= ~(joyBits & 0x0F);
    if (joyBits & 0x10) r &= ~0x40;
  }
  if (!(v & 0x02)) {                       // joystick port 2 (fire on bit 7)
    r &= ~(joyBits & 0x0F);
    if (joyBits & 0x10) r &= ~0x80;
  }
  return r;
}

// ---------------------------------------------------------------------------
//  Bus
// ---------------------------------------------------------------------------
static inline uint8_t portRead() { return (portData & portDDR) | (0xFF & ~portDDR); }

static uint8_t ioRead(uint16_t a) {
  if ((a & 0xFFF0) == 0xFD30) return kbRowSel;
  return 0xFF;
}

// Memory map:
//   $0000-$7FFF  RAM
//   $8000-$BFFF  BASIC ROM or RAM          (ROM/RAM switch: write $FF3E = ROM, $FF3F = RAM)
//   $C000-$FCFF  KERNAL ROM or RAM
//   $FD00-$FEFF  I/O (always)
//   $FF00-$FF1F  TED registers (always)
//   $FF20-$FFFF  KERNAL ROM or RAM  -> with RAM selected the vectors at $FFFA-$FFFF are RAM too,
//                so a program running with ROM off supplies its own IRQ/BRK/NMI/reset vectors.
//   $FF3E/$FF3F  write = ROM/RAM switch (never reaches RAM); read = ROM byte (ROM on) or $FF
uint8_t RAMFUNC(busRead)(uint16_t a) {
  if (a < 0x8000) {
    if (a >= 2) return c16Ram[a & c16RamMask];
    return a == 0 ? portDDR : portRead();
  }
  if (a < 0xC000) return romOn ? romBasic[a - 0x8000] : c16Ram[a & c16RamMask];
  if (a < 0xFD00) return romOn ? romKernal[a - 0xC000] : c16Ram[a & c16RamMask];
  if (a < 0xFF00) return ioRead(a);
  if (a < 0xFF20) return tedRead(a & 0x1F);
  if (a == 0xFF3E || a == 0xFF3F) return romOn ? romKernal[a - 0xC000] : 0xFF;
  return romOn ? romKernal[a - 0xC000] : c16Ram[a & c16RamMask];
}

void RAMFUNC(busWrite)(uint16_t a, uint8_t v) {
  if (a < 0xFD00) {
    if (a >= 2) c16Ram[a & c16RamMask] = v;
    else if (a == 0) portDDR = v;
    else portData = v;
    return;
  }
  if (a < 0xFF00) {
    if ((a & 0xFFF0) == 0xFD30) {                      // 6529 keyboard row latch
#ifdef PIC16_DEBUG
      dbgFD30++; dbgLastRow = v;
#endif
      kbRowSel = v;
    }
    return;                                            // $FDD0.. ROM bank select ignored
  }
  if (a < 0xFF20) { tedWrite(a & 0x1F, v); return; }
  if (a == 0xFF3E) { romOn = true; return; }
  if (a == 0xFF3F) { romOn = false; return; }
  c16Ram[a & c16RamMask] = v;                          // $FF20-$FFFF writes always go to RAM
}

void c16PokeRam(uint16_t addr, uint8_t v) { c16Ram[addr & c16RamMask] = v; }

// ---------------------------------------------------------------------------
//  Typing through the key matrix
// ---------------------------------------------------------------------------
static char    tq[64];
static uint8_t tqHead = 0, tqTail = 0;
static int     tState = 0, tFrames = 0;

static bool charToKey(char c, uint8_t* key, bool* shift) {
  static const uint8_t letters[26] = {K_A,K_B,K_C,K_D,K_E,K_F,K_G,K_H,K_I,K_J,K_K,K_L,K_M,
                                      K_N,K_O,K_P,K_Q,K_R,K_S,K_T,K_U,K_V,K_W,K_X,K_Y,K_Z};
  static const uint8_t digits[10]  = {K_0,K_1,K_2,K_3,K_4,K_5,K_6,K_7,K_8,K_9};
  *shift = false;
  if (c >= 'a' && c <= 'z') c -= 32;
  if (c >= 'A' && c <= 'Z') { *key = letters[c - 'A']; return true; }
  if (c >= '0' && c <= '9') { *key = digits[c - '0']; return true; }
  switch (c) {
    case ' ': *key = K_SPACE; return true;
    case '\r': case '\n': *key = K_RETURN; return true;
    case ',': *key = K_COMMA; return true;
    case '.': *key = K_PERIOD; return true;
    case '"': *key = K_2; *shift = true; return true;
    case '$': *key = K_4; *shift = true; return true;
    case '*': *key = K_STAR; return true;
    case '/': *key = K_SLASH; return true;
    case ':': *key = K_COLON; return true;
    case ';': *key = K_SEMI; return true;
    case '=': *key = K_EQUAL; return true;
    case '+': *key = K_PLUS; return true;
    case '-': *key = K_MINUS; return true;
  }
  return false;
}

void c16TypeText(const char* s) {
  while (*s) { uint8_t n = (tqHead + 1) & 63; if (n == tqTail) break; tq[tqHead] = *s++; tqHead = n; }
}

bool c16TypingBusy() { return tqHead != tqTail || tState != 0; }

void c16InjectTick() {
  if (tState == 1) {
    if (--tFrames <= 0) { memset(injMatrix, 0xFF, 8); tState = 2; tFrames = 3; }
  } else if (tState == 2) {
    if (--tFrames <= 0) tState = 0;
  } else if (tqHead != tqTail) {
    char c = tq[tqTail]; tqTail = (tqTail + 1) & 63;
    uint8_t k; bool sh;
    if (charToKey(c, &k, &sh)) {
      injMatrix[k >> 3] &= ~(1 << (k & 7));
      if (sh) injMatrix[K_SHIFT >> 3] &= ~(1 << (K_SHIFT & 7));
      tState = 1; tFrames = 3;
    }
  }
}

void c16AutoStart(uint16_t start, uint16_t end) {
  if (start == 0x1001) {
    // BASIC program: fix the end-of-program pointers, then type RUN
    uint8_t lo = end & 0xFF, hi = end >> 8;
    c16Ram[0x2D] = lo; c16Ram[0x2E] = hi;
    c16Ram[0x2F] = lo; c16Ram[0x30] = hi;
    c16Ram[0x31] = lo; c16Ram[0x32] = hi;
    c16TypeText("RUN\r");
  } else {
    char b[16]; snprintf(b, sizeof(b), "SYS%u\r", (unsigned)start);
    c16TypeText(b);
  }
}

// ---------------------------------------------------------------------------
//  KERNAL LOAD emulation (device 8 -> mounted D64)
// ---------------------------------------------------------------------------
static uint8_t fnBuf[40];
static int     fnLen = 0;
static uint8_t curDev = 0, curSA = 0;

static void kernalHook() {
  switch (cpu.pc) {
    case 0xFFBA:                                   // SETLFS: A=lfn X=device Y=secondary
      curDev = cpu.x; curSA = cpu.y; break;
    case 0xFFBD: {                                 // SETNAM: A=len X/Y=pointer
      fnLen = cpu.a;
      uint16_t p = cpu.x | (cpu.y << 8);
      for (int i = 0; i < fnLen && i < (int)sizeof(fnBuf); i++) fnBuf[i] = busRead(p + i);
      if (fnLen > (int)sizeof(fnBuf)) fnLen = sizeof(fnBuf);
      break;
    }
    case 0xFFD5:                                   // LOAD
      if (curDev == 8 && diskMounted()) {
        uint16_t addr = cpu.x | (cpu.y << 8), st, en;
        int err = diskLoadFile(fnBuf, fnLen, curSA != 0, addr, &st, &en);
        if (err) { cpu.fc = 1; cpu.a = err; }
        else     { cpu.fc = 0; cpu.x = en & 0xFF; cpu.y = en >> 8; }
        c16Ram[0x90] = 0;                           // clear ST
        cpu.sp++; uint8_t lo = busRead(0x100 + cpu.sp);
        cpu.sp++; uint8_t hi = busRead(0x100 + cpu.sp);
        cpu.pc = ((hi << 8) | lo) + 1;              // RTS
      }
      break;
    default: break;
  }
}

// ---------------------------------------------------------------------------
//  Reset / frame
// ---------------------------------------------------------------------------
void c16Reset() {
  memset(c16Ram, 0, (size_t)c16RamMask + 1);
  romOn = true; portDDR = 0; portData = 0; kbRowSel = 0xFF;
  memset(injMatrix, 0xFF, 8);
  tqHead = tqTail = 0; tState = 0;
  tedReset();
  cpuReset();
}

void RAMFUNC(c16RunFrame)() {
  tedFrameDone = false;
  while (!tedFrameDone) {
    if (romOn && cpu.pc >= 0xFFBA && cpu.pc <= 0xFFD5) kernalHook();   // only when the KERNAL ROM is visible
    bool fast = tedFast();
    int c = cpuStep();
    tedAdvance(fast ? c : c * 2);
  }
}
