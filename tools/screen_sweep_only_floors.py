# -*- coding: utf-8 -*-
# 43u: find OLD SWEEP-ONLY floors -- rows whose match cites a backend sweep but names NO mechanism
# read out of the listing. Those are the 43l class: a sweep shows the backends agree, never why.
import json, os, re

ROOT = r'C:\Games\decompLR2.rep'
d = json.loads(open(os.path.join(ROOT, r'docs\evidence\_audit\status.json'), 'rb').read().decode('latin-1'))
fns = d['functions']
ADDR_RE = re.compile(r'^0x[0-9a-f]{8}$')

# already spent / blocked -- do not propose
BLOCK = set("""0x004402b0 0x00405cf0 0x0048c340 0x00451640 0x0043b980 0x004e2160 0x00443360
0x00401830 0x0043f8d0 0x004fd580 0x00423000 0x00489860 0x00433fc0 0x0044afb0 0x004626e0
0x004b3330 0x004c53a0 0x004f64d0 0x004403f0""".split())

# a "mechanism" means the row quotes actual instructions / register roles from the listing
# A "mechanism" is ANY named cause -- an instruction quoted from the listing, an x87/scheduling
# story, or a compiler-behaviour verb. The first version of this screen used a short instruction
# list and produced 86 hits, of which the two smallest were BOTH false positives (a `movsx`
# sign-extend floor and an x87 operand-order floor). Widen aggressively: a false NEGATIVE here just
# skips a candidate, a false POSITIVE wastes a whole tick re-deriving what the row already says.
MECH = (
    # instructions quoted from a listing
    'mov ', 'movsx', 'movzx', 'lea ', 'push e', 'pop e', 'xor e', 'cmp e', 'test e', 'sub esp',
    'add esp', 'sar', 'shl', 'shr', 'imul', 'idiv', 'setne', 'sete', 'jmp', 'jz', 'jnz',
    'fld', 'fst', 'fmul', 'fadd', 'fsub', 'fdiv', 'fcom', 'fnstsw', 'fxch',
    # named causes in prose
    'MECHANISM', 'FIRST DIVERGENCE', 'instruction by instruction', 'walked', 'operand-order',
    'operand order', 'sign-extend', 'sign extend', 'x87', 'CSE', 'schedules', 'scheduling',
    'inlin', 'spill', 'reload', 'live range', 'register-alloc', 'REGISTER_ALLOC',
    'loop-rotation', 'loop rotation', 'stack slot', 'frame', 'vtable', 'reloc',
    # third false-positive class found this tick: register-COLORING prose naming no instruction
    'transpose', 'coloring', 'colouring', 'colors ', 'colours ', 'invariant', 'INVARIANT',
)
SWEEP = ('backend sweep', 'BACKEND SWEEP', 'sweep:', 'SWEEP:', 'base ', 'pack5', 'sp5')

rows = []
for a, r in fns.items():
    if not ADDR_RE.match(a) or a in BLOCK:
        continue
    if r.get('state') not in ('REIMPLEMENTED', 'IDENTIFIED'):
        continue
    src = r.get('src') or ''
    if not src or not os.path.exists(os.path.join(ROOT, src.replace('/', os.sep))):
        continue
    # 43x: EVIDENCE LIVES IN `notes` TOO. Screening `match` alone reported four survivors that were
    # all documented -- sStoryData::SetDefaultValues has a 90-char `match` and a `notes` field naming
    # the exact mechanism ("OG borrows its persistent zero reg (EBP) as the store base"). Consider
    # BOTH fields, or this screen re-proposes rows the tree already explains.
    m = str(r.get('match') or '') + ' || ' + str(r.get('notes') or '')
    if not str(r.get('match') or ''):
        continue
    # CASE-INSENSITIVE. 43w: `0x0043f4a0` slipped through because its row says "REGISTER-COLORING
    # floor" while the token added in 43u was lowercase `coloring`. Every uppercase mechanism word
    # was invisible to this screen. Lowercase BOTH sides -- the tokens are all lowercase below.
    ml = m.lower()
    has_sweep = any(s.lower() in ml for s in SWEEP)
    has_mech = any(s.lower() in ml for s in MECH)
    # 43w: the token list is a WHITELIST OF SPELLINGS and the rows are free text. Every widening
    # found another abbreviation ("REGISTER-COLORING" vs coloring, "REG-ALLOC" vs register-alloc,
    # "schedule" vs schedules). That is unwinnable. **LENGTH is the robust signal: a row that truly
    # names no mechanism is SHORT** -- 43v's genuine target was 47 characters, while every false
    # positive so far ran 250-900. Tokens now only ever REMOVE a candidate; length decides.
    if len(m) >= 240:
        has_mech = True
    if has_sweep and not has_mech:
        size = r.get('pc_size')
        try:
            sz = int(str(size), 0) if size is not None else -1
        except Exception:
            sz = -1
        rows.append((sz, a, (r.get('ps2_name') or '')[:44], src, r.get('state')))

rows.sort()
print('SWEEP-CITED but NO MECHANISM, src on disk, not blocked: %d' % len(rows))
for sz, a, nm, src, st in rows[:24]:
    print("  %6s  %s  %-10s len=%-4d %-40s %s" % (hex(sz) if sz >= 0 else "?", a, st, len(str(fns[a].get("match") or "")), nm, src))
