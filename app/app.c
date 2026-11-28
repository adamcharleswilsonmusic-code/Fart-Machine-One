/* SPDX-License-Identifier: GPL-3.0-only */
/* Fart Machine One Wi-Fi on fm1-base:
 * - Preserves all 10 CC0 fart samples, cartoon animation, reverb/delay, and 16-step sequencer
 * - Connects to saved 2.4 GHz Wi-Fi on boot, shows its IP address on screen, and starts an
 *   HTTP web server on port 80 (net.c) so any browser on the network can control the synth.
 * - HOME toggles Wi-Fi on/off; SEL shows the Wi-Fi IP/status banner. */
#include "cartoon.h"

fmo_state_t fmo_state;

/* Lock-free single-producer (HTTP task) -> single-consumer (UI main loop) command queue */
#define WQN 32u
#define WBARRIER() __asm__ volatile("" ::: "memory")
typedef struct { uint8_t type; int16_t a, b, c; } web_cmd_t;
static web_cmd_t wq[WQN];
static volatile uint32_t wq_w, wq_r;

void web_cmd_push(uint8_t type, int16_t a, int16_t b, int16_t c)
{
    uint32_t w = wq_w;
    if (w - wq_r >= WQN)
        return;
    wq[w % WQN] = (web_cmd_t){type, a, b, c};
    WBARRIER();
    wq_w = w + 1u;
}

int web_cmd_pop(uint8_t *type, int16_t *a, int16_t *b, int16_t *c)
{
    uint32_t r = wq_r;
    if (r == wq_w)
        return 0;
    WBARRIER();
    *type = wq[r % WQN].type;
    *a = wq[r % WQN].a;
    *b = wq[r % WQN].b;
    *c = wq[r % WQN].c;
    WBARRIER();
    wq_r = r + 1u;
    return 1;
}

static struct {
    uint32_t keys, buttons, deadline, puff_at[FMO_PUFFS], puff_count, last_scene;
    uint8_t puff_mask, next_puff, rec_held, rec_cleared, http_started;
    uint32_t rec_down_ms, seq_signature, wifi_sig;
    int tempo, status_dirty, header_dirty;
    int last, redraw, scene_dirty, caption_dirty, controls_dirty;
    const char *message;
    char sub[24];
} ui;

static void decimal(int v, char *b)
{
    char t[12];
    int n = 0;
    if (v < 0) {
        *b++ = '-';
        v = -v;
    }
    do {
        t[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    while (n)
        *b++ = t[--n];
    *b = 0;
}

static void fmt_ip(uint32_t ip, char *b)
{
    int i;
    char *q = b;
    for (i = 0; i < 4; i++) {
        decimal((int)((ip >> (8 * i)) & 255u), q);
        while (*q)
            q++;
        if (i < 3)
            *q++ = '.';
    }
    *q = 0;
}

void app_init(void)
{
    int i;
    om_init();
    for (i = 0; i < P_NPARAMS; i++) {
        fmo_state.par[i] = om_param_info(i)->def;
        om_set(i, fmo_state.par[i]);
    }
}

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    om_render(lr, n, master_q12);
}

void app_panic(void)
{
    om_panic();
}

void app_say(const char *a, const char *b)
{
    int i;
    ui.message = a;
    for (i = 0; i < 23 && b && b[i]; i++)
        ui.sub[i] = b[i];
    ui.sub[i] = 0;
    ui.deadline = plat_ms() + 1800u;
    ui.caption_dirty = 1;
}

void app_ui_init(void)
{
    uint32_t i;
    ui.keys = ui.buttons = 0;
    ui.last = -1;
    ui.message = 0;
    ui.redraw = 1;
    ui.puff_mask = ui.next_puff = 0;
    ui.puff_count = 0;
    ui.last_scene = plat_ms();
    for (i = 0; i < FMO_PUFFS; i++)
        ui.puff_at[i] = 0;
    ui.rec_held = ui.rec_cleared = 0;
    ui.http_started = 0;
    ui.tempo = om_seq_bpm;
    ui.seq_signature = 0xffffffffu;
    ui.wifi_sig = 0xffffffffu;
    ui.status_dirty = ui.header_dirty = 1;
    plat_glow(0);
    plat_play_red(0);
    plat_wifi_on(1);
}

static void show_hit(int k)
{
    uint32_t slot = ui.next_puff;
    ui.last = k;
    ui.caption_dirty = 1;
    ui.puff_at[slot] = plat_ms();
    ui.puff_mask |= (uint8_t)(1u << slot);
    ui.next_puff = (uint8_t)((slot + 1u) % FMO_PUFFS);
    ui.puff_count++;
    ui.scene_dirty = 1;
}

static void trigger_key(int k, int velocity)
{
    om_trigger(k, velocity);
    show_hit(k);
}

static void quiet(void)
{
    om_panic();
    ui.puff_mask = 0;
    ui.scene_dirty = 1;
}

static void drain_web_cmds(void)
{
    uint8_t type;
    int16_t a, b, c;
    while (web_cmd_pop(&type, &a, &b, &c)) {
        if (type == WCMD_TRIGGER) {
            if (a >= 0 && a < FMO_KEYS)
                trigger_key(a, b > 0 ? b : 127);
        } else if (type == WCMD_SET_PARAM) {
            if (a >= 0 && a < P_NPARAMS) {
                const om_param_t *info = om_param_info(a);
                int v = b < info->lo ? info->lo : b > info->hi ? info->hi : b;
                fmo_state.par[a] = (int16_t)v;
                om_set(a, v);
                ui.controls_dirty = 1;
            }
        } else if (type == WCMD_SET_BPM) {
            int v = a < 40 ? 40 : a > 240 ? 240 : a;
            ui.tempo = v;
            om_seq_set_tempo(v);
        } else if (type == WCMD_TOGGLE_PLAY) {
            om_seq_toggle_play();
            if (om_seq_playing) {
                ui.puff_mask = 0;
                ui.scene_dirty = 1;
            }
        } else if (type == WCMD_TOGGLE_REC) {
            om_seq_toggle_record();
        } else if (type == WCMD_CLEAR) {
            om_seq_clear();
            ui.puff_mask = 0;
            ui.scene_dirty = 1;
            app_say("LOOP CLEARED", "FROM BROWSER");
        } else if (type == WCMD_PANIC) {
            quiet();
        } else if (type == WCMD_SET_STEP) {
            om_seq_set_step(a, b, c);
        } else if (type == WCMD_RANDOM_BEAT) {
            om_seq_randomize((uint32_t)a ^ plat_ms());
            app_say("RANDOM BEAT!", "PLAYING");
        }
    }
}

void app_input_only(void)
{
    uint32_t keys = plat_keys(), down = keys & ~ui.keys, buttons = plat_buttons(), pkt;
    uint32_t pressed = buttons & ~ui.buttons, released = ui.buttons & ~buttons;
    int k;

    drain_web_cmds();
    while (om_take_seq_hit(&k))
        show_hit(k);

    if (pressed & (1u << B_PLAY)) {
        om_seq_toggle_play();
        if (om_seq_playing) {
            ui.puff_mask = 0;
            ui.scene_dirty = 1;
        }
    }
    if (pressed & (1u << B_REC)) {
        ui.rec_held = 1;
        ui.rec_cleared = 0;
        ui.rec_down_ms = plat_ms();
    }
    if (ui.rec_held && (buttons & (1u << B_REC)) && !ui.rec_cleared && plat_ms() - ui.rec_down_ms >= 1000u) {
        om_seq_clear();
        ui.rec_cleared = 1;
        ui.puff_mask = 0;
        ui.scene_dirty = 1;
        app_say("LOOP CLEARED", "READY TO RECORD");
    }
    if (released & (1u << B_REC)) {
        if (ui.rec_held && !ui.rec_cleared)
            om_seq_toggle_record();
        ui.rec_held = 0;
    }
    if (pressed & (1u << B_HOME)) {
        int on = plat_wifi_state() == WIFI_OFF;
        plat_wifi_on(on);
        app_say("WIFI", on ? "STARTING..." : "OFF");
        ui.header_dirty = 1;
    }
    if (pressed & (1u << B_SEL)) {
        uint32_t ip = plat_wifi_ip();
        if (net_ap_active()) {
            app_say("WIFI: FartMachineOne", "http://192.168.1.1");
        } else if (ip) {
            char ipb[20];
            fmt_ip(ip, ipb);
            app_say("OPEN IN BROWSER", ipb);
        } else {
            app_say("WIFI STARTING...", "WAIT A MOMENT");
        }
    }

    for (k = 0; k < NKEYS; k++)
        if (down & (1u << k))
            trigger_key(k, 127);

    ui.keys = keys;
    ui.buttons = buttons;

    for (k = 0; k < NE; k++) {
        int d = plat_enc(k);
        if (d && k == EN_SELECT) {
            ui.tempo += d;
            if (ui.tempo < 40) ui.tempo = 40;
            if (ui.tempo > 240) ui.tempo = 240;
            om_seq_set_tempo(ui.tempo);
        } else if (d && k >= EN_K1) {
            int p = k - EN_K1;
            const om_param_t *info = om_param_info(p);
            int v = fmo_state.par[p] + d * (p == P_TIME ? 10 : 1);
            if (v < info->lo) v = info->lo;
            if (v > info->hi) v = info->hi;
            fmo_state.par[p] = (int16_t)v;
            om_set(p, v);
            ui.controls_dirty = 1;
        }
    }

    for (k = 0; k < 64 && plat_midi_in(&pkt, 0); k++) {
        uint32_t st = (pkt >> 8) & 255u, note = (pkt >> 16) & 127u, vel = (pkt >> 24) & 127u;
        if (st == 0x90 && vel && note >= 53 && note <= 79)
            trigger_key((int)note - 53, (int)vel);
        if (st == 0xb0 && (note == 120 || note == 123))
            quiet();
    }

    plat_play_red(om_seq_recording);
    plat_leds((om_seq_playing ? (1u << B_PLAY) : 0u) | (om_seq_recording ? (1u << B_REC) : 0u),
              keys | om_active_keys);
}

static void draw_header(void)
{
    uint32_t ip = plat_wifi_ip();
    int st = plat_wifi_state();
    char info[24];
    cv_begin(240, 30, FMO_INK);
    cv_text(8, 7, &FONT_B, "FMO", FMO_PAPER);
    if (net_ap_active()) {
        cv_text(232 - text_w(&FONT_XS, "AP 192.168.1.1"), 9, &FONT_XS, "AP 192.168.1.1", RGB(140, 230, 175));
    } else if (ip) {
        fmt_ip(ip, info);
        cv_text(232 - text_w(&FONT_XS, info), 9, &FONT_XS, info, RGB(140, 230, 175));
    } else {
        const char *ws = st == WIFI_OFF ? "WIFI OFF" : st == WIFI_FAILED ? "WIFI ERR" : "WIFI...";
        cv_text(232 - text_w(&FONT_XS, ws), 9, &FONT_XS, ws, RGB(179, 211, 192));
    }
    cv_blit(0, 0);
    ui.header_dirty = 0;
}

static void draw_scene(uint32_t now)
{
    uint32_t i;
    int s, reacting = 0;
    for (i = 0; i < FMO_PUFFS; i++)
        if ((ui.puff_mask & (1u << i)) && now - ui.puff_at[i] < 160u)
            reacting = 1;
    /* Render 240x120 scene in three 40px strips to fit within 240x48 Wi-Fi canvas */
    for (s = 0; s < 3; s++) {
        cartoon_y0 = s * 40;
        cv_begin(240, 40, FMO_PAPER);
        for (i = 0; i < FMO_PUFFS; i++)
            if (ui.puff_mask & (1u << i))
                cartoon_puff(now - ui.puff_at[i], i);
        cartoon_man(reacting);
        cv_blit(0, (uint32_t)(30 + cartoon_y0));
    }
    ui.last_scene = now;
    ui.scene_dirty = 0;
}

static void draw_caption(void)
{
    const char *label = ui.message ? ui.message : ui.last >= 0 ? om_sample_name(ui.last) : "PRESS ANY KEY";
    cv_begin(240, 28, FMO_PAPER);
    if (ui.message) {
        cv_text((240 - text_w(&FONT_XS, label)) / 2, 1, &FONT_XS, label, FMO_INK);
        cv_text((240 - text_w(&FONT_XS, ui.sub)) / 2, 14, &FONT_XS, ui.sub, FMO_INK);
    } else {
        cv_text((240 - text_w(&FONT_S, label)) / 2, 4, &FONT_S, label, FMO_INK);
    }
    cv_blit(0, 150);
    ui.caption_dirty = 0;
}

static void draw_controls(void)
{
    static const char *const names[4] = {"1 REV", "2 DELAY", "3 TIME", "4 RPTS"};
    int k;
    char value[12];
    cv_begin(240, 46, FMO_INK);
    for (k = 0; k < 4; k++) {
        int x = k * 60, n;
        decimal(fmo_state.par[k], value);
        for (n = 0; value[n]; n++)
            ;
        if (k == P_TIME) {
            value[n++] = 'm';
            value[n++] = 's';
        } else {
            value[n++] = '%';
        }
        value[n] = 0;
        if (k)
            cv_rect(x, 8, 1, 31, RGB(76, 91, 100));
        cv_text(x + (60 - text_w(&FONT_XS, names[k])) / 2, 7, &FONT_XS, names[k], RGB(179, 211, 192));
        cv_text(x + (60 - text_w(&FONT_XS, value)) / 2, 24, &FONT_XS, value, C_WHITE);
    }
    cv_blit(0, 178);
    ui.controls_dirty = 0;
}

static void draw_status(void)
{
    char text[40], number[12];
    int n = 0, i;
    const char *mode = om_seq_recording ? "REC " : om_seq_playing ? "PLAY " : "STOP ";
    if (om_placeholder()) {
        text[n++] = 'T';
        text[n++] = ' ';
    }
    while (*mode)
        text[n++] = *mode++;
    decimal(om_seq_bpm, number);
    for (i = 0; number[i]; i++)
        text[n++] = number[i];
    text[n++] = ' ';
    text[n++] = 'B';
    text[n++] = 'P';
    text[n++] = 'M';
    if (om_seq_playing) {
        int step = om_seq_step + 1;
        text[n++] = ' ';
        text[n++] = (char)('0' + step / 10);
        text[n++] = (char)('0' + step % 10);
        text[n++] = '/';
        text[n++] = '1';
        text[n++] = '6';
    }
    text[n] = 0;
    cv_begin(240, 16, FMO_INK);
    cv_text((240 - text_w(&FONT_XS, text)) / 2, 2, &FONT_XS, text,
            om_seq_recording ? RGB(255, 162, 130) : RGB(179, 211, 192));
    cv_blit(0, 224);
    ui.status_dirty = 0;
}

void app_frame(void)
{
    uint32_t i, now, wsig;
    app_input_only();
    now = plat_ms();

    /* Auto-start open Wi-Fi hotspot (FartMachineOne @ 192.168.1.1) once radio is ready */
    if (!ui.http_started) {
        int st = plat_wifi_state();
        if (st == WIFI_CONNECTED && plat_wifi_ip()) {
            if (net_http_start() == 0) {
                char ipb[20];
                ui.http_started = 1;
                fmt_ip(plat_wifi_ip(), ipb);
                app_say("WEB REMOTE READY", ipb);
            }
        } else if (st == WIFI_ON || st == WIFI_FAILED) {
            if (net_ap_start("FartMachineOne") == 0) {
                ui.http_started = 1;
                app_say("WIFI: FartMachineOne", "http://192.168.1.1");
            }
        }
    }

    if (ui.message && (int32_t)(now - ui.deadline) >= 0) {
        ui.message = 0;
        ui.caption_dirty = 1;
    }
    for (i = 0; i < FMO_PUFFS; i++)
        if ((ui.puff_mask & (1u << i)) && now - ui.puff_at[i] >= FMO_PUFF_MS) {
            ui.puff_mask &= (uint8_t)~(1u << i);
            ui.scene_dirty = 1;
        }
    {
        uint32_t sig = ((uint32_t)om_seq_bpm << 16) | ((uint32_t)om_seq_step << 2) |
                       ((uint32_t)om_seq_playing << 1) | om_seq_recording;
        if (sig != ui.seq_signature) {
            ui.seq_signature = sig;
            ui.status_dirty = 1;
        }
    }
    wsig = ((uint32_t)plat_wifi_state() << 28) ^ ((uint32_t)net_ap_active() << 24) ^ plat_wifi_ip();
    if (wsig != ui.wifi_sig) {
        ui.wifi_sig = wsig;
        ui.header_dirty = 1;
    }

    if (ui.redraw) {
        ui.header_dirty = ui.scene_dirty = ui.caption_dirty = ui.controls_dirty = ui.status_dirty = 1;
        ui.redraw = 0;
    }
    if (ui.header_dirty)
        draw_header();
    if (ui.scene_dirty || (ui.puff_mask && now - ui.last_scene >= FMO_ANIM_MS))
        draw_scene(now);
    if (ui.caption_dirty)
        draw_caption();
    if (ui.controls_dirty)
        draw_controls();
    if (ui.status_dirty)
        draw_status();
}

#ifdef PLAT_HOST
int net_ap_start(const char *ssid) { (void)ssid; return 0; }
int net_ap_active(void) { return 0; }
int net_http_start(void) { return 0; }
int net_http_running(void) { return 0; }
uint32_t net_http_hits(void) { return 0; }
#endif
