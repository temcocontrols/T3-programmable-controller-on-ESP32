import os, socket, struct

def rd(ip, unit, start, count, t=3.0):
    s = socket.socket(); s.settimeout(t)
    try:
        s.connect((ip, 502))
        pdu = bytes([unit, 3]) + struct.pack(">HH", start, count)   # unit + fc + addr + qty
        mbap = struct.pack(">HHH", 1, 0, len(pdu))                  # len = unit + pdu bytes
        s.sendall(mbap + pdu)
        d = s.recv(512)
        if len(d) < 9:
            return ("SHORT", len(d))
        if d[7] & 0x80:
            return ("EXC", d[8])
        n = d[8]
        return [struct.unpack(">H", d[9 + 2 * i:11 + 2 * i])[0] for i in range(n // 2)]
    except Exception as e:
        return ("ERR", type(e).__name__)
    finally:
        s.close()

ip = "192.168.0.194"
print("reg4..7     :", rd(ip, 255, 4, 4))
print("reg11..16   :", rd(ip, 255, 11, 6))
print("reg1991..98 :", rd(ip, 255, 1991, 8))
p = r"C:\temp\hub2-build\temco_app.bin"
print("firmware    :", p, os.path.getsize(p) if os.path.exists(p) else "MISSING")
