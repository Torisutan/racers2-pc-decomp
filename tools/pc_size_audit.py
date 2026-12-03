"""pc_size_audit.py -- does every row's recorded pc_size actually END where a function can end?

Why this exists (tick 38l, 2026-08-26): 0x00485f90 was recorded as 0x18 when the true size is 0x1e. That
kind of error is INVISIBLE to everything else we run:

  * `match_function_2.py` given an under-long --og-size does not fail -- it compares a PREFIX of both
    sides. At 0x18 it printed `OG insns: 8  ours: 8`, 100.0 skeleton, and a clean PASS, with the last two
    instructions hidden on each side.
  * `audit_bytematch.py` cannot catch it either, because the gate re-slices the OG using the SAME recorded
    pc_size. Garbage in, green out.

(The OVER-long case is already known and is less dangerous: it disassembles padding as body and visibly
corrupts the score.)

The test
--------
A function's last instruction must be a terminator. So slice [pc_addr, pc_addr+pc_size) and look at how it
ENDS:

    c3                    ret
    c2 imm16              ret n
    e9 rel32 / eb rel8    tail jmp
    cc                    int3
    ff 25 / ff 20..       indirect jmp (import thunk / jump table)

Anything else means the recorded size stops mid-instruction or mid-body -- exactly the 38l defect.

Second, weaker check: what FOLLOWS the slice should be inter-function padding (`90`/`cc`) or a 16-byte
aligned boundary. A slice that ends in the middle of a run of real code is reported as a NOTE.

This is a HEURISTIC, not a verdict. Known-legitimate exceptions exist -- a function whose last instruction
is a tail-call `jmp` that the linker folded, data embedded after the body, hand-written asm. Read the bytes
before changing any row, and remember the size is only ever settled by decoding to the LAST terminator
(37w/38i: a `jz` can jump PAST an early `ret` into a tail block, so the FIRST `ret` is not the end).

Usage
-----
    python tools/pc_size_audit.py                 # all rows
    python tools/pc_size_audit.py --src src/car   # one subtree
    python tools/pc_size_audit.py --state DONE    # only byte-DONE rows
"""
import argparse
import json
import os
import struct

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STATUS = os.path.join(ROOT, 'docs', 'evidence', '_audit', 'status.json')


def load_image():
    import importlib.util
    spec = importlib.util.spec_from_file_location('mf2', os.path.join(ROOT, 'tools', 'match_function_2.py'))
    mf2 = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mf2)
    data = open(mf2.OG_EXE, 'rb').read()
    pe = struct.unpack_from('<I', data, 0x3c)[0]
    nsec = struct.unpack_from('<H', data, pe + 6)[0]
    optsz = struct.unpack_from('<H', data, pe + 20)[0]
    base = struct.unpack_from('<I', data, pe + 24 + 28)[0]
    secs = []
    off = pe + 24 + optsz
    for _ in range(nsec):
        name = data[off:off + 8].rstrip(b'\0').decode('latin-1')
        vsz, va, rsz, ptr = struct.unpack_from('<IIII', data, off + 8)
        secs.append((name, base + va, vsz, ptr, rsz))
        off += 40
    return data, secs


def make_reader(data, secs):
    def read(va, n):
        for _, sva, vsz, ptr, rsz in secs:
            if sva <= va < sva + vsz:
                o = ptr + (va - sva)
                if va - sva + n <= rsz:
                    return data[o:o + n]
        return None
    return read


def classify_tail(b):
    """b is the slice. Return (kind, ok)."""
    if not b:
        return 'EMPTY', False
    if b[-1] == 0xc3:
        return 'ret', True
    if b[-1] == 0xcc:
        return 'int3', True
    if len(b) >= 3 and b[-3] == 0xc2:
        return 'ret n', True
    if len(b) >= 5 and b[-5] == 0xe9:
        return 'jmp rel32', True
    if len(b) >= 2 and b[-2] == 0xeb:
        return 'jmp rel8', True
    if len(b) >= 6 and b[-6] == 0xff and b[-5] in (0x25, 0x15):
        return 'jmp/call [mem]', True
    # ff /2 (call r/m32) and ff /4 (jmp r/m32). A vtable tail-dispatch like `ff 60 08` = jmp [eax+8]
    # is a normal way for a thunk to end.
    #
    # **DECODE THE ModRM EXACTLY -- do NOT just look for an `ff` a few bytes back (38v).** The first
    # version of this check accepted any `ff` at 2, 3 or 4 bytes from the end with reg==2/4, which
    # silently ACCEPTS A TRUNCATED ENCODING: 0x00449730 records 0x18 and ends `... ff 62`, but `ff 62`
    # is mod=01 and therefore needs a disp8 -- the real instruction is `ff 62 5c` and the real size is
    # 0x19. The loose check called that clean, i.e. it turned a size defect into a FALSE NEGATIVE.
    # The slice must end EXACTLY on the instruction boundary.
    for back in (2, 3, 4, 6, 7):
        if len(b) < back or b[-back] != 0xff:
            continue
        modrm = b[-back + 1]
        mod, reg, rm = modrm >> 6, (modrm >> 3) & 7, modrm & 7
        if reg not in (2, 4):
            continue
        length = 2
        if mod != 3 and rm == 4:
            length += 1                      # SIB byte
        if mod == 1:
            length += 1                      # disp8
        elif mod == 2:
            length += 4                      # disp32
        elif mod == 0 and rm == 5:
            length += 4                      # disp32 (no base)
        if length == back:
            return 'jmp/call r/m32', True
    return 'ENDS 0x%02x' % b[-1], False


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--src', default='')
    ap.add_argument('--state', default='')
    ap.add_argument('--quiet-notes', action='store_true', help='suppress the weaker trailing-padding NOTEs')
    args = ap.parse_args()

    data, secs = load_image()
    read = make_reader(data, secs)
    rows = json.loads(open(STATUS, 'rb').read().decode('latin-1'))['functions']

    items = []
    for key, r in rows.items():
        try:
            addr = int(key.split('#')[0], 16)
            size = int(str(r.get('pc_size') or '0'), 0)
        except ValueError:
            continue
        if not size:
            continue
        if args.src and not (r.get('src') or '').startswith(args.src):
            continue
        if args.state and r.get('state') != args.state:
            continue
        items.append((addr, size, key, r))
    items.sort()

    flags = notes = checked = 0
    for addr, size, key, r in items:
        b = read(addr, size)
        if b is None or len(b) < size:
            continue
        checked += 1
        kind, ok = classify_tail(b)
        if not ok:
            flags += 1
            after = read(addr + size, 16) or b''
            print('BAD-TAIL  %s  size %s  %-13s %-42s %s' % (
                key, r.get('pc_size'), r.get('state') or '', (r.get('src') or '')[:42], kind))
            print('          last 8 of slice: %s   next 8: %s' % (b[-8:].hex(' '), after[:8].hex(' ')))
            print('          %s' % ((r.get('ps2_name') or r.get('owner') or '')[:100]))
            continue
        if not args.quiet_notes:
            nxt = read(addr + size, 1)
            if nxt and nxt[0] not in (0x90, 0xcc) and (addr + size) % 16 != 0:
                notes += 1
                print('NOTE      %s  size %s ends at 0x%08x: not padding, not 16-aligned  (%s)' % (
                    key, r.get('pc_size'), addr + size, (r.get('ps2_name') or r.get('owner') or '')[:60]))

    print('')
    print('checked %d rows ; BAD-TAIL %d ; NOTE %d' % (checked, flags, notes))
    print('HEURISTIC, NOT A VERDICT -- decode to the LAST terminator before changing any row.')


if __name__ == '__main__':
    main()
