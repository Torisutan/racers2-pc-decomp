#!/usr/bin/env python3
"""why_c2.py - ask VC6 SP5 itself why it chose a register, stack slot, operand order or instruction order.

  python tools/why_c2.py 0x004f8470 --operands          x87 and integer operand order, with the weights
  python tools/why_c2.py 0x004f8470 --keys [--flip S6]   the symbol numbers behind it; --flip names what would reverse a site
  python tools/why_c2.py 0x00505ae0 --frame | --regs | --sched | --temps | --addr | --inline | --cost
  python tools/why_c2.py 0x004f8470 --float             why a float is copied through the FPU or through integer moves
  python tools/why_c2.py src/x/X.cpp Class::Name --regs a file and part of the undecorated name (scratch files work too)
  python tools/why_c2.py --selftest

It compiles our source with the row's flags under a small debugger (tools/c2trace/, from STBC-DECOMP, CC0) and prints
C2.DLL's decisions. It knows SP5's C2 (build 8966) only, reads src/ and writes only to build/why_c2/. The rules it prints
are explained in tools/c2trace/c2-backend.md. Modes that score against retail are not connected: use match_function_2.py.

A trace explains a difference; it is not evidence for a source change (rule 0). Never add a local, declaration or cast
only because a trace asks for "one more symbol": look for the accessor, type or statement the developers had.
"""
import contextlib
import hashlib
import io
import os
import re
import sqlite3
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
sys.path[:0] = [str(HERE), str(HERE / "c2trace")]
OUT = ROOT / "build" / "why_c2" / str(os.getpid())
C2_SHA256 = "d50100ac2380d58f3f6f756961fb1319d35f5248e5fa6cafb866ca657e5dda4a"
REFUSED = ("--retail", "--force", "--force-retail", "--why-retail", "--prio", "--variant", "--recorded")


def from_ledger(pc):
    import lr2db
    con = sqlite3.connect("file:%s?mode=ro" % str(lr2db.DB_PATH).replace("\\", "/"), uri=True)
    row = con.execute("select src, ps2_name, flags, backend from fn where pc=?", (pc,)).fetchone()
    con.close()
    if not row or not row[0]:
        sys.exit("0x%08x: no row with a source file; pass the file and the function name" % pc)
    if row[3] not in (None, "", "sp5"):
        print("note: the row's backend is %s; this trace shows SP5" % row[3])
    name = re.split(r"\s*[(\[]", row[1] or "")[0].split(" ")[-1]
    return str(ROOT / row[0]), name, row[2]


def run(tool, argv):
    """Run one tracer's main with its scratch files in build/why_c2/<pid>; returns nothing, prints the trace."""
    import c2dbg
    import c2trace
    OUT.mkdir(parents=True, exist_ok=True)
    c2trace.OUT = c2dbg.OUT = OUT
    f = c2dbg.compile_command   # its default output folder was bound when the module loaded: tools/build/c2dbg
    f.__defaults__ = tuple(OUT if isinstance(d, Path) else d for d in f.__defaults__)
    module = __import__(tool)
    if hasattr(module, "OUT"):
        module.OUT = OUT
    old = sys.argv
    try:
        sys.argv = [tool + ".py"] + argv
        module.main(argv)
    finally:
        sys.argv = old


def check_compiler():
    import vc6
    dll = vc6.COMPILERS[None] / "C2.DLL"
    if hashlib.sha256(dll.read_bytes()).hexdigest() != C2_SHA256:
        sys.exit("why_c2: %s is not SP5's C2.DLL build 8966; the breakpoint addresses would be wrong" % dll)


def flags_of(text):
    import match_function_2 as m
    import verify_tu
    return verify_tu.clean_flags(text) or m.DEFAULT_FLAGS if text else m.DEFAULT_FLAGS


def selftest():
    """Positive control: the documented weights of `a * b`, every symbol number replayed, and an unchanged object."""
    import subprocess
    import match_function_2 as m
    import vc6
    OUT.mkdir(parents=True, exist_ok=True)
    src = OUT / "why_selftest.cpp"
    src.write_text("float h(float a, float b)\n{\n    return a * b;\n}\n", encoding="ascii")
    flags = m.DEFAULT_FLAGS

    def cap(tool, args):
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            run(tool, [str(src), "h", *args, "--flags", flags])
        return buf.getvalue()
    ops = cap("c2trace", ["--operands"])
    traced = (OUT / "why_selftest.obj").read_bytes()
    keys = cap("c2keys", [])
    plain = OUT / "plain.obj"
    subprocess.run([str(vc6.COMPILERS[None] / "CL.EXE"), *flags.split(), str(src), "/Fo" + str(plain)], env=vc6.env(),
                   cwd=str(OUT), capture_output=True, check=True)
    replay = re.search(r"replay: (\d+) of (\d+) keys", keys)
    cap("c2float", [])
    checks = {
        "a #2 weighs 0040 and b #1 weighs 0020": bool(re.search(r"a #2 \[h0 s1 #0040\]\s+before\s+b #1 \[h0 s1 #0020\]", ops)),
        "every symbol number replayed": bool(replay) and replay[1] == replay[2] and int(replay[1]) > 0,
        "the traced object equals a normal compile": traced[:4] + traced[8:] == plain.read_bytes()[:4] + plain.read_bytes()[8:],
    }
    checks["nothing written below tools/"] = not (HERE / "build").exists()
    for name, ok in checks.items():
        print(("ok    " if ok else "FAIL  ") + name)
    if not all(checks.values()):
        print(ops[:600], keys[:600])
    return 0 if all(checks.values()) else 1


def main(argv):
    if not argv or argv[0] in ("-h", "--help"):
        print(__doc__)
        return 0
    bad = [a for a in argv if a.split("=")[0] in REFUSED]
    if bad:
        sys.exit("why_c2: %s needs STBC-DECOMP's own ledger and is not connected; score with match_function_2.py" % bad[0])
    check_compiler()
    if argv[0] == "--selftest":
        return selftest()
    target, rest, flags = argv[0], list(argv[1:]), None
    if re.fullmatch(r"(0x)?[0-9A-Fa-f]{5,8}", target):
        path, name, flags = from_ledger(int(target, 16))
        if rest and not rest[0].startswith("-"):
            name = rest.pop(0)
        head = [path, name]
    else:
        path = os.path.abspath(target)
        if not os.path.isfile(path):
            sys.exit("why_c2: no such file: %s" % target)
        head = [path]
    if "--flags" not in rest:
        rest += ["--flags", flags_of(flags)]
    tool = "c2trace"
    for switch, other in (("--keys", "c2keys"), ("--float", "c2float")):
        if switch in rest:
            rest.remove(switch)
            tool = other
    if "--flip" in rest:
        tool = "c2keys"
    run(tool, head + rest)
    return 0


if __name__ == "__main__":
    import shutil
    import time
    try:
        code = main(sys.argv[1:])
    finally:
        os.chdir(ROOT)
        for _ in range(20):   # Windows releases the traced compiler's files a moment after it ends
            shutil.rmtree(OUT, ignore_errors=True)
            if not OUT.exists():
                break
            time.sleep(0.1)
    sys.exit(code)
