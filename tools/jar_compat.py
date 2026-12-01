#!/usr/bin/env python3
"""Static link check between two Kindle jar sets (hierarchy aware).

Usage:
  jar_compat.py <base_lib_dir> <new_lib_dir> <jar> [jar...]

Indexes classes/methods/fields + superclass/interface links of base_lib_dir and
of the selected new jars, then reports references from the new jars that cannot
be resolved by base + new jars (walking the inheritance chain). JDK classes are
ignored (provided by cvm's runtime, not by jars).
"""
import os, sys, zipfile, struct

JDK_PREFIXES = ('java/', 'javax/', 'com/sun/', 'sun/', 'org/xml/', 'org/w3c/', 'jdk/')

def u1(b,o): return b[o],o+1
def u2(b,o): return struct.unpack('>H', b[o:o+2])[0],o+2

def parse_class(data):
    if data[:4] != b'\xca\xfe\xba\xbe':
        return None
    o = 8
    cpc, o = u2(data, o)
    cp = [None]*cpc
    i = 1
    while i < cpc:
        tag = data[o]; o += 1
        if tag == 1:
            ln, o = u2(data, o)
            cp[i] = ('utf8', data[o:o+ln].decode('utf-8','replace')); o += ln
        elif tag in (3,4): o += 4
        elif tag in (5,6): o += 8; i += 1
        elif tag in (7,8,16,19,20):
            idx, o = u2(data, o); cp[i] = ('cls' if tag == 7 else 'other', idx)
        elif tag in (9,10,11):
            a, o = u2(data, o); c, o = u2(data, o); cp[i] = ('ref', a, c)
        elif tag == 12:
            a, o = u2(data, o); c, o = u2(data, o); cp[i] = ('nt', a, c)
        elif tag == 15:
            a = data[o]; o += 1; c, o = u2(data, o); cp[i] = ('mh', a, c)
        elif tag == 17:
            a, o = u2(data, o); c, o = u2(data, o); cp[i] = ('dyn', a, c)
        elif tag == 18:
            a, o = u2(data, o); c, o = u2(data, o); cp[i] = ('dyn', a, c)
        else:
            return None
        i += 1

    def utf(idx):
        it = cp[idx] if 0 < idx < cpc else None
        return it[1] if it and it[0] == 'utf8' else ''
    def clsname(idx):
        it = cp[idx] if 0 < idx < cpc else None
        return utf(it[1]) if it and it[0] == 'cls' else ''

    o += 2
    this_idx, o = u2(data, o)
    this_name = clsname(this_idx)
    sup_idx, o = u2(data, o)
    super_name = clsname(sup_idx) if sup_idx else ''
    ic, o = u2(data, o)
    ifs = []
    for _ in range(ic):
        ii, o = u2(data, o); ifs.append(clsname(ii))

    def skip_attrs(o):
        ac, o = u2(data, o)
        for _ in range(ac):
            ai, o = u2(data, o)
            al = struct.unpack('>I', data[o:o+4])[0]
            o += 4 + al
        return o

    fc, o = u2(data, o)
    fields = set()
    for _ in range(fc):
        o += 2
        n, o = u2(data, o); d, o = u2(data, o)
        fields.add(utf(n)+utf(d))
        o = skip_attrs(o)
    mc, o = u2(data, o)
    methods = set()
    for _ in range(mc):
        o += 2
        n, o = u2(data, o); d, o = u2(data, o)
        methods.add(utf(n)+utf(d))
        o = skip_attrs(o)

    refs = []
    for it in cp:
        if it and it[0] == 'ref':
            c = cp[it[1]] if 0 < it[1] < cpc else None
            nt = cp[it[2]] if 0 < it[2] < cpc else None
            if c and nt and c[0] == 'cls' and nt[0] == 'nt':
                refs.append((clsname(it[1]), utf(nt[1])+utf(nt[2])))
    return this_name, super_name, ifs, methods, fields, refs

class Index:
    def __init__(self):
        self.cls = {}   # name -> dict(super, ifs, methods, fields)
    def add(self, paths):
        for jp in paths:
            try: z = zipfile.ZipFile(jp)
            except Exception: continue
            for n in z.namelist():
                if not n.endswith('.class'): continue
                try: r = parse_class(z.read(n))
                except Exception: continue
                if not r: continue
                name, sup, ifs, ms, fs, _ = r
                e = self.cls.setdefault(name, {'super':'', 'ifs':[], 'methods':set(), 'fields':set()})
                if sup: e['super'] = sup
                e['ifs'] = list(set(e['ifs']) | set(ifs))
                e['methods'] |= ms
                e['fields'] |= fs
    def has_method(self, c, m, seen=None):
        if c.startswith(JDK_PREFIXES): return True
        e = self.cls.get(c)
        if not e: return False
        if m in e['methods']: return True
        seen = seen or set()
        if c in seen: return False
        seen.add(c)
        if e['super']:
            if e['super'].startswith(JDK_PREFIXES) or self.has_method(e['super'], m, seen): return True
        for i in e['ifs']:
            if self.has_method(i, m, seen): return True
        return False
    def has_field(self, c, f, seen=None):
        if c.startswith(JDK_PREFIXES): return True
        e = self.cls.get(c)
        if not e: return False
        if f in e['fields']: return True
        seen = seen or set()
        if c in seen: return False
        seen.add(c)
        if e['super']:
            if e['super'].startswith(JDK_PREFIXES) or self.has_field(e['super'], f, seen): return True
        for i in e['ifs']:
            if self.has_field(i, f, seen): return True
        return False

def main():
    if len(sys.argv) < 4:
        print(__doc__); return 1
    base_dir, new_dir, jars = sys.argv[1], sys.argv[2], sys.argv[3:]
    base = Index()
    base.add([os.path.join(base_dir,f) for f in os.listdir(base_dir) if f.endswith('.jar')])
    print(f'base: {len(base.cls)} classes')
    new = Index()
    new_files = [os.path.join(new_dir,j) for j in jars]
    new.add(new_files)
    # merge new into base
    for c,e in new.cls.items():
        b = base.cls.setdefault(c, {'super':'','ifs':[],'methods':set(),'fields':set()})
        if e['super']: b['super']=e['super']
        b['ifs']=list(set(b['ifs'])|set(e['ifs']))
        b['methods']|=e['methods']; b['fields']|=e['fields']
    print(f'new:  {len(new.cls)} classes provided')

    miss_c, miss_m = {}, {}
    for jp in new_files:
        z = zipfile.ZipFile(jp)
        for n in z.namelist():
            if not n.endswith('.class'): continue
            try: r = parse_class(z.read(n))
            except Exception: continue
            if not r: continue
            _,_,_,_,_,refs = r
            for c, md in refs:
                if c.startswith('[') or c.startswith(JDK_PREFIXES): continue
                if c not in base.cls:
                    miss_c.setdefault(c,set()).add(os.path.basename(jp)); continue
                if '(' in md:
                    if not base.has_method(c, md):
                        miss_m.setdefault((c,md),set()).add(os.path.basename(jp))
                else:
                    if not base.has_field(c, md):
                        miss_m.setdefault((c,md),set()).add(os.path.basename(jp))
    print(f'\n== missing classes: {len(miss_c)}')
    for c,js in sorted(miss_c.items())[:40]:
        print(f'  {c}  <- {",".join(sorted(js))[:70]}')
    print(f'\n== missing members: {len(miss_m)}')
    for (c,m),js in sorted(miss_m.items())[:60]:
        print(f'  {c}.{m}  <- {",".join(sorted(js))[:50]}')
    return 0

if __name__ == '__main__':
    sys.exit(main())
