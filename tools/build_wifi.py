#!/usr/bin/env python3
"""Wrapper around base/tools/build.py that:
1. Links JieLi's AP Wi-Fi libraries (wl_wifi_ap.a + hostapd_and_wpasupplicant.a + hsm.a)
   instead of STA-only wl_wifi_sta_sfc.a.
2. Generates a patched copy of base/device/wifi.c (in app/build/) that initializes
   the radio directly in open AP_MODE ("FartMachineOne") and handles WIFI_EVENT_AP_START.
3. Generates a patched copy of base/ble/wifi/wifi_shim.c (in app/build/) that returns
   the real JieLi WL_AP_DAT configuration (SSID=FartMachineOne, Channel=6, OPEN/NONE,
   BeaconPeriod=100, RadioOn=1) instead of empty "" from GET_WL_AP_DAT().
All without modifying the base/ git submodule.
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

out_dir = root / "app" / "build"
out_dir.mkdir(parents=True, exist_ok=True)

# 1. Patch device/wifi.c -> app/build/ap_wifi.c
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

# 2. Patch device/unity.c -> app/build/ap_unity.c
unity_src = (root / "base" / "device" / "unity.c").read_text(encoding="utf-8")
old_inc = '#include "wifi.c"'
new_inc = f'#include "{ap_wifi.as_posix()}"'
if old_inc not in unity_src:
    raise SystemExit('build_wifi.py: could not find #include "wifi.c" in base/device/unity.c')
unity_src = unity_src.replace(old_inc, new_inc, 1)
ap_unity = out_dir / "ap_unity.c"
ap_unity.write_text(unity_src, encoding="utf-8")

old_unity_ref = 'SRC / "device" / "unity.c"'
new_unity_ref = f'"-I", "{(root / "base" / "device").as_posix()}", pathlib.Path("{ap_unity.as_posix()}")'
if old_unity_ref not in src:
    raise SystemExit("build_wifi.py: could not find device/unity.c reference in base/tools/build.py")
src = src.replace(old_unity_ref, new_unity_ref)

# 3. Patch ble/wifi/wifi_shim.c -> app/build/ap_wifi_shim.c with real WL_AP_DAT
shim_src = (root / "base" / "ble" / "wifi" / "wifi_shim.c").read_text(encoding="utf-8")
old_ap_dat = '''const char *GET_WL_AP_DAT(void) { return ""; }
int GET_WL_AP_DAT_LEN(void) { return 0; }'''
new_ap_dat = r'''static const char WL_AP_DAT[] =
"Default\n"
"MacAddress=00:00:00:00:00:00\n"
"CountryRegion=0\n"
"CountryRegionABand=0\n"
"CountryCode=US\n"
"BssidNum=1\n"
"MaxStaNum=2\n"
"IdleTimeout=300\n"
"SSID=FartMachineOne\n"
"WirelessMode=9\n"
"TxRate=0\n"
"Channel=6\n"
"BasicRate=15\n"
"BeaconPeriod=100\n"
"DtimPeriod=1\n"
"TxPower=100\n"
"DisableOLBC=0\n"
"BGProtection=0\n"
"TxAntenna=\n"
"RxAntenna=\n"
"TxPreamble=1\n"
"RTSThreshold=2347\n"
"FragThreshold=2346\n"
"TxBurst=0\n"
"PktAggregate=0\n"
"TurboRate=0\n"
"WmmCapable=0\n"
"APSDCapable=0\n"
"DLSCapable=0\n"
"APAifsn=3;7;1;1\n"
"APCwmin=4;4;3;2\n"
"APCwmax=6;10;4;3\n"
"APTxop=0;0;94;47\n"
"APACM=0;0;0;0\n"
"BSSAifsn=3;7;2;2\n"
"BSSCwmin=4;4;3;2\n"
"BSSCwmax=10;10;4;3\n"
"BSSTxop=0;0;94;47\n"
"BSSACM=0;0;0;0\n"
"AckPolicy=0;0;0;0\n"
"NoForwarding=0\n"
"NoForwardingBTNBSSID=0\n"
"HideSSID=0\n"
"StationKeepAlive=0\n"
"ShortSlot=1\n"
"AutoChannelSelect=0\n"
"IEEE8021X=0\n"
"IEEE80211H=0\n"
"CSPeriod=10\n"
"WirelessEvent=0\n"
"IdsEnable=0\n"
"AuthFloodThreshold=32\n"
"AssocReqFloodThreshold=32\n"
"ReassocReqFloodThreshold=32\n"
"ProbeReqFloodThreshold=32\n"
"DisassocFloodThreshold=32\n"
"DeauthFloodThreshold=32\n"
"EapReqFooldThreshold=32\n"
"PreAuth=0\n"
"AuthMode=OPEN\n"
"EncrypType=NONE\n"
"RekeyInterval=0\n"
"RekeyMethod=DISABLE\n"
"PMKCachePeriod=10\n"
"WPAPSK=\n"
"DefaultKeyID=1\n"
"Key1Type=0\n"
"Key1Str=\n"
"Key2Type=0\n"
"Key2Str=\n"
"Key3Type=0\n"
"Key3Str=\n"
"Key4Type=0\n"
"Key4Str=\n"
"HSCounter=0\n"
"AccessPolicy0=0\n"
"AccessControlList0=\n"
"AccessPolicy1=0\n"
"AccessControlList1=\n"
"AccessPolicy2=0\n"
"AccessControlList2=\n"
"AccessPolicy3=0\n"
"AccessControlList3=\n"
"WdsEnable=0\n"
"WdsEncrypType=NONE\n"
"WdsList=\n"
"WdsKey=\n"
"RADIUS_Server=192.168.2.3\n"
"RADIUS_Port=1812\n"
"RADIUS_Key=ralink\n"
"own_ip_addr=192.168.1.1\n"
"EAPifname=br0\n"
"PreAuthifname=br0\n"
"HT_HTC=0\n"
"HT_RDG=1\n"
"HT_EXTCHA=0\n"
"HT_LinkAdapt=0\n"
"HT_OpMode=0\n"
"HT_MpduDensity=4\n"
"HT_BW=0\n"
"HT_BADecline=0\n"
"HT_AutoBA=1\n"
"HT_AMSDU=0\n"
"HT_BAWinSize=64\n"
"HT_GI=0\n"
"HT_MCS=33\n"
"RadioOn=1\n"
"PMFMFPC=0\n"
"PMFMFPR=0\n"
"PMFSHA256=0";
const char *GET_WL_AP_DAT(void) { return WL_AP_DAT; }
int GET_WL_AP_DAT_LEN(void) { return (int)(sizeof(WL_AP_DAT) - 1); }'''
if old_ap_dat not in shim_src:
    raise SystemExit("build_wifi.py: could not find GET_WL_AP_DAT in base/ble/wifi/wifi_shim.c")
shim_src = shim_src.replace(old_ap_dat, new_ap_dat, 1)
ap_shim = out_dir / "ap_wifi_shim.c"
ap_shim.write_text(shim_src, encoding="utf-8")

# Redirect wifi_shim.c compilation in build.py to app/build/ap_wifi_shim.c
old_wifi_loop = 'for f in (SRC / "ble" / "wifi").glob("*.c"):'
new_wifi_loop = f'for f in [pathlib.Path("{ap_shim.as_posix()}") if p.name == "wifi_shim.c" else p for p in (SRC / "ble" / "wifi").glob("*.c")]:'
if old_wifi_loop not in src:
    raise SystemExit("build_wifi.py: could not find ble/wifi loop in base/tools/build.py")
src = src.replace(old_wifi_loop, new_wifi_loop, 1)

sys.path.insert(0, str(build_py.parent))
ns = {"__file__": str(build_py), "__name__": "__main__", "pathlib": pathlib}
exec(compile(src, str(build_py), "exec"), ns)
