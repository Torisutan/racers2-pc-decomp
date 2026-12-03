"""Attested class NAMES for every registered game-object class, straight out of the image.

Discovered 2026-08-26 (ticks 40p + 40r). Every registered class has:

  * a 4-slot `cRegister<T>` vtable in .rdata:
        [0x0040ec90 `lea eax,[ecx+4]; ret`] [MakeGameObj] [0x00403910 `xor eax,eax; ret`] [0x0040eca0]
  * a tiny REGISTRATION FUNCTION in .text, a few bytes in front of the factory:
        push <name string> / mov ecx,<global cRegister instance> / call <register> /
        mov dword ptr [instance],<register vtable> / ret

The `push` operand is the class name in plain ASCII. That is DIRECT PHYSICAL EVIDENCE: unlike
position, ordering or oracle symbol inventory, it cannot be defeated by a split .obj, an ICF fold
or a layout accident.

Usage:  python tools/register_names.py [--unrowed]
"""
import sys, os, struct, json, re

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import match_function_2 as M

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REG_S0, REG_S2, REG_S3 = 0x0040ec90, 0x00403910, 0x0040eca0


def load():
    data = open(M.OG_EXE, 'rb').read()
    pe = struct.unpack_from('<I', data, 0x3c)[0]
    nsec = struct.unpack_from('<H', data, pe + 6)[0]
    optsz = struct.unpack_from('<H', data, pe + 20)[0]
    ib = struct.unpack_from('<I', data, pe + 24 + 28)[0]
    secs = []
    off = pe + 24 + optsz
    for _ in range(nsec):
        nm = data[off:off + 8].rstrip(b'\0').decode('latin-1')
        vsz, va, rsz, ptr = struct.unpack_from('<IIII', data, off + 8)
        secs.append((nm, va, vsz, ptr, rsz))
        off += 40
    return data, ib, secs


def main(argv):
    only_unrowed = '--unrowed' in argv
    data, ib, secs = load()

    def fo(va):
        r = va - ib
        for _nm, sva, vsz, ptr, rsz in secs:
            if sva <= r < sva + max(vsz, rsz):
                return ptr + (r - sva)
        return None

    def cstr(va):
        o = fo(va)
        if o is None:
            return None
        e = data.find(b'\0', o, o + 96)
        if e < 0:
            return None
        s = data[o:e]
        if len(s) < 2 or not all(32 <= c < 127 for c in s):
            return None
        return s.decode('latin-1')

    rd = [s for s in secs if s[0] == '.rdata'][0]
    tx = [s for s in secs if s[0] == '.text'][0]

    # 1. every cRegister<T> register-vtable and its factory
    regs = []
    _, sva, vsz, ptr, rsz = rd
    for o in range(ptr, ptr + rsz - 16, 4):
        v0, v1, v2, v3 = struct.unpack_from('<IIII', data, o)
        if v0 == REG_S0 and v2 == REG_S2 and v3 == REG_S3:
            regs.append((ib + sva + (o - ptr), v1))

    # 2. the registration function that INSTALLS each register vtable: `c7 05 <inst> <regvt>`
    _, tva, tvsz, tptr, trsz = tx
    installs = {}
    for o in range(tptr, tptr + trsz - 10):
        if data[o] != 0xc7 or data[o + 1] != 0x05:
            continue
        inst, regvt = struct.unpack_from('<II', data, o + 2)
        if any(regvt == r[0] for r in regs):
            installs.setdefault(regvt, []).append((ib + tva + (o - tptr), inst))

    # 3. walk back from the install for the `push <string>`
    def name_for(regvt):
        for iva, inst in installs.get(regvt, []):
            io = fo(iva)
            for k in range(2, 48):
                o2 = io - k
                if o2 < tptr or data[o2] != 0x68:
                    continue
                s = cstr(struct.unpack_from('<I', data, o2 + 1)[0])
                if s:
                    return s, inst
        return None, None

    st = json.loads(open(os.path.join(ROOT, 'docs', 'evidence', '_audit', 'status.json'),
                         'rb').read().decode('latin-1'))
    fns = st['functions']

    print('%-12s %-12s %-30s %-12s %s' % ('REGVT', 'FACTORY', 'ATTESTED CLASS NAME', 'INSTANCE', 'factory row'))
    named = unrowed = 0
    for regvt, fac in sorted(regs, key=lambda t: t[1]):
        nm, inst = name_for(regvt)
        if nm:
            named += 1
        key = '0x%08x' % fac
        rowed = key in fns
        if not rowed:
            unrowed += 1
        if only_unrowed and rowed:
            continue
        r = fns.get(key) or {}
        print('0x%08x 0x%08x %-30s %-12s %s'
              % (regvt, fac, nm or '(no string found)',
                 ('0x%08x' % inst) if inst else '',
                 (r.get('ps2_name') or r.get('name') or '')[:44] if rowed else 'UNROWED'))
    print()
    print('%d register vtables; %d carry an attested name string; %d factories unrowed'
          % (len(regs), named, unrowed))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
