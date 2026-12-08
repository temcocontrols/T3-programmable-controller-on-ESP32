import socket, sys, subprocess
ip = sys.argv[1] if len(sys.argv) > 1 else "192.168.0.236"
def modbus(cmd, label):
    s = socket.socket(); s.settimeout(2.0)
    try:
        s.connect((ip, 502))
        s.sendall(cmd)
        d = s.recv(256)
        print(f"{label}: {len(d)} bytes {d.hex()}")
    except Exception as e:
        print(f"{label}: fail {e}")
    finally:
        s.close()
# report slave id
modbus(bytes.fromhex("0001000000020111"), "Modbus 0x11 report slave id")
# read holding registers 0..3 unit 1
modbus(bytes.fromhex("000200000006010300000004"), "Modbus 0x03 read HR 0-3")
# read device identification (0x2B / 0x0E)
modbus(bytes.fromhex("000300000005012b0e0100"), "Modbus 0x2B/0x0E device id")
