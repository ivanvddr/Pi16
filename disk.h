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
 * disk.h : D64 images and PRG files (SD / LittleFS) + KERNAL LOAD emulation
 */
#pragma once
#include <stdint.h>

struct D64Entry { char name[17]; uint16_t blocks; uint8_t track, sector; };

bool diskMount(const char* path);           // mounts a .d64 (keeps the file open)
void diskEject();
bool diskMounted();
const char* diskMountedName();

// Lists PRG files of a D64 (without mounting it permanently). Returns the entry count.
int  d64List(const char* path, D64Entry* out, int maxEntries);

// Loads a file from the mounted disk straight into RAM.
//   name/len: PETSCII name ("$" = directory listing, "*" = first PRG, ? and * wildcards)
//   useFileAddr: true -> use the 2-byte address in the file, false -> use reqAddr
// returns 0 on success or a KERNAL error code (4 = file not found, 5 = device not present, 8 = missing name)
int  diskLoadFile(const uint8_t* name, int len, bool useFileAddr, uint16_t reqAddr, uint16_t* start, uint16_t* end);

// Loads a plain .prg from storage into RAM. Returns false on error.
bool prgLoad(const char* path, uint16_t* start, uint16_t* end);

// Start address and end address (exclusive, may exceed 0xFFFF) of a .prg without loading it
bool prgInfo(const char* path, uint16_t* start, uint32_t* endExclusive);
