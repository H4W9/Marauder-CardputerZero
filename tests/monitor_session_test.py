#!/usr/bin/env python3
import importlib.machinery
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
module = importlib.machinery.SourceFileLoader(
    "monitor_session", str(ROOT / "src/platform/helpers/monitor-session")
).load_module()

assert module.channel_for_frequency(2412) == 1
assert module.channel_for_frequency(2484) == 14
assert module.channel_for_frequency(5180) == 36
assert module.channel_for_frequency(5955) == 1
assert module.channel_for_frequency(1234) == 0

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

csa = module.csa_frame(bssid, b"Lab", 6, 11, 2437, 100, 0x0431, 0x321)
assert csa[8:10] == b"\x80\x00"
assert csa[12:18] == b"\xff" * 6
assert csa[18:24] == module.mac_bytes(bssid)
assert csa[24:30] == module.mac_bytes(bssid)
assert csa[30:32] == b"\x10\x32"
assert csa[40:42] == b"\x64\x00"
assert csa[42:44] == b"\x31\x04"
assert csa[44:49] == b"\x00\x03Lab"
assert b"\x03\x01\x06" in csa
assert csa[-5:] == b"\x25\x03\x01\x0b\xff"
five_ghz = module.csa_frame(bssid, b"Five", 36, 40, 5180)
assert b"\x03\x01\x24" not in five_ghz
assert b"\x01\x08\x8c\x12\x98\x24\xb0\x48\x60\x6c" in five_ghz
assert five_ghz[-5:] == b"\x25\x03\x01\x28\xff"

class PartialRadio:
    def __init__(self, *args): self.sends = 0
    def __enter__(self): return self
    def __exit__(self, *args): pass
    def settimeout(self, value): pass
    def bind(self, value): pass
    def send(self, frame):
        self.sends += 1
        return len(frame) if self.sends <= 3 else 0

real_socket = module.socket.socket
module.socket.socket = PartialRadio
try:
    assert module.transmit_csa("wlan1", bssid, b"Lab", 2437, 6, 11, 100, 0x31, 3) == 3
finally:
    module.socket.socket = real_socket

csa_request = module.parse_csa_request(
    b"CSA 02:13:37:12:34:56 2437 2462 100 1073 4c6162 3\n", 96
)
assert csa_request == (bssid, b"Lab", 2437, 2462, 6, 11, 100, 1073, 3, 6)
assert module.parse_csa_request(
    b"CSA 02:13:37:12:34:56 2437 2462 100 0 - 1\n", 2
)[1] == b""

for invalid, budget in (
    (b"CSA 02:13:37:12:34:56 2437 2437 100 49 4c6162 3\n", 96),
    (b"CSA 02:13:37:12:34:56 2437 5180 100 49 4c6162 3\n", 96),
    (b"CSA 02:13:37:12:34:56 5955 5975 100 49 4c6162 3\n", 96),
    (b"CSA ff:ff:ff:ff:ff:ff 2437 2462 100 49 4c6162 3\n", 96),
    (b"CSA 02:13:37:12:34:56 2437 2462 100 49 4c6162 3\n", 5),
    (b"CSA malformed\n", 96),
    (b"DEAUTH 02:13:37:12:34:56 00:00:00:00:00:00 3\n", 96),
    (b"DEAUTH 02:13:37:12:34:56 02:13:37:12:34:56 3\n", 96),
    (b"DEAUTH 02:13:37:12:34:56 02:aa:bb:cc:dd:ee 3\n", 5),
    (b"DEAUTH malformed\n", 96),
):
    try:
        parser = module.parse_csa_request if invalid.startswith(b"CSA") else module.parse_deauth_request
        parser(invalid, budget)
        raise AssertionError("invalid request accepted")
    except ValueError:
        pass
