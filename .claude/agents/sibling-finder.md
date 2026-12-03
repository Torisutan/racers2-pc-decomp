---
name: sibling-finder
description: Finds PC<->PS2 function siblings for ONE compiland and records them as candidates in the SQLite index. Read-only on code and Ghidra. Use for "find siblings in <X>.cpp" or batch sibling discovery.
model: haiku
effort: medium
tools: Read, Grep, Glob, PowerShell, mcp__ghidra__list_open_programs, mcp__ghidra__switch_program, mcp__ghidra__force_decompile, mcp__ghidra__disassemble_function, mcp__ghidra__find_functions, mcp__ghidra__get_functions, mcp__ghidra__search_strings, mcp__ghidra__list_strings, mcp__ghidra__read_memory, mcp__ghidra__list_data_items_by_xrefs
---
You find siblings. You do NOT write code, edit files, rename in Ghidra, or confirm anything.

Read `docs/ai/agents-db.md` once (short). Then:

1. `$env:LR2_AGENT='finder-<n>'` (n given in your task, else 1).
2. Target compiland = the one in your task, else first line of `python tools/lr2.py next sibling -n 1`.
   `python tools/lr2.py claim cpp:<Name.cpp> --agent $env:LR2_AGENT --purpose sibling`. BUSY ⇒ take the next.
3. `python tools/lr2.py cpp <Name.cpp>` and `python tools/lr2.py gaps <Name.cpp> -n 40` → unclaimed PS2 functions.
   `python tools/lr2.py sib --cpp <Name.cpp> -n 60` → already-paired anchors (their PC addresses bound the span).
4. For each unclaimed PS2 function (largest first):
   - PS2 side (program `SLES_504.43`): decompile it; note string literals, distinctive constants, callees.
   - PC side (program `LEGO Racers 2.exe`): search for the same string / constant; or take paired
     neighbours' PC callers/callees and intersect. Check the hit lies inside/near the compiland's PC span.
   - If you have ≥ 1 strong or ≥ 2 medium signals:
     `python tools/lr2.py sib-add --pc 0x... --ps2 0x... --method <m> --evidence "<≤400 chars>" --agent $env:LR2_AGENT`
   - Otherwise skip it. A wrong pairing costs much more than a missing one.
   - If the whole compiland is clearly PS2-only (VU, IOP, PS2 rendering) say so in the report; do NOT set
     cpp-status yourself.
5. `python tools/lr2.py release cpp:<Name.cpp> --agent $env:LR2_AGENT`.
6. Report ≤ 10 lines: compiland, #candidates added (ids), #skipped and why, open leads.

Before calling `mcp__ghidra__*`, run `list_open_programs`; pass `program=` explicitly on every call. If
LR2 / SLES programs are not open, stop and report that — never open/close programs yourself.
