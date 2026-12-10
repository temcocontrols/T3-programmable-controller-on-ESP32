"""Local preview harness for main/webui/hub.html.

Serves the embedded page and a fake API so the layout can be captured
without the device.  Run:  python server_v2.py 8123
"""
import http.server, json, math, os, random, socketserver, time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
PAGE = os.path.join(ROOT, "main", "webui", "hub.html")
T0 = time.time()


def trend(col, n):
    amps = {"heap": (196, 14), "rssi": (-57, 4), "in0": (38, 6), "in1": (12, 2),
            "in2": (74, 9), "in3": (3, 1), "out0": (1, 0), "out1": (0, 1)}
    base, amp = amps.get(col, (10, 2))
    pts = []
    for i in range(n):
        t = int(time.time() - T0 + 5 * i)
        v = base + amp * math.sin(i / 7.0) + random.uniform(-amp * .25, amp * .25)
        pts.append([t, int(v)])
    return pts


class H(http.server.BaseHTTPRequestHandler):
    def _send(self, obj, ctype="application/json"):
        body = obj if isinstance(obj, bytes) else json.dumps(obj).encode()
        self.send_response(200)
        self.send_header("Content-Type", ctype)
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *a):
        pass

    def do_GET(self):
        p = self.path.split("?")[0]
        if p in ("/", "/hub"):
            with open(PAGE, "rb") as f:
                self._send(f.read(), "text/html")
        elif p == "/api/hub":
            self._send({"ip": "192.168.0.191", "id": 10, "product": 30, "hw": 1,
                        "mini_type": 30, "ver": "67", "app": "temco-hub",
                        "uptime": 9134, "heap": 231120, "heap_min": 198400,
                        "heap_max": 360448, "flash_size": 33554432, "reset": 0,
                        "rssi": -57, "ssid": "Temco-Office"})
        elif p == "/api/data":
            self._send({"ins": [{"i": i, "n": "IN%d" % i, "v": v} for i, v in
                                enumerate([38, 12, 74, 3, 21, 0, 55, 9])],
                        "outs": [{"i": i, "n": "OUT%d" % i, "v": v} for i, v in
                                 enumerate([1, 0, 1, 1, 0, 0, 1, 0])]})
        elif p == "/api/sd":
            self._send({"mounted": True, "total_kb": 15507456, "free_kb": 14860000,
                        "type": 0, "file": "/sdcard/trend.bin", "period_s": 30})
        elif p == "/api/config":
            self._send({"enable": 1, "connected": 1, "port": 1883,
                        "broker": "192.168.0.10", "username": "temco",
                        "has_password": True, "client_id": "hub2-191",
                        "pub_topic": "temco/hub2/191/pub",
                        "sub_topic": "temco/hub2/191/sub"})
        elif p == "/api/alarm":
            now = int(time.time())
            self._send({"slots": 16, "active": 2, "restored": 1, "items": [
                {"i": 0, "msg": "SYSTEM_ALERT_HUB: field bus silent 30 s", "lvl": 3, "on": 1, "t": now - 240},
                {"i": 1, "msg": "IN2 high limit 74 > 70", "lvl": 2, "on": 1, "t": now - 900},
                {"i": 2, "msg": "IN5 low limit restored", "lvl": 1, "on": 0, "t": now - 3600}]})
        elif p == "/api/history":
            q = {}
            if "?" in self.path:
                for kv in self.path.split("?", 1)[1].split("&"):
                    if "=" in kv:
                        k, v = kv.split("=", 1)
                        q[k] = v
            col = q.get("col", "heap")
            n = int(q.get("n", 120))
            self._send({"src": "sd", "col": col, "n": n, "pts": trend(col, n)})
        elif p == "/status":
            self._send({"ip": "192.168.0.191", "id": 10, "ui": "/hub"})
        else:
            self.send_error(404)

    def do_POST(self):
        ln = int(self.headers.get("Content-Length") or 0)
        body = self.rfile.read(ln).decode(errors="replace") if ln else ""
        if self.path == "/api/config":
            self._send({"ok": True})
        elif self.path == "/api/sd":
            self._send({"ok": True, "err": "ESP_OK", "mounted": True,
                        "total_kb": 15507456, "free_kb": 15500000})
        elif self.path == "/api/restart":
            self._send({"ok": True})
        else:
            self.send_error(404)


if __name__ == "__main__":
    import sys
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8123
    socketserver.TCPServer.allow_reuse_address = True
    with socketserver.TCPServer(("127.0.0.1", port), H) as s:
        print("preview on http://127.0.0.1:%d/hub" % port, flush=True)
        s.serve_forever()
