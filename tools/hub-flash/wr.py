import socket, sys
ip = sys.argv[1]; reg = int(sys.argv[2]); val = int(sys.argv[3], 0)

def write_single(ip, reg, val):
    s = socket.socket(); s.settimeout(2.0)
    body = bytes([0x06, reg >> 8, reg & 0xFF, val >> 8, val & 0xFF])
    pdu = bytes([0x00, 0x01, 0x00, 0x00, 0, len(body) + 1, 0x01]) + body
    s.connect((ip, 502)); s.sendall(pdu)
    d = s.recv(512); s.close()
    return d.hex() if d else None

print(ip, "write reg", reg, "=", hex(val), "->", write_single(ip, reg, val))
