"""Find declared-only VIRTUAL members that leave unresolved symbols, and optionally give them inline bodies.

WHY THIS IS SAFE (iter-47 finding, measured on 1458 goldens):
  A declared-only symbol still emits the IDENTICAL `call` with a MASKED RELOC. Giving it a body changes only
  what the reloc resolves to -- never the instruction stream. So stubbing is codegen-neutral BY CONSTRUCTION.

WHY IT IS ALSO SEMANTICALLY OK FOR THE COMMON CASE:
  These are placeholder-virtual SLOT VIEWS (`virtual void s0(); ... virtual void Real(...);`) used to reproduce
  a vtable call's byte offset. Dispatch at runtime goes through the OG object's OWN vtable, so a stub body is
  never executed for a cast-view vcall -- the body exists only to satisfy the linker.

  EXCEPTION, and the reason this tool reports instead of blindly rewriting: for a class WE actually instantiate,
  our emitted vtable would point at the stub. Those need a real body or a forward to the owner TU's non-virtual
  definition (see cObject::~cObject -> RealDtor in include/Object.h). Non-void returns are never auto-stubbed.

Usage:
  python tools/vstub_sweep.py            # report only
  python tools/vstub_sweep.py --apply    # stub the void placeholder slots
"""
import os, re, sys, glob, collections

ROOT = r"C:\Games\decompLR2.rep"
# an obvious placeholder slot name: s0/v3/slot7/objVirt1/vslot5/pad2 ...
PLACEHOLDER = re.compile(r"^(s|v|slot|vslot|objVirt|virt|pad|unk)\d+$")
DECL = re.compile(r"^(\s*)virtual\s+([\w:*&<>\s]+?)\s+(\w+)\s*\(([^)]*)\)\s*(const\s*)?;\s*(//.*)?$")
# Placeholder blocks are overwhelmingly written SEVERAL PER LINE:
#   virtual void s0();  virtual void s1();  virtual void s2();
# A line-anchored regex sees none of those (it only matched the 41 one-per-line cases, leaving 448 lines
# untouched), so the apply pass works at TOKEN level instead.
SLOT = re.compile(r"\bvirtual\s+void\s+((?:s|v|slot|vslot|objVirt|virt|pad|unk)\d+)\s*\(\s*\)\s*;")


def rd(p):
    with open(p, "rb") as f:
        return f.read().decode("utf-8", "replace").split("\n")


def wr(p, lines):
    with open(p, "wb") as f:
        f.write("\n".join(lines).encode("utf-8"))


def files():
    return glob.glob(os.path.join(ROOT, "include", "*.h")) + \
           glob.glob(os.path.join(ROOT, "src", "*", "*.cpp"))


def unresolved_names():
    """Method names that ACTUALLY fail to link.

    Without this join the report lists every declared-only virtual in the tree, most of which link fine --
    a declared-only virtual only costs a symbol if something references it. Acting on the unjoined report
    means editing files for zero closure (iter-49 did exactly that on 8 Models.cpp slots: -0)."""
    p = os.path.join(ROOT, "docs", "evidence", "_audit", "link_gaps.json")
    try:
        import json
        with open(p, encoding="utf-8") as f:
            d = json.load(f)
    except Exception:
        return None
    blob = " ".join(r.get("undecorated", "") for r in d.get("unresolved", []))
    return blob


def main():
    apply_it = "--apply" in sys.argv
    blob = unresolved_names()
    rows, byfile = [], collections.defaultdict(list)
    for p in files():
        L = rd(p)
        for i, raw in enumerate(L):
            line = raw[:-1] if raw.endswith("\r") else raw
            m = DECL.match(line)
            if not m:
                continue
            ret, name, args = " ".join(m.group(2).split()), m.group(3), m.group(4)
            if name.startswith("~"):
                continue
            void = (ret == "void")
            ph = bool(PLACEHOLDER.match(name))
            rows.append((os.path.relpath(p, ROOT), i + 1, ret, name, ph, void))
            if ph and void:
                byfile[p].append(i)

    print("declared-only virtuals found: %d" % len(rows))
    print("  placeholder-named AND void (auto-stubbable): %d" % sum(1 for r in rows if r[4] and r[5]))
    print("  placeholder-named, NON-void (manual)       : %d" % sum(1 for r in rows if r[4] and not r[5]))
    print("  real-named (manual: needs a real body)     : %d" % sum(1 for r in rows if not r[4]))
    print()
    if blob is None:
        print("  (link_gaps.json unreadable -- LINKS column omitted; regenerate with build_link.py)\n")
    for rel, ln, ret, name, ph, void in sorted(rows):
        if not (ph and void):
            live = "?" if blob is None else ("UNRESOLVED" if name in blob else "links-ok")
            if live == "links-ok":
                continue        # nothing to close -- editing it is pure churn
            print("  %-46s %-5s %-10s %-12s %s"
                  % (rel + ":" + str(ln), "PH" if ph else "REAL", ret, live, name))

    if not apply_it:
        print("\n(report only -- pass --apply to stub the %d void placeholder slots)"
              % sum(1 for r in rows if r[4] and r[5]))
        return 0

    n, nf = 0, 0
    for p in files():
        L = rd(p)
        out, ch = [], False
        for raw in L:
            cr = "\r" if raw.endswith("\r") else ""
            line = raw[:-1] if cr else raw
            new, k = SLOT.subn(r"virtual void \1() {}", line)
            if k:
                n += k
                ch = True
            out.append(new + cr)
        if ch:
            wr(p, out)
            nf += 1
    print("\nstubbed %d void placeholder slots in %d files" % (n, nf))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
