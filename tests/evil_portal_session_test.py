#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
import datetime
import http.client
import importlib.machinery
import io
import json
import os
from pathlib import Path
import shutil
import socket
import stat
import subprocess
import tempfile
import threading
import types

ROOT = Path(__file__).resolve().parents[1]
module = importlib.machinery.SourceFileLoader(
    "evil_portal_session", str(ROOT / "src/platform/helpers/evil-portal-session")
).load_module()


def expect_invalid(call):
    try:
        call()
        raise AssertionError("invalid input accepted")
    except ValueError:
        pass


def request_line(interface, ifindex, channel, ssid, password, path):
    fields = (
        b"START",
        interface.encode().hex().encode(),
        str(ifindex).encode(),
        str(channel).encode(),
        ssid.hex().encode(),
        password.hex().encode(),
        os.fsencode(path).hex().encode(),
    )
    return b"\t".join(fields) + b"\n"


scratch = Path(tempfile.mkdtemp(prefix="evil-portal-helper-test-"))
try:
    uid = os.getuid()
    home = scratch / "home"
    portal = home / "Documents" / "Marauder" / "portal"
    portal.mkdir(parents=True)
    html_path = portal / "login.html"
    html = b"<html><form method=post><input name=user><input name=password></form></html>"
    html_path.write_bytes(html)

    line = request_line("wlan9", 17, 36, b"Lab Portal", b"secretpass", html_path)
    config = module.parse_start_line(line)
    assert config.interface == "wlan9" and config.ifindex == 17 and config.channel == 36
    assert config.ssid == b"Lab Portal" and config.password == b"secretpass"
    assert module.channel_frequency(1) == 2412
    assert module.channel_frequency(14) == 2484
    assert module.channel_frequency(36) == 5180
    assert module.channel_frequency(15) == 0
    assert module.deterministic_network(17) == ("10.77.18", "10.77.18.1")

    expect_invalid(lambda: module.parse_start_line(line.rstrip(b"\n")))
    expect_invalid(lambda: module.parse_start_line(request_line(
        "bad/name", 17, 36, b"Lab", b"", html_path)))
    expect_invalid(lambda: module.parse_start_line(request_line(
        "wlan9", 17, 15, b"Lab", b"", html_path)))
    expect_invalid(lambda: module.parse_start_line(request_line(
        "wlan9", 17, 6, b"", b"", html_path)))
    expect_invalid(lambda: module.parse_start_line(request_line(
        "wlan9", 17, 6, b"Lab", b"short", html_path)))

    assert module.open_portal_html(str(html_path), uid, str(home)) == html
    outside = scratch / "outside.html"
    outside.write_text("outside")
    expect_invalid(lambda: module.open_portal_html(str(outside), uid, str(home)))
    link = portal / "linked.html"
    link.symlink_to(html_path)
    expect_invalid(lambda: module.open_portal_html(str(link), uid, str(home)))
    link.unlink()
    os.link(html_path, link)
    expect_invalid(lambda: module.open_portal_html(str(html_path), uid, str(home)))
    link.unlink()

    credentials, credentials_path = module.create_credentials_file(
        str(home), uid, os.getgid(),
        datetime.datetime(2026, 12, 1, tzinfo=datetime.timezone.utc))
    credentials.write("{}\n")
    credentials.close()
    credential_root = home / "Documents" / "Marauder" / "credentials"
    assert stat.S_IMODE(credential_root.stat().st_mode) == 0o700
    assert stat.S_IMODE(Path(credentials_path).stat().st_mode) == 0o600
    assert Path(credentials_path).stat().st_uid == uid
    assert Path(credentials_path).stat().st_gid == os.getgid()

    if uid:
        fake_record = types.SimpleNamespace(pw_dir=str(home))
        assert module.caller_identity(
            {"SUDO_UID": str(uid), "SUDO_GID": str(os.getgid())},
            lambda value: fake_record) == (uid, os.getgid(), str(home))
        expect_invalid(lambda: module.caller_identity({}, lambda value: fake_record))

    real_geteuid = module.os.geteuid
    real_getegid = module.os.getegid
    real_setgroups = module.os.setgroups
    real_setresgid = module.os.setresgid
    real_setresuid = module.os.setresuid
    identity = {"uid": 0, "gid": 0}
    privilege_calls = []
    module.os.geteuid = lambda: identity["uid"]
    module.os.getegid = lambda: identity["gid"]
    module.os.setgroups = lambda groups: privilege_calls.append(("groups", groups))
    module.os.setresgid = lambda real, effective, saved: (
        privilege_calls.append(("gid", real, effective, saved)),
        identity.__setitem__("gid", effective))[-1]
    module.os.setresuid = lambda real, effective, saved: (
        privilege_calls.append(("uid", real, effective, saved)),
        identity.__setitem__("uid", effective))[-1]
    try:
        module.drop_privileges(1234, 5678)
    finally:
        module.os.geteuid = real_geteuid
        module.os.getegid = real_getegid
        module.os.setgroups = real_setgroups
        module.os.setresgid = real_setresgid
        module.os.setresuid = real_setresuid
    assert privilege_calls == [
        ("groups", []), ("gid", 5678, 5678, 5678), ("uid", 1234, 1234, 1234)]

    peer, control = socket.socketpair(socket.AF_UNIX, socket.SOCK_STREAM)
    control_output = os.dup(control.fileno())
    try:
        module.validate_control_socket(uid, control.fileno(), control_output)
        expect_invalid(lambda: module.validate_control_socket(uid + 1, control.fileno(), control_output))
    finally:
        os.close(control_output)
        control.close()
        peer.close()
    pipe_read, pipe_write = os.pipe()
    try:
        expect_invalid(lambda: module.validate_control_socket(uid, pipe_read, pipe_write))
    finally:
        os.close(pipe_read)
        os.close(pipe_write)

    secure = module.hostapd_config(config)
    assert "ssid2=4c616220506f7274616c" in secure
    assert "wpa=2" in secure and "wpa_psk=" in secure
    assert "secretpass" not in secure
    open_config = module.hostapd_config(module.Config("wlan9", 17, 6, b"Open", b"", str(html_path)))
    assert "wpa=0" in open_config and "wpa_psk" not in open_config
    dns = module.dnsmasq_config(config, "10.77.18", "10.77.18.1")
    assert "address=/#/10.77.18.1" in dns and "dhcp-range=10.77.18.10,10.77.18.200" in dns
    assert "dhcp-authoritative" in dns
    assert "dhcp-option=114,http://10.77.18.1/captive-portal-api" in dns
    firewall = module.nftables_config(config, "marauder_portal_test")
    assert 'iifname "wlan9" udp dport { 53, 67 } accept' in firewall
    assert 'iifname "wlan9" tcp dport { 53, 80 } accept' in firewall
    assert firewall.count('iifname "wlan9" drop') == 2
    assert 'oifname "wlan9" drop' in firewall
    hooked = module.inject_capture_hook(html)
    assert html in hooked and b"sendBeacon('/capture'" in hooked
    assert module.inject_capture_hook(b"<html>no body</html>").endswith(module.CAPTURE_HOOK)

    captured_output = io.StringIO()
    live_events = []
    real_emit = module.emit_submission
    module.emit_submission = lambda sequence, html_name, client, fields: live_events.append(
        (sequence, html_name, client, fields))
    capture = module.PortalCapture(html, captured_output, html_name="login.html")
    server = module.BoundedHTTPServer(("127.0.0.1", 0), capture)
    worker = threading.Thread(target=server.serve_forever)
    worker.start()
    try:
        port = server.server_address[1]
        connection = http.client.HTTPConnection("127.0.0.1", port, timeout=3)
        connection.request("GET", "/")
        response = connection.getresponse()
        assert response.status == 200 and response.version == 11 and response.read() == html
        assert response.getheader("Pragma") == "no-cache"
        connection.close()

        connection = http.client.HTTPConnection("127.0.0.1", port, timeout=3)
        body = "user=alice&password=hunter2&user=second"
        connection.request("POST", "/login", body=body,
                           headers={"Content-Type": "application/x-www-form-urlencoded"})
        response = connection.getresponse()
        assert response.status == 302 and response.getheader("Location") == "http://gateway/"
        response.read()
        connection.close()

        connection = http.client.HTTPConnection("127.0.0.1", port, timeout=3)
        connection.request("GET", "/get?email=bob%40example.com&password=builder")
        response = connection.getresponse()
        assert response.status == 302 and response.getheader("Location") == "http://gateway/"
        response.read()
        connection.close()

        connection = http.client.HTTPConnection("127.0.0.1", port, timeout=3)
        connection.request("GET", "/generate_204")
        response = connection.getresponse()
        assert response.status == 200 and response.read() == html
        connection.close()

        connection = http.client.HTTPConnection("127.0.0.1", port, timeout=3)
        connection.request("GET", "/hotspot-detect.html?cache=123")
        response = connection.getresponse()
        assert response.status == 200 and response.read() == html
        connection.close()

        for apple_path in ("/library/test/success.html", "/success.txt"):
            connection = http.client.HTTPConnection("127.0.0.1", port, timeout=3)
            connection.request("GET", apple_path)
            response = connection.getresponse()
            assert response.status == 200 and response.read() == html
            connection.close()

        connection = http.client.HTTPConnection("127.0.0.1", port, timeout=3)
        connection.request("GET", module.CAPPORT_PATH)
        response = connection.getresponse()
        capport = json.loads(response.read())
        assert response.status == 200
        assert response.getheader("Content-Type") == "application/captive+json"
        assert capport == {"captive": True, "user-portal-url": "http://127.0.0.1/"}
        connection.close()

        connection = http.client.HTTPConnection("127.0.0.1", port, timeout=3)
        connection.request("HEAD", "/connecttest.txt")
        response = connection.getresponse()
        assert response.status == 200 and int(response.getheader("Content-Length")) == len(html)
        assert response.read() == b""
        connection.close()

        connection = http.client.HTTPConnection("127.0.0.1", port, timeout=3)
        connection.request("POST", "/login", body=b"x" * (module.MAX_FORM_BYTES + 1),
                           headers={"Content-Type": "application/x-www-form-urlencoded"})
        response = connection.getresponse()
        assert response.status == 413
        response.read()
        connection.close()

        raw = socket.create_connection(("127.0.0.1", port), timeout=3)
        raw.sendall(b"GET / HTTP/1.1\r\nHost: test\r\nX-Large: " +
                    b"x" * (module.MAX_HEADER_LINE + 1) + b"\r\n\r\n")
        assert b" 431 " in raw.recv(1024)
        raw.close()
    finally:
        server.shutdown()
        server.server_close()
        worker.join(timeout=3)
        module.emit_submission = real_emit
    records = [json.loads(line) for line in captured_output.getvalue().splitlines()]
    assert len(records) == 2 and records[0]["client"] == "127.0.0.1"
    assert records[0]["html"] == "login.html" and records[1]["html"] == "login.html"
    assert records[0]["fields"] == {"user": ["alice", "second"], "password": ["hunter2"]}
    assert records[1]["fields"] == {"email": ["bob@example.com"], "password": ["builder"]}
    assert live_events == [
        (1, "login.html", "127.0.0.1", {"user": ["alice", "second"], "password": ["hunter2"]}),
        (2, "login.html", "127.0.0.1", {"email": ["bob@example.com"], "password": ["builder"]}),
    ]
    assert capture.capture("127.0.0.1", {"email": ["bob@example.com"], "password": ["builder"]})
    assert len(captured_output.getvalue().splitlines()) == 2 and len(live_events) == 2

    rejected_capture = module.PortalCapture(html, submit=lambda _client, _fields: False)
    rejected_server = module.BoundedHTTPServer(("127.0.0.1", 0), rejected_capture)
    rejected_worker = threading.Thread(target=rejected_server.serve_forever)
    rejected_worker.start()
    connection = http.client.HTTPConnection(
        "127.0.0.1", rejected_server.server_address[1], timeout=3)
    connection.request("POST", "/login", body="user=alice",
                       headers={"Content-Type": "application/x-www-form-urlencoded"})
    response = connection.getresponse()
    assert response.status == 503
    response.read()
    connection.close()
    rejected_worker.join(timeout=3)
    assert not rejected_worker.is_alive()
    rejected_server.server_close()

    full_name = "n" * 200
    full_value = "v" * 5000
    full_output = io.StringIO()
    full_events = []
    module.emit_submission = lambda sequence, html_name, client, fields: full_events.append(
        (sequence, html_name, client, fields))
    module.PortalCapture(html, full_output, html_name="bounded.html").capture(
        "127.0.0.1", {full_name: [full_value]})
    full_record = json.loads(full_output.getvalue())
    bounded_name = "n" * module.MAX_EVENT_NAME_BYTES
    bounded_value = "v" * module.MAX_EVENT_VALUE_BYTES
    assert full_record["fields"] == {bounded_name: [bounded_value]}
    assert full_record["html"] == "bounded.html"
    assert full_events == [(1, "bounded.html", "127.0.0.1", {bounded_name: [bounded_value]})]
    module.emit_submission = real_emit

    poisoned_output = io.StringIO()
    assert not module.PortalCapture(html, poisoned_output).capture(
        "127.0.0.1", {"": ["ignored"]})
    assert poisoned_output.getvalue() == ""
    many = {f"field-{index}": ["x" * 4096] for index in range(64)}
    bounded = module.normalize_fields(many)
    assert sum(len(value.encode()) for values in bounded.values() for value in values) <= \
        module.MAX_SUBMISSION_BYTES
    prepared = module.capture_message("127.0.0.1", bounded)
    assert prepared and len(prepared[0].encode()) + 1 <= module.MAX_CAPTURE_LINE_BYTES

    ipc_output = io.StringIO()
    ipc_runtime = module.Runtime(
        config, uid, os.getgid(), str(home), html, ipc_output,
        http_address=("127.0.0.1", 0), run_root=str(scratch))
    poisoned = json.dumps({"client": "127.0.0.1", "fields": {"n" * 129: ["value"]}})
    assert not ipc_runtime._accept_capture_message(poisoned.encode())
    assert not ipc_runtime._accept_capture_message(
        json.dumps({"client": "127.0.0.1", "fields": {"name": ["value"]},
                    "extra": "poison"}).encode())
    assert ipc_output.getvalue() == ""

    protocol_writes = []
    real_write = module.os.write
    module.os.write = lambda fd, data: protocol_writes.append((fd, data)) or len(data)
    try:
        module.emit_submission(9, "portal.html", "10.77.1.2", {"é" * 100: ["ø" * 3000]})
        module.emit_connected_clients(2)
        module.emit_connected_clients(257)
    finally:
        module.os.write = real_write
    protocol = protocol_writes[0][1].rstrip(b"\n").split(b"\t")
    assert protocol[:4] == [b"EVENT", b"9", b"0", b"1"] and len(protocol) == 8
    assert len(bytes.fromhex(protocol[6].decode())) <= module.MAX_EVENT_NAME_BYTES
    assert len(bytes.fromhex(protocol[7].decode())) <= module.MAX_EVENT_VALUE_BYTES
    assert protocol_writes[-1][1] == b"CLIENTS\t2\n"

    class FakeProcess:
        def __init__(self):
            self.running = True
            self.terminated = False

        def poll(self):
            return None if self.running else 0

        def terminate(self):
            self.terminated = True
            self.running = False

        def wait(self, timeout=None):
            self.running = False
            return 0

        def kill(self):
            self.running = False

    class FakeRunner:
        def __init__(self, interface_type="managed"):
            self.commands = []
            self.process_args = []
            self.configs = []
            self.firewall_configs = []
            self.interface_type = interface_type

        def run(self, *args, timeout=8, check=True):
            self.commands.append(args)
            output = ""
            if args[:2] == (module.NFT, "-f"):
                self.firewall_configs.append(Path(args[2]).read_text())
            if args[:2] == (module.IW, "phy"):
                output = ("Supported interface modes:\n\t * managed\n\t * AP\n"
                          "Band 1:\n\t * 2412 MHz [1] (20.0 dBm)\n")
            elif args[:2] == (module.IW, "dev"):
                if args[:4] == (module.IW, "dev", "wlan9", "station"):
                    output = ("Station 02:00:00:00:00:01 (on wlan9)\n"
                              "\tsignal: -45 dBm\n"
                              "Station 02:00:00:00:00:02 (on wlan9)\n")
                else:
                    output = f"Interface wlan9\n\ttype {self.interface_type}\n"
            elif args[:3] == (module.NMCLI, "-g", "GENERAL.NM-MANAGED"):
                output = "yes\n"
            elif args[:3] == (module.NMCLI, "-g", "GENERAL.AUTOCONNECT"):
                output = "yes\n"
            elif args[:3] == (module.NMCLI, "-g", "GENERAL.STATE"):
                output = "30 (disconnected)\n"
            elif args[:3] == (module.IP, "-o", "addr"):
                output = ("17: wlan9 inet 192.0.2.5/24 brd 192.0.2.255 scope global "
                          "noprefixroute wlan9 valid_lft forever preferred_lft forever\n"
                          "17: wlan9 inet6 2001:db8::5/64 scope global temporary dynamic "
                          "noprefixroute wlan9 valid_lft 300sec preferred_lft 100sec\n")
            elif args[:4] == (module.IP, "-o", "-4", "route"):
                output = "default via 192.0.2.1 dev wlan9 metric 600\n"
            elif args[:4] == (module.IP, "-o", "-6", "route"):
                output = "2001:db8::/64 dev wlan9 metric 1024 pref medium\n"
            return subprocess.CompletedProcess(args, 0, output, "")

        def popen(self, *args):
            self.process_args.append(args)
            config_path = args[-1].removeprefix("--conf-file=")
            self.configs.append(Path(config_path).read_text())
            return FakeProcess()

    sys_net = scratch / "sys" / "class" / "net"
    interface_dir = sys_net / "wlan9"
    phy = scratch / "sys" / "devices" / "phy9"
    interface_dir.mkdir(parents=True)
    phy.mkdir(parents=True)
    (interface_dir / "ifindex").write_text("17\n")
    (interface_dir / "flags").write_text("0x1\n")
    (interface_dir / "phy80211").symlink_to(phy)
    fake_runner = FakeRunner()
    runtime_output = io.StringIO()
    # Containers commonly execute this test as root, but the production helper
    # deliberately refuses to run its network-facing HTTP worker as uid 0.
    worker_uid = 65534 if uid == 0 else uid
    worker_gid = 65534 if uid == 0 else os.getgid()
    runtime = module.Runtime(
        module.Config("wlan9", 17, 1, b"Lab Portal", b"secretpass", str(html_path)),
        worker_uid, worker_gid, str(home), html, runtime_output, runner=fake_runner, sys_net=sys_net,
        http_address=("127.0.0.1", 0), run_root=str(scratch))
    default_runtime = module.Runtime(
        module.Config("wlan9", 17, 1, b"Lab Portal", b"secretpass", str(html_path)),
        worker_uid, worker_gid, str(home), html, io.StringIO(), runner=fake_runner, sys_net=sys_net,
        run_root=str(scratch))
    assert default_runtime.http_address == ("10.77.18.1", 80)
    real_if_nametoindex = module.socket.if_nametoindex
    module.socket.if_nametoindex = lambda name: 17 if name == "wlan9" else 0
    worker_events = []
    module.emit_submission = lambda sequence, html_name, client, fields: worker_events.append(
        (sequence, html_name, client, fields))
    try:
        runtime.start()
        assert runtime.healthy()
        assert runtime.connected_client_count() == 2
        assert runtime.http_pid > 0
        connection = http.client.HTTPConnection(*runtime.bound_http_address, timeout=3)
        connection.request("GET", "/")
        response = connection.getresponse()
        served = response.read()
        assert response.status == 200 and b"sendBeacon('/capture'" in served
        connection.close()
        connection = http.client.HTTPConnection(*runtime.bound_http_address, timeout=3)
        connection.request("POST", "/login", body="worker=yes",
                           headers={"Content-Type": "application/x-www-form-urlencoded"})
        response = connection.getresponse()
        assert response.status == 302
        response.read()
        connection.close()
        for _attempt in range(100):
            assert runtime.healthy()
            if runtime_output.getvalue():
                break
            threading.Event().wait(0.01)
        worker_record = json.loads(runtime_output.getvalue())
        assert worker_record["html"] == "login.html"
        assert worker_record["fields"] == {"worker": ["yes"]}
        assert worker_events == [(1, "login.html", "127.0.0.1", {"worker": ["yes"]})]
        assert len(fake_runner.process_args) == 2
        assert fake_runner.process_args[0][0] == module.DNSMASQ
        assert fake_runner.process_args[1][0] == module.HOSTAPD
        flattened_args = " ".join(value for args in fake_runner.process_args for value in args)
        assert "secretpass" not in flattened_args and "Lab Portal" not in flattened_args
        assert "secretpass" not in "".join(fake_runner.configs)
        assert len(fake_runner.firewall_configs) == 1
        assert "secretpass" not in fake_runner.firewall_configs[0]
        assert stat.S_IMODE(Path(runtime.runtime_dir).stat().st_mode) == 0o700
        assert runtime.stop() == []
    finally:
        module.socket.if_nametoindex = real_if_nametoindex
        runtime.stop()
        module.emit_submission = real_emit
    assert any(command[:6] == (module.NMCLI, "dev", "set", "wlan9", "managed", "yes")
               for command in fake_runner.commands)
    assert any(command[:6] == (module.NMCLI, "dev", "set", "wlan9", "autoconnect", "yes")
               for command in fake_runner.commands)
    assert any(command[:4] == (module.NFT, "delete", "table", "inet")
               for command in fake_runner.commands)
    assert any(command[:6] == (module.IP, "-4", "route", "replace", "default", "via")
               for command in fake_runner.commands)
    assert any(command[:6] == (module.IP, "-6", "route", "replace", "2001:db8::/64", "dev")
               for command in fake_runner.commands)
    assert any(command[:5] == (module.IP, "addr", "add", "192.0.2.5/24", "brd")
               for command in fake_runner.commands)
    assert any(command[:4] == (module.IP, "addr", "add", "2001:db8::5/64") and
               "temporary" in command and "dynamic" in command and
               command[command.index("valid_lft") + 1] == "300sec"
               for command in fake_runner.commands)

    monitor_runner = FakeRunner("monitor")
    monitor_runtime = module.Runtime(
        module.Config("wlan9", 17, 1, b"Lab Portal", b"", str(html_path)),
        worker_uid, worker_gid, str(home), html, io.StringIO(), runner=monitor_runner,
        sys_net=sys_net, http_address=("127.0.0.1", 0), run_root=str(scratch))
    module.socket.if_nametoindex = lambda name: 17 if name == "wlan9" else 0
    try:
        monitor_runtime.start()
        assert monitor_runtime.original_type == "monitor"
        assert monitor_runtime.stop() == []
    finally:
        module.socket.if_nametoindex = real_if_nametoindex
        monitor_runtime.stop()
    assert (module.IW, "dev", "wlan9", "set", "type", "managed") in monitor_runner.commands
    assert (module.IW, "dev", "wlan9", "set", "type", "monitor") in monitor_runner.commands

    class FailingRestoreRunner:
        def __init__(self):
            self.commands = []

        def run(self, *args, timeout=8, check=True):
            self.commands.append(args)
            if args in {
                    (module.IP, "addr", "flush", "dev", "wlan9"),
                    (module.NMCLI, "dev", "set", "wlan9", "managed", "yes")}:
                raise subprocess.CalledProcessError(1, args)
            return subprocess.CompletedProcess(args, 0, "", "")

    failing_runner = FailingRestoreRunner()
    failing_runtime = module.Runtime(
        module.Config("wlan9", 17, 1, b"Lab Portal", b"", str(html_path)),
        uid, os.getgid(), str(home), html, io.StringIO(), runner=failing_runner,
        sys_net=sys_net, http_address=("127.0.0.1", 0), run_root=str(scratch))
    failing_runtime.changed = True
    failing_runtime.original_type = "managed"
    failing_runtime.original_managed = True
    failing_runtime.original_autoconnect = False
    failing_runtime.original_state = "30"
    failing_runtime.original_up = True
    failing_runtime.original_addresses = [
        ("inet", "198.51.100.8/24", ("brd", "198.51.100.255", "scope", "global"))]
    failing_runtime.original_routes = [
        ("-4", ("default", "via", "198.51.100.1", "dev", "wlan9", "metric", "42"))]
    module.socket.if_nametoindex = lambda name: 17 if name == "wlan9" else 0
    try:
        restore_failures = failing_runtime.stop()
    finally:
        module.socket.if_nametoindex = real_if_nametoindex
    assert "address-flush" in restore_failures
    assert "NetworkManager-managed" in restore_failures
    expected_restore = [
        (module.IP, "addr", "flush", "dev", "wlan9"),
        (module.IP, "link", "set", "dev", "wlan9", "down"),
        (module.IW, "dev", "wlan9", "set", "type", "managed"),
        (module.NMCLI, "dev", "set", "wlan9", "autoconnect", "no"),
        (module.NMCLI, "dev", "set", "wlan9", "managed", "yes"),
        (module.NMCLI, "dev", "disconnect", "wlan9"),
        (module.IP, "addr", "add", "198.51.100.8/24", "brd", "198.51.100.255",
         "scope", "global", "dev", "wlan9"),
        (module.IP, "-4", "route", "replace", "default", "via", "198.51.100.1", "dev",
         "wlan9", "metric", "42"),
        (module.IP, "link", "set", "dev", "wlan9", "up"),
        (module.NMCLI, "dev", "set", "wlan9", "autoconnect", "no"),
    ]
    assert failing_runner.commands == expected_restore

    class CleanRuntime:
        def start(self):
            pass

        def healthy(self):
            return True

        def connected_client_count(self):
            return 0

        def stop(self):
            return []

    class FailedCleanupRuntime(CleanRuntime):
        def stop(self):
            return ["cleanup failure"]

    class ReadySelector:
        def register(self, *_args):
            pass

        def select(self, _timeout):
            return [(None, None)]

    real_runtime = module.Runtime
    real_selector = module.selectors.DefaultSelector
    real_stdin = module.sys.stdin
    real_status = module.emit_status
    real_write = module.os.write
    terminal_statuses = []
    terminal_writes = []
    module.Runtime = lambda *_args, **_kwargs: CleanRuntime()
    module.selectors.DefaultSelector = ReadySelector
    module.sys.stdin = types.SimpleNamespace(buffer=io.BytesIO(b"STOP\n"))
    module.emit_status = lambda state, message: terminal_statuses.append((state, message))
    module.os.write = lambda fd, data: terminal_writes.append((fd, data)) or len(data)
    try:
        assert module.run_session(config, uid, os.getgid(), str(home), html, io.StringIO()) == 0
        assert terminal_writes[-1] == (1, b"STOPPED\n")
        terminal_statuses.clear()
        terminal_writes.clear()
        module.Runtime = lambda *_args, **_kwargs: FailedCleanupRuntime()
        module.sys.stdin = types.SimpleNamespace(buffer=io.BytesIO(b"STOP\n"))
        assert module.run_session(config, uid, os.getgid(), str(home), html, io.StringIO()) == 1
    finally:
        module.Runtime = real_runtime
        module.selectors.DefaultSelector = real_selector
        module.sys.stdin = real_stdin
        module.emit_status = real_status
        module.os.write = real_write
    assert terminal_statuses[-1] == ("ERROR", "Portal cleanup was incomplete")
    assert all(data != b"STOPPED\n" for _fd, data in terminal_writes)
finally:
    shutil.rmtree(scratch, ignore_errors=True)
