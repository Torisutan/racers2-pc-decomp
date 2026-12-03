"""tools/gate_run_2026-10-18.py -- one-shot RUNNER for the global byte gate (fxcurate1).

It does NOT change any verdict. It imports tools/audit_bytematch.py and runs its main() with the
command line given after "--", teeing stdout to a log file, then exits with the tool's OWN return
code. The only extra behaviour is an OBSERVER wrapped around verify_tu.check_fixups:

  * the wrapper calls the original check_fixups and returns its (bad, resid) UNCHANGED;
  * when that call reports FIXUP-OUTSIDE > 0 it re-walks the same decision (a literal copy of the
    branch in verify_tu.check_fixups) purely to record WHICH function/instruction produced it, and
    cross-checks its own count against the tool's counter (mismatch -> recorded as a warning).

Why: check_fixups counts FIXUP-OUTSIDE but never names it (residuals are deliberately silent), and
hk-curate-fixup-outside-residual-class must list every entry. No file under tools/ was edited.

Usage:  python tools/gate_run_2026-10-18.py <observer.json> -- --all --inc C:/Games/decompLR2.rep/include
"""
import json
import os
import sys

_HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, _HERE)
import match_function_2 as M          # noqa: E402
import verify_tu as V                 # noqa: E402
import audit_bytematch as A           # noqa: E402

ORIG = V.check_fixups
ENTRIES = []
KEYS = set()
WARN = []


def _rewalk(ctx):
    """Literal copy of the FIXUP-OUTSIDE branch of verify_tu.check_fixups (no side effects)."""
    out = []
    og_tr, ours_tr = ctx.og_tr, ctx.ours_tr
    for i, og in enumerate(og_tr):
        if i >= len(ours_tr):
            break
        sk_og = M.norm_insn(og[2])
        ct = V.ct_target(sk_og)
        if not ct or "#" not in sk_og:
            continue
        if not ct[1]:
            continue
        dec = V.rel_disp_of(og_tr, i)
        if dec is None:
            continue
        rel, fld = dec
        t_og = og[0] + len(og[1]) // 2 + rel
        our_addr = ours_tr[i][0]
        d_ours = V.rel_disp_of(ours_tr, i)
        if ctx.reloc_at(our_addr + (d_ours[1] if d_ours else fld)) is not None:
            continue
        if d_ours is None:
            continue
        if ctx.row_va <= t_og < ctx.row_va + ctx.row_size:
            continue
        out.append({
            "label": ctx.label, "src": ctx.my_src,
            "row_va": "0x%08x" % ctx.row_va, "row_size": "0x%08x" % ctx.row_size,
            "insn": i, "skel": sk_og,
            "og_insn_addr": "0x%08x" % og[0], "og_disp": rel, "og_target": "0x%08x" % t_og,
            "og_target_past_row_base": "0x%x" % (t_og - ctx.row_va),
            "our_insn_addr": "0x%08x" % our_addr, "our_disp": d_ours[0],
            "our_target": "0x%08x" % (our_addr + len(ours_tr[i][1]) // 2 + d_ours[0]),
        })
    return out


def observer(ctx):
    bad, resid = ORIG(ctx)
    try:
        n = resid.get("FIXUP-OUTSIDE", 0)
        if n:
            rec = _rewalk(ctx)
            if len(rec) != n:
                WARN.append("rewalk %d != counter %d for %s row %s"
                            % (len(rec), n, ctx.label, hex(ctx.row_va)))
            for r in rec:
                k = (r["label"], r["row_va"], r["insn"], r["og_target"], r["our_disp"])
                if k not in KEYS:
                    KEYS.add(k)
                    ENTRIES.append(r)
    except Exception as exc:                        # observer must never affect the gate
        WARN.append("observer error: %r" % (exc,))
    return bad, resid


class Tee:
    def __init__(self, stream, fh):
        self.s, self.f = stream, fh

    def write(self, data):
        self.s.write(data)
        self.f.write(data)
        self.f.flush()
        return len(data)

    def flush(self):
        self.s.flush()
        self.f.flush()


def main():
    if "--" not in sys.argv:
        print("usage: gate_run_2026-10-18.py <observer.json> -- <audit_bytematch args>", file=sys.stderr)
        return 2
    obs_path = sys.argv[1]
    sys.argv = ["audit_bytematch.py"] + sys.argv[sys.argv.index("--") + 1:]
    log = os.environ.get("GATE_LOG")
    V.check_fixups = observer
    fh = open(log, "w", encoding="utf-8", buffering=1) if log else None
    if fh:
        sys.stdout = Tee(sys.__stdout__, fh)
        sys.stderr = Tee(sys.__stderr__, fh)
    try:
        rc = A.main()
    finally:
        json.dump({"fixup_outside_entries": ENTRIES, "warnings": WARN,
                   "unique_entries": len(ENTRIES)},
                  open(obs_path, "w", encoding="utf-8"), indent=1)
        if fh:
            sys.stdout = sys.__stdout__
            sys.stderr = sys.__stderr__
            fh.close()
    return rc if rc is not None else 0


if __name__ == "__main__":
    raise SystemExit(main())
