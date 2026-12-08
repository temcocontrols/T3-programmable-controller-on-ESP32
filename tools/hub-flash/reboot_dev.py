import socket, time, sys
ip = sys.argv[1] if len(sys.argv) > 1 else "192.168.0.236"
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
for i in range(3):
    s.sendto(b"FLASH DONE", (ip, 10000))
    time.sleep(0.5)
print("sent FLASH DONE x3 to", ip, ":10000")
