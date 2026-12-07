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
 *  ted.h : MOS 7360/8360 TED - video, timers, IRQ and 2-voice sound
 */
#pragma once
#include <stdint.h>
#include "config.h"

void     tedInit();
void     tedReset();
uint8_t  tedRead(uint8_t r);
void     tedWrite(uint8_t r, uint8_t v);
void     tedAdvance(int ticks);
bool     tedFast();                       // true while the CPU runs at 1.77 MHz

extern volatile bool tedFrameDone;
extern bool          tedRenderEnabled;    // set to false to skip pixel generation (frame skip)

// Frame buffers (set by the display module)
void     tedSetTarget(uint8_t* fb, uint8_t* rowBorder);
extern const uint16_t* tedPalette565;     // 128 entries, byte-swapped for SPI

// Audio: copies the samples generated since the last call (mono, int16). Returns count.
int      tedAudioTake(int16_t* dst, int maxSamples);

uint8_t  tedPeek(uint8_t r);
uint32_t tedFrameCount();
