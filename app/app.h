/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdint.h>
#include "plat.h"
#include "omni.h"

#define APP_NAME "FMO WIFI"
#define APP_SPLASH_RGB RGB(242, 120, 72)
#define APP_BLOCK 256u
#define APP_CANVAS_PX (240u * 48u)       /* strip rendering so Wi-Fi has RAM */
#define APP_BIG_FONT FONT_M              /* save 20 KB of flash in Wi-Fi builds */

/* Store objects placed above app_end (0xCE000) */
enum { OBJ_PANEL, OBJ_BLE, OBJ_WIFI, OBJ_NOBJ };
#define APP_STORE_MAP {0xDC000u, 0xDE000u, 0xDA000u}

/* Platform contract */
void app_init(void);
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);
void app_panic(void);
void app_ui_init(void);
void app_frame(void);
void app_input_only(void);
void app_say(const char *a, const char *b);

/* Shared UI/Web state and lock-free web->main-loop command queue */
enum {
    WCMD_TRIGGER = 1,
    WCMD_SET_PARAM,
    WCMD_SET_BPM,
    WCMD_TOGGLE_PLAY,
    WCMD_TOGGLE_REC,
    WCMD_CLEAR,
    WCMD_PANIC,
    WCMD_SET_STEP,
    WCMD_RANDOM_BEAT
};

typedef struct {
    int16_t par[P_NPARAMS];
} fmo_state_t;

extern fmo_state_t fmo_state;

void web_cmd_push(uint8_t type, int16_t a, int16_t b, int16_t c);
int web_cmd_pop(uint8_t *type, int16_t *a, int16_t *b, int16_t *c);

/* net.c (built apart with lwIP headers): open Wi-Fi AP + embedded HTTP server on port 80 */
int net_ap_start(const char *ssid);
int net_ap_active(void);
int net_http_start(void);
int net_http_running(void);
uint32_t net_http_hits(void);
