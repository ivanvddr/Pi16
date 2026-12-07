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
 *  menu.h : main menu, games browser (with JPG previews) and disk manager
 *  Look & feel follows Pi64: blue background, cyan text, white '>' cursor.
 */
#pragma once
#include <stdint.h>

enum MenuAct {
  MA_RESUME,       // back to the running machine
  MA_BASIC,        // cold start into BASIC
  MA_GAME          // start 'path' (.prg or .d64) automatically
};

struct MenuResult {
  MenuAct act;
  char    path[96];
};

// Blocking. The caller must pause core 1 first (displayPause()).
// 'running' = the machine is already running (adds the RESUME entry, MENU button goes back).
// Disk mounting/ejecting is done inside the menu (it does not reset the machine).
MenuResult menuRun(bool running);

// Memory mode chosen in SETTINGS: 0 = AUTO, 1 = 16 KB, 2 = 64 KB
extern uint8_t gMemMode;
