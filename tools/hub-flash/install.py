"""Push an app image to the Temco network bootloader.

Same wire protocol as ISP Tool (see flash.py), but patient: the hub needs a few
seconds after the EE10 drop before its DHCP listener is up, and a small image
can be pushed in well under a minute.

usage: install.py <ip> <firmware.bin> [handshake_s]
"""
import os, socket, sys, time

PORT_FLASH = 10000
PORT_LOCAL = 10001
BLOCK = 512

ip = sys.argv[1]
path = sys.argv[2]
handshake_s = int(sys.argv[3]) if len(sys.argv) > 3 else 90


def dhcp_packet(device_ip, assign_ip):
    pkt = bytearray(45)
    pkt[0:13] = b"Temcocontrols"
    pkt[13:17] = socket.inet_aton(assign_ip)
    pkt[17:21] = socket.inet_aton("255.255.255.0")
    pkt[21:25] = socket.inet_aton("0.0.0.0")
    pkt[25:29] = socket.inet_aton(device_ip)
    return bytes(pkt)


def enter(ip):
    try:
        t = socket.create_connection((ip, 502), timeout=3)
        t.sendall(bytes([0xEE, 0x10]) + bytes(62))
        time.sleep(0.3)
        try:
            t.settimeout(1.5)
            r = t.recv(4096)
            print(f"  tcp reply len={len(r)}")
        except socket.timeout:
            print("  tcp: no reply (expected, the app resets to the loader)")
        t.close()
        return True
    except Exception as e:
        print(f"  tcp enter failed: {e}")
        return False


def handshake(ip, sock, seconds):
    b = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    b.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
    pkt = dhcp_packet(ip, ip)
    t0 = time.time()
    rounds = 0
    while time.time() - t0 < seconds:
        rounds += 1
        b.sendto(pkt, ("255.255.255.255", PORT_FLASH))
        b.sendto(pkt, (ip, PORT_FLASH))
        time.sleep(0.1)
        for _ in range(4):
            sock.settimeout(0.05)
            try:
                data, addr = sock.recvfrom(2048)
            except socket.timeout:
                break
            if len(data) == 31 and data[:11] == b"ReceiveDHCP":
                dip = ".".join(str(x) for x in data[11:15])
                name = data[15:26].split(b"\x00")[0].decode(errors="replace")
                print(f"  DHCP reply from {addr[0]}: ip={dip} name={name!r} "
                      f"(round {rounds}, {time.time() - t0:.1f}s)")
                return dip, name
            print(f"  udp {addr}: len={len(data)} {data[:24].hex()}")
    print(f"  no handshake in {seconds}s ({rounds} rounds)")
    return None, None


def push(ip, path, sock):
    size = os.path.getsize(path)
    nblocks = (size + BLOCK - 1) // BLOCK
    print(f"  file {os.path.basename(path)} {size} bytes, {nblocks} blocks")
    addr = (ip, PORT_FLASH)
    t0 = time.time()
    with open(path, "rb") as f:
        for blk in range(1, nblocks + 1):
            chunk = f.read(BLOCK)
            pkt = bytes([0, 3, blk >> 8 & 0xFF, blk & 0xFF]) + chunk
            ok = False
            for _ in range(20):
                sock.sendto(pkt, addr)
                wait_until = time.time() + 2.0
                while time.time() < wait_until:
                    sock.settimeout(0.05)
                    try:
                        data, _a = sock.recvfrom(2048)
                    except socket.timeout:
                        continue
                    if len(data) == 4 and data[1] == 4:
                        num = (data[2] << 8) | data[3]
                        if num in (blk, (blk + 1) & 0xFFFF):
                            ok = True
                            break
                        if num == (blk - 1) & 0xFFFF:
                            continue
                if ok:
                    break
            if not ok:
                print(f"  block {blk} FAILED")
                return False
            if blk % 100 == 0 or blk == nblocks:
                el = time.time() - t0
                print(f"  {blk}/{nblocks} ({blk * 100 // nblocks}%) {el:.0f}s")

    endpkt = bytes([0, 3, (nblocks + 1) >> 8 & 0xFF, (nblocks + 1) & 0xFF]) \
        + bytes([0xEE, 0x10]) + bytes(BLOCK - 2)
    for _ in range(20):
        sock.sendto(endpkt, addr)
        wait_until = time.time() + 2.0
        while time.time() < wait_until:
            sock.settimeout(0.1)
            try:
                data, _a = sock.recvfrom(2048)
            except socket.timeout:
                continue
            if len(data) >= 4 and data[1] == 4 and data[2] == 0xFF and data[3] == 0xFF:
                print("  END acknowledged")
                return True
    print("  END not acknowledged")
    return False


if __name__ == "__main__":
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.bind(("0.0.0.0", PORT_LOCAL))
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    print(f"== target {ip} file {path}")
    print("== step 1: EE10 drop to the loader")
    enter(ip)
    print("== step 2: wait for the loader")
    time.sleep(3)
    dip, name = handshake(ip, sock, handshake_s)
    if not dip:
        sys.exit(2)
    print(f"== device ready: {dip} ({name})")
    print("== step 3: push")
    ok = push(ip, path, sock)
    print("== result:", "OK" if ok else "FAILED")
    sys.exit(0 if ok else 1)
