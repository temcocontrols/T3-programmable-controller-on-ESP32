import socket,sys
ip=sys.argv[1]
def rd(addr,cnt):
    s=socket.socket(); s.settimeout(2.5); s.connect((ip,502))
    req=bytes([0,1,0,0,0,6,1,3])+addr.to_bytes(2,'big')+cnt.to_bytes(2,'big')
    s.sendall(req); d=s.recv(512); s.close()
    if len(d)>=9 and d[7]==3:
        n=d[8]; return [int.from_bytes(d[9+i*2:11+i*2],'big') for i in range(n//2)]
    return d.hex()
print("1991-1998", rd(1991,8))
print("16 status", rd(16,1))
print("3-6", rd(3,4))
