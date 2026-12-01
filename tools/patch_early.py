#!/usr/bin/env python3
"""Replace an EARLY DT_NEEDED (libKindleNDKStringShared.so, #7 in list, small
helper lib) with rnshim3.so so our interposed definition wins the symbol
lookup against libKPPModule.so's definition.

We must also provide the symbols KPPMainAppV1 imports from the replaced lib
(sdump_* comes from libstackdump, not this one — check imports of
libKindleNDKStringShared below) or re-export nothing if the binary doesn't
reference it directly (likely: NDK helpers are used by other libs, which will
still find the real lib later in their own NEEDED lists).
"""
import struct, subprocess

src='extract/pw3_5.13.7/rootfs_app/app/bin/KPPMainAppV1'
data=bytearray(open(src,'rb').read())

# what does the BINARY itself import from libKindleNDKStringShared? It only
# lists UND symbols; we can't attribute them to a lib statically. Assume
# indirect usage only (other NDK libs provide the same symbols later).
old=b'libKindleNDKStringShared.so\x00'
new=b'rnshim3.so\x00'
i=data.find(old)
assert i>0, "dynstr entry not found"
data[i:i+len(old)]=new+b'\x00'*(len(old)-len(new))
open('tools/KPPMainAppV1_r4','wb').write(data)
print("patched early slot: libKindleNDKStringShared.so -> rnshim3.so at",hex(i))

out=subprocess.run(['llvm-readelf','-d','tools/KPPMainAppV1_r4'],capture_output=True,text=True).stdout
print([l.strip() for l in out.splitlines() if 'rnshim3' in l])
