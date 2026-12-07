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
 *  menu.cpp : main menu, games browser and disk manager (TFT_eSPI, 320x240)
 */
#include <Arduino.h>
#include <string.h>
#include <strings.h>
#include <TJpg_Decoder.h>
#include "config.h"
#include "menu.h"
#include "display.h"
#include "storage.h"
#include "disk.h"
#include "input.h"
#include "ps2kbd.h"

#if __has_include("Pi16Logo.h")
  #include "Pi16Logo.h"
  #define HAVE_LOGO 1
#endif

#define COL_BG      0xAD1A
#define COL_TEXT    TFT_CYAN
#define COL_SEL     TFT_WHITE
#define COL_ERR     TFT_RED

#define IMG_W       200
#define IMG_H       150

// ---------------------------------------------------------------------------
//  Input (joystick 5-way, PS/2 keyboard, MENU button) with auto-repeat
// ---------------------------------------------------------------------------
enum Key { KN_NONE, KN_UP, KN_DOWN, KN_LEFT, KN_RIGHT, KN_PGUP, KN_PGDN, KN_OK, KN_BACK };

static Key mapJoy(uint8_t j) {
  if (j & 1)  return KN_UP;
  if (j & 2)  return KN_DOWN;
  if (j & 4)  return KN_LEFT;
  if (j & 8)  return KN_RIGHT;
  if (j & 16) return KN_OK;
  return KN_NONE;
}

static Key getKey() {
  static uint8_t lastJ = 0;
  static bool lastM = false;
  static uint32_t tNext = 0;
  ps2Poll();
  switch (ps2PopEvent()) {
    case SC_UP:    return KN_UP;
    case SC_DOWN:  return KN_DOWN;
    case SC_LEFT:  return KN_LEFT;
    case SC_RIGHT: return KN_RIGHT;
    case SC_PGUP:  return KN_PGUP;
    case SC_PGDN:  return KN_PGDN;
    case SC_ENTER: return KN_OK;
    case SC_ESC:   return KN_BACK;
    default: break;
  }
  uint32_t now = millis();
  uint8_t j = inputRaw();
  if (j != lastJ) { lastJ = j; tNext = now + 350; if (j) return mapJoy(j); }
  else if (j && !(j & 16) && now >= tNext) { tNext = now + 110; return mapJoy(j); }
  bool m = inputMenuButton();
  if (m && !lastM) { lastM = m; return KN_BACK; }
  lastM = m;
  return KN_NONE;
}

static Key waitKey() { Key k; while ((k = getKey()) == KN_NONE) delay(5); return k; }

// ---------------------------------------------------------------------------
//  File lists (one folder at a time, shared buffer)
// ---------------------------------------------------------------------------
static char names[MENU_MAX_FILES][MENU_NAME_LEN];
static int  nNames = 0;

static bool hasExt(const char* n, const char* ext) {
  if (!ext) return false;
  int l = strlen(n), e = strlen(ext);
  return l > e && strcasecmp(n + l - e, ext) == 0;
}

static int listFiles(const char* dirPath, const char* ext1, const char* ext2) {
  nNames = 0;
  fs::File dir = storageOpenDir(dirPath);
  if (!dir) return 0;
  for (fs::File f = dir.openNextFile(); f && nNames < MENU_MAX_FILES; f = dir.openNextFile()) {
    if (f.isDirectory()) { f.close(); continue; }
    const char* nm = f.name();
    const char* b = strrchr(nm, '/');
    if (b) nm = b + 1;
    if (nm[0] != '.' && strlen(nm) < MENU_NAME_LEN && (hasExt(nm, ext1) || hasExt(nm, ext2)))
      strcpy(names[nNames++], nm);
    f.close();
  }
  dir.close();
  for (int i = 1; i < nNames; i++) {                       // insertion sort, case-insensitive
    char t[MENU_NAME_LEN]; strcpy(t, names[i]);
    int j = i - 1;
    while (j >= 0 && strcasecmp(names[j], t) > 0) { strcpy(names[j + 1], names[j]); j--; }
    strcpy(names[j + 1], t);
  }
  return nNames;
}

// file name without extension, truncated to maxChars (adds ".." when cut)
static void baseName(const char* file, char* out, int maxChars) {
  strncpy(out, file, MENU_NAME_LEN - 1); out[MENU_NAME_LEN - 1] = 0;
  char* dot = strrchr(out, '.');
  if (dot && dot != out) *dot = 0;
  if ((int)strlen(out) > maxChars) { out[maxChars - 2] = '.'; out[maxChars - 1] = '.'; out[maxChars] = 0; }
}

// ---------------------------------------------------------------------------
//  Drawing helpers
// ---------------------------------------------------------------------------
static void clearScreen() { tft.fillScreen(COL_BG); tft.setTextFont(1); }

static void drawCredits() {
  tft.setTextSize(1);
  tft.setTextColor(COL_TEXT);
  tft.setTextDatum(BR_DATUM);
  tft.drawString("@IV COMMODORE 16 emulator", 315, 235);
}

static void drawLogoBig() {
#ifdef HAVE_LOGO
  tft.setSwapBytes(true);
  tft.pushImage((320 - PI16_LOGO_W) / 2, 8, PI16_LOGO_W, PI16_LOGO_H, PI16_LOGO, 0x0000);
  tft.setSwapBytes(false);
#else
  tft.setTextColor(COL_TEXT);
  tft.setTextDatum(TC_DATUM);
  tft.setTextSize(4);
  tft.drawString("Pi16", 160, 8);
  tft.setTextSize(1);
  tft.drawString("COMMODORE 16 EMULATOR", 160, 46);
#endif
}

static void drawItem(int y, const char* text, bool selected) {
  tft.fillRect(0, y - 2, 320, 24, COL_BG);
  tft.setTextSize(2);
  tft.setTextDatum(TC_DATUM);
  if (selected) {
    tft.setTextColor(COL_SEL);
    int cursorX = (320 - (int)strlen(text) * 12) / 2 - 20;
    tft.drawString(">", cursorX, y);
    tft.drawString(text, 160, y);
  } else {
    tft.setTextColor(COL_TEXT);
    tft.drawString(text, 160, y);
  }
}

static void message(const char* l1, const char* l2, uint16_t col, uint32_t ms) {
  clearScreen();
  tft.setTextDatum(MC_DATUM);
  tft.setTextSize(2);
  tft.setTextColor(col);
  tft.drawString(l1, 160, 105);
  if (l2) { tft.setTextSize(1); tft.setTextColor(COL_TEXT); tft.drawString(l2, 160, 135); }
  uint32_t t0 = millis();
  while (millis() - t0 < ms) { if (getKey() != KN_NONE) break; delay(10); }
}

// ---------------------------------------------------------------------------
//  JPG preview (decoded from a RAM buffer, so it works on SD and LittleFS alike)
// ---------------------------------------------------------------------------
static bool tftOutput(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t* bitmap) {
  if (y >= tft.height()) return false;
  tft.setSwapBytes(true);
  tft.pushImage(x, y, w, h, bitmap);
  tft.setSwapBytes(false);
  return true;
}

static bool drawJpg(const char* path, int x, int y) {
  fs::File f = storageOpen(path);
  if (!f) return false;
  size_t cap = 0, sz = f.size();
  uint8_t* buf = displayScratch(&cap);
  if (sz == 0 || sz > cap) { f.close(); return false; }
  size_t got = 0;
  while (got < sz) { int k = f.read(buf + got, sz - got); if (k <= 0) break; got += k; }
  f.close();
  if (got != sz) return false;
  TJpgDec.setJpgScale(1);
  TJpgDec.setCallback(tftOutput);
  return TJpgDec.drawJpg(x, y, buf, sz) == 0;
}

// ---------------------------------------------------------------------------
//  Games browser
// ---------------------------------------------------------------------------
static void drawGameImage(int idx) {
  const int ix = (320 - IMG_W) / 2, iy = 40;
  tft.fillRect(ix, iy, IMG_W, IMG_H, COL_BG);
  char base[MENU_NAME_LEN], path[110];
  baseName(names[idx], base, MENU_NAME_LEN - 1);
  snprintf(path, sizeof(path), "%s/%s.jpg", DIR_GAMES, base);
  if (drawJpg(path, ix, iy)) return;
  snprintf(path, sizeof(path), "%s/noImage.jpg", DIR_GAMES);
  if (drawJpg(path, ix, iy)) return;
  tft.drawRect(ix, iy, IMG_W, IMG_H, COL_TEXT);
  tft.setTextColor(COL_TEXT);
  tft.setTextSize(2);
  tft.setTextDatum(MC_DATUM);
  tft.drawString("NO IMAGE", 160, iy + IMG_H / 2);
}

static void drawGameName(int idx, int n) {
  char base[MENU_NAME_LEN];
  baseName(names[idx], base, 26);
  tft.fillRect(0, 196, 320, 24, COL_BG);
  tft.setTextColor(hasExt(names[idx], ".d64") ? TFT_YELLOW : COL_TEXT);
  tft.setTextSize(2);
  tft.setTextDatum(TC_DATUM);
  tft.drawString(base, 160, 200);
  char cnt[16];
  snprintf(cnt, sizeof(cnt), "%d/%d", idx + 1, n);
  tft.fillRect(240, 2, 80, 10, COL_BG);
  tft.setTextColor(COL_TEXT);
  tft.setTextSize(1);
  tft.setTextDatum(TR_DATUM);
  tft.drawString(cnt, 315, 4);
}

static void drawGameFrame(int idx, int n) {
  clearScreen();
  tft.setTextColor(COL_TEXT);
  tft.setTextSize(2);
  tft.setTextDatum(TL_DATUM);
  tft.drawString("Pi16", 5, 5);
  if (n > 1) {
    tft.setTextColor(COL_SEL);
    tft.setTextSize(4);
    tft.setTextDatum(MC_DATUM);
    tft.drawString("<", 20, 120);
    tft.drawString(">", 300, 120);
  }
  drawCredits();
  tft.setTextSize(1); tft.setTextColor(COL_TEXT); tft.setTextDatum(BL_DATUM);
  tft.drawString("UP = game info", 5, 235);
  drawGameImage(idx);
  drawGameName(idx, n);
}

static void showInfo(int idx) {
  char base[MENU_NAME_LEN], path[110];
  baseName(names[idx], base, MENU_NAME_LEN - 1);
  snprintf(path, sizeof(path), "%s/%s.txt", DIR_GAMES, base);
  clearScreen();
  char title[MENU_NAME_LEN];
  baseName(names[idx], title, 26);
  tft.setTextColor(TFT_YELLOW);
  tft.setTextSize(2);
  tft.setTextDatum(TC_DATUM);
  tft.drawString(title, 160, 4);
  tft.setTextSize(1);
  tft.setTextColor(COL_TEXT);
  tft.setTextDatum(TL_DATUM);
  fs::File f = storageOpen(path);
  if (!f) {
    tft.drawString("No info file. Create:", 8, 40);
    tft.drawString(path, 8, 52);
    tft.drawString("(plain text: controls, notes)", 8, 64);
  } else {
    size_t cap = 0;
    uint8_t* buf = displayScratch(&cap);
    size_t want = cap - 1 < 2000 ? cap - 1 : 2000;
    size_t n = 0;
    while (n < want) { int k = f.read(buf + n, want - n); if (k <= 0) break; n += k; }
    f.close();
    char line[56];
    int col = 0, y = 28;
    auto flushLine = [&]() { line[col] = 0; if (y < 222) tft.drawString(line, 8, y); y += 10; col = 0; };
    for (size_t i = 0; i < n; i++) {
      char ch = (char)buf[i];
      if (ch == '\r') continue;
      if (ch == '\n') { flushLine(); continue; }
      line[col++] = (ch >= 32 && ch < 127) ? ch : '?';
      if (col >= 52) flushLine();
    }
    if (col) flushLine();
  }
  tft.setTextDatum(BL_DATUM);
  tft.drawString("any key = back", 5, 235);
  waitKey();
}

static bool gameBrowser(MenuResult* r) {
  int n = listFiles(DIR_GAMES, ".prg", ".d64");
  if (n == 0) { message("NO GAMES FOUND", DIR_GAMES, COL_ERR, 2500); return false; }
  int idx = 0;
  drawGameFrame(idx, n);
  for (;;) {
    Key k = waitKey();
    int old = idx;
    if (k == KN_LEFT)  idx = (idx - 1 + n) % n;
    if (k == KN_RIGHT) idx = (idx + 1) % n;
    if (k == KN_PGUP)  idx = (idx - 10 + n * 10) % n;
    if (k == KN_PGDN)  idx = (idx + 10) % n;
    if (k == KN_UP || k == KN_DOWN) { showInfo(idx); drawGameFrame(idx, n); }
    if (idx != old) { drawGameImage(idx); drawGameName(idx, n); }
    if (k == KN_OK) {
      r->act = MA_GAME;
      snprintf(r->path, sizeof(r->path), "%s/%s", DIR_GAMES, names[idx]);
      return true;
    }
    if (k == KN_BACK) return false;
  }
}

// ---------------------------------------------------------------------------
//  Disk manager: mount a .d64 on drive 8 in "BASIC mode" (no reset, no autostart)
// ---------------------------------------------------------------------------
#define DISK_ROWS   6
#define DISK_Y0     64
#define DISK_DY     26

static void drawDiskList(int n, int sel, int top) {
  // entry 0 = EJECT, entries 1..n = disks
  for (int i = 0; i < DISK_ROWS; i++) {
    int e = top + i;
    int y = DISK_Y0 + i * DISK_DY;
    tft.fillRect(0, y - 2, 320, DISK_DY - 2, COL_BG);
    if (e > n) continue;
    char label[MENU_NAME_LEN];
    bool mounted = false;
    if (e == 0) strcpy(label, "[ EJECT DISK ]");
    else {
      baseName(names[e - 1], label, 22);
      mounted = diskMounted() && strcasecmp(diskMountedName(), names[e - 1]) == 0;
    }
    tft.setTextSize(2);
    tft.setTextDatum(TL_DATUM);
    bool s = (e == sel);
    tft.setTextColor(s ? COL_SEL : (mounted ? TFT_YELLOW : COL_TEXT));
    if (s) tft.drawString(">", 8, y);
    tft.drawString(label, 32, y);
    if (mounted) { tft.setTextColor(TFT_YELLOW); tft.drawString("*", 300, y); }
  }
}

static bool diskMenu() {
  int n = listFiles(DIR_DISKS, ".d64", nullptr);
  if (n == 0) { message("NO DISKS FOUND", DIR_DISKS, COL_ERR, 2500); return false; }
  int sel = 0;
  for (int i = 0; i < n; i++)
    if (diskMounted() && strcasecmp(diskMountedName(), names[i]) == 0) sel = i + 1;
  int top = 0;

  clearScreen();
  tft.setTextColor(COL_TEXT);
  tft.setTextSize(2);
  tft.setTextDatum(TC_DATUM);
  tft.drawString("DISK DRIVE 8", 160, 8);
  tft.setTextSize(1);
  char st[60];
  snprintf(st, sizeof(st), "Mounted: %s", diskMounted() ? diskMountedName() : "(empty)");
  tft.drawString(st, 160, 32);
  tft.drawString("BASIC mode:  LOAD\"$\",8   LOAD\"NAME\",8   LOAD\"*\",8", 160, 44);
  tft.setTextDatum(BL_DATUM);
  tft.drawString("UP/DOWN select  FIRE mount  MENU back", 5, 235);

  for (;;) {
    if (sel < top) top = sel;
    if (sel >= top + DISK_ROWS) top = sel - DISK_ROWS + 1;
    drawDiskList(n, sel, top);
    Key k = waitKey();
    if (k == KN_UP)   sel = sel > 0 ? sel - 1 : n;
    if (k == KN_DOWN) sel = sel < n ? sel + 1 : 0;
    if (k == KN_PGUP) sel = sel > DISK_ROWS ? sel - DISK_ROWS : 0;
    if (k == KN_PGDN) sel = sel + DISK_ROWS <= n ? sel + DISK_ROWS : n;
    if (k == KN_BACK) return false;
    if (k == KN_OK) {
      if (sel == 0) { diskEject(); message("DISK EJECTED", nullptr, COL_SEL, 900); return true; }
      char path[110], base[MENU_NAME_LEN];
      snprintf(path, sizeof(path), "%s/%s", DIR_DISKS, names[sel - 1]);
      if (diskMount(path)) { baseName(names[sel - 1], base, 26); message("DISK MOUNTED", base, COL_SEL, 1100); return true; }
      message("MOUNT FAILED", names[sel - 1], COL_ERR, 2000);
      return false;
    }
  }
}

// ---------------------------------------------------------------------------
//  Settings: controller mode, memory size, key map
// ---------------------------------------------------------------------------
uint8_t gMemMode = DEFAULT_MEM_MODE;

static void settingsScreen() {
  static const char* modeName[3] = {"JOYSTICK (PORTS 1+2)", "CURSOR KEYS + SPACE", "BOTH"};
  static const char* memName[3]  = {"AUTO", "16K (COMMODORE 16)", "64K (PLUS/4)"};
  int row = 0;
  for (;;) {
    clearScreen();
    tft.setTextColor(COL_TEXT);
    tft.setTextSize(2);
    tft.setTextDatum(TC_DATUM);
    tft.drawString("SETTINGS", 160, 4);
    tft.setTextDatum(TL_DATUM);
    tft.setTextSize(1);
    tft.drawString("CONTROLLER", 8, 28);
    tft.drawString("MEMORY (applied when BASIC / a game starts)", 8, 62);
    tft.setTextSize(2);
    tft.setTextColor(row == 0 ? COL_SEL : COL_TEXT);
    tft.drawString(row == 0 ? ">" : " ", 8, 40);
    tft.drawString(modeName[inputGetMode() % 3], 30, 40);
    tft.setTextColor(row == 1 ? COL_SEL : COL_TEXT);
    tft.drawString(row == 1 ? ">" : " ", 8, 74);
    tft.drawString(memName[gMemMode % 3], 30, 74);
    tft.setTextSize(1);
    tft.setTextColor(COL_TEXT);
    static const char* const lines[] = {
      "UP/DOWN pick a setting, LEFT/RIGHT/FIRE change it.",
      "Games use the joystick OR cursor keys + SPACE: if one",
      "does not respond change mode (BOTH works for most).",
      "AUTO = 64K only for PRGs that do not fit in 16K.",
      "PS/2 KEYBOARD  ->  COMMODORE 16",
      "Esc RUN/STOP   Tab ESC   Alt C=   Ctrl CTRL",
      "Bksp DEL  Ins INST  Home HOME  F4 HELP  Arrows cursor",
      "F9 reset    F10/F12 menu",
    };
    int y = 112;
    for (unsigned i = 0; i < sizeof(lines) / sizeof(lines[0]); i++, y += 12) tft.drawString(lines[i], 8, y);
    tft.setTextDatum(BL_DATUM);
    tft.drawString("MENU/Esc = back", 5, 235);
    Key k = waitKey();
    if (k == KN_BACK) return;
    if (k == KN_UP || k == KN_DOWN) { row ^= 1; continue; }
    int dir = (k == KN_LEFT || k == KN_PGUP) ? 2 : 1;                 // 2 == -1 modulo 3
    if (row == 0) inputSetMode((inputGetMode() + dir) % 3);
    else          gMemMode = (gMemMode + dir) % 3;
  }
}

// ---------------------------------------------------------------------------
//  Main menu
// ---------------------------------------------------------------------------
enum { IT_RESUME, IT_BASIC, IT_GAMES, IT_DISKS, IT_SETTINGS };

static const char* itemText(int id) {
  switch (id) {
    case IT_RESUME: return "RESUME";
    case IT_BASIC:  return "START BASIC";
    case IT_GAMES:  return "GAMES BROWSER";
    case IT_DISKS:  return "DISKS";
    default:        return "SETTINGS";
  }
}

#define MAIN_Y0   84
#define MAIN_DY   30

static void drawMainFrame(const int* ids, int n, int sel) {
  clearScreen();
  drawLogoBig();
  for (int i = 0; i < n; i++) drawItem(MAIN_Y0 + i * MAIN_DY, itemText(ids[i]), i == sel);
  tft.setTextSize(1);
  tft.setTextColor(TFT_YELLOW);
  tft.setTextDatum(BL_DATUM);
  char d[48];
  snprintf(d, sizeof(d), "DRIVE 8: %s", diskMounted() ? diskMountedName() : "EMPTY");
  tft.drawString(d, 5, 235);
  drawCredits();
}

MenuResult menuRun(bool running) {
  MenuResult r; memset(&r, 0, sizeof(r)); r.act = MA_RESUME;
  while (inputMenuButton()) delay(10);                     // wait for the MENU button to be released
  while (ps2PopEvent()) {}

  int ids[5], n = 0;
  if (running) ids[n++] = IT_RESUME;
  ids[n++] = IT_BASIC; ids[n++] = IT_GAMES; ids[n++] = IT_DISKS; ids[n++] = IT_SETTINGS;
  int sel = 0;
  drawMainFrame(ids, n, sel);

  for (;;) {
    Key k = waitKey();
    if (k == KN_UP || k == KN_DOWN) {
      int old = sel;
      sel = (k == KN_UP) ? (sel + n - 1) % n : (sel + 1) % n;
      drawItem(MAIN_Y0 + old * MAIN_DY, itemText(ids[old]), false);
      drawItem(MAIN_Y0 + sel * MAIN_DY, itemText(ids[sel]), true);
    } else if (k == KN_BACK && running) {
      r.act = MA_RESUME; return r;
    } else if (k == KN_OK) {
      drawItem(MAIN_Y0 + sel * MAIN_DY, itemText(ids[sel]), false); delay(90);
      drawItem(MAIN_Y0 + sel * MAIN_DY, itemText(ids[sel]), true);  delay(90);
      switch (ids[sel]) {
        case IT_RESUME: r.act = MA_RESUME; return r;
        case IT_BASIC:  r.act = MA_BASIC;  return r;
        case IT_GAMES:  if (gameBrowser(&r)) return r; break;
        case IT_DISKS:  if (diskMenu() && running) { r.act = MA_RESUME; return r; } break;
        case IT_SETTINGS: settingsScreen(); break;
      }
      drawMainFrame(ids, n, sel);
    }
  }
}
