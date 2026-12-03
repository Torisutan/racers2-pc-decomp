#!/usr/bin/env python
"""Which class owns the vtable at a given .rdata address? And which class owns a shared ??_G?

WHY (t1019). Several scalar deleting destructors in this image are ICF folds serving many
classes, and the ledger records at least one - 0x0042f3a0 - with its owning class explicitly
UNDETERMINED. There is a direct test, and the notes already state it for `@88@` thunks:

    **A ??_G that RESTORES vtable V belongs to the class whose vtable is V.**

An MSVC scalar deleting destructor writes the class's own vptr back into the object before
freeing it, so the constant it stores names its owner even when the body is shared by ICF with
other classes whose destructors happen to be byte-identical.

So the question reduces to: which class's vtable lives at that address? This tool answers that
by reading the table's slots and asking which CLASS QUALIFIER dominates among the rowed ones -
a base-class method can appear in any derived table, but the derived class's own overrides only
appear in its own.

⛔ IT REPORTS A MAJORITY, NOT A PROOF. A thin derived class overriding two slots in a 40-slot
table will be outvoted by its base. Read the distribution the tool prints, not just the winner,
and prefer a class whose OWN methods appear over one that only contributes inherited ones.

Usage:
    python tools/vtable_owner.py --vtable 0x00531adc
    python tools/vtable_owner.py --hub 0x0044b3b0      # find the vptr it restores, then name it
"""
import argparse
import importlib.util
import json
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
PE = os.path.join(REPO, 'docs', 'reference', 'LR2', 'LEGO Racers 2.exe')
LEDGER = os.path.join(REPO, 'docs', 'evidence', '_audit', 'status.json')
TVA, TRO, TLEN = 0x00401000, 0x1000, 0x12DA08
SIZE = re.compile(r'^(?:0x)?([0-9A-Fa-f]{1,8})$')
QUAL = re.compile(r'^([A-Za-z_]\w*)::')


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def sections(pe):
    e = struct.unpack_from('<I', pe, 0x3C)[0]
    nsec = struct.unpack_from('<H', pe, e + 6)[0]
    opt = struct.unpack_from('<H', pe, e + 20)[0]
    base = struct.unpack_from('<I', pe, e + 24 + 28)[0]
    t = []
    for i in range(nsec):
        o = e + 24 + opt + i * 40
        nm = pe[o:o + 8].rstrip(b'\0').decode()
        vs, va, rs, ro = struct.unpack_from('<4I', pe, o + 8)
        t.append((nm, base + va, vs, ro, rs))
    return t


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--vtable')
    ap.add_argument('--hub')
    ap.add_argument('--siblings', help='find tables sharing two anchor slots and DIFF them')
    ap.add_argument('--refs', help='rowed .text functions that mention this .rdata address')
    ap.add_argument('--anchors-sweep', action='store_true',
                    help='probe EVERY live residue class for anchorability and rank them')
    ap.add_argument('--anchors', help='is this CLASS anchorable? list its rowed methods that '
                                      'actually occur in .rdata and solve them for one base')
    ap.add_argument('--abstract',
                    help='locate ONE class PC abstract table from its oracle __vt size')
    ap.add_argument('--abstract-sweep', action='store_true',
                    help='run the abstract-table route over every live residue class')
    ap.add_argument('--slots', type=int, default=48)
    args = ap.parse_args()

    pe = open(PE, 'rb').read()
    secs = sections(pe)
    rd = [s for s in secs if s[0] == '.rdata'][0]
    _n, rva, rvs, rro, _rs = rd
    st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']

    def ka(k):
        m = re.match(r'^(?:0x)?([0-9A-Fa-f]+)', k.split('#')[0])
        return int(m.group(1), 16) if m else None

    def psz(v):
        m = SIZE.match((v.get('pc_size') or '').strip())
        return int(m.group(1), 16) if m else 0

    byaddr = {}
    for k, v in st.items():
        byaddr.setdefault(ka(k), (v.get('ps2_name') or '').split(' [')[0].strip())

    def word(va):
        return struct.unpack_from('<I', pe, rro + (va - rva))[0]

    # ⛔⛔ PURE-VIRTUAL SLOTS ARE NOT 16-ALIGNED, SO THE ALIGNMENT FILTER TRUNCATED EVERY ABSTRACT
    # TABLE AT ITS FIRST PURE SLOT (t1038). MSVC fills a pure-virtual slot with `_purecall`, which
    # lives in the statically-linked CRT and is NOT 16-aligned - so `w % 16 == 0` rejected it and the
    # reader reported "table ends here". cCinematicGameInterface's 6-slot abstract table read as ONE
    # slot; the oracle says __vt 0x20 = 2 header words + 6 slots, and with purecall accepted it reads
    # exactly 6. This also explains why the t1031 hunt for a purecall signature found nothing: it was
    # scanning for 16-ALIGNED code pointers.
    # Detect it rather than hard-code: it is the most frequent non-16-aligned .text-range value in
    # .rdata by a wide margin (241 occurrences here; the runner-up is noise).
    _pc = {}
    for _off in range(0, rvs - 4, 4):
        _w = struct.unpack_from('<I', pe, rro + _off)[0]
        if TVA <= _w < TVA + TLEN and _w % 16:
            _pc[_w] = _pc.get(_w, 0) + 1
    PURECALL = max(_pc, key=_pc.get) if _pc and max(_pc.values()) >= 20 else None

    def is_slot(w):
        """A vtable slot: a 16-aligned .text pointer, OR the _purecall filler."""
        return (TVA <= w < TVA + TLEN and w % 16 == 0) or (PURECALL is not None and w == PURECALL)

    target = args.vtable
    if args.hub:
        a = int(args.hub, 16)
        n = 0
        for k, v in st.items():
            if ka(k) == a:
                n = psz(v)
        # the vptr constant is a `mov dword ptr [reg], imm32` -- find imm32 values that are
        # .rdata addresses inside the body. Read a bounded window; a ??_G is tiny.
        w = min(n or 0x40, 0x80)
        d = pe[TRO + (a - TVA):TRO + (a - TVA) + w]
        cand = []
        for i in range(len(d) - 4):
            x = struct.unpack_from('<I', d, i)[0]
            if rva <= x < rva + rvs and x % 4 == 0 and x not in cand:
                cand.append(x)
        out('hub 0x%08x (size 0x%x): .rdata constants in its body -> %s'
            % (a, n, ['0x%08x' % c for c in cand] or 'none'))
        if not cand:
            out('no vptr constant found -- this hub does not restore a vtable, so the test does '
                'not apply to it.')
            return 1
        target = '0x%08x' % cand[0]
        out('taking the first as the restored vptr: %s' % target)

    # ⛔ "HAS ROWED METHODS" IS NOT "HAS ANCHORS" (t1031). Anchoring a PC vtable needs rowed methods
    # that are VIRTUAL, i.e. that actually occur in .rdata. cSoundInterface has two byte-DONE rowed
    # methods and ZERO usable anchors -- a whole tick went into discovering that one query at a time.
    # probe_class() answers it directly, and implements the t1030 multi-anchor rule: every occurring
    # slot-mapped method must solve to ONE base.
    #
    # ⚠ THE SLOT MAP IS cObject-FAMILY ONLY. Outside that hierarchy the offsets are meaningless, so
    # disagreement is reported as a VERDICT ("not cObject-family, or one hit is in a derived table"),
    # never silently averaged away.
    #
    # ONE implementation, used by both --anchors and --anchors-sweep. Re-deriving it per mode is the
    # t988 trap.
    # ⛔⛔ t1033: TWO AGREEING ANCHORS DO NOT VALIDATE THE MAP. The first version applied the cObject
    # map unconditionally and declared cExplosionFireball / cExplosionHotFragments /
    # cExplosionScreenFlash ANCHORABLE with bases that are WRONG BY 0x28. cExplosionHotFragments was
    # the dangerous one: Render (+0x30) and RenderDirectly (+0x34) are ADJACENT IN BOTH MAPS, so both
    # anchors solved to the same wrong base and "2 method(s) agree" read as confirmation.
    #
    # ⭐ ANY TWO METHODS WHOSE RELATIVE SPACING IS THE SAME IN TWO MAPS WILL AGREE ON A WRONG BASE.
    # Agreement tests the arithmetic, not the hierarchy. So try EVERY map, and prefer the one with
    # MORE agreeing anchors; report the runner-up so a near-tie is visible rather than hidden.
    #
    # The cEffectRenderer family tell (memory, triple-validated 2026-08-06): methods are
    # Initialise/Update/Render/RenderDirectly/Shutdown with NO `*Object` suffix and NO destructor,
    # and slot 0 is Initialise, not a ??_G -- so the usual slot-0 coherence check is meaningless.
    SLOTMAPS = {
        'cObject': {'InitialiseObject': 0x10, 'UpdateObject': 0x18, 'ShutDownObject': 0x1c,
                    'Render': 0x30, 'RenderDirectly': 0x34, 'StoreSubFrameState': 0x04},
        'cEffectRenderer': {'Initialise': 0x00, 'Update': 0x04, 'Render': 0x08,
                            'RenderDirectly': 0x0c, 'Shutdown': 0x10},
    }
    _occ = {}

    _stores = {}

    def store_sites():
        """.rdata address -> every .text site whose bytes mention it (a vptr store is an IMMEDIATE,
        so this scan is UNALIGNED). Built once; used to falsify solved vtable bases."""
        if not _stores:
            tx = pe[TRO:TRO + TLEN]
            for off in range(len(tx) - 4):
                x = struct.unpack_from('<I', tx, off)[0]
                if rva <= x < rva + rvs and x % 4 == 0:
                    _stores.setdefault(x, []).append(TVA + off)
        return _stores

    def occurrences():
        if not _occ:
            for off in range(0, rvs - 4, 4):
                w = struct.unpack_from('<I', pe, rro + off)[0]
                if TVA <= w < TVA + TLEN:
                    _occ.setdefault(w, []).append(rva + off)
        return _occ

    def probe_class(cls):
        """(rows, per_method, bases, verdict, detail) for one class name."""
        occ = occurrences()
        rows = [(k, v) for k, v in st.items()
                if (v.get('ps2_name') or '').startswith(cls + '::')]
        if not rows:
            return rows, [], {}, 'NO-ROWS', 'no rowed methods at all'
        per, found = [], 0
        meths = []
        for k, v in sorted(rows, key=lambda t: t[0]):
            a, nm = ka(k), (v.get('ps2_name') or '')
            where = occ.get(a, [])
            meth = nm.split('::', 1)[1].split('(')[0] if '::' in nm else ''
            if where:
                found += 1
                meths.append((meth, where))
            per.append((nm, v.get('state'), where, None, meth))
        if not found:
            return rows, per, {}, 'NOT-ANCHORABLE', \
                '%d rowed, NONE in .rdata -- none is virtual on PC' % len(rows)

        # score every map: a map's anchors must all solve to ONE base
        scored = []
        for mapname, smap in SLOTMAPS.items():
            bases = {}
            for meth, where in meths:
                if meth in smap and len(where) == 1:
                    bases.setdefault(where[0] - smap[meth], []).append(meth)
            if not bases:
                continue
            best = max(bases.items(), key=lambda t: len(t[1]))
            scored.append((len(best[1]), mapname, best[0], best[1], len(bases)))
        scored.sort(reverse=True)
        if not scored:
            return rows, per, {}, 'PARTIAL', \
                '%d method(s) in .rdata but none slot-mapped -- use the t1009 window scan' % found
        n, mapname, base, ms, nbases = scored[0]
        for i, (nm, state, where, _b, meth) in enumerate(per):
            if meth in SLOTMAPS[mapname] and len(where) == 1:
                per[i] = (nm, state, where, where[0] - SLOTMAPS[mapname][meth], meth)
        runner = ''
        if len(scored) > 1:
            n2, m2, b2, _ms2, _ = scored[1]
            runner = '; runner-up %s base 0x%08x on %d' % (m2, b2, n2)
            if n2 == n:
                return rows, per, {base: ms}, 'AMBIGUOUS-MAP', \
                    'two maps tie at %d anchor(s): %s 0x%08x vs %s 0x%08x -- READ A SLOT to decide' \
                    % (n, mapname, base, m2, b2)
        if nbases > 1:
            return rows, per, {base: ms}, 'DISAGREE', \
                '%s map: anchors solve to %d different bases' % (mapname, nbases)
        return rows, per, {base: ms}, 'ANCHORABLE', \
            '%s map, %d method(s) agree on base 0x%08x (%s)%s' \
            % (mapname, n, base, ', '.join(ms), runner)

    # ── ABSTRACT-BASE ROUTE (t1040) ──────────────────────────────────────────────────────────────
    # ⭐ NOT-ANCHORABLE IS NOT UNREACHABLE. --anchors asks "do this class's ROWED methods occur in
    # .rdata", which is the right question for the anchor route and says nothing about a class whose
    # methods are mostly PURE. t1039 closed Sound Engine.cpp -- verdict NOT-ANCHORABLE at t1032 --
    # through a completely orthogonal route: an abstract base's PC table is {a few real slots then a
    # RUN OF _purecall}, and its length must equal the oracle __vt's.
    #
    # This finds a class's PC table from its ORACLE __vt SIZE ALONE, needing no rowed method at all.
    VT = re.compile(r'^\s+([0-9A-F]{8})\s+([0-9A-F]{8})\s+\.vtables\s+(.+?)::__vt\t', re.M)

    def oracle_vtables():
        raw = open(os.path.join(REPO, 'docs', 'reference', 'LR2.MAP'),
                   'rb').read().decode('latin-1', 'replace')
        return {m.group(3).strip(): (int(m.group(2), 16), int(m.group(1), 16))
                for m in VT.finditer(raw)}

    def purecall_runs():
        runs, start, n = [], None, 0
        for off in range(0, rvs - 4, 4):
            w = struct.unpack_from('<I', pe, rro + off)[0]
            if PURECALL is not None and w == PURECALL:
                if start is None:
                    start, n = rva + off, 0
                n += 1
            elif start is not None:
                runs.append((start, n))
                start = None
        if start is not None:
            runs.append((start, n))
        return runs

    ELF = os.path.join(REPO, 'docs', 'reference', 'LR2', 'SLES_504.43')
    _elf = {}

    def ps2_vt_mask(vtaddr, nslots):
        """The PS2 __vt's own NULL/non-null pattern: True where the slot is PURE (null).

        ⭐⭐ THE SIZE ALONE IS UNDER-CONSTRAINED (t1040). Knowing a table has 42 slots says nothing
        about WHICH are pure, so matching on size + "tail is purecall" accepted carved windows and
        false-positived on concrete classes. The PS2 table already carries the answer: EGCS leaves a
        pure slot NULL. Matching the PC table against that MASK is what I did by hand at t1038/t1039,
        and it is a far stronger constraint than any length or ratio heuristic.
        """
        if not _elf:
            b = open(ELF, 'rb').read()
            ph = struct.unpack_from('<I', b, 28)[0]
            ps = struct.unpack_from('<H', b, 42)[0]
            pn = struct.unpack_from('<H', b, 44)[0]
            for i in range(pn):
                t, o, v, _p, f, _m = struct.unpack_from('<6I', b, ph + i * ps)
                if t == 1 and f:
                    _elf['b'], _elf['o'], _elf['v'], _elf['f'] = b, o, v, f
                    break
        b, o, v, f = _elf['b'], _elf['o'], _elf['v'], _elf['f']
        off = o + (vtaddr - v)
        if not (o <= off and off + (nslots + 2) * 4 <= o + f):
            return None
        w = struct.unpack_from('<%dI' % (nslots + 2), b, off)
        return [x == 0 for x in w[2:]]      # skip the two EGCS header words

    def find_abstract(cls, vtsize, runs, vtaddr):
        """PC tables whose length equals the oracle's slot count and whose TAIL is purecall.

        ⛔⛔ THE FIRST VERSION WAS A PLAUSIBLE-WINDOW GENERATOR (t1040). With `want` slots and any
        purecall run of length L, it accepted a lead of `want - L` REAL slots - so a single stray
        purecall matched almost any 20-slot window. It reported the WRONG table for cSoundEffect and
        gave false positives for cWaterFall and cSteamPoint, which are concrete cObject-family
        classes with no pure slots at all. Two constraints fix it:

          (1) THE TABLE MUST **END** EXACTLY THERE. slot[want] must NOT be a valid slot. A real
              vtable is followed by data (a float pool, a string, the next table's referenced start);
              a window carved out of a longer table is not. This alone kills most false positives.
          (2) AN ABSTRACT BASE IS MOSTLY PURE. Require pure >= half the slots. A class with 19 real
              slots and 1 pure is not what this route is for, and admitting it is how the wrong
              cSoundEffect candidate (6 real + 10 pure was accepted over the true 1 real + 15) won.

        Candidates are returned sorted by purecall count DESCENDING so the most-abstract reading is
        first and ties are visible, rather than whichever run the scan happened to reach first.
        """
        want = vtsize // 4 - 2          # EGCS __vt = 2 header words + N slots
        mask = ps2_vt_mask(vtaddr, want)
        if mask is None or not any(mask):
            return want, []             # not abstract on PS2 -> this route does not apply
        npure = sum(mask)
        hits = []
        for s, ln in runs:
            if ln > npure:
                continue
            for lead in range(0, want):
                base = s - lead * 4
                if base < rva:
                    continue
                sl = []
                for i in range(want):
                    a = base + i * 4
                    if not (rva <= a < rva + rvs):
                        break
                    w = word(a)
                    if not is_slot(w):
                        break
                    sl.append(w)
                if len(sl) != want:
                    continue
                if [x == PURECALL for x in sl] != mask:
                    continue            # the PURE PATTERN must match slot for slot
                end = base + want * 4
                if rva <= end < rva + rvs and is_slot(word(end)):
                    continue            # a real table ends here; a carved window does not
                if (base, want, want - npure) not in hits:
                    hits.append((base, want, want - npure))
                break
        hits.sort(key=lambda h: h[1] - h[2], reverse=True)
        return want, hits

    if args.abstract or args.abstract_sweep:
        if PURECALL is None:
            out('no _purecall filler detected -- this route needs it.')
            return 1
        vts = oracle_vtables()
        runs = purecall_runs()
        out('oracle .vtables symbols: %d   _purecall 0x%08x   purecall runs: %d'
            % (len(vts), PURECALL, len(runs)))
        if args.abstract:
            names = [args.abstract]
        else:
            spec = importlib.util.spec_from_file_location(
                'pick_residue', os.path.join(HERE, 'pick_residue.py'))
            pr = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(pr)
            g = pr.load_compiland_set()
            permap = pr.text_rows(open(g['MAP'], 'rb').read().decode('latin-1', 'replace'))
            excluded = dict(g['PS2_ONLY_COMPILANDS'])
            excluded.update(pr.T963_PS2_ONLY)
            names, seen = [], set()
            for comp, ents in permap.items():
                if comp in excluded:
                    continue
                for a, s, n in ents:
                    if s <= 8 or not pr.disposition(g, a, s, n):
                        continue
                    c = n.split('::', 1)[0] if '::' in n else None
                    if c and c not in seen:
                        seen.add(c)
                        names.append(c)
            out('live residue classes: %d\n' % len(names))
        found = 0
        for cls in sorted(names):
            if cls not in vts:
                if args.abstract:
                    out('%s: NO __vt in LR2.MAP -- not a virtual class, route does not apply.' % cls)
                continue
            want, hits = find_abstract(cls, vts[cls][0], runs, vts[cls][1])
            if hits:
                found += 1
                for base, n, lead in hits:
                    out('   %-28s __vt 0x%-4x -> %d slots | PC table 0x%08x (%d real + %d purecall)'
                        % (cls, vts[cls][0], want, base, lead, n - lead))
                    out('        slot 0 = 0x%08x  %s'
                        % (word(base), byaddr.get(word(base)) or 'UNROWED'))
            elif args.abstract:
                out('%s: __vt 0x%x = %d slots, no PC table matching the PS2 pure-slot mask.'
                    % (cls, vts[cls][0], want))
        if args.abstract_sweep:
            out('\nVERDICT: %d residue class(es) have an abstract PC table locatable by this route.'
                % found)
        return 0

    if args.anchors:
        cls = args.anchors
        rows, per, bases, verdict, detail = probe_class(cls)
        out('%s: %d rowed method(s) in the ledger' % (cls, len(rows)))
        for nm, state, where, b, _m in per:
            tag = '  -> base 0x%08x' % b if b else ''
            out('   %-52s %-13s %s%s'
                % (nm[:52], state, ['0x%08x' % x for x in where] or 'NOT IN .rdata', tag))
        out('\nVERDICT: %s -- %s' % (verdict, detail))
        return 0

    if args.anchors_sweep:
        # Turn the readiness check into the thing that PICKS the target.
        spec = importlib.util.spec_from_file_location(
            'pick_residue', os.path.join(HERE, 'pick_residue.py'))
        pr = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(pr)
        g = pr.load_compiland_set()
        permap = pr.text_rows(open(g['MAP'], 'rb').read().decode('latin-1', 'replace'))
        excluded = dict(g['PS2_ONLY_COMPILANDS'])
        excluded.update(pr.T963_PS2_ONLY)
        live = []
        for comp, ents in permap.items():
            if comp in excluded:
                continue
            for a, s, n in ents:
                if s <= 8 or not pr.disposition(g, a, s, n):
                    continue
                live.append((comp, n))
        out('live residue entries: %d' % len(live))
        seen, buckets = {}, {}
        for comp, n in live:
            cls = n.split('::', 1)[0] if '::' in n else None
            if not cls or cls in seen:
                continue
            _r, _p, bases, verdict, detail = probe_class(cls)
            seen[cls] = (comp, verdict, detail, bases)
            buckets.setdefault(verdict, []).append(cls)
        out('distinct residue classes probed: %d\n' % len(seen))
        order = ['ANCHORABLE', 'PARTIAL', 'DISAGREE', 'AMBIGUOUS-MAP', 'NOT-ANCHORABLE', 'NO-ROWS']
        for v in order:
            names = buckets.get(v, [])
            out('=== %-15s %d ===' % (v, len(names)))
            for cls in sorted(names):
                comp, _v, detail, bases = seen[cls]
                # ⭐ t1033/t1034 FALSIFICATION: a real vtable base is STORED by something. A solved
                # base with ZERO .text storing sites is not a table start -- that is how the wrong
                # cEffectRenderer bases were disproved. Run it on every solved base, always.
                mark = ''
                if bases:
                    b = list(bases)[0]
                    n = len(store_sites().get(b, []))
                    mark = '  [stores=%d]%s' % (n, '  <== ZERO, BASE IS SUSPECT' if n == 0 else '')
                out('   %-30s %-26s %s%s' % (cls, comp[:26], detail[:52], mark))
            out('')
        return 0

    if args.refs:
        # A vtable with no distinctive slot cannot be named from its contents. But whoever
        # STORES the vptr is the class's constructor, and that function is usually rowed --
        # so the reference site carries the name the table itself withholds.
        # Identity still comes from the LEDGER ROW, never from the bytes; the byte scan only
        # locates the site.
        want = int(args.refs, 16)
        rows = sorted((ka(k), (v.get('ps2_name') or '').split(' [')[0].strip(), psz(v))
                      for k, v in st.items() if ka(k) is not None)
        tx = pe[TRO:TRO + TLEN]
        sites = []
        for off in range(len(tx) - 4):
            if struct.unpack_from('<I', tx, off)[0] == want:
                sites.append(TVA + off)
        out('0x%08x is mentioned at %d .text site(s)' % (want, len(sites)))
        for s in sites:
            owner = None
            for a, nm, n in rows:
                if a <= s < a + max(n, 1):
                    owner = (a, nm)
                    break
            out('   site 0x%08x  ->  %s' % (
                s, ('0x%08x %s' % (owner[0], owner[1] or 'ROWED-BUT-UNNAMED')) if owner
                else 'NO ROW COVERS THIS SITE'))
        return 0

    if not target and not args.siblings:
        out(__doc__)
        return 1

    # ---- table boundaries -------------------------------------------------------------
    # ⛔ A NON-CODE-POINTER IS NOT THE ONLY WAY A VTABLE ENDS. MSVC lays an MI class's two
    # tables back to back, so "read until the words stop looking like code" silently MERGES
    # them and shifts every slot index after the join. That happened on the first run of the
    # sibling scan here: 0x00530880 read as "40 slots" when the primary table starts at
    # 0x005308d0, exactly 20 slots in.
    #
    # The principled bound: EVERY vtable is referenced by something (a ctor's vptr store, a
    # ??_G's restore, or another table). So collect every 4-aligned .rdata address that the
    # image points at, and end a table at the next referenced address after its start.
    # A vptr store puts the table address in an instruction IMMEDIATE, which is NOT 4-aligned
    # in the file -- an aligned-only scan misses it, and the 20-slot boundary above was missed
    # for exactly that reason. So .text is scanned unaligned and .rdata/.data aligned.
    referenced = set()
    for off in range(0, len(pe) - 4, 4):
        x = struct.unpack_from('<I', pe, off)[0]
        if rva <= x < rva + rvs and x % 4 == 0:
            referenced.add(x)
    tx = pe[TRO:TRO + TLEN]
    for off in range(len(tx) - 4):
        x = struct.unpack_from('<I', tx, off)[0]
        if rva <= x < rva + rvs and x % 4 == 0:
            referenced.add(x)

    def read_table(v0, limit):
        """Slots of the table at v0: stops at a non-code-pointer OR at the next table start."""
        sl = []
        for i in range(limit):
            a = v0 + i * 4
            if not (rva <= a < rva + rvs):
                break
            if i and a in referenced:
                break                       # another table starts here
            w = word(a)
            if not is_slot(w):
                break
            sl.append(w)
        return sl

    if args.siblings:
        # THE DECISIVE TEST FOR BASE-vs-DERIVED, and the reason this mode exists.
        # A derived class that overrides ONE method has a vtable IDENTICAL to its base's
        # except in that one slot. The majority tally cannot tell them apart - the base wins
        # every count. But laying the two tables side by side does: the slot that DIFFERS is
        # the override, and the table holding the derived name is the derived class's.
        v0 = int(args.siblings, 16)
        me = read_table(v0, args.slots)
        if len(me) < 4:
            out('table 0x%08x has only %d slots -- too short to anchor a sibling search.'
                % (v0, len(me)))
            return 1
        # ⛔ TWO ANCHOR SLOTS IS NOT ENOUGH IF THE ANCHORS ARE FOLD HUBS. The first version of
        # this picked slots 10 and 11 by position; both held 0x004038d0, the image-wide shared
        # "bare ret" stub, so BOTH anchors matched ~300 tables and the scan was worthless.
        # Anchors must be DISCRIMINATING: pick the two slots whose targets occur least often
        # across .rdata, and report that rarity so the reader can judge the scan's strength.
        freq = {}
        for off in range(0, rvs - 4, 4):
            freq[word(rva + off)] = freq.get(word(rva + off), 0) + 1
        order = sorted(range(len(me)), key=lambda i: (freq.get(me[i], 0), i))
        ai, bi = order[0], order[1]
        out('anchors (rarest slots): slot %d -> 0x%08x x%d, slot %d -> 0x%08x x%d '
            '(table 0x%08x, %d slots)'
            % (ai, me[ai], freq.get(me[ai], 0), bi, me[bi], freq.get(me[bi], 0), v0, len(me)))
        if freq.get(me[ai], 0) > 8 or freq.get(me[bi], 0) > 8:
            out('⚠ both anchors are common -- this table has no distinctive slot, so the '
                'sibling scan below is WEAK.')
        hits = []
        for off in range(0, rvs - 4, 4):
            a = rva + off - ai * 4
            if word(rva + off) != me[ai]:
                continue
            b = a + bi * 4
            if rva <= b < rva + rvs and word(b) == me[bi]:
                hits.append(a)
        out('tables sharing BOTH anchors: %s' % ['0x%08x' % h for h in hits])
        if len(hits) < 2:
            out('no sibling found -- the diff test does not apply.')
            return 0
        for h in hits:
            if h == v0:
                continue
            other = read_table(h, args.slots)
            n = min(len(me), len(other))
            diffs = [i for i in range(n) if me[i] != other[i]]
            out('\n0x%08x (%d slots) vs 0x%08x (%d slots): %d differing slots in the common %d'
                % (v0, len(me), h, len(other), len(diffs), n))
            for i in diffs:
                out('   slot %-2d  0x%08x %-46s | 0x%08x %s'
                    % (i, me[i], (byaddr.get(me[i]) or 'UNROWED')[:46],
                       other[i], (byaddr.get(other[i]) or 'UNROWED')[:46]))
            if not diffs:
                out('   IDENTICAL in the common prefix -- these are ICF-folded or one is a '
                    'truncated view; the diff test cannot separate them.')
        return 0

    v0 = int(target, 16)
    out('\nvtable at %s -- reading up to %d slots:' % (target, args.slots))
    from collections import Counter
    tally, own = Counter(), Counter()
    shown = 0
    for i in range(args.slots):
        a = v0 + i * 4
        if not (rva <= a < rva + rvs):
            break
        w = word(a)
        if not is_slot(w):
            out('   slot %-2d 0x%08x -> 0x%08x  (not a code pointer -- table ends here)' % (i, a, w))
            break
        nm = byaddr.get(w)
        if nm:
            m = QUAL.match(nm)
            if m:
                tally[m.group(1)] += 1
        if shown < args.slots:   # t1045: was a hard 16 -- it made a 22-slot table LOOK like it
                                 # ended at 16, which is exactly the wrong thing for a reader to
                                 # imply. Honour --slots instead.
            out('   slot %-2d 0x%08x -> 0x%08x  %s' % (i, a, w, (nm or 'UNROWED')[:52]))
            shown += 1
    out('\nclass qualifiers among rowed slots: %s' % (tally.most_common(8) or 'none'))
    if tally:
        out('MAJORITY: %s' % tally.most_common(1)[0][0])
        out('NOT A PROOF -- a base class outvotes a thin derived one. Prefer the class whose OWN '
            'overrides appear here over one contributing only inherited methods.')
    return 0


if __name__ == '__main__':
    sys.exit(main())
