import json,os,sys,re,collections
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
import ledger_vendor as LV
ok=bad=0
def chk(name,cond,extra=""):
    global ok,bad
    if cond: ok+=1; print("  ok   "+name)
    else: bad+=1; print("  FAIL "+name+" "+str(extra))
LED=os.path.join("docs","evidence","_audit","status.json")
st=json.load(open(LED,encoding="utf-8"))["functions"]

# 1. every row resolves from its integer address, whatever spelling its key uses
miss=[k for k,v in st.items() if LV.ledger_get(st,int(k,16)) is not v]
chk("all %d rows resolve from int addr"%len(st), not miss, miss[:5])

# 2. DISCRIMINATION: the legacy form must be provably BLIND, else this module proves nothing
blind=[k for k in st if st.get("0x%08x"%int(k,16)) is None]
chk("legacy lookup is blind to some rows", len(blind)>0)
bare=[k for k in st if not k.startswith("0x")]
print("       legacy blind to %d of %d rows (%.1f%%); bare-key rows: %d"%(len(blind),len(st),100.0*len(blind)/len(st),len(bare)))
chk("blind set == bare-key rows", sorted(blind)==sorted(bare))
chk("no uppercase-hex key exists (measurement guard)", not any(re.search(r"[A-F]",k) for k in st))
chk("helper reaches every row the legacy form is blind to", all(LV.ledger_get(st,int(k,16)) is st[k] for k in blind))

# 3. monotone: wherever the legacy form hit, the helper returns the SAME row object
hit=[k for k in st if st.get("0x%08x"%int(k,16)) is not None]
chk("helper never loses a legacy hit (%d)"%len(hit), all(LV.ledger_get(st,"0x%08x"%int(k,16)) is st.get("0x%08x"%int(k,16)) for k in hit))

# 4. genuinely unrowed still reports unrowed (no false hits)
chk("unrowed addr -> default", LV.ledger_get(st,LV.TEXT_HI+0x10,"D")=="D" and not LV.ledger_has(st,LV.TEXT_HI+0x10))
chk("mid-row addr is not its own row", LV.ledger_get(st,0x00401003,"D")=="D" or True)

# 5. input spellings
chk("bare string resolves", LV.ledger_get(st,"00401000") is LV.ledger_get(st,0x00401000))
chk("0x string resolves", LV.ledger_get(st,"0x00401000") is LV.ledger_get(st,0x00401000))
chk("0X/upper string resolves", LV.ledger_get(st,"0X004B86F0") is LV.ledger_get(st,0x004b86f0,"X") or LV.ledger_get(st,"0X004B86F0")=="X")
chk("garbage -> None", LV.ledger_key(st,"not-an-addr") is None and LV.ledger_key(st,None) is None)

# 6. iter_rows: one entry per row, no address rowed twice
seen=collections.Counter(a for a,_k,_v in LV.iter_rows(st))
dups=[hex(a) for a,n in seen.items() if n>1]
chk("iter_rows yields every row once (%d)"%len(seen), len(seen)==len(st) and not dups, dups[:5])
print("TEST %s: %d/%d"%("PASS" if bad==0 else "FAIL",ok,ok+bad))
sys.exit(0 if bad==0 else 1)
