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
void inputInit();
void inputPoll();                 // updates joyBits and the SPACE key
bool inputMenuButton();           // menu button currently pressed
// raw directional state for the menu (1 = pressed): bit0 up, 1 down, 2 left, 3 right, 4 fire
uint8_t inputRaw();

// Controller mode: what the 5-way switch drives
enum { CTRL_JOY = 0, CTRL_KEYS = 1, CTRL_BOTH = 2 };
void    inputSetMode(uint8_t m);
uint8_t inputGetMode();
