#!/usr/bin/env python3
"""Append to a shared append-only doc WITHOUT ever truncating it (hardened).

Why this exists: on 2026-10-15 an agent appended to docs/evidence/_index.md using
text-mode open(path, 'w'), which truncated the file before a UnicodeEncodeError
aborted the write, and the append-only index was destroyed. On 2026-10-16 the
sanctioned helper truncated an append ALL BY ITSELF: a double quote inside the
--text argument was swallowed by the shell, the rest of the payload was eaten,
and the tool still reported success. Silent corruption in this path is the worst
possible place for that bug, so this version never lets an append be silent.

INPUT -- three ways, stdin is the preferred one:
    <cmd> | python tools/safe_append.py <file> [--bak]              PREFERRED
    python tools/safe_append.py <file> --text-file <path> [--bak]   quote-safe
    python tools/safe_append.py <file> --text "one line" [--bak]    legacy

--text is kept only for backward compatibility. The shell may split or truncate
it at a double quote BEFORE this program runs, so every run echoes the exact
payload it received (byte count + preview): if the echo is not what you meant,
the shell ate part of it. Text with an ODD number of double quotes is a hard
failure unless --allow-unbalanced-quotes is passed, because that asymmetry is
the quote-swallow signature.

JSON ROW MODE -- for a JSON ARRAY ledger (docs/evidence/_audit/ledger-fixes-pending.json):
    <cmd> | python tools/safe_append.py <file> --json-rows
    python tools/safe_append.py <file> --json-rows --text-file rows.json
The payload is ONE row object or an ARRAY of row objects, read from stdin or --text-file
(--text is refused here: JSON is full of double quotes the shell eats). This mode never
byte-appends: it json.loads the file, appends the rows, and rewrites the whole array with
json.dump(indent=1, ensure_ascii=False) plus a single trailing LF, through a temp file in
the same directory and os.replace(). It prints ROWS-BEFORE / ROWS-APPENDED / ROWS-AFTER.

Row-creation guard (--json-rows, 2026-10-18): every payload row's address is checked
against the LEDGER (tools/ledger_row_guard.py, read-only; --status to point elsewhere).
A row that CREATES a ledger row at an address status.json already owns, a fix whose
address is shared by two ledger rows, and two payload rows for one address are hard
stops -- --allow-dup-addr is the only override. "Same address" is the base address after
splitting at the first '#', so 0x004a2320#sFileName is NOT a second address.

It refuses to write -- leaving the target untouched -- when the target is not a JSON array,
is not ALREADY in exactly that canonical form (so existing rows can never be silently
reformatted), already holds a row with the same "id" (--allow-duplicate-ids overrides), when
the merged content does not re-parse from disk, or when another agent changed the target in
the meantime. A rolling <file>.bak is kept unless --no-bak is passed.

Guarantees: the target is only ever opened with mode 'ab' (append, binary -- no
whole-file write, no newline translation); the payload is utf-8 with bare LF;
--bak keeps ONE rolling <file>.bak (overwritten, never a per-tick copy); every
run prints BYTES-BEFORE / BYTES-APPENDED / BYTES-AFTER and reads the appended
region back from disk for a byte-exact compare. Zero-length, short, shrunk,
NUL-bearing or mismatched appends are loud and exit non-zero.

Exit codes: 0 ok, 1 the append failed or could not be verified, 2 usage error.
"""
import argparse
import collections
import json
import os
import shutil
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ledger_row_guard as GR   # pure + read-only: the one-address-one-row predicate
BOOL_FLAGS = ('--bak', '--allow-unbalanced-quotes', '-h', '--help',
              '--json-rows', '--allow-duplicate-ids', '--no-bak', '--allow-dup-addr')
VALUE_FLAGS = ('--text-file', '--min-bytes', '--status')
SHORT_WARN_BYTES = 8


def _utf8(stream):
    """A cp1252 console must never be the reason an append report is lost."""
    try:
        stream.reconfigure(encoding='utf-8', errors='replace')
    except Exception:
        pass


def _emit(msg):
    """Loud: reports go to stdout AND stderr so they cannot scroll away."""
    print(msg)
    print(msg, file=sys.stderr)


def _fail(msg):
    _emit('FAIL: ' + msg)
    return 1


def _warn(lines):
    for line in lines:
        _emit('WARNING: ' + line)


def _preview(text, limit=240):
    flat = text.replace('\n', '\\n').replace('\r', '\\r')
    if len(flat) > limit:
        flat = flat[:limit] + '...[preview truncated]'
    return flat


def _split_text_tokens(argv):
    """Pull --text out of argv, keeping its possibly shell-split value tokens.

    Returns (argv_without_text, text_tokens_or_None). Known flags that follow
    --text are handed back to argparse instead of being swallowed as payload.
    """
    for i, tok in enumerate(argv):
        if tok.startswith('--text='):
            return argv[:i] + argv[i + 1:], [tok[len('--text='):]]
    if '--text' not in argv:
        return argv, None
    i = argv.index('--text')
    rest = argv[i + 1:]
    kept, tokens = [], []
    j = 0
    while j < len(rest):
        tok = rest[j]
        key = tok.split('=', 1)[0]
        if key in VALUE_FLAGS:
            kept.append(tok)
            if '=' not in tok and j + 1 < len(rest):
                kept.append(rest[j + 1])
                j += 1
        elif key in BOOL_FLAGS:
            kept.append(tok)
        else:
            tokens.append(tok)
        j += 1
    return argv[:i] + kept, tokens


JSON_INDENT = 1


def _first_diff(a, b):
    """Index of the first differing byte, or the length of the shorter blob."""
    for i in range(min(len(a), len(b))):
        if a[i] != b[i]:
            return i
    return min(len(a), len(b))


def _around(blob, index, span=60):
    """Byte context around a divergence, so a refusal is diagnosable."""
    return repr(blob[max(0, index - span):index + span])


def _append_json_rows(ns, raw, source, from_argv):
    """Append row objects to a JSON ARRAY file: load, extend, validate, replace.

    The byte-append path is the wrong tool for a JSON ledger: text-appending a row
    object onto an array leaves a file that will not json.load (twice on 2026-10-16).
    This mode never re-lays-out the old content. It json.loads the file, appends the
    rows, re-serializes the whole array with json.dump(indent=1, ensure_ascii=False)
    plus one trailing LF, writes that to a temp file in the SAME directory, re-parses
    the temp file from disk, and only then os.replace()s it over the target.

    It refuses to write when the target is missing, is not a JSON array, is not
    already in exactly that canonical form (so existing rows can never be silently
    reformatted), already holds a row with the same "id", would not re-parse, or was
    changed by another agent while the append was being prepared. Prints
    ROWS-BEFORE / ROWS-APPENDED / ROWS-AFTER. Exit codes as in text mode.
    """
    path = ns.path
    warnings = []
    if from_argv:
        return _fail('--json-rows refuses --text: JSON is full of double quotes, which the shell '
                     'eats. Send the rows via stdin or --text-file.')
    if os.path.isdir(path):
        return _fail('%s is a directory.' % path)
    if not os.path.isfile(path):
        return _fail('%s does not exist -- json mode refuses to create a shared ledger; it must '
                     'already be a JSON array file.' % path)
    parent = os.path.dirname(os.path.abspath(path))
    if not os.path.isdir(parent):
        return _fail('parent directory %s does not exist.' % parent)

    # ---- 1. parse the incoming rows ----------------------------------------
    blob = raw.encode('utf-8')
    print('JSON-SOURCE        %s' % source)
    print('JSON-RECEIVED      %d chars / %d utf-8 bytes' % (len(raw), len(blob)))
    try:
        parsed = json.loads(raw)
    except ValueError as exc:
        return _fail('row payload from %s is not valid JSON: %s -- nothing was written.'
                     % (source, exc))
    if isinstance(parsed, dict):
        parsed = [parsed]
    if not isinstance(parsed, list):
        return _fail('row payload from %s is a JSON %s; this mode appends row OBJECTS to a JSON '
                     'array file.' % (source, type(parsed).__name__))
    if not parsed:
        return _fail('row payload from %s is an empty array: nothing to append.' % source)
    rows = []
    for num, row in enumerate(parsed):
        if not isinstance(row, dict):
            return _fail('row #%d of the payload from %s is a JSON %s, not an object -- every row '
                         'must be a JSON object.' % (num, source, type(row).__name__))
        rows.append(row)
    print('JSON-ROWS-RECEIVED %d row object(s)' % len(rows))
    for num, row in enumerate(rows):
        print('JSON-ROW-%-3d      keys=[%s]' % (num, ','.join(str(key) for key in row)))
        print('JSON-ROW-%-3d      %s' % (num, _preview(json.dumps(row, ensure_ascii=False))))

    # ---- 2. load the target and prove it is canonical ----------------------
    with open(path, 'rb') as handle:
        old_bytes = handle.read()
    before = len(old_bytes)
    try:
        existing = json.loads(old_bytes.decode('utf-8'))
    except UnicodeDecodeError as exc:
        return _fail('%s is not utf-8, so it is not a JSON ledger this tool may rewrite: %s'
                     % (path, exc))
    except ValueError as exc:
        return _fail('%s does NOT parse as JSON (%s) -- repair it by hand first. Refusing to '
                     'rewrite a file that cannot be read.' % (path, exc))
    if not isinstance(existing, list):
        return _fail('%s is a JSON %s, not an array -- json row mode only appends to a JSON array.'
                     % (path, type(existing).__name__))
    rows_before = len(existing)
    canonical = (json.dumps(existing, indent=JSON_INDENT, ensure_ascii=False) + '\n').encode('utf-8')
    if canonical != old_bytes:
        at = _first_diff(canonical, old_bytes)
        return _fail('%s is NOT in canonical form: json.load + json.dump(indent=%d, '
                     'ensure_ascii=False) + one trailing LF reproduces %d byte(s), the file holds '
                     '%d (first difference at byte %d). Appending would silently REFORMAT every '
                     'existing row, which is its own corruption. Have the build-lock holder '
                     'normalize it deliberately and review the diff first.\n  on disk: %s\n'
                     '  re-dump: %s'
                     % (path, JSON_INDENT, len(canonical), before, at,
                        _around(old_bytes, at), _around(canonical, at)))
    print('JSON-CANONICAL     OK (indent=%d, LF, one trailing newline -- existing bytes preserved)'
          % JSON_INDENT)

    # ---- 3. duplicate ids: a duplicate fix must be merged by hand ----------
    known = set(row['id'] for row in existing
                if isinstance(row, dict) and isinstance(row.get('id'), str))
    clashes = [row['id'] for row in rows if isinstance(row.get('id'), str) and row['id'] in known]
    repeated, seen = [], set()
    for row in rows:
        rid = row.get('id')
        if isinstance(rid, str):
            if rid in seen:
                repeated.append(rid)
            seen.add(rid)
        else:
            warnings.append('a row carries no string "id" -- duplicate detection cannot cover it.')
    if (clashes or repeated) and not ns.allow_duplicate_ids:
        parts = []
        if clashes:
            parts.append('already present in %s: %s' % (path, ', '.join(sorted(set(clashes)))))
        if repeated:
            parts.append('repeated inside this payload: %s' % ', '.join(sorted(set(repeated))))
        return _fail('DUPLICATE ROW ID (%s). Nothing was written. A duplicate fix has to be merged '
                     'by hand, so this is a hard stop -- pass --allow-duplicate-ids only if it '
                     'really is what you want.' % '; '.join(parts))
    if clashes or repeated:
        warnings.append('--allow-duplicate-ids accepted %d duplicate id(s): %s'
                        % (len(clashes) + len(repeated), ', '.join(sorted(set(clashes + repeated)))))

    # ---- 3b. one OG address, exactly ONE ledger row -------------------------
    # A staged row becomes a status.json row when the lock holder applies it, and until
    # 2026-10-18 NOTHING in this path looked at the ledger: keys 0x004a2320 and
    # 0x004a2320#sFileName were both accepted for months, which is exactly how a
    # duplicate identity is born (docs/evidence/_audit/dup-addr-adjudication-2026-10-18.md
    # M1 + point 7; check_dup_addr compares KEYS, never the pc_addr FIELD). A row that
    # CREATES a ledger row at an already-owned address, an address shared by two rows, and
    # two payload rows for one address are all hard stops BEFORE the merge -- the target
    # file is never opened for writing on this path.
    ledger_rows = None
    try:
        ledger_rows = GR.load_rows(ns.status)
        ledger_note = '%s (%d rows, READ ONLY)' % (ns.status, len(ledger_rows))
    except (OSError, ValueError, UnicodeDecodeError) as exc:
        ledger_note = '%s UNREADABLE (%s)' % (ns.status, exc)
    conflicts = GR.payload_conflicts(rows, ledger_rows)
    if conflicts and not ns.allow_dup_addr:
        return _fail('ADDRESS ALREADY OWNS A LEDGER ROW. Nothing was written to %s.\n  %s\n'
                     '  One OG address = one row: edit the EXISTING row, merge the two '
                     'identities, or pass --allow-dup-addr for an intentional fold.\n'
                     '  ledger consulted: %s' % (path, '\n  '.join(conflicts), ledger_note))
    if conflicts:
        warnings.append('--allow-dup-addr accepted %d address conflict(s): %s'
                        % (len(conflicts), ' | '.join(conflicts)))
    else:
        print('ADDR-GUARD         OK (%d payload row(s) checked against %s)'
              % (len(rows), ledger_note))

    # ---- 4. key shape: mirror what the ledger already uses -----------------
    shapes = collections.Counter(tuple(sorted(row.keys())) for row in existing
                                 if isinstance(row, dict))
    if shapes:
        common, count = shapes.most_common(1)[0]
        for num, row in enumerate(rows):
            keys = tuple(sorted(row.keys()))
            if keys != common:
                warnings.append('row #%d key shape differs from the %d existing rows (%s): missing '
                                '%s, extra %s. Mirror the ledger unless you know better.'
                                % (num, count, ','.join(common),
                                   ','.join(sorted(set(common) - set(keys))) or '-',
                                   ','.join(sorted(set(keys) - set(common))) or '-'))
    else:
        warnings.append('%s holds no existing row objects -- there is no key shape to mirror.' % path)

    # ---- 5. build the merged content ---------------------------------------
    try:
        new_text = json.dumps(list(existing) + rows, indent=JSON_INDENT,
                              ensure_ascii=False) + '\n'
    except (TypeError, ValueError) as exc:
        return _fail('the merged ledger would not serialize: %s (a row holds a non-JSON value?)' % exc)
    new_bytes = new_text.encode('utf-8')
    if b'\r' in new_bytes:
        return _fail('INTERNAL: the merged serialization holds a CR byte; the ledger stays LF-only.')
    cut = len(old_bytes) - 3
    if old_bytes.endswith(b']\n') and cut > 0:
        if new_bytes[:cut] != old_bytes[:cut]:
            return _fail('INTERNAL: the rewrite does not keep the existing bytes as a prefix '
                         '(diverges at byte %d). Nothing was written.'
                         % _first_diff(new_bytes[:cut], old_bytes[:cut]))
        print('JSON-PREFIX        OK (first %d byte(s) of %s are byte-identical)' % (cut, path))

    # ---- 6. atomic write: temp in the same dir, re-parse, then replace -----
    bak = path + '.bak'
    do_bak = not ns.no_bak
    if not do_bak:
        warnings.append('--no-bak: this whole-file rewrite kept no rolling backup at %s '
                        '(shared-file policy wants one).' % bak)
    tmp = '%s.tmp-%d' % (path, os.getpid())
    try:
        with open(tmp, 'wb') as handle:
            handle.write(new_bytes)
            handle.flush()
            os.fsync(handle.fileno())
        with open(tmp, 'rb') as handle:
            written = handle.read()
        if written != new_bytes:
            return _fail('temp file %s does not hold the bytes just written -- aborting before '
                         'replace.' % tmp)
        try:
            check = json.loads(written.decode('utf-8'))
        except ValueError as exc:
            return _fail('the content about to replace %s does not re-parse (%s) -- nothing was '
                         'written.' % (path, exc))
        if not isinstance(check, list) or len(check) != rows_before + len(rows):
            return _fail('re-parse of the content about to replace %s gave %s rows, expected %d -- '
                         'nothing was written.' % (path, len(check), rows_before + len(rows)))
        with open(path, 'rb') as handle:
            current = handle.read()
        if current != old_bytes:
            return _fail('%s changed while this append was being prepared (%d -> %d bytes): another '
                         'agent wrote it. Nothing was replaced -- re-run so the rows land on the '
                         'new content.' % (path, before, len(current)))
        if do_bak:
            shutil.copyfile(path, bak)
        os.replace(tmp, path)
    except OSError as exc:
        return _fail('could not write %s: %s -- nothing was replaced.' % (path, exc))
    finally:
        if os.path.exists(tmp):
            try:
                os.remove(tmp)
            except OSError as exc:
                print('WARNING: could not remove temp file %s: %s' % (tmp, exc))

    # ---- 7. verify from disk, not from the write call ----------------------
    after = os.path.getsize(path)
    with open(path, 'rb') as handle:
        final = handle.read()
    readback_ok = (final == new_bytes)
    rows_after = None
    try:
        again = json.loads(final.decode('utf-8'))
        rows_after = len(again) if isinstance(again, list) else None
    except ValueError:
        pass

    print('ROWS-BEFORE        %d' % rows_before)
    print('ROWS-APPENDED      %d' % len(rows))
    print('ROWS-AFTER         %s' % ('%d' % rows_after if rows_after is not None else 'UNPARSEABLE'))
    print('BYTES-BEFORE       %d' % before)
    print('BYTES-APPENDED     %d' % (after - before))
    print('BYTES-AFTER        %d' % after)
    print('READBACK           %s' % ('OK (file is byte-identical to the validated content)'
                                     if readback_ok else 'MISMATCH (file holds %d bytes)' % len(final)))
    print('REPARSE            %s' % ('OK (json.load of the file just written, %s rows)' % rows_after
                                     if rows_after is not None else 'FAILED'))

    problems = []
    if not readback_ok:
        problems.append('READBACK MISMATCH -- %s does not hold the content this run validated' % path)
    if rows_after is None:
        problems.append('%s no longer parses as JSON -- a human must repair it%s'
                        % (path, ' from %s' % bak if do_bak and os.path.isfile(bak) else ''))
    elif rows_after != rows_before + len(rows):
        problems.append('row count moved %d + %d != %d' % (rows_before, len(rows), rows_after))
    if after < before:
        problems.append('file SHRANK from %d to %d bytes (an append must never shrink the target)'
                        % (before, after))
    if problems:
        _warn(warnings)
        for problem in problems:
            _fail(problem)
        print('appended %d bytes to %s (%d -> %d)  ** REJECTED **'
              % (after - before, path, before, after))
        return 1
    _warn(warnings)
    print('rows %d -> %d in %s (+%d row(s), %d -> %d bytes)'
          % (rows_before, rows_after, path, len(rows), before, after))
    print('appended %d bytes to %s (%d -> %d)' % (after - before, path, before, after))
    return 0



def main(argv=None):
    _utf8(sys.stdout)
    _utf8(sys.stderr)
    argv = list(sys.argv[1:] if argv is None else argv)
    if argv and argv[0] in ('-h', '--help'):
        print(__doc__)
        return 0
    if not argv:
        print(__doc__)
        return _fail('no arguments: <file> is required.')

    argv, text_tokens = _split_text_tokens(argv)
    parser = argparse.ArgumentParser(prog='safe_append.py', description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('path', help='file to append to (opened with mode ab, never w)')
    parser.add_argument('--text-file', dest='text_file',
                        help='read the payload from this file (quote-safe, good for long text)')
    parser.add_argument('--bak', action='store_true',
                        help='keep ONE rolling <path>.bak before appending')
    parser.add_argument('--min-bytes', dest='min_bytes', type=int, default=None,
                        help='fail if fewer than N bytes were appended')
    parser.add_argument('--allow-unbalanced-quotes', dest='allow_unbalanced_quotes',
                        action='store_true',
                        help='accept payload with an odd number of double quotes')
    parser.add_argument('--json-rows', dest='json_rows', action='store_true',
                        help='append row OBJECTS to a JSON array file (load, extend, validate, '
                             'atomic os.replace) instead of a byte append')
    parser.add_argument('--allow-duplicate-ids', dest='allow_duplicate_ids', action='store_true',
                        help='with --json-rows: accept a row whose "id" is already in the file')
    parser.add_argument('--no-bak', dest='no_bak', action='store_true',
                        help='with --json-rows: skip the rolling <path>.bak copy (not recommended)')
    parser.add_argument('--status', dest='status', default=GR.DEFAULT_STATUS,
                        help='with --json-rows: the LEDGER this checks addresses against, READ ONLY '
                             '(default docs/evidence/_audit/status.json)')
    parser.add_argument('--allow-dup-addr', dest='allow_dup_addr', action='store_true',
                        help='with --json-rows: stage a row anyway at an address that already owns '
                             'one. For an intentional ICF/COMDAT fold only -- the default REFUSES.')
    try:
        ns = parser.parse_args(argv)
    except SystemExit:
        return 2

    warnings = []
    from_argv = text_tokens is not None
    # ---- 1. where did the payload come from? --------------------------------
    if text_tokens is not None:
        source = '--text (%d argv token(s) joined with spaces)' % len(text_tokens)
        if not text_tokens:
            return _fail('--text was given with NO value: nothing to append.')
        raw = ' '.join(text_tokens)
    elif ns.text_file:
        source = '--text-file %s' % ns.text_file
        if not os.path.isfile(ns.text_file):
            return _fail('--text-file %s does not exist.' % ns.text_file)
        with open(ns.text_file, 'rb') as handle:
            blob = handle.read()
        try:
            raw = blob.decode('utf-8')
        except UnicodeDecodeError as exc:
            return _fail('--text-file %s is not valid utf-8: %s' % (ns.text_file, exc))
    else:
        source = 'stdin'
        if sys.stdin is None:
            return _fail('no --text/--text-file and no stdin: nothing to append.')
        if sys.stdin.isatty():
            return _fail('no payload: stdin is a terminal. Pipe the text in, or use --text/--text-file.')
        raw = sys.stdin.read()

    text = raw.replace('\r', '').rstrip('\n')
    if not text.strip():
        return _fail('ZERO-LENGTH APPEND REFUSED: payload from %s is empty or whitespace '
                     '(%d raw characters).' % (source, len(raw)))

    if ns.json_rows:
        return _append_json_rows(ns, raw, source, from_argv)

    # ---- 2. quote hygiene: the 2026-10-16 truncation signature -------------
    quotes = text.count('"')
    if quotes % 2 == 1 and not ns.allow_unbalanced_quotes:
        return _fail('payload from %s contains an ODD number (%d) of double quotes -- that is '
                     'the shell quote-swallow signature, the text is probably TRUNCATED. Send it '
                     'via stdin or --text-file, or pass --allow-unbalanced-quotes if it really is '
                     'complete.' % (source, quotes))
    if quotes and from_argv:
        warnings.append('--text payload holds %d double quote(s); the shell may have altered it. '
                        'Prefer stdin or --text-file.' % quotes)
    if from_argv:
        warnings.append('--text is the LEGACY input path: the shell may split it or strip its quotes. '
                        'Check TEXT-PAYLOAD above is what you meant, or re-send via stdin/--text-file.')

    payload = (text + '\n').encode('utf-8')
    if b'\x00' in payload:
        return _fail('payload contains NUL bytes -- refusing to append.')

    # Echo what we ACTUALLY received, before touching the file, so a payload the
    # shell mangled is visible even when the write itself then fails.
    print('TEXT-SOURCE     %s' % source)
    print('TEXT-RECEIVED   %d chars / %d utf-8 bytes' % (len(text), len(payload)))
    print('TEXT-PAYLOAD    "%s"' % _preview(text))

    path = ns.path
    if os.path.isdir(path):
        return _fail('%s is a directory.' % path)
    parent = os.path.dirname(os.path.abspath(path))
    if not os.path.isdir(parent):
        return _fail('parent directory %s does not exist.' % parent)
    bak = path + '.bak'
    before = os.path.getsize(path) if os.path.exists(path) else 0
    if ns.bak and before:
        shutil.copyfile(path, bak)

    with open(path, 'ab') as handle:      # 'ab': append + binary, never whole-file write
        handle.write(payload)
    after = os.path.getsize(path)
    appended = after - before

    # ---- 3. verify from disk, not from the write call ----------------------
    with open(path, 'rb') as handle:
        handle.seek(before)
        got = handle.read(len(payload))
    readback_ok = (got == payload)

    print('BYTES-BEFORE    %d' % before)
    print('BYTES-APPENDED  %d' % appended)
    print('BYTES-AFTER     %d' % after)
    print('BYTES-WANTED    %d' % len(payload))
    print('READBACK        %s' % ('OK (byte-exact at offset %d)' % before if readback_ok
                                  else 'MISMATCH (disk holds: %r)' % got[:80]))

    problems = []
    if after < before:
        problems.append('file SHRANK from %d to %d bytes (append must never shrink the target)'
                        % (before, after))
    if appended == 0:
        problems.append('ZERO-LENGTH APPEND: %d bytes were written but the file size did not change'
                        % len(payload))
    elif appended < len(payload):
        problems.append('short write: %d bytes sent, %d appeared on disk' % (len(payload), appended))
    if not readback_ok:
        problems.append('READBACK MISMATCH at offset %d -- the bytes on disk are not the payload'
                        % before)
    if ns.min_bytes is not None and appended < ns.min_bytes:
        problems.append('appended %d bytes < --min-bytes %d' % (appended, ns.min_bytes))

    if not problems:
        if appended < SHORT_WARN_BYTES:
            warnings.append('only %d bytes appended -- check that is really the whole line.' % appended)
        extra = after - (before + len(payload))
        if extra > 0:
            warnings.append('%d extra byte(s) appeared alongside this append: another agent appended '
                            'concurrently. Expected under parallel writers, not an error.' % extra)
        _warn(warnings)
        print('appended %d bytes to %s (%d -> %d)' % (appended, path, before, after))
        return 0

    _warn(warnings)
    for problem in problems:
        _fail(problem)
    if ns.bak and os.path.isfile(bak) and os.path.getsize(bak) == before \
            and after == before + len(payload):
        os.truncate(path, before)
        print('REPAIR: the bad tail was removed, %s is back to %d bytes (== %s)'
              % (path, before, bak))
    else:
        reasons = []
        if not ns.bak:
            reasons.append('no --bak backup was requested')
        elif not os.path.isfile(bak):
            reasons.append('backup %s is absent' % bak)
        elif os.path.getsize(bak) != before:
            reasons.append('backup size %d != bytes-before %d' % (os.path.getsize(bak), before))
        if after != before + len(payload):
            reasons.append('the file holds %d byte(s) more than this append wrote: a concurrent writer'
                           % (after - before - len(payload)))
        print('REPAIR: NOT attempted (%s). A human must inspect %s before anything else writes to it.'
              % ('; '.join(reasons), path))
    print('appended %d bytes to %s (%d -> %d)  ** REJECTED **'
          % (appended, path, before, after))
    return 1


if __name__ == '__main__':
    sys.exit(main())
