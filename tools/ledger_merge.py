"""ledger_merge.py - three-way ROW merge of a collaborator's ledger changes into the local SQLite index.

The public mirror carries the ledger as docs/evidence/_db/dump/<table>.jsonl (header line = columns, one JSON row per
line). fetch_repos.py hands this module the dump at the clone's OLD commit (base) and the NEW upstream commit (theirs);
"ours" is the live DB. Per natural key:
  theirs == base           -> nothing changed upstream
  ours   == theirs         -> already have it
  ours   == base (or both absent)  -> APPLY theirs (insert/update)
  otherwise                -> CONFLICT (both changed the row): ours is kept, the row is reported
Upstream deletions are reported, never applied. Local numbering is not compared and is reassigned on insert:
fn.ord (status.json order -> appended at the end), sibling.id (autoincrement).

Returns the applied fn rows that are DONE but whose golden file is missing locally, so the caller can regenerate
them (a v2 golden IS the OG slice: `match_function_2 --bless` rebuilds it from this machine's retail exe).

  python tools/ledger_merge.py --selftest     merge rules on a scratch DB
"""
import json, os, sqlite3, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
DB = os.path.join(ROOT, "docs", "evidence", "_db", "lr2.sqlite")
# table -> (natural key columns, local-numbering columns ignored in comparisons)
TABLES = {
    "fn": (("key",), ("ord",)),
    "fn_field": (("key", "field"), ()),
    "match": (("pc", "ts"), ()),
    "sibling": (("kind", "pc", "ps2"), ("id",)),
}


def parse(text):
    if not text:
        return None, {}
    lines = text.decode("utf-8") .splitlines() if isinstance(text, bytes) else text.splitlines()
    cols = json.loads(lines[0])
    return cols, [json.loads(l) for l in lines[1:] if l.strip()]


def keyed(cols, rows, keys, skip):
    ki = [cols.index(k) for k in keys]
    vi = [i for i, c in enumerate(cols) if c not in skip]
    return {tuple(r[i] for i in ki): tuple(r[i] for i in vi) for r in rows}


def merge_table(con, table, base_text, theirs_text):
    keys, skip = TABLES[table]
    cols, trows = parse(theirs_text)
    if cols is None:
        return {"applied": 0, "conflicts": [], "deleted": 0, "applied_keys": []}
    bcols, brows = parse(base_text)
    base = keyed(bcols, brows, keys, skip) if bcols == cols else {}
    theirs = keyed(cols, trows, keys, skip)
    vcols = [c for c in cols if c not in skip]
    ours = keyed(vcols, [list(r) for r in con.execute(f"SELECT {','.join(vcols)} FROM {table}")], keys, ())
    rep = {"applied": 0, "conflicts": [], "deleted": sum(1 for k in base if k not in theirs), "applied_keys": []}
    norm = lambda v: None if v is None else json.loads(json.dumps(v))
    for k, t in theirs.items():
        b, o = base.get(k), ours.get(k)
        t, b, o = norm(t), norm(b), norm(o)
        if t == b or o == t:
            continue
        if o != b:
            rep["conflicts"].append(k)
            continue
        row = dict(zip(vcols, t))
        if table == "fn" and o is None:
            row["ord"] = (con.execute("SELECT COALESCE(MAX(ord),0)+1 FROM fn").fetchone()[0])
        if o is None:
            con.execute(f"INSERT INTO {table}({','.join(row)}) VALUES({','.join('?' * len(row))})", list(row.values()))
        else:
            sets = [c for c in row if c not in keys]
            where = " AND ".join(f"{c} IS ?" for c in keys)
            con.execute(f"UPDATE {table} SET {','.join(c + '=?' for c in sets)} WHERE {where}",
                        [row[c] for c in sets] + list(k))
        rep["applied"] += 1
        rep["applied_keys"].append(k)
    return rep


def merge(blobs, db=DB):
    """blobs: {table: (base_bytes|None, theirs_bytes)}. Returns (report, missing_goldens)."""
    con = sqlite3.connect(db)
    out, missing = {}, []
    with con:
        for t in TABLES:
            if t in blobs:
                out[t] = merge_table(con, t, *blobs[t])
        for (key,) in out.get("fn", {}).get("applied_keys", []):
            r = con.execute("SELECT pc,size,state,src,golden FROM fn WHERE key=?", (key,)).fetchone()
            if r and r[2] == "DONE" and r[4] and not os.path.exists(os.path.join(ROOT, r[4])):
                missing.append(r)
    con.close()
    return out, missing


def selftest():
    import tempfile
    d = tempfile.mkdtemp()
    db = os.path.join(d, "t.sqlite")
    con = sqlite3.connect(db)
    con.execute("CREATE TABLE fn(key TEXT PRIMARY KEY, ord INT, pc INT, size INT, state TEXT, src TEXT, golden TEXT)")
    con.execute("CREATE TABLE sibling(id INTEGER PRIMARY KEY, kind TEXT, pc INT, ps2 INT, confidence TEXT)")
    con.executemany("INSERT INTO fn VALUES(?,?,?,?,?,?,?)", [("a", 1, 1, 4, "IDENTIFIED", "s", ""),
                                                            ("b", 2, 2, 4, "IDENTIFIED", "s", ""),
                                                            ("c", 3, 3, 4, "IDENTIFIED", "s", "")])
    con.execute("INSERT INTO sibling VALUES(7,'func',1,10,'candidate')")
    con.commit()
    con.close()
    H = '["key","ord","pc","size","state","src","golden"]\n'
    base = H + '["a",1,1,4,"IDENTIFIED","s",""]\n["b",2,2,4,"IDENTIFIED","s",""]\n["c",3,3,4,"IDENTIFIED","s",""]\n'
    theirs = (H + '["a",1,1,4,"DONE","s","nogold/x.match"]\n["b",2,2,4,"DONE","s",""]\n'
              '["c",3,3,4,"IDENTIFIED","s",""]\n["d",9,4,4,"IDENTIFIED","s",""]\n')
    # local edit to b (conflict expected), a untouched (apply), d new (insert with local ord 4)
    con = sqlite3.connect(db)
    con.execute("UPDATE fn SET state='REIMPLEMENTED' WHERE key='b'")
    con.commit()
    con.close()
    SH = '["id","kind","pc","ps2","confidence"]\n'
    sb = SH + '[3,"func",1,10,"candidate"]\n'
    st = SH + '[3,"func",1,10,"confirmed"]\n[4,"func",2,20,"candidate"]\n'
    rep, miss = merge({"fn": (base.encode(), theirs.encode()), "sibling": (sb.encode(), st.encode())}, db)
    con = sqlite3.connect(db)
    got = dict(con.execute("SELECT key,state FROM fn"))
    ordd = con.execute("SELECT ord FROM fn WHERE key='d'").fetchone()[0]
    sib = con.execute("SELECT id,pc,confidence FROM sibling ORDER BY pc").fetchall()
    con.close()
    ok = (got == {"a": "DONE", "b": "REIMPLEMENTED", "c": "IDENTIFIED", "d": "IDENTIFIED"} and ordd == 4
          and rep["fn"]["conflicts"] == [("b",)] and [m[0] for m in miss] == [1]
          and sib[0] == (7, 1, "confirmed") and sib[1][1:] == (2, "candidate"))
    print("SELFTEST", "PASS" if ok else "FAIL", got, ordd, rep["fn"]["conflicts"], sib, [m[0] for m in miss])
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(selftest() if "--selftest" in sys.argv else (print(__doc__) or 0))
