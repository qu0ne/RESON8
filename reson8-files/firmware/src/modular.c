/* SPDX-License-Identifier: GPL-3.0-only
 * WARP-8 for the M-VAVE FM-1, built on AXIOM (Copyright (C) 2026 Stephen).
 * The drivers (screen, audio, keys and encoders, USB, TRS MIDI, flash, updates) are Kitten Rack's (Black Kitten
 * Devices), built on Felucca (Leo Kuroshita, Huegelton Instruments), Modular-1 (morgulbrut) and Matryoshka (glvno),
 * GPL-3.0. Everything above the drivers is WARP-8's own (src/warp8/), on AXIOM's graphics and DSP toolkit.
 * WARP-8 firmware: one compilation unit (the HAL is header-only). */
#ifndef FELUCCA_ID
#define FELUCCA_ID "FM-1_65810002"   /* RESON8: FM-1_658 + the version (3 to 8 digits, as the hub asks); build.py sets it from VERSION */
#endif
#ifndef FELUCCA_VERSION
#define FELUCCA_VERSION "v1.0.2"
#endif
#define AX_VERSION FELUCCA_VERSION
#define FELUCCA_FLASH 1
#define FELUCCA_OTA 1
#define FELUCCA_OTA_DRYRUN 0
#define FELUCCA_CDC 0
#ifndef FELUCCA_UAC
#define FELUCCA_UAC 1            /* USB audio out: WARP-8's stereo mix as a 44.1 kHz recording device */
#endif
#define FELUCCA_UAC_48K 0
#define FELUCCA_UAC_TONE 0
#define UAC_IN_SHIFT 8

#include <stdint.h>
#include "fm1_time.h"
#include "fm1_sys.h"
#include "fm1_irq.h"
#include "fm1_guard.h"
#include "fm1_input.h"
#include "fm1_timer.h"
#include "fm1_audio.h"
#include "fm1_adc.h"
#include "fm1_flash.h"
#include "fm1_lcd_hw.h"
#define RING_PUBLISH() __asm__ volatile("" ::: "memory")

static volatile uint32_t fm1_ms;
struct { uint32_t magic, failed, pending; } bootguard __attribute__((section(".noinit")));
#define BOOTGUARD_MAGIC 0x42475244u

#include "libc.c"
#include "div64.c"
#define SCR_POOL __attribute__((section(".pool")))
#include "lcd.c"
#include "font5x7.c"
#define AX_POOL __attribute__((section(".pool")))
#include "warp8/ax_tables.h"
#include "warp8/ax_fonts.h"
#include "warp8/w8_fonts_ui.h"      /* Agdasima and Nova Square: the two screen fonts, chosen in GLO */
#include "warp8/ax_dsp.h"
#include "warp8/ax_gfx.c"
#include "warp8/w8_core.c"
#include "warp8/ax_audio.c"
#include "usb.c"
#include "midi_uart.c"
#include "storage_hw.c"
#include "ota.c"
#include "ota_hw.c"
#include "warp8/w8_ops.c"
#include "warp8/w8_ui.c"
#include "warp8/w8_main.c"
