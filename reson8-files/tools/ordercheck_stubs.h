/* stubs for the Kitten Rack side, for tools/w8_ordercheck.c only. Written from the compiler's complaints, not from the drivers. */
#define AX_POOL
#define AX_VERSION "v0.1.0"
#define FELUCCA_UAC 0
#define RING_PUBLISH() ((void)0)
#define FL_FAR(x) (x)
#define FL_JEDEC_OK(x) ((x) != 0)
static long fl_jedec_ram(void);
typedef struct { uint32_t vec, pc, emu, rets, sp, uptime_ms, a0, a1, a2, a3; } fm1_crash_t;
#define FM1_NCOL 11u
static const int8_t FM1_KEYMAP[5][FM1_NCOL];
static uint8_t fm1_led_dim[FM1_NCOL];
static volatile uint32_t fm1_ms;
#define FM1_AUDIO_HALF 1u
#define FM1_TICKS_PER_US 1u
static volatile uint32_t flash_ok;
static volatile uint32_t lcd_service;
static volatile uint32_t lcd_yield;
#define FM1_ADC_MASTER 1u
static volatile uint32_t mi_r;
static volatile uint32_t mi_w;
#define MQ 1u
static volatile uint32_t midi_in_overflow;
#define FM1_ADC_BATT 1u
#define BOOTGUARD_MAGIC 1u
#define FM1_GUARD_STACK 1u
#define FM1_GUARD_WRITE 1u
#define FM1_GUARD_BUS 1u
#define FM1_GUARD_PC 1u
static volatile struct { uint32_t failed; uint32_t magic; uint32_t pending; } bootguard;
static volatile struct { uint32_t config; uint32_t ota_req; uint32_t suspended; uint32_t uboot_req; } usb;
static volatile struct { uint32_t buttons; uint32_t notes; } fm1_in;
static uint32_t midi_in_q[256];
static uint32_t midi_in_ms[256];
