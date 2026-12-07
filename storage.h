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
 *  storage.h : SD card (SPI1) with LittleFS fallback
 */
#pragma once
#include <Arduino.h>
#include <FS.h>

bool     storageInit();
bool     storageHasSD();
bool     storageHasFlash();
fs::File storageOpen(const char* path);                 // SD first, then LittleFS
fs::File storageOpenDir(const char* path);              // SD first, then LittleFS
bool     storageReadAll(const char* path, uint8_t* buf, size_t len);   // exact size required
bool     loadRoms();                                    // fills romBasic / romKernal
