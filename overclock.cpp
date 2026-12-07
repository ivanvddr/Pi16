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
 *   overclock.cpp : voltage + system clock + peripheral clock
 */
#include <Arduino.h>
#include "config.h"
#include "overclock.h"
#include "pico/stdlib.h"
#include "hardware/vreg.h"
#include "hardware/clocks.h"
#include "hardware/spi.h"
#if OC_PATCH_FLASH_DIV
  #include "hardware/structs/ssi.h"
  #include "hardware/sync.h"
// Must live in RAM: while the SSI is reconfigured the flash cannot be fetched from.
static void __not_in_flash_func(setFlashDivRam)(uint32_t div) {
  uint32_t save = save_and_disable_interrupts();
  ssi_hw->ssienr = 0;
  ssi_hw->baudr = div;
  ssi_hw->ssienr = 1;
  restore_interrupts(save);
}
#endif

bool overclockInit() {
  vreg_set_voltage(CPU_VREG);
  delay(2);                                           // let the regulator settle

#if OC_PATCH_FLASH_DIV
  {
    uint32_t div = (CPU_KHZ + OC_FLASH_MAX_KHZ - 1) / OC_FLASH_MAX_KHZ;
    if (div < 2) div = 2;
    div = (div + 1) & ~1u;                            // SSI divider must be even
    if (div > ssi_hw->baudr) {                        // never lower it, only raise
      rp2040.idleOtherCore();
      setFlashDivRam(div);
      rp2040.resumeOtherCore();
    }
  }
#endif

  bool ok = true;
  if (clock_get_hz(clk_sys) / 1000 != CPU_KHZ)
    ok = set_sys_clock_khz(CPU_KHZ, false);           // false: do not hang if the PLL cannot hit it

#if OC_PERI_FOLLOWS_SYS
  // Optional: clk_peri (SPI, UART) follows clk_sys. clk_peri has no divider, so it is either the
  // default 48 MHz (SPI max 24 MHz) or the full system clock.
  uint32_t f = clock_get_hz(clk_sys);
  clock_configure(clk_peri, 0, CLOCKS_CLK_PERI_CTRL_AUXSRC_VALUE_CLK_SYS, f, f);
#endif
  return ok;
}

void overclockReport() {
  Serial.printf("CLK sys=%u kHz peri=%u kHz | spi0=%u Hz spi1=%u Hz\n",
    (unsigned)(clock_get_hz(clk_sys) / 1000), (unsigned)(clock_get_hz(clk_peri) / 1000),
    (unsigned)spi_get_baudrate(spi0), (unsigned)spi_get_baudrate(spi1));
}
