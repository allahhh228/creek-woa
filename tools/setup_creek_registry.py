#!/usr/bin/env python3
import sys, shutil, struct, hivex
def set_dw(h, n, k, v): h.node_set_value(n, {"key": k, "t": 4, "value": struct.pack("<I", v)})
def set_sz(h, n, k, s): h.node_set_value(n, {"key": k, "t": 1, "value": (s + "\x00").encode("utf-16le")})
def set_msz(h, n, k, items): h.node_set_value(n, {"key": k, "t": 7, "value": b"".join((x + "\x00").encode("utf-16le") for x in items) + b"\x00\x00"})
sys_p = sys.argv[1]
h = hivex.Hivex(sys_p, write=True)
cs = h.node_get_child(h.root(), "ControlSet001")
svcs = h.node_get_child(cs, "Services")
sys_k = h.node_get_child(h.node_get_child(h.node_get_child(cs, "Enum"), "ROOT"), "SYSTEM")
drivers = [
    ("TopazDisplay",   "0010", r"Root\TopazDisplay",   r"\SystemRoot\System32\drivers\TopazDisplay.sys",   "{4d36e968-e325-11ce-bfc1-08002be10318}", "Display", None),
    ("TopazBacklight", "0011", r"Root\TopazBacklight", r"\SystemRoot\System32\drivers\TopazBacklight.sys", "{4d36e97d-e325-11ce-bfc1-08002be10318}", "System",  None),
    ("TopazCpu",       "0012", r"Root\TopazCpu",       r"\SystemRoot\System32\drivers\TopazCpu.sys",       "{4d36e97d-e325-11ce-bfc1-08002be10318}", "System",  None),
    ("TopazRpm",       "0013", r"Root\TopazRpm",       r"\SystemRoot\System32\drivers\TopazRpm.sys",       "{4d36e97d-e325-11ce-bfc1-08002be10318}", "System",  None),
    ("TopazButtons",   "0014", r"Root\TopazButtons",   r"\SystemRoot\System32\drivers\TopazButtons.sys",   "{4d36e97d-e325-11ce-bfc1-08002be10318}", "System",  ["vhf"]),
    ("CreekOtg",       "0015", r"Root\CreekOtg",       r"\SystemRoot\System32\drivers\CreekOtg.sys",       "{4d36e97d-e325-11ce-bfc1-08002be10318}", "System",  None),
]
for name, slot, hwid, img, guid, cls, upper in drivers:
    s = h.node_get_child(svcs, name) or h.node_add_child(svcs, name)
    set_dw(h, s, "Type", 1); set_dw(h, s, "Start", 3); set_dw(h, s, "ErrorControl", 1)
    set_sz(h, s, "ImagePath", img); set_sz(h, s, "DisplayName", name)
    d = h.node_get_child(sys_k, slot) or h.node_add_child(sys_k, slot)
    set_msz(h, d, "HardwareID", [hwid]); set_sz(h, d, "Service", name)
    set_sz(h, d, "ClassGUID", guid); set_sz(h, d, "Class", cls); set_sz(h, d, "DeviceDesc", name)
    set_dw(h, d, "ConfigFlags", 0); set_dw(h, d, "Capabilities", 0)
    if upper: set_msz(h, d, "UpperFilters", upper)
pwr = h.node_get_child(h.node_get_child(cs, "Control"), "Power")
ps = h.node_get_child(h.node_get_child(pwr, "User"), "PowerSchemes") if pwr else None
for scheme in (h.node_children(ps) if ps else []):
    disp = h.node_get_child(scheme, "7516b95f-f776-4464-8c53-06167f40cc99")
    vid = h.node_get_child(disp, "3c0bc021-c8a8-4e07-a973-6b14cbcb2b7e") if disp else None
    if vid: set_dw(h, vid, "ACSettingIndex", 0); set_dw(h, vid, "DCSettingIndex", 0)
    slp = h.node_get_child(scheme, "238c9fa8-0aad-41ed-83f4-97be242c8f20")
    stby = h.node_get_child(slp, "29f6c1db-86da-48c5-9fdb-f2b67b1f44da") if slp else None
    if stby: set_dw(h, stby, "ACSettingIndex", 0); set_dw(h, stby, "DCSettingIndex", 0)
h.commit(sys_p + ".new"); shutil.move(sys_p + ".new", sys_p)
print("SYSTEM_HIVE_READY_OK")
