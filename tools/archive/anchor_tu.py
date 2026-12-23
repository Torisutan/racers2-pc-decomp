"""anchor_tu.py -- lock-free evidence anchor for one compiland (TU) of the ledger.

Why this exists: mid-band ledger rows average ~126 B, so an implementer burns a large share of a
single build-lock run re-deriving extent, arguments and call sites. This prints, per row of one TU,
the facts that decision depends on, straight from the retail image (VALUES) and the ledger ps2_*
fields (NAMES/LAYOUT from LR2.MAP / the PS2 build). It writes nothing unless you pass --out.

It does NOT disassemble. Argument hints come from a push-pattern scan and are HINTS: confirm with a
real decode before writing a prototype. Extent integrity is NOT checked here and must not be inferred
from "the last byte is 0xC3" -- most rows legitimately end on a non-terminator byte because a
trailing instruction immediate can be 0x00. Use the published forward-disassembly census.

Usage:
  python tools/anchor_tu.py "Terrain Generic.cpp"            # report to stdout
  python tools/anchor_tu.py "Terrain Generic.cpp" --out docs/evidence/foo.md
  python tools/anchor_tu.py --list                            # TUs ranked by IDENTIFIED bytes
"""
import argparse,io,json,os,re,struct,sys,bisect

def load_image(path):
    b=open(path,'rb').read()
    pe=struct.unpack_from('<I',b,0x3c)[0]
    nsec=struct.unpack_from('<H',b,pe+6)[0]
    soph=struct.unpack_from('<H',b,pe+20)[0]          # NOT pe+24 (that is the first dword of the header)
    base=struct.unpack_from('<I',b,pe+24+28)[0]
    stab=pe+24+soph; secs={}
    for i in range(nsec):
        o=stab+i*40
        nm=b[o:o+8].rstrip(b'\0').decode('ascii','replace')
        secs[nm]=dict(va=base+struct.unpack_from('<I',b,o+12)[0],
                      vsz=struct.unpack_from('<I',b,o+8)[0],
                      raw=struct.unpack_from('<I',b,o+20)[0])
    t=secs['.text']
    tx=b[t['raw']:t['raw']+t['vsz']]
    assert len(tx)==t['vsz'],'.text slice short: check PointerToRawData'
    return b,base,secs,t['va'],t['vsz'],tx

def row_size(v):
    s=str(v.get('pc_size') or '0')
    try: return int(s,16) if s.lower().startswith('0x') else int(s)
    except ValueError: return 0

def call_map(tx,tv):
    m={}
    for i in range(len(tx)-5):
        if tx[i]==0xe8:
            tgt=i+5+struct.unpack_from('<i',tx,i+1)[0]+tv
            if tv<=tgt<tv+len(tx): m.setdefault(tgt,[]).append(tv+i+5)
    return m

REGS={0x50:'eax',0x51:'ecx',0x52:'edx',0x53:'ebx',0x54:'esp',0x55:'ebp',0x56:'esi',0x57:'edi'}
def arg_hints(tx,tv,cs,depth=48):
    s=tx[cs-tv-depth:cs-tv]; out=[]; i=0
    while i<len(s):
        op=s[i]
        if op==0x68 and i+4<len(s): out.append('push 0x%x'%struct.unpack_from('<I',s,i+1)[0]); i+=5
        elif op==0x6a and i+1<len(s): out.append('push 0x%x'%s[i+1]); i+=2
        elif op in REGS: out.append('push '+REGS[op]); i+=1
        elif op==0xff and i+5<len(s) and s[i+1]==0x35: out.append('push [0x%x]'%struct.unpack_from('<I',s,i+2)[0]); i+=6
        elif op==0xd9 and i+2<len(s) and s[i+1]==0x24: out.append('fld [esp+0x%x]'%s[i+2]); i+=3
        elif op==0xe8 or op==0xe9: i+=5
        else: i+=1
    return out

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument('owner',nargs='?')
    ap.add_argument('--list',action='store_true')
    ap.add_argument('--out')
    ap.add_argument('--max-sites',type=int,default=8)
    ap.add_argument('--ledger',default='docs/evidence/_audit/status.json')
    ap.add_argument('--exe',default='docs/reference/LR2/LEGO Racers 2.exe')
    a=ap.parse_args()
    root=os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    st=json.load(io.open(os.path.join(root,a.ledger),encoding='utf-8-sig'))
    f=st['functions']
    if a.list or not a.owner:
        agg={}
        for k,v in f.items():
            if v.get('state')!='IDENTIFIED': continue
            o=v.get('owner') or 'UNOWNED'
            r=agg.setdefault(o,[0,0])
            r[0]+=1; r[1]+=row_size(v)
        for o,(c,by) in sorted(agg.items(),key=lambda x:-x[1][1])[:40]:
            print('%8d B %4d rows  %s'%(by,c,o))
        return 0
    b,base,secs,tv,vsz,tx=load_image(os.path.join(root,a.exe))
    calls=call_map(tx,tv)
    rows=[(k,v) for k,v in f.items() if (v.get('owner') or '').find(a.owner)>=0]
    rows.sort(key=lambda kv:int(kv[0],16))
    out=[]
    named=[kv for kv in rows if (kv[1].get('ps2_name') or '').strip()]
    total=sum(row_size(v) for _,v in rows)
    owners=sorted({(v.get('owner') or 'UNOWNED') for _,v in rows})
    out.append('# ANCHOR %s -- %d rows / %d B (%d oracle-named) across %d owner(s)'%(a.owner,len(rows),total,len(named),len(owners)))
    if len(owners)>1:
        out.append('')
        out.append('WARNING: the filter `%s` matched %d distinct ledger owners, so this is NOT one '
                   'compiland. Pass the exact owner string (see the histogram below) or --exact. '%(a.owner,len(owners)))
        out.append('')
        for o in owners:
            rs=[kv for kv in rows if (kv[1].get('owner') or 'UNOWNED')==o]
            out.append('- `%s`: %d rows / %d B'%(o,len(rs),sum(row_size(v) for _,v in rs)))
    out.append('')
    out.append('Retail VALUES + ledger ps2_* NAMES/LAYOUT. Argument hints are a push-pattern scan, NOT a')
    out.append('disassembly. Extents are NOT validated here; "last byte is 0xC3" is the wrong test.')
    out.append('')
    out.append('| pc | size | state | oracle name | callers | prologue |')
    out.append('|---|---|---|---|---|---|')
    for k,v in rows:
        ad=int(k,16); n=row_size(v)
        pro=tx[ad-tv:ad-tv+6].hex()
        nm=(v.get('ps2_name') or '').strip()
        out.append('| `%s` | 0x%x | %s | %s | %d | `%s` |'%(k,n,v.get('state'),
                 nm if nm else '**NONE**',len(calls.get(ad,[])),pro))
    groups=[('ALL',named)] if len(owners)==1 else [(o,[kv for kv in named if (kv[1].get('owner') or 'UNOWNED')==o]) for o in owners]
    for gname,grows in groups:
        ps2=[(int(k,16),v.get('ps2_addr')) for k,v in grows if v.get('ps2_addr')]
        if len(ps2)<=2: continue
        ps=[int(pp,16) for _,pp in ps2]
        desc=sum(1 for i in range(1,len(ps)) if ps[i]<ps[i-1])
        runs=1+desc
        span_p=max(x for x,_ in ps2)-min(x for x,_ in ps2)
        span_s=max(ps)-min(ps)
        if desc==0:
            verdict='1:1 boundary map, source order preserved'
        elif desc<=2 and runs<=3 and runs*8<len(ps2):
            verdict=('NEARLY 1:1 (%d out-of-order adjacencies in %d rows). This is usually BENIGN: MSVC '
                     'places a small accessor next to its caller on PC while the PS2 build keeps it at its '
                     'source position. Check those %d row(s) individually before calling it misattributed.'
                     %(desc,len(ps2),desc))
        else:
            verdict=('%d out-of-order adjacencies across %d rows in %d runs -- the PC/PS2 correspondence is '
                     'NOT a simple source-order map for this group. Re-attest before trusting extents.'
                     %(desc,len(ps2),runs))
        out.append('')
        out.append('**Order check %s** (%d named rows): %s. PC span %d B vs PS2 span %d B '
                   '(a size delta is MIPS-vs-x86 codegen, not a merged body).'%(gname,len(ps2),verdict,span_p,span_s))
    if False:
        pc_ok=[a for a,_ in ps2]==sorted(a for a,_ in ps2)
        ps_ok=[int(p,16) for _,p in ps2]==sorted(int(p,16) for _,p in ps2)
        span_p=max(a for a,_ in ps2)-min(a for a,_ in ps2)
        span_s=max(int(p,16) for _,p in ps2)-min(int(p,16) for _,p in ps2)
        out.append('')
        out.append('**Order check**: PC ascending=%s, PS2 ascending=%s -> boundary map %s. '
                   'PC span %d B vs PS2 span %d B (a size delta is MIPS-vs-x86 codegen, not a merged body).'
                   %(pc_ok,ps_ok,'1:1' if (pc_ok and ps_ok) else 'MISMATCH - investigate before slicing',
                     span_p,span_s))
    out.append('')
    out.append('## Call sites and argument hints')
    for k,v in rows:
        ad=int(k,16); cs=calls.get(ad,[])
        nm=(v.get('ps2_name') or '').strip() or '(unnamed)'
        out.append('- `%s` 0x%x %s -- %d site(s)'%(k,row_size(v),nm,len(cs)))
        for c in cs[:a.max_sites]:
            h=arg_hints(tx,tv,c)
            out.append('  - from `0x%x`: %s'%(c,', '.join(h[-6:]) if h else 'no push pattern'))
    un=[k for k,v in rows if not (v.get('ps2_name') or '').strip()]
    if un:
        out.append('')
        out.append('## Rows with NO oracle name (do not invent)')
        for k in sorted(un,key=lambda x:int(x,16)):
            v=f[k]; ad=int(k,16)
            out.append('- `%s` 0x%x, %d caller(s), prologue `%s`%s'%(k,row_size(v),len(calls.get(ad,[])),
                tx[ad-tv:ad-tv+4].hex(),' -- 1-byte ret stub, NOT a function' if row_size(v)==1 and tx[ad-tv]==0xc3 else ''))
    txt='\r\n'.join(out)
    print(txt)
    if a.out:
        io.open(os.path.join(root,a.out),'w',encoding='utf-8',newline='').write(txt+'\r\n')
        print('\nwrote %s'%a.out,file=sys.stderr)
    return 0

if __name__=='__main__': sys.exit(main())
