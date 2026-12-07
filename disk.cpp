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
 *  disk.cpp : D64 reader, KERNAL-level LOAD, directory listing, PRG loader
 */
#include <string.h>
#include <stdio.h>
#include "config.h"
#include "disk.h"
#include "storage.h"
#include "c16.h"

static fs::File d64f;
static bool     mounted = false;
static char     mountName[40] = "";

static int spt(int t) { return t <= 17 ? 21 : (t <= 24 ? 19 : (t <= 30 ? 18 : 17)); }

static long sectorOffset(int t, int s) {
  if (t < 1 || t > 40 || s < 0 || s >= spt(t)) return -1;
  int idx = 0;
  for (int i = 1; i < t; i++) idx += spt(i);
  return ((long)(idx + s)) * 256;
}

static bool readSector(fs::File& f, int t, int s, uint8_t* buf) {
  long off = sectorOffset(t, s);
  if (off < 0) return false;
  if (!f.seek(off)) return false;
  return f.read(buf, 256) == 256;
}

bool diskMounted() { return mounted; }
const char* diskMountedName() { return mountName; }

void diskEject() {
  if (mounted) d64f.close();
  mounted = false; mountName[0] = 0;
}

bool diskMount(const char* path) {
  diskEject();
  d64f = storageOpen(path);
  if (!d64f) return false;
  if (d64f.size() < 174848) { d64f.close(); return false; }
  mounted = true;
  const char* b = strrchr(path, '/');
  strncpy(mountName, b ? b + 1 : path, sizeof(mountName) - 1);
  mountName[sizeof(mountName) - 1] = 0;
  return true;
}

static void petToAscii(const uint8_t* src, char* dst) {
  int n = 0;
  for (int i = 0; i < 16; i++) {
    uint8_t c = src[i];
    if (c == 0xA0) break;
    if (c >= 0xC1 && c <= 0xDA) c -= 0x80;
    dst[n++] = (c >= 32 && c < 127) ? c : '?';
  }
  dst[n] = 0;
}

// Reads PRG entries of an open image
static int readDir(fs::File& f, D64Entry* out, int maxEntries) {
  uint8_t buf[256];
  int t = 18, s = 1, n = 0, guard = 0;
  while (t != 0 && guard++ < 40) {
    if (!readSector(f, t, s, buf)) break;
    for (int i = 0; i < 8; i++) {
      const uint8_t* e = buf + i * 32;
      uint8_t type = e[2];
      if ((type & 0x80) && (type & 7) == 2 && e[3] != 0) {
        if (n < maxEntries) {
          petToAscii(e + 5, out[n].name);
          out[n].blocks = e[30] | (e[31] << 8);
          out[n].track = e[3]; out[n].sector = e[4];
        }
        n++;
      }
    }
    t = buf[0]; s = buf[1];
  }
  return n < maxEntries ? n : maxEntries;
}

int d64List(const char* path, D64Entry* out, int maxEntries) {
  fs::File f = storageOpen(path);
  if (!f) return 0;
  int n = 0;
  if (f.size() >= 174848) n = readDir(f, out, maxEntries);
  f.close();
  return n;
}

// ---------------------------------------------------------------------------
static uint8_t normChar(uint8_t c) {
  if (c >= 0xC1 && c <= 0xDA) c -= 0x80;
  if (c >= 'a' && c <= 'z') c -= 32;
  return c;
}

static bool nameMatch(const uint8_t* pat, int plen, const uint8_t* name16) {
  int nlen = 16;
  while (nlen > 0 && name16[nlen - 1] == 0xA0) nlen--;
  int i = 0, j = 0;
  for (; i < plen; i++) {
    uint8_t p = pat[i];
    if (p == '*') return true;
    if (j >= nlen) return false;
    if (p != '?' && normChar(p) != normChar(name16[j])) return false;
    j++;
  }
  return j == nlen;
}

static uint16_t dirAddr, dirStart;

static void dirLine(uint16_t lineNo, const char* text, int len) {
  uint16_t link = dirAddr + 2 + 2 + len + 1;
  c16PokeRam(dirAddr++, link & 0xFF); c16PokeRam(dirAddr++, link >> 8);
  c16PokeRam(dirAddr++, lineNo & 0xFF); c16PokeRam(dirAddr++, lineNo >> 8);
  for (int i = 0; i < len; i++) c16PokeRam(dirAddr++, (uint8_t)text[i]);
  c16PokeRam(dirAddr++, 0);
}

static int buildDirectory(uint16_t addr, uint16_t* start, uint16_t* end) {
  uint8_t bam[256];
  if (!readSector(d64f, 18, 0, bam)) return 5;
  dirAddr = dirStart = addr;
  char line[40];
  int n;

  // header: 0 "DISK NAME       " ID 2A
  n = 0;
  line[n++] = 0x12; line[n++] = '"';
  for (int i = 0; i < 16; i++) { uint8_t c = bam[0x90 + i]; line[n++] = (c == 0xA0) ? ' ' : (char)(c >= 0xC1 && c <= 0xDA ? c - 0x80 : c); }
  line[n++] = '"'; line[n++] = ' ';
  line[n++] = bam[0xA2]; line[n++] = bam[0xA3]; line[n++] = ' '; line[n++] = '2'; line[n++] = 'A';
  dirLine(0, line, n);

  // files (all closed types)
  uint8_t buf[256];
  int t = 18, s = 1, guard = 0;
  static const char* tnames[5] = {"DEL", "SEQ", "PRG", "USR", "REL"};
  while (t != 0 && guard++ < 40) {
    if (!readSector(d64f, t, s, buf)) break;
    for (int i = 0; i < 8; i++) {
      const uint8_t* e = buf + i * 32;
      uint8_t type = e[2];
      if (!(type & 0x80) && type != 0) continue;   // skip scratched; include closed
      if (type == 0) continue;
      uint16_t blocks = e[30] | (e[31] << 8);
      n = 0;
      int pad = blocks < 10 ? 3 : (blocks < 100 ? 2 : (blocks < 1000 ? 1 : 0));
      while (pad--) line[n++] = ' ';
      line[n++] = '"';
      int nl = 0;
      for (int k = 0; k < 16; k++) {
        uint8_t c = e[5 + k];
        if (c == 0xA0) break;
        line[n++] = (char)(c >= 0xC1 && c <= 0xDA ? c - 0x80 : c); nl++;
      }
      line[n++] = '"';
      for (int k = nl; k < 16; k++) line[n++] = ' ';
      line[n++] = ' ';
      const char* tn = tnames[(type & 7) < 5 ? (type & 7) : 0];
      line[n++] = tn[0]; line[n++] = tn[1]; line[n++] = tn[2];
      dirLine(blocks, line, n);
    }
    t = buf[0]; s = buf[1];
  }

  int freeBlocks = 0;
  for (int tr = 1; tr <= 35; tr++) if (tr != 18) freeBlocks += bam[4 * tr];
  n = snprintf(line, sizeof(line), "BLOCKS FREE.");
  dirLine(freeBlocks, line, n);
  c16PokeRam(dirAddr++, 0); c16PokeRam(dirAddr++, 0);
  *start = dirStart; *end = dirAddr;
  return 0;
}

int diskLoadFile(const uint8_t* name, int len, bool useFileAddr, uint16_t reqAddr, uint16_t* start, uint16_t* end) {
  if (!mounted) return 5;
  if (len <= 0) return 8;
  if (name[0] == '$') return buildDirectory(useFileAddr ? 0x1001 : reqAddr, start, end);

  // strip ",P" / ",S" suffix and drive prefix "0:"
  int plen = len;
  for (int i = 0; i < len; i++) if (name[i] == ',') { plen = i; break; }
  const uint8_t* pat = name;
  if (plen >= 2 && pat[0] == '0' && pat[1] == ':') { pat += 2; plen -= 2; }
  if (plen <= 0) return 8;

  uint8_t buf[256];
  int t = 18, s = 1, guard = 0, ft = 0, fs_ = 0;
  bool found = false;
  while (t != 0 && guard++ < 40 && !found) {
    if (!readSector(d64f, t, s, buf)) return 4;
    for (int i = 0; i < 8; i++) {
      const uint8_t* e = buf + i * 32;
      uint8_t type = e[2];
      if (!(type & 0x80) || (type & 7) != 2) continue;      // PRG only
      if (nameMatch(pat, plen, e + 5)) { ft = e[3]; fs_ = e[4]; found = true; break; }
    }
    t = buf[0]; s = buf[1];
  }
  if (!found) return 4;

  uint16_t addr = 0;
  bool first = true;
  guard = 0;
  t = ft; s = fs_;
  while (t != 0 && guard++ < 800) {
    if (!readSector(d64f, t, s, buf)) return 4;
    int nt = buf[0], ns = buf[1];
    int last = (nt == 0) ? ns : 255;
    int i = 2;
    if (first) {
      uint16_t fa = buf[2] | (buf[3] << 8);
      addr = useFileAddr ? fa : reqAddr;
      *start = addr;
      i = 4; first = false;
    }
    for (; i <= last; i++) c16PokeRam(addr++, buf[i]);
    t = nt; s = ns;
  }
  *end = addr;
  return 0;
}

bool prgLoad(const char* path, uint16_t* start, uint16_t* end) {
  fs::File f = storageOpen(path);
  if (!f) return false;
  uint8_t hdr[2];
  if (f.read(hdr, 2) != 2) { f.close(); return false; }
  uint16_t addr = hdr[0] | (hdr[1] << 8);
  *start = addr;
  uint8_t buf[256];
  for (;;) {
    int n = f.read(buf, sizeof(buf));
    if (n <= 0) break;
    for (int i = 0; i < n; i++) c16PokeRam(addr++, buf[i]);
  }
  f.close();
  *end = addr;
  return true;
}

bool prgInfo(const char* path, uint16_t* start, uint32_t* endExclusive) {
  fs::File f = storageOpen(path);
  if (!f) return false;
  uint8_t hdr[2];
  bool ok = f.read(hdr, 2) == 2 && f.size() >= 2;
  if (ok) {
    *start = hdr[0] | (hdr[1] << 8);
    *endExclusive = (uint32_t)*start + (uint32_t)f.size() - 2;
  }
  f.close();
  return ok;
}
