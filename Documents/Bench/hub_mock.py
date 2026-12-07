"""Mock of the hub HTTP surface, used to test Documents/Bench/hub_bringup.ps1.

Payload shapes are copied from hub_api_prom.c and wifi_web_server.c.
Run:  python hub_mock.py 8791 [broken]
"""
import json, sys, time, math
from http.server import BaseHTTPRequestHandler, HTTPServer
from urllib.parse import urlparse, parse_qs

PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 8791
MODE = sys.argv[2] if len(sys.argv) > 2 else 'ok'
BROKEN = MODE == 'broken'
OLD_RANGE = MODE == 'oldrange'

POINTS = [
    ("AI1", "Solar Power", "kW", 3.421),
    ("AI2", "Battery Level", "%", 68.2),
    ("AI3", "Load Power", "kW", 1.908),
    ("BI1", "Inverter Run", "", 1.0),
]


class H(BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def log_message(self, *a):
        pass

    def send(self, body, ctype='application/json'):
        raw = body.encode('utf-8')
        self.send_response(200)
        self.send_header('Content-Type', ctype)
        self.send_header('Content-Length', str(len(raw)))
        self.end_headers()
        self.wfile.write(raw)

    def do_GET(self):
        u = urlparse(self.path)
        q = parse_qs(u.query)
        now = int(time.time())

        if u.path == '/status':
            s = {"ip": "127.0.0.1", "id": 1, "product": 199, "hw": 2, "mini_type": 30,
                 "ver": "Rev 6.9", "app": "hub-plc", "ui": "/hub"}
            if BROKEN:
                s["ui"] = ''
                s["ver"] = ''
            return self.send(json.dumps(s))

        if u.path == '/hub':
            if BROKEN:
                return self.send('<html><body>Wi-Fi setup</body></html>', 'text/html')
            return self.send('<!DOCTYPE html><html><head><title>T3 Hub</title></head>'
                             '<body><div class="brand">T3 <span>HUB</span></div></body></html>',
                             'text/html; charset=utf-8')

        if u.path == '/api/v1/points':
            data = [] if BROKEN else [
                {"id": i, "name": n, "unit": un, "valid": True, "ts": now - k * 5,
                 "value": "%.4f" % v} for k, (i, n, un, v) in enumerate(POINTS)]
            return self.send(json.dumps({"status": "success", "data": data}))

        if u.path == '/api/v1/query':
            res = [] if BROKEN else [
                {"metric": {"__name__": "t3_" + i, "point": i},
                 "value": [now, "%.4f" % v]} for (i, n, un, v) in POINTS]
            return self.send(json.dumps({"status": "success",
                                         "data": {"resultType": "vector", "result": res}}))

        if u.path == '/api/v1/labels':
            return self.send(json.dumps({"status": "success",
                                         "data": [] if BROKEN else ["__name__", "point"]}))

        if u.path == '/metrics':
            if BROKEN:
                return self.send('# nothing here\n', 'text/plain')
            lines = ['# HELP t3_AI1 Solar', '# TYPE t3_AI1 gauge']
            for (i, n, un, v) in POINTS:
                lines.append('t3_%s{point="%s"} %.4f %d' % (i, i, v, now))
            return self.send('\n'.join(lines) + '\n', 'text/plain')

        if u.path == '/api/v1/query_range':
            pid = (q.get('query') or [''])[0]
            start = int((q.get('start') or ['0'])[0])
            end = int((q.get('end') or ['0'])[0])
            if BROKEN or OLD_RANGE:
                # one single-sample series per record: the old defect
                res = []
                for k in range(5):
                    t = end - 300 + k * 60
                    res.append({"metric": {"__name__": "t3_" + pid, "point": pid},
                                "values": [[t, "1.0000"]]})
                return self.send(json.dumps({"status": "success",
                                             "data": {"resultType": "matrix", "result": res}}))
            vals = []
            n = 60
            for k in range(n):
                t = end - (n - k) * 60
                if t < start:
                    continue
                vals.append([t, "%.4f" % (3.4 + math.sin(k / 9) * 0.4)])
            return self.send(json.dumps({"status": "success",
                                         "data": {"resultType": "matrix",
                                                  "result": [{"metric": {"__name__": "t3_" + pid,
                                                                         "point": pid},
                                                              "values": vals}]}}))

        self.send_response(404)
        self.send_header('Content-Length', '0')
        self.end_headers()


if __name__ == '__main__':
    print('mock on %d broken=%s' % (PORT, BROKEN), flush=True)
    HTTPServer(('127.0.0.1', PORT), H).serve_forever()

