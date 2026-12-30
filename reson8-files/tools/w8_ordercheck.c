/* SPDX-License-Identifier: GPL-3.0-only
 * WARP-8: a stand-in for the firmware's single translation unit: the same files in the same order as src/modular.c, with
 * stubs where the Kitten Rack drivers would be. It only has to PARSE (gcc -ffreestanding -fsyntax-only): it finds order and
 * declaration mistakes before the real build does. The stubs are in ordercheck_stubs.h, written for it from the compiler's
 * complaints, not from the drivers' real headers. */
#include <stdint.h>
#include "ordercheck_stubs.h"
#include "warp8/ax_tables.h"
#include "warp8/ax_fonts.h"
#include "warp8/ax_dsp.h"
#include "warp8/ax_gfx.c"
#include "warp8/w8_core.c"
#include "warp8/ax_audio.c"
#include "ordercheck_stubs2.h"          /* what the USB, MIDI, storage and OTA files define before the UI */
#include "warp8/w8_ops.c"
#include "warp8/w8_ui.c"
#include "warp8/w8_main.c"
