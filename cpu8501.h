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
 *  cpu8501.h : MOS 8501 (6502 core + I/O port at $00/$01) for Pi16
 */
#pragma once
#include <stdint.h>

struct CPU6502 {
  uint16_t pc;
  uint8_t  a, x, y, sp;
  uint8_t  fc, fz, fi, fd, fv, fn;     // flags as 0/1
  uint8_t  irqLine;                    // level driven by the TED
  uint8_t  nmiPending;
};

extern CPU6502 cpu;

void cpuReset();
int  cpuStep();                        // executes one instruction (or interrupt entry), returns cycles

// Bus, implemented by the machine (c16.cpp)
uint8_t busRead(uint16_t a);
void    busWrite(uint16_t a, uint8_t v);
