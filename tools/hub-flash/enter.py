import socket, sys, time
ip = sys.argv[1]
s = socket.socket(); s.settimeout(3)
try:
    s.connect((ip, 502))
    for i in range(20):
        s.sendall(b"\xee\x10" + bytes(62))
        time.sleep(0.05)
    # try to read a reply
    s.settimeout(2)
    try:
        d = s.recv(64)
        print("reply", len(d), d.hex())
    except socket.timeout:
        print("no reply on 502 after EE10 burst")
finally:
    s.close()

u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); u.settimeout(1.5)
u.sendto(b"\x00\x03\x00\x01" + bytes(8), (ip, 10000))
try:
    d, a = u.recvfrom(512)
    print("loader alive:", len(d), d[:8].hex())
except socket.timeout:
    print("no loader reply on 10000")
u.close()
