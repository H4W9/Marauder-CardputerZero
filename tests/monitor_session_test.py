#!/usr/bin/env python3
import importlib.machinery
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
module = importlib.machinery.SourceFileLoader(
    "monitor_session", str(ROOT / "src/platform/helpers/monitor-session")
).load_module()

bssid = b"02:13:37:12:34:56"
station = b"02:aa:bb:cc:dd:ee"
frame = module.deauth_frame(bssid, station)
assert len(frame) == 34
assert frame[:8] == b"\x00\x00\x08\x00\x00\x00\x00\x00"
assert frame[8:10] == b"\xc0\x00"
assert frame[12:18] == module.mac_bytes(station)
assert frame[18:24] == module.mac_bytes(bssid)
assert frame[24:30] == module.mac_bytes(bssid)
assert frame[-2:] == b"\x07\x00"

reverse = module.deauth_frame(bssid, station, False)
assert reverse[12:18] == module.mac_bytes(bssid)
assert reverse[18:24] == module.mac_bytes(station)
assert reverse[24:30] == module.mac_bytes(bssid)
sequenced = module.deauth_frame(bssid, station, True, 0x123)
assert sequenced[30:32] == b"\x30\x12"

parsed = module.parse_deauth_request(
    b"DEAUTH 02:13:37:12:34:56 02:AA:BB:CC:DD:EE 3\n", 96
)
assert parsed == (bssid, station, 3, 6)
assert module.parse_deauth_request(
    b"DEAUTH 02:13:37:12:34:56 ff:ff:ff:ff:ff:ff 3\n", 3
)[3] == 3

for invalid, budget in (
    (b"DEAUTH 02:13:37:12:34:56 00:00:00:00:00:00 3\n", 96),
    (b"DEAUTH 02:13:37:12:34:56 02:13:37:12:34:56 3\n", 96),
    (b"DEAUTH 02:13:37:12:34:56 02:aa:bb:cc:dd:ee 3\n", 5),
    (b"DEAUTH malformed\n", 96),
):
    try:
        module.parse_deauth_request(invalid, budget)
        raise AssertionError("invalid request accepted")
    except ValueError:
        pass
