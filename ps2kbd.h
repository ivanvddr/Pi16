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
 *  ps2kbd.h : PS/2 keyboard (scan code set 2) -> C16 key matrix
 */
#pragma once
#include <stdint.h>

void     ps2Init();
void     ps2Poll();                 // call every frame: decodes bytes, updates kbMatrix
uint16_t ps2PopEvent();             // make events for the menu (0x100 | code for E0 keys), 0 = none
bool     ps2TakeMenuRequest();      // F10 / F12
bool     ps2TakeResetRequest();     // F9
bool     ps2TakeDumpRequest();      // F11 (debug)
void     ps2SetPadSpace(bool on);   // SPACE button of the controller
void     ps2SetPadKeys(uint8_t mask); // controller as cursor keys: bit0 up,1 down,2 left,3 right,4 fire=SPACE

// scan codes (menu navigation)
#define SC_ENTER  0x5A
#define SC_ESC    0x76
#define SC_UP     0x175
#define SC_DOWN   0x172
#define SC_LEFT   0x16B
#define SC_RIGHT  0x174
#define SC_PGUP   0x17D
#define SC_PGDN   0x17A

#ifdef PIC16_DEBUG
void ps2DebugPrint();
#endif
