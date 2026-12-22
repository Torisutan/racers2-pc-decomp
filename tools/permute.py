"""permute.py - search source permutations of near-matching functions with cpp_permuter (docs/ai/tooling.md).

  python tools/permute.py 0xADDR [0xADDR ...] [--seconds 60] [--jobs 5] [--backend sp5]
  python tools/permute.py --selftest      swaps two statements in DONE functions; the search must undo it

Works on copies under scratch/permute/0xADDR/ and never writes src/. Score 0 = same bytes outside relocations; each such
hit is re-checked with match_function_2.py and its diff is printed. A HIT IS A LEAD, NOT SOURCE (rule 0): it says which
expression or statement to look at. Apply a spelling only with dev-source evidence (PS2 twin, MAP, sibling code).

Setup once per machine: docs/ai/tooling.md, row cpp_permuter. Run with tools/.venv/Scripts/python.exe (needs capstone)."""
import argparse, difflib, json, os, re, shutil, socketserver, sqlite3, struct, subprocess, sys, threading, time
from concurrent.futures import ThreadPoolExecutor
import match_function_2 as M
try:
    import capstone
    from capstone.x86 import X86_OP_IMM
except ImportError:
    sys.exit('permute: capstone is missing; run with tools/.venv/Scripts/python.exe (docs/ai/tooling.md)')

EXE = os.environ.get('LR2_PERMUTER') or os.path.join(M.ROOT, 'tools', '.venv', 'permuter', 'cpp_permuter.exe')
OUT = os.path.join(M.ROOT, 'scratch', 'permute')
NOSCORE = 99999
MD = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
MD.detail = True
# The permuter starts one scoring process per candidate and Python start-up dominated the run, so this small client
# (built with the vendored VC6) asks the scoring server in this process instead.
CLIENT = r'''#include <winsock.h>
#include <stdio.h>
#include <stdlib.h>
int main(int c, char **v)
{
    WSADATA w; SOCKET s; struct sockaddr_in a = {0}; char b[4096]; int n;
    if (c < 6 || strlen(v[2]) + strlen(v[3]) > 3500) { puts("99998"); return 1; }
    WSAStartup(0x101, &w);
    s = socket(AF_INET, SOCK_STREAM, 0);
    a.sin_family = AF_INET; a.sin_port = htons((unsigned short)atoi(v[1])); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(s, (struct sockaddr *)&a, sizeof a)) { puts("99998"); return 1; }
    n = sprintf(b, "%s\t%s\t%s\t%s\n", v[2], v[3], v[4], v[5]);
    send(s, b, n, 0);
    n = recv(s, b, 4095, 0);
    if (n <= 0) { puts("99997"); return 1; }
    b[n] = 0; fputs(b, stdout); return 0;
}
'''


def is_jump(x):
    return x.group(capstone.CS_GRP_JUMP) and x.operands and x.operands[0].type == X86_OP_IMM


def our_insns(code, rel):
    out = []
    for x in MD.disasm(code, 0):
        b, r = bytearray(x.bytes), [q for q in rel if x.address <= q < x.address + x.size]
        for q in r:
            for j in range(q - x.address, min(x.size, q - x.address + 4)):
                b[j] = 0
        out.append((x.mnemonic if not r and is_jump(x) else bytes(b), x.mnemonic))     # a jump target moves with layout
    return out


def og_insns(code):
    out = []
    for x in MD.disasm(code, 0):
        b = bytearray(x.bytes)
        for off in (x.disp_offset, x.imm_offset):                 # operands that look like image addresses, and calls
            if off and off + 4 <= x.size and (x.bytes[0] == 0xE8 or 0x401000 <= struct.unpack_from('<I', b, off)[0] < 0x700000):
                b[off:off + 4] = bytes(4)
        k = bytes(b)
        if is_jump(x):
            k = x.mnemonic if 0 <= x.operands[0].imm <= len(code) else bytes(b[:1]) + bytes(4)
        out.append((k, x.mnemonic))
    return out


def score(obj, label, va, size):
    """0 = identical outside relocations; else 60 per extra/missing instruction, 20 per other mnemonic, 5 per operand."""
    with open(obj, 'rb') as f:
        c = M.coff_obj(f.read())
    M._coff_cache.clear()                                          # keyed by content: would keep every candidate
    s = next((s for s in c['symbols'] if s['name'] == label and s['secnum'] > 0), None)
    if s is None:
        return NOSCORE
    sec, v = c['sections'][s['secnum'] - 1], s['value']
    end = min([y['value'] for y in c['symbols'] if y['secnum'] == s['secnum'] and y['value'] > v
               and not y['name'].startswith(('$', '.'))] + [sec['rawsize']])
    code = c['data'][sec['ptrraw'] + v:sec['ptrraw'] + end]
    rel = [r[0] - v for r in sec['relocs'] if v <= r[0] < end]
    og = bytes(M.retail_read(va, size))
    if len(code) >= size:
        a, b = bytearray(code[:size]), bytearray(og)
        for q in rel:
            for j in range(q, min(size, q + 4)):
                a[j] = b[j] = 0
        if a == b and not code[size:].strip(b'\x90\xcc'):
            return 0
    A, B, n = our_insns(code.rstrip(b'\x90'), rel), og_insns(og), 0
    for t, i1, i2, j1, j2 in difflib.SequenceMatcher(None, [x[0] for x in A], [x[0] for x in B], autojunk=False).get_opcodes():
        for q in range(max(i2 - i1, j2 - j1) if t != 'equal' else 0):
            n += 60 if i1 + q >= i2 or j1 + q >= j2 else 20 if A[i1 + q][1] != B[j1 + q][1] else 5
    return max(n, 1)


class Handler(socketserver.StreamRequestHandler):
    def handle(self):
        try:
            o, label, va, size = self.rfile.readline().decode().rstrip('\n').split('\t')
            r = score(o, label, int(va, 16), int(size))
        except Exception:
            r = NOSCORE - 3
        try:
            self.wfile.write(f'{r}\n'.encode())
        except OSError:
            pass                                                   # the search was stopped while this was scored


class Server(socketserver.ThreadingTCPServer):
    daemon_threads, request_queue_size = True, 64


def client():
    d = os.path.join(M.CACHE, 'permute')
    os.makedirs(d, exist_ok=True)
    src, exe = os.path.join(d, 'client.c'), os.path.join(d, 'client.exe')
    if not (os.path.exists(exe) and os.path.exists(src) and open(src).read() == CLIENT):
        with open(src, 'w') as f:
            f.write(CLIENT)
        b = M.toolchain_bin('base')
        r = M.run([os.path.join(b, 'CL.EXE'), '/nologo', '/O2', 'client.c', '/link', 'wsock32.lib'], cwd=d,
                  env=dict(os.environ, PATH=b + os.pathsep + os.environ['PATH'], INCLUDE=M._include_path([]), LIB=M.SP6_LIB))
        if r.returncode or not os.path.exists(exe):
            os.remove(src)
            sys.exit('permute: the scoring client did not build\n' + r.stdout + r.stderr)
    return exe


def rows(where, args=()):
    c = sqlite3.connect('file:' + os.path.join(M.ROOT, 'docs/evidence/_db/lr2.sqlite').replace('\\', '/') + '?mode=ro', uri=True)
    return [dict(pc=pc, size=size, src=src.replace('\\', '/'), name=re.match(r'[~\w:]+(?:operator\s*[^\s(]+)?', name).group(0),
                 flags=flags.split(' (')[0] if flags and flags.startswith('/') else M.DEFAULT_FLAGS, label=json.loads(lab) if lab else None)
            for pc, size, src, name, flags, lab in c.execute(
                "SELECT f.pc,f.size,f.src,f.ps2_name,f.flags,x.json FROM fn f LEFT JOIN fn_field x ON x.key=f.key AND x.field='obj_label' "
                "WHERE f.src LIKE '%.cpp' AND f.size>0 AND f.ps2_name GLOB '[~A-Za-z_]*' AND " + where, args)]


def prepare(r, text, work, backend):
    """Write the source copy and its compile script, compile it, pick the label. Sets r['score'] or r['error']."""
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work + '/src')                                     # not beside the output: the permuter mirrors this folder
    r.update(work=work, copy=work + '/src/' + os.path.basename(r['src']), cc=work + '/cc.cmd')
    with open(r['copy'], 'w', encoding='latin1', newline='') as f:
        f.write(text)
    b = M.toolchain_bin(backend)
    inc = M._include_path([os.path.dirname(os.path.join(M.ROOT, r['src']))])
    with open(r['cc'], 'w') as f:
        f.write(f'@echo off\nsetlocal\nset "PATH={b};%PATH%"\nset "INCLUDE={inc}"\n"{b}\\CL.EXE" {r["flags"]} /Fo"%~f2" "%~f1"\n')
    obj = work + '/base.obj'
    p = subprocess.run([r['cc'], r['copy'], obj], capture_output=True, text=True)
    if p.returncode or not os.path.exists(obj):
        r['error'] = 'does not compile: ' + p.stdout[-200:]
        return r
    cls, _, m = r['name'].rpartition('::')
    cls = cls.split('::')[-1]
    pat = '??0' + cls + '@@' if cls and m == cls else '??1' + cls + '@@' if m.startswith('~') else f'?{m}@{cls}@@' if cls else f'?{m}@@'
    with open(obj, 'rb') as f:
        names = {s['name'] for s in M.coff_obj(f.read())['symbols'] if s['secnum'] > 0}
    best = min([(score(obj, n, r['pc'], r['size']), n) for n in names if n == r['label'] or n.startswith(pat)], default=(NOSCORE, None))
    r['score'], r['label'] = best
    if best[0] >= NOSCORE:
        r['error'] = 'no matching symbol in the object'
    return r


def search(r, seconds, port, cl):
    out, log = r['work'] + '/out', r['work'] + '/log.txt'
    cmd = [EXE, '-s', r['copy'], '-f', r['name'], '-c', f'{r["cc"]} {{src}} {{obj}}'.replace('/', '\\'),
           '--score-cmd', f'"{cl}" {port} {{obj}} "{r["label"]}" {r["pc"]:x} {r["size"]}', '-j', '1', '-o', out]
    with open(log, 'w') as f:
        p = subprocess.Popen(cmd, cwd=r['work'], stdin=subprocess.DEVNULL, stdout=f, stderr=subprocess.STDOUT)
        end = time.time() + seconds
        while p.poll() is None and time.time() < end:
            if any(d.startswith('output-0-') for d in (os.listdir(out) if os.path.isdir(out) else [])):
                time.sleep(0.5)                                    # let it finish writing the hit
                break
            time.sleep(0.5)
        if p.poll() is None:
            subprocess.run(['taskkill', '/T', '/F', '/PID', str(p.pid)], capture_output=True)
        p.wait()
    r['found'] = sorted((int(m.group(1)), out + '/' + d) for d in (os.listdir(out) if os.path.isdir(out) else [])
                        if (m := re.match(r'output-(\d+)-', d)))
    with open(log, errors='replace') as f:
        r['log'] = f.read()[-300:]
    return r


def strict(r, path, backend):
    p = subprocess.run([sys.executable, os.path.join(M.ROOT, 'tools', 'match_function_2.py'), '--src', path, '--func', r['label'],
                        '--og-va', hex(r['pc']), '--og-size', hex(r['size']), '--inc', 'include', '--inc', os.path.dirname(r['src']),
                        '--backend', backend, '--flags', r['flags'], '--brief'], cwd=M.ROOT, capture_output=True, text=True, errors='replace')
    return next((x for x in p.stdout.splitlines() if x.startswith('RESULT')), 'RESULT: none')


def run(todo, seconds, jobs):
    cl, srv = client(), Server(('127.0.0.1', 0), Handler)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    try:
        with ThreadPoolExecutor(jobs) as ex:
            return list(ex.map(lambda r: search(r, seconds, srv.server_address[1], cl), todo))
    finally:
        srv.shutdown()


def read(path):
    with open(path, encoding='latin1', newline='') as f:
        return f.read()


def selftest(seconds, jobs, backend):
    asg = r'^\s+(?:\w[\w ]*[ *&]+)?([\w>.\-]+) = [^;(]+;\s*(//.*)?$'
    todo, t0 = [], time.time()
    for r in rows("f.state='DONE' AND f.backend=? AND f.size BETWEEN 80 AND 260 AND f.ps2_name LIKE '%::%' ORDER BY f.pc%997", (backend,)):
        if len(todo) == 4 or time.time() - t0 > 30:
            break
        text = read(os.path.join(M.ROOT, r['src']))
        m = re.search(r'\n[^\n;/]*\b' + re.escape(r['name']) + r'\([^;{]*\)[^;{]*\{.*?\n\}', text, re.S)
        L = m.group(0).split('\n') if m else []
        for i in range(1, len(L) - 1):
            a, b = re.match(asg, L[i]), re.match(asg, L[i + 1])
            if a and b and not re.search(r'\b' + re.escape(a.group(1)) + r'\b', L[i + 1]):
                N = L[:i] + [L[i + 1], L[i]] + L[i + 2:]
                w = f'{OUT}/selftest/{r["pc"]:#x}'.replace('\\', '/')
                if prepare(r, text, w, backend).get('score') != 0:
                    break                                          # the unbroken source must score 0
                prepare(r, text.replace(m.group(0), '\n'.join(N)), w, backend)
                if 0 < r.get('score', 0) < 2000 and 'error' not in r:
                    todo.append(r)
                    break
    ok = 0
    for r in run(todo, seconds, jobs):
        hit = bool(r['found']) and r['found'][0][0] == 0 and 'PASS' in strict(r, r['found'][0][1] + '/source.cpp', backend)
        ok += hit
        print(f"  {'ok  ' if hit else 'MISS'} {r['pc']:#x} {r['name']}: broken {r['score']} -> {r['found'][0][0] if r['found'] else 'nothing: ' + r['log']}")
    print(f'permute selftest: {ok} of {len(todo)} broken functions restored')
    return 0 if todo and ok * 2 >= len(todo) else 1                # the search is random: demand half


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('addr', nargs='*'), ap.add_argument('--seconds', type=int, default=60), ap.add_argument('--backend', default='sp5')
    ap.add_argument('--jobs', type=int, default=5, help='functions searched at once'), ap.add_argument('--selftest', action='store_true')
    a = ap.parse_args()
    if not os.path.exists(EXE):
        sys.exit(f'permute: {EXE} is missing; see docs/ai/tooling.md, row cpp_permuter')
    if a.selftest:
        return selftest(min(a.seconds, 45), min(a.jobs, 4), a.backend)
    if not a.addr:
        ap.error('give at least one address, or --selftest')
    todo = []
    for x in a.addr:
        got = rows('f.pc=?', (int(x, 16),))
        if len(got) != 1:
            print(f'  {x}: no single named row with a .cpp source')
            continue
        r = prepare(got[0], read(os.path.join(M.ROOT, got[0]['src'])), f'{OUT}/{got[0]["pc"]:#x}'.replace('\\', '/'), a.backend)
        if 'error' in r or r['score'] == 0:
            print(f"  {x} {r['name']}: {r.get('error', 'already identical')}")
            continue
        todo.append(r)
    for r in run(todo, a.seconds, a.jobs) if todo else []:
        best = r['found'][0] if r['found'] else None
        print(f"  {r['pc']:#x} {r['name']}: {r['score']} -> {best[0] if best else 'no improvement'}" + (f'   {best[1]}' if best else '   ' + r['log'][-120:].strip().replace('\n', ' | ')))
        if best and best[0] == 0:
            v = best[1] + '/source.cpp'
            print('    strict matcher:', strict(r, v, a.backend))
            for l in list(difflib.unified_diff(read(r['copy']).splitlines(), read(v).splitlines(), lineterm='', n=0))[2:40]:
                print('    ' + l)
            print('    LEAD ONLY: needs dev-source evidence before it goes into src/ (rule 0)')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
