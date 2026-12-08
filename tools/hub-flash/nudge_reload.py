import socket, struct, time, sys

ip = sys.argv[1] if len(sys.argv) > 1 else "192.168.0.194"

def rd(unit, start, count, t=2.5):
    s = socket.socket(); s.settimeout(t)
    try:
        s.connect((ip, 502))
        pdu = bytes([unit, 3]) + struct.pack(">HH", start, count)
        s.sendall(struct.pack(">HHH", 1, 0, len(pdu)) + pdu)
        d = s.recv(512)
        if len(d) < 9: return ("SHORT", len(d))
        if d[7] & 0x80: return ("EXC", d[8])
        n = d[8]
        return [struct.unpack(">H", d[9+2*i:11+2*i])[0] for i in range(n//2)]
    except Exception as e:
        return ("ERR", type(e).__name__)
    finally:
        s.close()

def wr(unit, addr, val, t=2.5):
    s = socket.socket(); s.settimeout(t)
    try:
        s.connect((ip, 502))
        pdu = bytes([unit, 6]) + struct.pack(">HHH", addr, val, 0)[:4]
        s.sendall(struct.pack(">HHH", 1, 0, len(pdu)) + pdu)
        d = s.recv(64)
        return d[:8].hex()
    except Exception as e:
        return "ERR " + type(e).__name__
    finally:
        s.close()

print("before:", rd(255, 4, 4), rd(255, 11, 6))
u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
u.sendto(b"FLASH DONE", (ip, 10000))
u.close()
print("sent FLASH DONE to udp 10000")
for i in range(6):
    time.sleep(5)
    r = rd(255, 4, 2)
    print(f"  +{(i+1)*5:2d}s reg4/5 = {r}")
    if r == [9, 69] or (isinstance(r, list) and r != [0, 0]):
        break
print("after :", rd(255, 0, 8))
