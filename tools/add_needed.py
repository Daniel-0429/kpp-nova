#!/usr/bin/env python3
"""Replace DT_NEEDED libstackdump.so.1 (debug helper, unused in our flow) with
rnshim1.so — same-slot replacement, so the dynstr offset is guaranteed valid."""
import struct

src='extract/pw3_5.13.7/rootfs_app/app/bin/KPPMainAppV1'
data=bytearray(open(src,'rb').read())
old=b'libstackdump.so.1\x00'
new=b'rnshim1.so\x00'
i=data.find(old)
assert i>0, "dynstr entry not found"
data[i:i+len(old)]=new+b'\x00'*(len(old)-len(new))
open('tools/KPPMainAppV1_needed4','wb').write(data)
print("patched: stackdump -> rnshim1.so at", hex(i))
