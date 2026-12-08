"""Reboot the hub through its own Wi-Fi page and catch the network loader.

The setup page's Save handler POSTs /save and the app restarts.  The Temco
loader listens on udp/10000 for a short window right after a restart, so the
DHCP handshake is started first and the reboot is triggered from a thread.

usage: catch_loader.py <ip> <firmware.bin> [window_s]
"""
import socket, sys, threading, time, urllib.request

ip = sys.argv[1]
path = sys.argv[2] if len(sys.argv) > 2 else None
window = int(sys.argv[3]) if len(sys.argv) > 3 else 40

PORT_FLASH = 10000
PORT_LOCAL = 10001
BLOCK = 512


def boot_into_loader():
    time.sleep(1.5)
    body = b"ssid=TemcoBench&password=unused123"
    req = urllib.request.Request(f"http://{ip}/save", data=body, method="POST",
                                 headers={"Content-Type": "application/x-www-form-urlencoded"})
    try:
        with urllib.request.urlopen(req, timeout=6) as r:
            print(f"  /save -> {r.status} {r.read(80)!r}")
    except Exception as e:
        print(f"  /save failed ({e}); falling back to EE10")
        try:
            t = socket.create_connection((ip, 502), timeout=3)
            t.sendall(bytes([0xEE, 0x10]) + bytes(62))
            t.close()
        except Exception as e2:
            print(f"  EE10 failed: {e2}")


def dhcp_packet(dev):
    p = bytearray(45)
    p[0:13] = b"Temcocontrols"
    p[13:17] = socket.inet_aton(dev)
    p[17:21] = socket.inet_aton("255.255.255.0")
    p[21:25] = socket.inet_aton("0.0.0.0")
    p[25:29] = socket.inet_aton(dev)
    return bytes(p)


def push(sock, dev, path):
    size = __import__("os").path.getsize(path)
    n = (size + BLOCK - 1) // BLOCK
    print(f"  pushing {size} bytes in {n} blocks")
    addr = (dev, PORT_FLASH)
    t0 = time.time()
    with open(path, "rb") as f:
        for blk in range(1, n + 1):
            chunk = f.read(BLOCK)
            pkt = bytes([0, 3, blk >> 8 & 0xFF, blk & 0xFF]) + chunk
            ok = False
            for _ in range(20):
                sock.sendto(pkt, addr)
                until = time.time() + 2.0
                while time.time() < until:
                    sock.settimeout(0.05)
                    try:
                        d, _a = sock.recvfrom(2048)
                    except socket.timeout:
                        continue
                    if len(d) == 4 and d[1] == 4 and ((d[2] << 8) | d[3]) in (blk, (blk + 1) & 0xFFFF):
                        ok = True
                        break
                if ok:
                    break
            if not ok:
                print(f"  block {blk} failed")
                return False
            if blk % 100 == 0 or blk == n:
                print(f"  {blk}/{n} ({blk * 100 // n}%) {time.time() - t0:.0f}s")
    end = bytes([0, 3, (n + 1) >> 8 & 0xFF, (n + 1) & 0xFF]) + bytes([0xEE, 0x10]) + bytes(BLOCK - 2)
    for _ in range(20):
        sock.sendto(end, addr)
        until = time.time() + 2.0
        while time.time() < until:
            sock.settimeout(0.1)
            try:
                d, _a = sock.recvfrom(2048)
            except socket.timeout:
                continue
            if len(d) >= 4 and d[1] == 4 and d[2] == 0xFF and d[3] == 0xFF:
                print("  END ack")
                return True
    print("  END not acked")
    return False


sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
sock.bind(("0.0.0.0", PORT_LOCAL))
sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
bcast = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
bcast.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)

print(f"== listening for the loader; reboot of {ip} in 1.5 s")
threading.Thread(target=boot_into_loader, daemon=True).start()

pkt = dhcp_packet(ip)
t0 = time.time()
dev = None
while time.time() - t0 < window:
    bcast.sendto(pkt, ("255.255.255.255", PORT_FLASH))
    bcast.sendto(pkt, (ip, PORT_FLASH))
    time.sleep(0.1)
    sock.settimeout(0.05)
    try:
        d, a = sock.recvfrom(2048)
    except socket.timeout:
        continue
    if len(d) == 31 and d[:11] == b"ReceiveDHCP":
        dev = ".".join(str(x) for x in d[11:15])
        name = d[15:26].split(b"\x00")[0].decode(errors="replace")
        print(f"  loader up: {a[0]} dev={dev} name={name!r} after {time.time() - t0:.1f}s")
        break

if not dev:
    print(f"== no loader reply in {window}s")
    sys.exit(2)

if path:
    ok = push(sock, dev, path)
    print("== push:", "OK" if ok else "FAILED")
    sys.exit(0 if ok else 1)
