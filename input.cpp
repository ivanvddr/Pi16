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
 *  input.cpp : passive controller (5-way switch + buttons) with debounce / glitch filtering
 *  Each pin is read three times (majority vote, filters EMI spikes) and a state change is only
 *  accepted after the level has been stable for INPUT_DEBOUNCE_MS.
 */
#include <Arduino.h>
#include "config.h"
#include "input.h"
#include "ps2kbd.h"

#define INPUT_DEBOUNCE_MS 12

enum { I_UP, I_DOWN, I_LEFT, I_RIGHT, I_FIRE, I_FIRE2, I_SPACE, I_MENU, I_COUNT };
static const uint8_t pins[I_COUNT] = {PIN_JOY_UP, PIN_JOY_DOWN, PIN_JOY_LEFT, PIN_JOY_RIGHT,
                                      PIN_JOY_FIRE, PIN_BTN_FIRE2, PIN_BTN_SPACE, PIN_BTN_MENU};

static uint8_t  stableMask = 0;                 // debounced state, bit i = pressed
static bool     lastRaw[I_COUNT];
static uint32_t sinceMs[I_COUNT];

static inline bool readPressed(uint8_t p) {     // majority of three reads
  return ((!digitalRead(p)) + (!digitalRead(p)) + (!digitalRead(p))) >= 2;
}

static void update() {
  uint32_t now = millis();
  for (int i = 0; i < I_COUNT; i++) {
    bool r = readPressed(pins[i]);
    if (r != lastRaw[i]) { lastRaw[i] = r; sinceMs[i] = now; }
    else if ((now - sinceMs[i]) >= INPUT_DEBOUNCE_MS) {
      if (r) stableMask |= (1 << i); else stableMask &= ~(1 << i);
    }
  }
}

void inputInit() {
  for (int i = 0; i < I_COUNT; i++) { pinMode(pins[i], INPUT_PULLUP); lastRaw[i] = false; sinceMs[i] = millis(); }
  stableMask = 0;
}

uint8_t inputRaw() {
  update();
  uint8_t j = 0;
  if (stableMask & (1 << I_UP))    j |= 1;
  if (stableMask & (1 << I_DOWN))  j |= 2;
  if (stableMask & (1 << I_LEFT))  j |= 4;
  if (stableMask & (1 << I_RIGHT)) j |= 8;
  if (stableMask & ((1 << I_FIRE) | (1 << I_FIRE2))) j |= 16;
  return j;
}

bool inputMenuButton() { update(); return (stableMask & (1 << I_MENU)) != 0; }

static uint8_t ctrlMode = DEFAULT_CTRL_MODE;
void    inputSetMode(uint8_t m) { ctrlMode = m % 3; }
uint8_t inputGetMode() { return ctrlMode; }

void inputPoll() {
  extern uint8_t joyBits;
  uint8_t raw = inputRaw();
  joyBits = (ctrlMode != CTRL_KEYS) ? raw : 0;                 // joystick ports 1 + 2
  ps2SetPadKeys((ctrlMode != CTRL_JOY) ? raw : 0);             // cursor keys + SPACE (fire)
  ps2SetPadSpace((stableMask & (1 << I_SPACE)) != 0);
}
