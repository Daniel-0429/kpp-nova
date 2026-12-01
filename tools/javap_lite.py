#!/usr/bin/env python3
"""Minimal JVM class-file disassembler: dumps per-method string/field/method refs.

Usage: javap_lite.py <file.class> [method-name-substring]
"""
import struct, sys

def u1(b, o): return b[o], o+1
def u2(b, o): return struct.unpack('>H', b[o:o+2])[0], o+2
def u4(b, o): return struct.unpack('>I', b[o:o+4])[0], o+4

class CP:
    def __init__(self):
        self.items = [None]

def parse(path):
    b = open(path,'rb').read()
    o = 0
    magic, o = u4(b, o)
    minor, o = u2(b, o)
    major, o = u2(b, o)
    cpc, o = u2(b, o)
    items = [None]*cpc
    i = 1
    while i < cpc:
        tag, o = u1(b, o)
        if tag == 1:      # Utf8
            ln, o = u2(b, o); items[i] = ('utf8', b[o:o+ln].decode('utf8','replace')); o += ln
        elif tag in (3,4): o += 4
        elif tag in (5,6): o += 8; i += 1
        elif tag in (7,8,16,19,20):
            idx, o = u2(b, o); items[i] = (tag, idx)
        elif tag in (9,10,11,12,17,18):
            a, o = u2(b, o); c, o = u2(b, o); items[i] = (tag, a, c)
        elif tag == 15:
            a, o = u1(b, o); c, o = u2(b, o); items[i] = (tag, a, c)
        else:
            raise SystemExit(f'bad tag {tag} at cp#{i}')
        i += 1

    def utf(idx):
        it = items[idx]
        return it[1] if it and it[0]=='utf8' else f'<{idx}>'
    def name(idx):
        return utf(items[idx][1])
    def ref(idx):
        it = items[idx]
        if it[0] in (9,10,11):
            cls = name(it[1]); nt = items[it[2]]
            return f'{cls}.{utf(nt[1])}{utf(nt[2])}'
        if it[0] == 12:
            return utf(it[1]) + utf(it[2])
        return f'<{idx}>'

    # class header
    acc, o = u2(b, o)
    this, o = u2(b, o)
    superc, o = u2(b, o)
    ic, o = u2(b, o); o += ic*2
    fc, o = u2(b, o)
    fields = []
    for _ in range(fc):
        a, o = u2(b, o); n, o = u2(b, o); d, o = u2(b, o); ac, o = u2(b, o)
        for _ in range(ac):
            ai, o = u2(b, o); al, o = u4(b, o); o += al
        fields.append((utf(n), utf(d)))
    mc, o = u2(b, o)
    methods = []
    for _ in range(mc):
        a, o = u2(b, o); n, o = u2(b, o); d, o = u2(b, o); ac, o = u2(b, o)
        code = None
        for _ in range(ac):
            ai, o = u2(b, o); al, o = u4(b, o)
            if utf(ai) == 'Code':
                cl = b[o:o+al]
                mx, p = u2(cl, 0); ml, p = u2(cl, 0); ln, p = u4(cl, 0)
                code = cl[p:p+ln]
            o += al
        methods.append((utf(n), utf(d), code))
    return items, utf, name, ref, methods

OPS = {0x12:1, 0x13:2, 0x14:2, 0xb2:2, 0xb3:2, 0xb4:2, 0xb5:2,
       0xb6:2, 0xb7:2, 0xb8:2, 0xb9:4, 0xba:4, 0xbb:2, 0xbd:2,
       0xc0:2, 0xc1:2, 0x11:1, 0x19:1, 0x2a:0, 0x2b:0, 0x2c:0, 0x2d:0}

def dump(path, filt=None):
    items, utf, name, ref, methods = parse(path)
    print(f'== {path}')
    for mn, md, code in methods:
        if filt and filt not in mn: continue
        if code is None: continue
        strs, refs = [], []
        p = 0
        while p < len(code):
            op = code[p]
            if op == 0x12 and p+1 < len(code):
                idx = code[p+1]
                if items[idx] and items[idx][0] == 8: strs.append(utf(items[idx][1]))
            elif op == 0x13 and p+2 < len(code):
                idx = struct.unpack('>H', code[p+1:p+3])[0]
                if items[idx] and items[idx][0] == 8: strs.append(utf(items[idx][1]))
            elif op in (0xb2,0xb3,0xb4,0xb5,0xb6,0xb7,0xb8,0xb9) and p+2 < len(code):
                idx = struct.unpack('>H', code[p+1:p+3])[0]
                if 0 < idx < len(items) and items[idx]: refs.append(ref(idx))
            p += 1 + OPS.get(op, 1)
        print(f'\n-- {mn}{md}')
        if strs:
            print('   strings:', ', '.join(dict.fromkeys(strs)))
        if refs:
            print('   refs:', ', '.join(dict.fromkeys(refs))[:1200])

if __name__ == '__main__':
    dump(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else None)
