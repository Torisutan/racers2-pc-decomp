#!/usr/bin/env python3
"""audit_branch_targets.py - byte comparison of every DONE row with retail: branch targets, jump tables, long constants, callees.

WHY. The gate compares a normalised listing and masks what it cannot name, so a DONE row can carry a wrong jump table entry, a
branch that goes to another block, a wrong immediate or displacement in a long instruction, or a call of the wrong function of the
same shape. Measured 2026-12-23: 9 of 6037 DONE rows had such an error while the gate passed (two exchanged switch cases, a
rotated one, two float constants, an overload, a vtable ...). This tool looks at exactly that and at nothing else.

It is a SEPARATE, READ-ONLY check. It changes no verdict, exemption, golden or ledger row, and it exits 0 whatever it finds;
only --strict turns findings into exit 1, and there a finding that a person checked and wrote into
docs/evidence/_audit/branch_targets_verified.json does not count. The key of an entry contains both values, so an entry
stops applying as soon as either side changes, and is then reported as STALE.

  python tools/audit_branch_targets.py [-j 2]                 all DONE rows
  python tools/audit_branch_targets.py --src src/ai           files whose path contains this
  python tools/audit_branch_targets.py --pc 0x00406b30[,0x..] single rows
  python tools/audit_branch_targets.py --shard 0/4            one part of the files (0-based), writes its facts to scratch/baseline
  python tools/audit_branch_targets.py --merge 4              joins the parts of --shard i/4 and does the comparison over the whole tree
  python tools/audit_branch_targets.py --selftest             plants one error of each kind in temporary copies of our .obj files
  options: --json FILE  --table FILE (findings as a Markdown table)  --strict  --state IDENTIFIED (any ledger state)
Exit: 0 done, 1 findings and --strict, 2 usage / nothing compared / a row could not be compared and --strict.

WHAT IS COMPARED, per row, on the .obj this tree compiles to (backend and flags of the row) against the retail image:
  BRANCH    target of a jump or a short call without relocation       IMM / DISP   immediate / displacement of any length
  CODE      any other byte                                            TAIL         code of ours behind the row's size
  LABEL     relocated operand that points into the function itself (table address in the switch jump, recursion)
  TABLE     entry of the jump table behind the last ret               INDEX        byte of the index map behind it
and over all rows together, from the relocated operands that point out of a row:
  CALLEE    one function symbol that retail calls at two addresses    GLOBAL       the same for data and vtables
  NAME      two DONE rows that are recorded as one and the same symbol
  CONST     string or float constant with other bytes than retail     DATA         initialised variable of the file, likewise
A target is followed through retail's `jmp` thunks first; two addresses that end in the same code are not a finding. For
a BRANCH, TABLE or LABEL finding the note says when both targets hold the same instructions (harmless at run time, but still another text).
Rows that cannot be compared are listed as UNCHECKED, never as clean.

LIMITS. With --pc or --src the other files are missing, so CALLEE, GLOBAL and NAME say little. A symbol that is wrong in the same way at every place where it is used is not seen, nor are the contents of vtables. Short
functions that several functions of a file fit (counted as `several`) are accepted when one of them fits. Labels _$E<n> are not
trusted, their numbers move with every edit. IDENTIFIED rows make no sense here before their code is equal.
Several runs at once are safe: every process compiles in its own folder below the usual build folder (LR2_AGENT)."""
import argparse, collections, json, os, re, shutil, sqlite3, struct, sys, time
from concurrent.futures import ProcessPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import match_function_2 as M  # noqa: E402

ROOT = M.ROOT
DB = os.path.join(ROOT, 'docs', 'evidence', '_db', 'lr2.sqlite')
VERIFIED = os.path.join(ROOT, 'docs', 'evidence', '_audit', 'branch_targets_verified.json')
BASELINE = os.path.join(ROOT, 'scratch', 'baseline')
REL32 = 0x14
ROW_KINDS = ('BRANCH', 'IMM', 'DISP', 'CODE', 'TAIL', 'LABEL', 'TABLE', 'INDEX')
TREE_KINDS = ('CALLEE', 'GLOBAL', 'NAME', 'CONST', 'DATA')


# ------------------------------------------------------------------------------------------ rows
def ledger(state, src=None, pcs=None):
    """{src: [(pc, size, label, backend, flags)]}"""
    import verify_tu as V
    con = sqlite3.connect('file:%s?mode=ro' % DB, uri=True)
    q = ("select pc, size, src, backend, flags, (select json from fn_field where key=f.key and field='obj_label') "
         "from fn f where state=? and src like 'src/%' order by pc")
    jobs = collections.defaultdict(list)
    for pc, size, s, be, fl, lab in con.execute(q, (state,)):
        if (pcs and pc not in pcs) or (src and src.lower() not in s.lower()) or not size:
            continue
        jobs[s].append((pc, size, json.loads(lab) if lab else None, V.clean_backend(be) or 'sp5',
                        V.clean_flags(fl) or M.DEFAULT_FLAGS))
    con.close()
    return dict(jobs)


def row_names():
    con = sqlite3.connect('file:%s?mode=ro' % DB, uri=True)
    out = {pc: n for pc, n in con.execute('select pc, ps2_name from fn where pc is not null') if n}
    con.close()
    return out


# ------------------------------------------------------------------------------------------ retail helpers
def follow(va):
    """Where control really goes: through `jmp rel32` / `jmp rel8`, as far as it is a chain of them."""
    for _ in range(8):
        b = M.retail_read(va, 5)
        if not b or len(b) < 5:
            break
        if b[0] == 0xe9:
            va = (va + 5 + struct.unpack_from('<i', b, 1)[0]) & 0xffffffff
        elif b[0] == 0xeb:
            va = (va + 2 + struct.unpack_from('<b', b, 1)[0]) & 0xffffffff
        else:
            break
    return va


def _cs():
    try:
        import capstone
    except ImportError:                          # tools/.venv has it (docs/ai/tooling.md); without it a byte is only CODE
        return None
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    md.detail = True
    return md


def same_block(a, b, limit=60):
    """True when the retail code at a and b runs through the same instructions up to a ret or the same address."""
    md = _cs()
    if not md:
        return False
    for _ in range(limit):
        a, b = follow(a), follow(b)
        if a == b:
            return True
        x, y = (next(md.disasm(M.retail_read(v, 16) or b'', v, 1), None) for v in (a, b))
        if not x or not y or (x.mnemonic, x.op_str) != (y.mnemonic, y.op_str):
            return False
        if x.mnemonic.startswith('ret'):
            return True
        a, b = a + x.size, b + y.size
    return False


# ------------------------------------------------------------------------------------------ one function against retail
def functions(co):
    return [(co['sections'][si - 1], v, M._func_end(co, co['sections'][si - 1], v), n)
            for si, fs in co['funcs_by_sec'].items() for v, n in fs]


def compare(co, fn, pc, size):
    """[(kind, offset, ours, retail)]; bytes are unnamed here ('BYTE'), name_bytes() sorts them out."""
    sec, v, e, _name = fn
    raw = bytes(co['data'][sec['ptrraw'] + v:sec['ptrraw'] + e])
    if len(raw) < size:
        return [('SHORT', len(raw), '%d bytes' % len(raw), '%d bytes' % size)]
    rels = {r - v: (co['symbols'][s], t) for r, s, t in sec['relocs'] if v <= r < e}
    end = max(size, len(raw.rstrip(b'\x90\xcc')))
    if rels:                                      # a table entry may end in 0x90 / 0xcc or be zero before relocation
        end = max(end, max(rels) + 4)
    end = min(end, len(raw))
    og = M.retail_read(pc, end)
    if og is None or len(og) < end:
        return [('NORETAIL', 0, '-', '-')]
    out, masked, tables = [], set(), False
    for o, (s, t) in rels.items():
        masked.update(range(o, o + 4))
        if o + 4 > end:
            continue
        tables |= o >= size
        if not (s['secnum'] == sec['idx'] and v <= s['value'] < e):
            if o >= size:                         # behind the row only a table of the row itself is expected
                out.append(('TAIL', o, s['name'], '%08x' % struct.unpack_from('<I', og, o)[0]))
            continue
        ours = pc + s['value'] - v + struct.unpack_from('<i', raw, o)[0] - (pc + o + 4 if t == REL32 else 0)
        got = struct.unpack_from('<I', og, o)[0]
        if ours & 0xffffffff != got:
            ours, got = (((x + pc + o + 4) if t == REL32 else x) & 0xffffffff for x in (ours, got))
            out.append(('TABLE' if o >= size else 'LABEL', o, '%08x' % ours, '%08x' % got))
    for i in range(end):
        if i not in masked and raw[i] != og[i]:
            out.append(('BYTE' if i < size else 'INDEX' if tables else 'TAIL', i, '%02x' % raw[i], '%02x' % og[i]))
    return sorted(out, key=lambda x: x[1])


def name_bytes(co, fn, pc, size, diffs):
    """Turns single differing bytes into BRANCH / IMM / DISP / CODE findings with whole values."""
    wrong = {o for k, o, _, _ in diffs if k == 'BYTE'}
    out = [d for d in diffs if d[0] != 'BYTE']
    if not wrong:
        return out
    sec, v, _e, _n = fn
    raw, og, md = bytes(co['data'][sec['ptrraw'] + v:sec['ptrraw'] + v + size]), M.retail_read(pc, size), _cs()
    for i in md.disasm(raw, pc) if md else ():
        o = i.address - pc
        hit = {x for x in wrong if o <= x < o + i.size}
        if not hit:
            continue
        j = next(md.disasm(og[o:o + 16], i.address, 1), None)
        enc = lambda q: ((q.disp_offset, q.disp_size), (q.imm_offset, q.imm_size))
        if not j or j.size != i.size or enc(i) != enc(j):
            continue
        for kind, (at, n) in zip(('DISP', 'IMM'), enc(i)):
            part = {x for x in hit if at and o + at <= x < o + at + n}
            if not part:
                continue
            a, b = (int.from_bytes(z[o + at:o + at + n], 'little', signed=True) for z in (raw, og))
            if i.group(7) or i.group(2) or i.mnemonic.startswith(('j', 'call', 'loop')):   # relative: say where it goes
                out.append(('BRANCH', o, '%08x' % (i.address + i.size + a), '%08x' % (i.address + i.size + b)))
            else:
                show = lambda x: '0x%x' % (x & (1 << 8 * n) - 1)
                out.append((kind, o, show(a), show(b)))
            wrong -= part
    for o in sorted(wrong):                       # neighbours are one finding
        near = out and out[-1][0] == 'CODE' and o - last <= 4
        first, last = (first if near else o), o
        n = last - first + 1
        new = ('CODE', first) + tuple(z[first:last + 1].hex() if n <= 4 else '%d bytes, %s..' % (n, z[first:first + 4].hex()) for z in (raw, og))
        out[len(out) - bool(near):] = [new]
    return sorted(out, key=lambda x: x[1])


def operands(co, fn, pc, size, src):
    """What the relocated operands of a byte-equal row say: ([(symbol, retail address, place, is call)], [constant findings], compared)."""
    sec, v, e, name = fn
    refs, bad, data = [], [], 0
    if not name.startswith('_$E'):
        refs.append([name, pc, pc, 2])
    for r, si, t in sec['relocs']:
        o = r - v
        if not 0 <= o <= size - 4:
            continue
        y = co['symbols'][si]
        n = y['name']
        if y['secnum'] == sec['idx'] and v <= y['value'] < e:
            continue                              # inside: compare() did it
        add = struct.unpack_from('<i', co['data'], sec['ptrraw'] + r)[0]
        got = struct.unpack('<I', M.retail_read(pc + o, 4))[0]
        va = (got - add + (pc + o + 4 if t == REL32 else 0)) & 0xffffffff
        q = co['sections'][y['secnum'] - 1] if y['secnum'] > 0 else None
        const = n.startswith(('$SG', '??_C', '__real'))
        if q and q['ptrraw'] and not y['type'] & 0x20 and not n.startswith('??_7') and not q['chars'] & 0x20:
            hi = min([z['value'] for z in co['symbols'] if z['secnum'] == y['secnum'] and z['value'] > y['value']] + [q['rawsize']])
            d = bytearray(co['data'][q['ptrraw'] + y['value']:q['ptrraw'] + hi])
            og = bytearray(M.retail_read(va, len(d)) or b'')
            for rr, _, _ in q['relocs']:          # pointers inside the data are not compared
                k = rr - y['value']
                if 0 <= k < len(d):
                    d[k:k + 4] = og[k:k + 4]
            if not n.startswith('__real'):        # alignment may follow
                d = (bytes(d).rstrip(b'\0') + b'\0')[:len(d)]
            data += 1
            if bytes(d) != bytes(og[:len(d)]):
                k = next((i for i in range(min(len(d), len(og))) if d[i] != og[i]), 0)
                show = lambda z: '%s' % struct.unpack('<f', z)[0] if n.startswith('__real@') and len(z) == 4 else z[k:k + 8].hex() or 'nothing'
                bad.append(['CONST' if const else 'DATA', o, '%s+%x %s' % (n, k, show(bytes(d))), '%08x %s' % (va, show(bytes(og)))])
        if not const and not n.startswith(('$', '_$E')):
            refs.append([n if y['sclass'] == 2 else n + ' in ' + src, va, pc + o, int(t == REL32)])
    return refs, bad, data


def check_object(co, src, rows, known=None):
    """[row result] for the rows (pc, size, label) of one object."""
    out, fs = [], functions(co)
    for pc, size, label in rows:
        res = {'pc': pc, 'size': size, 'src': src, 'label': label, 'bad': [], 'cands': []}
        trust = bool(label) and not label.startswith('_$E')
        pin = [f for f in fs if trust and f[3] == label]
        best, equal = None, []
        for f in pin or [f for f in fs if f[2] - f[1] >= size]:
            d = compare(co, f, pc, size)
            if not d:
                equal.append(f)
            if best is None or len(d) < len(best[1]):
                best = (f, d)
        if best is None or (not pin and len(best[1]) > max(8, size // 4)):
            res['unchecked'] = 'no function of the file fits'
        elif best[1] and best[1][0][0] in ('SHORT', 'NORETAIL'):
            res['unchecked'] = '%s: ours %s, row %s' % (best[1][0][0], best[1][0][2], best[1][0][3])
        elif best[1]:
            res['func'] = best[0][3]
            res['bad'] = [list(x) for x in name_bytes(co, best[0], pc, size, best[1])]
        else:
            for f in equal:
                refs, bad, n = operands(co, f, pc, size, src)
                res['cands'].append([f[3], refs, bad, n])
        out.append(res)
    return out


def work(job):
    src, rows = job
    out, wd = [], os.path.join(M.BUILD_DIR, 'branch_targets_p%d' % os.getpid())
    variants = collections.defaultdict(list)
    for pc, size, label, be, fl in rows:
        variants[be, fl].append((pc, size, label))
    for (be, fl), rs in variants.items():
        try:
            co = M.coff_obj(open(M.compile_obj(os.path.join(ROOT, src), be, fl, [], work_dir=wd), 'rb').read())
        except (SystemExit, Exception) as x:
            miss = re.search(r'missing\s*: (\S+)', str(x))
            why = 'does not compile (%s)%s' % (be, ': %s not found' % miss.group(1) if miss else '')
            out += [{'pc': p, 'size': s, 'src': src, 'label': l, 'bad': [], 'cands': [], 'unchecked': why} for p, s, l in rs]
            continue
        M._coff_cache.clear()
        out += check_object(co, src, rs)
    shutil.rmtree(wd, ignore_errors=True)
    return out


# ------------------------------------------------------------------------------------------ the tree as a whole
def key(f):
    return '%s 0x%08x %s | %s | %s' % (f['kind'], f['at'], f['func'], f['ours'], f['retail'])


def tree(results):
    """(findings, unchecked, numbers) from the row results of all parts."""
    F, un, S = [], [], collections.defaultdict(lambda: collections.defaultdict(list))
    N = collections.Counter(rows=len(results))
    several = []

    def add(kind, r, at, func, ours, retail, note=''):
        F.append(dict(kind=kind, pc='0x%08x' % r['pc'], at=at, src=r['src'], func=func, ours=ours, retail=retail, note=note))

    def take(r, c):
        name, refs, bad, n = c
        N['operands'] += len(refs) - 1
        N['constants'] += n
        for s, va, at, rel in refs:
            S[s][va].append((at, rel, r))
        for k, o, a, b in bad:
            add(k, r, r['pc'] + o, name, a, b)
    for r in results:
        if r.get('unchecked'):
            un.append(r)
            continue
        for k, o, a, b in r['bad']:
            note = ''
            if k in ('BRANCH', 'TABLE', 'LABEL') and same_block(int(a, 16), int(b, 16)):
                note = 'both targets hold the same instructions'
            add(k, r, r['pc'] + o, r['func'], a, b, note)
        if len(r['cands']) == 1:
            take(r, r['cands'][0])
        elif r['cands']:
            several.append(r)
    N['several'] = len(several)
    for r in several:                             # accepted when one candidate agrees with what the other rows say
        bad = []
        for c in r['cands']:
            clash = [[s, va, at, rel] for s, va, at, rel in c[1] if s in S and at != r['pc'] and
                     follow(va) not in {follow(x) for x in S[s]}]
            bad.append((len(clash) + len(c[2]), c, clash))
        n, c, clash = min(bad, key=lambda x: x[0])
        if n:
            for s, va, at, rel in clash:
                add('CALLEE' if rel else 'GLOBAL', r, at, c[0], '%s (%s)' % (s, ', '.join('%08x' % x for x in sorted(S[s]))), '%08x' % va)
            for k, o, a, b in c[2]:
                add(k, r, r['pc'] + o, c[0], a, b)
    main_of = lambda d, own: own[0] if len(own) == 1 else max(d, key=lambda x: len(d[x]))   # the row of that name, else the majority
    for s, d in sorted(S.items()):
        N['symbols'] += 1
        if len(d) < 2 or len({follow(x) for x in d}) < 2:
            N['thunks'] += len(d) > 1
            continue
        own = [va for va, l in d.items() if any(x[1] == 2 for x in l)]
        main = main_of(d, own)
        for va in sorted(d):
            if va == main:
                continue
            if va in own:
                r = d[va][0][2]
                add('NAME', r, va, s, 'also recorded at %08x' % main, '%08x' % va)
            for at, rel, r in [x for x in d[va] if x[1] != 2]:
                add('CALLEE' if rel else 'GLOBAL', r, at, r['cands'][0][0], '%s (%08x at %d place(s), first %08x)' % (s, main, len(d[main]), d[main][0][0]), '%08x' % va)
    return sorted(F, key=lambda f: (f['src'], f['at'])), un, N


def verified():
    try:
        return {e['key']: e for e in json.load(open(VERIFIED, encoding='utf-8'))['entries']}
    except FileNotFoundError:
        return {}


def report(results, a, t0):
    F, un, N = tree(results)
    ok, names = verified(), row_names()
    full = not (a.pc or a.src)
    for f in F:
        f['key'], f['verified'] = key(f), ok.get(key(f), {}).get('why', '')
        if f['kind'] in ('CALLEE', 'NAME'):
            n = names.get(int(f['retail'], 16))
            f['note'] = f['note'] or ('retail: ' + n if n else 'retail: no name in the ledger')
    opened = [f for f in F if not f['verified']]
    stale = sorted(set(ok) - {f['key'] for f in F}) if full else []
    for f in F:
        print('%-7s row %s at %08x %s %s\n        ours %s | retail %s%s%s' % (
            f['kind'], f['pc'], f['at'], f['src'], f['func'], f['ours'], f['retail'], ' | ' + f['note'] if f['note'] else '',
            '\n        VERIFIED: ' + f['verified'] if f['verified'] else ''))
    for r in un:
        print('UNCHECKED row 0x%08x %s %s: %s' % (r['pc'], r['src'], r['label'], r['unchecked']))
    for k in stale:
        print('STALE entry in %s: %s' % (os.path.basename(VERIFIED), k))
    if a.table:
        with open(a.table, 'w', encoding='utf-8', newline='\n') as t:
            t.write('| kind | row | place | file | function | ours | retail | note |\n|---|---|---|---|---|---|---|---|\n')
            for f in F:
                t.write('| ' + ' | '.join(x.replace('|', '/') for x in (f['kind'], f['pc'], '0x%08x' % f['at'], f['src'], '`%s`' % f['func'],
                        f['ours'], f['retail'], f['verified'] and 'verified: ' + f['verified'] or f['note'])) + ' |\n')
    if a.json:
        json.dump({'numbers': N, 'findings': F, 'unchecked': [{k: r[k] for k in ('pc', 'src', 'label', 'unchecked')} for r in un],
                   'stale': stale}, open(a.json, 'w', encoding='utf-8'), indent=1)
    c = collections.Counter(f['kind'] for f in opened)
    print('BRANCH-TARGETS rows %d  operands %d  symbols %d  constants %d  several %d  thunks %d  %.0f s' % (
        N['rows'], N['operands'], N['symbols'], N['constants'], N['several'], N['thunks'], time.time() - t0))
    if not N['rows']:
        print('RESULT: NOTHING COMPARED, no row fits')
        return 2
    print('RESULT: %s, %d verified, %d unchecked, %d stale' % (
        ('%d finding(s): ' % len(opened) + ' '.join('%s %d' % x for x in sorted(c.items()))) if opened else 'CLEAN', len(F) - len(opened), len(un), len(stale)))
    return (1 if opened or stale else 2 if un else 0) if a.strict else 0


# ------------------------------------------------------------------------------------------ selftest
def selftest():
    """Plants one error per kind into a temporary copy of a compiled .obj and asks for exactly that finding."""
    md = _cs()
    if not md:
        raise SystemExit('audit_branch_targets: --selftest needs capstone; run it with tools/.venv/Scripts/python.exe (docs/ai/tooling.md)')
    wd = os.path.join(M.BUILD_DIR, 'branch_targets_self_p%d' % os.getpid())
    os.makedirs(wd, exist_ok=True)
    left, fails, extra = ['BRANCH', 'IMM', 'DISP', 'CODE', 'TABLE', 'INDEX', 'LABEL', 'CALLEE', 'GLOBAL', 'CONST', 'THUNK'], [], None

    def attempt(kind, data, at, new, rows, src, base, want):
        """One planted copy: write it, read it back, run the normal code on it."""
        bad = bytearray(data)
        bad[at:at + len(new)] = new
        p = os.path.join(wd, 'planted.obj')
        open(p, 'wb').write(bad)
        F, un, _ = tree(check_object(M.coff_obj(open(p, 'rb').read()), src, rows) + base)
        M._coff_cache.clear()
        ok = bool(F) and any(f['kind'] == kind and f['at'] == want for f in F) and all(f['at'] == want or kind in ('CONST',) for f in F) and not un
        print('%-6s %s planted at %08x in %s -> %s' % (kind, 'ok  ' if ok else 'FAIL', want, src, '; '.join(
            '%s %08x ours %s retail %s' % (f['kind'], f['at'], f['ours'], f['retail']) for f in F[:3]) or 'nothing found'))
        if not ok:
            fails.append(kind)
        left.remove(kind)
    try:
        for src, rows in sorted(ledger('DONE').items(), key=lambda x: -len(x[1])):
            if left in ([], ['THUNK']):
                break
            rs = [r[:3] for r in rows if (r[3], r[4]) == rows[0][3:]]
            obj = M.compile_obj(os.path.join(ROOT, src), rows[0][3], rows[0][4], [], work_dir=wd)
            data = open(obj, 'rb').read()
            co = M.coff_obj(data)
            clean = check_object(co, src, rs)
            if any(r['bad'] or r.get('unchecked') for r in clean) or tree(clean)[0]:
                continue                          # take a file without findings, so that only the planted error can show
            byname = {f[3]: f for f in functions(co)}
            for pc, size, label in rs:
                f = byname.get(label)
                if not f or label.startswith('_$E') or not left:
                    continue
                sec, v, e, _ = f
                one, others = [(pc, size, label)], [r for r in clean if r['pc'] != pc]
                raw = sec['ptrraw'] + v
                rel = {r - v: (k, s, t) for k, (r, s, t) in enumerate(sec['relocs']) if v <= r < e}
                free = lambda o, n: not any(o - 4 < x < o + n for x in rel)
                for i in md.disasm(data[raw:raw + size], pc):
                    o = i.address - pc
                    if i.mnemonic[0] == 'j' and i.imm_size and free(o + i.imm_offset, i.imm_size):
                        k, at, n = 'BRANCH', i.imm_offset, i.imm_size
                    elif i.mnemonic == 'mov' and i.size >= 7 and i.imm_size == 4 and free(o + i.imm_offset, 4):
                        k, at, n = 'IMM', i.imm_offset, 4
                    elif i.disp_size == 4 and free(o + i.disp_offset, 4):
                        k, at, n = 'DISP', i.disp_offset, 4
                    elif i.mnemonic == 'mov' and i.size == 2 and data[raw + o] == 0x8b and i.modrm >= 0xc0:
                        k, at, n = 'CODE', 1, 1
                    else:
                        continue
                    if k in left:
                        old = data[raw + o + at]
                        attempt(k, data, raw + o + at, bytes([old ^ 1]), one, src, others, i.address + (at if k == 'CODE' else 0))
                for o, (k, s, t) in sorted(rel.items()):
                    y = co['symbols'][s]
                    inside = y['secnum'] == sec['idx'] and v <= y['value'] < e
                    entry = sec['ptrrel'] + 10 * k + 4
                    add = struct.unpack_from('<i', data, raw + o)[0]
                    if inside and o >= size:      # another entry of the same table that goes elsewhere
                        z = next((x for x in rel.values() if x is not rel[o] and co['symbols'][x[1]]['value'] != y['value']), None)
                        if 'TABLE' in left and z:
                            attempt('TABLE', data, entry, struct.pack('<I', z[1]), one, src, others, pc + o)
                        last = max(rel) + 4
                        if 'INDEX' in left and last < len(data[raw:raw + e - v].rstrip(b'\x90\xcc')):
                            attempt('INDEX', data, raw + last, bytes([data[raw + last] ^ 1]), one, src, others, pc + last)
                    elif inside and 'LABEL' in left:
                        attempt('LABEL', data, raw + o, struct.pack('<i', add + 4), one, src, others, pc + o)
                    elif not inside and o + 4 <= size:
                        const = y['name'].startswith('__real') and y['secnum'] > 0
                        if const and 'CONST' in left:
                            q = co['sections'][y['secnum'] - 1]
                            at = q['ptrraw'] + y['value']
                            attempt('CONST', data, at, bytes([data[at] ^ 1]), one, src, others, pc + o)
                        elif y['sclass'] == 2 and not const:   # another symbol whose address the other rows of the file know
                            seen = {s2: va for r in others if len(r['cands']) == 1 for s2, va, at, rl in r['cands'][0][1] if rl == (t == REL32) or rl == 2 and t == REL32}
                            kind = 'CALLEE' if t == REL32 else 'GLOBAL'
                            if kind not in left or y['name'].startswith('??_7'):
                                continue
                            uses = collections.Counter(q[0] for r in others if len(r['cands']) == 1 for q in r['cands'][0][1])
                            z = next((x for x in co['symbols'] if x['name'] in seen and x['name'] != y['name'] and x['sclass'] == 2 and x['naux'] == 0
                                      and x['type'] == y['type'] and x['secnum'] == y['secnum'] == 0 and uses[x['name']] > 1 and seen[x['name']] != struct.unpack('<I', M.retail_read(pc + o, 4))[0] - add + (pc + o + 4 if t == REL32 else 0)), None)
                            if z:
                                attempt(kind, data, entry, struct.pack('<I', z['idx']), one, src, others, pc + o)
        # two addresses of one symbol are no finding when the second is a jump to the first
        jmp = None
        base, _n, text = M.retail_section('.text')
        for m in re.finditer(rb'\xe9', text):
            t = base + m.start()
            if t % 16 == 0 and follow(t) != t and base <= follow(t) < base + len(text):
                jmp = t
                break
        if jmp:
            row = lambda pc, va: {'pc': pc, 'size': 5, 'src': 'x', 'label': 'x', 'bad': [], 'cands': [['x', [['x%x' % pc, pc, pc, 2], ['f', va, pc + 1, 1]], [], 0]]}
            good, bad = tree([row(1, jmp), row(2, follow(jmp))])[0], tree([row(1, jmp), row(2, follow(jmp) + 1)])[0]
            ok = not good and len(bad) == 1
            print('THUNK  %s %08x and its target %08x count as one address' % ('ok  ' if ok else 'FAIL', jmp, follow(jmp)))
            left.remove('THUNK')
            if not ok:
                fails.append('THUNK')
    finally:
        shutil.rmtree(wd, ignore_errors=True)
    row0 = {'pc': 0x401000, 'size': 5, 'src': 'x', 'label': 'f', 'bad': [], 'cands': [['f', [['f', 0x401000, 0x401000, 2]], [], 0]]}
    two = tree([row0, dict(row0, pc=0x402000, cands=[['f', [['f', 0x402000, 0x402000, 2]], [], 0]])])[0]
    if [f['kind'] for f in two] != ['NAME']:
        fails.append('NAME')
    print('NAME   %s two rows with one symbol' % ('FAIL' if 'NAME' in fails else 'ok  '))
    if left:
        print('NOT PLANTED (no suitable row found): ' + ' '.join(left))
    print('SELFTEST ' + ('FAIL ' + ' '.join(fails + left) if fails or left else 'PASS'))
    return 1 if fails or left else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--src'); ap.add_argument('--pc'); ap.add_argument('--state', default='DONE')
    ap.add_argument('-j', type=int, default=2); ap.add_argument('--shard'); ap.add_argument('--merge', type=int)
    ap.add_argument('--json'); ap.add_argument('--table'); ap.add_argument('--strict', action='store_true')
    ap.add_argument('--selftest', action='store_true')
    a = ap.parse_args()
    t0 = time.time()
    if a.selftest:
        return selftest()
    part = lambda i, n: os.path.join(BASELINE, 'branch_targets_shard%d_of_%d.json' % (i, n))
    if a.merge:
        results = []
        for i in range(a.merge):
            try:
                results += json.load(open(part(i, a.merge), encoding='utf-8'))
            except OSError as x:
                print('audit_branch_targets: part %d is missing (%s)' % (i, x), file=sys.stderr)
                return 2
        return report(results, a, t0)
    jobs = ledger(a.state, a.src, {int(x, 16) for x in a.pc.split(',')} if a.pc else None)
    order = sorted(jobs.items(), key=lambda x: (-len(x[1]), x[0]))
    if a.shard:
        i, n = map(int, a.shard.split('/'))
        if not 0 <= i < n:
            ap.error('--shard i/n with 0 <= i < n')
        order = order[i::n]
        if os.path.exists(part(i, n)):
            os.remove(part(i, n))                 # a crash must not leave the facts of an older run
    for be in {r[3] for _, rs in order for r in rs}:
        M.toolchain_bin(be)                       # staged once, before the workers start
    if a.j > 1 and len(order) > 1:
        with ProcessPoolExecutor(a.j) as p:
            results = [r for out in p.map(work, order) for r in out]
    else:
        results = [r for job in order for r in work(job)]
    if a.shard:
        os.makedirs(BASELINE, exist_ok=True)
        json.dump(results, open(part(i, n) + '.tmp', 'w', encoding='utf-8'))
        os.replace(part(i, n) + '.tmp', part(i, n))
        print('SHARD %s: %d rows, %d files, %.0f s -> %s' % (a.shard, len(results), len(order), time.time() - t0, os.path.relpath(part(i, n), ROOT)))
        return 0
    return report(results, a, t0)


if __name__ == '__main__':
    sys.exit(main())
