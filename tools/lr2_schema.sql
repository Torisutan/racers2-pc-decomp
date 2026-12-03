-- LEGO Racers 2 decomp index (SQLite). Source of truth = docs/evidence/_db/lr2.sqlite,
-- committed text form = docs/evidence/_db/dump/*.jsonl (tools/lr2db.py dump|load).
-- Addresses: *_addr TEXT columns are VERBATIM legacy strings (round-trip with status.json);
-- integer columns (pc, ps2, addr) are the canonical, query-able form.

PRAGMA foreign_keys = ON;

CREATE TABLE IF NOT EXISTS db_info (key TEXT PRIMARY KEY, value TEXT);

-- status.json top-level keys other than "functions", in original order (value = JSON text)
CREATE TABLE IF NOT EXISTS meta (key TEXT PRIMARY KEY, ord INTEGER NOT NULL, json TEXT NOT NULL);

-- ---------------------------------------------------------------- oracle side (PS2)
CREATE TABLE IF NOT EXISTS ps2_symbol (
  id       INTEGER PRIMARY KEY,
  addr     INTEGER NOT NULL,
  size     INTEGER NOT NULL,
  section  TEXT NOT NULL,          -- .text .data .rodata .bss .sdata .sbss ...
  kind     TEXT NOT NULL,          -- func | data | vtable | rtti | literal | label
  name     TEXT NOT NULL,          -- linker-demangled name from LR2.MAP region 3
  owner    TEXT NOT NULL,          -- source file (compiland) e.g. 'scTriangle.cpp'
  class    TEXT,                   -- 'cFoo' for 'cFoo::Bar(...)'
  map_line INTEGER NOT NULL
);
CREATE INDEX IF NOT EXISTS ix_ps2_addr  ON ps2_symbol(addr);
CREATE INDEX IF NOT EXISTS ix_ps2_owner ON ps2_symbol(owner);
CREATE INDEX IF NOT EXISTS ix_ps2_name  ON ps2_symbol(name);
CREATE INDEX IF NOT EXISTS ix_ps2_class ON ps2_symbol(class);

-- LR2.MAP reference tree + "Unreferenced symbols" (mangled, CodeWarrior/GNU-v2 style, NO address).
-- unref=1: dead-stripped on PS2 -> may still exist on PC as a name-only sibling.
CREATE TABLE IF NOT EXISTS ps2_ref (
  id INTEGER PRIMARY KEY, mangled TEXT NOT NULL, kind TEXT, scope TEXT, owner TEXT,
  unref INTEGER NOT NULL, map_line INTEGER NOT NULL
);
CREATE INDEX IF NOT EXISTS ix_ref_mangled ON ps2_ref(mangled);
CREATE INDEX IF NOT EXISTS ix_ref_owner ON ps2_ref(owner);

CREATE TABLE IF NOT EXISTS compiland (
  cpp        TEXT PRIMARY KEY,     -- PS2 owner name, == one OG .obj == one src/ file
  ps2_lo     INTEGER, ps2_hi INTEGER, ps2_nfunc INTEGER, ps2_ndata INTEGER,
  pc_lo      INTEGER, pc_hi  INTEGER,
  pc_bound_src TEXT,               -- how pc_lo/hi were established (rows | 2pi-marker | measured ...)
  src_path   TEXT,                 -- canonical src/ file for this compiland
  status     TEXT,                 -- open | complete | platform-excluded | vendored
  note       TEXT
);

-- ---------------------------------------------------------------- target side (PC)
CREATE TABLE IF NOT EXISTS pc_func (
  addr INTEGER PRIMARY KEY, size INTEGER, name TEXT, extent_src TEXT, is_thunk INTEGER DEFAULT 0
);
CREATE TABLE IF NOT EXISTS pc_global (
  addr INTEGER PRIMARY KEY, size INTEGER, section TEXT, type TEXT, name TEXT
);
CREATE TABLE IF NOT EXISTS call_edge (
  side TEXT NOT NULL, caller INTEGER NOT NULL, callee INTEGER NOT NULL, site INTEGER,
  PRIMARY KEY (side, caller, callee, site)
);
CREATE INDEX IF NOT EXISTS ix_call_callee ON call_edge(side, callee);
CREATE TABLE IF NOT EXISTS xref_str (
  side TEXT NOT NULL, func INTEGER NOT NULL, str_addr INTEGER NOT NULL, text TEXT,
  PRIMARY KEY (side, func, str_addr)
);
CREATE INDEX IF NOT EXISTS ix_xstr_text ON xref_str(text);

-- ---------------------------------------------------------------- legacy function ledger
-- One row per status.json "functions" entry; exact round trip.
CREATE TABLE IF NOT EXISTS fn (
  key       TEXT PRIMARY KEY,      -- exact status.json key
  ord       INTEGER NOT NULL,      -- original order in status.json
  pc        INTEGER NOT NULL,      -- canonical int address
  ps2       INTEGER,               -- canonical int ps2 address (NULL if none / unparsable)
  size      INTEGER,               -- canonical int pc_size
  state     TEXT,
  ps2_name  TEXT,
  owner     TEXT,
  src       TEXT,
  backend   TEXT,
  flags     TEXT,
  golden    TEXT,
  field_order TEXT NOT NULL        -- JSON array: original key order of the row object
);
CREATE INDEX IF NOT EXISTS ix_fn_pc    ON fn(pc);
CREATE INDEX IF NOT EXISTS ix_fn_ps2   ON fn(ps2);
CREATE INDEX IF NOT EXISTS ix_fn_state ON fn(state);
CREATE INDEX IF NOT EXISTS ix_fn_owner ON fn(owner);
CREATE INDEX IF NOT EXISTS ix_fn_src   ON fn(src);
-- every row field NOT promoted to a column above, plus verbatim forms of pc_addr/pc_size/ps2_addr
-- (value = JSON text). Long prose (evidence, notes, match ...) lives here, off the hot path.
CREATE TABLE IF NOT EXISTS fn_field (
  key TEXT NOT NULL REFERENCES fn(key) ON DELETE CASCADE,
  field TEXT NOT NULL, json TEXT NOT NULL,
  PRIMARY KEY (key, field)
);

-- ---------------------------------------------------------------- the sibling index
-- PC <-> PS2 correspondence, functions AND globals. One row per proposed pairing.
CREATE TABLE IF NOT EXISTS sibling (
  id         INTEGER PRIMARY KEY,
  kind       TEXT NOT NULL,        -- func | global | vtable
  pc         INTEGER NOT NULL,
  ps2        INTEGER,              -- ps2 address (NULL for PC-only)
  ps2_name   TEXT,
  owner      TEXT,                 -- compiland
  method     TEXT NOT NULL,        -- legacy | string | callgraph | vtable | rtti | const | ratio | order | manual
  confidence TEXT NOT NULL,        -- legacy | candidate | confirmed | refuted
  evidence   TEXT,                 -- SHORT (<= ~300 chars). Long prose -> fn_field/evidence files
  found_by   TEXT, verified_by TEXT,
  ts         TEXT NOT NULL DEFAULT (strftime('%Y-%m-%dT%H:%M:%S','now'))
);
CREATE UNIQUE INDEX IF NOT EXISTS ux_sib ON sibling(kind, pc, ps2);
CREATE INDEX IF NOT EXISTS ix_sib_ps2   ON sibling(ps2);
CREATE INDEX IF NOT EXISTS ix_sib_owner ON sibling(owner);
CREATE INDEX IF NOT EXISTS ix_sib_conf  ON sibling(confidence);

-- ---------------------------------------------------------------- byte-match results
CREATE TABLE IF NOT EXISTS match (
  pc INTEGER NOT NULL, src TEXT, backend TEXT, flags TEXT,
  golden_ver TEXT, skel_pct REAL, cf_pct REAL, verdict TEXT,   -- BYTE-OK STRICT BYTEDIFF SLICE ...
  tool TEXT, ts TEXT NOT NULL DEFAULT (strftime('%Y-%m-%dT%H:%M:%S','now')),
  reason TEXT,                     -- why not clean (floor class, FLOOR-RAW cause, ...)
  PRIMARY KEY (pc, ts)
);

-- ---------------------------------------------------------------- coordination
CREATE TABLE IF NOT EXISTS claim (
  target TEXT PRIMARY KEY,         -- '0x0050c410' or 'cpp:scTriangle.cpp' or 'build'
  agent TEXT NOT NULL, purpose TEXT,
  ts TEXT NOT NULL DEFAULT (strftime('%Y-%m-%dT%H:%M:%S','now')),
  expires TEXT NOT NULL
);
CREATE TABLE IF NOT EXISTS tool (
  name TEXT PRIMARY KEY, purpose TEXT, status TEXT,   -- core | validated | suspect | archived
  validated_ts TEXT, superseded_by TEXT, note TEXT
);
