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
 *  c16keys.h : C16 keyboard matrix positions  KB(row, column)
 *  Rows are selected by writing $FD30 (active low), columns are read from $FF08.
 *  If a key misbehaves on your machine, fix its position here.
 */
#pragma once
#define KB(r, c) ((uint8_t)(((r) << 3) | (c)))
enum {
  K_DEL=KB(0,0), K_RETURN=KB(0,1), K_POUND=KB(0,2), K_HELP=KB(0,3), K_F1=KB(0,4), K_F2=KB(0,5), K_F3=KB(0,6), K_AT=KB(0,7),
  K_3=KB(1,0), K_W=KB(1,1), K_A=KB(1,2), K_4=KB(1,3), K_Z=KB(1,4), K_S=KB(1,5), K_E=KB(1,6), K_SHIFT=KB(1,7),
  K_5=KB(2,0), K_R=KB(2,1), K_D=KB(2,2), K_6=KB(2,3), K_C=KB(2,4), K_F=KB(2,5), K_T=KB(2,6), K_X=KB(2,7),
  K_7=KB(3,0), K_Y=KB(3,1), K_G=KB(3,2), K_8=KB(3,3), K_B=KB(3,4), K_H=KB(3,5), K_U=KB(3,6), K_V=KB(3,7),
  K_9=KB(4,0), K_I=KB(4,1), K_J=KB(4,2), K_0=KB(4,3), K_M=KB(4,4), K_K=KB(4,5), K_O=KB(4,6), K_N=KB(4,7),
  K_DOWN=KB(5,0), K_P=KB(5,1), K_L=KB(5,2), K_UP=KB(5,3), K_PERIOD=KB(5,4), K_COLON=KB(5,5), K_MINUS=KB(5,6), K_COMMA=KB(5,7),
  K_LEFT=KB(6,0), K_STAR=KB(6,1), K_SEMI=KB(6,2), K_RIGHT=KB(6,3), K_ESC=KB(6,4), K_EQUAL=KB(6,5), K_PLUS=KB(6,6), K_SLASH=KB(6,7),
  K_1=KB(7,0), K_HOME=KB(7,1), K_CTRL=KB(7,2), K_2=KB(7,3), K_SPACE=KB(7,4), K_CBM=KB(7,5), K_Q=KB(7,6), K_STOP=KB(7,7),
  K_NONE=0xFF
};
