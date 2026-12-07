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
 *  c16.h : machine glue (memory map, ROMs, keyboard matrix, joystick, hooks)
 */
#pragma once
#include <stdint.h>
#include "config.h"
#include "cpu8501.h"

extern uint8_t* c16Ram;           // 16 KB (mirrored) or 64 KB
extern uint16_t c16RamMask;       // 0x3FFF or 0xFFFF
void    c16SetRam(uint8_t* ram64);   // nullptr = internal 16 KB, else a 64 KB block (core 1 must be paused)
extern uint8_t romBasic[16384];     // $8000-$BFFF
extern uint8_t romKernal[16384];    // $C000-$FFFF
extern bool    romOn;               // ROM/RAM switch ($FF3E / $FF3F)

extern uint8_t kbMatrix[8];         // pressed keys from PS/2 (bit=0 -> pressed), indexed by row
extern uint8_t joyBits;             // bit0 up, 1 down, 2 left, 3 right, 4 fire (1 = pressed)

void    c16Reset();
void    c16RunFrame();
void    c16PokeRam(uint16_t addr, uint8_t v);
uint8_t c16KeyLatch(uint8_t ff08Written);   // used by TED on a write to $FF08

// Text injection (typed through the key matrix) and automatic start of a loaded program
void c16TypeText(const char* s);
void c16InjectTick();               // call once per frame
void c16AutoStart(uint16_t start, uint16_t end);
bool c16TypingBusy();
