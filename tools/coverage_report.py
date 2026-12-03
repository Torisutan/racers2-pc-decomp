#!/usr/bin/env python
"""Read-only coverage + ownership report for the LR2 ledger. Built 2026-10-19 by the coordinator.

WHY. Every cycle the coverage numbers were re-derived by ad-hoc scripts, and each one quietly chose
a denominator. That is how "42.9 percent of functions" and "50.1 percent of functions" both got
published in the same hour: one counted the 910 five-byte CRT dynamic-init thunks as functions and
one did not. This tool is the single place those numbers are computed, with every denominator named
on the page. It writes nothing and runs no compiler.

DENOMINATORS (printed, never assumed):
  TEXT   the .text extent of retail LEGO Racers 2.exe, taken from the PE section headers.
  VEND   rows in state VENDORED -- vendored CRT, out of scope for byte identity.
  GAME   TEXT - VEND. The canonical denominator for percentages.
  FUNCS  ledger rows that are real functions, i.e. NOT state VENDORED and NOT a 5-byte CRT thunk.
         The CRT-thunk population is printed separately so its size is visible, not hidden.

OWNERSHIP. Every TEXT byte is classified as owned by exactly one row, or UNOWNED. Unowned bytes are
not an error: deliberate pad after a terminator belongs to no row by ledger convention. But the
large unowned runs ARE the remaining discoverable coverage, so they are listed biggest-first.

Exit codes: 0 clean. 1 if a row lies outside TEXT, if two rows overlap, or if the run is otherwise
incoherent -- an ownership report that cannot fail is not a check.
"""
import argparse,json,os,struct,sys

EXE=os.environ.get("LR2_EXE") or os.path.join("docs","reference","LR2","LEGO Racers 2.exe")
LEDGER=os.environ.get("OPS_STATUS_JSON") or os.path.join("docs","evidence","_audit","status.json")
WRITTEN={"DONE","REIMPLEMENTED","DECOMPILED"}

def pe_sections(path):
    b=open(path,"rb").read()
    e=struct.unpack_from("<I",b,0x3c)[0]
    assert b[e:e+4]==b"PE\0\0", "not a PE"
    nsec=struct.unpack_from("<H",b,e+6)[0]
    optsz=struct.unpack_from("<H",b,e+20)[0]
    magic=struct.unpack_from("<H",b,e+24)[0]
    # ImageBase sits at optional-header +28 for PE32 and +24 for PE32+. Getting this wrong shifts
    # every address by 0x2C0000 and makes the whole report confidently wrong.
    imagebase=(struct.unpack_from("<Q",b,e+24+24)[0] if magic==0x20b
               else struct.unpack_from("<I",b,e+24+28)[0])
    off=e+24+optsz
    out=[]
    for i in range(nsec):
        s=b[off+i*40:off+i*40+40]
        name=s[:8].rstrip(b"\0").decode("ascii","replace")
        vsize,vaddr,rawsize,praw=struct.unpack_from("<IIII",s,8)
        out.append(dict(name=name,vaddr=vaddr,vsize=vsize,rawsize=rawsize,praw=praw))
    return imagebase,out

def size_of(v):
    try: return int((v.get("pc_size") or "0").strip(),16)
    except Exception: return 0

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--top",type=int,default=15,help="how many largest unowned runs to print")
    ap.add_argument("--min-run",type=int,default=16,help="unowned runs shorter than this are pad-sized noise")
    ap.add_argument("--json",action="store_true")
    a=ap.parse_args()

    base,secs=pe_sections(EXE)
    text=[s for s in secs if s["name"]==".text"][0]
    t0=base+text["vaddr"]
    # VirtualSize is the section's extent. SizeOfRawData is file-ALIGNED and is padded up, so using
    # it invents tail bytes that no row can ever own.
    tsize=text["vsize"] or text["rawsize"]
    t1=t0+tsize
    TEXT=t1-t0
    img=open(EXE,"rb").read()
    def at(va): return img[va-base]

    st=json.load(open(LEDGER,encoding="utf-8-sig"))
    fns=st["functions"]
    rows=[]; badkey=0
    for k,v in fns.items():
        if not k.startswith("0x"): badkey+=1
        rows.append((int(k,16),size_of(v),k,v.get("state","?")))
    rows.sort()

    # OWNERSHIP IS ASSIGNMENT, NOT SUMMATION. A byte two rows both claim is counted ONCE, resolved
    # in favour of a banked row (DONE first) so byte identity can never be UNDER-reported by a wider
    # row that merely starts earlier. The conflict is tallied and named: resolving silently would
    # hide a ledger defect. See ev-adjudicate-row-overlap-0051aa70-inside-0051a098.
    prio={"DONE":0,"REIMPLEMENTED":1,"DECOMPILED":2}
    ordered=sorted([r for r in rows if r[1]],key=lambda r:(prio.get(r[3],9),r[0]))
    own=[None]*TEXT
    overlap=[]; outside=[]
    for ad,sz,k,s in ordered:
        if ad<t0 or ad+sz>t1: outside.append((hex(ad),hex(ad+sz),s)); continue
        for i in range(ad-t0,ad+sz-t0):
            if own[i] is None: own[i]=k
            elif own[i]!=k: overlap.append((t0+i,own[i],k))
    owner_state={k:s for _,_,k,s in rows}
    cnt={}
    for ad,sz,k,s in rows: cnt[s]=cnt.get(s,0)+1
    byt={}
    for i in range(TEXT):
        k=own[i]
        if k is None: continue
        s=owner_state.get(k,"?"); byt[s]=byt.get(s,0)+1
    vend=byt.get("VENDORED",0)
    crt=[r for r in rows if not r[2].startswith("0x")]
    crt_bytes=sum(sz for ad,sz,k,s in rows if not k.startswith("0x"))
    GAME=TEXT-vend
    banked=byt.get("DONE",0)
    written=sum(byt.get(s,0) for s in WRITTEN)
    funcs=len(rows)-len(crt)-cnt.get("VENDORED",0)

    runs=[]; i=0
    while i<TEXT:
        if own[i] is None:
            j=i
            while j<TEXT and own[j] is None: j+=1
            runs.append((t0+i,j-i)); i=j
        else: i+=1
    unowned=sum(l for _,l in runs)
    big=[r for r in runs if r[1]>=a.min_run]
    big.sort(key=lambda r:-r[1])
    padbytes=unowned-sum(l for _,l in big)

    if a.json:
        print(json.dumps(dict(text=TEXT,vend=vend,game=GAME,banked=banked,written=written,
              rows=len(rows),funcs=funcs,crt_rows=len(crt),crt_bytes=crt_bytes,
              unowned=unowned,big_runs=len(big),pad_below_min=padbytes,
              by_state_bytes=byt,by_state_count=cnt,
              overlap=len(overlap),outside=len(outside)),indent=1))
    else:
        print("COVERAGE  retail .text 0x%08x..0x%08x"%(t0,t1))
        print("  TEXT  .text                        %11s B"%format(TEXT,","))
        print("  VEND  VENDORED CRT (out of scope)  %11s B"%format(vend,","))
        print("  GAME  denominator = TEXT - VEND    %11s B"%format(GAME,","))
        print()
        print("  BANKED  DONE (byte-verified)       %11s B  %5.2f%% of GAME  %5.2f%% of TEXT"%(
              format(banked,","),100.0*banked/GAME,100.0*banked/TEXT))
        print("  WRITTEN DONE+REIMP+DECOMPILED      %11s B  %5.2f%% of GAME"%(format(written,","),100.0*written/GAME))
        print()
        print("  rows %s (of which %d CRT-thunk scaffolding rows / %s B, %d VENDORED)"%(
              format(len(rows),","),len(crt),format(crt_bytes,","),cnt.get("VENDORED",0)))
        print("  FUNCS real functions (rows - CRT thunks - VENDORED) = %s"%format(funcs,","))
        for s in sorted(byt,key=lambda x:-byt[x]):
            print("     %-12s n=%-6s %11s B"%(s,cnt[s],format(byt[s],",")))
        print()
        print("  OWNERSHIP  unowned .text bytes %s in %d runs (%d runs >= %d B, %s B below that = pad)"%(
              format(unowned,","),len(runs),len(big),a.min_run,format(padbytes,",")))
        for ad,l in big[:a.top]:
            nxt=""
            print("     %s +0x%-5x (%-7s B)"%(hex(ad),l,format(l,",")))
    problems=0
    if outside:
        print("PROBLEM: %d rows lie outside .text: %s"%(len(outside),outside[:5])); problems+=1
    if overlap:
        print("PROBLEM: %d bytes claimed by 2+ rows. Counted ONCE below, resolved toward the banked row."%len(overlap))
        seen=set()
        for ad,a,b in overlap:
            if (a,b) in seen: continue
            seen.add((a,b))
            print("     kept=%s(%s)  excluded-from-total=%s(%s)  first at %s"%(
                  a,owner_state.get(a),b,owner_state.get(b),hex(ad)))
        problems+=1
    c=st.get("counts") or {}
    if c.get("total_tracked") not in (len(fns),None):
        print("NOTE: counts block stale (total_tracked %s vs %d rows). Run check_counts_block.py."%(
              c.get("total_tracked"),len(fns)))
    print("VERDICT: %s"%("COHERENT" if not problems else "%d PROBLEM(S)"%problems))
    return 1 if problems else 0

if __name__=="__main__": sys.exit(main())
