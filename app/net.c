/* SPDX-License-Identifier: GPL-3.0-only */
/* Embedded HTTP server on port 80 running in its own lwIP task (plat_net_task).
 * Serves the single-page web UI at GET / and JSON/control endpoints under /api/. */
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "lwip/sockets.h"
#include "lwip.h"
#include "app.h"
#include "web_ui.h"

extern int wifi_enter_ap_mode(char *ap_ssid, char *ap_pwd);
extern int wifi_is_on(void);
extern void os_time_dly(int ticks);
const char wifi_ap_scan_support = 0;

static volatile int http_running, ap_active;
static volatile uint32_t http_hits;
static char ap_ssid_buf[33];

static char *put_str(char *d, const char *s)
{
    while (*s)
        *d++ = *s++;
    *d = 0;
    return d;
}

static char *put_u32(char *d, uint32_t v)
{
    char t[12];
    int k = 0;
    do {
        t[k++] = (char)('0' + v % 10u);
        v /= 10u;
    } while (v);
    while (k)
        *d++ = t[--k];
    *d = 0;
    return d;
}

static int parse_int_param(const char *query, const char *key, int def)
{
    size_t klen = strlen(key);
    const char *p = query;
    while (p && *p) {
        if (strncmp(p, key, klen) == 0 && p[klen] == '=') {
            const char *v = p + klen + 1;
            int neg = 0, acc = 0;
            if (*v == '-') {
                neg = 1;
                v++;
            }
            while (*v >= '0' && *v <= '9') {
                acc = acc * 10 + (*v - '0');
                v++;
            }
            return neg ? -acc : acc;
        }
        p = strchr(p, '&');
        if (p)
            p++;
    }
    return def;
}

static int has_str_param(const char *query, const char *key, const char *val)
{
    size_t klen = strlen(key), vlen = strlen(val);
    const char *p = query;
    while (p && *p) {
        if (strncmp(p, key, klen) == 0 && p[klen] == '=') {
            const char *v = p + klen + 1;
            if (strncmp(v, val, vlen) == 0 && (v[vlen] == 0 || v[vlen] == '&' || v[vlen] == ' '))
                return 1;
        }
        p = strchr(p, '&');
        if (p)
            p++;
    }
    return 0;
}

static void send_all(int s, const char *data, size_t len)
{
    size_t sent = 0;
    while (sent < len) {
        int n = send(s, data + sent, len - sent, 0);
        if (n <= 0)
            break;
        sent += (size_t)n;
    }
}

static void send_response(int s, const char *ctype, const char *body, size_t blen)
{
    char hdr[192], *q = hdr;
    q = put_str(q, "HTTP/1.1 200 OK\r\nContent-Type: ");
    q = put_str(q, ctype);
    q = put_str(q, "\r\nContent-Length: ");
    q = put_u32(q, (uint32_t)blen);
    q = put_str(q, "\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n");
    send_all(s, hdr, (size_t)(q - hdr));
    if (blen)
        send_all(s, body, blen);
}

static void handle_client(int c)
{
    char req[512];
    char body[384];
    int n, ms = 1500;
    char *path, *sp, *q;
    setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &ms, sizeof ms);
    setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, &ms, sizeof ms);
    n = recv(c, req, sizeof req - 1u, 0);
    if (n <= 0)
        return;
    req[n] = 0;
    if (strncmp(req, "GET ", 4) != 0) {
        static const char bad[] = "HTTP/1.1 405 Method Not Allowed\r\nConnection: close\r\n\r\n";
        send_all(c, bad, sizeof bad - 1u);
        return;
    }
    path = req + 4;
    sp = strchr(path, ' ');
    if (sp)
        *sp = 0;
    q = strchr(path, '?');
    if (q)
        *q++ = 0;
    http_hits++;

    if (strcmp(path, "/") == 0 || strcmp(path, "/index.html") == 0) {
        send_response(c, "text/html; charset=utf-8", WEB_UI_HTML, sizeof WEB_UI_HTML - 1u);
        return;
    }
    if (strcmp(path, "/api/state") == 0) {
        char *p = body;
        int i;
        p = put_str(p, "{\"playing\":");
        p = put_u32(p, om_seq_playing);
        p = put_str(p, ",\"recording\":");
        p = put_u32(p, om_seq_recording);
        p = put_str(p, ",\"step\":");
        p = put_u32(p, om_seq_step);
        p = put_str(p, ",\"bpm\":");
        p = put_u32(p, om_seq_bpm);
        p = put_str(p, ",\"rev\":");
        p = put_u32(p, (uint32_t)fmo_state.par[P_REVERB]);
        p = put_str(p, ",\"dly\":");
        p = put_u32(p, (uint32_t)fmo_state.par[P_DELAY]);
        p = put_str(p, ",\"time\":");
        p = put_u32(p, (uint32_t)fmo_state.par[P_TIME]);
        p = put_str(p, ",\"fb\":");
        p = put_u32(p, (uint32_t)fmo_state.par[P_FEEDBACK]);
        p = put_str(p, ",\"steps\":[");
        for (i = 0; i < FMO_STEPS; i++) {
            if (i)
                *p++ = ',';
            p = put_u32(p, om_seq_mask[i] & 0x3FFu);
        }
        p = put_str(p, "]}");
        send_response(c, "application/json", body, (size_t)(p - body));
        return;
    }
    if (strcmp(path, "/api/play") == 0) {
        int k = parse_int_param(q, "k", 0);
        int v = parse_int_param(q, "v", 127);
        web_cmd_push(WCMD_TRIGGER, (int16_t)k, (int16_t)v, 0);
        send_response(c, "application/json", "{\"ok\":1}", 8);
        return;
    }
    if (strcmp(path, "/api/set") == 0) {
        int p = parse_int_param(q, "p", 0);
        int v = parse_int_param(q, "v", 0);
        web_cmd_push(WCMD_SET_PARAM, (int16_t)p, (int16_t)v, 0);
        send_response(c, "application/json", "{\"ok\":1}", 8);
        return;
    }
    if (strcmp(path, "/api/bpm") == 0) {
        int v = parse_int_param(q, "v", 120);
        web_cmd_push(WCMD_SET_BPM, (int16_t)v, 0, 0);
        send_response(c, "application/json", "{\"ok\":1}", 8);
        return;
    }
    if (strcmp(path, "/api/step") == 0) {
        int s = parse_int_param(q, "s", 0);
        int k = parse_int_param(q, "k", 0);
        int on = parse_int_param(q, "on", 1);
        web_cmd_push(WCMD_SET_STEP, (int16_t)s, (int16_t)k, (int16_t)on);
        send_response(c, "application/json", "{\"ok\":1}", 8);
        return;
    }
    if (strcmp(path, "/api/rand") == 0) {
        web_cmd_push(WCMD_RANDOM_BEAT, (int16_t)(plat_ms() & 0x7FFFu), 0, 0);
        send_response(c, "application/json", "{\"ok\":1}", 8);
        return;
    }
    if (strcmp(path, "/api/transport") == 0) {
        if (has_str_param(q, "cmd", "play"))
            web_cmd_push(WCMD_TOGGLE_PLAY, 0, 0, 0);
        else if (has_str_param(q, "cmd", "rec"))
            web_cmd_push(WCMD_TOGGLE_REC, 0, 0, 0);
        else if (has_str_param(q, "cmd", "clear"))
            web_cmd_push(WCMD_CLEAR, 0, 0, 0);
        else if (has_str_param(q, "cmd", "panic"))
            web_cmd_push(WCMD_PANIC, 0, 0, 0);
        send_response(c, "application/json", "{\"ok\":1}", 8);
        return;
    }
    {
        static const char nf[] = "HTTP/1.1 404 Not Found\r\nConnection: close\r\n\r\nNot Found";
        send_all(c, nf, sizeof nf - 1u);
    }
}

void net_ap_lan_init(void)
{
    struct lan_setting lan = {
        .WIRELESS_IP_ADDR0 = 192, .WIRELESS_IP_ADDR1 = 168,
        .WIRELESS_IP_ADDR2 = 1,   .WIRELESS_IP_ADDR3 = 1,
        .WIRELESS_NETMASK0 = 255, .WIRELESS_NETMASK1 = 255,
        .WIRELESS_NETMASK2 = 255, .WIRELESS_NETMASK3 = 0,
        .WIRELESS_GATEWAY0 = 192, .WIRELESS_GATEWAY1 = 168,
        .WIRELESS_GATEWAY2 = 1,   .WIRELESS_GATEWAY3 = 1,
        .SERVER_IPADDR1 = 192,    .SERVER_IPADDR2 = 168,
        .SERVER_IPADDR3 = 1,      .SERVER_IPADDR4 = 1,
        .CLIENT_IPADDR1 = 192,    .CLIENT_IPADDR2 = 168,
        .CLIENT_IPADDR3 = 1,      .CLIENT_IPADDR4 = 2,
        .SUB_NET_MASK1 = 255,     .SUB_NET_MASK2 = 255,
        .SUB_NET_MASK3 = 255,     .SUB_NET_MASK4 = 0,
    };
    net_set_lan_info(&lan);
}

static void ap_and_http_task(void *arg)
{
    int srv, opt = 1;
    struct sockaddr_in a;
    if (arg) {
        net_ap_lan_init();
        wifi_enter_ap_mode(ap_ssid_buf, "");
        os_time_dly(10);
        ap_active = 1;
    }
    srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) {
        http_running = 0;
        return;
    }
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof opt);
    memset(&a, 0, sizeof a);
    a.sin_len = sizeof a;
    a.sin_family = AF_INET;
    a.sin_port = htons(80);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(srv, (struct sockaddr *)&a, sizeof a) < 0 || listen(srv, 4) < 0) {
        closesocket(srv);
        http_running = 0;
        return;
    }
    for (;;) {
        struct sockaddr_in ca;
        socklen_t cl = sizeof ca;
        int c = accept(srv, (struct sockaddr *)&ca, &cl);
        if (c < 0)
            continue;
        handle_client(c);
        closesocket(c);
    }
}

int net_ap_start(const char *ssid)
{
    unsigned i;
    if (http_running)
        return 0;
    for (i = 0; i + 1u < sizeof ap_ssid_buf && ssid && ssid[i]; i++)
        ap_ssid_buf[i] = ssid[i];
    ap_ssid_buf[i] = 0;
    http_running = 1;
    if (plat_net_task(ap_and_http_task, (void *)1, "fmo_http") != 0) {
        http_running = 0;
        return -1;
    }
    return 0;
}

int net_http_start(void)
{
    if (http_running)
        return 0;
    ap_active = 1;
    http_running = 1;
    if (plat_net_task(ap_and_http_task, 0, "fmo_http") != 0) {
        http_running = 0;
        return -1;
    }
    return 0;
}

int net_ap_active(void) { return ap_active; }
int net_http_running(void) { return http_running; }
uint32_t net_http_hits(void) { return http_hits; }
