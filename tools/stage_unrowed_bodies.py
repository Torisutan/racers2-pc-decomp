#!/usr/bin/env python
"""Stage unrowed bodies from a stageable-rows artifact into status.json.

Built 2026-10-19 by the coordinator so that the largest unlocked coverage item --
docs/evidence/_audit/unrowed-159-stageable-rows-2026-10-19.json, 159 bodies / 22,207 B of
game code that no ledger row owns -- stops being a hand edit and becomes one gated command.

DRY RUN IS THE DEFAULT. Nothing is written unless --write is passed.

SAFETY MODEL (every predicate is RECOMPUTED here; the artifact's own claims are not trusted):
  1. The build lock must be HELD, and if --expect-holder is given, held by that owner. Staging
     writes status.json, which an implementation agent also writes when it banks a function, so
     the two writers must not interleave.
  2. No staged address may already be a ledger key IN EITHER KEY FORM. The ledger has two key
     forms (5,372 keys are "0x"+8 lowercase hex, 910 are bare 8-hex -- see
     docs/evidence/_audit/ledger-key-form-910-thunk-rows-2026-10-19.md). A tool that checks only
     the canonical form would miss a collision with a bare-key row, so this checks both.
  3. No existing ledger row may START strictly inside a staged extent (that would mean the
     staged body swallows a row that already owns bytes).
  4. The ledger must round-trip byte-identically BEFORE any edit, which proves the writer can
     reproduce the file's exact byte form (CRLF, indent=1, no BOM, no trailing newline). If this
     fails the tool refuses to write, because a "correct" edit would still rewrite 16 MB.
  5. After writing, the file is re-read and every count re-asserted. A failed post-verification
     restores the pre-write copy automatically.

The staged rows carry NO name: the artifact's naming supply was measured empty, so any name
would be invented. ps2_name/ps2_addr stay empty and the role string goes in `notes` as a TODO.
"""
import argparse,json,os,shutil,sys,time

AUD=os.path.join("docs","evidence","_audit")
# Both paths are overridable by environment variable, matching the convention tools/ops_queue.py already
# uses (OPS_QUEUE_PATH / OPS_QUEUE_LOCK). That is what makes the write path and every failure arm
# testable against a COPY instead of against the real 16 MB ledger.
LEDGER=os.environ.get("OPS_STATUS_JSON") or os.path.join(AUD,"status.json")
LOCKF=os.environ.get("OPS_QUEUE_LOCK") or os.path.join(AUD,"ops_build.lock")

def load_ledger_bytes():
    with open(LEDGER,"rb") as fh: raw=fh.read()
    return raw

def dump_ledger(obj):
    return json.dumps(obj,indent=1,ensure_ascii=False).replace("\n","\r\n").encode("utf-8")

def size_of(v):
    try: return int((v.get("pc_size") or "0").strip(),16)
    except Exception: return 0

def read_lock():
    # The build lock moved to the SQLite claim table (`lr2.py claim build`); the ops_build.lock file is
    # the pre-DB form and no longer exists. Accept a live DB claim first, the legacy file second.
    try:
        import sqlite3, datetime
        db=os.path.join(os.path.dirname(AUD),"_db","lr2.sqlite")
        if os.path.exists(db):
            r=sqlite3.connect(db).execute("SELECT agent,expires FROM claim WHERE target='build'").fetchone()
            if r and (not r[1] or r[1]>datetime.datetime.now().strftime("%Y-%m-%dT%H:%M:%S")):
                return {"who":r[0]}
    except Exception:
        pass
    if not os.path.exists(LOCKF): return None
    try:
        with open(LOCKF,encoding="utf-8-sig") as fh: return json.load(fh)
    except Exception:
        with open(LOCKF,encoding="utf-8-sig") as fh: return {"who":fh.read().strip()}

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--artifact",default=os.path.join(AUD,"unrowed-159-stageable-rows-2026-10-19.json"))
    ap.add_argument("--write",action="store_true",help="actually mutate status.json (default: dry run)")
    ap.add_argument("--expect-holder",default=None,help="refuse unless the build lock is held by this exact owner")
    ap.add_argument("--limit",type=int,default=0,help="stage only the first N rows by stage_order (partial session); 0 = all")
    ap.add_argument("--roundtrip-test",action="store_true",help="only prove the writer reproduces the ledger byte-for-byte, then exit")
    a=ap.parse_args()

    raw=load_ledger_bytes()
    st=json.loads(raw.decode("utf-8"))
    fns=st["functions"]
    rt=dump_ledger(st)
    if rt!=raw:
        print("REFUSING: the ledger does not round-trip byte-identically, so writing it would "
              "rewrite the whole file. Fix the form first. First diff at byte",
              next(i for i in range(min(len(rt),len(raw))) if rt[i]!=raw[i]))
        return 4
    print("FORM: ledger round-trips byte-identically (%d B, CRLF, indent=1, no BOM, no trailing NL) -- PASS"%len(raw))
    if a.roundtrip_test: return 0

    art=json.load(open(a.artifact,encoding="utf-8"))
    rows=[(int(r["pc_addr"],16),int(r["pc_size"],16),r) for r in art["rows"]]
    rows.sort(key=lambda t:(t[2].get("stage_order",999),t[0]))
    if a.limit: rows=rows[:a.limit]

    lk=read_lock()
    holder=(lk or {}).get("who")
    if a.write:
        if not holder:
            print("REFUSING: the build lock is not held. Staging writes status.json, which an "
                  "implementation agent also writes. Acquire the lock first."); return 3
        if a.expect_holder and holder!=a.expect_holder:
            print("REFUSING: build lock is held by %r, not %r."%(holder,a.expect_holder)); return 3
    print("LOCK: %s"%(("held by "+str(holder)) if holder else "NOT HELD"))

    canon_keys=set(int(k,16) for k in fns)
    led=sorted((int(k,16),int(k,16)+size_of(v),k) for k,v in fns.items())
    starts=[x[0] for x in led]
    import bisect
    dup=[];swallow=[]
    for ad,sz,r in rows:
        if ad in canon_keys: dup.append(hex(ad))
        lo=bisect.bisect_left(starts,ad); hi=bisect.bisect_left(starts,ad+sz)
        for i in range(lo,hi):
            if led[i][0]!=ad: swallow.append((hex(ad),hex(ad+sz),hex(led[i][0]),led[i][2]))
    newbyte=sum(sz for _,sz,_ in rows)
    print("PLAN: stage %d rows, %s new bytes"%(len(rows),format(newbyte,",")))
    print("  addresses already a ledger key (both key forms): %d %s"%(len(dup),dup[:5]))
    print("  existing row starts inside a staged extent:      %d %s"%(len(swallow),swallow[:5]))
    if dup or swallow:
        if len(dup)==len(rows) and not swallow:
            print("NOTHING TO DO: all %d staged addresses are already ledger keys. This artifact "
                  "has already been staged -- staging is deliberately not idempotent-per-row, so a "
                  "second run refuses rather than double-counting bytes."%len(dup))
            return 0
        print("REFUSING: the artifact and the ledger disagree about who owns these bytes. "
              "Adjudicate by address before staging. already-keyed=%d swallowed=%s"%(len(dup),swallow[:5]))
        return 2

    before_total=len(fns); before_bytes=sum(size_of(v) for v in fns.values())
    if not a.write:
        print("DRY RUN -- nothing written. Expected after: rows %d->%d, bytes %s->%s"%(
            before_total,before_total+len(rows),format(before_bytes,","),
            format(before_bytes+newbyte,",")))
        return 0

    tmp=os.path.join(os.environ.get("TEMP",os.getcwd()),"stage_unrowed_backup_status.json")
    shutil.copyfile(LEDGER,tmp)
    print("BACKUP: %s"%tmp)
    ts=time.strftime("%Y-%m-%d %H:%M")
    artname=os.path.basename(a.artifact)
    added=0
    for ad,sz,r in rows:
        key="0x%08x"%ad
        if key in fns: continue
        fns[key]={"pc_addr":key,"pc_size":"0x%x"%sz,"ps2_name":"","ps2_addr":None,
                  "owner":"(unrowed body recovered from %s)"%artname,
                  "state":"IDENTIFIED","src":"",
                  "evidence":a.artifact.replace("\\","/"),
                  "notes":"Staged %s by tools/stage_unrowed_bodies.py from %s (parent packet: %s). "
                          "Extent and terminator reproduced by that run's independent linear sweep; "
                          "pad_after_bytes=%d excluded from pc_size. NO NAME ASSERTED -- the artifact's "
                          "naming supply measured empty, so any name here would be invented. Role: %s. "
                          "Closing check: re-run the linear sweep at 0x%08x and confirm the extent ends on "
                          "the recorded terminator %r; if a vtable or literal supplies a name, LR2.MAP must "
                          "attest it 1:1 before it is used."%(
                              ts,artname,os.path.basename(str(art.get("source_packet",""))),
                              int(r.get("pad_after_bytes",0)),str(r.get("names_todo","TODO"))[:160],ad,
                              str(r.get("terminator",""))),
                  "updated":ts}
        added+=1
    st["updated"]=ts
    c=st.get("counts")
    if isinstance(c,dict):
        c["total_tracked"]=len(fns)
        by={}
        for v in fns.values(): by[v.get("state","?")]=by.get(v.get("state","?"),0)+1
        c["by_state"]=by
    out=dump_ledger(st)
    with open(LEDGER,"wb") as fh: fh.write(out); fh.flush(); os.fsync(fh.fileno())
    back=json.loads(load_ledger_bytes().decode("utf-8"))
    bf=back["functions"]
    ok=(len(bf)==before_total+added
        and sum(size_of(v) for v in bf.values())==before_bytes+newbyte
        and all(("0x%08x"%ad) in bf for ad,_,_ in rows))
    if not ok:
        shutil.copyfile(tmp,LEDGER)
        print("POST-VERIFY FAILED -- restored %s"%tmp); return 5
    print("WROTE: rows %d->%d, bytes %s->%s, %d rows added. Re-read and re-asserted OK."%(
        before_total,len(bf),format(before_bytes,","),format(sum(size_of(v) for v in bf.values()),","),added))
    print("NEXT: run tools/check_ledger_form.py, tools/check_dup_addr.py, tools/check_golden_binding.py "
          "and tools/check_counts_block.py, then index_evidence.py.")
    return 0

if __name__=="__main__":
    sys.exit(main())
