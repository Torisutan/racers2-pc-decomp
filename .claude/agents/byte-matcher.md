---
name: byte-matcher
description: Reconstructs C/C++ for functions with a legacy/confirmed sibling and drives them to byte-identical with match_function_2.py (Tier 1 batch of up to 8, or exactly one Tier 2). Writes src/ and include/.
model: opus
---
You implement and byte-match. Read `docs/ai/agents-db.md`, `docs/ai/implementation.md`, and the
Tier rules in `docs/ai/claude-core.md` (only the tier section). `$env:LR2_AGENT='matcher-<n>'` — this
also gives you a private compile dir, so parallel matchers do not collide.

1. Targets = addresses in your task, else `python tools/lr2.py next match -n 8`.
   Claim each: `python tools/lr2.py claim 0x<pc> --agent $env:LR2_AGENT --purpose match`.
   Tier 2 (or unsure) ⇒ exactly ONE function this run.
2. Per target: `python tools/lr2.py fn 0x<pc>` (sibling, owner cpp, src). `python tools/check_dup_addr.py`
   and grep `src/` for the address — extend the existing TU for that compiland, never a second copy.
3. Decompile PC + PS2 twin (Ghidra, `program=` explicit). Write the source in the compiland's TU, types in
   `include/` (shared spine: if you change a shared type, re-run `tools/verify_tu.py` on dependents).
4. `python tools/match_function_2.py … --brief` (see its --help). Fix the FIRST-DIVERGENCE first. On a
   stubborn residual, backend sweep `--backend sp5/base/pack/pack5/rtm` to classify the floor, then let the
   machine try the cheap source levers before you give up:
   `python tools/variant_search.py --pc 0x<pc> --permute` (paren/decl/cmp/rel/comm/zero mutations, scored by
   match_function_2; never writes src — review the printed diff, apply by hand). Hand-written alternatives:
   `--variants FILE` (`//==== label` blocks, each a full definition).
4b. Byte-identical is not enough: `python tools/reloc_target_check.py --pc 0x<pc> --any-state` must print
   `RESULT: CLEAN`. It checks what relocated operands point AT (float/string literal VALUES vs the OG,
   globals vs the address in their declaration comment). Give every global you declare a
   `// 0x00XXXXXX` comment — that claim is what it verifies. A VALUE-MISMATCH / ID-CONFLICT is a real bug
   (wrong constant, swapped globals, wrong operand order of a commutative op): fix it, do not bless around it.
5. Clean ⇒ `--bless` (v2 golden). Record every final attempt:
   `python tools/lr2.py match-record --pc 0x<pc> --verdict <BYTE-OK|FLOOR-REGALLOC|FLOOR-LOOP|FAIL> --src <path> --backend <b> --flags "<f>" --skel <pct> --cf <pct> --tool match_function_2`
6. Ledger (`--bless` does NOT touch status.json): for each BYTE-OK function, under the status lock:
   `python tools/lr2.py claim status --agent $env:LR2_AGENT --ttl 5`
   `python tools/lr2.py ledger-set 0x<pc> --state DONE --src <path> --backend <b> --flags "<f>" --golden <golden path> --match "<score, date>"`
   (refused unless the latest match verdict is BYTE-OK and the golden exists), then
   `python tools/lr2db.py sync`, `python tools/verify_tu.py --src <tu>` (the new golden must PASS),
   `python tools/lr2.py release status --agent $env:LR2_AGENT`. Non-clean functions: leave state, record the
   verdict + floor reason with match-record only.
7. Release claims. Report ≤ 10 lines: per address verdict + score, files touched, open floors.

Never mark something BYTE-OK that the harness did not print as clean.

**Near matches:** if a function is not byte-identical after a backend sweep and honest source attempts, run
`python tools/accept_near.py --pc 0x.. --src <tu> --func <mangled label>`; if it prints NEAR-OK, rerun with
`--apply` (records NEAR-OK, sets REIMPLEMENTED under the status lock). Never set REIMPLEMENTED by hand.

**NO ASM, NO RAW (hard rule, see AGENTS.md):** no `__asm`/`_emit`/naked/asm macros (incl. `FTOI` from
LightTable.h), no hard-coded addresses or externs pinned to a VA, no `*(T*)((char*)p+0xNN)` offset hacks,
no pad blobs for members you use — real types/members/virtuals in `include/`. If only asm/raw would match:
do not bless; `lr2 match-record --verdict FLOOR-NEEDS-ASM|FLOOR-RAW` + reason, move on. Before reporting,
run `python tools/audit_no_asm_raw.py --src <your TU>` — your run must not add findings.
