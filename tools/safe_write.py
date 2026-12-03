#!/usr/bin/env python3
"""safe_write.py - atomic, verified, NON-EMPTY file writes for this repo.

WHY THIS EXISTS.  On 2026-10-17 02:53:32 src/brick/BrickBuilder.cpp became 0 BYTES because a sweep
script ran

    open(p, "wb").write(<expression>)

CPython evaluates `open(p, "wb")` -- which TRUNCATES THE FILE TO 0 -- BEFORE evaluating the
argument expression. The argument raised KeyError, the write never happened, the handle closed on
GC, and a 53,934 B source file was gone; the only copy was a variable in the dying process. The
failure mode is not the KeyError, it is that TRUNCATION AND WRITE ARE ONE EXPRESSION and the
truncation half runs first.

Guarantees of write_file_atomic():
  * an EMPTY payload is REFUSED (nothing is touched) unless allow_empty=True is passed explicitly;
  * the payload goes to <path>.tmp IN THE SAME DIRECTORY, is flushed and fsynced, then re-read and
    compared (sha256 AND byte length) before anything is replaced -- so a payload that was never
    actually produced cannot reach the real file;
  * the swap is a single os.replace(): the target is always either the old file or the new one;
  * the previous content is copied to a timestamped .bak-<stamp> immediately before the swap
    whenever a target already exists, and that copy ALWAYS lands OUTSIDE the project tree: an
    omitted backup_dir, or one pointing inside the tree, is redirected to scratch_backup_dir()
    with a warning on stderr (see resolve_backup_dir);
  * bytes are written verbatim ("wb"): NO newline translation, so the file's existing CRLF/LF style
    survives a rewrite. Callers holding a str use write_text_atomic(), which MATCHES the target's
    existing newline style instead of guessing.

Library use:
    from safe_write import snapshot_for_edit, write_file_atomic
    snapshot_for_edit(src, scratch)            # insurance BEFORE the edit
    write_file_atomic(src, payload, scratch)   # verified write

Selftest (runs entirely inside %TEMP%, never touches the project tree):
    python tools/safe_write.py --selftest
"""
from __future__ import annotations
import argparse, hashlib, os, shutil, sys, tempfile, time


def sha256_hex(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


# Indirections so --selftest can inject a failure at exactly one step of the write.
def _replace(src: str, dst: str) -> None:
    os.replace(src, dst)


def _read_bytes(path: str) -> bytes:
    with open(path, "rb") as f:
        return f.read()


def _stamp() -> str:
    return time.strftime("%Y%m%d-%H%M%S")


def project_root() -> str:
    """The project tree this tool protects: LR2_PROJECT_ROOT if set, else the parent of tools/."""
    env = os.environ.get("LR2_PROJECT_ROOT")
    if env:
        return os.path.realpath(env)
    return os.path.dirname(os.path.dirname(os.path.realpath(__file__)))


def scratch_backup_dir() -> str:
    """Where a backup goes when the caller named no out-of-tree place: LR2_BACKUP_DIR if set,
    else %TEMP%\\lr2_backups. By construction this is never inside the project tree."""
    env = os.environ.get("LR2_BACKUP_DIR")
    if env:
        return os.path.realpath(env)
    return os.path.join(os.path.realpath(tempfile.gettempdir()), "lr2_backups")


def _is_within(child: str, parent: str) -> bool:
    child, parent = os.path.realpath(child), os.path.realpath(parent)
    return child == parent or child.startswith(parent + os.sep)


def resolve_backup_dir(path: str, backup_dir: str | None) -> str:
    """ENFORCEMENT: a backup must never land inside the project tree.

    Backups left beside a target are litter: `src/**/*.cpp` globs, worklist generators and the
    dedup checks trip over them, and on 2026-10-17 five .bak-<stamp> files appeared next to
    src/overlay/Overlay.cpp because a writer omitted backup_dir. Documenting the rule did not stop
    it, so the tool now enforces it. An omitted backup_dir, or one resolving inside project_root(),
    is redirected to scratch_backup_dir() and the redirect is announced on stderr. An explicit
    backup_dir that already lives outside the tree is honored unchanged."""
    root = project_root()
    if backup_dir:
        if not _is_within(backup_dir, root):
            return backup_dir
        print("safe_write: backup_dir %s is inside the project tree (%s); redirecting to %s"
              % (backup_dir, root, scratch_backup_dir()), file=sys.stderr)
    elif _is_within(path, root):
        print("safe_write: target %s is in the project tree with no backup_dir; redirecting the "
              "backup to %s" % (path, scratch_backup_dir()), file=sys.stderr)
    return scratch_backup_dir()


def backup_path_for(path: str, backup_dir: str | None = None) -> str:
    """Timestamped, collision-free destination for a backup of `path`."""
    dst = (os.path.join(backup_dir, os.path.basename(path)) if backup_dir else path) + ".bak-" + _stamp()
    n = 0
    while os.path.exists(dst):          # two writes in the same second must not clobber each other
        n += 1
        dst = (os.path.join(backup_dir, os.path.basename(path)) if backup_dir else path) \
            + ".bak-" + _stamp() + f".{n}"
    return dst


def backup_existing(path: str, backup_dir: str | None = None) -> str | None:
    """Copy the CURRENT content aside before it is replaced. Returns the backup path (None if there
    is nothing to back up). Nothing here can truncate the original: copy2 only reads it."""
    if not os.path.exists(path):
        return None
    backup_dir = resolve_backup_dir(path, backup_dir)
    os.makedirs(backup_dir, exist_ok=True)
    dst = backup_path_for(path, backup_dir)
    shutil.copy2(path, dst)
    return dst


def write_file_atomic(path: str, data: bytes, backup_dir: str | None = None,
                      allow_empty: bool = False) -> str:
    """Write `data` (bytes) to `path`, verbatim, and return the sha256 that landed on disk.

    Raises WITHOUT TOUCHING ANYTHING when: `data` is not bytes; `data` is empty and allow_empty is
    false; the target directory does not exist; the tmp write/read-back compare disagrees; the
    replace itself fails. On any failure the ORIGINAL file is left as it was and no <path>.tmp
    survives."""
    if isinstance(data, str):
        raise TypeError("write_file_atomic: data must be BYTES (byte-verbatim, no newline "
                        "translation). For a str payload use write_text_atomic().")
    if not isinstance(data, (bytes, bytearray, memoryview)):
        raise TypeError(f"write_file_atomic: data must be bytes, got {type(data).__name__}")
    data = bytes(data)
    if not data and not allow_empty:
        # THE WHOLE POINT OF THIS MODULE: a 0-byte payload means the generator failed, and writing
        # it is indistinguishable from deleting the file. See the module docstring / 2026-10-17 loss.
        raise ValueError(
            f"refusing to write 0 bytes to {path}: an empty payload means the generator failed "
            f"(this is how src/brick/BrickBuilder.cpp was lost on 2026-10-17). Pass "
            f"allow_empty=True only if a genuinely empty file is intended.")
    path = os.path.abspath(path)
    d = os.path.dirname(path)
    if not os.path.isdir(d):
        raise FileNotFoundError(f"write_file_atomic: target directory does not exist: {d}")
    tmp = path + ".tmp"
    want = sha256_hex(data)
    try:
        with open(tmp, "wb") as f:                 # "wb" = no newline translation, bytes verbatim
            f.write(data)
            f.flush()
            os.fsync(f.fileno())
        back = _read_bytes(tmp)
        got = sha256_hex(back)
        if len(back) != len(data) or got != want:
            raise IOError(f"read-back verification failed for {tmp}: wrote {len(data)} B "
                          f"sha256={want[:16]}..., re-read {len(back)} B sha256={got[:16]}... "
                          f"-- {path} NOT replaced")
        # Payload verified, so it is safe to snapshot what is about to be lost -- still strictly
        # BEFORE the replace. Doing it here (not first) means a FAILED write leaves no backup litter.
        backup_existing(path, backup_dir)
        _replace(tmp, path)                        # atomic swap
    finally:
        if os.path.exists(tmp):                    # never leave litter, and never leave a half write
            try:
                os.remove(tmp)
            except OSError:
                pass
    return want


def newline_style(path: str) -> str | None:
    """'crlf' / 'lf' for an existing file, None when there is no target to take a style from."""
    if not os.path.isfile(path):
        return None
    raw = _read_bytes(path)
    if b"\r\n" in raw:
        return "crlf"
    if b"\n" in raw:
        return "lf"
    return None


def write_text_atomic(path: str, text: str, encoding: str = "utf-8",
                      backup_dir: str | None = None, allow_empty: bool = False,
                      newline: str | None = None) -> str:
    """str-payload variant of write_file_atomic.

    `newline=None` (default) PRESERVES the target's existing newline style: an existing CRLF file
    keeps CRLF, an LF file keeps LF, and a new file is written as given.

    Pass `newline="\r\n"` or `newline="\n"` to FORCE a style no matter what the target looks like.
    That exists for writers whose output format is FIXED BY HISTORY rather than by whatever file
    happens to be on disk: match_function_2 --bless used to write in text mode, which on Windows
    translates every "\n" to "\r\n", so every golden ever blessed is pure CRLF (measured 2026-10-17:
    1179/1179 v2 goldens, 0 bare LF). Letting that writer match the target's style would reformat an
    LF target; forcing CRLF reproduces the old writer byte for byte, which is the whole requirement
    when the file being overwritten IS the byte oracle.

    The bytes are never translated by a text layer -- the translation here is explicit and measured."""
    if not isinstance(text, str):
        raise TypeError("write_text_atomic: text must be a str (else use write_file_atomic)")
    if newline not in (None, "\n", "\r\n"):
        raise ValueError('write_text_atomic: newline must be None, "\n" or "\r\n"')
    if newline is not None:
        text = text.replace("\r\n", "\n").replace("\n", newline)
    else:
        style = newline_style(path)
        if style == "crlf":
            text = text.replace("\r\n", "\n").replace("\n", "\r\n")
        elif style == "lf":
            text = text.replace("\r\n", "\n")
    return write_file_atomic(path, text.encode(encoding), backup_dir=backup_dir,
                             allow_empty=allow_empty)


def snapshot_for_edit(path: str, scratch_dir: str) -> tuple[int, str]:
    """Copy `path` into scratch_dir BEFORE an edit and return (size, sha256) of the snapshot.
    The snapshot -- not an in-memory variable -- is what survives a dying process."""
    if not os.path.isfile(path):
        raise FileNotFoundError(f"snapshot_for_edit: no such file: {path}")
    os.makedirs(scratch_dir, exist_ok=True)
    dst = backup_path_for(os.path.abspath(path), scratch_dir)
    shutil.copy2(path, dst)
    raw = _read_bytes(dst)
    return len(raw), sha256_hex(raw)


# --------------------------------------------------------------------------- selftest

def _selftest() -> int:
    """Exercises the four properties that matter, entirely inside %TEMP%."""
    global _replace, _read_bytes
    rb = _read_bytes                                   # un-patchable reader handle for the checks
    base = os.path.realpath(tempfile.mkdtemp(prefix="safew1-selftest-"))
    tmproot = os.path.realpath(tempfile.gettempdir())
    if not base.startswith(tmproot):
        print(f"selftest REFUSED: temp dir {base} is not under {tmproot}", file=sys.stderr)
        return 2
    # Make the scratch dir PRETEND to be the project tree, and name an external backup dir outside
    # it. Without this the enforcement is untestable: a plain %TEMP% target is already outside the
    # real tree, so the redirect rule would never fire here.
    external = os.path.join(tmproot, "safew1-external-backups")
    honored = os.path.join(tmproot, "safew1-honored-backups")
    shutil.rmtree(external, ignore_errors=True)
    shutil.rmtree(honored, ignore_errors=True)
    os.environ["LR2_PROJECT_ROOT"] = base
    os.environ["LR2_BACKUP_DIR"] = external
    results: list[tuple[str, bool, str]] = []

    def check(name: str, ok: bool, detail: str = "") -> bool:
        results.append((name, bool(ok), detail))
        print(f"  {'ok  ' if ok else 'FAIL'}  {name}" + (f"   {detail}" if detail else ""))
        return bool(ok)

    print(f"safe_write selftest -- scratch {base}")
    try:
        # (1) REFUSE-ON-NOTHING-WRITTEN: a 0-byte payload must raise and change absolutely nothing.
        p = os.path.join(base, "orig.cpp")
        original = b"// brick\r\nint main(){return 0;}\r\n"      # CRLF, like every real src/ TU
        with open(p, "wb") as f:
            f.write(original)
        untouched = sorted(os.listdir(base))
        err = None
        try:
            write_file_atomic(p, b"")
        except ValueError as e:
            err = str(e)
        check("empty payload is refused (raises ValueError)", err is not None,
              (err or "NO EXCEPTION RAISED").splitlines()[0][:72])
        check("refuse-on-empty left the original byte-identical", rb(p) == original)
        check("refuse-on-empty wrote NOTHING (no tmp, no backup)",
              sorted(os.listdir(base)) == untouched, f"dir={sorted(os.listdir(base))}")
        check("refuse-on-empty also guards a non-existent target",
              _raises(lambda: write_file_atomic(os.path.join(base, "new.cpp"), b"")))

        # (2) ROUND-TRIP SHA EQUALITY + verbatim newline preservation.
        payload = b"// brick v2\r\nint f(){return 1;}\r\n"
        sha = write_file_atomic(p, payload)
        landed = rb(p)
        check("round-trip sha256 equality (returned == disk == payload)",
              sha == sha256_hex(landed) == sha256_hex(payload), sha[:16])
        check("round-trip byte-length equality", len(landed) == len(payload), f"{len(landed)} B")
        check("CRLF preserved verbatim (no translation)", landed == payload and b"\r\n" in landed)
        side = [f for f in os.listdir(base) if f.startswith("orig.cpp.bak-")]
        ext = sorted(os.listdir(external)) if os.path.isdir(external) else []
        check("ENFORCED: no .bak litter beside an in-tree target", not side, str(side))
        check("backup redirected out of tree, holding the previous content",
              len(ext) == 1 and rb(os.path.join(external, ext[0])) == original, str(ext))

        # (3) BACKUP CONTENT CORRECTNESS: an IN-TREE backup_dir is redirected, an OUT-OF-TREE one
        # is honored. bdir is inside the pretend tree, so nothing may ever be written into it.
        bdir = os.path.join(base, "bak")
        payload2 = b"// brick v3\nint f(){return 2;}\n"          # LF payload over a CRLF file
        write_file_atomic(p, payload2, backup_dir=bdir)
        check("IN-TREE backup_dir is redirected (the dir stays empty/absent)",
              (not os.path.isdir(bdir)) or not os.listdir(bdir), bdir)
        ext2 = sorted(os.listdir(external)) if os.path.isdir(external) else []
        check("redirected backup accumulated in the external dir", len(ext2) == 2, str(ext2))
        check("a backup holds the PREVIOUS content, not the new one",
              any(rb(os.path.join(external, f)) == payload for f in ext2), str(ext2))
        check("new payload landed unmodified (LF stays LF over a CRLF file)", rb(p) == payload2)
        check("no stray .tmp after a clean write", not os.path.exists(p + ".tmp"))
        write_file_atomic(p, b"// brick v4\r\n", backup_dir=honored)
        hb = sorted(os.listdir(honored)) if os.path.isdir(honored) else []
        check("explicit OUT-OF-TREE backup_dir is still honored",
              len(hb) == 1 and rb(os.path.join(honored, hb[0])) == payload2, str(hb))

        # (4) A FAILED WRITE LEAVES THE ORIGINAL INTACT -- injected at each risky step.
        cur = rb(p)

        def boom(src: str, dst: str) -> None:
            raise OSError("injected os.replace failure")

        old_replace, _replace = _replace, boom
        try:
            write_file_atomic(p, b"CORRUPT-PAYLOAD-THAT-MUST-NOT-LAND" * 8)
            raised = False
        except OSError:
            raised = True
        finally:
            _replace = old_replace
        check("replace failure propagates", raised)
        check("failed replace left the ORIGINAL intact", rb(p) == cur)
        check("failed replace left no .tmp", not os.path.exists(p + ".tmp"))

        # A payload that never verifies must touch NOTHING -- not the target, not a backup, not a
        # tmp. (The injected REPLACE failure above runs after the by-design backup, so it is judged
        # only on "original intact + no tmp"; a failure AT the replace cannot be predicted.)
        dirbefore = sorted(os.listdir(base))
        old_read, _read_bytes = _read_bytes, (lambda path: rb(path)[:3])   # fake a short re-read
        try:
            write_file_atomic(p, b"ANOTHER-PAYLOAD-THAT-MUST-NOT-LAND")
            raised2 = False
        except IOError as e:
            raised2 = "read-back verification failed" in str(e)
        finally:
            _read_bytes = old_read
        check("read-back sha mismatch is detected and aborts", raised2)
        check("failed verification left the ORIGINAL intact", rb(p) == cur)
        check("failed verification left no .tmp", not os.path.exists(p + ".tmp"))
        check("an unverified payload created NOTHING (no backup, no tmp)",
              sorted(os.listdir(base)) == dirbefore, f"dir={sorted(os.listdir(base))}")

        # (5) newline-style matching for the str API + the explicit allow_empty escape hatch.
        q = os.path.join(base, "crlf_style.cpp")
        with open(q, "wb") as f:
            f.write(b"a\r\nb\r\n")
        write_text_atomic(q, "x\ny\n")
        check("write_text_atomic matches the target CRLF style", rb(q) == b"x\r\ny\r\n", repr(rb(q)))
        r = os.path.join(base, "lf_style.cpp")
        with open(r, "wb") as f:
            f.write(b"a\nb\n")
        write_text_atomic(r, "x\r\ny\r\n")
        check("write_text_atomic matches the target LF style", rb(r) == b"x\ny\n", repr(rb(r)))
        check("str payload rejected by the bytes API",
              _raises(lambda: write_file_atomic(q, "a string")))
        s = os.path.join(base, "truly_empty.cpp")
        check("allow_empty=True is an explicit escape hatch",
              write_file_atomic(s, b"", allow_empty=True) == sha256_hex(b"") and rb(s) == b"")
        n, h = snapshot_for_edit(p, os.path.join(base, "snap"))
        check("snapshot_for_edit returns the real (size, sha256)", (n, h) == (len(cur), sha256_hex(cur)),
              f"{n} B {h[:12]}")
    finally:
        for k in ("LR2_PROJECT_ROOT", "LR2_BACKUP_DIR"):
            os.environ.pop(k, None)
        shutil.rmtree(base, ignore_errors=True)
        shutil.rmtree(external, ignore_errors=True)
        shutil.rmtree(honored, ignore_errors=True)
    bad = [n for n, ok, _ in results if not ok]
    print(f"\nSAFE-WRITE SELFTEST: {len(results) - len(bad)}/{len(results)} checks passed"
          + ("" if not bad else "  FAILED: " + "; ".join(bad)))
    print("scratch removed; project tree untouched." if not bad else "")
    return 0 if not bad else 1


def _raises(fn) -> bool:
    try:
        fn()
    except Exception:
        return True
    return False


def main() -> int:
    ap = argparse.ArgumentParser(description="atomic, verified, non-empty writes")
    ap.add_argument("--selftest", action="store_true", help="run the %%TEMP%% selftest suite")
    ap.add_argument("--sha256", metavar="PATH", help="print size + sha256 of a file (audit notes)")
    a = ap.parse_args()
    if a.selftest:
        return _selftest()
    if a.sha256:
        raw = _read_bytes(a.sha256)
        print(f"{os.path.abspath(a.sha256)}  {len(raw)} B  sha256={sha256_hex(raw)}")
        return 0
    print("nothing to do: use --selftest or --sha256 PATH", file=sys.stderr)
    return 2


if __name__ == "__main__":
    raise SystemExit(main())
