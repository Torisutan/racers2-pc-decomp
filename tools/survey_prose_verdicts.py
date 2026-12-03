"""t965 -- survey which live residue entries are ALREADY dispositioned in the ledger.

Writes two files, because a hit count is not a judgement: every candidate must be READ
with its quoted context before it can be called settled.
"""
import importlib.util
import json
import os
import re

REPO = 'C:/Games/decompLR2.rep'
# t976 -- OUTPUT GOES TO THE CURRENT DIRECTORY, NOT NEXT TO THE SCRIPT. When this survey was
# a scratchpad script those were the same place; promoting it to tools/ silently split them,
# so it wrote fresh buckets into tools/ while a reader kept parsing STALE copies in the
# scratchpad -- and a whole tick was read against pre-suppression data before the
# disposition check caught it. Anything that writes a report must put it where the caller is.
OUT = os.getcwd()
os.chdir(REPO)
OUT = OUT if os.path.isdir(OUT) else REPO

spec = importlib.util.spec_from_file_location('pick_residue', REPO + '/tools/pick_residue.py')
pr = importlib.util.module_from_spec(spec)
spec.loader.exec_module(pr)

g = pr.load_compiland_set()
map_text = open(g['MAP'], 'rb').read().decode('latin-1', 'replace')
per = pr.text_rows(map_text)

excluded = dict(g['PS2_ONLY_COMPILANDS'])
excluded.update(pr.T963_PS2_ONLY)

live = []
for comp, entries in per.items():
    if comp in excluded:
        continue
    for addr, size, name in entries:
        # disposition() returns a REASON when the entry is unrowed, None when disposed of.
        if not pr.disposition(g, addr, size, name):
            continue
        live.append((comp, addr, size, name))
live.sort()

st = json.loads(open('docs/evidence/_audit/status.json', 'rb').read().decode('latin-1'))['functions']

# Deliberately broad. This only BUCKETS for reading; it decides nothing.
# t974 -- 'ALSO COVERS' and 'SETTLES' were MISSING from this list, so two settled verdicts
# (cGreenHudArrowThing::~cGreenHudArrowThing, cWorld::~cWorld) landed in bucket B and were
# read with less care than bucket A. The two-tier read is only safe if tier 1 catches the
# real phrasings -- and the ledger's phrasing vocabulary is wider than any list I guess at.
# READ BUCKET B WITH EQUAL CARE; the bucketing is a reading aid, never a filter.
STRONG = re.compile(
    r'NO PC BODY|no PC body|NOT PC WORK|PS2-ONLY|PS2 ONLY|EXCLUD|exclusion|excluded|'
    r'standing refusal|REFUS|no PC counterpart|does not exist on PC|NO ROOM|'
    r'inapplicable|INLINED|fold|ALSO COVERS|COVERS|SETTLES|SETTLED|never emitted|'
    r'NEVER EMITTED|not open|NOT OPEN', re.I)

strong, weak = [], []
for comp, addr, size, name in live:
    found = []
    for k, v in st.items():
        for field in ('evidence', 'notes', 'match'):
            t = v.get(field) or ''
            if not isinstance(t, str):
                t = json.dumps(t)
            # t973 -- MATCH THE BARE Class::Method TOO. The ledger routinely records a
            # verdict under the bare spelling while the oracle carries the full parameter
            # list, so a full-name-only search MISSES those verdicts entirely. That is how
            # t965 missed t934's closure of sInitSoundEffect::sInitSoundEffect.
            i = t.find(name)
            if i < 0 and '(' in name:
                bare = name.split('(')[0]
                if len(bare) > 8:          # avoid matching a trivially short prefix
                    i = t.find(bare)
            if i >= 0:
                found.append((k, field, i, t))
                break
    if not found:
        continue
    k, field, i, t = found[0]
    win = t[max(0, i - 450):i + 800]
    rec = (comp, addr, size, name, k, field, win, len(found))
    (strong if STRONG.search(win) else weak).append(rec)


def dump(path, title, recs):
    with open(path, 'w', encoding='utf-8') as f:
        f.write('%s: %d\n\n' % (title, len(recs)))
        for comp, addr, size, name, k, field, win, n in recs:
            f.write('### %s\n' % comp)
            f.write('    %s  ps2 %s size 0x%x   [%d row(s); first: %s .%s]\n'
                    % (name, addr, size, n, k, field))
            f.write('    ...%s...\n\n' % win.replace('\n', ' '))


dump(os.path.join(OUT, 'bucketA.txt'), 'BUCKET A -- disposition marker near the mention', strong)
dump(os.path.join(OUT, 'bucketB.txt'), 'BUCKET B -- mentioned, no disposition marker nearby', weak)
print('live %d  mentioned %d  bucketA %d  bucketB %d'
      % (len(live), len(strong) + len(weak), len(strong), len(weak)))
