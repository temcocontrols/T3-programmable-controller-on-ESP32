import json, os, sys
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

HERE = os.path.dirname(os.path.abspath(__file__))
HTML = os.path.join(os.path.dirname(HERE), '..', 'main', 'webui', 'hub.html')

MOCK = {
    "ip": "192.168.0.191", "id": 10, "product": 12, "hw": 3, "mini_type": 2,
    "ver": "3.9", "app": "temco-hub", "sig": "4blip",
    "uptime": 9134, "heap": 231120, "heap_min": 148520, "heap_max": 391000,
    "flash_size": 33554432, "flash_used": 16777216, "reset": 1,
    "rssi": -57, "ssid": "Temco-Office", "temp": None,
}

class H(BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass
    def do_GET(self):
        if self.path.split('?')[0] == '/api/hub':
            b = json.dumps(MOCK).encode()
            self.send_response(200)
            self.send_header('Content-Type', 'application/json')
            self.send_header('Content-Length', str(len(b)))
            self.end_headers()
            self.wfile.write(b)
            return
        try:
            with open(HTML, 'rb') as f:
                b = f.read()
        except OSError:
            self.send_response(404); self.end_headers(); return
        self.send_response(200)
        self.send_header('Content-Type', 'text/html')
        self.send_header('Content-Length', str(len(b)))
        self.end_headers()
        self.wfile.write(b)

if __name__ == '__main__':
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8111
    ThreadingHTTPServer(('127.0.0.1', port), H).serve_forever()
