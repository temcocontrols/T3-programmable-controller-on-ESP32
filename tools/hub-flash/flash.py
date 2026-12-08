"""Temco ISP flasher (new/remote protocol) - reimplementation of ISP Tool 6.3.x.

Handshake:
  1. TCP :502, 64-byte 0xEE 0x10 ... -> device drops to bootloader (often RSTs the TCP).
  2. UDP broadcast + unicast a 45-byte DHCP_PACKET to :10000 from local :10001.
     Bootloader answers 31 bytes: "ReceiveDHCP" + ip[4] + product_name[11].
  3. TFTP-ish push: UDP :10000, header 00 03 <blk_hi> <blk_lo> + up to 512 bytes,
     ACK 00 04 <blk_hi> <blk_lo>. End packet = 512 bytes starting EE 10, ACK = 00 04 FF FF.
"""
import socket, struct, sys, time, os

PORT_FLASH = 10000
PORT_LOCAL = 10001
BLOCK = 512

def dhcp_packet(device_ip, assign_ip="0.0.0.0"):
    pkt = bytearray(45)
    pkt[0:13] = b"Temcocontrols"
    pkt[13:17] = socket.inet_aton(assign_ip)
    pkt[17:21] = socket.inet_aton("255.255.255.0")
    pkt[21:25] = socket.inet_aton("0.0.0.0")
    pkt[25:29] = socket.inet_aton(device_ip)
    return bytes(pkt)

def enter_bootloader(ip, tries=6):
    for i in range(tries):
        try:
            t = socket.create_connection((ip, 502), timeout=3)
            t.sendall(bytes([0xEE, 0x10]) + bytes(62))
            time.sleep(0.25)
            t.settimeout(2)
            try:
                r = t.recv(4096)
                print(f"  tcp reply len={len(r)} {r.hex()}")
            except socket.timeout:
                print("  tcp: no reply")
            t.close()
            return True
        except Exception as e:
            print(f"  tcp try {i+1}: {e}")
            time.sleep(0.4)
    return False

def handshake(ip, sock, rounds=200, assign=None):
    b = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    b.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
    pkt = dhcp_packet(ip, assign or ip)
    for i in range(rounds):
        b.sendto(pkt, ("255.255.255.255", PORT_FLASH))
        b.sendto(pkt, (ip, PORT_FLASH))
        time.sleep(0.05)
        for _ in range(3):
            sock.settimeout(0.02)
            try:
                data, addr = sock.recvfrom(2048)
            except socket.timeout:
                break
            if len(data) == 31 and data[:11] == b"ReceiveDHCP":
                dip = ".".join(str(x) for x in data[11:15])
                name = data[15:26].split(b"\x00")[0].decode(errors="replace")
                print(f"  DHCP reply from {addr[0]}: ip={dip} name={name!r} (round {i})")
                return dip, name, addr
            else:
                print(f"  udp {addr}: len={len(data)} {data[:32].hex()}")
    return None, None, None

def flash(ip, path, sock, skip=0):
    size = os.path.getsize(path)
    nblocks = (size + BLOCK - 1) // BLOCK
    print(f"  file {path} {size} bytes, {nblocks} blocks, skipping {skip}")
    addr = (ip, PORT_FLASH)
    with open(path, "rb") as f:
        blk = 0
        sent = 0
        t0 = time.time()
        while True:
            chunk = f.read(BLOCK)
            if not chunk:
                break
            blk += 1
            if blk <= skip:
                sent += len(chunk)
                continue
            pkt = bytes([0, 3, (blk >> 8) & 0xFF, blk & 0xFF]) + chunk
            ok = False
            for attempt in range(12):
                sock.sendto(pkt, addr)
                if blk == 1:
                    time.sleep(2.0)
                wait_until = time.time() + 3.0
                while time.time() < wait_until:
                    sock.settimeout(0.05)
                    try:
                        data, a = sock.recvfrom(2048)
                    except socket.timeout:
                        continue
                    if len(data) == 4 and data[1] == 4:
                        num = (data[2] << 8) | data[3]
                        if num == blk:
                            ok = True
                            break
                        if num == (blk + 1) & 0xFFFF:
                            ok = True
                            break
                if ok:
                    break
            if not ok:
                print(f"  block {blk} FAILED after retries")
                return False
            sent += len(chunk)
            if blk % 200 == 0 or blk == nblocks:
                el = time.time() - t0
                print(f"  {blk}/{nblocks} ({sent*100//size}%) {el:.0f}s")
    endpkt = bytes([0, 3, ((blk + 1) >> 8) & 0xFF, (blk + 1) & 0xFF]) + bytes([0xEE, 0x10]) + bytes(BLOCK - 2)
    for attempt in range(20):
        sock.sendto(endpkt, addr)
        wait_until = time.time() + 2.0
        while time.time() < wait_until:
            sock.settimeout(0.1)
            try:
                data, a = sock.recvfrom(2048)
            except socket.timeout:
                continue
            if len(data) >= 4 and data[1] == 4 and data[2] == 0xFF and data[3] == 0xFF:
                print("  END acknowledged")
                return True
            else:
                print(f"  end reply: {data.hex()}")
    print("  END not acknowledged")
    return False

if __name__ == "__main__":
    ip = sys.argv[1]
    mode = sys.argv[2] if len(sys.argv) > 2 else "dry"
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.bind(("0.0.0.0", PORT_LOCAL))
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    print(f"== target {ip} mode={mode}")
    print("== step 1: EE10 over TCP")
    enter_bootloader(ip)
    time.sleep(1)
    print("== step 2: DHCP handshake on udp/10000")
    dip, name, addr = handshake(ip, sock)
    if not dip:
        print("!! no handshake")
        sys.exit(2)
    print(f"== device ready at {dip} ({name})")
    if mode == "dry":
        sys.exit(0)
    print("== step 3: push image")
    ok = flash(ip, mode, sock)
    print("== result:", ok)
