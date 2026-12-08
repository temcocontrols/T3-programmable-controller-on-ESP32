import socket,sys
ip=sys.argv[1]
def rd(addr,cnt):
    s=socket.socket(); s.settimeout(2.0); s.connect((ip,502))
    req=bytes([0,1,0,0,0,6,1,3])+addr.to_bytes(2,'big')+cnt.to_bytes(2,'big')
    s.sendall(req); d=s.recv(256); s.close()
    if len(d)>=9 and d[7]==3:
        n=d[8]; vals=[int.from_bytes(d[9+i*2:11+i*2],'big') for i in range(n//2)]
        return vals
    return d.hex()
for a,c,l in [(0,8,'0-7'),(7,1,'7 model'),(11,2,'11-12 bootrev'),(34,1,'34 mini'),(4,2,'4-5 ver')]:
    print(l, rd(a,c))
