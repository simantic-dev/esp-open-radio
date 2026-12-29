#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""Decrypt the data frames of a WPA2-PSK capture with an implementation that is not the firmware's (E266).
usage: e266_ccmp_check.py CAPTURE.pcap SSID PASSWORD   (needs the python package cryptography; one station, one handshake)"""
import collections,hashlib,hmac,struct,sys
from cryptography.hazmat.primitives.ciphers.aead import AESCCM
d=open(sys.argv[1],'rb').read();p=24;fr=[];sums=collections.Counter()
lt=struct.unpack('<I',d[20:24])[0]
while p<len(d):
    s,u,n,_=struct.unpack('<4I',d[p:p+16]);f=d[p+16:p+16+n];p+=16+n
    if lt==127:f=f[struct.unpack('<H',f[2:4])[0]:]
    fr.append((s+u/1e6,f))
pmk=hashlib.pbkdf2_hmac('sha1',sys.argv[3].encode(),sys.argv[2].encode(),4096,32)
an=sn=aa=sa=None;tk=None
for t,f in fr:
    if f[0]&0xc!=8:continue
    h=26 if f[0]&0x80 else 24
    prot=f[1]&0x40; b=f[h:]
    if not prot:
        if b[6:8]==b'\x88\x8e':
            e=b[8:];info=e[5]<<8|e[6]
            print('%.3f EAPOL info %04x %s len %d'%(t,info,'to ap' if f[1]&1 else 'from ap',len(e)))
            if info&0x80 and not info&0x100: an=e[17:49];aa=f[10:16];sa=f[4:10]
            elif not info&0x80 and e[17:49]!=bytes(32):
                sn=e[17:49];data=min(aa,sa)+max(aa,sa)+min(an,sn)+max(an,sn)
                ptk=b''.join(hmac.new(pmk,b'Pairwise key expansion\0'+data+bytes([i]),hashlib.sha1).digest() for i in range(3))[:48];tk=ptk[32:]
        continue
    pn=bytes([b[7],b[6],b[5],b[4],b[1],b[0]])
    fc0=f[0]&0x8f;fc1=f[1]&0xc7
    aad=bytes([fc0,fc1])+f[4:22]+bytes([f[22]&15,0])+(bytes([f[24]&15,0]) if h==26 else b'')
    non=bytes([f[24]&15 if h==26 else 0])+f[10:16]+pn
    res=None
    for cut in (0,4):
        try: res=AESCCM(tk,8).decrypt(non,b[8:len(b)-cut],aad);break
        except Exception: pass
    sums['decrypts' if res else 'fails']+=1
    print('%.3f %s pn %d len %d group %d:'%(t,'to ap' if f[1]&1 else 'from ap',int.from_bytes(pn,'big'),len(f),f[4]&1),'decrypts, ethertype '+res[6:8].hex()+' cut %d'%cut if res else 'does NOT decrypt with TK')
print('protected frames:',dict(sums))
