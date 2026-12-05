#!/usr/bin/env python3
"""task_roles.py - the discover / sibling / verify roles of tools/task.py (built 2026-12-05).

Same contract as match/raw: one card in, one result.json out, and only `task.py submit` writes anything shared
(sibling candidates, verdicts, journal). What these roles add is OBJECTIVE EVIDENCE computed from both binaries,
so a finder or verifier can neither skip it nor be fooled by prose:

  sandwich(pc, ps2)    -> the nearest anchored PC functions below/above pc map to PS2 functions that bracket ps2.
  corroborate(pc, ps2) -> shared string literals (formed addresses read as C strings on both sides),
                          callee agreement / conflict (PC callees mapped through known pairs onto PS2 callees),
                          global agreement (PC data refs mapped through placed variables onto PS2 symbols),
                          size ratio.

  sibling  finder for ONE compiland: card = unpaired PS2 funcs + unpaired PC funcs in the span + ordered anchors
           + refuted pairs. result.json {"pairs": [{"pc", "ps2", "method", "evidence"}]}. Submit refuses a pair
           neither order-sandwiched nor score > 0 (vtable/rtti pairs: the evidence must name the slot), a side already
           paired, a refuted pair, a PS2 function of another compiland, or a PC address outside the span.
  verify   up to 6 candidate pairs (never your own): card = both listings + the computed evidence + uniqueness.
           result.json {"verdicts": {"<id>": {"verdict": "confirmed|refuted|open", "why": ".."}}}. Submit refuses a
           confirmation when either side is already paired elsewhere, or without order-sandwich / score >= 2 with no
           callee conflict / vtable slot. Calibrated 05.12.2026 on 300 true vs 297 same-compiland wrong pairs:
           sandwich 80% / 0.3%, score>0 76% / 8%, score>=2 no conflict 46% / 0.8%.
  discover ONE TU's FLOOR-RAW rows: card = the discover work packet (capped). The output is the packet
           docs/ai/discovery/<TU>.md, one line per item:
             - 0xADDR | ATTESTED|INFERRED|UNIDENTIFIED | what it is | spelling: <C++> | header: <file> | evidence: <..>
           plus optional result.json {"global_pairs": [{"kind": "global|vtable", "pc", "ps2", "evidence"}]}.
"""
import bisect
import json
import os
import re
import sqlite3

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
DB = os.path.join(ROOT, 'docs', 'evidence', '_db', 'lr2.sqlite')
METHODS = ('string', 'callgraph', 'vtable', 'rtti', 'const', 'ratio', 'order', 'manual')
VERIFY_BATCH = 6
SIB_ITEMS = 14
ITEM = re.compile(r'^-\s*(0x[0-9A-Fa-f]{6,8})\s*\|\s*(ATTESTED|INFERRED|UNIDENTIFIED)\s*\|(.+)$')
PACKET_MAX = 12000


def con():
    return sqlite3.connect(f'file:{DB}?mode=ro', uri=True)


def h(x):
    return '0x%08x' % x


# ---------------------------------------------------------------- objective evidence
_BIN = {}


def bins():
    if not _BIN:
        import derive_var_extents as D
        _BIN['pc'], _BIN['ps2'] = D.binaries()
    return _BIN['pc'], _BIN['ps2']


def read_cstr(b, va, n=96):
    for vaddr, off, size in b.segs:
        if vaddr <= va < vaddr + size:
            raw = b.raw[off + va - vaddr: off + min(va - vaddr + n, size)]
            s = raw.split(b'\0', 1)[0]
            if len(s) >= 4 and all(32 <= c < 127 for c in s):
                return s.decode('ascii')
    return None


def fsize_pc(c, pc):
    r = c.execute('SELECT size FROM fn WHERE pc=?', (pc,)).fetchone() or \
        c.execute('SELECT size FROM pc_func WHERE addr=?', (pc,)).fetchone()
    return r[0] if r and r[0] else 0x40


def fsize_ps2(c, ps2):
    r = c.execute("SELECT size FROM ps2_symbol WHERE addr=? AND kind='func'", (ps2,)).fetchone()
    return r[0] if r and r[0] else 0x40


_VARS = None


def placed_variables():
    """[(pc_start, extent, ps2_addr)] confirmed global siblings + derive_var_extents placements."""
    global _VARS
    if _VARS is None:
        c = con()
        rows = [(pc, z or 4, ps2) for pc, ps2, z in c.execute(
            "SELECT s.pc, s.ps2, p.size FROM sibling s JOIN ps2_symbol p ON p.addr=s.ps2 "
            "WHERE s.kind='global' AND s.confidence='confirmed'")]
        c.close()
        p = os.path.join(ROOT, 'docs', 'evidence', '_audit', 'var_extents.json')
        if os.path.exists(p):
            have = {r[0] for r in rows}
            rows += [(v['pc'], v['extent'], v['ps2']) for v in json.load(open(p, encoding='utf-8'))['variables']
                     if v['pc'] not in have]
        _VARS = sorted(rows)
    return _VARS


def sandwich(c, pc, ps2, exclude=None):
    """Nearest anchored PC functions below/above pc map to PS2 functions that bracket ps2, within one compiland."""
    own = c.execute("SELECT owner FROM ps2_symbol WHERE addr=? AND kind='func'", (ps2,)).fetchone()
    if not own:
        return False
    an = sorted((p, s) for p, s in c.execute(
        "SELECT s.pc, s.ps2 FROM sibling s JOIN ps2_symbol q ON q.addr=s.ps2 WHERE s.kind='func' AND "
        "s.confidence IN ('legacy','confirmed') AND q.owner=?", (own[0],)) if p != pc and s != ps2 and (p, s) != exclude)
    ps = [p for p, _ in an]
    k = bisect.bisect_left(ps, pc)
    if k == 0 or k >= len(an) or ps[k] == pc:
        return False
    return an[k - 1][1] < ps2 < an[k][1]


def corroborate(pc, ps2):
    import derive_var_extents as D
    pcb, ps2b = bins()
    c = con()
    psz, ssz = fsize_pc(c, pc), fsize_ps2(c, ps2)
    r1 = D.pc_refs(pcb.disasm(pc, psz))
    r2 = [a for a, _ in D.ps2_refs(ps2b.disasm(ps2, ssz))]
    s1 = {s for s in (read_cstr(pcb, a) for a in r1) if s}
    s2 = {s for s in (read_cstr(ps2b, a) for a in r2) if s}
    # callees through known pairs
    pairs = dict(c.execute("SELECT pc, ps2 FROM sibling WHERE kind='func' AND confidence IN ('legacy','confirmed') "
                           "AND ps2 IS NOT NULL"))
    pc_callees = {x for (x,) in c.execute("SELECT callee FROM call_edge WHERE side='pc' AND caller=?", (pc,))}
    ps2_callees = {x for (x,) in c.execute("SELECT callee FROM call_edge WHERE side='ps2' AND caller=?", (ps2,))}
    mapped = {pairs[x] for x in pc_callees if x in pairs}
    agree, conflict = len(mapped & ps2_callees), len(mapped - ps2_callees)
    # globals through placed variables
    vs = placed_variables()
    starts = [v[0] for v in vs]
    g1 = set()
    for a in r1:
        k = bisect.bisect_right(starts, a) - 1
        if k >= 0 and vs[k][0] <= a < vs[k][0] + vs[k][1]:
            g1.add(vs[k][2])
    syms = c.execute("SELECT addr, size FROM ps2_symbol WHERE kind='data' AND size>0 ORDER BY addr").fetchall()
    c.close()
    ss = [s[0] for s in syms]
    g2 = set()
    for a in r2:
        k = bisect.bisect_right(ss, a) - 1
        if k >= 0 and syms[k][0] <= a < syms[k][0] + syms[k][1]:
            g2.add(syms[k][0])
    shared = sorted(s1 & s2)
    c = con()
    order = sandwich(c, pc, ps2)
    c.close()
    return {'order': order,'strings': shared[:6], 'n_strings': len(shared), 'callee_agree': agree, 'callee_conflict': conflict,
            'global_agree': len(g1 & g2), 'size_pc': psz, 'size_ps2': ssz,
            'score': len(shared) + agree + len(g1 & g2)}


def fmt_corr(e):
    return (('ORDER-SANDWICHED · ' if e.get('order') else 'not sandwiched · ') + 'strings %d%s · callees +%d/-%d · globals %d · size pc %#x / ps2 %#x  => score %d' % (
        e['n_strings'], (' (%s)' % ', '.join(repr(s[:30]) for s in e['strings'][:3])) if e['strings'] else '',
        e['callee_agree'], e['callee_conflict'], e['global_agree'], e['size_pc'], e['size_ps2'], e['score']))


def paired_elsewhere(c, pc, ps2, sid=None):
    a = c.execute("SELECT id, ps2, confidence FROM sibling WHERE kind='func' AND pc=? AND confidence!='refuted' "
                  "AND (? IS NULL OR id!=?)", (pc, sid, sid)).fetchall()
    b = c.execute("SELECT id, pc, confidence FROM sibling WHERE ps2=? AND confidence!='refuted' "
                  "AND (? IS NULL OR id!=?)", (ps2, sid, sid)).fetchall()
    return ['pc already #%d -> %s (%s)' % (i, h(p) if p else '-', cf) for i, p, cf in a] + \
           ['ps2 already #%d <- %s (%s)' % (i, h(p), cf) for i, p, cf in b]


def slot_pair(method, evidence):
    return method in ('vtable', 'rtti') and bool(re.search(r'slot\s*\d+', evidence or '', re.I))


# ---------------------------------------------------------------- picking work
def candidates(role, me_agent, tu=None):
    c = con()
    out = []
    if role == 'sibling':
        rows = c.execute(
            "SELECT p.owner, COUNT(*) FROM ps2_symbol p WHERE p.kind='func' AND p.owner LIKE '%.cpp' AND p.size>0x10 "
            "AND COALESCE((SELECT status FROM compiland k WHERE k.cpp=p.owner),'open')='open' "
            "AND NOT EXISTS(SELECT 1 FROM sibling s WHERE s.ps2=p.addr AND s.confidence!='refuted') "
            "GROUP BY p.owner ORDER BY COUNT(*) DESC").fetchall()
        for cpp, n in rows:
            if tu and cpp != tu:
                continue
            out.append(('cpp:' + cpp, {'cpp': cpp}))
    elif role == 'verify':
        rows = c.execute("SELECT id, pc, ps2, ps2_name, method, found_by FROM sibling WHERE confidence='candidate' "
                         "AND kind='func' AND ps2 IS NOT NULL ORDER BY ts").fetchall()
        rows = [r for r in rows if r[5] != me_agent]
        for k in range(0, len(rows), VERIFY_BATCH):
            out.append((None, {'items': [dict(zip(('id', 'pc', 'ps2', 'name', 'method', 'found_by'), r))
                                         for r in rows[k:k + VERIFY_BATCH]]}))
    elif role == 'discover':
        rows = c.execute(
            "SELECT f.src, COUNT(*) FROM fn f JOIN (SELECT pc, verdict, MAX(ts) FROM match GROUP BY pc) m ON m.pc=f.pc "
            "WHERE m.verdict='FLOOR-RAW' AND f.state='IDENTIFIED' AND f.src LIKE 'src/%' GROUP BY f.src "
            "ORDER BY COUNT(*) DESC").fetchall()
        for src, n in rows:
            if tu and src != tu:
                continue
            pk = packet_path(src)
            if not os.path.exists(os.path.join(ROOT, pk)):
                out.append(('discover:' + src, {'tu': src, 'packet': pk}))
    c.close()
    return out


def packet_path(src):
    return 'docs/ai/discovery/%s.md' % os.path.splitext(os.path.basename(src))[0]


# ---------------------------------------------------------------- cards
def card(t, T):
    role = t['role']
    L = ['# TASK %s' % t['id'], 'role %s · lease %d min' % (role, T.TTL), '',
         '## WRITE-SET (nothing else may change)'] + (['- `%s`' % w for w in t['write']] or
                                                      ['- (none: you change NO file; result.json carries your answer)'])
    L += ['', '## NEVER'] + ['- ' + n for n in NEVER_ROLE[role]]
    if role == 'sibling':
        L += sibling_card(t)
    elif role == 'verify':
        L += verify_card(t, T)
    else:
        L += discover_card(t)
    L += ['', 'More context only if you need it: `task.py more %s asm 0xPC | ps2 0xPS2 | owner 0x.. | callers 0x.. | '
          'doc <topic> | ghidra 0x..` (logged). Check before submitting: `task.py check %s result.json`.' % (
              t['id'], t['id'])]
    return L


NEVER_ROLE = {
    'sibling': ['never write the DB (lr2 sib-add/sib-verify/ledger-set): submit records your pairs as CANDIDATES',
                'never confirm anything: a different agent verifies',
                'never pair a PS2 function that PC inlined (tiny ctors/helpers) with a look-alike: skip it',
                'never re-propose a refuted pair; a wrong pair costs far more than a missing one'],
    'verify': ['never write the DB yourself: submit records your verdicts',
               'never trust the finder\'s evidence text: the card\'s computed evidence + both listings decide',
               'a side already paired elsewhere cannot be confirmed (ICF fold: say so -> leave open)',
               'undecidable = "open", not a guess'],
    'discover': ['never edit src/ or include/: you identify, the implementer writes code',
                 'never guess a name: ATTESTED needs a PS2 symbol / LR2.MAP / __sinit / vtable slot; else INFERRED '
                 '(named [inferred]) or UNIDENTIFIED',
                 'never write the DB or journal yourself: submit opens the journal item and records global pairs',
                 'one line per item in the packet; addresses, not prose'],
}


def sibling_card(t):
    c = con()
    cpp = t['cpp']
    k = c.execute('SELECT pc_lo, pc_hi FROM compiland WHERE cpp=?', (cpp,)).fetchone()
    lo, hi = (k or (None, None))
    ps2 = c.execute("SELECT addr, size, name FROM ps2_symbol p WHERE kind='func' AND owner=? AND size>0x10 AND NOT "
                    "EXISTS(SELECT 1 FROM sibling s WHERE s.ps2=p.addr AND s.confidence!='refuted') ORDER BY size DESC",
                    (cpp,)).fetchall()
    anchors = c.execute("SELECT s.pc, s.ps2, p.name FROM sibling s JOIN ps2_symbol p ON p.addr=s.ps2 WHERE s.kind='func' "
                        "AND s.confidence IN ('legacy','confirmed') AND p.owner=? ORDER BY s.pc", (cpp,)).fetchall()
    refuted = c.execute("SELECT s.pc, s.ps2 FROM sibling s JOIN ps2_symbol p ON p.addr=s.ps2 WHERE s.confidence='refuted' "
                        "AND p.owner=?", (cpp,)).fetchall()
    pcs = []
    if lo:
        pcs = c.execute("SELECT f.addr, f.size, f.name FROM pc_func f WHERE f.addr BETWEEN ? AND ? AND f.size>=8 AND NOT EXISTS("
                        "SELECT 1 FROM sibling s WHERE s.pc=f.addr AND s.kind='func' AND s.confidence!='refuted') "
                        "ORDER BY f.addr", (lo - 0x400, hi + 0x400)).fetchall()
    c.close()
    t['span'] = [lo, hi]
    L = ['', '## JOB', 'Pair the unpaired PS2 functions of `%s` with their PC functions. Order of the anchors is the '
         'strongest lead (same file -> same order); then strings, constants, callees. Propose only what the card\'s '
         'computed evidence supports: `check` scores every pair (shared strings, callees through known pairs, '
         'globals through placed variables); submit refuses a pair that is neither order-sandwiched (between two anchors on both sides) nor score > 0, unless method vtable/rtti names the slot.' % cpp,
         '', '## PS2 unpaired (largest first)'] + ['- %s %5x %s' % (h(a), z, n[:80]) for a, z, n in ps2[:SIB_ITEMS]]
    if len(ps2) > SIB_ITEMS:
        L.append('- ... %d more' % (len(ps2) - SIB_ITEMS))
    L += ['', '## PC unpaired in the span %s..%s (+-0x400)' % (h(lo) if lo else '?', h(hi) if hi else '?')] + \
         ['- %s %5x %s' % (h(a), z or 0, (n or '')[:60]) for a, z, n in pcs[:30]]
    L += ['', '## Anchors (paired, in PC order: pc -> ps2 name)'] + \
         ['- %s -> %s %s' % (h(p), h(s), n[:60]) for p, s, n in anchors[:40]]
    if refuted:
        L += ['', '## Refuted (never re-propose)'] + ['- %s x %s' % (h(p), h(s)) for p, s in refuted]
    L += ['', '## OUTPUT', '```json', json.dumps({'task': t['id'], 'pairs': [
        {'pc': '0x00......', 'ps2': '0x00......', 'method': '|'.join(METHODS), 'evidence': '<= 400 chars'}],
        'note': '<= 3 lines'}, indent=1), '```']
    return L


def verify_card(t, T):
    c = con()
    L = ['', '## JOB', 'Try to REFUTE each candidate. Compare both listings (shape, arity, callees, constants, offsets) '
         'and the computed evidence. confirmed / refuted / open, with why.', '', '## CANDIDATES']
    budget = 160
    for it in t['items']:
        e = corroborate(it['pc'], it['ps2'])
        it['corr'] = e
        dup = paired_elsewhere(c, it['pc'], it['ps2'], it['id'])
        L += ['### #%d  pc %s  ps2 %s  %s' % (it['id'], h(it['pc']), h(it['ps2']), (it['name'] or '')[:70]),
              'finder %s, method %s (its evidence is NOT proof)' % (it['found_by'], it['method']),
              'computed: ' + fmt_corr(e)] + (['UNIQUENESS: ' + '; '.join(dup)] if dup else [])
        og = T.og_listing(it['pc'], e['size_pc'])
        p2 = T.ps2_listing(it['ps2'], e['size_ps2'])
        if len(og) + len(p2) <= budget:
            L += ['PC:', '```'] + og + ['```', 'PS2:', '```'] + p2 + ['```']
            budget -= len(og) + len(p2)
        else:
            L.append('listings: `task.py more %s asm %s` / `ps2 %s`' % (t['id'], h(it['pc']), h(it['ps2'])))
    c.close()
    L += ['', '## OUTPUT', '```json', json.dumps({'task': t['id'], 'verdicts': {
        str(it['id']): {'verdict': 'confirmed|refuted|open', 'why': '<= 200 chars: what you checked'}
        for it in t['items'][:2]}, 'note': '<= 3 lines'}, indent=1), '```']
    return L


def discover_card(t):
    import subprocess
    import sys
    subprocess.run([sys.executable, os.path.join(HERE, 'work_packet.py'), '--tu', t['tu'], '--role', 'discover'],
                   cwd=ROOT, capture_output=True)
    pk = os.path.join(ROOT, 'scratch', 'packets', 'discover', os.path.splitext(os.path.basename(t['tu']))[0] + '.md')
    body = open(pk, encoding='utf-8', errors='replace').read().split('\n') if os.path.exists(pk) else ['(no packet)']
    body = [l for l in body if not l.startswith('<!--')]
    L = ['', '## JOB', 'Identify every raw item of `%s` (raw lines, address-named views, pads that are read/written): '
         'what the dev wrote there. Write `%s`, one line per item:' % (t['tu'], t['packet']),
         '`- 0xADDR | ATTESTED|INFERRED|UNIDENTIFIED | what it is | spelling: <C++> | header: <file> | evidence: <..>`',
         '`task.py owner 0xADDR` spells globals/members. A proven PC<->PS2 global/vtable pair goes into result.json '
         '`global_pairs` (submit records it as a candidate).', '', '## INVENTORY (work packet, capped)']
    L += body[:80] + (['... (%d more lines: `task.py more %s doc ...` or the packet file %s)' % (
        len(body) - 80, t['id'], os.path.relpath(pk, ROOT))] if len(body) > 80 else [])
    L += ['', '## OUTPUT', 'the packet file, then result.json:', '```json', json.dumps({
        'task': t['id'], 'global_pairs': [{'kind': 'global|vtable', 'pc': '0x00......', 'ps2': '0x00......',
                                           'evidence': '<= 400 chars'}], 'note': '<= 3 lines'}, indent=1), '```']
    return L


# ---------------------------------------------------------------- validation (check == submit's rules, no writes)
def validate(t, res):
    """-> (problems that block submit, per-item report lines)."""
    role = t['role']
    bad, rep = [], []
    if res.get('task') != t['id']:
        bad.append('result.json must name task %s' % t['id'])
    c = con()
    if role == 'sibling':
        lo, hi = t.get('span') or (None, None)
        seen_pc, seen_ps2 = set(), set()
        for p in res.get('pairs') or []:
            try:
                pc, ps2 = int(str(p['pc']), 16), int(str(p['ps2']), 16)
            except (KeyError, ValueError):
                bad.append('pair needs hex pc and ps2: %r' % p)
                continue
            why = []
            if p.get('method') not in METHODS:
                why.append('method must be one of %s' % '/'.join(METHODS))
            ev = str(p.get('evidence', ''))
            if not 20 <= len(ev) <= 400:
                why.append('evidence 20..400 chars')
            own = c.execute("SELECT owner FROM ps2_symbol WHERE addr=? AND kind='func'", (ps2,)).fetchone()
            if not own or own[0] != t['cpp']:
                why.append('ps2 %s is not a function of %s' % (h(ps2), t['cpp']))
            if lo and not (lo - 0x400 <= pc <= hi + 0x400):
                why.append('pc outside the compiland span')
            if c.execute("SELECT 1 FROM sibling WHERE pc=? AND ps2=? AND confidence='refuted'", (pc, ps2)).fetchone():
                why.append('this pair was REFUTED before')
            why += paired_elsewhere(c, pc, ps2)
            if pc in seen_pc or ps2 in seen_ps2:
                why.append('a side appears twice in your pairs')
            seen_pc.add(pc)
            seen_ps2.add(ps2)
            e = corroborate(pc, ps2)
            p['_corr'] = e
            if not (e['order'] or e['score'] > 0 or slot_pair(p.get('method'), ev)):
                why.append('no objective support (not order-sandwiched, score 0) -- skip it, or name the vtable slot')
            if e['callee_conflict'] > e['callee_agree'] + 1:
                why.append('callee conflicts %d > agreements %d' % (e['callee_conflict'], e['callee_agree']))
            r = ('%s <-> %s: %s' % (h(pc), h(ps2), fmt_corr(e))) + (('  REFUSED: ' + '; '.join(why)) if why else '  OK')
            rep.append(r)
            if why:
                bad.append(r)
    elif role == 'verify':
        ids = {str(it['id']): it for it in t['items']}
        for k, v in (res.get('verdicts') or {}).items():
            it = ids.get(str(k))
            if not it:
                bad.append('#%s is not in this task' % k)
                continue
            vd, why_txt = v.get('verdict'), str(v.get('why', ''))
            why = []
            if vd not in ('confirmed', 'refuted', 'open'):
                why.append('verdict must be confirmed|refuted|open')
            if vd in ('confirmed', 'refuted') and not 20 <= len(why_txt) <= 200:
                why.append('why 20..200 chars')
            e = it.get('corr') or corroborate(it['pc'], it['ps2'])
            dup = paired_elsewhere(c, it['pc'], it['ps2'], it['id'])
            if vd == 'confirmed' and dup:
                why.append('cannot confirm: ' + '; '.join(dup))
            if vd == 'confirmed' and not (e['order'] or (e['score'] >= 2 and e['callee_conflict'] == 0)
                                          or it['method'] in ('vtable', 'rtti')):
                why.append('cannot confirm: needs order-sandwich, or score >= 2 with no callee conflict, or a vtable '
                           'slot pair (calibrated: anything weaker lets ~8% of same-file wrong pairs through) -> open')
            r = '#%s %s: %s%s' % (k, vd, fmt_corr(e), ('  REFUSED: ' + '; '.join(why)) if why else '  OK')
            rep.append(r)
            if why:
                bad.append(r)
    else:   # discover
        pk = os.path.join(ROOT, t['packet'])
        if not os.path.exists(pk):
            bad.append('packet %s not written' % t['packet'])
        else:
            text = open(pk, encoding='utf-8', errors='replace').read()
            items = [ITEM.match(l.strip()) for l in text.split('\n') if l.strip().startswith('- 0x')]
            malformed = [l for l in text.split('\n') if l.strip().startswith('- 0x') and not ITEM.match(l.strip())]
            good = [m for m in items if m]
            if len(text) > PACKET_MAX:
                bad.append('packet longer than %d chars: one line per item' % PACKET_MAX)
            if not good:
                bad.append('packet has no item lines (- 0xADDR | ATTESTED|INFERRED|UNIDENTIFIED | ...)')
            for l in malformed[:5]:
                bad.append('malformed item line: ' + l.strip()[:120])
            for m in good:
                if m.group(2) == 'ATTESTED' and 'evidence:' not in m.group(3):
                    bad.append('%s ATTESTED without an evidence: field' % m.group(1))
            cnt = {k: sum(1 for m in good if m.group(2) == k) for k in ('ATTESTED', 'INFERRED', 'UNIDENTIFIED')}
            rep.append('packet: %d items (%s)' % (len(good), ', '.join('%s %d' % kv for kv in cnt.items())))
            t['_counts'] = cnt
        for p in res.get('global_pairs') or []:
            try:
                pc, ps2 = int(str(p['pc']), 16), int(str(p['ps2']), 16)
            except (KeyError, ValueError):
                bad.append('global pair needs hex pc and ps2: %r' % p)
                continue
            kind = p.get('kind')
            sym = c.execute("SELECT kind FROM ps2_symbol WHERE addr=?", (ps2,)).fetchone()
            why = []
            if kind not in ('global', 'vtable'):
                why.append('kind global|vtable')
            if not sym or sym[0] not in ('data', 'vtable'):
                why.append('ps2 %s is not a data/vtable symbol' % h(ps2))
            if c.execute("SELECT 1 FROM sibling WHERE (pc=? OR ps2=?) AND kind=? AND confidence!='refuted'",
                         (pc, ps2, kind)).fetchone():
                why.append('a side is already paired')
            if not 20 <= len(str(p.get('evidence', ''))) <= 400:
                why.append('evidence 20..400 chars')
            r = 'global pair %s <-> %s%s' % (h(pc), h(ps2), ('  REFUSED: ' + '; '.join(why)) if why else '  OK')
            rep.append(r)
            if why:
                bad.append(r)
    c.close()
    return bad, rep


def record(t, res, T):
    """Submit's writes for these roles (only after validate() passed). Returns summary strings."""
    lr2 = os.path.join(HERE, 'lr2.py')
    out = []
    if t['role'] == 'sibling':
        for p in res.get('pairs') or []:
            ev = '%s [task %s; %s]' % (str(p['evidence'])[:250], t['id'], fmt_corr(p['_corr'])[:110])
            rc, o = T.py(lr2, 'sib-add', '--pc', p['pc'], '--ps2', p['ps2'], '--method', p['method'], '--evidence',
                         ev[:400], '--agent', t['agent'])
            out.append('%s<->%s %s' % (p['pc'], p['ps2'], (o.splitlines() or ['?'])[-1][:40]))
    elif t['role'] == 'verify':
        for k, v in (res.get('verdicts') or {}).items():
            if v['verdict'] == 'open':
                out.append('#%s open' % k)
                continue
            rc, o = T.py(lr2, 'sib-verify', str(k), v['verdict'], '--agent', t['agent'], '--evidence',
                         '%s [task %s]' % (v['why'][:170], t['id']))
            out.append('#%s %s' % (k, v['verdict'] if rc == 0 else 'REFUSED by lr2: ' + o[-80:]))
    else:
        for p in res.get('global_pairs') or []:
            rc, o = T.py(lr2, 'sib-add', '--kind', p['kind'], '--pc', p['pc'], '--ps2', p['ps2'], '--method', 'manual',
                         '--evidence', '%s [task %s]' % (str(p['evidence'])[:360], t['id']), '--agent', t['agent'])
            out.append('global %s<->%s %s' % (p['pc'], p['ps2'], (o.splitlines() or ['?'])[-1][:40]))
        cnt = t.get('_counts', {})
        name = os.path.splitext(os.path.basename(t['tu']))[0]
        T.py(os.path.join(HERE, 'journal.py'), 'open', 'disc-' + name, '%d items identified (%s), packet %s' % (
            sum(cnt.values()), ', '.join('%s %d' % kv for kv in cnt.items()), t['packet']))
        out.append('packet %s (%s)' % (t['packet'], ', '.join('%s %d' % kv for kv in cnt.items())))
    return out
