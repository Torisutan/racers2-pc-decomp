#!/usr/bin/env python3
"""audit_no_asm_raw.py - ratchet for the NO ASM / NO RAW rule (user rule 27.11.2026, see AGENTS.md).

Scans src/ and include/ (*.c *.cpp *.h *.hpp *.inl) for
  ASM      __asm / _asm blocks, _emit / __emit, __declspec(naked)
  ADDR     hard-coded absolute image addresses used as pointers: (T*)0x004xxxxx..0x007xxxxx,
           reinterpret_cast<...>(0x...), *(T*)0x...
  OFFSET   raw offset pointer arithmetic: (char*)p + N, (unsigned char*)p + N, (BYTE*)p + N, (int)p + N,
           and this/self reinterpreted as a primitive array: (int *)this, (char *)self
  CHARARITH byte arithmetic on any char*-cast pointer expression
  ADDRLIT  a bare int-literal image address (0x00400000..0x006fffff) in code            (P4, 17.12.2026)
  RAWCAST  primitive-pointer cast of a non-this operand (*o, &x, f()) plus/minus an offset (P4, 17.12.2026)
Comments are stripped first. Vendored code (src/crt, src/vendor*, paths containing 'ogg'/'vorbis') is
reported separately and does not gate (statically linked third-party code is an accepted floor).

  python tools/audit_no_asm_raw.py                  summary vs baseline, exit 1 if anything increased
  python tools/audit_no_asm_raw.py --list [--src F] list findings (file:line kind text)
  python tools/audit_no_asm_raw.py --write-baseline (re)write docs/evidence/_audit/no_asm_raw_baseline.json
                                                    - only to LOWER the baseline after a cleanup
"""
import argparse, json, os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BASE = os.path.join(ROOT, 'docs', 'evidence', '_audit', 'no_asm_raw_baseline.json')
EXT = ('.c', '.cpp', '.h', '.hpp', '.inl')
PATTERNS = {
    'ASM': re.compile(r'\b(__asm|_asm)\b|\b_{1,2}emit\b|__declspec\s*\(\s*naked\s*\)'),
    'ADDR': re.compile(r'\(\s*[\w:<>\s]+\*+\s*\)\s*0x0*[4-7][0-9A-Fa-f]{5}\b'
                       r'|reinterpret_cast\s*<[^>]+>\s*\(\s*0x[0-9A-Fa-f]{6,8}\s*\)'),
    # The star is optional only for POINTER-SIZED integer casts ((int)p + N). A cast to a 1-byte scalar,
    # (unsigned char)(b + 0x7f), truncates -- it can never carry an address, so it is byte arithmetic,
    # not a raw offset (false positive fixed 10.12.2026: OverlayTextures LoadPlayerFace UV maths).
    'OFFSET': re.compile(r'(?:\(\s*(?:unsigned\s+)?(?:char|BYTE|u8|uint8_t|int|unsigned|DWORD)\s*\*\s*\)'
                         r'|\(\s*(?:unsigned\s+)?(?:int|unsigned|DWORD)\s*\))\s*'
                         r'\(?\s*\w+(?:->\w+)*\s*\)?\s*\+\s*(?:0x[0-9A-Fa-f]+|\d+)\b'
                         # this/self reinterpreted as a primitive array: (int *)this, (char*)self ...
                         r'|\(\s*(?:unsigned\s+)?(?:char|int|short|float|BYTE|WORD|DWORD|u8|u16|u32)\s*\*+\s*\)\s*\(?\s*(?:this|self)\b'),
    # Byte arithmetic on ANY char*-cast pointer expression, not just `this + K`: `(char *)p->m_arr + i * 0x14`,
    # `(char *)obj + n`. Added 03.12.2026 (user-approved baseline raise, open item raw-audit-charcast-ratchet):
    # OFFSET missed these, so UpdateBox 0x4d8300 was harvested as raw-free. Counted only where OFFSET did
    # not already fire on the line (see scan), so no line is counted twice.
    # NARROWED 17.12.2026 (owner ruling): only a LITERAL offset or a LITERAL element size counts --
    # `(char *)p + 0x58`, `(char *)p->m_arr + i * 0x14`. Those stand in for a member / typed array the class
    # should model. A RUNTIME offset (`+ stride`, `+ stride * idx`, `+ size`) is a pool or vertex stream of
    # runtime element size: no member exists to model, the PS2 twins step the same way, so it is not raw
    # (same split as RAWCAST). Every pre-narrowing hit (8) was runtime-only.
    'CHARARITH': re.compile(r'\(\s*(?:const\s+)?(?:unsigned\s+)?char\s*\*\s*\)\s*\(?\s*\**[A-Za-z_][\w.\[\]]*'
                            r'(?:->[\w.\[\]]+)*\s*\)?\s*[+-]\s*'
                            r'(?:(?:0x[0-9A-Fa-f]+|\d+)\b(?!\s*\*\s*[A-Za-z_(])'          # + 0x58
                            r'|[^;,]*?\*\s*(?:0x[0-9A-Fa-f]+|\d+)\b'                       # + i * 0x14
                            r'|(?:0x[0-9A-Fa-f]+|\d+)\s*\*)'),                             # + 0x14 * i
    # P4 (owner ruling 17.12.2026, open items ratchet-addr-lit / raw-audit-gap). Counted only where none of the
    # patterns above fired on the line (see scan), so the widening adds hits without re-counting old ones.
    # ADDRLIT: a bare integer image address in CODE (comments are stripped first, so `// 0x004b3540` is fine):
    # 0x00400000..0x006fffff written as an int is a hard-coded address however it is used.
    'ADDRLIT': re.compile(r'(?<![\w.])0x0{0,2}[4-6][0-9A-Fa-f]{5}\b'),
    # RAWCAST: offset arithmetic on a reinterpreted pointer the older patterns miss -- a cast to a primitive
    # pointer of any width (short/WORD/float/long/u16/u32/...) applied to a NON-this operand that may be
    # dereferenced (*o), address-taken (&x) or a call result (f(), p->g()), followed by +/- an offset.
    'RAWCAST': re.compile(r'\(\s*(?:const\s+)?(?:unsigned\s+|signed\s+)?'
                          r'(?:char|short|int|long|float|double|BYTE|WORD|DWORD|u8|u16|u32|uint8_t|uint16_t|uint32_t)'
                          r'\s*\*+\s*\)\s*\(?\s*[&*]*\s*(?!this\b|self\b)[A-Za-z_]\w*'
                          r'(?:\s*\([^()]*\))?(?:(?:->|\.)\w+(?:\s*\([^()]*\))?|\[[^\]]*\])*\s*\)?\s*[+-]\s*'
                          # a LITERAL offset only: a runtime offset (vertex stride, descriptor field) is data;
                          # a constant one is a field the class should model.
                          r'(?:0x[0-9A-Fa-f]+|\d+)\b(?!\s*[*\[])'),
}
LATE_KINDS = ('ADDRLIT', 'RAWCAST')
VENDORED = re.compile(r'(^|/)(src/crt|src/vendor[^/]*)(/|$)|ogg|vorbis', re.I)
# USER-APPROVED asm exceptions: dev-attested helpers whose PC body IS inline asm. Each entry names its
# ruling. Skipped by the scan (so the ratchet and rematch_rows/demote_asm_raw never see them), so a call
# to the helper is a call to dev source, not a MACRO-ASM hit. Add nothing here without a user ruling.
APPROVED_ASM = {
    'include/FloatToInt.h': '06.12.2026 user OK: LR2.MAP FloatToInt__Ff multidef header inline (fld/fistp)',
    'include/FMemcpy.h': '07.12.2026 user OK: LR2.MAP fmemcpy__FPvPCvi multidef header inline (jecxz-guarded rep movsd/movsb)',
    'include/FMemset.h': '15.12.2026 user OK: LR2.MAP fmemset__FPvii multidef header inline (jecxz-guarded rep stosd/stosb)',
    'include/ScSphereCopy.h': '22.12.2026 user OK ("if evidence points, yes"): scSphere::operator=, five-dword rep movsd (PC 0x004f96d6)',
    'include/DebugBreak.h': '23.12.2026 user OK (int3-break-helper): bare int 3 after a failed check, five sound engine functions only',
    'include/FMemclear.h': '17.12.2026 user OK: LR2.MAP fmemclear__FPvi multidef header inline (jecxz-guarded rep stosd/stosb, zero fill)',
}

# USER-APPROVED asm inside NAMED FUNCTIONS of a normal source file: {file: (text the block must contain, functions)},
# with further (text, functions) pairs behind the first if the file has more than one ruling.
# Only an __asm block with that text, in one of those functions, is skipped; everything else in the file is judged.
APPROVED_ASM_FUNCS = {
    # 22.12.2026 user OK ("do it, asm helper?"): the x86 cycle counter has no C++ form in VC6 (rdtsc-asm-timer)
    # 23.12.2026 user OK ("1. yes"): the float loop that the constructor times (timer-ctor-asm-loop)
    'src/timing/Timing.cpp': ('rdtsc', ('ReadTSC', 'cMDTimer::StartTiming', 'cMDTimer::StopTiming'),
                              'fmul', ('cMDTimer::cMDTimer',)),
    # 22.12.2026 user OK (journal wave15-offers): the 16-dword matrix copy of PC 0x004de110 (commit-world-matrix-asm)
    'src/render/Rendering.cpp': ('movsd', ('cPS2Renderer::SetNoWorldMatrix',),
                                 'fxch', ('cPS2Renderer::TransformVector',)),
    # 23.12.2026 owner OK (journal assembler-rows): per function, all evidence points to asm
    'src/sound/StreamingMusic.cpp': ('movzx', ('cStreamingMusic::DecodeBlock',)),
    'src/sound/SoundOutputStereo.cpp': ('faddp', ('SoundDot',)),
    'src/platform/PlatformSpecificAccelerator.cpp': ('imul', ('cPCPlatformSpecificAccelerator::SkeletalPreRender',)),
    'src/viz/VisualizationObjectsInternal.cpp': ('movsd', ('VizCubeGeneric',)),
    'src/platform/FPUControl.cpp': ('finit', ('FPUSetLowPrecisionMode',), 'fstcw', ('FPUSaveState',), 'fldcw', ('FPURestoreState',)),
    'src/debug/DebugHandling.cpp': ('int', ('__break',)),
    # 24.12.2026 owner OK ("yes to both"): the two pixel loops of PrepareBitmap (prepare-bitmap-asm)
    'src/render/PCTextures.cpp': ('movzx', ('cPS2Renderer::CopyBitmap',),
                                  'sub', ('cPS2Renderer::PrepareBitmap',)),
    # 25.12.2026 lead decision, delegated by the owner ("do what you would suggest, evidence based"): the two pixel loops of DoRenderSample (movie-sample-asm)
    'src/video/MovieTextureRenderer.cpp': ('movzx', ('CTextureRenderer::DoRenderSample',), 'dec', ('CTextureRenderer::DoRenderSample',)),
    # 23./24.12.2026 owner OK per function (journal assembler-rows): row sums, vertices and the strip without holes
    'src/render/TerrainRendering.cpp': ('fxch', ('cPS2Renderer::AddTerrainGrid',), 'movzx', ('cPS2Renderer::AddTerrainGrid',),
                                        # 24.12.2026 owner OK ("do the asm if the evidence is there"): render-terrain-asm
                                        'fxch', ('cPS2Renderer::RenderTerrain',),
                                        'shr', ('SetLayerColour', 'SetLayerAlpha')),
}


def blank_approved(rel, text):
    """`text` of file `rel` with its approved __asm blocks blanked; length and line numbers stay the same."""
    entry = APPROVED_ASM_FUNCS.get(rel.replace('\\', '/'), ())
    for need, name in [(n, f) for n, names in zip(entry[::2], entry[1::2]) for f in names]:
        # a constructor has no return type in front of its name
        for m in re.finditer(r'^(?:\w[^\n;{}()]*?(?<![\w:]))?' + re.escape(name) + r'\s*\([^;{}]*\)\s*\{', text, re.M):
            depth, end = 1, m.end()
            while end < len(text) and depth:
                depth += {'{': 1, '}': -1}.get(text[end], 0)
                end += 1
            body = re.sub(r'__asm\s*\{[^{}]*\}',
                          lambda b: re.sub(r'[^\n]', ' ', b.group(0)) if re.search(r'\b' + need + r'\b', b.group(0)) else b.group(0),
                          text[m.end():end])
            text = text[:m.end()] + body + text[end:]
    return text


def _is_addr(lit):
    # A power of two is a flag bit (m_objControl |= 0x400000) and a whole-MB value is a size
    # (GetMemoryHigh(0x400000)); neither is an image address.
    v = int(lit, 16)
    return not (v & (v - 1) == 0 or v % 0x100000 == 0)


def strip_comments(t):
    t = re.sub(r'/\*.*?\*/', lambda m: '\n' * m.group(0).count('\n'), t, flags=re.S)
    return re.sub(r'//[^\n]*', '', t)


def line_kinds(line):
    """The finding kinds ONE comment-stripped line counts as. Single source for every tool that judges
    raw-ness (scan, demote_asm_raw, rematch_rows): use this, never PATTERNS directly, or the filters
    below (CHARARITH/late-kind de-duplication, ADDRLIT's flag-bit/size exclusion) drift apart."""
    kinds = []
    for k, rx in PATTERNS.items():
        if k == 'CHARARITH' and PATTERNS['OFFSET'].search(line):
            continue
        if k in LATE_KINDS and any(PATTERNS[o].search(line) for o in PATTERNS if o not in LATE_KINDS):
            continue
        if k == 'RAWCAST' and PATTERNS['ADDRLIT'].search(line):
            continue
        if k == 'ADDRLIT':
            if any(_is_addr(m.group(0)) for m in rx.finditer(line)):
                kinds.append(k)
            continue
        if rx.search(line):
            kinds.append(k)
    return kinds


def scan(paths):
    out = []
    for top in paths:
        for dp, dn, fn in os.walk(top):
            dn[:] = [d for d in dn if d not in ('goldens', '__pycache__')]
            for f in fn:
                if not f.lower().endswith(EXT):
                    continue
                p = os.path.join(dp, f)
                rel = os.path.relpath(p, ROOT).replace('\\', '/')
                if rel in APPROVED_ASM:
                    continue
                try:
                    t = blank_approved(rel, strip_comments(open(p, encoding='utf-8', errors='replace').read()))
                except OSError:
                    continue
                for i, line in enumerate(t.split('\n'), 1):
                    for k in line_kinds(line):
                        out.append((rel, i, k, line.strip()[:120]))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--list', action='store_true')
    ap.add_argument('--src', help='restrict to one file (repo-relative)')
    ap.add_argument('--write-baseline', action='store_true')
    a = ap.parse_args()
    finds = scan([os.path.join(ROOT, 'src'), os.path.join(ROOT, 'include')])
    if a.src:
        want = a.src.replace('\\', '/')
        finds = [x for x in finds if x[0] == want]
    counts = {}
    for rel, _, k, _ in finds:
        counts.setdefault(rel, {}).setdefault(k, 0)
        counts[rel][k] += 1
    if a.list:
        for rel, i, k, txt in finds:
            print(f'{rel}:{i}: {k:6} {"(vendored) " if VENDORED.search(rel) else ""}{txt}')
    tot = {k: 0 for k in PATTERNS}
    vend = {k: 0 for k in PATTERNS}
    for rel, c in counts.items():
        for k, n in c.items():
            (vend if VENDORED.search(rel) else tot)[k] += n
    print(f'NO-ASM/RAW: game code {tot}  files={sum(1 for r in counts if not VENDORED.search(r))} | vendored {vend}')
    if a.write_baseline:
        if a.src:
            raise SystemExit('--write-baseline needs the full scan (no --src)')
        json.dump({'note': 'ratchet baseline for tools/audit_no_asm_raw.py - counts may only go DOWN',
                   'counts': counts}, open(BASE, 'w', encoding='utf-8'), indent=1, sort_keys=True)
        print(f'baseline written: {os.path.relpath(BASE, ROOT)}')
        try:
            sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
            import journal
            tk = {}
            for per in counts.values():
                for k, v in per.items():
                    tk[k] = tk.get(k, 0) + v
            journal.add('ratchet', 'raw baseline lowered/written: ' + ' · '.join(f'{k} {v}' for k, v in sorted(tk.items())))
        except Exception as e:
            print(f'journal: {e}')
        return 0
    if not os.path.exists(BASE):
        print('no baseline yet (run --write-baseline once)')
        return 0
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import user_rulings
    bad = user_rulings.check()
    if bad:
        user_rulings.report(bad)
        return 1
    base = json.load(open(BASE, encoding='utf-8'))['counts']
    worse = []
    for rel, c in counts.items():
        if VENDORED.search(rel):
            continue
        for k, n in c.items():
            b = base.get(rel, {}).get(k, 0)
            if n > b:
                worse.append(f'{rel} {k} {b}->{n}')
    if worse:
        print('RATCHET FAIL (new asm/raw constructs):')
        for w in worse:
            print('  ' + w)
        return 1
    print('RATCHET PASS (no file gained asm/raw constructs)')
    return 0


if __name__ == '__main__':
    sys.exit(main())
