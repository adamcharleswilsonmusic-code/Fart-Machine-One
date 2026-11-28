#!/usr/bin/env python3
"""Wrapper around base/tools/build.py that:
1. Links JieLi's AP Wi-Fi libraries (wl_wifi_ap.a + hostapd_and_wpasupplicant.a + hsm.a)
   instead of STA-only wl_wifi_sta_sfc.a.
2. Generates a patched copy of base/device/wifi.c (in app/build/) that initializes
   the radio directly in open AP_MODE ("FartMachineOne") and handles WIFI_EVENT_AP_START
   so radio_settle() completes cleanly without modifying the base/ git submodule.
"""
import pathlib
import sys

root = pathlib.Path(__file__).resolve().parent.parent
build_py = root / "base" / "tools" / "build.py"
src = build_py.read_text(encoding="utf-8")

old_libs = 'WIFI_LIBS = ["wl_wifi_sta_sfc.a", "wpasupplicant.a", "hsm.a"]'
new_libs = 'WIFI_LIBS = ["wl_wifi_ap.a", "hostapd_and_wpasupplicant.a", "hsm.a"]'
if old_libs not in src:
    raise SystemExit("build_wifi.py: could not find WIFI_LIBS in base/tools/build.py")
src = src.replace(old_libs, new_libs, 1)

# Generate patched wifi.c in app/build/ap_wifi.c and unity.c in app/build/ap_unity.c
out_dir = root / "app" / "build"
out_dir.mkdir(parents=True, exist_ok=True)

wifi_src = (root / "base" / "device" / "wifi.c").read_text(encoding="utf-8")
old_init = """    case WIFI_EVENT_MODULE_INIT: {                /* not started yet: the network it starts on */
        static struct wifi_store_info m;
        memset(&m, 0, sizeof m);
        m.mode = STA_MODE;
        wifi_try = 0;
        wifi_ssid[0] = 0;                         /* no network yet: a scan picks it (wifi_pick_start) */
        wifi_set_sta_connect_timeout(20);
        wifi_set_default_mode(&m, 1, 0);
        break;
    }"""
new_init = """    case WIFI_EVENT_MODULE_INIT: {                /* open AP mode: FartMachineOne @ 192.168.1.1 */
        extern void net_ap_lan_init(void);
        static struct wifi_store_info m;
        net_ap_lan_init();
        memset(&m, 0, sizeof m);
        m.mode = 2;                               /* AP_MODE */
        wf_cpy((char *)m.ssid[1], "FartMachineOne", sizeof m.ssid[1]);
        m.pwd[1][0] = 0;                          /* open network, no password */
        wifi_try = 0;
        wf_cpy(wifi_ssid, "FartMachineOne", sizeof wifi_ssid);
        wifi_set_default_mode(&m, 1, 0);
        break;
    }"""
if old_init not in wifi_src:
    raise SystemExit("build_wifi.py: could not find WIFI_EVENT_MODULE_INIT in base/device/wifi.c")
wifi_src = wifi_src.replace(old_init, new_init, 1)

old_sta_start = """    case WIFI_EVENT_STA_START:
        if (wifi_st == WIFI_STARTING) {"""
new_sta_start = """    case WIFI_EVENT_AP_START:
    case WIFI_EVENT_STA_START:
        if (wifi_st == WIFI_STARTING) {"""
if old_sta_start not in wifi_src:
    raise SystemExit("build_wifi.py: could not find WIFI_EVENT_STA_START in base/device/wifi.c")
wifi_src = wifi_src.replace(old_sta_start, new_sta_start, 1)

ap_wifi = out_dir / "ap_wifi.c"
ap_wifi.write_text(wifi_src, encoding="utf-8")

unity_src = (root / "base" / "device" / "unity.c").read_text(encoding="utf-8")
old_inc = '#include "wifi.c"'
new_inc = f'#include "{ap_wifi.as_posix()}"'
if old_inc not in unity_src:
    raise SystemExit("build_wifi.py: could not find #include \"wifi.c\" in base/device/unity.c")
unity_src = unity_src.replace(old_inc, new_inc, 1)
ap_unity = out_dir / "ap_unity.c"
ap_unity.write_text(unity_src, encoding="utf-8")

old_unity_ref = 'SRC / "device" / "unity.c"'
new_unity_ref = f'"-I", "{(root / "base" / "device").as_posix()}", pathlib.Path("{ap_unity.as_posix()}")'
if old_unity_ref not in src:
    raise SystemExit("build_wifi.py: could not find device/unity.c reference in base/tools/build.py")
src = src.replace(old_unity_ref, new_unity_ref)

sys.path.insert(0, str(build_py.parent))
ns = {"__file__": str(build_py), "__name__": "__main__", "pathlib": pathlib}
exec(compile(src, str(build_py), "exec"), ns)
