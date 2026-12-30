/* SPDX-License-Identifier: GPL-3.0-only
 * WARP-8 for the M-VAVE FM-1, built on AXIOM (Copyright (C) 2026 Stephen, GPL-3.0). The boot path follows Kitten Rack's main.c (GPL-3.0).
 * ax_main.c: boot and the main loop. Kept from Kitten Rack so the FM-1 can always be re-flashed: the watchdog, the
 * boot-loop guard (two failed boots -> update mode), OCT- + OCT+ held at power-on -> update mode, the update
 * protocol answered from a second before WARP-8 starts, the crash screen. */
extern uint32_t _data_start[], _data_end[], _data_load[], _bss_start[], _bss_end[];
extern uint32_t _pool_start[], _pool_end[], _rt_start[], _rt_end[], _rt_load[];
#define C_BG 0x0000u
#define C_FG 0xEF5Cu
#define C_ACC 0xFD80u
#define C_DIM 0x8C51u

void fm1_timer5_irq(uint32_t *f)
{
    static uint32_t sub, last, acc;
    uint32_t t0 = fm1_ticks();
    (void)f;
    fm1_timer5_ack();
    fm1_input_tick();
    acc += t0 - last;
    last = t0;
    while (acc >= 1000u * FM1_TICKS_PER_US) {
        acc -= 1000u * FM1_TICKS_PER_US;
        fm1_ms++;
    }
    if (sub++ % 5u == 0u) {
        { uint32_t u0 = fm1_ticks(); usb_poll(); usb_tk += fm1_ticks() - u0; }      /* 2 kHz: all USB traffic lives here (and what it costs) */
        uart_midi_poll();                        /* the TRS jack */
    }
    if (sub == 10u)
        sub = 0;
}
extern void isr_timer5(void);

static void hexs(char *b, uint32_t v)
{
    uint32_t i;
    for (i = 0; i < 8u; i++)
        b[i] = "0123456789ABCDEF"[(v >> (28u - 4u * i)) & 15u];
    b[8] = 0;
}
static void fm1_fault(const fm1_crash_t *c)
{
    char b[12];
    uint32_t t0;
    fm1_audio_stop();
    lcd_service = lcd_yield = 0;
    lcd_wake_now();
    lcd_fill(0, 0, 240, 240, 0xF800u);
    text5x7(8, 8, "WARP-8 CRASH", 3, C_FG, 0xF800u);
    hexs(b, c->vec);
    text5x7(10, 50, b, 2, C_FG, 0xF800u);
    hexs(b, c->pc);
    text5x7(10, 70, b, 2, C_FG, 0xF800u);
    hexs(b, c->emu);
    text5x7(10, 90, b, 2, C_FG, 0xF800u);
    hexs(b, c->rets);                               /* 0.1.1: where the crashing code was called from */
    text5x7(10, 110, b, 2, C_FG, 0xF800u);
    hexs(b, c->sp);
    text5x7(10, 130, b, 2, C_FG, 0xF800u);
    hexs(b, c->uptime_ms);
    text5x7(10, 150, b, 2, C_FG, 0xF800u);
    text5x7(10, 190, AX_VERSION "  PHOTO THIS SCREEN", 1, C_FG, 0xF800u);
    t0 = fm1_ticks();
    while ((uint32_t)(fm1_ticks() - t0) < 4000u * 1000u * FM1_TICKS_PER_US)
        ;
    fm1_reboot();
}

static void chip_boot(void)
{
    fm1_audio_stop();
    lcd_fill(0, 0, 240, 240, C_BG);
    text5x7(12, 100, "CHIP BOOT MODE", 2, C_ACC, C_BG);
    text5x7(12, 130, "(USB) POWER OFF TO LEAVE", 1, C_DIM, C_BG);
    fm1_delay_ms(20);
    usb_detach();
    fm1_delay_ms(30);
    bootguard.pending = 0;
    fm1_enter_uboot();
}
static void update_screen(const char *why)
{
    lcd_fill(0, 0, 240, 240, C_BG);
    lcd_fill(12, 40, 216, 3, C_ACC);
    text5x7(12, 52, "UPDATE MODE", 3, C_FG, C_BG);
    lcd_fill(12, 80, 216, 3, C_ACC);
    text5x7(12, 100, "WARP-8 " AX_VERSION, 1, C_FG, C_BG);
    text5x7(12, 114, "CONNECT USB AND INSTALL", 1, C_FG, C_BG);
    text5x7(12, 128, "A FIRMWARE (M-FLASHER).", 1, C_FG, C_BG);
    text5x7(12, 156, why, 1, C_ACC, C_BG);
    if (!flash_ok)
        text5x7(12, 170, "NO FLASH ID: NO UPDATES", 1, C_ACC, C_BG);
    text5x7(12, 210, "POWER OFF TO LEAVE", 1, C_DIM, C_BG);
}
static void update_only(const char *why)
{
    eng_run = 0;
    bootguard.pending = 0;
    midi_in_quiet();
#if FELUCCA_UAC
    usb_uac_switch(0);
#endif
    update_screen(why);
    for (;;) {
        const uint8_t *fp;
        uint32_t fn;
        fm1_wdt_feed();
        usb_retry(fm1_ms);
        if (ota_frame_get(&fp, &fn) && fn >= 3u && fp[0] == 0x7Du)
            ota_frame_done();                    /* an editor's SysEx: not for WARP-8 */
        ota_service();
        if (usb.ota_req) {
            usb.ota_req = 0;
            if (flash_ok)
                ota_session();
            update_screen(why);
        }
        if (usb.uboot_req)
            chip_boot();
    }
}
/* the host: other SysEx is dropped, the update protocol and the chip boot SysEx are answered */
static void host_poll(void)
{
    const uint8_t *fp;
    uint32_t fn;
    if (ota_frame_get(&fp, &fn) && fn >= 3u && fp[0] == 0x7Du) {
        lk_frame(fp, fn);                        /* the companion app */
        ota_frame_done();
    }
    lk_poll();
    ota_service();
    if (usb.ota_req) {
        usb.ota_req = 0;
        eng_run = 0;
        midi_in_quiet();
        if (flash_ok)
            ota_session();                       /* returns only if nothing was committed */
        midi_in_resume();
        eng_run = 1;
    }
    if (usb.uboot_req)
        chip_boot();
}

/* MASTER pot */
static int32_t master_knob = 512 * 16;
static void master_poll(void)
{
    int32_t a = fm1_adc_read(FM1_ADC_MASTER);
    if (a >= 0) {
        uint32_t k;
        master_knob += (a * 16 - master_knob) / 8;
        k = (uint32_t)(master_knob / 16);
        master_q12 = (k * k) >> 8;
    }
}
static void master_boot(void)
{
    uint32_t i;
    (void)fm1_adc_read(FM1_ADC_MASTER);
    for (i = 0; i < 3u; i++) {
        int32_t a = fm1_adc_read(FM1_ADC_MASTER);
        if (a >= 0) {
            master_knob = a * 16;
            master_q12 = ((uint32_t)a * (uint32_t)a) >> 8;
            return;
        }
    }
}
/* MIDI in, from the ring both USB and the TRS jack fill */
static void midi_drain(void)
{
    while (mi_r != mi_w) {
        uint32_t pkt = midi_in_q[mi_r % MQ];
        mi_at = midi_in_ms[mi_r % MQ];             /* when it came in (for the tempo of an outside clock) */
        RING_PUBLISH();
        mi_r++;
        midi_take(pkt);
    }
    midi_in_overflow = 0;
    if (rq.ext && fm1_ms - ext_ms > 400u) {      /* the clock stopped: back to the internal one */
        rq.ext = 0;
        rq.ext_ticks = 0;
    }
}
/* the battery (as Kitten Rack: SARADC ch 3, every 2 s, the mean of four; 3 bars at the stock thresholds 531 / 561 /
 * 591, a little hysteresis on the way up; a USB host that configured the FM-1 means external power) */
static void batt_poll(void)
{
    static uint32_t t0;
    static int32_t q16;
    uint32_t i, n = 0, l = 0;
    int32_t a, sum = 0;
    static const int16_t TH[3] = {531, 561, 591};
    if (t0 && fm1_ms - t0 < 2000u)
        return;
    t0 = fm1_ms | 1u;
    (void)fm1_adc_read(FM1_ADC_BATT);
    for (i = 0; i < 4u; i++)
        if ((a = fm1_adc_read(FM1_ADC_BATT)) >= 0) {
            sum += a;
            n++;
        }
    (void)fm1_adc_read(FM1_ADC_MASTER);
    if (n) {
        a = (sum + (int32_t)n / 2) / (int32_t)n;
        q16 = q16 ? q16 + (a * 16 - q16) / 4 : a * 16;
    }
    while (q16 && l < 3u && (q16 >> 4) >= TH[l] + (ui.batt < 4u && l >= ui.batt ? 3 : 0))
        l++;
    if (usb.config && !usb.suspended)
        ui.batt = 4;
    else if (q16)
        ui.batt = (uint8_t)l;
}
static void ax_service(void) { midi_drain(); }  /* (lcd.c: while a row goes out) */

static void ui_poll(void)
{
    static uint32_t last_draw;
    static uint64_t lit, lit_dim = ~0ull;
    uint64_t dim = 0;
    int32_t st[7];
    uint32_t k, rel, pressed;
    uint64_t want;
    static uint32_t note_until;
    if (boot_note) {                             /* 0.1.1: why slot 1 was not loaded, for 5 s after the splash */
        boot_note = 0;
        note_until = fm1_ms + 5000u;
    }
    if (note_until && (int32_t)(note_until - fm1_ms) > 0 && fm1_ms - ui.toast_ms > 1000u)
        toast("LAST PROJECT NOT LOADED: START FAILED");
    for (k = 0; k < 7u; k++)
        st[k] = fm1_enc_take(k);
    pressed = fm1_input_edges(&rel);
    keys_take();
    ui_buttons(pressed, rel);
    ui_knobs(st);
    ui_frame_logic();
    live_table();
    /* lights: held buttons and keys; PLAY while running; the track keys as their tracks play; the track in view dim */
    want = (uint64_t)fm1_in.buttons | ((uint64_t)fm1_in.notes << 14);
    if (!S.btn_off) want |= 0x3FFFull;                   /* GLO > SETUP > BTN LEDS: every button lit; PLAY and REC move */
    if (!S.btn_off && ui.rec_arm && !(fm1_ms & 256u)) want &= ~(1ull << BTN_REC);
    if (rq.run) {                                        /* PLAY counts the bar: lit through the 1, a blink on 2, 3 and 4 and a glow between */
        uint32_t now = SEQ.now % BAR_TICKS;
        if (now < WS_PPQN || now % WS_PPQN < WS_PPQN / 5u) want |= 1ull << BTN_PLAY; else { want &= ~(1ull << BTN_PLAY); if (!S.btn_off) dim |= 1ull << BTN_PLAY; }
    }
    if (S.btn_off) want &= ~0x3FFFull;                   /* GLO > SETUP: the button lights off */
    {   /* the keys: on HOME a track's white key as it plays and its black key while muted or soloed; on SEQ the steps of the page */
        static const uint8_t WK[NT] = {0, 2, 4, 6, 7, 9, 11, 12}, BK[NT] = {1, 3, 5, 8, 10, 13, 15, 17};
        static const uint8_t W16[16] = {0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26};
        if (ui.page == PG_SEQ) {
            const ws_track_t *tk = &PAT.t[ui.trk];
            for (k = 0; k < 16u; k++) {
                uint32_t s = ui.spage * 16u + k;
                if (s < tk->len && (tk->step[s].vel || (rq.run && s == step_now(ui.trk))))
                    want |= 1ull << (14u + W16[k]);
                else if (s < tk->len && k % 4u == 0u) dim |= 1ull << (14u + W16[k]);      /* 1, 5, 9, 13: a glow, to find the beat */
            }
        }
        if (ui.page == PG_ARP && ui.sect[PG_ARP] != AP_ARP) {      /* the patterns: the one that plays lit, the next one blinking, those with steps glow */
            for (k = 0; k < 16u; k++) {
                if (k == P.cur_pat || (k == pat_req && (fm1_ms & 256u))) want |= 1ull << (14u + W16[k]);
                else if (pat_used(&BANK[k])) dim |= 1ull << (14u + W16[k]);
            }
        }
        if (ui.page != PG_HOME && ui.page != PG_SEQ) {           /* where the keys play the track in view, they show what it plays; a note out of their reach glows in the nearest octave */
            uint32_t v[4], n = 0, q, t = ui.trk;
            if (fm1_ms - fire_ms[t] < 100u) v[n++] = fire_note[t];
            if (P.kit[t].eng) for (q = va_first(t); q < va_end(t) && n < 4u; q++) if (VAV[q].active && VAV[q].gate_on) v[n++] = VAV[q].note;
            for (q = 0; q < n; q++) {
                int32_t x = (int32_t)v[q] - 53 - ui.oct * 12;
                if (x >= 0 && x < 27) { want |= 1ull << (14 + x); continue; }
                while (x < 0) x += 12;
                while (x >= 27) x -= 12;
                dim |= 1ull << (14 + x);
            }
        }
        for (k = 0; k < NT; k++) {
            if (ui.page == PG_HOME && (fm1_ms - fire_ms[k] < 80u || (k == ui.trk && (fm1_ms & 512u))))
                want |= 1ull << (14u + WK[k]);
            if (ui.page == PG_HOME && ((mute_tg | solo_tg) >> k & 1u ? (fm1_ms & 128u) : (PAT.t[k].mute || (PAT.t[k].solo && (fm1_ms & 256u)))))       /* a change waiting for the 1 flickers */
                want |= 1ull << (14u + BK[k]);
        }
    }
    for (k = 0; k < 41u; k++)
        if ((want ^ lit) >> k & 1u)
            fm1_led_key(k, (int)(want >> k & 1u));
    lit = want;
    if (dim != lit_dim) {                                /* the glow has its own map of the panel (columns and rows) */
        uint32_t p, r;
        for (p = 0; p < FM1_NCOL; p++) {
            uint8_t v = 0;
            for (r = 1; r < 5u; r++) if (FM1_KEYMAP[r][p] >= 0 && (dim >> (uint32_t)FM1_KEYMAP[r][p] & 1u)) v |= (uint8_t)(1u << r);
            fm1_led_dim[p] = v;
        }
        lit_dim = dim;
    }
    if (fm1_ms - last_draw < 40u)
        return;
    last_draw = fm1_ms;
    g_begin();
    ui_draw();
    g_flush();
}

static void fm1_main(int update)
{
    uint32_t t0;
    flash_ok = FL_JEDEC_OK(FL_FAR(fl_jedec_ram)());
    if (flash_ok)
        ota_boot_cleanup();
    lcd_init();
    set_load();
    S.boots++;                                   /* the splash is picked from this; it is saved with the settings */
    set_touch();
    proj_default();
    theme_apply();
    master_init();
    ax_splash();
    g_force = 1;
    g_flush();
    fm1_input_init();
    fm1_adc_init();
    master_boot();
    audio_init();
    uart_midi_init();
    fm1_timer5_start(isr_timer5, 4);
    fm1_guard_lock_top();
    fm1_irq_enable_all();
    fm1_delay_ms(30);
#if FELUCCA_UAC
    if (update || (fm1_in.buttons & 3u) == 3u)
        usb_uac_switch(0);
#endif
    usb_apply();                                 /* GLO > SETUP > USB OUT: stereo or tracks 1-8 */
    usb_start();
    if (update)
        update_only("TWO BOOTS IN A ROW FAILED");
    if ((fm1_in.buttons & 3u) == 3u)
        update_only("OCT- + OCT+ HELD AT POWER-ON");
    t0 = fm1_ms;
    while (fm1_ms - t0 < 1000u) {                /* a second for a flasher before WARP-8 starts */
        fm1_wdt_feed();
        usb_retry(fm1_ms);
        host_poll();
    }
    /* 0.1.1: slot 1 loads at power-on, unless the last start failed or SAVE is held */
    ui_boot(bootguard.failed > 0u || (fm1_in.buttons >> BTN_SAVE & 1u));
    core_reset();
    changed();
    eng_run = 1;
    rq.run = 0;                                  /* 0.2: the sequencer waits for PLAY */
    {
        uint32_t r;
        (void)fm1_input_edges(&r);
        fm1_delay_ms(5);                         /* the audio interrupt takes the keys now; what came in before this is dropped */
        lk_r = lk_w;
    }
    while (fm1_ms < 3000u) {                     /* 0.2: the splash stays 3 s */
        fm1_wdt_feed();
        usb_retry(fm1_ms);
        host_poll();
        midi_drain();
    }
    lcd_service = ax_service;
    g_force = 1;
    for (;;) {
        fm1_wdt_feed();
        usb_retry(fm1_ms);
        if (fm1_ms > 30000u && bootguard.pending) {   /* a crash or hang in the first 30 s counts */
            bootguard.pending = 0;
            bootguard.failed = 0;
        }
        midi_drain();
        master_poll();
        batt_poll();
        ui_poll();
        host_poll();
    }
}

void fm1_cstart(void)
{
    uint32_t *s, *d;
    int update = 0;
    fm1_time_init();
    fm1_reset_reason();
    fm1_wdt_arm(0x0D);
    if (bootguard.magic != BOOTGUARD_MAGIC) {
        bootguard.magic = BOOTGUARD_MAGIC;
        bootguard.failed = 0;
        bootguard.pending = 0;
    }
    if (bootguard.pending)
        bootguard.failed++;
    bootguard.pending = 1;
    if (bootguard.failed >= 2u) {
        bootguard.failed = 0;
        bootguard.pending = 0;
        update = 1;
    }
    fm1_irq_init();
    for (d = _bss_start; d < _bss_end; d++)
        *d = 0;
    for (d = _pool_start; d < _pool_end; d++)
        *d = 0;
    for (s = _data_load, d = _data_start; d < _data_end; s++, d++)
        *d = *s;
    for (s = _rt_load, d = _rt_start; d < _rt_end; s++, d++)
        *d = *s;
    fm1_mailbox_clear();
    fm1_guard_enable(FM1_GUARD_STACK | FM1_GUARD_WRITE | FM1_GUARD_BUS | FM1_GUARD_PC);
    fm1_main(update);
    for (;;)
        ;
}
