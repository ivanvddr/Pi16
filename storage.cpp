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
#include <SPI.h>
#include <SD.h>
#include <LittleFS.h>
#include "config.h"
#include "storage.h"
#include "c16.h"

static bool sdOk = false, lfsOk = false;

bool storageInit() {
  SPI1.setRX(PIN_SD_MISO);
  SPI1.setTX(PIN_SD_MOSI);
  SPI1.setSCK(PIN_SD_SCK);
  sdOk  = SD.begin(PIN_SD_CS, SPI1);
  lfsOk = LittleFS.begin();
  return sdOk || lfsOk;
}

bool storageHasSD()    { return sdOk; }
bool storageHasFlash() { return lfsOk; }

fs::File storageOpen(const char* path) {
  if (sdOk) { fs::File f = SD.open(path, "r"); if (f && !f.isDirectory()) return f; }
  if (lfsOk) { fs::File f = LittleFS.open(path, "r"); if (f && !f.isDirectory()) return f; }
  return fs::File();
}

fs::File storageOpenDir(const char* path) {
  if (sdOk) { fs::File f = SD.open(path); if (f && f.isDirectory()) return f; }
  if (lfsOk) { fs::File f = LittleFS.open(path, "r"); if (f && f.isDirectory()) return f; }
  return fs::File();
}

bool storageReadAll(const char* path, uint8_t* buf, size_t len) {
  fs::File f = storageOpen(path);
  if (!f) return false;
  if ((size_t)f.size() != len) { f.close(); return false; }
  size_t got = 0;
  while (got < len) {
    int n = f.read(buf + got, len - got);
    if (n <= 0) break;
    got += n;
  }
  f.close();
  return got == len;
}

static bool tryRoms(const char* dir) {
  char pb[64], pk[64], pc[64];
  snprintf(pb, sizeof(pb), "%s/basic.rom", dir);
  snprintf(pk, sizeof(pk), "%s/kernal.rom", dir);
  snprintf(pc, sizeof(pc), "%s/c16.rom", dir);
  if (storageReadAll(pb, romBasic, sizeof(romBasic)) && storageReadAll(pk, romKernal, sizeof(romKernal)))
    return true;
  fs::File f = storageOpen(pc);                       // combined 32K image: BASIC + KERNAL
  if (f && f.size() == 32768) {
    bool ok = f.read(romBasic, 16384) == 16384 && f.read(romKernal, 16384) == 16384;
    f.close();
    return ok;
  }
  return false;
}

bool loadRoms() { return tryRoms(DIR_ROMS) || tryRoms(DIR_ROMS_ALT); }
