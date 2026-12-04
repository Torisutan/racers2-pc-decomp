"""winexec.py - run the vendored 32-bit Windows toolchain (VC6 cl.exe, dumpbin.exe) on macOS/Linux through Wine.

On Windows every function here is the identity: nothing changes for a Windows machine.
On macOS (collaborator setup 04.12.2026) a command whose program is a .exe is launched as `<wine> <Z:\\...\\X.EXE> args`:
  * paths handed TO the Windows program must be Windows paths; Wine maps the unix root to drive Z:, so
    /Users/k/x.cpp -> Z:\\Users\\k\\x.cpp. Callers wrap every path ARGUMENT with wp(); a bare unix path would reach
    cl.exe as a command-line switch ("/Users").
  * INCLUDE / LIB are ';'-separated Windows paths (os.pathsep is ':' on unix).
  * WINEDEBUG=-all keeps Wine's fixme: lines out of the captured stderr that the tools parse.
Configuration: LR2_WINE = the wine launcher (default: `wine`, else `wine64`, from PATH), e.g. a CrossOver/Gcenx path.

  python tools/winexec.py --selftest     (forces the unix code path; runs anywhere)
  python tools/winexec.py --probe        (runs DUMPBIN /? through the real toolchain: proves Wine works here)
"""
import os, shutil, sys

POSIX = os.name != "nt"


def wp(path, posix=None):
    """Windows view of an ABSOLUTE local path (identity on Windows)."""
    posix = POSIX if posix is None else posix
    if not posix or not path.startswith("/"):
        return path
    return "Z:" + path.replace("/", "\\")


def wine():
    w = os.environ.get("LR2_WINE") or shutil.which("wine") or shutil.which("wine64")
    if not w:
        raise RuntimeError("Wine not found: install it or set LR2_WINE to the wine launcher")
    return w


def wrap(cmd, env=None, posix=None, wine_cmd=None):
    """(cmd, env) ready for subprocess on this OS."""
    posix = POSIX if posix is None else posix
    if not posix or not cmd or not cmd[0].lower().endswith(".exe"):
        return cmd, env
    cmd = [wine_cmd or wine(), wp(cmd[0], True)] + list(cmd[1:])
    env = dict(os.environ if env is None else env)
    for k in ("INCLUDE", "LIB"):
        if env.get(k):
            env[k] = ";".join(wp(p, True) for p in env[k].split(":") if p)
    env.setdefault("WINEDEBUG", "-all")
    return cmd, env


def selftest():
    ok = True
    def check(name, got, want):
        nonlocal ok
        if got != want:
            ok = False
            print(f"FAIL {name}: {got!r} != {want!r}")
    check("wp unix", wp("/Users/k/lr2/src/a b.cpp", True), "Z:\\Users\\k\\lr2\\src\\a b.cpp")
    check("wp win", wp(r"C:\Games\x.cpp", False), r"C:\Games\x.cpp")
    check("wp relative untouched", wp("src/x.cpp", True), "src/x.cpp")
    c, e = wrap(["/opt/lr2/tc/CL.EXE", "/c", "/O2", "/FoZ:\\t\\x.obj", "Z:\\s\\x.cpp"],
                {"INCLUDE": "/r/dx8/include:/r/VC98/Include:/r/include", "LIB": "/r/lib", "PATH": "/usr/bin"},
                posix=True, wine_cmd="wine")
    check("cmd", c, ["wine", "Z:\\opt\\lr2\\tc\\CL.EXE", "/c", "/O2", "/FoZ:\\t\\x.obj", "Z:\\s\\x.cpp"])
    check("INCLUDE", e["INCLUDE"], "Z:\\r\\dx8\\include;Z:\\r\\VC98\\Include;Z:\\r\\include")
    check("LIB", e["LIB"], "Z:\\r\\lib")
    check("PATH kept", e["PATH"], "/usr/bin")
    check("WINEDEBUG", e["WINEDEBUG"], "-all")
    c2, e2 = wrap(["python", "x.py"], {"A": "1"}, posix=True, wine_cmd="wine")
    check("non-exe untouched", (c2, e2), (["python", "x.py"], {"A": "1"}))
    c3, e3 = wrap([r"C:\tc\CL.EXE", "/c"], {"INCLUDE": r"C:\a;C:\b"}, posix=False)
    check("windows untouched", (c3, e3), ([r"C:\tc\CL.EXE", "/c"], {"INCLUDE": r"C:\a;C:\b"}))
    print("SELFTEST", "PASS" if ok else "FAIL")
    return 0 if ok else 1


def probe():
    """End-to-end on THIS machine: stage the toolchain and run DUMPBIN /? (Wine on unix)."""
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import match_function_2 as M
    binp = M.toolchain_bin("base")
    r = M.run([os.path.join(binp, "DUMPBIN.EXE"), "/?"])
    head = (r.stdout or r.stderr).strip().splitlines()[:2]
    good = any("COFF Binary File Dumper" in l for l in head)      # DUMPBIN /? exits 1100 even natively
    print("\n".join(head))
    print("PROBE", "OK" if good else f"FAILED (rc {r.returncode})", "via Wine" if POSIX else "(native Windows)")
    return 0 if good else 1


if __name__ == "__main__":
    sys.exit(selftest() if "--selftest" in sys.argv else probe() if "--probe" in sys.argv else (print(__doc__) or 0))
