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
 *  cpu8501.cpp : NMOS 6502 core (documented opcodes + the common undocumented ones)
 *  Decoded with the aaabbbcc scheme, validated with Klaus Dormann's functional test.
 */
#include "config.h"
#include "cpu8501.h"

CPU6502 cpu;

#ifdef PIC16_DEBUG
uint32_t dbgSvc = 0; uint16_t dbgSvcPC = 0;
#endif

#define RD(a)    busRead((uint16_t)(a))
#define WR(a, v) busWrite((uint16_t)(a), (uint8_t)(v))

enum { M_IZX, M_ZP, M_IMM, M_ABS, M_IZY, M_ZPX, M_ZPY, M_ABY, M_ABX };

static const uint8_t cycRd[9]  = {6, 3, 2, 4, 5, 4, 4, 4, 4};
static const uint8_t cycSt[9]  = {6, 3, 2, 4, 6, 4, 4, 5, 5};
static const uint8_t cycRmw[9] = {8, 5, 2, 6, 8, 6, 6, 7, 7};

static const uint8_t modes1[8] = {M_IZX, M_ZP, M_IMM, M_ABS, M_IZY, M_ZPX, M_ABY, M_ABX};

static bool pageCross;

static inline void setNZ(uint8_t v) { cpu.fz = (v == 0); cpu.fn = v >> 7; }

static inline uint8_t getP(uint8_t brk) {
  return cpu.fc | (cpu.fz << 1) | (cpu.fi << 2) | (cpu.fd << 3) | brk | 0x20 | (cpu.fv << 6) | (cpu.fn << 7);
}
static inline void setP(uint8_t p) {
  cpu.fc = p & 1; cpu.fz = (p >> 1) & 1; cpu.fi = (p >> 2) & 1;
  cpu.fd = (p >> 3) & 1; cpu.fv = (p >> 6) & 1; cpu.fn = p >> 7;
}
static inline void push(uint8_t v) { WR(0x100 + cpu.sp, v); cpu.sp--; }
static inline uint8_t pull() { cpu.sp++; return RD(0x100 + cpu.sp); }

void cpuReset() {
  cpu.a = cpu.x = cpu.y = 0;
  cpu.sp = 0xFD;
  setP(0x04);
  cpu.irqLine = 0;
  cpu.nmiPending = 0;
  cpu.pc = RD(0xFFFC) | (RD(0xFFFD) << 8);
}

static inline uint16_t eaCalc(int m) {
  pageCross = false;
  switch (m) {
    case M_IZX: { uint8_t z = RD(cpu.pc++) + cpu.x; return RD(z) | (RD((uint8_t)(z + 1)) << 8); }
    case M_ZP:  return RD(cpu.pc++);
    case M_IMM: return cpu.pc++;
    case M_ABS: { uint16_t a = RD(cpu.pc) | (RD(cpu.pc + 1) << 8); cpu.pc += 2; return a; }
    case M_IZY: {
      uint8_t z = RD(cpu.pc++);
      uint16_t b = RD(z) | (RD((uint8_t)(z + 1)) << 8);
      uint16_t a = b + cpu.y; pageCross = ((b ^ a) & 0xFF00) != 0; return a;
    }
    case M_ZPX: return (uint8_t)(RD(cpu.pc++) + cpu.x);
    case M_ZPY: return (uint8_t)(RD(cpu.pc++) + cpu.y);
    case M_ABY: {
      uint16_t b = RD(cpu.pc) | (RD(cpu.pc + 1) << 8); cpu.pc += 2;
      uint16_t a = b + cpu.y; pageCross = ((b ^ a) & 0xFF00) != 0; return a;
    }
    default: { // M_ABX
      uint16_t b = RD(cpu.pc) | (RD(cpu.pc + 1) << 8); cpu.pc += 2;
      uint16_t a = b + cpu.x; pageCross = ((b ^ a) & 0xFF00) != 0; return a;
    }
  }
}

static inline void doAdc(uint8_t m) {
  unsigned a = cpu.a;
  unsigned c = cpu.fc;
  unsigned bin = a + m + c;
  if (cpu.fd) {
    unsigned al = (a & 0x0F) + (m & 0x0F) + c;
    if (al >= 0x0A) al = ((al + 6) & 0x0F) + 0x10;
    unsigned sum = (a & 0xF0) + (m & 0xF0) + al;
    int ssum = (int)(int8_t)(a & 0xF0) + (int)(int8_t)(m & 0xF0) + (int)al;
    cpu.fz = ((bin & 0xFF) == 0);
    cpu.fn = (sum & 0x80) ? 1 : 0;
    cpu.fv = (ssum < -128 || ssum > 127) ? 1 : 0;
    if (sum >= 0xA0) sum += 0x60;
    cpu.fc = (sum >= 0x100) ? 1 : 0;
    cpu.a = sum & 0xFF;
  } else {
    cpu.fv = (~(a ^ m) & (a ^ bin) & 0x80) ? 1 : 0;
    cpu.fc = bin > 0xFF;
    cpu.a = bin & 0xFF;
    setNZ(cpu.a);
  }
}

static inline void doSbcFull(uint8_t m) {
  int a = cpu.a;
  int cin = cpu.fc;
  int sum = a - m - (1 - cin);
  uint8_t res = sum & 0xFF;
  cpu.fv = ((a ^ m) & (a ^ sum) & 0x80) ? 1 : 0;
  cpu.fc = (sum >= 0) ? 1 : 0;
  setNZ(res);
  if (cpu.fd) {
    int al = (a & 0x0F) - (m & 0x0F) + cin - 1;
    if (al < 0) al = ((al - 6) & 0x0F) - 0x10;
    int r = (a & 0xF0) - (m & 0xF0) + al;
    if (r < 0) r -= 0x60;
    cpu.a = r & 0xFF;
  } else {
    cpu.a = res;
  }
}

// ARR #imm (AND + ROR with special C/V flags; decimal mode as on the NMOS 6502)
static inline void doArr(uint8_t m) {
  uint8_t t = cpu.a & m;
  uint8_t t0 = t;
  t >>= 1;
  if (cpu.fc) t |= 0x80;
  setNZ(t);
  if (cpu.fd) {
    cpu.fv = ((t ^ t0) & 0x40) ? 1 : 0;
    if (((t0 & 0x0F) + (t0 & 0x01)) > 5) t = (t & 0xF0) | ((t + 6) & 0x0F);
    if (((t0 & 0xF0) + (t0 & 0x10)) > 0x50) { t = (t & 0x0F) | ((t + 0x60) & 0xF0); cpu.fc = 1; }
    else cpu.fc = 0;
  } else {
    cpu.fc = (t & 0x40) ? 1 : 0;
    cpu.fv = ((t & 0x40) ^ ((t & 0x20) << 1)) ? 1 : 0;
  }
  cpu.a = t;
}

// SHA / SHX / SHY / TAS store: value = reg & (H+1), H = high byte of the base address.
// When indexing crosses a page, the high byte of the target address becomes the stored value.
static inline void shStore(uint16_t base, uint8_t idx, uint8_t r) {
  uint16_t ea = base + idx;
  uint8_t v = r & ((base >> 8) + 1);
  if ((base ^ ea) & 0xFF00) ea = (ea & 0x00FF) | ((uint16_t)v << 8);
  WR(ea, v);
}

static inline void doCmp(uint8_t r, uint8_t m) {
  uint8_t t = r - m;
  cpu.fc = (r >= m);
  setNZ(t);
}

static inline uint8_t rmwOp(uint8_t k, uint8_t v) {
  switch (k) {
    case 0: cpu.fc = v >> 7; v <<= 1; break;
    case 1: { uint8_t c = cpu.fc; cpu.fc = v >> 7; v = (v << 1) | c; } break;
    case 2: cpu.fc = v & 1; v >>= 1; break;
    case 3: { uint8_t c = cpu.fc; cpu.fc = v & 1; v = (v >> 1) | (c << 7); } break;
    case 6: v--; break;
    default: v++; break;
  }
  setNZ(v);
  return v;
}

static inline void serviceInterrupt(uint16_t vec, uint8_t brk) {
  push(cpu.pc >> 8); push(cpu.pc & 0xFF);
  push(getP(brk));
  cpu.fi = 1;
  cpu.pc = RD(vec) | (RD(vec + 1) << 8);
}

#define BRANCH(cond) { int8_t o = (int8_t)RD(cpu.pc++); cyc = 2; \
  if (cond) { uint16_t t = cpu.pc + o; cyc += 1 + (((t ^ cpu.pc) & 0xFF00) ? 1 : 0); cpu.pc = t; } }

int RAMFUNC(cpuStep)() {
  if (cpu.nmiPending) { cpu.nmiPending = 0; serviceInterrupt(0xFFFA, 0); return 7; }
  if (cpu.irqLine && !cpu.fi) {
#ifdef PIC16_DEBUG
    dbgSvc++; dbgSvcPC = cpu.pc;
#endif
    serviceInterrupt(0xFFFE, 0); return 7;
  }

  uint8_t op = RD(cpu.pc++);
  int cyc = 2;
  uint16_t ea;
  uint8_t m;

  switch (op) {
    case 0x00: cpu.pc++; serviceInterrupt(0xFFFE, 0x10); return 7;                          // BRK
    case 0x20: { uint8_t lo = RD(cpu.pc++); push(cpu.pc >> 8); push(cpu.pc & 0xFF);
                 uint8_t hi = RD(cpu.pc); cpu.pc = lo | (hi << 8); return 6; }              // JSR
    case 0x40: { setP(pull()); uint8_t lo = pull(); uint8_t hi = pull(); cpu.pc = lo | (hi << 8); return 6; } // RTI
    case 0x60: { uint8_t lo = pull(); uint8_t hi = pull(); cpu.pc = ((hi << 8) | lo) + 1; return 6; }        // RTS
    case 0x08: push(getP(0x10)); return 3;                                                   // PHP
    case 0x28: setP(pull()); return 4;                                                       // PLP
    case 0x48: push(cpu.a); return 3;                                                        // PHA
    case 0x68: cpu.a = pull(); setNZ(cpu.a); return 4;                                       // PLA
    case 0x18: cpu.fc = 0; return 2;
    case 0x38: cpu.fc = 1; return 2;
    case 0x58: cpu.fi = 0; return 2;
    case 0x78: cpu.fi = 1; return 2;
    case 0xB8: cpu.fv = 0; return 2;
    case 0xD8: cpu.fd = 0; return 2;
    case 0xF8: cpu.fd = 1; return 2;
    case 0xAA: cpu.x = cpu.a; setNZ(cpu.x); return 2;
    case 0xA8: cpu.y = cpu.a; setNZ(cpu.y); return 2;
    case 0x8A: cpu.a = cpu.x; setNZ(cpu.a); return 2;
    case 0x98: cpu.a = cpu.y; setNZ(cpu.a); return 2;
    case 0xBA: cpu.x = cpu.sp; setNZ(cpu.x); return 2;
    case 0x9A: cpu.sp = cpu.x; return 2;
    case 0xE8: cpu.x++; setNZ(cpu.x); return 2;
    case 0xC8: cpu.y++; setNZ(cpu.y); return 2;
    case 0xCA: cpu.x--; setNZ(cpu.x); return 2;
    case 0x88: cpu.y--; setNZ(cpu.y); return 2;
    case 0xEA: return 2;
    case 0x10: BRANCH(!cpu.fn) return cyc;
    case 0x30: BRANCH(cpu.fn)  return cyc;
    case 0x50: BRANCH(!cpu.fv) return cyc;
    case 0x70: BRANCH(cpu.fv)  return cyc;
    case 0x90: BRANCH(!cpu.fc) return cyc;
    case 0xB0: BRANCH(cpu.fc)  return cyc;
    case 0xD0: BRANCH(!cpu.fz) return cyc;
    case 0xF0: BRANCH(cpu.fz)  return cyc;
    case 0x4C: cpu.pc = RD(cpu.pc) | (RD(cpu.pc + 1) << 8); return 3;
    case 0x6C: { uint16_t p = RD(cpu.pc) | (RD(cpu.pc + 1) << 8);
                 uint8_t lo = RD(p); uint8_t hi = RD((p & 0xFF00) | ((p + 1) & 0x00FF));
                 cpu.pc = lo | (hi << 8); return 5; }
    case 0x24: case 0x2C:
      ea = eaCalc(op == 0x24 ? M_ZP : M_ABS); m = RD(ea);
      cpu.fz = ((cpu.a & m) == 0); cpu.fn = m >> 7; cpu.fv = (m >> 6) & 1;
      return op == 0x24 ? 3 : 4;
    default: break;
  }

  uint8_t cc = op & 3, bbb = (op >> 2) & 7, aaa = op >> 5;

  if (cc == 1) {
    int mode = modes1[bbb];
    if (aaa == 4) {                                   // STA
      if (bbb == 2) { cpu.pc++; return 2; }           // $89 NOP #imm
      ea = eaCalc(mode); WR(ea, cpu.a); return cycSt[mode];
    }
    ea = eaCalc(mode); m = RD(ea);
    cyc = cycRd[mode] + (pageCross ? 1 : 0);
    switch (aaa) {
      case 0: cpu.a |= m; setNZ(cpu.a); break;
      case 1: cpu.a &= m; setNZ(cpu.a); break;
      case 2: cpu.a ^= m; setNZ(cpu.a); break;
      case 3: doAdc(m); break;
      case 5: cpu.a = m; setNZ(cpu.a); break;
      case 6: doCmp(cpu.a, m); break;
      default: doSbcFull(m); break;
    }
    return cyc;
  }

  if (cc == 2) {
    if (aaa <= 3) {                                   // ASL ROL LSR ROR
      if (bbb == 2) { cpu.a = rmwOp(aaa, cpu.a); return 2; }
      int mode;
      switch (bbb) { case 1: mode = M_ZP; break; case 3: mode = M_ABS; break;
                     case 5: mode = M_ZPX; break; case 7: mode = M_ABX; break; default: return 2; }  // KIL/NOP
      ea = eaCalc(mode); WR(ea, rmwOp(aaa, RD(ea))); return cycRmw[mode];
    }
    if (aaa == 4) {                                   // STX
      switch (bbb) {
        case 1: ea = eaCalc(M_ZP);  WR(ea, cpu.x); return 3;
        case 3: ea = eaCalc(M_ABS); WR(ea, cpu.x); return 4;
        case 5: ea = eaCalc(M_ZPY); WR(ea, cpu.x); return 4;
        case 0: cpu.pc++; return 2;
        case 7: { uint16_t b = RD(cpu.pc) | (RD(cpu.pc + 1) << 8); cpu.pc += 2; shStore(b, cpu.y, cpu.x); return 5; }   // SHX abs,Y
        default: return 2;
      }
    }
    if (aaa == 5) {                                   // LDX
      int mode;
      switch (bbb) { case 0: mode = M_IMM; break; case 1: mode = M_ZP; break; case 3: mode = M_ABS; break;
                     case 5: mode = M_ZPY; break; case 7: mode = M_ABY; break; default: return 2; }
      ea = eaCalc(mode); cpu.x = RD(ea); setNZ(cpu.x); return cycRd[mode] + (pageCross ? 1 : 0);
    }
    // aaa 6/7 : DEC / INC and their NOP forms
    switch (bbb) {
      case 0: cpu.pc++; return 2;
      case 1: ea = eaCalc(M_ZP);  WR(ea, rmwOp(aaa, RD(ea))); return 5;
      case 3: ea = eaCalc(M_ABS); WR(ea, rmwOp(aaa, RD(ea))); return 6;
      case 5: ea = eaCalc(M_ZPX); WR(ea, rmwOp(aaa, RD(ea))); return 6;
      case 7: ea = eaCalc(M_ABX); WR(ea, rmwOp(aaa, RD(ea))); return 7;
      default: return 2;
    }
  }

  if (cc == 0) {
    int mode;
    switch (bbb) { case 0: mode = M_IMM; break; case 1: mode = M_ZP; break; case 3: mode = M_ABS; break;
                   case 5: mode = M_ZPX; break; case 7: mode = M_ABX; break; default: return 2; }
    switch (aaa) {
      case 4:                                         // STY
        if (bbb == 1 || bbb == 3 || bbb == 5) { ea = eaCalc(mode); WR(ea, cpu.y); return cycSt[mode]; }
        if (bbb == 7) { uint16_t b = RD(cpu.pc) | (RD(cpu.pc + 1) << 8); cpu.pc += 2; shStore(b, cpu.x, cpu.y); return 5; }   // SHY abs,X
        break;
      case 5:                                         // LDY
        ea = eaCalc(mode); cpu.y = RD(ea); setNZ(cpu.y); return cycRd[mode] + (pageCross ? 1 : 0);
      case 6:                                         // CPY
        if (bbb <= 3) { ea = eaCalc(mode); doCmp(cpu.y, RD(ea)); return cycRd[mode]; }
        break;
      case 7:                                         // CPX
        if (bbb <= 3) { ea = eaCalc(mode); doCmp(cpu.x, RD(ea)); return cycRd[mode]; }
        break;
      default: break;
    }
    ea = eaCalc(mode);                                // undocumented NOPs: just skip operand
    return cycRd[mode] + (pageCross ? 1 : 0);
  }

  // cc == 3 : undocumented
  {
    int mode = modes1[bbb];
    switch (aaa) {
      case 4:                                         // SAX / ANE / SHA / TAS
        if (bbb == 2) {                               // ANE (XAA) #imm
          m = RD(cpu.pc++);
          cpu.a = (cpu.a | 0xEE) & cpu.x & m; setNZ(cpu.a);
          return 2;
        }
        if (bbb == 0 || bbb == 1 || bbb == 3) { ea = eaCalc(mode); WR(ea, cpu.a & cpu.x); return cycSt[mode]; }
        if (bbb == 5) { ea = eaCalc(M_ZPY); WR(ea, cpu.a & cpu.x); return 4; }
        if (bbb == 4) {                               // SHA (zp),Y
          uint8_t z = RD(cpu.pc++);
          uint16_t b = RD(z) | (RD((uint8_t)(z + 1)) << 8);
          shStore(b, cpu.y, cpu.a & cpu.x);
          return 6;
        }
        {                                             // bbb 6: TAS abs,Y   bbb 7: SHA abs,Y
          uint16_t b = RD(cpu.pc) | (RD(cpu.pc + 1) << 8); cpu.pc += 2;
          if (bbb == 6) cpu.sp = cpu.a & cpu.x;
          shStore(b, cpu.y, cpu.a & cpu.x);
          return 5;
        }
      case 5:                                         // LAX / LAS
        if (op == 0xBB) {                             // LAS abs,Y : A = X = SP = mem & SP
          uint16_t b = RD(cpu.pc) | (RD(cpu.pc + 1) << 8); cpu.pc += 2;
          uint16_t a2 = b + cpu.y;
          m = RD(a2) & cpu.sp;
          cpu.a = cpu.x = cpu.sp = m; setNZ(m);
          return 4 + (((b ^ a2) & 0xFF00) ? 1 : 0);
        }
        if (bbb == 2) { m = RD(cpu.pc++); cpu.a = cpu.x = (cpu.a | 0xEE) & m; setNZ(cpu.a); return 2; }   // LXA #imm
        if (bbb == 5) mode = M_ZPY;
        if (bbb == 7) mode = M_ABY;
        ea = eaCalc(mode); m = RD(ea); cpu.a = cpu.x = m; setNZ(m);
        return cycRd[mode] + (pageCross ? 1 : 0);
      default: break;
    }
    if (bbb == 2) {                                   // immediates
      m = RD(cpu.pc++);
      switch (op) {
        case 0x0B: case 0x2B: cpu.a &= m; setNZ(cpu.a); cpu.fc = cpu.fn; break;            // ANC
        case 0x4B: cpu.a &= m; cpu.fc = cpu.a & 1; cpu.a >>= 1; setNZ(cpu.a); break;       // ALR
        case 0xCB: { uint8_t t = cpu.a & cpu.x; cpu.fc = (t >= m); cpu.x = t - m; setNZ(cpu.x); } break;   // SBX
        case 0x6B: doArr(m); break;                                                        // ARR
        case 0xEB: doSbcFull(m); break;                                                    // SBC (undoc)
        default: break;
      }
      return 2;
    }
    ea = eaCalc(mode);
    m = rmwOp(aaa, RD(ea));
    WR(ea, m);
    switch (aaa) {
      case 0: cpu.a |= m; setNZ(cpu.a); break;        // SLO
      case 1: cpu.a &= m; setNZ(cpu.a); break;        // RLA
      case 2: cpu.a ^= m; setNZ(cpu.a); break;        // SRE
      case 3: doAdc(m); break;                        // RRA
      case 6: doCmp(cpu.a, m); break;                 // DCP
      default: doSbcFull(m); break;                   // ISB
    }
    return cycRmw[mode];
  }
}
