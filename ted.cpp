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
 *  ted.cpp : TED emulation (line-based renderer, cycle-counted timers, 2-voice sound)
 *
 *  Timing model: everything runs on "ticks" (half single-clock cycles).
 *    - 114 ticks per raster line, 312 lines (PAL) / 262 lines (NTSC)
 *    - the CPU consumes 1 tick/cycle at 1.77 MHz and 2 ticks/cycle at 0.89 MHz
 *    - bad lines steal BADLINE_STEAL_CYC slow cycles
 *    - audio samples are produced from the same tick counter, so video, CPU and
 *      sound stay locked together
 *  Video is rendered once per line using the register values at the end of the
 *  line (raster bars between lines work; mid-line changes are not emulated).
 */
#include <string.h>
#include <math.h>
#include "config.h"
#include "ted.h"
#include "c16.h"

#ifdef PIC16_DEBUG
uint32_t dbgRaise = 0, dbg204 = 0, dbgSndWrites = 0, dbgSndNz = 0;
extern uint32_t dbgFF08, dbgIrqAck, dbgSvc;
extern uint16_t dbgSvcPC;
#endif

volatile bool tedFrameDone = false;
bool tedRenderEnabled = true;

static uint8_t reg[0x20];
static int      raster = 0;
static int      lineTicks = 0;
static uint32_t frameCount = 0;
static int      timerAcc = 0;

// timers
static uint16_t t1Latch = 0xFFFF;
static int32_t  t1 = 0xFFFF, t2 = 0xFFFF, t3 = 0xFFFF;
static bool     t1Run = true, t2Run = false, t3Run = false;

// interrupts
static uint8_t  irqStatus = 0;

// keyboard/joystick latch ($FF08)
static uint8_t  selFF08 = 0xFF;          // last value written to $FF08 (joystick selector)

// current line state
static bool     lineDisp = false;
static int      rowLoaded = -1;
static uint8_t  rowCode[40], rowAttr[40];
static uint8_t  lineBuf[336];
static bool     flashOn = false;

// frame buffers
static uint8_t* fbTarget = nullptr;
static uint8_t* rowBorderTarget = nullptr;

// ---------------------------------------------------------------------------
//  Palette: 16 hues x 8 luminances, approximated from the TED colour wheel
// ---------------------------------------------------------------------------
static uint16_t palette565[128];
const uint16_t* tedPalette565 = palette565;

static void buildPalette() {
  // base colours at mid luminance (hue 0 = black, hue 1 = grey ramp)
  static const uint8_t base[16][3] = {
    {  0,  0,  0}, {255,255,255}, {190, 70, 70}, { 70,190,190},
    {180, 70,180}, { 70,180, 70}, { 70, 70,190}, {190,190, 70},
    {190,115, 55}, {140, 95, 25}, {135,190, 45}, {200,115,150},
    { 70,190,140}, { 95,135,225}, { 55, 55,150}, {115,220,115}
  };
  for (int h = 0; h < 16; h++) {
    float r = base[h][0], g = base[h][1], b = base[h][2];
    float y0 = 0.299f * r + 0.587f * g + 0.114f * b;
    float u = 0.492f * (b - y0), v = 0.877f * (r - y0);
    for (int l = 0; l < 8; l++) {
      float y = (h == 0) ? 0.0f : (0.02f + 0.135f * l) * 255.0f;
      float rr = y + 1.140f * v, gg = y - 0.395f * u - 0.581f * v, bb = y + 2.032f * u;
      if (h == 1) { rr = gg = bb = y; }
      rr = rr < 0 ? 0 : (rr > 255 ? 255 : rr);
      gg = gg < 0 ? 0 : (gg > 255 ? 255 : gg);
      bb = bb < 0 ? 0 : (bb > 255 ? 255 : bb);
      uint16_t c = ((uint16_t)((int)rr & 0xF8) << 8) | ((uint16_t)((int)gg & 0xFC) << 3) | ((int)bb >> 3);
      palette565[(l << 4) | h] = (c >> 8) | (c << 8);          // byte-swapped for SPI
    }
  }
}

// ---------------------------------------------------------------------------
//  Sound
// ---------------------------------------------------------------------------
struct Voice { uint32_t acc; uint32_t remain; bool out; };
static Voice    v1, v2;
static uint32_t per1 = 1024, per2 = 1024;
static uint8_t  lfsr = 0xFF;
static uint32_t sndAcc = 0, sndPending = 0;
static int16_t  audioBuf[AUDIO_BUF_MAX];
static int      audioN = 0;
static int32_t  hpX = 0, hpY = 0;

static const uint32_t STEP_FIX = (uint32_t)((((uint64_t)(CLK_SLOW_HZ / 4)) << 16) / AUDIO_RATE);

static void sndRegs() {
  per1 = 1024 - (reg[0x0E] | ((reg[0x12] & 3) << 8));
  per2 = 1024 - (reg[0x0F] | ((reg[0x10] & 3) << 8));
  if (reg[0x11] & 0x80) {                 // D/A mode: counters held in reset
    v1.acc = v2.acc = 0; v1.remain = per1; v2.remain = per2; v1.out = v2.out = false; lfsr = 0xFF;
  }
}

static inline int16_t genSample() {
  uint8_t ctl = reg[0x11];
  int vol = ctl & 0x0F; if (vol > 8) vol = 8;
  int level;
  if (ctl & 0x80) {
    level = vol;                          // D/A: output = volume register
  } else {
    v1.acc += STEP_FIX;
    while (v1.acc >= (v1.remain << 16)) { v1.acc -= v1.remain << 16; v1.remain = per1; v1.out = !v1.out; }
    v2.acc += STEP_FIX;
    while (v2.acc >= (v2.remain << 16)) {
      v2.acc -= v2.remain << 16; v2.remain = per2; v2.out = !v2.out;
      uint8_t b = ((lfsr >> 7) ^ (lfsr >> 5) ^ (lfsr >> 4) ^ (lfsr >> 1)) & 1;
      lfsr = (lfsr << 1) | b;
    }
    level = 0;
    if (ctl & 0x10) level += v1.out ? vol : 0;
    if (ctl & 0x40) level += (lfsr & 1) ? vol : 0;
    else if (ctl & 0x20) level += v2.out ? vol : 0;
  }
  int32_t x = level * AUDIO_GAIN;
  int32_t y = x - hpX + ((hpY * 252) >> 8);          // DC blocker
  hpX = x; hpY = y;
  y = y > 32767 ? 32767 : (y < -32768 ? -32768 : y);
  return (int16_t)y;
}

static void sndRun() {
  sndAcc += sndPending * (uint32_t)AUDIO_RATE;
  sndPending = 0;
  while (sndAcc >= TICK_HZ) {
    sndAcc -= TICK_HZ;
    int16_t s = genSample();
#ifdef PIC16_DEBUG
    if (s) dbgSndNz++;
#endif
    if (audioN < AUDIO_BUF_MAX) audioBuf[audioN++] = s;
  }
}

int tedAudioTake(int16_t* dst, int maxSamples) {
  int n = audioN < maxSamples ? audioN : maxSamples;
  memcpy(dst, audioBuf, n * sizeof(int16_t));
  audioN = 0;
  return n;
}

// ---------------------------------------------------------------------------
//  Interrupts and timers
// ---------------------------------------------------------------------------
static inline void updateIrq() { cpu.irqLine = (irqStatus & reg[0x0A] & 0xFE) ? 1 : 0; }
static inline void irqRaise(uint8_t bit) {
#ifdef PIC16_DEBUG
  if (bit == 0x02) dbgRaise++;
#endif
  irqStatus |= bit; updateIrq();
}

static void timersRun(int n) {
  if (t1Run) {
    t1 -= n;
    if (t1 < 0) {
      int per = (int)t1Latch + 1;
      while (t1 < 0) t1 += per;
      irqRaise(0x08);
    }
  }
  if (t2Run) { t2 -= n; if (t2 < 0) { t2 &= 0xFFFF; irqRaise(0x10); } }
  if (t3Run) { t3 -= n; if (t3 < 0) { t3 &= 0xFFFF; irqRaise(0x40); } }
}

static inline void spend(int ticks) {
  timerAcc += ticks;
  int n = timerAcc >> 1;
  timerAcc &= 1;
  if (n) timersRun(n);
  sndPending += ticks;
}

// ---------------------------------------------------------------------------
//  Video fetch helpers
// ---------------------------------------------------------------------------
// Video matrix / colour memory: follows the CPU ROM/RAM switch (VICE: cpu_romsel)
static inline uint8_t vmRead(uint16_t a) {
  if (romOn && a >= 0x8000) return a < 0xC000 ? romBasic[a - 0x8000] : romKernal[a - 0xC000];
  return c16Ram[a & c16RamMask];
}

// Character / bitmap data: ROM selection depends ONLY on $FF12 bit 2, never on the CPU ROM/RAM switch
// (VICE: video_romsel). A game running with ROM switched off still sees the ROM character set.
static inline uint8_t chRead(uint16_t a) {
  if (reg[0x12] & 4) {
    if (a < 0x8000) return 0xFF;                       // open bus
    return a < 0xC000 ? romBasic[a - 0x8000] : romKernal[a - 0xC000];
  }
  return c16Ram[a & c16RamMask];
}

// ---------------------------------------------------------------------------
//  Line renderer
// ---------------------------------------------------------------------------
static void RAMFUNC(renderLine)(int line) {
  int row;
  if (line < 224) row = line + 16;
  else if (line >= 296) row = line - 296;
  else return;

  uint8_t border = reg[0x19] & 0x7F;
  rowBorderTarget[row] = border;
  if (row < 20 || row >= 220) return;

  uint8_t* dst = fbTarget + (row - 20) * FB_W;
  bool tall = (reg[6] & 8) != 0;
  int top = tall ? 4 : 8, bot = tall ? 204 : 200;
  if (!(reg[6] & 0x10) || line < top || line >= bot) { memset(dst, border, FB_W); return; }

  uint8_t bg0 = reg[0x15] & 0x7F;
  int ys = reg[6] & 7;
  int tl = line - 1 - ys;
  if (tl < 0 || tl >= 200) { memset(dst, bg0, FB_W); goto sides; }

  {
    int trow = tl >> 3, cl = tl & 7;
    if (trow != rowLoaded) {
      uint16_t base = (reg[0x14] & 0xF8) << 8;
      for (int c = 0; c < 40; c++) {
        rowAttr[c] = vmRead(base + trow * 40 + c);
        rowCode[c] = vmRead(base + 0x400 + trow * 40 + c);
      }
      rowLoaded = trow;
    }

    bool bmm = reg[6] & 0x20, ecm = reg[6] & 0x40, mcm = reg[7] & 0x10, revOff = reg[7] & 0x80;
    if (ecm && (bmm || mcm)) { memset(dst, 0, FB_W); goto sides; }      // illegal modes: black
    int hs = reg[7] & 7;
    // 256-character mode (reverse off) and ECM align the character base to 2 KB, otherwise 1 KB (VICE)
    uint16_t chBase = (reg[0x13] & ((ecm || revOff) ? 0xF8 : 0xFC)) << 8;
    int curPos = ((reg[0x0C] & 3) << 8) | reg[0x0D];
    memset(lineBuf, bg0, sizeof(lineBuf));
    uint8_t* lb = lineBuf + hs;
    uint8_t bg1 = reg[0x16] & 0x7F, bg2 = reg[0x17] & 0x7F, bg3 = reg[0x18] & 0x7F;

    if (bmm) {
      uint16_t bmb = (reg[0x12] & 0x38) << 10;
      for (int c = 0; c < 40; c++) {
        uint8_t pat = chRead(bmb + (((trow * 40 + c) * 8 + cl) & 0x1FFF));
        uint8_t code = rowCode[c], at = rowAttr[c];
        // As in VICE: colour "1" = hue (screen byte high nibble) + luminance (colour byte bits 0-2),
        //             colour "0" = hue (screen byte low nibble)  + luminance (colour byte bits 4-6)
        uint8_t c1 = ((at & 7) << 4) | (code >> 4);
        uint8_t c0 = (at & 0x70) | (code & 0x0F);
        uint8_t* p = lb + c * 8;
        if (!mcm) {
          for (int b = 0; b < 8; b++) p[b] = (pat & (0x80 >> b)) ? c1 : c0;
        } else {
          uint8_t cols[4] = {bg0, c1, c0, bg1};
          for (int i = 0; i < 4; i++) { uint8_t k = cols[(pat >> (6 - 2 * i)) & 3]; p[2 * i] = k; p[2 * i + 1] = k; }
        }
      }
    } else {
      for (int c = 0; c < 40; c++) {
        uint8_t code = rowCode[c], at = rowAttr[c];
        uint8_t* p = lb + c * 8;
        uint8_t pat, fg = at & 0x7F, bg = bg0;
        if (ecm) {
          pat = chRead(chBase + (code & 0x3F) * 8 + cl);
          switch (code >> 6) { case 0: bg = bg0; break; case 1: bg = bg1; break; case 2: bg = bg2; break; default: bg = bg3; }
        } else {
          pat = chRead(chBase + (revOff ? code : (code & 0x7F)) * 8 + cl);
          if (mcm) {
            uint8_t f = at & 0x77;                       // colour bit 3 is the multicolour flag (VICE)
            if (at & 0x08) {
              uint8_t cols[4] = {bg0, bg1, bg2, f};
              for (int i = 0; i < 4; i++) { uint8_t k = cols[(pat >> (6 - 2 * i)) & 3]; p[2 * i] = k; p[2 * i + 1] = k; }
              continue;
            }
            fg = f;                                       // hires char inside multicolour mode
          } else {
            if ((at & 0x80) && !flashOn) pat = revOff ? 0x00 : ((code & 0x80) ? 0xFF : 0x00);   // blink: hidden phase
            else if (!revOff && (code & 0x80)) pat ^= 0xFF;                                         // hardware reverse
            if (flashOn && curPos == trow * 40 + c) pat ^= 0xFF;                                    // cursor
          }
        }
        for (int b = 0; b < 8; b++) p[b] = (pat & (0x80 >> b)) ? fg : bg;
      }
    }
    memcpy(dst, lineBuf, FB_W);
  }

sides:
  if (!(reg[7] & 8)) {                      // 38 column mode
    for (int x = 0; x < 7; x++) dst[x] = border;
    for (int x = 311; x < FB_W; x++) dst[x] = border;
  }
}

// ---------------------------------------------------------------------------
//  Line sequencing
// ---------------------------------------------------------------------------
static void RAMFUNC(startLine)() {
  int ys = reg[6] & 7;
  bool tall = (reg[6] & 8) != 0;
  int top = tall ? 4 : 8, bot = tall ? 204 : 200;
  lineDisp = (reg[6] & 0x10) && raster >= top && raster < bot;

  int cmp = ((reg[0x0A] & 1) << 8) | reg[0x0B];
#ifdef PIC16_DEBUG
  if (raster == 204) dbg204++;
#endif
  if (raster == cmp) irqRaise(0x02);

  int tl = raster - 1 - ys;
  if ((reg[6] & 0x10) && raster >= 4 && raster < 204 && tl >= 0 && tl < 200 && (tl & 7) == 0) {
    int steal = BADLINE_STEAL_CYC * 2;       // ticks
    lineTicks += steal;
    spend(steal);
  }
}

static void RAMFUNC(endLine)() {
  if (tedRenderEnabled) renderLine(raster);
  sndRun();
  raster++;
  if (raster >= TED_LINES) {
    raster = 0;
    frameCount++;
    flashOn = (frameCount >> 4) & 1;
    rowLoaded = -1;
    tedFrameDone = true;
  }
  startLine();
}

void RAMFUNC(tedAdvance)(int ticks) {
  spend(ticks);
  lineTicks += ticks;
  while (lineTicks >= TICKS_PER_LINE) {
    lineTicks -= TICKS_PER_LINE;
    endLine();
  }
}

bool RAMFUNC(tedFast)() {
  if (reg[0x13] & 2) return false;           // single clock forced
  if (!lineDisp) return true;
  return lineTicks >= ACTIVE_TICKS;
}

// ---------------------------------------------------------------------------
//  Registers
// ---------------------------------------------------------------------------
uint8_t tedRead(uint8_t r) {
  switch (r & 0x1F) {
    case 0x00: return t1 & 0xFF;
    case 0x01: return (t1 >> 8) & 0xFF;
    case 0x02: return t2 & 0xFF;
    case 0x03: return (t2 >> 8) & 0xFF;
    case 0x04: return t3 & 0xFF;
    case 0x05: return (t3 >> 8) & 0xFF;
    case 0x08: return c16KeyLatch(selFF08);
    case 0x09: return (irqStatus & 0x5E) | ((irqStatus & reg[0x0A] & 0xFE) ? 0x80 : 0) | 0x21;
    case 0x0A: return reg[0x0A] | 0xA0;
    case 0x0B: return reg[0x0B];
    case 0x0C: return reg[0x0C] | 0xFC;
    case 0x10: return reg[0x10] | 0xFC;
    case 0x12: return reg[0x12] | 0xC0;
    case 0x13: return (reg[0x13] & 0xFE) | (romOn ? 1 : 0);
    case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: return reg[r & 0x1F] | 0x80;
    case 0x1C: return ((raster >> 8) & 1) | 0xFE;
    case 0x1D: return raster & 0xFF;
    case 0x1E: return (lineTicks << 1) & 0xFF;
    case 0x1F: { int ys = reg[6] & 7; return ((raster - 1 - ys) & 7) | ((frameCount & 0xF) << 3) | 0x80; }
    default:   return reg[r & 0x1F];
  }
}

void tedWrite(uint8_t r, uint8_t v) {
  switch (r & 0x1F) {
    case 0x00: t1Latch = (t1Latch & 0xFF00) | v; t1Run = false; break;
    case 0x01: t1Latch = (t1Latch & 0x00FF) | (v << 8); t1 = t1Latch; t1Run = true; break;
    case 0x02: t2 = (t2 & 0xFF00) | v; t2Run = false; break;
    case 0x03: t2 = (t2 & 0x00FF) | (v << 8); t2Run = true; break;
    case 0x04: t3 = (t3 & 0xFF00) | v; t3Run = false; break;
    case 0x05: t3 = (t3 & 0x00FF) | (v << 8); t3Run = true; break;
    case 0x08:
#ifdef PIC16_DEBUG
      dbgFF08++;
#endif
      selFF08 = v; break;
    case 0x09:
#ifdef PIC16_DEBUG
      dbgIrqAck++;
#endif
      irqStatus &= ~(v & 0x5E); updateIrq(); break;
    case 0x0A: {
      int oldCmp = ((reg[0x0A] & 1) << 8) | reg[0x0B];
      reg[0x0A] = v; updateIrq();
      int newCmp = ((v & 1) << 8) | reg[0x0B];
      if ((v & 2) && newCmp == raster && newCmp != oldCmp) irqRaise(0x02);
      break;
    }
    case 0x0B: {
      int oldCmp = ((reg[0x0A] & 1) << 8) | reg[0x0B];
      reg[0x0B] = v;
      int newCmp = ((reg[0x0A] & 1) << 8) | v;
      if ((reg[0x0A] & 2) && newCmp == raster && newCmp != oldCmp) irqRaise(0x02);
      break;
    }
    case 0x0E: case 0x0F: case 0x10: case 0x11: case 0x12:
#ifdef PIC16_DEBUG
      dbgSndWrites++;
#endif
      sndRun(); reg[r & 0x1F] = v; sndRegs(); break;
    default: reg[r & 0x1F] = v; break;
  }
}

void tedSetTarget(uint8_t* fb, uint8_t* rowBorder) { fbTarget = fb; rowBorderTarget = rowBorder; }

void tedInit() {
  buildPalette();
}

void tedReset() {
  memset(reg, 0, sizeof(reg));
  reg[0x06] = 0x1B; reg[0x07] = 0x08;
  reg[0x12] = 0xC4; reg[0x13] = 0xD0; reg[0x14] = 0x08;
  reg[0x15] = 0x71; reg[0x19] = 0xEE;
  raster = 0; lineTicks = 0; frameCount = 0; timerAcc = 0;
  t1Latch = 0xFFFF; t1 = 0xFFFF; t1Run = true; t2Run = t3Run = false; t2 = t3 = 0xFFFF;
  irqStatus = 0; selFF08 = 0xFF; rowLoaded = -1; flashOn = false;
  v1 = {0, 1, false}; v2 = {0, 1, false}; per1 = per2 = 1024; lfsr = 0xFF;
  sndAcc = 0; sndPending = 0; audioN = 0; hpX = hpY = 0;
  tedFrameDone = false;
  cpu.irqLine = 0;
  startLine();
}

uint8_t  tedPeek(uint8_t r)     { return reg[r & 0x1F]; }
uint32_t tedFrameCount()        { return frameCount; }

#ifdef PIC16_DEBUG
void tedDebugPrint() {
  Serial.printf("pc=%04X sp=%02X fi=%d irqLine=%d st=%02X mask=%02X cmp=%02X raise=%u svc=%u svcPC=%04X vec314=%02X%02X romOn=%d dbg204=%u\n",
    cpu.pc, cpu.sp, cpu.fi, cpu.irqLine, irqStatus, reg[0x0A], reg[0x0B],
    (unsigned)dbgRaise, (unsigned)dbgSvc, dbgSvcPC, c16Ram[0x315], c16Ram[0x314], romOn, (unsigned)dbg204);
  const uint8_t* a = fbTarget + 186 * FB_W;
  Serial.printf("SND writes=%u nonzeroSamples=%u ctl=%02X f1=%03X f2=%03X vol=%d\n", (unsigned)dbgSndWrites, (unsigned)dbgSndNz, reg[0x11],
    reg[0x0E] | ((reg[0x12] & 3) << 8), reg[0x0F] | ((reg[0x10] & 3) << 8), reg[0x11] & 15);
  Serial.printf("FB186: %02X %02X %02X %02X %02X %02X %02X %02X  frame=%u\n", a[0],a[1],a[2],a[3],a[4],a[5],a[6],a[7], (unsigned)frameCount);
}
#endif
