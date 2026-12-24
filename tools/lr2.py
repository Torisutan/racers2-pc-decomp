#!/usr/bin/env python3
"""lr2.py - token-lean query/write CLI over docs/evidence/_db/lr2.sqlite.

Output is one compact line per row, capped (-n, default 20). Long prose only with --full / `text`.

READ
  fn <addr|name-substr>          ledger row(s): pc size state ps2 name cpp src backend last-verdict
  text <addr> [field]            print a long field (evidence/notes/match...) for one row
  ps2 <addr|name-substr>         PS2 symbol(s) + their PC sibling(s)
  glob <addr|name-substr>        globals index: PC global / PS2 data symbol + pairing (global|vtable)
  ref <mangled-substr>           MAP reference tree / unreferenced (dead-stripped) mangled names
  cpp <compiland-substr>         compiland census (PS2 funcs, siblings by confidence, ledger states)
  gaps <compiland> [--slack N]   unclaimed PS2 funcs + unrowed PC funcs inside the compiland's PC span
  sib [--cpp X] [--conf C]       list siblings
  next sibling|verify|match      prioritized, unclaimed work items
  claims                         active claims
  stats                          one-screen progress summary
  sql "<SELECT ...>"             read-only SQL, capped
WRITE (agents)
  claim <target> --agent A [--ttl MIN] [--purpose P]   target = 0xADDR | cpp:<Name.cpp> | hdr:<H.h> | build
                                 (all but build/status are SHARED across collaborators: tools/coord.py)
  release <target> --agent A
  ledger-set <addr> [--state S --src P --backend B --flags F --golden G --ps2-name N --owner O --match TEXT]  (DONE needs BYTE-OK)
  row-split <addr> --at A --name N --evidence E   split a row whose span swallows a separate function (retail-checked)
  row-merge <addr> --absorb A --evidence E        join a row with the one starting at its end (undoes a wrong cut)
  row-add <addr> --size S --name N --evidence E   add an IDENTIFIED row for a body no row owns (retail-checked)
  row-resize <addr> --size S --evidence E         correct a wrong pc_size of a row that is not DONE (retail-checked)
  cpp-status <Name.cpp> open|complete|platform|vendored|inlined --note "..."
  sib-add --pc 0x.. [--ps2 0x..] --method M --evidence "..." --agent A   (enters as 'candidate')
  sib-verify <id> confirmed|refuted --agent A [--evidence "..."]        (verifier != finder)
  match-record --pc 0x.. --verdict V [--src S --backend B --flags F --skel N --cf N --tool T]
"""
import argparse, datetime as dt, json, os, sqlite3, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DB = os.path.join(ROOT, 'docs', 'evidence', '_db', 'lr2.sqlite')
METHODS = ('string', 'callgraph', 'vtable', 'rtti', 'const', 'ratio', 'order', 'manual')
WIDE = False


def ro():
    return sqlite3.connect(f'file:{DB}?mode=ro', uri=True)


def rw():
    con = sqlite3.connect(DB, timeout=30)
    con.execute('PRAGMA busy_timeout=30000')
    return con


def h(v, w=8):
    return '-' if v is None else f'0x{v:0{w}x}'


def addr(s):
    s = s.strip().lower()
    try:
        return int(s, 16) if s.startswith('0x') or all(c in '0123456789abcdef' for c in s) else None
    except ValueError:
        return None


def cut(s, n):
    if s is None:
        return '-'
    s = str(s).replace('\n', ' ')
    return s if WIDE or len(s) <= n else s[:n - 1] + '~'


def out(rows, cap):
    for r in rows[:cap]:
        print(r)
    if len(rows) > cap:
        print(f'... {len(rows) - cap} more (-n to raise)')


def now(m=0):
    return (dt.datetime.now() + dt.timedelta(minutes=m)).strftime('%Y-%m-%dT%H:%M:%S')


def cpp_of(owner):
    if not owner:
        return None
    if owner.endswith(')') and '(' in owner:
        return owner[owner.rindex('(') + 1:-1]
    return owner


# ------------------------------------------------------------------------------------ read
def cmd_fn(a):
    con = ro()
    q = a.q
    v = addr(q)
    if v is not None:
        rows = con.execute('SELECT key,pc,size,state,ps2,ps2_name,owner,src,backend FROM fn WHERE pc=?', (v,)).fetchall()
    else:
        rows = con.execute('SELECT key,pc,size,state,ps2,ps2_name,owner,src,backend FROM fn WHERE ps2_name LIKE ? '
                           'ORDER BY pc', (f'%{q}%',)).fetchall()
    lines = []
    for key, pc, size, st, ps2, nm, ow, src, be in rows:
        mv = con.execute('SELECT verdict FROM match WHERE pc=? ORDER BY ts DESC LIMIT 1', (pc,)).fetchone()
        lines.append(f'{h(pc)} {size or 0:>5x} {st or "-":13} ps2={h(ps2)} {cut(nm, 60)} | {cut(cpp_of(ow), 28)} '
                     f'| {cut(src, 40)} | {be or "-"} | {mv[0] if mv else "-"}')
    out(lines, a.n)
    if a.full and v is not None:
        for key, *_ in rows:
            for f, js in con.execute('SELECT field,json FROM fn_field WHERE key=?', (key,)):
                print(f'  [{f}] {cut(json.loads(js), 400)}')


def cmd_text(a):
    con = ro()
    v = addr(a.addr)
    rows = con.execute('SELECT f.field,f.json FROM fn_field f JOIN fn USING(key) WHERE fn.pc=? '
                       + ('AND f.field=?' if a.field else ''), (v, a.field) if a.field else (v,)).fetchall()
    if not a.field:
        for f, js in rows:
            print(f'{f}: {len(js)} chars')
        return
    for f, js in rows:
        print(json.loads(js) if js.startswith('"') else js)


def cmd_ps2(a):
    con = ro()
    v = addr(a.q)
    where, arg = ('p.addr=?', v) if v is not None else ('p.name LIKE ?', f'%{a.q}%')
    rows = con.execute(f'SELECT p.addr,p.size,p.kind,p.name,p.owner FROM ps2_symbol p WHERE {where} '
                       'ORDER BY p.addr', (arg,)).fetchall()
    lines = []
    for pa, sz, kind, nm, ow in rows:
        sib = con.execute('SELECT pc,confidence FROM sibling WHERE ps2=?', (pa,)).fetchall()
        s = ','.join(f'{h(p)}({c[0]})' for p, c in sib) or 'NONE'
        lines.append(f'{h(pa)} {sz:>5x} {kind:7} {cut(nm, 70)} | {cut(ow, 28)} | pc={s}')
    out(lines, a.n)


def cmd_glob(a):
    """Globals index: PC global and/or PS2 data symbol + their sibling pairing (kind global|vtable)."""
    con = ro()
    v = addr(a.q)
    if v is not None:
        sibs = con.execute("SELECT id,kind,pc,ps2,ps2_name,owner,confidence,method FROM sibling WHERE kind IN "
                           "('global','vtable') AND (pc=? OR ps2=?)", (v, v)).fetchall()
        g = con.execute('SELECT addr,size,type,name FROM pc_global WHERE addr=?', (v,)).fetchone()
        p = con.execute("SELECT addr,size,section,name,owner FROM ps2_symbol WHERE addr=? AND kind!='func'", (v,)).fetchone()
        if g:
            print(f'PC  {h(g[0])} size={g[1]} type={g[2]} name={g[3]}')
        if p:
            print(f'PS2 {h(p[0])} size={p[1]} {p[2]} {p[3]} | {p[4]}')
    else:
        sibs = con.execute("SELECT id,kind,pc,ps2,ps2_name,owner,confidence,method FROM sibling WHERE kind IN "
                           "('global','vtable') AND (ps2_name LIKE ? OR owner LIKE ?) ORDER BY pc",
                           (f'%{a.q}%', f'%{a.q}%')).fetchall()
    out([f'#{i} {k:6} pc={h(pc)} ps2={h(p2)} {c:9} {cut(nm, 50)} | {cut(ow, 28)}'
         for i, k, pc, p2, nm, ow, c, m in sibs], a.n)
    if not sibs:
        print('no global/vtable sibling')


def cmd_ref(a):
    con = ro()
    rows = con.execute('SELECT mangled,kind,scope,owner,unref FROM ps2_ref WHERE mangled LIKE ? ORDER BY map_line',
                       (f'%{a.q}%',)).fetchall()
    out([f'{"UNREF " if u else ""}{m} ({k or "?"},{s or "?"}) {ow}' for m, k, s, ow, u in rows], a.n)


def cmd_cpp(a):
    con = ro()
    rows = con.execute('SELECT cpp,ps2_lo,ps2_hi,ps2_nfunc,ps2_ndata,pc_lo,pc_hi,src_path,status FROM compiland '
                       'WHERE cpp LIKE ? ORDER BY cpp', (f'%{a.q}%',)).fetchall()
    for cpp, lo, hi, nf, nd, plo, phi, sp, st in rows[:a.n]:
        conf = dict(con.execute("SELECT s.confidence,COUNT(DISTINCT s.ps2) FROM sibling s JOIN ps2_symbol p "
                                "ON p.addr=s.ps2 WHERE p.owner=? AND p.kind='func' GROUP BY 1", (cpp,)).fetchall())
        states = con.execute("SELECT f.state,COUNT(*) FROM fn f JOIN sibling s ON s.pc=f.pc JOIN ps2_symbol p "
                             "ON p.addr=s.ps2 WHERE p.owner=? GROUP BY 1", (cpp,)).fetchall()
        got = sum(conf.get(k, 0) for k in ('legacy', 'confirmed'))
        print(f'{cpp}: ps2 {h(lo)}..{h(hi)} funcs={nf} data={nd} | sib legacy/confirmed={got} '
              f'cand={conf.get("candidate", 0)} unclaimed={max(0, (nf or 0) - got - conf.get("candidate", 0))} '
              f'| pc {h(plo)}..{h(phi)} | states {dict(states)} | {st or "-"}')
    if len(rows) > a.n:
        print(f'... {len(rows) - a.n} more')


def cmd_gaps(a):
    con = ro()
    rows = con.execute("SELECT p.addr,p.size,p.name FROM ps2_symbol p WHERE p.owner=? AND p.kind='func' "
                       "AND NOT EXISTS(SELECT 1 FROM sibling s WHERE s.ps2=p.addr AND s.confidence!='refuted') "
                       "ORDER BY p.size DESC", (a.cpp,)).fetchall()
    print(f'{a.cpp}: {len(rows)} unclaimed PS2 funcs, {sum(r[1] for r in rows):#x} bytes')
    out([f'  ps2 {h(pa)} {sz:>5x} {cut(nm, 90)}' for pa, sz, nm in rows], a.n)
    span = con.execute('SELECT pc_lo,pc_hi FROM compiland WHERE cpp=?', (a.cpp,)).fetchone()
    if span and span[0]:
        lo, hi = span[0], span[1] + a.slack
        pcs = con.execute("SELECT p.addr,p.size,p.extent_src FROM pc_func p WHERE p.addr BETWEEN ? AND ? "
                          "AND NOT EXISTS(SELECT 1 FROM sibling s WHERE s.pc=p.addr AND s.confidence!='refuted') "
                          "AND NOT EXISTS(SELECT 1 FROM fn f WHERE f.pc=p.addr) AND (? OR p.addr % 16 = 0) ORDER BY p.addr", (lo, hi, a.all)).fetchall()
        print(f'PC span {h(span[0])}..{h(span[1])} +{a.slack:#x} slack: {len(pcs)} unrowed {"all" if a.all else "16-aligned"} PC funcs')
        out([f'  pc  {h(pa)} {sz or 0:>5x} {src}' for pa, sz, src in pcs], a.n)


def cmd_sib(a):
    con = ro()
    w, args = [], []
    if a.cpp:
        w.append('owner LIKE ?'); args.append(f'%{a.cpp}%')
    if a.conf:
        w.append('confidence=?'); args.append(a.conf)
    rows = con.execute('SELECT id,kind,pc,ps2,ps2_name,owner,method,confidence,found_by,verified_by FROM sibling '
                       + ('WHERE ' + ' AND '.join(w) if w else '') + ' ORDER BY pc', args).fetchall()
    out([f'#{i} {k} {h(pc)} ps2={h(p2)} {conf:9} {m:9} {cut(nm, 55)} | {cut(ow, 24)} | {fb or "-"}/{vb or "-"}'
         for i, k, pc, p2, nm, ow, m, conf, fb, vb in rows], a.n)


def active_claims(con):
    return {t for (t,) in con.execute('SELECT target FROM claim WHERE expires > ?', (now(),))}


def cmd_next(a):
    con = ro()
    claimed = active_claims(con)
    if a.what == 'sibling':   # compilands with the most unclaimed PS2 funcs (not already claimed)
        rows = con.execute("""
          SELECT p.owner, COUNT(*), SUM(p.size) FROM ps2_symbol p
          WHERE p.kind='func' AND p.owner LIKE '%.cpp' AND p.size > 0x10
            AND COALESCE((SELECT status FROM compiland c WHERE c.cpp=p.owner),'open') IN ('open')
            AND NOT EXISTS(SELECT 1 FROM sibling s WHERE s.ps2=p.addr AND s.confidence!='refuted')
          GROUP BY p.owner ORDER BY COUNT(*) DESC""").fetchall()
        rows = [r for r in rows if f'cpp:{r[0]}' not in claimed]
        out([f'cpp:{o}  unclaimed(>0x10)={n} bytes={b:#x}' for o, n, b in rows], a.n)
    elif a.what == 'verify':
        rows = con.execute("SELECT id,pc,ps2,ps2_name,method,found_by FROM sibling WHERE confidence='candidate' "
                           "ORDER BY ts").fetchall()
        out([f'#{i} {h(pc)} ps2={h(p2)} {m} {cut(nm, 60)} (by {fb})' for i, pc, p2, nm, m, fb in rows
             if h(pc) not in claimed], a.n)
    else:  # match: sibling known, ledger IDENTIFIED, no src yet -> smallest first (Tier-1 harvest)
        rows = con.execute("""
          SELECT f.pc, f.size, f.ps2_name, f.owner FROM fn f
          WHERE f.state='IDENTIFIED' AND (f.src IS NULL OR f.src='') AND f.size IS NOT NULL
            AND EXISTS(SELECT 1 FROM sibling s WHERE s.pc=f.pc AND s.confidence IN ('legacy','confirmed')
                       AND s.ps2 IS NOT NULL)
          ORDER BY f.size""").fetchall()
        out([f'{h(pc)} {sz:>5x} {cut(nm, 60)} | {cut(cpp_of(ow), 28)}' for pc, sz, nm, ow in rows
             if h(pc) not in claimed and f'cpp:{cpp_of(ow)}' not in claimed], a.n)


def cmd_claims(a):
    con = ro()
    out([f'{t} {ag} until {ex} {p or ""}' for t, ag, ex, p in
         con.execute('SELECT target,agent,expires,purpose FROM claim WHERE expires>? ORDER BY ts', (now(),))], a.n)
    # SHARED claims of every collaborator (tools/coord.py, private repo coord/claims/)
    import coord
    if os.environ.get('LR2_COORD', 'on').lower() != 'off':
        try:
            sh = coord.list_claims()
            print(f'-- shared ({len(sh)}) --')
            out([f"{r['target']} {r['person']}/{r['agent']} until {coord.until(r)} {r.get('purpose', '')}" for r in sh], a.n)
        except RuntimeError as e:
            print(f'-- shared: OFFLINE/ERROR {e}')


def cmd_stats(a):
    con = ro()
    q = lambda s, *p: con.execute(s, p).fetchall()
    print('ledger  :', dict(q('SELECT state,COUNT(*) FROM fn GROUP BY 1 ORDER BY 2 DESC')))
    print('sibling :', dict(q("SELECT kind||'/'||confidence,COUNT(*) FROM sibling GROUP BY 1")))
    tot, cov = q("SELECT COUNT(*), SUM(EXISTS(SELECT 1 FROM sibling s WHERE s.ps2=p.addr AND "
                 "s.confidence IN ('legacy','confirmed'))) FROM ps2_symbol p WHERE kind='func'")[0]
    print(f'ps2 func coverage: {cov}/{tot} ({100 * cov / tot:.1f} %)')
    print('globals : pc', q('SELECT COUNT(*) FROM pc_global')[0][0], '| ps2 data',
          q("SELECT COUNT(*) FROM ps2_symbol WHERE kind IN ('data','vtable','rtti')")[0][0])
    print('verdicts:', dict(q('SELECT verdict,COUNT(*) FROM (SELECT pc,verdict,MAX(ts) FROM match GROUP BY pc) GROUP BY 1')))
    print('claims  :', len(active_claims(con)))


def cmd_sql(a):
    con = ro()
    cur = con.execute(a.query)
    cols = [d[0] for d in cur.description or []]
    rows = cur.fetchmany(a.n + 1)
    print(' | '.join(cols))
    out([' | '.join(cut(v if not isinstance(v, int) or v < 0x100000 else h(v), 70) for v in r) for r in rows], a.n)


# ------------------------------------------------------------------------------------ write
def cmd_claim(a):
    con = rw()
    with con:
        con.execute('DELETE FROM claim WHERE expires <= ?', (now(),))
        r = con.execute('SELECT agent,expires FROM claim WHERE target=?', (a.target,)).fetchone()
        if r and r[0] != a.agent:
            print(f'BUSY {a.target} held by {r[0]} until {r[1]}'); return 3
        con.execute('INSERT OR REPLACE INTO claim(target,agent,purpose,expires) VALUES(?,?,?,?)',
                    (a.target, a.agent, a.purpose, now(a.ttl)))
    # SHARED targets (everything but build/status) must also win the cross-collaborator claim (tools/coord.py).
    # Fail CLOSED: BUSY or OFFLINE drops the local claim too, so no agent works on an unregistered target.
    import coord
    if coord.shared(a.target):
        try:
            rc, msg = coord.claim(a.target, a.agent, a.purpose or '', a.ttl)
        except RuntimeError as e:
            rc, msg = 4, f'OFFLINE/ERROR {e} (LR2_COORD=off to work unshared)'
        if rc:
            with con:
                con.execute('DELETE FROM claim WHERE target=? AND agent=?', (a.target, a.agent))
            print(msg); return rc
    print(f'CLAIMED {a.target} by {a.agent} for {a.ttl} min')


def cmd_release(a):
    # Never release a shared claim over edits that are not in the public mirror yet (2026-12-04): the next
    # claimant would start from the stale mirror copy and the work stays stranded on this machine.
    import coord
    if coord.shared(a.target) and not getattr(a, 'force', False):
        import session
        stuck = sorted(f for f in session.claim_files(a.target) if f in session.unpublished_paths())
        if stuck:
            print(f'REFUSED: {a.target} covers file(s) not yet in the public mirror: {", ".join(stuck[:4])}. '
                  f'Publish first (`python tools/session.py end --agent {a.agent} --log ...` runs gate + publish), '
                  f'or --force if the edits are deliberately abandoned.')
            return 5
    con = rw()
    with con:
        n = con.execute('DELETE FROM claim WHERE target=? AND agent=?', (a.target, a.agent)).rowcount
    if coord.shared(a.target):
        try:
            coord.release(a.target, a.agent)
        except RuntimeError as e:
            print(f'WARNING shared release failed ({e}); it expires on its own')
    print('RELEASED' if n else 'NOT HELD')


def cmd_sib_add(a):
    pc, ps2 = addr(a.pc), addr(a.ps2) if a.ps2 else None
    if a.method not in METHODS:
        raise SystemExit(f'method must be one of {METHODS}')
    if len(a.evidence) > 400:
        raise SystemExit('evidence too long (<=400 chars): put prose in docs/evidence/<cpp>/ and cite the path')
    con = rw()
    nm = ow = None
    if ps2 is not None:
        r = con.execute('SELECT name,owner FROM ps2_symbol WHERE addr=? ORDER BY kind!="func" LIMIT 1',
                        (ps2,)).fetchone()
        if not r:
            raise SystemExit(f'no PS2 symbol at {h(ps2)}')
        nm, ow = r
        clash = con.execute("SELECT id,pc,confidence FROM sibling WHERE ps2=? AND confidence!='refuted' AND pc!=?",
                            (ps2, pc)).fetchall()
        if clash:
            print(f'WARNING ps2 {h(ps2)} already paired: {clash} (ICF fold? say so in evidence)')
    clash = con.execute("SELECT id,ps2,confidence FROM sibling WHERE pc=? AND kind=? AND confidence!='refuted'",
                        (pc, a.kind)).fetchall()
    if clash:
        print(f'WARNING pc {h(pc)} already paired: {clash}')
    with con:
        cur = con.execute('INSERT OR IGNORE INTO sibling(kind,pc,ps2,ps2_name,owner,method,confidence,evidence,'
                          'found_by) VALUES(?,?,?,?,?,?,?,?,?)',
                          (a.kind, pc, ps2, a.name or nm, ow, a.method, 'candidate', a.evidence, a.agent))
    print(f'ADDED #{cur.lastrowid} candidate' if cur.rowcount else 'DUPLICATE (exists)')


def cmd_sib_verify(a):
    con = rw()
    r = con.execute('SELECT found_by,confidence FROM sibling WHERE id=?', (a.id,)).fetchone()
    if not r:
        raise SystemExit('no such sibling')
    if r[0] == a.agent:
        raise SystemExit('REFUSED: verifier must differ from finder')
    with con:
        con.execute('UPDATE sibling SET confidence=?, verified_by=?, evidence=COALESCE(evidence,"")||? WHERE id=?',
                    (a.verdict, a.agent, f' || verify: {a.evidence}' if a.evidence else '', a.id))
    print(f'#{a.id} -> {a.verdict}')


LEDGER_HOT = ('state', 'src', 'backend', 'flags', 'golden', 'ps2_name', 'owner')
# Every fn COLUMN (lr2db.HOT): a --field write would land in fn_field, which the status.json export prefers
# over the column, so the DB column and the exported row would disagree. Columns only via dedicated options.
FN_COLUMNS = ('state', 'ps2_name', 'owner', 'src', 'backend', 'flags', 'golden')


def cmd_ledger_set(a):
    """Update the legacy ledger row (fn) in the DB, mark it dirty; `lr2db sync` then exports status.json.
    Guard: state=DONE needs the latest match verdict BYTE-OK and an existing golden file."""
    pc = addr(a.addr)
    con = rw()
    row = con.execute('SELECT key, field_order, golden FROM fn WHERE pc=?', (pc,)).fetchall()
    if len(row) != 1:
        raise SystemExit(f'{len(row)} ledger rows at {h(pc)} (need exactly 1)')
    key, order, old_golden = row[0][0], json.loads(row[0][1]), row[0][2]
    if a.state == 'REIMPLEMENTED':
        mv = con.execute('SELECT verdict FROM match WHERE pc=? ORDER BY ts DESC LIMIT 1', (pc,)).fetchone()
        if not mv or mv[0] != 'NEAR-OK':
            raise SystemExit(f'REFUSED: REIMPLEMENTED needs a NEAR-OK verdict from tools/accept_near.py (latest: {mv[0] if mv else None})')
    if a.state == 'DONE':
        mv = con.execute('SELECT verdict FROM match WHERE pc=? ORDER BY ts DESC LIMIT 1', (pc,)).fetchone()
        g = a.golden or old_golden
        if not mv or mv[0] != 'BYTE-OK':
            raise SystemExit(f'REFUSED: latest match verdict is {mv[0] if mv else None}, not BYTE-OK')
        if not g or not os.path.exists(os.path.join(ROOT, g)):
            raise SystemExit(f'REFUSED: golden {g!r} does not exist')
    sets, args = [], []
    for f in LEDGER_HOT:
        v = getattr(a, f)
        if v is not None:
            sets.append(f'{f}=?'); args.append(v)
            if f not in order:
                order.append(f)
    with con:
        if sets:
            con.execute(f'UPDATE fn SET {",".join(sets)}, field_order=? WHERE key=?', (*args, json.dumps(order), key))
        if a.clear_ps2:
            # A refuted PS2 twin: column NULL + verbatim field "" (the encoding of the 2258 twinless rows), together,
            # so the DB and the exported status.json agree. Also refute the row's legacy sibling, which import derives
            # from fn.ps2. Log the evidence with journal.py.
            con.execute('UPDATE fn SET ps2=NULL WHERE key=?', (key,))
            con.execute('INSERT OR REPLACE INTO fn_field VALUES(?,?,?)', (key, 'ps2_addr', '""'))
            con.execute("UPDATE sibling SET confidence='refuted' WHERE kind='func' AND pc=? AND confidence='legacy'", (pc,))
        for kv in (a.field or []):
            k, _, v = kv.partition('=')
            if not k or k in LEDGER_HOT or k in FN_COLUMNS or k in ('pc_addr', 'pc_size', 'ps2_addr', 'match'):
                raise SystemExit(f'--field {k!r}: use the dedicated option / not editable here')
            if k == 'obj_label' and v.endswith('~'):    # a value cut by this CLI's own column cap (22 pins, 22.12.2026)
                raise SystemExit(f'--field obj_label: {v!r} is truncated output, pass the whole label')
            if k not in order:
                order.append(k)
                con.execute('UPDATE fn SET field_order=? WHERE key=?', (json.dumps(order), key))
            con.execute('INSERT OR REPLACE INTO fn_field VALUES(?,?,?)', (key, k, json.dumps(v, ensure_ascii=False)))
        if a.match is not None:
            if 'match' not in order:
                order.append('match')
                con.execute('UPDATE fn SET field_order=? WHERE key=?', (json.dumps(order), key))
            con.execute('INSERT OR REPLACE INTO fn_field VALUES(?,?,?)', (key, 'match', json.dumps(a.match, ensure_ascii=False)))
        con.execute("INSERT OR REPLACE INTO db_info VALUES('db_dirty','1')")
    print(f'LEDGER {h(pc)} updated ({", ".join(s.split("=")[0] for s in sets) or "-"}{", match" if a.match else ""}'
          f'{", ps2 twin cleared" if a.clear_ps2 else ""}); '
          f'run: python tools/lr2db.py sync')


def cmd_row_split(a):
    """Split one ledger row at --at into a head (same key, shortened) and a NEW tail row. Owner-approved
    18.12.2026 (row 0x004f5da0 swallowed the separate atexit thunk 0x004f5dc0). Guards, all on the retail
    image (check_staged_sizes.Oracle): the head must end on a real terminator at --at, the tail on one at the
    old end; --at must lie strictly inside the row; no row may already start at --at; a DONE head is refused
    (its golden pins the old window)."""
    import check_staged_sizes as CSS
    pc, at = addr(a.addr), addr(a.at)
    con = rw()
    rows = con.execute('SELECT key, size, state, owner, field_order FROM fn WHERE pc=?', (pc,)).fetchall()
    if len(rows) != 1:
        raise SystemExit(f'{len(rows)} ledger rows at {h(pc)} (need exactly 1)')
    key, size, state, owner, order = rows[0]
    end = pc + (size or 0)
    if not (pc < at < end):
        raise SystemExit(f'REFUSED: {h(at)} is not strictly inside [{h(pc)}, {h(end)})')
    if state == 'DONE':
        raise SystemExit('REFUSED: the head row is DONE; its golden pins the old window')
    if con.execute('SELECT 1 FROM fn WHERE pc=?', (at,)).fetchone():
        raise SystemExit(f'REFUSED: a row already starts at {h(at)}')
    oc = CSS.Oracle()
    head_end = at
    if oc.terminator(at)[0] in ('noterm', 'uncl'):   # alignment nops between the two: they belong to neither row
        while head_end > pc and oc.read(head_end - 1, 1) == b'\x90':
            head_end -= 1
    for e in (head_end, end):
        code, spec, note = oc.terminator(e)
        if code in ('noterm', 'uncl'):
            raise SystemExit(f'REFUSED: no instruction terminator ends at {h(e)} ({note})')
    head, tail = head_end - pc, end - at
    tkey = f'0x{at:08x}'
    nord = con.execute('SELECT COALESCE(MAX(ord), 0) + 1 FROM fn').fetchone()[0]
    torder = ['pc_addr', 'pc_size', 'ps2_name', 'ps2_addr', 'owner', 'state', 'notes']
    with con:
        con.execute('UPDATE fn SET size=? WHERE key=?', (head, key))
        con.execute('INSERT OR REPLACE INTO fn_field VALUES(?,?,?)', (key, 'pc_size', json.dumps(f'0x{head:x}')))
        con.execute('INSERT INTO fn(key, ord, pc, ps2, size, state, ps2_name, owner, src, backend, flags, golden, field_order) '
                    'VALUES(?,?,?,NULL,?,?,?,?,NULL,NULL,NULL,NULL,?)',
                    (tkey, nord, at, tail, 'IDENTIFIED', a.name, owner, json.dumps(torder)))
        for f, v in (('pc_addr', tkey), ('pc_size', f'0x{tail:x}'), ('ps2_addr', ''), ('notes', a.evidence)):
            con.execute('INSERT OR REPLACE INTO fn_field VALUES(?,?,?)', (tkey, f, json.dumps(v, ensure_ascii=False)))
        con.execute("INSERT OR REPLACE INTO db_info VALUES('db_dirty','1')")
    print(f'SPLIT {h(pc)}: head size 0x{head:x}, new row {tkey} size 0x{tail:x} ({a.name}); run: python tools/lr2db.py sync')


def cmd_row_merge(a):
    """Undo a wrong cut: join a row and the row that starts exactly at its end into one (the reverse of row-split). Both
    must be IDENTIFIED; the absorbed row may own no PS2 twin, source or golden. The pair must be listed in
    ledger_merge.ABSORBED first, or the next fetch brings the row back from a collaborator who still has it."""
    import check_staged_sizes as CSS
    import ledger_merge
    pc, at = addr(a.addr), addr(a.absorb)
    if len(a.evidence.strip()) < 20:
        raise SystemExit('REFUSED: give the evidence in --evidence (at least a sentence)')
    con = rw()
    got = [con.execute('SELECT key, size, state, ps2, src, golden FROM fn WHERE pc=?', (x,)).fetchall() for x in (pc, at)]
    if [len(g) for g in got] != [1, 1]:
        raise SystemExit(f'REFUSED: need exactly one row at {h(pc)} and one at {h(at)}')
    (key, size, state, _, _, golden), (tkey, tsize, tstate, tps2, tsrc, tgold) = got[0][0], got[1][0]
    if state != 'IDENTIFIED' or tstate != 'IDENTIFIED' or golden:
        raise SystemExit(f'REFUSED: both rows must be IDENTIFIED without a golden (are {state}, {tstate})')
    if tps2 or tsrc or tgold:
        raise SystemExit(f'REFUSED: {h(at)} owns a PS2 twin, source or golden')
    if pc + (size or 0) != at or not tsize:
        raise SystemExit(f'REFUSED: {h(at)} does not start at the end of {h(pc)} ({h(pc + (size or 0))})')
    end, oc = at + tsize, CSS.Oracle()
    if oc.terminator(end)[0] in ('noterm', 'uncl') or oc.boundary(end)[0] == 'other':
        raise SystemExit(f'REFUSED: no function end at {h(end)}')
    new = end - pc
    if ledger_merge.ABSORBED.get(tkey) != (key, new):
        raise SystemExit(f'REFUSED: add "{tkey}": ("{key}", 0x{new:x}) to ABSORBED in tools/ledger_merge.py first')
    with con:
        con.execute('DELETE FROM fn_field WHERE key=?', (tkey,))
        con.execute('DELETE FROM fn WHERE key=?', (tkey,))
        con.execute('UPDATE fn SET size=? WHERE key=?', (new, key))
        con.execute('INSERT OR REPLACE INTO fn_field VALUES(?,?,?)', (key, 'pc_size', json.dumps(f'0x{new:x}')))
        con.execute("INSERT OR REPLACE INTO db_info VALUES('db_dirty','1')")
    print(f'MERGED {h(at)} into {h(pc)}: size 0x{size:x} -> 0x{new:x} ({a.evidence}); run: python tools/lr2db.py sync')


def check_extent(con, pc, size):
    """Shared guards of row-add/row-resize, all on the retail image: decoding from pc must reach pc+size exactly on
    instruction boundaries, a terminator must end there, only alignment padding or a new row may follow, and the
    span must not touch another row or a recorded data island."""
    import check_staged_sizes as CSS
    oc, end = CSS.Oracle(), pc + size
    if size <= 0 or not (oc.in_text(pc) and oc.in_text(end - 1)):
        raise SystemExit(f'REFUSED: [{h(pc)}, {h(end)}) is not inside .text')
    code, spec, note = oc.terminator(end)
    if code in ('noterm', 'uncl'):
        raise SystemExit(f'REFUSED: no instruction terminator ends at {h(end)} ({note})')
    v = pc
    while v < end:
        n = CSS.i386_len(oc.read(v, 16), 0)
        n = n[0] if isinstance(n, tuple) else n
        if not n:
            raise SystemExit(f'REFUSED: cannot decode the instruction at {h(v)}')
        v += n
    if v != end:
        raise SystemExit(f'REFUSED: decoding from {h(pc)} runs past {h(end)} to {h(v)}')
    if oc.boundary(end)[0] == 'other' and not con.execute('SELECT 1 FROM fn WHERE pc=?', (end,)).fetchone():
        raise SystemExit(f'REFUSED: {oc.boundary(end)[1]} follows {h(end)}, neither padding nor a function start')
    spans, dropped, _ = CSS.load_spans()
    if dropped:
        raise SystemExit(f'REFUSED: {len(dropped)} ledger rows have no readable extent, overlaps cannot be checked')
    hit = CSS.overlaps(spans, pc, size)
    db = [k for k, in con.execute('SELECT key FROM fn WHERE pc!=? AND pc<? AND pc+COALESCE(size,0)>?', (pc, end, pc))]
    if hit or db:
        raise SystemExit(f'REFUSED: overlaps {"; ".join(hit or db)}')
    return oc


def cmd_row_add(a):
    """Add a row for a function body no ledger row owns. Always IDENTIFIED: DONE still needs a match verdict and a
    golden. The start must follow padding or another function's terminator."""
    pc, size = addr(a.addr), int(a.size, 0)
    if len(a.evidence.strip()) < 20:
        raise SystemExit('REFUSED: give the evidence in --evidence (at least a sentence)')
    con = rw()
    if con.execute('SELECT 1 FROM fn WHERE pc=?', (pc,)).fetchone():
        raise SystemExit(f'REFUSED: a row already starts at {h(pc)}')
    oc = check_extent(con, pc, size)
    if oc.read(pc - 1, 1) not in (b'\x90', b'\xcc') and oc.terminator(pc)[0] in ('noterm', 'uncl'):
        raise SystemExit(f'REFUSED: {h(pc)} follows neither padding nor a terminator, so it is not a function start')
    key = f'0x{pc:08x}'
    nord = con.execute('SELECT COALESCE(MAX(ord), 0) + 1 FROM fn').fetchone()[0]
    order = ['pc_addr', 'pc_size', 'ps2_name', 'ps2_addr', 'owner', 'state', 'evidence']
    with con:
        con.execute('INSERT INTO fn(key, ord, pc, ps2, size, state, ps2_name, owner, src, backend, flags, golden, field_order) '
                    'VALUES(?,?,?,NULL,?,?,?,?,NULL,NULL,NULL,NULL,?)',
                    (key, nord, pc, size, 'IDENTIFIED', a.name, a.owner, json.dumps(order)))
        for f, v in (('pc_addr', key), ('pc_size', f'0x{size:x}'), ('ps2_addr', ''), ('evidence', a.evidence)):
            con.execute('INSERT OR REPLACE INTO fn_field VALUES(?,?,?)', (key, f, json.dumps(v, ensure_ascii=False)))
        con.execute("INSERT OR REPLACE INTO db_info VALUES('db_dirty','1')")
    print(f'ADDED {key} size 0x{size:x} ({a.name}); run: python tools/lr2db.py sync')


def cmd_row_resize(a):
    """Correct a wrong pc_size. A DONE/REIMPLEMENTED row is refused: its golden pins the old window."""
    pc, size = addr(a.addr), int(a.size, 0)
    if len(a.evidence.strip()) < 20:
        raise SystemExit('REFUSED: give the evidence in --evidence (at least a sentence)')
    con = rw()
    rows = con.execute('SELECT key, size, state FROM fn WHERE pc=?', (pc,)).fetchall()
    if len(rows) != 1:
        raise SystemExit(f'{len(rows)} ledger rows at {h(pc)} (need exactly 1)')
    key, old, state = rows[0]
    if state in ('DONE', 'REIMPLEMENTED'):
        raise SystemExit(f'REFUSED: the row is {state}; its golden pins the old window')
    check_extent(con, pc, size)
    with con:
        con.execute('UPDATE fn SET size=? WHERE key=?', (size, key))
        con.execute('INSERT OR REPLACE INTO fn_field VALUES(?,?,?)', (key, 'pc_size', json.dumps(f'0x{size:x}')))
        con.execute("INSERT OR REPLACE INTO db_info VALUES('db_dirty','1')")
    print(f'RESIZED {h(pc)}: 0x{old or 0:x} -> 0x{size:x} ({a.evidence}); run: python tools/lr2db.py sync')


def cmd_cpp_status(a):
    con = rw()
    with con:
        n = con.execute('UPDATE compiland SET status=?, note=? WHERE cpp=?', (a.status, a.note, a.cpp)).rowcount
    print(f'{a.cpp} -> {a.status}' if n else 'NO SUCH COMPILAND')


def cmd_match_record(a):
    con = rw()
    with con:
        con.execute('INSERT INTO match(pc,src,backend,flags,skel_pct,cf_pct,verdict,tool,reason) VALUES(?,?,?,?,?,?,?,?,?)',
                    (addr(a.pc), a.src, a.backend, a.flags, a.skel, a.cf, a.verdict, a.tool, a.reason))
    print('RECORDED')


def main():
    global WIDE
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('-n', type=int, default=20)
    ap.add_argument('-w', '--wide', action='store_true', help='no truncation')
    sp = ap.add_subparsers(dest='cmd', required=True)
    p = sp.add_parser('fn'); p.add_argument('q'); p.add_argument('--full', action='store_true'); p.set_defaults(f=cmd_fn)
    p = sp.add_parser('text'); p.add_argument('addr'); p.add_argument('field', nargs='?'); p.set_defaults(f=cmd_text)
    p = sp.add_parser('ps2'); p.add_argument('q'); p.set_defaults(f=cmd_ps2)
    p = sp.add_parser('ref'); p.add_argument('q'); p.set_defaults(f=cmd_ref)
    p = sp.add_parser('glob'); p.add_argument('q'); p.set_defaults(f=cmd_glob)
    p = sp.add_parser('cpp'); p.add_argument('q'); p.set_defaults(f=cmd_cpp)
    p = sp.add_parser('gaps'); p.add_argument('cpp'); p.add_argument('--slack', type=lambda s: int(s, 0), default=0x400); p.add_argument('--all', action='store_true', help='include non-16-aligned PC entries'); p.set_defaults(f=cmd_gaps)
    p = sp.add_parser('sib'); p.add_argument('--cpp'); p.add_argument('--conf'); p.set_defaults(f=cmd_sib)
    p = sp.add_parser('next'); p.add_argument('what', choices=['sibling', 'verify', 'match']); p.set_defaults(f=cmd_next)
    p = sp.add_parser('claims'); p.set_defaults(f=cmd_claims)
    p = sp.add_parser('stats'); p.set_defaults(f=cmd_stats)
    p = sp.add_parser('sql'); p.add_argument('query'); p.set_defaults(f=cmd_sql)
    p = sp.add_parser('claim'); p.add_argument('target'); p.add_argument('--agent', required=True)
    p.add_argument('--ttl', type=int, default=90); p.add_argument('--purpose'); p.set_defaults(f=cmd_claim)
    p = sp.add_parser('release'); p.add_argument('target'); p.add_argument('--agent', required=True)
    p.add_argument('--force', action='store_true', help='release even if the claimed files are unpublished'); p.set_defaults(f=cmd_release)
    p = sp.add_parser('sib-add'); p.add_argument('--pc', required=True); p.add_argument('--ps2')
    p.add_argument('--kind', default='func', choices=['func', 'global', 'vtable']); p.add_argument('--name')
    p.add_argument('--method', required=True); p.add_argument('--evidence', required=True)
    p.add_argument('--agent', required=True); p.set_defaults(f=cmd_sib_add)
    p = sp.add_parser('sib-verify'); p.add_argument('id', type=int); p.add_argument('verdict', choices=['confirmed', 'refuted'])
    p.add_argument('--agent', required=True); p.add_argument('--evidence'); p.set_defaults(f=cmd_sib_verify)
    p = sp.add_parser('ledger-set'); p.add_argument('addr')
    for o in ('--state', '--src', '--backend', '--flags', '--golden', '--match'):
        p.add_argument(o)
    p.add_argument('--ps2-name', dest='ps2_name', help='the row\'s name/description field (fn.ps2_name column)')
    p.add_argument('--owner', help='compiland owner (fn.owner): "X.cpp" or "<description> (X.cpp)"; sync maps it to the '
                                   'legacy sibling owner, which sets the compiland PC span')
    p.add_argument('--clear-ps2', action='store_true', help='drop a REFUTED PS2 twin (ps2_addr -> "", legacy sibling refuted); journal the evidence')
    p.add_argument('--field', action='append', help='other row field, e.g. --field obj_label=?GetPmin@scTerrain@@QBEPAUVector@@XZ')
    p.set_defaults(f=cmd_ledger_set)
    p = sp.add_parser('row-split'); p.add_argument('addr'); p.add_argument('--at', required=True)
    p.add_argument('--name', required=True); p.add_argument('--evidence', required=True); p.set_defaults(f=cmd_row_split)
    p = sp.add_parser('row-add'); p.add_argument('addr'); p.add_argument('--size', required=True)
    p.add_argument('--name', required=True); p.add_argument('--owner', default=''); p.add_argument('--evidence', required=True)
    p.set_defaults(f=cmd_row_add)
    p = sp.add_parser('row-merge'); p.add_argument('addr'); p.add_argument('--absorb', required=True)
    p.add_argument('--evidence', required=True); p.set_defaults(f=cmd_row_merge)
    p = sp.add_parser('row-resize'); p.add_argument('addr'); p.add_argument('--size', required=True)
    p.add_argument('--evidence', required=True); p.set_defaults(f=cmd_row_resize)
    p = sp.add_parser('cpp-status'); p.add_argument('cpp')
    p.add_argument('status', choices=['open', 'complete', 'platform', 'vendored', 'inlined'])
    p.add_argument('--note', required=True); p.set_defaults(f=cmd_cpp_status)
    p = sp.add_parser('match-record'); p.add_argument('--pc', required=True); p.add_argument('--verdict', required=True)
    for o in ('--src', '--backend', '--flags', '--tool', '--reason'):
        p.add_argument(o)
    p.add_argument('--skel', type=float); p.add_argument('--cf', type=float); p.set_defaults(f=cmd_match_record)
    argv, glob = sys.argv[1:], []   # allow -n/-w anywhere (agents put them after the subcommand)
    i = 0
    while i < len(argv):
        if argv[i] == '-n' and i + 1 < len(argv):
            glob += argv[i:i + 2]; del argv[i:i + 2]
        elif argv[i] in ('-w', '--wide'):
            glob.append(argv.pop(i))
        else:
            i += 1
    a = ap.parse_args(glob + argv)
    WIDE = a.wide
    return a.f(a) or 0


if __name__ == '__main__':
    sys.exit(main())
