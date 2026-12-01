#!/usr/bin/env python3
"""Mock of the device REST API for working on the web UI without hardware.

    python3 tools/mock_server.py            # http://127.0.0.1:8080, login admin / password123
    python3 tools/mock_server.py --setup    # start in first-setup mode

Serves the files from ../web as they are (no gzip) and keeps all state in memory.
"""
import argparse
import json
import random
import secrets
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import urlparse

WEB = Path(__file__).resolve().parent.parent / "web"
START = time.time()
TYPES = {".html": "text/html; charset=utf-8", ".js": "text/javascript; charset=utf-8",
         ".css": "text/css; charset=utf-8", ".svg": "image/svg+xml"}


def uptime():
    return int(time.time() - START)


STATE = {
    "admin_set": True,
    "user": "admin",
    "password": "password123",
    "sessions": set(),
    "settings": {
        "hostname": "esp32-wol", "led_brightness": 24, "session_hours": 720,
        "wifi_ssid": "HomeNet", "wifi_pass": "secret123", "static_ip": False,
        "ip": "", "netmask": "255.255.255.0", "gateway": "", "dns": "",
        "ts_enabled": True, "ts_authkey": "tskey-auth-kAbCdEf1234CNTRL-xyz",
        "ts_hostname": "", "ts_ctrl_host": "", "ts_ctrl_pubkey": "",
    },
    "devices": [
        {"id": 1, "name": "Игровой ПК", "mac": "D8:BB:C1:12:34:56", "ip": "192.168.1.20", "target": "",
         "port": 9, "secureon": "", "icon": "desktop", "state": "offline", "seen": None, "wake": None},
        {"id": 2, "name": "NAS Synology", "mac": "00:11:32:AB:CD:EF", "ip": "192.168.1.30", "target": "",
         "port": 9, "secureon": "", "icon": "nas", "state": "online", "seen": 0, "wake": None},
        {"id": 3, "name": "Рабочий ноутбук", "mac": "3C:22:FB:01:02:03", "ip": "", "target": "",
         "port": 9, "secureon": "", "icon": "laptop", "state": "unknown", "seen": None, "wake": None},
    ],
    "next_id": 4,
    "scan": {"state": "idle", "started": 0, "finished": 0},
    "log": [],
}

HOSTS = [
    ("192.168.1.1", "50:FF:20:11:22:33", "keenetic", "Keenetic", True),
    ("192.168.1.10", "24:0A:C4:00:00:01", "esp32-wol", "Espressif", False),
    ("192.168.1.20", "D8:BB:C1:12:34:56", "DESKTOP-GAMING", "Gigabyte", False),
    ("192.168.1.30", "00:11:32:AB:CD:EF", "nas", "Synology", False),
    ("192.168.1.41", "F0:18:98:44:55:66", "MacBook-Pro", "Apple", False),
    ("192.168.1.52", "A8:23:FE:77:88:99", "", "LG", False),
    ("192.168.1.77", "DA:A1:19:00:11:22", "Pixel-8", "Случайный MAC", False),
    ("192.168.1.90", "B4:2E:99:10:20:30", "HOMESERVER", "Gigabyte", False),
]


def log(level, msg):
    STATE["log"].insert(0, {"t": uptime(), "wall": int(time.time()), "level": level, "msg": msg})
    del STATE["log"][64:]


log("info", "Запуск esp32-wol, прошивка 1.0.0")
log("ok", "WiFi: подключено к «HomeNet», IP 192.168.1.10")
log("ok", "Tailscale: подключено, адрес 100.101.102.103")


def device_json(d):
    now = uptime()
    waking = d["wake"] is not None and now - d["wake"] < 300 and d["state"] != "online"
    return {
        "id": d["id"], "name": d["name"], "mac": d["mac"], "ip": d["ip"], "target": d["target"],
        "port": d["port"], "secureon": d["secureon"], "icon": d["icon"], "state": d["state"],
        "rtt": 3 if d["state"] == "online" else 0, "seen_ip": d["ip"],
        "seen_ago": None if d["seen"] is None else now - d["seen"],
        "wake_ago": None if d["wake"] is None else now - d["wake"],
        "waking": waking,
    }


def scan_json():
    sc = STATE["scan"]
    now = uptime()
    total = 254
    hosts = []
    state = sc["state"]
    done = 0
    if state in ("sweep", "names", "done"):
        elapsed = now - sc["started"]
        if state != "done":
            if elapsed < 6:
                state, done = "sweep", int(total * elapsed / 6)
            elif elapsed < 8:
                state, done = "names", total
            else:
                state, done = "done", total
                sc["state"] = "done"
                sc["finished"] = sc["started"] + 8
                log("info", f"Сканирование 192.168.1.0/24: найдено устройств — {len(HOSTS)}")
        else:
            done = total
        visible = HOSTS if state != "sweep" else [h for h in HOSTS if int(h[0].split(".")[-1]) <= done]
        macs = {d["mac"]: d["id"] for d in STATE["devices"]}
        for ip, mac, name, vendor, gw in visible:
            o = {"ip": ip, "mac": mac, "name": name if state != "sweep" else "", "vendor": vendor}
            if gw:
                o["gateway"] = True
            if ip == "192.168.1.10":
                o["self"] = True
                o["name"] = "esp32-wol"
            if mac in macs:
                o["device_id"] = macs[mac]
            hosts.append(o)
    return {"state": state, "running": state in ("sweep", "names"), "done": done, "total": total,
            "subnet": "192.168.1.0/24" if state != "idle" else "", "started": sc["started"],
            "finished": sc["finished"], "now": now, "hosts": hosts}


class Handler(BaseHTTPRequestHandler):
    server_version = "mock"

    def log_message(self, fmt, *args):
        pass

    # ------------------------------------------------------------ helpers
    def send_json(self, obj, status=200, headers=None):
        body = json.dumps(obj, ensure_ascii=False).encode()
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Cache-Control", "no-store")
        for k, v in (headers or {}).items():
            self.send_header(k, v)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def error(self, status, msg):
        self.send_json({"ok": False, "error": msg}, status)

    def body(self):
        n = int(self.headers.get("Content-Length") or 0)
        raw = self.rfile.read(n) if n else b""
        if self.headers.get("Content-Type", "").startswith("application/json"):
            try:
                return json.loads(raw or b"{}")
            except ValueError:
                return {}
        return raw

    def authed(self):
        cookie = self.headers.get("Cookie", "")
        for part in cookie.split(";"):
            k, _, v = part.strip().partition("=")
            if k == "wol_sid" and v in STATE["sessions"]:
                return True
        return False

    def guard(self, mutating=False):
        if not STATE["admin_set"]:
            self.error(403, "setup_required")
            return False
        if not self.authed():
            self.error(401, "unauthorized")
            return False
        if mutating and self.headers.get("X-Requested-With") != "wol":
            self.error(403, "csrf")
            return False
        return True

    def new_session(self):
        tok = secrets.token_hex(32)
        STATE["sessions"].add(tok)
        return {"Set-Cookie": f"wol_sid={tok}; Path=/; HttpOnly; SameSite=Strict"}

    # ------------------------------------------------------------- routes
    def do_GET(self):
        path = urlparse(self.path).path
        if not path.startswith("/api/"):
            name = "index.html" if path == "/" else path.lstrip("/")
            f = WEB / name
            if not f.is_file() or WEB not in f.resolve().parents:
                f = WEB / "index.html"
            data = f.read_bytes()
            self.send_response(200)
            self.send_header("Content-Type", TYPES.get(f.suffix, "application/octet-stream"))
            self.send_header("Content-Security-Policy", "default-src 'self'; img-src 'self' data:; style-src 'self'; script-src 'self'; connect-src 'self'; frame-ancestors 'none'; base-uri 'none'; form-action 'self'")
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)
            return

        s = STATE["settings"]
        if path == "/api/session":
            authed = STATE["admin_set"] and self.authed()
            o = {"setup_required": not STATE["admin_set"], "authenticated": authed, "hostname": s["hostname"]}
            if authed:
                o.update(user=STATE["user"], version="1.0.0")
            if not STATE["admin_set"]:
                o["ap_ssid"] = "ESP32-WOL-3A7F"
            return self.send_json(o)
        if path == "/api/wifi/scan":
            if STATE["admin_set"] and not self.guard():
                return
            time.sleep(1.2)
            nets = [("HomeNet", -48, True), ("HomeNet_Guest", -60, True), ("Keenetic-1234", -71, True),
                    ("TP-Link_Free", -80, False), ("MGTS_GPON_5G", -85, True)]
            return self.send_json({"networks": [{"ssid": n, "rssi": r, "channel": 6, "secure": sec} for n, r, sec in nets]})
        if not self.guard():
            return
        if path == "/api/status":
            online = sum(1 for d in STATE["devices"] if d["state"] == "online")
            return self.send_json({
                "device": {"hostname": s["hostname"], "version": "1.0.0", "idf": "v5.5.6", "built": "Dec  1 2026 16:20:00",
                           "uptime": uptime() + 3 * 86400 + 7200, "time": int(time.time()), "heap_free": 182340, "heap_min": 151200,
                           "psram_free": 1650000, "psram_total": 2097152, "partition": "ota_0", "reset_reason": 1},
                "wifi": {"configured": True, "connected": True, "ssid": s["wifi_ssid"], "rssi": -57, "channel": 6,
                         "ip": "192.168.1.10", "netmask": "255.255.255.0", "gateway": "192.168.1.1", "dns": "192.168.1.1",
                         "mac": "24:0A:C4:00:00:01", "connected_s": uptime() + 3600, "last_reason": 0,
                         "ap_active": False, "ap_ssid": "", "ap_ip": "", "ap_open": False, "ap_clients": 0},
                "tailscale": {"enabled": s["ts_enabled"], "state": "connected" if s["ts_enabled"] else "disabled",
                              "ip": "100.101.102.103" if s["ts_enabled"] else "", "hostname": s["ts_hostname"] or s["hostname"],
                              "peers": 4, "auth_url": "", "control": s["ts_ctrl_host"] or "controlplane.tailscale.com"},
                "devices": {"total": len(STATE["devices"]), "online": online},
            })
        if path == "/api/devices":
            for d in STATE["devices"]:
                if d["wake"] is not None and d["state"] != "online" and uptime() - d["wake"] > 12 and d["ip"]:
                    d["state"] = "online"
                    d["seen"] = uptime()
                    log("ok", f"«{d['name']}» в сети")
                if d["state"] == "online":
                    d["seen"] = uptime()
            return self.send_json({"devices": [device_json(d) for d in STATE["devices"]], "max": 48})
        if path == "/api/scan":
            return self.send_json(scan_json())
        if path == "/api/tailscale/peers":
            peers = [
                {"name": "macbook", "fqdn": "macbook.tail1234.ts.net", "ip": "100.64.0.2", "online": True, "direct": True},
                {"name": "iphone", "fqdn": "iphone.tail1234.ts.net", "ip": "100.64.0.3", "online": True, "direct": False},
                {"name": "vps-frankfurt", "fqdn": "vps-frankfurt.tail1234.ts.net", "ip": "100.64.0.4", "online": True, "direct": True},
                {"name": "old-laptop", "fqdn": "old-laptop.tail1234.ts.net", "ip": "100.64.0.9", "online": False, "direct": False},
            ] if s["ts_enabled"] else []
            return self.send_json({"state": "connected", "self_ip": "100.101.102.103", "self_name": s["hostname"], "peers": peers})
        if path == "/api/settings":
            o = {k: v for k, v in s.items() if k not in ("wifi_pass", "ts_authkey")}
            o.update(wifi_pass_set=bool(s["wifi_pass"]), admin_user=STATE["user"], ts_authkey_set=bool(s["ts_authkey"]),
                     ts_authkey_hint=(s["ts_authkey"][:12] + "…") if s["ts_authkey"] else "")
            return self.send_json(o)
        if path == "/api/log":
            return self.send_json({"now": uptime(), "time": int(time.time()), "entries": STATE["log"]})
        return self.error(404, "not_found")

    def do_POST(self):
        path = urlparse(self.path).path
        if path == "/api/login":
            b = self.body()
            if b.get("username") == STATE["user"] and b.get("password") == STATE["password"]:
                return self.send_json({"ok": True}, headers=self.new_session())
            time.sleep(0.4)
            return self.error(401, "Неверное имя пользователя или пароль")
        if path == "/api/logout":
            return self.send_json({"ok": True}, headers={"Set-Cookie": "wol_sid=; Path=/; Max-Age=0"})
        if path == "/api/setup":
            if STATE["admin_set"]:
                return self.error(409, "Устройство уже настроено")
            b = self.body()
            if len(b.get("password", "")) < 8:
                return self.error(400, "Пароль должен быть от 8 до 63 символов")
            STATE.update(admin_set=True, user=b["username"], password=b["password"])
            STATE["settings"].update(hostname=b.get("hostname") or "esp32-wol", wifi_ssid=b["wifi_ssid"],
                                     wifi_pass=b.get("wifi_pass", ""), ts_enabled=b.get("ts_enabled", False),
                                     ts_authkey=b.get("ts_authkey", ""))
            log("ok", "Первоначальная настройка завершена")
            return self.send_json({"ok": True}, headers=self.new_session())
        if not self.guard(mutating=True):
            return
        b = self.body()
        if path == "/api/devices":
            d = dict(b, id=STATE["next_id"], state="unknown", seen=None, wake=None)
            d["mac"] = d.get("mac", "").upper()
            if any(x["mac"] == d["mac"] for x in STATE["devices"]):
                return self.error(409, "Устройство с таким MAC уже есть")
            STATE["next_id"] += 1
            STATE["devices"].append(d)
            log("info", f"Добавлено устройство «{d['name']}»")
            return self.send_json({"ok": True, "device": device_json(d)})
        if path.startswith("/api/devices/") and path.endswith("/wake"):
            did = int(path.split("/")[3])
            for d in STATE["devices"]:
                if d["id"] == did:
                    d["wake"] = uptime()
                    log("ok", f"Magic-пакет отправлен: «{d['name']}» ({d['mac']})")
                    return self.send_json({"ok": True})
            return self.error(404, "Устройство не найдено")
        if path == "/api/wol":
            log("ok", f"Magic-пакет отправлен: {b.get('mac')}")
            return self.send_json({"ok": True})
        if path == "/api/scan":
            if STATE["scan"]["state"] in ("sweep", "names"):
                return self.error(409, "Сканирование уже идёт")
            STATE["scan"] = {"state": "sweep", "started": uptime(), "finished": 0}
            return self.send_json({"ok": True})
        if path == "/api/settings":
            ts_changed = any(k.startswith("ts_") and STATE["settings"].get(k) != v for k, v in b.items())
            wifi_changed = any(k in ("wifi_ssid", "wifi_pass", "static_ip") and STATE["settings"].get(k) != v for k, v in b.items())
            STATE["settings"].update(b)
            return self.send_json({"ok": True, "wifi_reconnect": wifi_changed, "ts_restart": ts_changed})
        if path == "/api/password":
            if b.get("current") != STATE["password"]:
                return self.error(400, "Текущий пароль неверен")
            STATE["password"] = b["new"]
            STATE["user"] = b.get("username") or STATE["user"]
            STATE["sessions"].clear()
            return self.send_json({"ok": True}, headers=self.new_session())
        if path in ("/api/reboot", "/api/tailscale/logout"):
            return self.send_json({"ok": True})
        if path == "/api/factory-reset":
            if b.get("password") != STATE["password"]:
                return self.error(400, "Пароль неверен")
            return self.send_json({"ok": True})
        if path == "/api/ota":
            return self.send_json({"ok": True})
        return self.error(404, "not_found")

    def do_PUT(self):
        if not self.guard(mutating=True):
            return
        did = int(urlparse(self.path).path.split("/")[3])
        b = self.body()
        for d in STATE["devices"]:
            if d["id"] == did:
                d.update({k: v for k, v in b.items() if k in ("name", "mac", "ip", "target", "port", "secureon", "icon")})
                return self.send_json({"ok": True})
        return self.error(404, "Устройство не найдено")

    def do_DELETE(self):
        if not self.guard(mutating=True):
            return
        did = int(urlparse(self.path).path.split("/")[3])
        STATE["devices"] = [d for d in STATE["devices"] if d["id"] != did]
        return self.send_json({"ok": True})


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=8080)
    ap.add_argument("--setup", action="store_true", help="start in first-setup mode")
    args = ap.parse_args()
    if args.setup:
        STATE["admin_set"] = False
    random.seed(1)
    srv = ThreadingHTTPServer(("127.0.0.1", args.port), Handler)
    print(f"Mock WOL Gateway on http://127.0.0.1:{args.port}  (admin / password123)")
    srv.serve_forever()


if __name__ == "__main__":
    main()
