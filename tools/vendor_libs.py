"""vendor_libs.py - static libraries of the third-party sources the retail exe was linked with (docs/ai/third-party.md).

libogg and libvorbis 1.0rc1 and the DirectShow base classes of the DX8 SDK, unchanged, with the file lists and release
options of their own Visual C++ projects. /MT instead of their /MD because the game links LIBCMT. Used by check_link.py
only; built once into the matcher cache, never published.

  python tools/vendor_libs.py            build what is missing and print the paths"""
import os, re, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
import match_function_2 as M

REF = os.path.join(M.ROOT, 'docs', 'reference')
OGG, VORBIS = (os.path.join(REF, 'xiph-2001', x) for x in ('libogg-1.0rc1', 'libvorbis-1.0rc1'))
BASE = os.path.join(REF, 'dx8', 'samples', 'multimedia', 'directshow', 'baseclasses')
OPT = '/nologo /c /MT /GX /O2 /DNDEBUG /DWIN32 /D_MBCS /D_LIB '
LIBS = {'ogg': (os.path.join(OGG, 'win32', 'ogg_static.dsp'), OPT + '/W2 /D_WIN32', [os.path.join(OGG, 'include')]),
        'vorbis': (os.path.join(VORBIS, 'win32', 'vorbis_static.dsp'), OPT + '/W2 /D_WIN32',
                   [os.path.join(VORBIS, 'include'), os.path.join(OGG, 'include'), os.path.join(VORBIS, 'lib')]),
        'strmbase': (os.path.join(BASE, 'baseclasses.dsp'), OPT + '/W3 /D_WIN32_DCOM', [BASE])}


def build(name, backend='sp5', jobs=3):
    """Path of the library, or None when its sources are not on this machine; SystemExit when one does not compile."""
    dsp, flags, inc = LIBS[name]
    out = os.path.join(M.CACHE, 'vendor_libs', backend)
    lib = os.path.join(out, name + '.lib')
    if os.path.exists(lib) or not os.path.exists(dsp):
        return lib if os.path.exists(lib) else None
    os.makedirs(out, exist_ok=True)
    binp = M.toolchain_bin(backend)
    env = dict(os.environ, PATH=binp + os.pathsep + os.environ.get('PATH', ''), INCLUDE=M._include_path(inc))
    srcs = [os.path.normpath(os.path.join(os.path.dirname(dsp), x)) for x in re.findall(r'SOURCE=(\S+\.c(?:pp)?)', open(dsp).read())]

    def one(s):
        o = os.path.join(out, f'{name}_{os.path.splitext(os.path.basename(s))[0]}.obj')
        r = M.run([os.path.join(binp, 'CL.EXE'), *flags.split(), '/Fo' + o, s], cwd=out, env=env)
        if r.returncode:
            raise SystemExit(f'{name}: {os.path.basename(s)} does not compile: {(r.stdout + r.stderr)[-300:]}')
        return o
    with ThreadPoolExecutor(jobs) as ex:
        objs = list(ex.map(one, srcs))
    r = M.run([os.path.join(binp, 'LINK.EXE'), '/lib', '/nologo', '/out:' + lib, *objs], cwd=out, env=env)
    if r.returncode or not os.path.exists(lib):
        raise SystemExit(f'{name}.lib: {(r.stdout + r.stderr)[-300:]}')
    return lib


if __name__ == '__main__':
    for n in LIBS:
        print(n, build(n) or 'sources missing, see docs/ai/third-party.md')
