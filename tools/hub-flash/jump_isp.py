import socket, sys, time, struct
ip = sys.argv[1]

def xact(pdu, unit=1):
    s = socket.socket(); s.settimeout(2.0)
    s.connect((ip, 502))
    s.sendall(struct.pack(">HHHB", 1, 0, len(pdu) + 1, unit) + pdu)
    try:
        d = s.recv(512)
        return d
    except socket.timeout:
        return b""
    finally:
        s.close()

print("read reg16:", xact(bytes([3, 0, 16, 0, 1])).hex())
time.sleep(0.3)
print("write reg16=0x7F:", xact(bytes([6, 0, 16, 0, 0x7F])).hex())
time.sleep(3)
u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); u.settimeout(2)
u.sendto(b"\x00\x03\x00\x01" + bytes(8), (ip, 10000))
try:
    d, a = u.recvfrom(512)
    print("loader:", len(d), d[:8].hex())
except socket.timeout:
    print("no loader reply")
