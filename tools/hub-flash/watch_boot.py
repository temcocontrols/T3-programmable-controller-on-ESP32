import socket, struct, time

ip = "192.168.0.194"

def rd(unit, start, count, t=2.0):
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

print("unit 255:", rd(255, 4, 2), " unit 1:", rd(1, 4, 2), " unit 254:", rd(254, 4, 2))
for i in range(12):
    time.sleep(5)
    r255 = rd(255, 4, 2)
    print(f"+{(i+1)*5:3d}s  reg4/5={r255}")
    if isinstance(r255, list) and r255 != [0, 0]:
        print("  BOOTED, version", r255[1] * 100 + r255[0])
        break
