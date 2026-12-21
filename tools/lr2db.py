#!/usr/bin/env python3
"""lr2db.py - admin side of the LR2 SQLite index (docs/evidence/_db/lr2.sqlite).

  init                 create/upgrade schema (tools/lr2_schema.sql)
  import-map           (re)load PS2 symbols from docs/reference/LR2.MAP -> ps2_symbol, compiland
  import-status        (re)load docs/evidence/_audit/status.json -> meta, fn, fn_field, legacy siblings
  export-status [-o P] regenerate status.json from the DB (byte-identical format: indent=1, CRLF)
  check-roundtrip      import-status into a temp DB, export, compare bytes with the live file
  sync                 bridge for the ~130 legacy tools that still read/write status.json:
                       file changed since last sync -> import; DB changed -> export; both -> refuse
  dump / load          committed text form: docs/evidence/_db/dump/<table>.jsonl (sorted, 1 row/line)
  rebuild              init + import-map + import-status (+ derived tables)
  import-audit FILE    record audit_bytematch.py output verdicts into match
  derive-calls         direct call graphs from the binaries (PS2 jal scan + PC dumpbin calls)
  seed-tools           (re)inventory tools/*.py into the tool table
  import-ghidra D S    load LR2ExportIndex.java output dir D for side S (pc|ps2)

The DB is the source of truth. status.json is kept as a generated, compatible view until every
legacy reader is ported (track that in the `tool` table).
"""
import argparse, hashlib, json, os, re, sqlite3, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DB_DIR = os.path.join(ROOT, 'docs', 'evidence', '_db')
DB_PATH = os.path.join(DB_DIR, 'lr2.sqlite')
DUMP_DIR = os.path.join(DB_DIR, 'dump')
STATUS = os.path.join(ROOT, 'docs', 'evidence', '_audit', 'status.json')
MAP = os.path.join(ROOT, 'docs', 'reference', 'LR2.MAP')
SCHEMA = os.path.join(ROOT, 'tools', 'lr2_schema.sql')

# fields promoted to fn columns (the rest go to fn_field verbatim)
HOT = ('state', 'ps2_name', 'owner', 'src', 'backend', 'flags', 'golden')
# numeric fields: canonical int in fn column, verbatim string kept in fn_field
NUM = {'pc_addr': 'pc', 'ps2_addr': 'ps2', 'pc_size': 'size'}

# tables in dump order with their ORDER BY
TABLES = [('db_info', 'key'), ('meta', 'ord'), ('ps2_symbol', 'id'), ('ps2_ref', 'id'), ('compiland', 'cpp'),
          ('pc_func', 'addr'), ('pc_global', 'addr'), ('call_edge', 'side,caller,callee,site'),
          ('xref_str', 'side,func,str_addr'), ('fn', 'ord'), ('fn_field', 'key,field'),
          ('sibling', 'id'), ('match', 'pc,ts'), ('claim', 'target'), ('tool', 'name')]


def parse_int(v):
    """'0x57c' / '0050c410' / 0x... / int -> int, else None."""
    if v is None or isinstance(v, bool):
        return None
    if isinstance(v, int):
        return v
    s = str(v).strip()
    m = re.fullmatch(r'(?:0x)?([0-9A-Fa-f]{1,8})', s)
    return int(m.group(1), 16) if m else None


def connect(path=DB_PATH):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    con = sqlite3.connect(path)
    con.execute('PRAGMA foreign_keys=ON')
    con.execute('PRAGMA journal_mode=WAL')
    return con


def init(con):
    with open(SCHEMA, encoding='utf-8') as f:
        con.executescript(f.read())
    con.execute("INSERT OR REPLACE INTO db_info VALUES('schema_version','1')")
    con.commit()


def sha(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for b in iter(lambda: f.read(1 << 20), b''):
            h.update(b)
    return h.hexdigest()


def info_get(con, k):
    r = con.execute('SELECT value FROM db_info WHERE key=?', (k,)).fetchone()
    return r[0] if r else None


def info_set(con, k, v):
    con.execute('INSERT OR REPLACE INTO db_info VALUES(?,?)', (k, None if v is None else str(v)))


# ------------------------------------------------------------------------------- LR2.MAP
SYM_RE = re.compile(r'^\s+([0-9A-Fa-f]{8}) ([0-9A-Fa-f]{8}) (\.\S+)\s+(.*?)\t\((.+)\)\s*$')


def classify(section, name):
    if section == '.vtables' or name.startswith('__vt__') or name.startswith('vtable'):
        return 'vtable'
    if name.startswith('__RTTI__') or name.startswith('__ti__') or name.startswith('typeinfo'):
        return 'rtti'
    if name.startswith('@'):
        return 'literal'
    if name.startswith('.'):
        return 'label'
    if section in ('.text', '.vutext'):
        return 'func'
    return 'data'


def class_of(name):
    base = name.split('(', 1)[0]
    depth, cut = 0, -1
    for i in range(len(base) - 1):  # last '::' at template depth 0
        c = base[i]
        if c == '<':
            depth += 1
        elif c == '>':
            depth -= 1
        elif c == ':' and base[i + 1] == ':' and depth == 0:
            cut = i
    return base[:cut] if cut > 0 else None


def import_map(con):
    rows, region = [], False
    with open(MAP, encoding='latin-1') as f:
        for ln, line in enumerate(f, 1):
            if line.startswith('# .main') or line.startswith('# .indata'):
                region = True
                continue
            if line.startswith('# Memory map'):
                region = False
            if not region:
                continue
            m = SYM_RE.match(line.rstrip('\r\n'))
            if not m:
                continue
            addr, size, sec, name, owner = int(m[1], 16), int(m[2], 16), m[3], m[4].strip(), m[5]
            rows.append((addr, size, sec, classify(sec, name), name, owner, class_of(name), ln))
    refs = []
    tree_re = re.compile(r'^\s+\d+\] (\S+) \((\w+),(\w+)\) found in (.+?)\s*$')
    unref_re = re.compile(r'^\t(\S+)\t\((.+?)\s*\)\s*$')
    with open(MAP, encoding='latin-1') as f:
        for ln, line in enumerate(f, 1):
            if ln >= 13486:
                break
            line = line.rstrip('\r\n')
            m = tree_re.match(line) if ln < 8862 else unref_re.match(line)
            if m and ln < 8862:
                refs.append((m[1], m[2], m[3], m[4], 0, ln))
            elif m:
                refs.append((m[1], None, None, m[2], 1, ln))
    con.execute('DELETE FROM ps2_ref')
    con.executemany('INSERT INTO ps2_ref(mangled,kind,scope,owner,unref,map_line) VALUES(?,?,?,?,?,?)', refs)
    con.execute('DELETE FROM ps2_symbol')
    con.executemany('INSERT INTO ps2_symbol(addr,size,section,kind,name,owner,class,map_line)'
                    ' VALUES(?,?,?,?,?,?,?,?)', rows)
    # compiland PS2 envelope (keep any PC-side columns already measured)
    con.execute("""
      INSERT INTO compiland(cpp, ps2_lo, ps2_hi, ps2_nfunc, ps2_ndata)
      SELECT owner,
             MIN(CASE WHEN section='.text' THEN addr END),
             MAX(CASE WHEN section='.text' THEN addr+size END),
             SUM(kind='func'), SUM(kind IN ('data','vtable','rtti'))
      FROM ps2_symbol GROUP BY owner
      ON CONFLICT(cpp) DO UPDATE SET ps2_lo=excluded.ps2_lo, ps2_hi=excluded.ps2_hi,
             ps2_nfunc=excluded.ps2_nfunc, ps2_ndata=excluded.ps2_ndata""")
    # obvious PS2-platform compilands: no PC sibling expected (agents can override via lr2 cpp-status)
    con.execute(r"""UPDATE compiland SET status='platform', note=COALESCE(note,'auto: PS2-only by name')
      WHERE status IS NULL AND (cpp LIKE 'PS2 %' OR cpp LIKE 'VU%' OR cpp LIKE '%.dsm' OR cpp LIKE '%.s'
            OR cpp LIKE '%.A %' OR cpp LIKE 'LIB%' OR cpp LIKE '%.o' OR cpp LIKE '%.o/%')""")
    info_set(con, 'map_sha', sha(MAP))
    con.commit()
    return len(rows)


# ------------------------------------------------------------------------------- status.json
OWNER_CPP = re.compile(r'\(([^()]+\.(?:cpp|c|s|dsm))\)\s*$')


def owner_cpp(owner):
    if not owner:
        return None
    m = OWNER_CPP.search(owner)
    if m:
        return m.group(1)
    return owner if re.search(r'\.(cpp|c|s)$', owner) else None


def import_status(con, path=STATUS):
    with open(path, encoding='utf-8', newline='') as f:
        j = json.load(f)
    con.execute('DELETE FROM fn_field')
    con.execute('DELETE FROM fn')
    con.execute('DELETE FROM meta')
    for i, (k, v) in enumerate(j.items()):
        if k == 'functions':
            con.execute('INSERT INTO meta VALUES(?,?,?)', (k, i, '"__FUNCTIONS__"'))
            continue
        con.execute('INSERT INTO meta VALUES(?,?,?)', (k, i, json.dumps(v, ensure_ascii=False)))
    fn_rows, fld_rows = [], []
    for ord_, (key, row) in enumerate(j['functions'].items()):
        pc = parse_int(row.get('pc_addr', key))
        if pc is None:
            pc = parse_int(key)
        hot = [row.get(h) if isinstance(row.get(h), (str, type(None))) else None for h in HOT]
        fn_rows.append((key, ord_, pc, parse_int(row.get('ps2_addr')), parse_int(row.get('pc_size')),
                        *hot, json.dumps(list(row.keys()), ensure_ascii=False)))
        for fk, fv in row.items():
            if fk in HOT and isinstance(fv, (str, type(None))):
                continue  # column holds it (None vs missing distinguished by field_order)
            fld_rows.append((key, fk, json.dumps(fv, ensure_ascii=False)))
    con.executemany('INSERT INTO fn(key,ord,pc,ps2,size,' + ','.join(HOT) + ',field_order)'
                    ' VALUES(' + ','.join('?' * (6 + len(HOT))) + ')', fn_rows)
    con.executemany('INSERT INTO fn_field VALUES(?,?,?)', fld_rows)
    n_sib = derive_legacy_siblings(con)
    info_set(con, 'status_sha', sha(path))
    info_set(con, 'db_dirty', 0)
    con.commit()
    return len(fn_rows), len(fld_rows), n_sib


def mw_mangled_prefix(nm):
    """CodeWarrior (PS2) mangled-name PREFIX for a demangled ledger name, up to the argument list:
    `cFoo::Bar(` -> `Bar__4cFoo`, `A::B::f(` -> `f__Q21A1B`, ctor/dtor -> `__ct__`/`__dt__`, free `f(` -> `f__F`.
    None when the text does not start like a C++ declaration."""
    m = re.match(r"\s*(?:[\w:<>~ *&]+?\s)?((?:\w+::)*)(~?\w+)\s*\(", nm or '')
    if not m:
        return None
    parts = [p for p in m.group(1).split('::') if p]
    fn = m.group(2)
    if fn.startswith('~'):
        fn = '__dt'
    elif parts and fn == parts[-1]:
        fn = '__ct'
    if not parts:
        return fn + '__F'
    if len(parts) == 1:
        return f'{fn}__{len(parts[0])}{parts[0]}'
    return f'{fn}__Q{len(parts)}' + ''.join(f'{len(p)}{p}' for p in parts)


def derive_legacy_siblings(con):
    """Every ledger row with a parsable ps2_addr becomes a 'legacy' sibling (prior-run attestation).
    New siblings enter as 'candidate' and need an independent verifier to become 'confirmed'."""
    con.execute("DELETE FROM sibling WHERE method='legacy'")
    rows = con.execute("SELECT pc, ps2, ps2_name, owner, state FROM fn WHERE ps2 IS NOT NULL").fetchall()
    ins = [('func', pc, ps2, nm, owner_cpp(ow), 'legacy', 'legacy', f'ledger state={st}', 'status.json')
           for pc, ps2, nm, ow, st in rows]
    # rows that carry a ps2_name but no ps2_addr: resolve by EXACT name when it is unique in the MAP
    # (and, if the row names a compiland, the symbol's owner agrees). Ambiguous names are skipped.
    uniq = {}
    norm = lambda s: re.sub(r'\s+', '', s or '')   # 'a, b' == 'a,b'; nothing else is normalized
    for nm, addr, ow in con.execute("SELECT name, addr, owner FROM ps2_symbol WHERE kind='func'"):
        uniq.setdefault(norm(nm), []).append((addr, ow))
    rows = con.execute("SELECT pc, ps2_name, owner, state FROM fn WHERE ps2 IS NULL AND ps2_name IS NOT NULL"
                       " AND ps2_name NOT LIKE '(%'").fetchall()
    refs = {}
    for (m,) in con.execute("SELECT mangled FROM ps2_ref"):
        refs.setdefault(m.split('__', 1)[0] if not m.startswith('__') else m[:4], []).append(m)
    for pc, nm, ow, st in rows:
        hits = uniq.get(norm(nm), [])
        cpp = owner_cpp(ow)
        if len(hits) == 1 and (cpp is None or cpp == hits[0][1]):
            ins.append(('func', pc, hits[0][0], nm, hits[0][1], 'legacy', 'legacy',
                        f'ledger state={st}; ps2 addr by unique MAP name', 'status.json'))
        elif not hits and nm:
            # name-only sibling: the PS2 symbol was dead-stripped / inlined (no address) but its MANGLED name is
            # still in the MAP reference tree. 03.12.2026: ONLY when that is attested -- the ledger name column
            # also carries free-text descriptions of PC-only / vendored / toolchain code (565 of 755 old
            # name-only rows), and those are not PS2 siblings of anything.
            p = mw_mangled_prefix(nm)
            key = p and (p[:4] if p.startswith('__') else p.split('__', 1)[0])
            if p and any(r.startswith(p) for r in refs.get(key, ())):
                ins.append(('func', pc, None, nm, cpp, 'legacy', 'legacy',
                            f'ledger state={st}; NO PS2 address; MAP ref {p}*', 'status.json'))
    con.executemany('INSERT OR IGNORE INTO sibling(kind,pc,ps2,ps2_name,owner,method,confidence,'
                    'evidence,found_by) VALUES(?,?,?,?,?,?,?,?,?)', ins)
    return con.execute("SELECT COUNT(*) FROM sibling WHERE method='legacy'").fetchone()[0]


def build_status(con):
    out = {}
    for k, js in con.execute('SELECT key, json FROM meta ORDER BY ord'):
        out[k] = '__FUNCTIONS__' if js == '"__FUNCTIONS__"' else json.loads(js)
    fields = {}
    for key, fk, js in con.execute('SELECT key, field, json FROM fn_field'):
        fields.setdefault(key, {})[fk] = json.loads(js)
    funcs = {}
    cols = ','.join(HOT)
    for r in con.execute(f'SELECT key, field_order, {cols} FROM fn ORDER BY ord'):
        key, order, hot = r[0], json.loads(r[1]), dict(zip(HOT, r[2:]))
        fd = fields.get(key, {})
        funcs[key] = {fk: (fd[fk] if fk in fd else hot[fk]) for fk in order}
    out['functions'] = funcs
    return out


def serialize_status(obj):
    return json.dumps(obj, indent=1, ensure_ascii=False).replace('\n', '\r\n')


def export_status(con, path=STATUS):
    data = serialize_status(build_status(con)).encode('utf-8')
    tmp = path + '.tmp'
    with open(tmp, 'wb') as f:
        f.write(data)
    os.replace(tmp, path)
    info_set(con, 'status_sha', sha(path))
    info_set(con, 'db_dirty', 0)
    con.commit()


def check_roundtrip():
    with tempfile.TemporaryDirectory() as td:
        con = connect(os.path.join(td, 'rt.sqlite'))
        init(con)
        import_status(con)
        got = serialize_status(build_status(con)).encode('utf-8')
        con.close()
    with open(STATUS, 'rb') as f:
        want = f.read()
    if got == want:
        print(f'ROUNDTRIP OK ({len(want)} bytes)')
        return 0
    i = next((i for i, (a, b) in enumerate(zip(got, want)) if a != b), min(len(got), len(want)))
    print(f'ROUNDTRIP FAIL at byte {i}: got {len(got)} want {len(want)}')
    print(' got :', got[max(0, i - 80):i + 80].decode('utf-8', 'replace'))
    print(' want:', want[max(0, i - 80):i + 80].decode('utf-8', 'replace'))
    return 1


def sync(con):
    file_changed = info_get(con, 'status_sha') != sha(STATUS)
    db_dirty = info_get(con, 'db_dirty') == '1'
    if file_changed and db_dirty:
        print('SYNC CONFLICT: status.json AND the DB both changed since the last sync. '
              'Resolve by hand (export to a side file with export-status -o and diff).')
        return 2
    if file_changed:
        n = import_status(con)
        print(f'sync: status.json -> DB ({n[0]} rows, {n[2]} legacy siblings)')
    elif db_dirty:
        # 03.12.2026: ledger edits made IN the DB (lr2 ledger-set, rematch promotions) must refresh the legacy
        # sibling mirror too -- before, it was only re-derived on a status.json -> DB import.
        n_sib = derive_legacy_siblings(con)
        export_status(con)
        print(f'sync: DB -> status.json ({n_sib} legacy siblings)')
    else:
        print('sync: up to date')
    derive_spans(con)   # spans follow the current sibling set (cheap; no db_dirty change)
    try:  # docs/ai/STATE.md is generated from the DB; keep it fresh on every sync
        sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
        import state_doc
        con.commit()
        print('state:', os.path.relpath(state_doc.write(), ROOT).replace(os.sep, '/'))
    except Exception as e:
        print(f'state: STATE.md not regenerated ({e})')
    return 0


# ------------------------------------------------------------------------------- Ghidra export
def import_ghidra(con, d, side):
    """Load tools/ghidra_scripts/LR2ExportIndex.java output. side=pc fills pc_func/pc_global;
    both sides fill call_edge/xref_str (side column)."""
    def rows(name):
        p = os.path.join(d, f'{side}_{name}.jsonl')
        with open(p, encoding='utf-8') as f:
            for line in f:
                if line.strip():
                    yield json.loads(line)
    n = {}
    if side == 'pc':
        con.execute('DELETE FROM pc_func')
        con.executemany('INSERT OR REPLACE INTO pc_func(addr,size,name,extent_src,is_thunk) VALUES(?,?,?,?,?)',
                        ((r['a'], r['s'], r['n'], 'ghidra', r['t']) for r in rows('func')))
        con.execute('DELETE FROM pc_global')
        con.executemany('INSERT OR REPLACE INTO pc_global(addr,size,section,type,name) VALUES(?,?,?,?,?)',
                        ((r['a'], r['s'], r['b'], r['ty'], r['n']) for r in rows('data')))
        n['pc_func'] = con.execute('SELECT COUNT(*) FROM pc_func').fetchone()[0]
        n['pc_global'] = con.execute('SELECT COUNT(*) FROM pc_global').fetchone()[0]
    con.execute('DELETE FROM call_edge WHERE side=?', (side,))
    con.executemany('INSERT OR IGNORE INTO call_edge VALUES(?,?,?,?)',
                    ((side, r['f'], r['t'], r['at']) for r in rows('call')))
    con.execute('DELETE FROM xref_str WHERE side=?', (side,))
    con.executemany('INSERT OR IGNORE INTO xref_str VALUES(?,?,?,?)',
                    ((side, r['f'], r['sa'], r['x']) for r in rows('str')))
    n['call_edge'] = con.execute('SELECT COUNT(*) FROM call_edge WHERE side=?', (side,)).fetchone()[0]
    n['xref_str'] = con.execute('SELECT COUNT(*) FROM xref_str WHERE side=?', (side,)).fetchone()[0]
    info_set(con, f'ghidra_{side}_import', n)
    con.commit()
    if side == 'pc':
        n.update(derive_pc(con))
    return n


def derive_pc(con):
    """pc_func = Ghidra functions UNION ledger addresses (Ghidra misses ~3000 e8-scan/CRT bodies);
    compiland PC span = min/max PC of its legacy/confirmed siblings (bound_src='rows', a LOWER bound
    of the true extent - the real compiland may extend further, see 2*PI-marker notes)."""
    con.execute("DELETE FROM pc_func WHERE extent_src='ledger'")
    con.execute("INSERT OR IGNORE INTO pc_func(addr,size,name,extent_src,is_thunk) "
                "SELECT pc, size, ps2_name, 'ledger', 0 FROM fn WHERE pc IS NOT NULL")
    return derive_spans(con)


def derive_spans(con):
    """Compiland PC span (bound_src 'rows*') from the CURRENT legacy/confirmed siblings. 21.12.2026: also run on
    every sync -- before, only `import-ghidra pc` refreshed it, so newly confirmed pairs never widened a span and
    sibling cards kept refusing in-file pairs as 'pc outside the compiland span'."""
    # densest cluster of sibling PCs (gap < 0x2000): header-inline outliers (Vector::Vector, accessors
    # emitted in another .obj on PC) would otherwise blow the span up to the whole image.
    GAP = 0x2000
    per = {}
    for ow, pc, sz in con.execute("SELECT s.owner, s.pc, COALESCE(f.size,0) FROM sibling s LEFT JOIN pc_func f "
                                  "ON f.addr=s.pc WHERE s.kind='func' AND s.confidence IN ('legacy','confirmed') "
                                  "AND s.owner IS NOT NULL"):
        per.setdefault(ow, []).append((pc, pc + sz))
    upd = []
    for ow, iv in per.items():
        iv.sort()
        best, cur = None, [iv[0]]
        for x in iv[1:]:
            if x[0] - max(e for _, e in cur) < GAP:
                cur.append(x)
            else:
                best = cur if best is None or len(cur) > len(best) else best
                cur = [x]
        best = cur if best is None or len(cur) > len(best) else best
        upd.append((best[0][0], max(e for _, e in best), f'rows-cluster {len(best)}/{len(iv)}', ow))
    con.executemany("UPDATE compiland SET pc_lo=?, pc_hi=?, pc_bound_src=? WHERE cpp=? "
                    "AND (pc_bound_src IS NULL OR pc_bound_src LIKE 'rows%')", upd)
    con.commit()
    return {'pc_func_union': con.execute('SELECT COUNT(*) FROM pc_func').fetchone()[0],
            'compiland_with_pc_span': con.execute('SELECT COUNT(*) FROM compiland WHERE pc_lo IS NOT NULL').fetchone()[0]}


# ------------------------------------------------------------------------------- binary-derived call graphs
PS2_ELF = os.path.join(ROOT, 'docs', 'reference', 'LR2', 'SLES_504.43')


def _owner_index(intervals):
    import bisect
    intervals.sort()
    starts = [s for s, _, _ in intervals]

    def owner(a):
        k = bisect.bisect_right(starts, a) - 1
        while k >= 0 and k > len(starts) - 1:
            k -= 1
        if k >= 0 and intervals[k][0] <= a < intervals[k][1]:
            return intervals[k][2]
        return None
    return owner


def derive_calls(con):
    """Deterministic DIRECT call graphs straight from the binaries (no Ghidra analysis gaps):
    ps2: every MIPS `jal` (opcode 3) in the ELF's PT_LOAD text, caller = LR2.MAP .text symbol extent.
    pc : every `call <abs>` in match_function_2's cached dumpbin linear disassembly, caller = pc_func
         extent (Ghidra UNION ledger). Sites are kept. Replaces the Ghidra-derived edges."""
    import struct, sys as _s
    out = {}
    # ---- PS2
    data = open(PS2_ELF, 'rb').read()
    e_phoff, = struct.unpack_from('<I', data, 0x1c)
    e_phentsize, e_phnum = struct.unpack_from('<HH', data, 0x2a)
    fsyms = [(a, a + max(s, 4), a) for a, s in con.execute(
        "SELECT addr,size FROM ps2_symbol WHERE section='.text' AND kind='func' AND size>0")]
    owner = _owner_index(fsyms)
    starts = {a for a, _, _ in fsyms}
    edges = set()
    for i in range(e_phnum):
        p_type, p_off, p_vaddr, _, p_filesz, _, p_flags, _ = struct.unpack_from('<8I', data, e_phoff + i * e_phentsize)
        if p_type != 1 or not (p_flags & 1):   # PT_LOAD + executable
            continue
        for off in range(0, p_filesz - 3, 4):
            w, = struct.unpack_from('<I', data, p_off + off)
            if w >> 26 != 3:
                continue
            site = p_vaddr + off
            tgt = ((w & 0x3ffffff) << 2) | (site & 0xf0000000)
            if tgt not in starts:
                continue
            c = owner(site)
            if c is not None:
                edges.add(('ps2', c, tgt, site))
    con.execute("DELETE FROM call_edge WHERE side='ps2'")
    con.executemany('INSERT OR IGNORE INTO call_edge VALUES(?,?,?,?)', edges)
    out['ps2_edges'] = len(edges)
    # ---- PC
    _s.path.insert(0, os.path.join(ROOT, 'tools'))
    import match_function_2 as M
    fn_iv = [(a, a + max(s or 1, 1), a) for a, s in con.execute('SELECT addr,size FROM pc_func')]
    owner = _owner_index(fn_iv)
    starts = {a for a, _, _ in fn_iv}
    call_re = re.compile(r'^\s*([0-9A-F]{8}): (?:[0-9A-F]{2} )+\s*call\s+([0-9A-F]{8})\s*$')
    edges = set()
    for ln in M.og_disasm_cached():
        m = call_re.match(ln)
        if not m:
            continue
        site, tgt = int(m[1], 16), int(m[2], 16)
        if tgt in starts:
            c = owner(site)
            if c is not None:
                edges.add(('pc', c, tgt, site))
    con.execute("DELETE FROM call_edge WHERE side='pc'")
    con.executemany('INSERT OR IGNORE INTO call_edge VALUES(?,?,?,?)', edges)
    out['pc_edges'] = len(edges)
    info_set(con, 'calls_derived', out)
    con.commit()
    return out


# ------------------------------------------------------------------------------- audit + tools
AUDIT_RE = re.compile(r'^\s{1,4}([A-Z][A-Z-]+)\s+(\S+\.match)\b\s*(.*)$')


def import_audit(con, path):
    """Record audit_bytematch.py verdict lines into `match` (golden basename -> fn.golden -> pc)."""
    by_name = {}
    for pc, g in con.execute("SELECT pc, golden FROM fn WHERE golden IS NOT NULL AND golden!=''"):
        by_name.setdefault(os.path.basename(g.replace('\\', '/')), set()).add(pc)
    ok = amb = miss = 0
    rows = []
    ts = dt_now()
    with open(path, encoding='utf-8', errors='replace') as f:
        for line in f:
            m = AUDIT_RE.match(line.rstrip())
            if not m:
                continue
            verdict, name, rest = m[1], m[2], m[3]
            if verdict == 'EXEMPT':
                verdict = 'EXEMPT-' + (rest.split()[0] if rest else '?')
            pcs = by_name.get(name, set())
            if len(pcs) == 1:
                rows.append((next(iter(pcs)), verdict, 'audit_bytematch', ts)); ok += 1
            elif pcs:
                amb += 1
            else:
                miss += 1
    con.executemany('INSERT OR REPLACE INTO match(pc,verdict,tool,ts) VALUES(?,?,?,?)', rows)
    con.commit()
    return {'recorded': ok, 'ambiguous_golden_name': amb, 'golden_not_in_ledger': miss}


def dt_now():
    import datetime
    return datetime.datetime.now().strftime('%Y-%m-%dT%H:%M:%S')


CORE_TOOLS = {'lr2.py': 'query/write CLI over the index', 'lr2db.py': 'index admin (import/export/sync/dump)',
              'match_function_2.py': 'per-function OG-vs-ours diff harness (preferred)',
              'match_function.py': 'per-function diff harness (legacy CLI-compatible)',
              'audit_bytematch.py': 'byte-accuracy GATE over all goldens',
              'verify_tu.py': 'per-TU golden verification', 'check_dup_addr.py': 'one-address-one-src guard'}


def seed_tools(con):
    tdir = os.path.join(ROOT, 'tools')
    n = 0
    for fn_ in sorted(os.listdir(tdir)):
        if not fn_.endswith('.py'):
            continue
        try:
            txt = open(os.path.join(tdir, fn_), encoding='utf-8', errors='replace').read()
        except OSError:
            continue
        m = re.search(r'^\s*(?:#![^\n]*\n)?\s*(?:from __future__[^\n]*\n\s*)?(?:"""|\'\'\')\s*(.+?)$', txt, re.M | re.S)
        purpose = (m.group(1).strip().splitlines()[0] if m else '')[:200]
        reads = 'status.json' in txt or 'STATUS' in txt
        writes = bool(re.search(r'(json\.dump|write_text|safe_write|\.write\().{0,200}(status|STATUS)', txt, re.S)) \
            or bool(re.search(r'(status|STATUS)[^\n]{0,80}open\([^)]*["\']w', txt))
        status = 'core' if fn_ in CORE_TOOLS else 'suspect'
        note = ('reads status.json' if reads else '') + ('; WRITES status.json -> run lr2db sync after' if writes else '')
        con.execute('INSERT INTO tool(name,purpose,status,note) VALUES(?,?,?,?) ON CONFLICT(name) DO UPDATE SET '
                    'purpose=excluded.purpose, note=excluded.note', (fn_, CORE_TOOLS.get(fn_, purpose), status, note))
        n += 1
    con.commit()
    return n


# ------------------------------------------------------------------------------- dump/load
def dump(con):
    os.makedirs(DUMP_DIR, exist_ok=True)
    for t, order in TABLES:
        cur = con.execute(f'SELECT * FROM {t} ORDER BY {order}')
        cols = [d[0] for d in cur.description]
        with open(os.path.join(DUMP_DIR, t + '.jsonl'), 'w', encoding='utf-8', newline='\n') as f:
            f.write(json.dumps(cols) + '\n')
            for r in cur:
                f.write(json.dumps(r, ensure_ascii=False) + '\n')
    print(f'dumped {len(TABLES)} tables -> {os.path.relpath(DUMP_DIR, ROOT)}')


def load(path=DB_PATH):
    if os.path.exists(path):
        raise SystemExit(f'refusing to overwrite {path}; move it away first')
    con = connect(path)
    init(con)
    for t, _ in TABLES:
        p = os.path.join(DUMP_DIR, t + '.jsonl')
        if not os.path.exists(p):
            continue
        with open(p, encoding='utf-8') as f:
            cols = json.loads(f.readline())
            q = f'INSERT OR REPLACE INTO {t}({",".join(cols)}) VALUES({",".join("?" * len(cols))})'
            con.executemany(q, (json.loads(l) for l in f))
    con.commit()
    print(f'loaded dump -> {path}')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('cmd', choices=['init', 'import-map', 'import-status', 'export-status', 'check-roundtrip',
                                    'sync', 'dump', 'load', 'rebuild', 'import-ghidra', 'import-audit', 'seed-tools', 'derive-calls'])
    ap.add_argument('args', nargs='*', help='import-ghidra: <exportdir> <pc|ps2>')
    ap.add_argument('-o', '--out', help='export-status target (default: live status.json)')
    a = ap.parse_args()
    if a.cmd == 'check-roundtrip':
        return check_roundtrip()
    if a.cmd == 'load':
        return load(a.out or DB_PATH)
    con = connect()
    init(con)
    if a.cmd == 'import-map' or a.cmd == 'rebuild':
        print(f'ps2_symbol: {import_map(con)} rows')
    if a.cmd == 'import-status' or a.cmd == 'rebuild':
        n = import_status(con)
        print(f'fn: {n[0]} rows, fn_field: {n[1]}, legacy siblings: {n[2]}')
    if a.cmd == 'export-status':
        if a.out:
            with open(a.out, 'wb') as f:
                f.write(serialize_status(build_status(con)).encode('utf-8'))
            print(f'wrote {a.out}')
        else:
            export_status(con)
            print('wrote status.json')
    if a.cmd == 'import-audit':
        print(import_audit(con, a.args[0]))
    if a.cmd == 'derive-calls':
        print(derive_calls(con))
    if a.cmd == 'seed-tools':
        print(f'tool: {seed_tools(con)} rows')
    if a.cmd == 'import-ghidra':
        print(import_ghidra(con, a.args[0], a.args[1]))
    if a.cmd == 'sync':
        return sync(con)
    if a.cmd == 'dump':
        dump(con)
    return 0


if __name__ == '__main__':
    sys.exit(main())
