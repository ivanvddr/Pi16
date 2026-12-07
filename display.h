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
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <TFT_eSPI.h>

extern TFT_eSPI tft;
extern volatile bool dispRun;      // core1 flushes frames only while true
extern volatile bool core1Idle;

void displayInit();
void displayPublish();             // core0: hand the finished frame to core1 (may drop it)
void displayFlushLoop();           // core1: call from loop1()
void displayPause();               // core0: stop core1 and wait until it is idle (before using tft)
void displayResume();
uint8_t* displaySetRam64(bool on);        // core 1 paused; returns the 64 KB RAM block (or nullptr for 16 KB)
uint8_t* displayScratch(size_t* size);   // 64000 bytes of scratch RAM, valid while core 1 is paused
