# VC6 SP5's back end (C2.DLL): the rules behind inline, register and frame walls

What the back end of our compiler decides, read from its code: `tools/vc6/VC98/BIN/C2.DLL` (737,329 bytes,
2000-08-23, build 8966, image base 0x10700000, no symbols). Each rule names the routine it comes from (addresses as
Ghidra prints them; `sub_` names are ours). `tools/c2trace.py` runs the real back end on one of our functions and
prints these decisions as they happen; use it before guessing at a budget or a register wall. Under each budget
verdict it prints what would flip it, `--whatif` replays the inline arithmetic below on its recorded trace
(`site=K,+1|-1`, `own=+N|-N`), `--retail` marks the callees whose out-of-line count differs from retail's, and
`--cost --worth N` lists the statements worth N tuples, `--sched` traces the instruction scheduler and
`--header-override HEADER=FILE` measures a header edit from a scratch copy (`docs/toolchain.md`, "Tools in detail").
`tools/c2order.py <addr>` finds the deciding site of a schedule difference by rerunning the scheduler in retail's
input order ("Scheduling").
In Git Bash, write a scratch file's path `C:/...` and set `MSYS_NO_PATHCONV=1` for `--flags`.

The back end's source files are named by its assertion strings (`E:\8966\vc98\p2\src\P2\<file>.c`). The DLL was
linked with a profile-guided function order, so a file's functions are scattered and many functions are split into
a hot and a cold part (the inline driver's cold half sits at 0x10793E48); the anchors don't bound file ranges.

Prior art: byte-tactics read Visual C++ 5.0 SP3's C2.EXE the same way (`docs/c2-regalloc.md` there). Where a rule
below says "VC5 agrees", its findings hold for VC6 unchanged.

## Pipeline

`sub_10757FC2` (main.c) compiles the unit's functions one at a time, in the order the front end hands them over
(the `.sy`/`.ex` IL files). For each function: inline expansion (`sub_107180FD`), then with global optimisation
(`/Og`, part of `/O2`; flag `0x107AC058`) the global optimiser, then the global register allocator
(`sub_1072FB58`, color.c), then code generation with the temporary allocator (`sub_107336F4`, regasg.c) and
the split pass (`sub_107337EC`), then the frame layout (`sub_10733B7B` -> `sub_10733BF8` -> `sub_1074B617`, stack.c), then the instruction scheduler
(`sub_107374AA`, schedmd.c), then emission.

The two passes share nothing but the IL files of one temporary prefix (`-il <TMP>NNNN`: `ex` the code tuples,
with source-line markers `4F 01 80 <u16 line>`; `gl` globals and file paths; `sy` symbols and names; `in` an index;
`db` with `/Zi`). `cl /B1`/`/B2 <program>` replaces a pass with any program, which gets the pass's command line in
`MSC_CMD_FLAGS`; `tools/c2il.py` captures the IL that way (bw1-decomp's `docs/msvc6_passes.md`, CC0; checked here:
blank lines and comments leave every file equal once the line markers are left out, a renamed local changes `gl`
and `sy` only, a pair of braces changes `ex`).

Hidden back-end options (table at 0x107A35C8, passed by `cl /d2<option>`): `-vol#` (default 3), `-isize#` (4),
`-il#`, `-Loop#` (100), `-Gs#` (4096), `-ehopt`/`-noehopt`, `-QIfist`, `-QIfdiv` and others. Our builds pass none.

## Inline expansion (inline.c)

### Cost, candidates and budget

- **A callee's cost is computed by the front end, not by C2.** C1/C1XX writes it into the function's symbol record
  (read at `sub_10741B6D`: symbol +0x6D, a 16-bit count, beside +0x6B, the parameter count). It grows with the IL
  of the body: observed values are 20-24 for an empty or one-load function (`NiPoint3()`, `IncRefCount`,
  `operator->`), 26-36 for one store or one call (`SetScale`, `SetZBufferTest`), 41 for `~NiPointer`, 47 for
  `NiPoint3( x, y, z )`, 53 for the NiPointer constructor, 57 for `NiPoint3::operator=`, 66 for `DecRefCount`,
  91 for `NiPointer::operator=`. Every inline function in a header has one fixed cost wherever it is called.
- **The cost is the number of IL tuples the front end emitted for the function** (C1XX.DLL, image base 0x10400000:
  every tuple goes through `sub_10415BCE( opcode, node )`, which adds 1 to `0x104E2E8C`; `sub_10416705` zeroes it
  when a function's IL starts, `sub_10418D02` stores it when it ends, and the symbol writer `sub_10401DAB` writes it
  as the 16-bit cost, 0xFFFF from 65536 up). Under `/Ob2` the front end also marks a function below 175 tuples
  (`0x104D7D34`) as an automatic inline candidate. `c2trace --cost` lists a function's tuples. Read from scratch
  compiles (each count equal to the cost C2 read):
  - 12 for an empty function (prologue and epilogue), +1 per parameter; a member function adds 4 for `this` (+1
    more when it is `const`);
  - a variable read is 2 tuples (symbol, load), a variable written 1 (symbol), a constant 1, an operator 1, a
    conversion between arithmetic types 1; a comparison used as a value 1 more than as a condition;
  - `p->m` and `p[i]` add 3 to the pointer (constant offset, add, load), even at offset 0;
  - an assignment statement is 2 plus its operands (assign, discard): `a = a + 1` is 7 tuples, `a += 1`, `a++` and
    `--a` 4, so the compound spellings cost 3 less;
  - a call is 3 (callee, call, sequence point) plus 1 per argument and the arguments' own tuples, plus 1 when its
    value is discarded; a virtual call loads the vtable entry (1-2 more);
  - `if` adds 6 to its condition (and 4 more for an `else`), `while` 6; a `for` loop about 11 beyond its init,
    condition, step and body;
  - a local declaration costs nothing beyond its initialiser's assignment;
  - **braces are tuples**: a `{ }` block is a scope and an end-scope tuple, so bracing a one-statement `if` or `else`
    body costs 2 a block with identical bytes (`if ( p < 0 ) { p = 0; } else if ( p > 1 ) { p = 1; }` 49 tuples, 45
    unbraced). A header inline's braces are part of its cost wherever it is called;
  - **parentheses around a float expression are a tuple** (op 0x59), one per pair, also around a lone operand
    (`((a)) + b`): `float k = ( a + b );` is 26 tuples, `float k = a + b;` 25. Around an integer expression they cost
    nothing. Usually the bytes don't change, but the tuple is a node the scheduler sees (below, "Scheduling");
  - a float store through a pointer parameter: a flat member `t->f = 0.0f` 7, an element `t->m[3] = 0.0f` or
    `t->m[0]` 9, a nested member `t->row.x = 0.0f` 9; a chain `t->m[0] = t->m[1] = t->m[2] = 0.0f` 23 against 27
    for three statements.

  bw1-decomp (openblack's matching decompilation of Black & White on the same C2.DLL build, CC0;
  `docs/msvc6_inliner.md` there) measured the brace and store costs with a threshold ruler (10 for an element or
  nested-member store, 8 for a flat member, about 2 a brace block); the counts above are ours, read with
  `c2trace --cost`, and agree on the differences. The parenthesis tuple is from their scheduler note (below).
- **Candidates** (`sub_10718A2A`, walking the caller's IL in order): a direct call to a function whose IL the back
  end holds (symbol +0x36 bit 0x4000), not currently being expanded (+0x73 bit 0x10: no recursion). There is a size
  limit `0x10 << vol` (128 with the default `-vol3`; `0x10799280`, set in `sub_10757FC2`), but the test reads
  `[0x107AC0B4] != 0 || cost < limit` (0x10718BD7, its cold half at 0x107941E1): the limit applies only when
  `0x107AC0B4` is 0. That flag is bit 23 of the function's option word (decoded by `sub_1071BC73`), and it was 1
  under every flag set tried (`/O2`, `/O1`, `/Ox`, `/Od`, `/Os`, with `/Ob1` or `/Ob2`), so **our builds have no size
  limit**: a callee above 128 is a candidate and is expanded whenever the budget holds it
  (BridgeObjectClass::SetupLighting expands three of its four `NiTMap::GetNext` sites, cost 149, and retail calls
  0x6655B0 once, the fourth). c2trace prints `size limit on` under a function's header if the flag is ever 0.
- **Starting budget** (`sub_107180FD`): `max( 1000, 2 * own cost )`, where own cost is the function's own front-end
  cost. If `2 * own cost > 35000` nothing is inlined in that function. The running total `0x1079F234` starts at the
  own cost.
- **The decision at each site** (`sub_107181A8`, at 0x1071871E): the site is expanded unless
  - its depth exceeds the site's `inline_depth` (below), or
  - the callee isn't `__forceinline` (+0x73 bit 0x2000) and either `cost > 40 && cost > budget left` or the total
    already exceeds 35000, or
  - the call passes a different number of arguments than the callee's parameters.
  A callee of cost 40 or less is free: it never fails on the budget and isn't charged. A callee above 40 is charged
  its cost (`budget -= cost`); a callee whose cost equals the budget left still fits. Every expansion adds its cost
  to the total (`__forceinline` ones are neither charged nor counted).
- **Late rejections** after the copy: a callee returning a UDT through `___$ReturnUdt` in an EH context, or one
  whose EH state can't be merged (frees the copy at 0x10718418 / 0x10793F40); and when `0x107AC0B4` (bit 23 of the
  option word, above) is 0, a size check (`sub_10794A84`: the expanded body's statement count against
  `(arguments + 2) * vol`), so never in our builds. The cost is charged before the copy (0x10718784), so a late
  rejection still spends the budget; a rejection after the gate but before the copy (c2trace: "rejected after the
  budget gate", an address-taken or `setjmp` site) spends nothing.

### Order and the nested budget

- **Depth first, in IL order.** The driver visits the caller's sites in the order the calls appear in its IL. When
  it expands a site it first copies the callee's IL and recurses into the copy (`sub_107181A8( copy, depth + 1,
  budget, ... )`, at 0x1071888B) before moving to the next site.
- **A nested level gets `budget left / sites not yet visited`** (`idiv` at 0x1071887F), where the divisor counts
  the current site and every site after it at this level. The copy's own sites then spend from that share, and what
  they consume (the driver's return value) is subtracted from the caller's budget and added to the total.
- Consequences, all measured with c2trace:
  - the early sites of a function with many sites get tiny nested budgets (`2661 / 107 = 24` in
    MetaNebula::CreateExterior) so their callees' callees above 40 go out of line, while the last sites get the
    whole remainder (`68 / 1`): **the last sites keep their deep inlines**. This is the "nested sites in reverse
    source order" seen on scratch units (docs/levers/inline.md, "The inline budget"): the order is forward, the
    divisor shrinks;
  - inside one expanded callee the same division applies: in NiZBufferProperty's constructor (three sites, budget
    24) the second site's SetBit gets `24 / 2 = 12` and fails, the third gets `24 / 1`;
  - a bigger function gets a bigger budget (`2 * own cost` above 500): adding statements to a function can make it
    expand *more* (the glow-constructor probes saw this);
  - every site counts in the divisor, including free ones (cost <= 40) and ones that will fail, so adding or
    removing any inline call before a site changes the nested budget of every site before it.
- VC5 agrees on all of this (byte-tactics: "costs its IL size if 41 or more; its own sites start from
  (budget left - cost) / R").
- **Reading a margin.** The share is `L / R` with `L` the budget left at the parent site after its own charge and
  `R` the parent level's sites not yet visited, so a nested verdict moves with `L` in steps of `R` units, or with
  `R` itself. c2trace prints both for every budget verdict: a nested rejection "needs >= N more units here (share
  S -> S+N: >= X more left at [i/n] above, or K fewer sites from there on)", a close expansion "flips with >= N fewer
  units here (... or K more sites after it there)". At the top level a tuple of own cost is two units of budget
  (above the 1000 floor), or a unit spent by an earlier expansion. `--whatif` replays the whole function (every
  later share moves too) and reproduced the compiler's budgets and verdicts at every site of BridgeObjectClass,
  PhaserGraphic, ShipClass and MetaNebula::CreateExterior.

- **A nested level's in/out pattern constrains its site order.** Inside one expanded callee every child gets `left /
  sites not yet visited`, and only an expansion lowers `left`, so for equal-cost children the shares can only fall
  after an expansion and rise while the children go out of line. Retail's pattern "out, in, in, in, out, out, out, in"
  over eleven equal reads (NiTGAReader's GetPixelRGBA) is impossible in that order: `in` at the 5th needs `left >= 7 x
  45`, and three expansions later the 10th still has `left / 2 >= 90`. The original had the cases in another order
  (32 before 24, as its GetPixel24): reorder until retail's pattern is monotone, then fit the budget.
- **A non-inline member is never a site, even under `/Ob2`** (scratch, `/O2 /Ob2 /GX`): defined in the unit before
  or after its caller it is called out of line, while the same body declared `inline` is expanded wherever it is
  defined. A retail call to a COMDAT copy with ample budget left is therefore a late rejection, not a definition
  order (NiFrameRate::SetupProperties' NiRawImageData::operator(), which NiReadTGA expands).

### `#pragma inline_depth` belongs to the function that holds the site

A site's depth limit is the `inline_depth` in effect where the function *containing the call* was defined: the front
end writes a marker tuple (opcode 0x1B8) into each function's IL and `sub_10718A2A` copies its low byte into every
site of that function (the site node's +8). The default is 8. So a `#pragma inline_depth( 1 )` above an inline
function's definition stops the expansion of *its* callees at depth 2 in every caller, while the caller's own pragma
state applies only to the caller's direct sites (scratch: `P::P` inside `B::B` defined under `inline_depth(1)` is
called, inside `C::C` defined after `inline_depth()` it is expanded).

### `/Ob1`, `/Ob2`, `__forceinline` and the warnings

- Which functions have IL in the back end (are inline candidates at all) is the front end's decision (not read in
  C1XX: `/Ob1` passes functions declared `inline` or defined in the class, `/Ob2` also others it judges small).
  Symbol +0x73 bit 0x80 marks a declared `inline`, bit 0x2000 `__forceinline`.
- C4711 ("selected for automatic inline expansion") is raised for an expanded callee with neither bit; C4710 / C4714
  ("not inlined") only for a rejected callee with one of them. C2 itself applies the same rules to both.

### Validation

- The rules above are complete for every function traced so far: `tools/inlinewant.py` replays a function's recorded
  trace under them (charge, total, the share `left / sites not yet visited`, late rejections charged, static
  rejections uncharged) and compares each site's verdict, budget left and nested share with what the compiler
  printed; over all the open functions whose wall is classed inline (144 at the time of the check, 300 to 1,000 sites
  each in the largest) every value agreed. A disagreement it prints is a case for this section.
- MetaNebula::CreateExterior (0x59A2C0): ours expands the last `~NiPointer<NiVertexColorProperty>`'s DecRefCount
  (nested budget 68, cost 66), retail calls it. Retail's nested budget there was below 66: three or more budget
  units more were spent before that site in retail, or one site fewer remained (a smaller divisor makes the last
  share larger, not smaller). The material-thunks dip (99.5 -> 98.3) fits: the SetChanged level changed costs before
  the last site.
- PhaserGlow::PhaserGlow (0x4E60C0): own cost 1550, budget 3100, 51 sites; ours gives the first NiBillboardNode
  constructor's nested SetMode -> SetField a share of `3025 / 51 = 59 >= 50`, so it is expanded; retail calls
  SetField (0x4D4F90). Retail's share was below 50, which needs a smaller own cost (a budget under ~2550: own cost
  below ~1275 or the 1000 floor) or more than 60 sites. Retail also calls `NiPoint3()` and NiColorA constructors of
  cost 20-56 at depth 2-3 that ours expands for free; a free (cost <= 40) callee fails only on depth, the 35000 total,
  or an argument mismatch, so those are depth limits: an `inline_depth` lower than ours in effect where the
  NetImmerse inline functions holding those sites were defined, or a different IL shape (the site not being a direct
  call).
- No rule keeps a destructor out of line at a scope exit or a `return`: a free destructor there is expanded like any
  free site, and the late checks after the copy (0x107187DF on) leave it alone. They test the copy's flag word (+0x34,
  set while its IL is read in `sub_1071BA73`): bits 0x18000 (the `___$ReturnUdt` name loop, freeing at 0x10718418),
  bit 0 while the global `0x107AC058` is set (1 in every game compile probed; then `sub_1077FB17` scans the copy's
  0x191 nodes, freeing at 0x10793F40 via 0x10793F5F), and, while it is clear, a callee whose +0x73 word is 0 with bit
  0x200000 of the copy's +0x18. A probe at 0x107187DF reads +0x34 = 0
  for every site of TGUIObject::GetCommonAncestor, its ~NiTList copies included. Retail's out-of-line call there is
  RemoveAll, rejected on its nested share (`docs/levers/inline.md`, "A free destructor that retail calls out of line").
- Register roles (BaseObjectClass::SetName, 0x4315C0): `--regs` gives `this` to ebx (priority 82, only callee-saved
  registers allowed: live across calls), the string argument to esi, as in retail.

## Registers (color.c, regasg.c)

### Global allocator (`sub_1072FB58`)

- **Candidates** are webs of locals, parameters, temporaries and constants, one 0x44-byte record each, hashed on
  `id & 0x3FF` (`0x1079D88C`, chain +0x2C; `sub_107258DA`). Fields: +0x00 operand (kind at its +4: 3 variable,
  4 temporary, 0xD constant), +0x0C priority, +0x10 register given (`&regs[r]`, `0x107AC730 + r * 0x54`), +0x14/+0x18
  list links, +0x1C id, +0x20 allowed-register set, +0x24 reference count, +0x34 preference list, +0x3C spill
  cost, +0x40 number of the last tuple writing it.
- **Names.** A candidate's operand (+0x00; kind 3 variable, 4 temporary, 5 parameter, 0xD constant) points at its
  +0x00 to the symbol record the front end gave the variable, which holds its name at +0x18 (spelled `_total`:
  `sub_10742388` puts `_` before an automatic's C name), its frame offset at +0x0C and its size at +0x10. The pointer
  is null for the back end's own variables (induction variables, strength-reduced pointers, common
  subexpressions), so those print as `var #id`. The names are present without `/Zi` or `/Z7`. One local can stand
  behind several candidates: each inlined copy of a callee's local and each web of a variable is its own candidate
  (`database` three times in BaseObjectClass::SetName).
- **Priority** (`sub_10724B25`, per basic block `b`): `w(b)` is 1, or `1 << (block +0x6E)` (the loop nesting) when
  bit 23 of the optimisation word (`0x107AC0B4`) is set, as it is under `/O2`; `K(b)` is the number of candidates
  referenced in `b` (`0x10724C32`: a popcount of the block's referenced set, plus its list of referenced candidates
  not yet given a register, plus the live ones with a reference; read against SetFloatVarEvent::SetName, whose blocks
  give K = 3, 2, 3, 2, 4 for 3, 2, 3, 2, 4 referenced candidates, the live-only ones not counted). At the end of the
  block a referenced candidate gains `w * K * (its reference costs in b)` (+0x18, summed per reference; reset to 0) at
  `0x1072540E` / `0x1072542D`, and one live through `b` without a reference loses `w * K` at `0x1072545B`. The spill
  cost +0x3C is the same sum without `K`. A reference's cost comes from `sub_107254DC` / `sub_10725751` (2 for a
  variable reference, 0 for many constant ones; `this` read from its home slot costs 0 too). VC5 agrees (its weights
  1/4/8 are `1 << depth` read differently: VC6 shifts by the block's stored depth). So a candidate's priority moves in
  steps of `w * K`: one more reference in a block where it is referenced adds `2wK`; in a block it only crosses,
  `2wK + wK` and K grows; a block it crosses without a reference costs `wK`; one more candidate referenced in a block
  moves the difference of two candidates by `w * (factor of one - factor of the other)`, a factor being the
  candidate's reference costs there, -1 when it only crosses the block, 0 when it is absent. A single-use local that
  holds a call's result or a strlen across a block is such a candidate (SetName's `length`: +2 to the argument over
  `this`).
- **Passes.** The driver runs `sub_10724B25` again (`0x1072FD62`, looping from `0x1072FDE4`) when a popped candidate
  went to memory (`sub_10732001` returns non-null); the candidates not yet popped are prioritised afresh over the
  blocks that remain, so a candidate popped in a later pass was ordered against the earlier pops by its priority in
  the earlier pass. The driver's two calls return at `0x1072FC35` and `0x1072FD67`, before the sort (`sub_1072158F`).
- **Lines.** A tuple's +0x10 is its source line counted from the function's definition line (1); block +0x1C is its
  first tuple, +0x20 the end marker, tuples linked through +0.
- **Order** (`sub_10731D21`): the worklist is sorted by priority, then by +0x40, both descending; a new candidate is
  inserted before equal ones. VC5 agrees.
- **Drop**: a popped candidate whose spill cost is below 1 stays in memory (`sub_10732001`, at 0x1072FDC7).
- **Choice** (`sub_10732F7C`): each register starts at cost 0 (`0x1079D868`); every interfering candidate adds its
  preference weights to the registers it prefers, and one with a single register left adds `100 * its spill cost`
  to that register; the candidate's own preferences subtract. The cheapest allowed register wins, scanning the order
  table eax, ecx, edx, esi, edi, ebx, ebp (`0x107A09E8`) with a strict `<`, so ties go to the earlier entry. VC5
  agrees, table included.
- **Allowed set**: a candidate live across a call loses eax, ecx, edx (only esi, edi, ebx, ebp remain); ebp only
  without a frame pointer.
- **A byte-sized value live across a call can only have ebx.** A `char`, `unsigned char` or `bool` candidate never
  gets esi, edi or ebp (they have no byte form), so across a call its allowed set is ebx alone. It is then a
  single-register candidate from the start: every interfering candidate pays `100 * its spill cost` on ebx ("Choice"),
  so the others move to ebp, esi or edi and the byte value gets ebx even when it has the lowest priority. Scratch A/B
  (four ints and one value live across calls, the value's spill cost 4): as `char` it is allowed only ebx and gets it,
  the ints showing `ebx:400` and the third int going to ebp; as `int` the third int takes ebx and the value ebp.
  Retail shows it in PhysicsObjectClass::ReadUpdateMessage (`unsigned char flags` in ebx across the stream calls,
  `framemap`). Not live across a call, a byte value has eax, ecx, edx and ebx (TGNetwork::SendMessages's `first`).
- **Constants compete like locals.** Each constant value used as an operand (a stored 0, -1 or 7, a float's bits) is
  one candidate (`const #N`) in the same sorted worklist as the variables, its priority from the same per-block sum
  with a smaller reference cost; when it wins, the register is loaded once (`xor ebx, ebx`, `mov ebx, -1`) and the
  stores read it. 0 and -1 aren't special: on a scratch loop of five member stores, 0, -1 and 7 each became a
  candidate and took ecx, and with a call in the loop the stored 0 (priority 31) took ebx ahead of a parameter
  (priority 21, sent to ebp). A value's compares join its web: in the loop of stored zeros, the `while ( s )` tests
  against 0 joined the same candidate (7 references, priority 16, against 5 and 24 for -1, whose tests' 0 was a
  candidate of its own at -1). The `framemap` tables of the packets show `constant 0` in ebx, ebp or edi in many
  matched and open functions (PhaserGraphic::Start's ebx, VirtualSlot73's ebp).
- **A constant's register is kept only when its spill cost pays for it.** A constant with spill 0 or less goes to
  memory at the pop ("Drop"). One that pops with a register is still compiled with immediates when that register
  is callee-saved, no other candidate is given it, and its spill is below 3: the push and pop it would add cost 2
  (scratch A/Bs, stores of 0 separated by calls, one block: spill 1 and 2 print `-> edi` in `--regs` yet compile to
  `mov [m], 0`; spill 3 compiles to `xor edi, edi` and register stores; the same spill 1 sharing edi with a loop
  counter compiles to the register). A scratch register needs spill 1. For the zero constant the spill counts
  1 per store of 0 to memory less the load (2 in an all-dword web, 1 when a float `0.0f` or byte `false` use is in
  the web); compares, tests, pushed zeros and a counter's `= 0` add nothing, a float local's `= 0.0f` store isn't
  a reference, and a compare of a call's result isn't one either. The count is taken before the cross-jump folds
  identical tails: a store of 0 written in two branches that the code merges into one block counts twice
  (EngRepairPane::HandleSetPlayer, TGNetwork::QueueReceivedMessage: exact by trial). Read against `sub_10725751` (a constant's
  reference cost is 0 or 1 by the tuple's operand kinds) only in outline: the costs above are measured, not traced.
  Source terms that pay: docs/levers/locals.md, "the zero register".

### Forcing a register

`c2trace --force NAME[#K]=REG` and `--force-retail` (`tools/c2regs.py`) answer "would the global allocator's choice
alone close this function?" by giving a candidate the register retail uses and letting C2 compile the rest. Read
from C2.DLL (disassembly of the 8966 image):

- **The pop.** At `0x1072FDEA` the driver unlinks the head of the worklist (`0x1079D864`, linked through +0x14; the
  next head's +0x18 is cleared) into esi; `0x1072FDFF` reads its spill cost (+0x3C) and sends a candidate at or below
  0 to memory (`sub_10732001`, called at `0x1072FDC7`). Otherwise, when bit 2 of +0x05 is set, `0x1072FE10` sends a
  candidate with an empty allowed set (+0x20's first chunk null) elsewhere, `sub_10732216` builds the interference
  and preference sets, `sub_10732F7C` chooses, and `sub_10733230` updates the neighbours.
- **The allowed set is the candidate's own.** A set is a header {first chunk, pool byte at +4} over chunks
  {base, next, 32 bits} (`sub_1070251D` tests a member, `sub_10701977` adds one, `sub_107026A6` removes one). Nothing
  copies a candidate's +0x20 set: `sub_10733230` removes the register just given from each interfering candidate's
  +0x20 set in place (`0x1073327B`), and the chooser frees the chosen candidate's set (`sub_107023B9`) and clears
  +0x20 (`0x10733125`). So at its pop a candidate's set is its allowed set at the first pop less the registers
  interfering candidates popped earlier were given, unless it emptied on the way: a neighbour whose set
  `sub_10733230` empties takes the path at `0x107332CE` (with bit 2 of +0x05, `sub_1076A63E`, which reads +0x38) and
  comes back with another set object, which can hold registers its first set didn't (`this` in
  STTargetMenu::RestorePersistentTarget: ebx at the first pop, ebp and esi at its own); constants are queued again
  and pop a second time with the same id. The tool keys the first-pop sets by id (+0x1C) and tells a rebuilt set by
  its pointer.
- **After the pop** the set is read twice. `sub_10732216` at `0x10732D27` intersects it in place with the global
  set at `0x107AC194` when the two share a member (`sub_1072547E` tests, `sub_10702545` ANDs), and leaves it alone
  otherwise; the chooser scans the order table for the class (`0x107A0A0C[class]`) and keeps the cheapest member of
  +0x20 (`0x107330BD`), then writes `&regs[r]` to +0x10. A set narrowed at the pop to one register survives both: a
  single member outside `0x107AC194` makes the intersection empty, which leaves the set unchanged, and the chooser
  has one member to take.
- **The force.** At `0x1072FDFF`, when the named candidate pops, the tool rewrites the bits of its set's chunks (base
  0: the one register; any other chunk: none). The neighbours then see the forced register taken through
  `sub_10733230` as they would any choice, and the single-register penalty (`100 * spill`) other candidates add
  applies to the forced register only when the forced candidate is still unpopped, which it no longer is. A register
  not in the set at the pop is refused, never written: not in the first-pop set (live across a call, a byte value,
  ebp under a frame pointer), taken by an interfering candidate that popped earlier (the tool names the candidates
  holding it), not in a rebuilt set, or the candidate left in memory. Two values framemap pairs with one retail
  register often interfere in ours: the second force is refused as taken, which says the original's webs differ
  (one variable where ours has two, or a narrower live range), not only their order.
- **Identity.** A candidate is named by its source name (or `const`, `temp`, `var`) and its pop rank among those.
  The tool checks that the unforced sequence (key, rank, priority, spill cost) is the same across two compiles, and
  says when the forced compile popped another sequence (a neighbour whose set a force empties takes another path in
  `sub_10733230`, `0x107332CE`).
- **Inertia.** With no force, the debugger's compile writes the same object as `decomp.py match` (the COFF
  timestamp aside): checked on every run, held on five matched functions in game and NetImmerse units (NetImmerse
  under `/YX`) and on every open function tried. Forcing candidates to the registers they already get leaves the
  object unchanged (PhaserGraphic::Start, four forces).

Reading the verdict: `exact` is a global-allocation wall (the source change that moves the priorities still needs
its evidence: c2-residue); `better` leaves another wall, which `residue` names; `unchanged` and `agrees` mean the
callee-saved registers aren't what differs. `--force-retail` pairs only the callee-saved registers framemap reads,
by named values: a swap among eax, ecx and edx, or of an unnamed back-end temporary, needs `--force` by hand (its
`temp`/`var` rank from `--regs`). A residue of `address order` is the two-register address sort ("Base and index of a
two-register address", `--addr`), `order only` the scheduler.

### What retail's registers need (`--why-retail`)

`c2trace --why-retail` (`tools/c2regs.py`) turns a register wall into a priority gap and the source terms worth it.
The rule behind its constraints is the chooser's: with no preference weighing in, a candidate takes the first free
register of the order table (eax ecx edx esi edi ebx ebp), so of two interfering candidates that could both have both
registers, the one retail gives the earlier register popped first. Interference isn't read; two candidates that held
one register unforced don't interfere and are left out, and so is a pair whose order an earlier holder of the
register (in retail too) or the later one's chooser costs decide. Each constraint's gap is `p(y) - p(x)`, plus 1 when
y's last write (+0x40) is not later than x's. The printed changes are single edits worth the gap by the formula above
(the K one is approximate when the edit also adds a block or a reference elsewhere). The planned raises are then
written into +0x0C after `sub_10724B25` returns and the function compiled; `exact` there confirms the pop order (held
on the twelve functions of the global-alloc group, each with a raise of one candidate by 1 to 20), and `--prio` sets
the raises by hand when the rule proposes a pair the trace can't tell apart from a real one. The source edits that
closed seven of them were each one more candidate referenced in a block the readout named: a named local for a
call's result or a strlen (`length`, `object`, `target`, `soundSystem`, `cinematicWindow`).

### Candidate ids and the declaration count (`sub_10726D75`, `sub_1072F55D`)

Every register candidate has an id (+0x1C). It is the last key of the worklist's order, the order of the reloads the
allocator puts at one edge follows it, and through those reloads so does the frame list; the declarations a unit makes
before a function reach its code through these ids, by the route below. Read on our DLL (8966) from the disassembly and
traced with `tools/c2imm.py` (breakpoints at the addresses named); the lead was c2scope's reading of the Processor Pack
back end 13.00.9044 (NoahBPeterson/c2scope, MIT: `docs/c2/symkeys.md` 11.5, "The typedef dial", and `regalloc.md` 3.6.2,
3.6.6, 3.6.9 and 3.6.11), whose routine names are given where 8966's code does the same thing.

- **Numbers.** `sub_10726D75` (c2scope's `Globregs`; called from the per-function driver `sub_10757FC2` before the
  allocator `sub_1072FB58`) sets the next id `0x1079D74C` to 1, empties the free list `0x107AE038` and clears the 64
  bucket heads at `0x1079D750`. `sub_10723758` (`GrgNewGlobreg`) makes a candidate: the head of the free list when
  there is one (the record keeps its old id), else a new 0x44-byte record numbered `[0x1079D74C]++`.
  `sub_10724A85` (`ColRemoveGlobregFromHashTable`) unhashes a candidate from `0x1079D88C[id & 0x3FF]`, clears it but
  for its id and pushes it on the free list: last freed, first reused. It has eleven callers (the bucket walk below,
  spills and splits of the allocator), and `sub_10723758` five (the immediates, the variables' webs, the pieces of a
  split), so a freed id comes back to whatever candidate is made next.
- **Immediates first.** `sub_1072795A` (`CmdIdentifyImmedCandidates`) walks the tuples; each integer constant (leaf
  kind 7), address `&x` (kind 3) or code address (kind 4) it accepts goes through `sub_10727F41`
  (`GrgRewriteImmedAsReg`), which looks it up in bucket `value % 64` for a constant; `[SSR + 0x28] % 64` for an
  address, the SSR being the front end's record of x (`[[[leaf + 0x14] + 8]]`: the operand's root symbol's +0x00,
  the record that holds the name at +0x18) and +0x28 the front end's symbol number; `[[leaf + 0x14] + 0x28] % 64`
  for a code address. A miss makes a 0x54-byte record of kind 0xD, pushes it at the head of its bucket (chained at
  +0x2C) and gives it a candidate at once (`sub_10723758`): the immediates take ids 1, 2, ... in first-reference
  order, whatever the count.
- **The walk** (`sub_1072F55D`'s first loop): buckets 0 to 63, each chain from its head (the immediate made last
  first); every immediate whose info (+0x30) counts fewer than one reference (+0x14) has its candidate freed
  (`0x1072F5E0`). In practice these are addresses passed once (`push offset string`) and constants that stay
  immediates (`-1`, a `sizeof`).
- **Then the variables.** The second loop walks the symbol pool (`0x1079BC50`, 0x54-byte symbols) and makes one
  candidate per web (`0x1072F60A`): the first webs take the freed ids, in the reverse of the walk's order; the rest
  continue the counter. Records made later in the allocator (split pieces) take the ids freed in between the same
  way, last freed first.
- **The order.** `sub_1072158F` inserts the candidates of a class in increasing id (its bit set's order) and
  `sub_10731D21` puts a new one before its equals in priority and last write, so of two such candidates the larger
  id pops first: the tied `#0` constants of `_wrap_ObjectGroup_ForceToGroup` pop as ids 28, 10, 6, 5, 1.
- **The count.** The front end's symbol number (+0x28) is one counter over the unit: a declaration adds to it (an
  `extern int` or a typedef one each, with the costs `docs/levers/walls.md` lists), and it moves the number of every
  symbol created after it, not of those created before. A string literal is created at its first use in the unit, a
  vtable or a global at its declaration. So with k declarations added, an address immediate whose symbol comes after
  them sits in bucket `(number + k) % 64`, the others stay, and the walk's order changes exactly when a moving one
  meets another one's bucket or wraps from 63 to 0 (at `k = -number (mod 64)`). The period is 64 because the table
  has 64 buckets. `c2imm` predicts these edges from one compile at k and one at k + 1 (an immediate whose number grew
  by one moves); against 64 compiles each the prediction held on every function below and on a scratch file
  (a function of loops and calls that passes four string literals once each, `use( "alpha" )` to `use( "delta" )`,
  compiled with k `typedef int dN;` lines at the top and again with k `extern int`s: the strings' numbers 280, 283,
  294 and 299, the walk's edges at k = 40, 37, 26 and 21, each `-number (mod 64)`, the same for both kinds).
- **Split rounds** (`sub_107204D6`, c2scope's `ColProcessSplitGlobregs`, called from the allocator `sub_1072FB58`
  when a pop returns a split set). A web that loses its last register, or that `sub_10732001` (`SpillOrDefer`: a
  second pop with no benefit) cuts with `sub_10743722` (`ForceSingleBlockLives`) or `sub_1073DF72`
  (`ForceNoAirlocks`), is split. The round links the parents in ascending id (`sub_1070260E` over the split set),
  gives them one bit each, 32 to a batch, and per batch runs `sub_1072074E`, `sub_10720A0D`, `sub_10720BC8` and
  `sub_10720E2A` (c2scope's gen and kill, liveness, `NewLiveRanges` and `FlagSplitAppears`, matched by their place
  and calls); then `sub_107211B8` (`RewriteSplitGlobregs`) renames the operands block by block; only then are
  the parents retired through `sub_10724A85` (`0x10720623`), in the same ascending order. `NewLiveRanges` walks the
  parents in that order and makes each parent's pieces in a row (`sub_10723758` at `0x10720D3E`; the piece's +0x14
  is its parent, +0x40 the parent's last write), newest region first; `RewriteSplitGlobregs` makes a piece of its
  own for a use or a def no region reaches (`0x10721460`, `0x1072152B`). So a round's pieces never take its own
  parents' ids (they are freed after it); the next round's first pieces take them back, the largest first.
  `sub_10725EED` (`Spill`) retires a web it sends to memory the same way. The parents' id order decides which
  pieces take the free list's ids and which the counter's.
- **Reloads at an edge** (`sub_10724689`, `GrgAirlockEnterloads`, called by `RewriteSplitGlobregs` at the top of each
  block with 1, and before colouring with 0 for the aliased candidates). For each predecessor of the block it takes the
  pieces live into the block (block +0x40) and not out of the predecessor (its +0x44), walks them in ascending id
  (`sub_1070260E` at `0x10724718`, then `0x1072494F`) and makes one reload each: `sub_10726230` finds the insertion
  point (c2scope reads it as before the predecessor's branch, or in an airlock block `sub_10726481` makes when the
  predecessor has several successors; not traced here) and `sub_107249B8` (`CmdInsertEnter`: ecx the home, edx the
  piece) builds the load (opcode 0x163) before it. Each goes in before the point, after the one made before it, so the
  reloads of one edge stand in the tuples in ascending piece id; traced in every group of the four functions below
  (eight groups whose reloads survive to the frame walk), and it is c2scope's reading of 13.10 and 14.00 (`regalloc.md`
  3.6.9, 3.6.11).
- **The frame list takes no id.** No routine creates a spill home: a variable or temporary in memory is its own symbol.
  After allocation `sub_10733E75` walks the blocks in order and each instruction's destinations, then its sources, and
  calls `sub_1073C7E4` (ecx the local, edx 1; ebx holds the instruction) for every operand that reads a local in memory
  (a reload, a store after a def, an operand left in memory). `sub_1073C7E4` keeps the list sorted by size (+0x20) and,
  within a size, puts a new local at the end of its size's run and moves one whose count (+0x34) grew ahead of those
  with fewer (strictly fewer: it stays behind its equals). So two locals equal in size and references are in the order
  in which each reached its final count, which is an order of instructions. In the functions traced the ids reached it
  only through the reloads: where two locals reach their count at reloads of one edge, the one whose piece has the
  smaller id is met first. The frame ids (+0x38) and the packer's visiting order follow the list ("Frame layout").
- **The rule.** Nothing the allocator decides between the walk and the frame list reads an id except three orders:
  the walk's frees (the bucket order), a split round's pieces and retirements (ascending parent id), and the reloads
  of one edge (ascending piece id); the tied pops (`sub_10731D21`) are a fourth, which kept their order at every k in
  the functions measured. So the stream of records one compile makes (each record made, from the free list or the
  counter, and retired), replayed with those orders redone for the walk at k, gives every record's id at k, and
  with them every reload group's order and the frame list. A function's bytes change where one of those changes:
  - `_wrap_ObjectGroup_ForceToGroup` (k above its definition): `object` and `length` (4 bytes, 3 references each) reach
    their count at the reloads of two edges, the pieces numbered 25 (`length`) and 26 (`object`) at k = 0; the pieces
    swap at 32 and 45, the frame list with them; exact 32-44 (retail's order, `object` first).
  - `WeaponSystem_GetTargetList`: the reloads of `pos` and `set` at the list loop's join (no frame tie); `set`'s
    reload first at 42-46, retail's order. The pair is `set` against `pos`, not `targets`, whose first web's id
    happens to flip at the same k.
  - `NiMorphController::CreateObject` (`--top`): `numVertices_` and `numTargets_` (4 bytes, 3 references), reloaded
    together at one edge (`numVertices_` with a temporary at another); edges 5 10 20 41 44 56, exact 0-4, 10-19,
    41-43, 56-63. Its 30 walk edges move many first webs' ids and change nothing else.
  - `PyEmbed::SaveModuleState`: `unsaved` and `dict` (4 bytes, 4 references), reloaded together at three edges;
    above its definition edges 2 3 4 14 16 18 49 57 58, exact 2, 4-13, 16-17, 49-56, 58-63; with `--top` edges
    3 49 50, exact 3-48, 50-63.
  - Scratch (`build/`, not kept): a copy of ForceToGroup's body over stub declarations with three strings passed
    once added: `object`'s and `length`'s reloads swap at k = 25 and 37, and so do the bytes, for `extern int` and
    typedef probes alike. A function of two loops whose `a` and `b` (4 bytes, 3 references) are wholly in memory:
    their webs' ids swap at six k and the bytes never change, because nothing reloads them at one edge and they
    are met in the order of their uses. The first webs' id order is therefore not the rule.
  The replay reproduced the traced ids and frame list at k on every function, and the predicted edges were the
  measured byte edges in all five cases and in CreateObject above its definition (no edge), 64 compiles each.
- **What it predicts.** `python tools/c2imm.py <addr> [--top]` prints the reloads at one edge, the predicted byte
  edges with the pair that swaps at each, and the exact window from one compile per predicted state (two on each
  function above, one for a function with no edge); `--pair A/B` the k at which local A precedes B in the frame list
  or A's reload precedes B's; `--measure` checks both against 64 compiles. A function without a freed immediate that
  moves has no edge, and the count doesn't reach it this way. What retail's state says about the original unit is a
  statement about symbol numbers: the deciding immediates sat in buckets that put the pair in retail's order
  (ForceToGroup: the `"thisown"` string's number was 0 to 12 mod 64 with the other freed immediates where ours are,
  ours being 32), so the original unit numbered that string 32 to 44 later, mod 64, than ours does. No single
  declaration is implied, and dummy declarations that land the window are a fakematch.

### Temporaries (regasg.c `sub_107336F4`, and the split pass `sub_107337EC`)

Two pickers give registers to the values the global allocator left without one. Both are traced by `c2trace --temps`
(`tools/c2temps.py`), which prints every pick with the state it saw and checks it against the rules below.

**regasg (`sub_107336F4`, after the global allocator).** One forward walk over the function's instruction tuples:
- At the start: the register map (`0x1079D6EC`, one occupant per register 1-8) is emptied, eight empty conflict sets
  are made (`0x1079D6CC..`, one per register: the temporaries that may not take it), they are filled
  (`sub_10738C8A` under the global optimiser, else `sub_10751166`), and the cursor (`0x1079D710`) is set to the start of
  the order table (`0x107ADFF4`: eax ecx edx esi edi ebx ebp). Nothing resets the map or the cursor during the walk:
  not a block start, not a call.
- Per tuple, sources first (`sub_107384C2`): a temporary's operand becomes the register holding it, and the register
  is freed unless the same tuple writes the temporary again (`sub_107235BA`). A temporary lives from its definition
  to its one use. Then destinations (`sub_1073855D`): a temporary not yet in the map gets a register from
  `sub_1073C97C`.
- **The conflicts** (`sub_10738C8A`) walk each block backwards from its live-out registers (block +0x28). A temporary
  is live from its use back to its definition. Every live temporary joins a register's set at a global candidate's
  definition in that register, at a use of one that wasn't live yet, at a hard register written (the return value,
  `cdq`'s edx) and at a call's clobber set (a destination of kind 10: eax ecx edx). So a temporary live across a call
  can't take eax, ecx or edx, and one live across a global variable's range can't take that variable's register. A
  one-byte temporary joins the sets of esi, edi and ebp.
- **The preference** (+0x2C of the temporary's record, the operand's +0x18): set by `sub_10738C8A` to the register a
  `mov reg, t` copies it into, then to the source register of a `mov t, reg` that defines it (met last on the
  backward walk, so it wins); `sub_1073C97C` itself sets it, when still empty, from a `mov t, reg` or from a
  `lea t, [reg]` / `[reg+disp]` (no index, no symbol). Any register but esp can be preferred.
- **The pick** (`sub_1073C97C`, ecx the operand, edx the tuple), in order: the preference if that register is free
  and the temporary isn't in its set (the cursor doesn't move); under `/O2` (`0x107AC0B4`) the rotation: from the
  cursor over eax, ecx, edx (wrapping at the first entry that is 0 or above 3), the first register free and not in
  conflict, and the cursor goes to the entry after it; first fit over the whole table (the cursor doesn't move);
  `sub_10767FA8` (a free register the temporary conflicts with is given to an occupant that doesn't conflict with it,
  whose earlier operands are rewritten back to its definition, and the temporary takes the occupant's register);
  under the global optimiser with one destination, `sub_10768205` (moves an occupant's definition and restarts the
  tuple); then an eviction (`sub_1076860C`, `sub_1076839F`, `sub_1076925B`) or a spill (`sub_1078BA26`).
- **What reaches esi, edi, ebx and ebp here**: the preference, or first fit when eax, ecx and edx are all busy or in
  conflict (a temporary live across a call, or across the ranges of global candidates in all three). The rotation
  never gives them.

**The split pass (`sub_107337EC`, after regasg, under the global optimiser and `/O2`).** For the Pentium, a
read-modify instruction with a memory operand is cut into a load into a free register, the operation on the
register, and a store back (`add [m], r` -> `mov x, [m]; add x, r; mov [m], x`; `sub r, [m]` -> `mov x, [m]; sub r, x`):
- It walks each block **backwards**, keeping the registers live at each instruction (from the block's live-out set).
  At each block the cursor (`0x107AC2DC`, an index into the same order table; `0x107AC2E0` the table's length, 8) is
  set to the last index, so the block's first pick starts at eax.
- Every instruction whose opcode has bit 0x400 in `0x107A0494` takes a pick from `sub_1073A0FD`, **whether or not it
  has an operand to split**: `push`, `inc`, `dec`, `neg`, `not`, the shifts and rotates, `adc`, `add`, `and`, `cmp`,
  `or`, `sbb`, `sub`, `test`, `xor`, `xchg`. A `cmp edi, ebp` or a `push eax` moves the cursor like a split does.
  The instruction's destination memory operand is split first, else a source one (`sub_1073C419`); not one of two
  bytes; a one-byte operand needs eax-ebx, else a second pick asks for one.
- `sub_1073A0FD` (ecx the live set, edx 1 for a byte register): round 0 from the entry after the cursor, round the
  table back to it (the cursor's own entry is not examined), the first register not live that the function already
  uses (register record +5 bit 0x10); round 1 from the table's start to the cursor, any register not live; round 2
  first fit. The cursor goes to the register taken. So this picker gives esi, edi, ebx and ebp as readily as eax:
  after `ecx` and `edx` it reaches `esi` next.
- After the schedule, `sub_1073E113` undoes a split whose pieces the scheduler left together: the code then keeps
  the memory operand (`cmp [esi+8], 0`), but the pick had moved the cursor.
- The driver's order (read at `0x1073374F`..`0x1073378A`): `sub_10738C8A` (conflicts and preferences), then
  `sub_107392C7`, then the cursor is set and the walk runs; `sub_1073932C` and `sub_107395E3` run after the walk, so
  neither can move the cursor or a rotation pick (they can only rename a register afterwards). `sub_107392C7` acts
  only under `/O2` with function flag 8 (fn +0x34), per block through `sub_107638E0`, and changes tuples only when that
  returns non-negative (the path at `0x10777BE7`); probed on PulseWeapon::CanFire and TorpedoTube::CanFire: the flag
  is set, the path is never taken. Not read further: what `sub_107392C7`'s path does, `sub_1073932C` (a
  loop-invariant address into a register free in the whole loop, first fit over the table), `sub_107395E3` (a
  callee-saved register referenced fewer than 3 times, `sub_1073FEFE`; the likely renaming behind the three
  contradicted split loads of NiAnimBlender::SaveBinary) and `sub_10751166` (the conflicts without the global
  optimiser).

**Validation.** `python tools/c2temps.py validate <addr>...` compiles the units under the tracer and checks every
pick of each function against the rules above (the register and the cursor after), then lines the picks up with the
compiled function: a temporary's defining `mov`/`lea`/`movzx` and a split's load must be in the code with that
register (matched by mnemonic, register and the memory operand's base and displacement, or a frame slot), or have
been removed or rewritten by a later pass (the tuple unlinked through `sub_1070211E`, or changed by the rejoin
`sub_1073E113`, or the split undone, the code keeping the memory operand). On 34 matched functions (17 game, 17
NetImmerse, 64 to 2080 bytes): the rules reproduce all 634 regasg picks (register and cursor) and all 1680 split picks; of the 741 instructions the picks should leave, 725 are in the code with the traced register, 86 more were removed or undone by a later pass (a split rejoined, a copy rewritten, a tuple unlinked), 10 are not found but the same load is in the code used by another pick or the register is written by a copy (a load forwarded by a later pass: not followed by the line-up), and 3 contradict the trace: three split loads of NiAnimBlender::SaveBinary (`cmp eax, [ebx]` split into ecx; the code has `mov eax, [ebx]; ...; cmp ebp, eax`), whose registers a pass after the split renamed (not traced; `sub_107395E3` is the candidate).

**The census** (`python tools/c2temps.py census <addr>... [--json F]`; `diverge <addr>` for one function) compiles
each function traced and lines its code up with retail's (relocations masked, registers masked for the alignment, a
branch's target compared through the line-up). It prints first the **earliest difference of any kind**, then the first
instruction whose registers differ, marked when it comes after the earliest one. Each traced pick is lined up with
the instruction it left by position (a longest common subsequence over the picks in tuple order and the code, the
split picks after the regasg ones), and a frame slot is told apart by its offset from the entry esp (the stack depth
taken out: pushes, `sub/add esp`, the arguments a callee pops), so two loads of one `[esp + X]` at different depths are
different slots. Over the 105 register walls at 95% or more (`openwork walls register 95`, 2026-12-03 tree):

  | earliest difference | functions |
  |---|---|
  | order: the same instructions in another order, or one moved a few places (the scheduler: `schedwant`) | 37 |
  | an instruction more or fewer (a statement, a copy, a spill or reload; a move further than 8 places lands here too) | 23 |
  | a register (the pick or the global candidate behind it: below) | 19 |
  | a frame slot at another offset (`--frame`, `framemap`) | 5 |
  | operand order: x87 (st(i) against a memory operand, `c2float`, `--operands`) or a commutative operation's | 6 |
  | operands swapped with the same registers (`--operands`, `--addr`) | 4 |
  | other operands or other instructions | 6 |
  | a branch reaching another instruction (control flow) | 3 |
  | a float copy (x87 on one side, integer moves on the other: `c2float`) | 2 |

  Of the 19 whose earliest difference is a register, 10 are a regasg rotation pick, 3 a split pick and 6 no
  temporary pick (global allocation, an edge reload, a pop). In 21 more a register differs later, after a structure
  difference, and is then usually its consequence (the earlier census named the pick in 9 of those). 61 functions
  have no register difference in the lined-up code at all: their wall is the order, the frame or the operands.
- **The lag check.** For a rotation pick that differs, `diverge` tests what retail's register fits: the register the
  pick gives without rotating (first fit with the cursor left in place: a preference, or a value that is not a
  temporary in retail), one cursor step back (one rotation pick fewer before it) or on (one more); and for every later
  rotation pick lined up, whether retail's register is ours, one step back (lag) or one step on (lead). A value that
  took its register without moving the cursor leaves every later pick lagging by one. Nine walls show it (0x49C9D0,
  0x519F30, 0x575180, 0x57D780, 0x57F580, 0x584930, 0x592680, 0x7172A0, 0x742AD0): retail's value has eax in all nine;
  in 0x519F30, 0x57F580 and 0x742AD0 every later pick lags, in 0x7172A0 and 0x592680 the lag holds over part of the
  rest, and the two CanFire functions have no later pick.
- **Why a value takes eax without rotating** (read in `sub_1073C97C` and `sub_10738C8A`, and measured): a temporary
  takes a register without moving the cursor only through its preference, and the preference comes only from a `mov
  t, reg` that defines it or a `mov reg, t` that uses it (`sub_10738C8A` sets it at a `mov` into a register, and
  resets it to 0 at `0x1073904E` at any other use, walking backwards). A value loaded from memory and used as an
  address base has neither, so in retail it was **not a regasg temporary but a global candidate**: a variable or a
  value-numbered common subexpression, which the global allocator gives the first free register of its table (eax
  when nothing interferes) and which never touches the rotation cursor. Measured on the CanFire pair (PulseWeapon
  0x575180 needs one rotation pick more, TorpedoTube 0x57D780 one fewer, on the same inline's parent load): a second
  read of the same member in the same stretch (`parentSubsystem != NULL && ...`) makes the load one common
  subexpression used twice, and it takes eax in both functions, the rest of the code unchanged but for the test the
  second read adds. A named local used once does not do it (it is propagated into its use and the load is a temporary
  again), and neither does any spelling of the inline (an accessor, a parent local, a float local, the operands
  swapped). The source retail needs is therefore the value used twice in one available range (no call or store
  between) with the second use leaving no instruction of its own; no such construct with evidence is known yet.
- **A key sort as one shared wall.** SetClass::Update 0x40FFB0 and `_wrap_TGNetGroup_Validate` 0x5E6B50 share the
  operand sort of `count - (index + 1)` in the inline DeleteAt: the count's memory leaf `[temp]` weighs
  `7 + ((key mod 4) << 14)` and sorts before the index temporary (`(key << 6) & 0xFFFF`), where retail has the index
  first in 0x40FFB0 and the count first in 0x5E6B50. The count's address temporary is a value-numbering (hash)
  temporary, so `c2keys --flip` gives each need as more hash temporaries before it: distinct expressions in the
  optimiser's value-numbering walk, not frame or plain temporaries. 0x40FFB0 needs one more (mod 4) between hash
  temporaries #525 and #642 (after the elapsed-time computation, before the cameras loop's count; it also flips that
  loop's `i < count` compare), 0x5E6B50 two or three more between #224 and #276 (it also flips S78 and S85). One wall
  in kind, two needs in amount: a change inside the shared inline adds the same number to both and cannot give 1 in
  one and 2 or 3 in the other, so each function's need lies in its own statements before the inline (a distinct
  expression the original computed there: an accessor whose address expression differs from a direct member read, a
  value not folded with an equal one).

**Using it on a wall.** Read the earliest difference first: when a structure difference (an instruction more or fewer,
an order, a float copy, a branch target) comes before the first register difference, work on it first, since the
register difference is then usually its consequence. For a rotation pick, read the lag check before trying spellings
that change the number of picks: when retail's register is what the pick gives without rotating and the later picks
lag by one, retail's value was a global candidate (above), and no spelling that adds or removes a rotation pick
elsewhere is the answer. A split pick is decided by the number of flagged instructions after it in its block (the
cursor counts them from eax) and by the registers live there; a regasg rotation pick by the number of rotation picks
before it in the whole function (the cursor runs over the function, not the block). The need is written as a cursor
position ("the pick needs the cursor at ebp: one more flagged instruction after it in the block that takes ebp, or a
block boundary between"), and a spelling is worth it only when the original plausibly had that instruction or that
boundary. A key-sorted operand order shared by several functions (the DeleteAt sort) is read once with `c2keys
--flip` per function: the kind of the need is shared, its amount is each function's own.

## Frame layout (stack.c, `sub_1074B617`)

- Locals left in memory are placed one at a time in list order (`0x1079F220`, chained at +0x2C). Each first tries
  the fixed slots (kind 5, already placed: the first, lowest-index fixed slot at least as large and not interfering);
  then `sub_1074BAE6` tries the **newest earlier slot at least half its size** (`own size <= 2 * slot size`) that
  doesn't interfere, growing the slot to the larger size and adding the local's reference count to the slot's;
  else it opens a new slot. Slots are 20-byte entries (`0x1079F228`): +0 members, +4 interference, +8 size,
  +0xC reference count. VC5 agrees.
- If the frame's total exceeds 0x80 bytes, the non-fixed slots are re-sorted by `refs * 1000 / size`, descending,
  with a recursive middle-pivot quicksort (`sub_10761BF0`: unstable, so equal keys can swap). VC5 agrees.
- With a frame pointer or EH (function flags 0x10 / 0x600000), if any local joined a fixed slot and the frame is at
  least 0x70 bytes, the packing is redone without joining fixed slots.
- Offsets: without a frame pointer slots are assigned from index 0 upward; with one, from the last slot down.
- The packer runs only when some local isn't fixed (`sub_10733BF8`: local count `0x1079F20C` against fixed count
  `0x1079F21C`); otherwise the frame is the fixed slots alone.
- The list's records are operands (as the register candidates' +0x00: +4 kind, +0x20 size, +0x2C next, +0x34
  references, +0x38 id; +0x00 the source symbol, whose +0x18 is the name). The list is built by `sub_10733E75`'s
  walk over the tuples through `sub_1073C7E4`: sorted by size, ascending, then by references, descending, equal
  ones in the order they reached their count ("Candidate ids and the declaration count"); the ids (+0x38) follow
  the list (`c2trace --frame` and `c2imm` print it: the 1-byte `bool`s before the 4-byte locals, `char[256]` last in
  PyEmbed::SaveModuleState). Final offsets: a temporary's goes into its
  symbol record's +0x0C, any other local's to its own +0x28.
- **A local with a destructor gets its id where the front end first emits its destruction**, not at its declaration:
  an inner block's object closes first, so `TGRect outer; ... { TGRect inner; }` numbers `inner` first and packs it
  lower (TGParagraph::VirtualSlot92). A `return` before the inner block emits the outer object's destructor there and
  numbers it first: TGIcon::Move matches with its two early returns (`if ( !IsVisible() ) { ...; return; }`), and
  TGUIObject::Move/SetPosition take retail's rectangle order the same way. Renaming or moving the declaration
  doesn't move the id.
- **A parameter reassigned from itself keeps its slot to itself.** `dx = PixelAlignValue( dx );` leaves the
  inlined `int pixels` out of `dx`'s fixed slot (it interferes there); `float alignedDx = PixelAlignValue( dx );`
  leaves `dx` dead after its read, and both the pixel count and `alignedDx` join `dx`'s slot, retail's
  `mov [esp+0x40], eax; fild [esp+0x40]` in TGIcon::Move and TGUIObject::Move.
- `c2trace --frame` prints the list in packing order, every slot as the packer leaves it (size, references, sort
  key, members) and each local's final offset; inlined copies of one callee's local show as several locals of one
  name.

## Frame layout at /Od (the front end's local order)

At /Od (no packer) a scope's named locals are laid out by a hash of their names, measured against the SDK's debug
NetImmerse 3.1 (AnimOnly.exe) by scratch compiles: `v = (v << 2) + (v >> 4) + c` over the name's characters (32-bit),
bucket `(v ^ (v >> 16)) % 16`. A lower bucket sits closer to ebp; within a bucket the later declaration comes first;
compiler `$S` temporaries come after the scope's named locals, and nested scopes are allocated after their parent.
So a local's /Od slot order narrows its name without proving it: names chosen to fit it are marked `(name
invented; fits the /Od frame order)` unless an assert or the lineage gives them (AGENTS.md, the ruling on NetImmerse
local names). A frame decided by `$S` numbering can't be fitted by names. The model and a solver (fewest renames
that give a target order) are kept as `tools/od_names.py`.

## Operand order of commutative operations (the global optimiser)

Which operand of a commutative operator (`0x107062EC` tells which; checked for float and integer `+` and `*`) is
evaluated first, and which one a `fmul`/`fadd` takes from memory, is a sort, not the source's spelling. Read by
bw1-decomp (`docs/msvc6_operand_order.md` there, CC0) on the same C2.DLL build; the addresses, the weight formula for
leaves and products, and the leaf fields below were confirmed on our DLL by breakpoints with `tools/c2dbg.py` on
scratch compiles, and the hash of every operand kind (`sub_1070DB59`) by `tools/c2keys.py`, which recomputes each
stored weight from the symbol keys.

- **The sort** (`0x1070D7DD`, under `/Og` only): for every node of every expression tree after inlining, each operand
  gets a 32-bit weight (`sub_1070DA9A`, `ecx` = node, the weight returned in `eax` and kept at node +0x0C); a
  commutative operator's operand list is then sorted by weight, **descending**, with a stable merge sort (comparator
  `0x1070F6AE`, -1/0/1). Without `/Og` nothing is sorted: the scratch `a*b` against `b*a` compiled as written under
  `/Od` and identically under `/O2`, and so did `a->x*b->x + a->y*b->y + a->z*b->z` against the same terms in another
  order, and integer `a*b + c` against `c + b*a`.
- **The weight** is `height << 24 | size << 16 | hash16`. A leaf has height 0 and size 1; an expression's size is
  its operands' sizes plus one, and its height grows with its tallest operand. `hash16`: for a variable leaf (node
  kind 2, the low byte of +0x08) `symbol number << 5`, `<< 6` for a temporary ("The symbol keys" below has the full
  formula, "Base and index of a two-register address" the table by node kind); for an expression the sum of `operand hash << i` over its
  operands in list order, plus `opcode - 0x145`; a constant's is its value (and constants lose the size bit, so they
  sort last); a memory reference with a non-zero offset is an expression over an address temporary. Measured: in
  `float h( float a, float b ) { return a * b; }` the leaves weigh 0x10040 (`_a`, number 2) and 0x10020 (`_b`,
  number 1), the product (op 0x16F) 0x10300AA = height 1, size 3, `0x40 + (0x20 << 1) + 0x2A`.
- **The symbol number** (the key) is the dword at +0x1C of the leaf's descriptor (node +0x14; the descriptor's
  +0x00 is the front end's symbol record, name at +0x18, as for the register candidates). It is handed out by the
  allocator below when the symbol is created, so two same-shaped leaves are ordered by which was created first, with
  the free lists' reuse; `tools/c2keys.py` traces and replays it.
- **What code generation does with the sorted list:** a sum evaluates its operands first to last, so the heaviest
  term is computed first and the lightest added last; a binary x87 operation loads the first (heavier) operand and
  takes the second as its memory operand, except when exactly one operand is a memory reference, which then becomes
  the memory operand.
- So two same-shaped leaves are ordered by their symbol numbers alone, and only a change of numbering (a local
  first referenced earlier or later, another inline expanded before the site, a temporary more or fewer) flips them;
  a textual swap never does. Two operands of different height or size are not ordered by keys at all: no
  renumbering moves them, only another shape of one operand. A helper spelling that moves the order is a lead, and
  needs its own evidence like any other (R17).

### The symbol keys: the allocator (C2.DLL 8966)

Read in the code (Ghidra's decompilation and `notes/c2dis.py` in `C:\Recomp\c2-ghidra`) and traced with breakpoints
(`tools/c2keys.py`, on scratch files and on 0x53D690, 0x5B88E0, 0x7BF5C0, 0x846420 and 0x7B0330: the model below
replays every traced key, 16,538 of 16,538 in 0x7B0330). The names in brackets are the routines' names in a peer
project's reading of later builds of the back end (cl 13.00.9044 and 14.00), given where our code does the same; the
addresses are ours.

- **One table per function.** `sub_1071B9B0` [SymInit], called for each function from `0x1071B966`, resets the key
  counter `0x1079BC4C` to 0 and takes four blocks: frame keys 0-31 (current block `0x1079BC70`), global 32-63
  (`0x1079BC68`), temp 64-95 (`0x1079BC5C`), other 96-127 (`0x1079BC64`). The hash block (`0x1079BC74`) is taken at
  the first value-numbering temporary. Key 0 is a dummy frame symbol, marked free (kind 0x10) and never listed. So a
  function earlier in the unit changes no key of a later one; an inline expansion is read into the caller's table.
- **Blocks.** `sub_107079C3` [SymAllocPool] makes a block of 12 bytes of header and 32 symbols of 0x54 bytes (0x58 on
  9044, 0x60 on 14.00) and numbers its 32 slots from the counter when it is made. A class whose block is full takes
  the next 32 keys after every block any class took before it, so in a long function a frame key is block base plus
  position, and the blocks of all classes interleave (0x7B0330: 165 blocks, keys up to 5142).
- **Allocation.** `sub_107017EB` [SymAlloc] (fastcall, kind in `cl`; class byte table `0x10702810` indexed by
  kind - 3, jump table `0x107027F8`): kinds 0-3 and 6 are temp, 4 (a local) and 5 (a parameter) frame, 7-8 global
  (globals, statics, string literals), 9-11 other, 15 hash; 12-14 have no class. Only temp (free list `0x1079BC60`) and
  frame (`0x1079BC84`) have a free list, popped before a fresh slot; global, other and hash always take a fresh slot.
- **Free.** `sub_10706247` [SymFree] (fastcall, `ecx` = symbol) walks the chain (+0x0C: a symbol and its field
  views): when the head has kind 3 every member goes on the temp list, otherwise on the frame list (a global's key
  included), each pushed in chain order, last in first out. Traced: frame symbols are freed only at an inline splice
  (the callee's parameters); locals and their views are never freed, block-scoped ones included; value-numbering
  temporaries become kind 3 when made and are freed onto the temp list, where later temporaries reuse their keys.
- **Creators.** `sub_1071DB20` [SymMakeUserVar] (a front-end symbol: local, parameter, global, static, string
  literal, a c1 temporary `$T`; `ecx` = its record, whose +8 caches the symbol); `sub_10703BA0` [SymMakeEquiv] (a field
  view, same class as its base); `sub_10702AF5` and `sub_10710033` [SymMakeTmpReg] (a temporary); `sub_10707EBC`
  [SymMakeHashVar] (kind 15, then stored as kind 3; called from `sub_10707E22`, the value-numbering table).
- **The order of allocation**, traced:
  - the reader: the dummy, then the parameters in reverse declaration order (`this` first: `h( a, b )` gives b 1,
    a 2), then each local, global, field view and temporary at its first reference in the function's IL
    (evaluation order: `float x = F1(); float y = F2();` gives x 1, y 2; declaration order and names count for
    nothing). A struct local takes 1 key, its first field read or written 1, and each later field a rest view of the
    remainder (8 bytes at +4 of a 12-byte point) and then the field: `v.x`, `v.y`, `v.z` written give 6 keys. An array
    takes 1 and 1 per element touched. A label, a called function and a constant take none;
  - the inliner, after the reader, site by site in IL order and depth first (a callee's own sites inside its
    expansion, before the next site of the caller), call arguments right to left (`Pair( G( p ), H( p ) )` expands H,
    then G, then Pair): the callee's parameters in reverse order, then its locals at first reference, then its
    temporaries. At the splice each parameter is freed with the temporary that held its argument (`0x1075C539`,
    `0x1075C52B`), so the next expansion's parameters take the same frame keys, last freed first; the callee's locals
    keep theirs (one key per expansion);
  - the optimiser last: temporaries and value-numbering temporaries, with heavy reuse (13,565 temporary allocations in
    0x7B0330 against 2,292 hash keys).
- **The hash** of a named leaf is `((v & 0x7FF) << 5) ^ (v >> 11)` with `v = (key >> 16) ^ (key & 0xFFFF)`, of a
  temporary `key << 6` (16 bits), of a temporary with one definition its definition's hash, of a plain dereference
  `[p]` `7 + (hash(p) << 8)`: keys 2048 apart hash almost alike (checked on 206 of 207 sites with a key past 2048 in
  0x7B0330), a temporary counts by `key mod 1024`, and a pointer under a dereference by its low byte (`key mod 8` for
  a named one, `mod 4` for a temporary). An expression's hash sums its operands' stored hashes, so a memory operand the
  optimiser formed from a load after weighing it (a stored weight with a height) hashes as that load; c2keys reads it
  that way and checks every recomputed weight against the stored one (1,280 of 1,282 in 0x7B0330; the two misses hash
  a call's code-address leaf).
- **Where the peer's reading of other builds differs:** its five classes with a free list each (14.00) are two lists
  here, and a freed global goes on the frame list (as on 9044); the two unnamed c1 globals 9044 numbers 32 and 33 at the
  end of every reader are not made here (a function's first global is key 32); SymFree does not touch the front-end
  record. Its other rules (blocks of 32 from one counter, parameters reversed, first reference, the splice free,
  arguments right to left, depth first, the lazy hash block, the periodic hash) hold on 8966 as traced.
- **What c2keys prints and replays** (`docs/toolchain.md`): the stream per function (each symbol with its class, what
  made it and the phase: the reader, an expansion by path `Outer#1/Inner#2`, the inliner between sites, the
  optimiser), the replay check, each comparison the keys decide (same height and size) with every leaf's creation, and
  `--flip S<n>[,S<m>]`: the single edits of the stream (k frame or temporary allocations more at a point, k more
  value-numbering temporaries when a site's leaf is one, a named symbol fewer, one of the sites' symbols first
  referenced earlier) that reverse those sites, each replayed through the allocator, with the other sites each one
  flips. A value-numbering temporary is one distinct expression of the function's walk; its key counts the hash
  temporaries made before it (no free list), so only more or fewer distinct expressions before it move it
  (LensFlare::UnSerialize's list-block store needs 2 or 3 more). A frame insertion moves only the later fresh frame keys (and the
  blocks taken after a full frame block), not the temporaries: c2addr's uniform shift table is the approximation of
  this. `--variant FILE` traces a variant of the definition, so a candidate spelling's keys are read before it is
  compiled for a score.

## Base and index of a two-register address (code selection)

Which register of `[eax+ecx-8]` is the base (printed first, the SIB base) is the commutative operand sort's order on
the sum that forms the address, not a code-selection preference: **the operand the sort puts first becomes the
base.** Read from C2.DLL and checked with breakpoints (`tools/c2trace.py --addr`, `tools/c2addr.py`).

- **Where.** After the global optimiser and before the global register allocator, the address matcher
  (`sub_1072AC94`, called from `0x1072936B`/`0x107294A4`/`0x107294E3`) starts at the register that holds an
  address and works backward through its defining tuples, folding adds and constants into one operand. It builds the
  operand with `sub_1070148F` (an indirect operand, node kind 6: `mov [eax+ecx-8], 0`) or `sub_10726CD5` (an address,
  kind 5: `lea edx, [eax+ecx+0xC]`): fastcall, ecx = IL op (0x14C one register, 0x14D base + index, 0x14E/0x14F
  scaled index), dx = type, then symbol, displacement (+0x24), base (+0x28), index (+0x2C). The scale's log2 is the
  low nibble of +0x10. The listing printer (`0x107753A9`, the `[%s` / `+%s` / `*%d` strings at 0x107A6D78..0x107A6DB4)
  prints +0x28 first; a one-register operand (op 0x14C) keeps its register at +0x2C. The register nodes are pseudo
  registers when the operand is built; allocation fills in the real ones later, and a spilled operand's slot is
  replaced by its reload, so the slot, not the register, is what code selection decides.
- **The rule.** The sum's add tuple is two-address: the register is loaded with the sort's second operand and the
  first is added to it (as a register or a memory operand). The matcher, chasing that register, makes the added
  operand the base and the register's earlier value the index. So the heavier operand is the base, whether it is a
  variable, a memory load or a common subexpression: in CharacterClass::UnSerialize the `items` load sorts first
  (base `eax`), in CameraMode::UnSerialize the `size * 12` subexpression does (base `ecx`), with the same registers.
- **The weights** are those of "Operand order of commutative operations"; two leaves differ only in `hash16`, which
  `sub_1070DB59` computes by node kind (jump table 0x1070E7E0, index table 0x1070E800):
  - a variable or temporary leaf (kinds 1-2) whose descriptor's +4 is 3: `number << 6` (seen on every unnamed
    temporary of these sums); any other descriptor kind: `fold(number)` mixed `<< 5`, `((v & 0x7FF) << 5) ^ ((v << 5)
    >> 16)` (the parameters `_a`/`_b` above, `this`, the named loop counter `i` of NiBezierTriangle::VirtualSlot45);
    node kind 3: `fold(number)`; a temporary whose descriptor +0x14 holds an expression (a common subexpression)
    hashes as that expression;
  - a memory reference or address (kinds 5-6): `fold(displacement) + op - 0x145 + (hash(its base) << 8)`; the index
    doesn't count, and of the base only the low byte survives the 16 bits: for a `number << 6` base, `number & 3`;
  - an expression (kind 12 and up): the sum of its operands' stored hashes `<< i` (i = 0..7, list order), plus
    `op - 0x145`;
  - `fold(x)` is `(x >> 16) ^ (x & 0xFFFF)`; every result is cut to 16 bits.
  So a temporary `#n` against a load through temporary `#m` compares `(n << 6) & 0xFFFF` with
  `((m & 3) << 14) + 7`: the order changes with `n mod 1024` and `m mod 4`.
- **The numbers** are the keys of "The symbol keys: the allocator" above: fixed when the symbol is created, by
  class (temporaries and frame symbols apart), with the temp and frame free lists reused first. `c2trace --addr`'s
  shift table moves every number above a point alike, which is exact only within one class; `tools/c2keys.py --flip`
  replays the allocator instead.
- **What `c2trace --addr` prints.** Per function, each two-register address the matcher builds (S1, S2... in build
  order) with its final registers; the two operands as the sort saw them, each hash taken apart (`[temp #1226]` is
  a load through temporary 1226, `temp #9{...}` a common subexpression); and the arithmetic of a flip: the nearest
  shift of every symbol number from the lower operand's up ("numbered before both"), and of the later operand's
  numbers only ("numbered between them"), that reverses the two. A table follows: for k = -4..+4 symbols more or
  fewer numbered from a point P on, which sites flip together. A site that needs a shift the table doesn't offer
  alone needs two changes (one point up, another down) or a different reuse of freed numbers: compiler state, not a
  spelling. An operand rewritten in place later (`mov [esi+4], 0x14D` at 0x1071F93A, 0x10754B05, 0x1077A8A4,
  0x1077AA8D: a register added to an existing operand, into a fixed slot) prints the pass instead; operands built by
  copying another print nothing yet *(open)*.
- **Measured.** On a scratch copy of NiTListBlock's constructor the last item's store is `[eax+ebx-12]` (the load
  through temporary 166 first, the `size * 12` temporary 165 second); `pad[5] = 1;` before the `new` creates two
  descriptors, the table's predicted +2, and the store becomes `[ebx+eax-12]`; +5 and +9 leave it, +6 flips it again,
  each as computed (`tools/tests/test_c2addr.py` runs the first pair).

## Float copies (fppeeps.c, the global optimiser's forward substitution)

Every 4-byte float assignment is lowered to an x87 pair, `fld src` (IL opcode 0x60) then `fstp dst` (0x63). Integer
moves come later, from one peephole; whether a copy goes through the FPU is decided by what stands between the two
tuples. `tools/c2float.py <unit|file.cpp> <function> [--il]` prints the statement tuples after inlining
(`0x10718EAF`) and after the optimiser (`0x107281CD`), then each fstp as the peephole sees it, with its verdict.

- **The peephole** (`sub_1072FEF2`, called twice from the register allocator `sub_1072FB58`; its cold half
  `0x107773AF` does the rewrite): an fstp whose *previous* tuple is the fld becomes one move (opcode 1, later a
  `mov reg, src; mov dst, reg` pair, or `mov`/`push`), and the fstp is deleted, when all hold:
  - neither the fld's source nor the fstp's destination is a register (operand kind 1);
  - both have the same type (a `double` source stored to a float keeps the FPU);
  - an indirect operand (kind 6) has no index register (operand +0x2C): **`float a = p[i];` and `arr[i]` keep
    `fld [base+index*4]; fstp` even at one copy level**;
  - the function's optimisation word doesn't have bit 18 (`0x107AC0A4`, set from the word in `sub_1071BC73`, and set
    by the inliner when it expands a callee whose word has it; not `/Op` and not `#pragma optimize("p")`).
  `/O2` (bit 23, `0x107AC0B4`) extends the rewrite to 8-byte doubles; without it only `float` (type 0x4004) is
  merged.
- **What separates the pair: an op 0x162 tuple.** The global optimiser (`sub_107130CB` -> `sub_10711AFA`) forward-
  substitutes a single-use definition into its use: `x = <expr>; ... y = x;` becomes `y = <expr>` and `x` goes.
  When the substituted value is a float (type 0x4xxx) it wraps it in an op 0x162 tuple, a float value held in a
  register (`sub_10701330( 0x162, ... )` in `sub_10711AFA`, after the liveness checks `sub_107428F6` and
  `sub_10742AD4`). Lowered, that is `fld src`, an st(0)-to-st(0) move (op 0x162, emitted as nothing), `fstp dst`:
  the fstp's previous tuple is the move, so the peephole leaves the pair alone.
  A plain variable on the right (`x = g_s.in.v`, `x = param`) is copy-propagated instead, with no 0x162: integer
  moves.
- **So, in source terms**, a float copy goes through fld/fstp when its value reaches the destination through an
  intermediate the optimiser substitutes away, and that intermediate was set from an expression that isn't a plain
  variable (a load through a pointer or `this`, `p->m`, an element, arithmetic):
  - a nested inline accessor: the inner inline's return value is a compiler temporary, so `float a = o->Get2();`
    with `Get2() { return in.Get(); }` is `$T = *(o+off); a = $T` after inlining and `a = 0x162(*(o+off))` after the
    optimiser. A one-level accessor `return w;` is substituted by the inliner itself (`a = *(o+off)` straight after
    inlining): adjacent pair, integer moves;
  - a named local copied into another (`float a = p->w; float b = a;`), an accessor that names its local
    (`float x = w; return x;`), an inline function's parameter copied into a local: the same shape;
  - the destination can be a named local, a global, `*p`, or the argument slot (`fstp [esp]` when the
    substituted variable's only use is a push).
  The intermediate has to be single-use: a temporary or local with two uses isn't substituted, keeps its frame slot
  and is copied with integer moves (`$T` in the EH case below).
- **The six hidden-level accessors** (x87.md): an inner inline (`return r.GetWidth();`), a named local in the
  accessor (`float x = w; return x;`) and a template value wrapper (`return w.Get();`) give the same tuples after the
  optimiser (`R = 0x162(*(this+off)); a = R`); before it they differ only in the intermediate's symbol (`_x` against
  an unnamed `$T`), which leaves nothing in the object. Their front-end costs differ by one (27, 28, 27 against 23 for
  `return w;`), all under 40, so they are free at every site and don't move a budget; the inner-inline and wrapper
  spellings add one nesting level (an `inline_depth` limit could tell them apart, nothing else). `return (double)w;`
  and a `double` return from an inner inline are folded back to integer moves.
- **Under EH** (a destructor object anywhere in the function), forward substitution is cut at each EH state marker:
  `sub_10711AFA` walks the tuples, and at a kind-20 tuple (the state changes `op 0x1A0`, `op 0x1A8`) or an op 0x187
  tuple (`0x10711FD2`) it drops (state 0xB, `0x10712166`) every pending candidate that hasn't seen exactly one use,
  and every one that has but whose value is a plain load (kind 1 or 2 with a defining symbol, `0x1071217E`). The
  candidate list spans the whole function, not a block, so a marker after the copy kills it wherever the
  destructor object is constructed. That is why `float a = o->Get2(); Use2( a, a );` gives integer moves into `$T`
  under EH. What survives under EH: a named local or an inline's parameter as the last link before a call argument
  (`float t = o->Get2(); m.F( t );`, `m.H( o->Get1() )` with `H( float t ) { float u = t; F( u ); }`) gives
  `fld; fstp [esp]`. Retail's `fld; fstp [slot]` followed by an integer reload and push (Editor::~Editor,
  UtopiaModule::UpdateWindows) and its `fld; fstp [slot]` of a multi-use local (EngPowerCtrl::HandlePowerChange,
  STFileMenu::Refresh) were not reproduced: every scratch spelling tried (one, two and three levels, a named local,
  a local copied into another, an inline parameter, before or after the destructor object) gives integer moves or
  `fstp [esp]` *(open)*.

## Float constants the back end folds

A float constant C1 writes is named for its float value (`1.0f / 255.0f` in the source: `__real@4@3ff78080810000000000`);
one C2 computes, from a constant division the inliner exposed (`Inv( 255.0f )` with `inline float Inv( float x ) {
return 1.0f / x; }`), is named for the extended-precision quotient (`__real@4@3ff78080808080808000`). Both hold
0x3B808081, but the names differ, so the linker keeps two copies: **a float that retail keeps twice can be a literal at
one site and a back-end fold at another** (scratch compile; bw1-decomp's `docs/msvc6_matching_tips.md`). Under `/O2`
**every division by a float constant is a multiply by a folded reciprocal**: `v / 10.0f` compiles to `fmul
[__real@4@3ffbccccccccccccd000]`, `v * 0.1f` to `fmul [__real@4@3ffbcccccd0000000000]`, the same 4 bytes (0x3DCCCCCD)
under two names; `v * Inv( 10.0f )` takes the division's copy. Only an exact reciprocal (`v / 4.0f`, `fmul [0.25]`)
shares the literal's name. So docs/levers/x87.md's open two-copy constants (0.1f, 0.05f) read as `* 0.1f` at the
sites of one copy and `/ 10.0f` (or `/ 20.0f`) at the other's.

## Scheduling (schedmd.c)

After the frame layout, the per-function loop runs one list scheduler over the machine instructions (`sub_107374AA`,
called from `sub_10757FC2` with its second argument 0; the FP-stack variant behind a nonzero argument isn't called in
our builds). `c2trace --sched` prints every decision below as it happens (`tools/c2sched.py`).

- **Regions.** `sub_10737A43` cuts each basic block into regions of at most 81 instructions (`0x51`, counted over
  every tuple, the ones that emit nothing included), ending at a label, a branch or the block's end; a call does not
  end a region. A region with fewer than two real instructions isn't scheduled (`sub_10737A97`).
- **The graph.** `sub_107396F6` gives each instruction a node (0x3C bytes, `sub_10739A2D`): +0x36 its **sequence
  number**, the position in the region's input order (the order the code generator emitted, i.e. IL order); +0x1C
  the instruction; +0x38 its latency and +0x39 low bits its pipe class, both from the per-model opcode table
  (`0x107A0DD8` for /G5 and /G6, 12 bytes per opcode: latency, busy, class); +0x3A bit 0 "reads memory", bit 1
  "writes memory". Edges carry a latency (+0x14) and a kind; register and memory dependences, the FP stack register
  (every x87 instruction reads or writes st(0), so **x87 instructions keep their input order**), and "soft" edges an
  address fold or an esp adjustment can break (`sub_10751EA0` rewrites the displacement when a node moves past a
  push or an `add esp`).
- **Priority** (`sub_1073A684`): `height` (+0x34) is 1 + the largest `successor height + edge latency` (the longest
  path to the region's end). The static priority (+0x28) is a sum of terms, each shifted by the model's table
  (`0x107A0D98`, eight shorts per model; a negative shift is a right shift): fold bit (+0x39 bit 7), height, number
  of successors, a critical-path bit, reads memory, and for an instruction whose type is float, writes memory. Under
  /G5 (CPU word `0x107AC0B0` = 5: our builds pass no `/G`, and the default is 5; model `5 - 3 = 2`, shifts
  `-1, 13, -5, -1, -2, 16, 16, 0`) that is **`height * 8192 + 65536 if it reads memory + 65536 if it is a float
  store`**; the successor count (`>> 5`) and the bits shifted right by 1 or 2 add nothing. /G6 (model 3) would
  weigh them otherwise (`fold << 23`, `height << 10`, `successors << 10`, `reads << 15`), and `/G4` and `/G3` give
  models 1 and 0. The dynamic priority (+0x2C, `sub_1073B368`) would add `1 << shift[4]` to a node with a pairing
  partner ready; under /G5 shift[4] is -2 and the routine returns at once, so the dynamic priority is the static one.
- **Edges** carry a latency whatever their kind: a register anti or output dependence on the FP stack register
  (`fld` after an `fmul`, both writing r31) has latency 1 like a true one, `sub esp, N` -> `push` latency 2 (the
  producer's latency plus one for an address register). Two nodes may have **two edges** (a soft true edge beside a
  hard anti edge: `lea eax, [ecx+edx]` -> `mov ecx, [eax+0xc]`), so a replay keys edges by more than the pair.
- **The ready list** (`sub_1073B147`, `sub_1073B107`; bw1/c2scope's `SchAddToReadyList`) is kept sorted by dynamic
  priority, largest first, and **among equal priorities by sequence number, smallest first**: a tie goes to the
  instruction that came first in the input. A node joins it when its predecessors left (+0x20) equal its soft
  predecessors left (+0x24): only soft edges remain. Its earliest cycle (+0x30) is the largest
  `predecessor's issue cycle + edge latency + the busy count of the unit the predecessor issued on (when positive)`.
- **Picks** (`sub_1073AF90` per region, `SchSchedGraph`; `sub_1073B176` per cycle, `SchSelectInstrs`): cycle by
  cycle, up to the model's issue width (`0x10799250`: 2 under /G5). For each slot the ready list is walked from its
  head and the first node is taken that
  - gets a unit from `0x1073B3E0` (`SchmdGetFuncUnit`): its class is the opcode table's pairing word's low byte (0
    for an integer instruction, 2 for an x87 one; four units, limit 1 each). In the U slot the unit and the next one
    must be free (busy below the limit); in the V slot the node must pair with the U slot's (`sub_1073B597`,
    `SchmdPairable`: pairing words 0 both slots, 0x100 U only, 0x200 V only, 0x300 neither, and an x87 U instruction
    pairs only with `fxch`, word 0x102 against op 0x5F) and takes the next unit, busy or not. A tuple that emits
    nothing (op 0x162 and the others at or above 0x144) has word 0x300: it issues alone;
  - is not an `fmul` (op 0x46) within a cycle of the previous `fmul` (`sub_1073B695` sets `0x107AC2D8` = 2, each
    cycle takes one off): one `fmul` every other cycle;
  - is not held back by `sub_1073B4A8` (`SchmdCauseAGI`): a node with soft predecessors left waits while one of
    them (edge bits above 0xF) is on the ready list and due by the next cycle;
  - is not held back by `sub_1073B500` (`SchmdBadForFPSch`, only under `0x107AC0B4`, set by our /O2): while the last
    tuple emitted in an earlier cycle is an `fxch` (or an op 0x162 right after one), an integer instruction waits when
    an x87 instruction on the ready list is due by the next cycle and the FPU's unit is at most one cycle busy
    (NiParticleSystemController's `lea` held two cycles behind an `fxch`);
  - and whose earliest cycle is at most `cycle + the unit's busy count` (when positive).
  A node passed over keeps its place; a cycle with nothing eligible issues nothing. An issue adds the opcode's cost
  to its unit's busy count after the cycle's picks; every cycle takes one off each. A node picked with soft
  predecessors left breaks those edges (`sub_10751EA0`, `SchmdBreakDep`: the displacement is rewritten), and each
  predecessor left then keeps the region's final branch behind it (measured, not read: TGMatrix3::QLAlgorithm's loop
  issues its `jcc` only after the `fstp` its pointer's `add` moved past). `tools/schedwant.py` replays all of this
  from the traced graph; it gives the real scheduler's picks, node and cycle, on 941 of 941 regions of 38 functions.
- **What the source controls.** Three inputs, all upstream of the scheduler: the input order (statement order and
  the code generator's order within a statement), which decides every tie; the heights, which follow the dependence
  chains, including the anti-dependences the register choices create (a register reused by a later instruction makes
  its last reader a predecessor of that write); and the region cut (every tuple counts toward the 81, so a tuple that
  emits nothing can move a cut). Nothing keys on symbol ids or declarations: the probe `ctxscan` finding "invariant"
  on the schedule-only cards agrees.
- **Memory dependences** (read; `c2trace --sched` prints the lists, each operand's class and every answer). The
  graph builder `sub_107396F6` walks each instruction's source operands, then its destinations. A register, and a
  local, temporary or parameter (variable kinds 3, 4, 5) that is not address-taken (the variable's flag `+5 & 2`),
  gets register dependences only (`sub_10739F84` use, `sub_10739FF1` def): such a variable is never ordered against
  memory. Every other operand (an address-taken variable, a global, an indirect access `[reg+disp]`, a call's memory
  effect) joins the region's read list (`0x1079F170`) or write list (`0x1079F144`), newest first (`sub_1073A531`).
  A memory read is compared with every earlier write (`sub_10739C80` -> `sub_1073A471`, edge kind 0x20); a memory
  write with every earlier write (`sub_1073A471`, 0x80) and every earlier read (`sub_1073C09D`, 0x40). An edge
  (`sub_1073A21A`) is made when `sub_10702771` says the two may overlap; a variable read that hits the same variable
  (`sub_1071D500`) stops the scan, the older writes being covered by that one. An operand flagged volatile (`+0x10`
  bit 6) makes the instruction a barrier (`sub_1073A59A`: an edge from everything since the last barrier, lists
  flushed). The overlap test `sub_10702771(a, b)`:
  - two variables overlap only when they share storage (the variable record's `+8`) and their byte ranges
    (`+0x24` offset, `+0x20` size) intersect. Distinct variables are always independent: the frame-offset test
    behind flag `0x107ADFE0` is off in our builds;
  - a variable against an indirect access (`sub_10702E19`): dependent when the access's alias class is 1 (unknown),
    or when the variable's storage is address-taken and listed in the class's points-to list (`0x1079D6B0[class]`,
    entries +0 next, +4 a storage record or an aggregate whose parts hang at its +0x30); globals (storage kinds 7, 8)
    also against a class that lists the all-globals entry (`0x1079D684`);
  - two indirect accesses (`sub_107026F4`): dependent when their classes are equal or either is 1; a class at or above
    the count `0x1079D670` is a *part* of a refined class (12-byte records at `0x1079D6BC`: the class it refines,
    the part's index, a mask of the parts it overlaps), and two parts of the same class depend only when the second's
    bit is in the first's mask (flag `0x107ADFF0`, on); otherwise the two (base) classes depend when their points-to
    bit sets (`0x1079D678[class]`: +0 the words, +8 the bit count) intersect.
  Where the classes come from was measured, not read (the builder is in the global optimiser): **a call's memory
  effect, and a pointer the call returns, reach every address-taken local whose block encloses the call**, wherever
  in that block the local is declared (before or after the call); a local of an inner block or a sibling block
  isn't reached, and a parameter's or `this`'s class reaches no local. **A pointer that is the only one into its
  class gets a refined class**: one part per member range it accesses, so `this->a = v;` and a later load of
  `this->subs.warp` (directly, through a copy `S *p = this`, or through an inline getter whose `this` is substituted)
  are independent. A second pointer variable into the same class leaves it unrefined and every access through either
  aliases: another parameter of the same type (`void G( S *q )`: `this` and `q` share class 3), `Sub *s = &subs`, or
  an inline setter's `this` bound to a pointer variable (`timer->SetNext( NULL )`, whose `this` stays a variable of its
  own; bound to `&local` or `&member` it folds into the address and adds no pointer). Scratch A/B (`R` with an
  out-of-line constructor, `GetBounds( R *r ) { *r = bounds; }`): with `O *last = Last(); if ( last ) { R lb; ...
  last->GetBounds( &lb ); }` the copy's stores into `lb` and its loads through `last` are independent and the loads
  hoist; with `lb` in the block that holds the call (`if ( last == 0 ) return; R lb;`, `R lb; O *last = Last();`, or
  both in one inner block) every store/load pair of the copy is chained. TGConsole::KeepInView matches on the early
  return (retail keeps the copy's third store ahead of the fourth load); ShipClass::SetInvincible, TGTimerManager::Update
  (the setter's store kept ahead of the duration's load: MATCH-PENDING) show the refinement.
- **A member read before a branch lands in the block before it only when the source reads it there.** The
  scheduler never moves a load above a branch, and a member read in the second operand of `||` stays in the second
  block; retail's `mov al, [flags]; mov ecx, [parent]; test al, 8; je` (TGUIObject::Move and SetPosition,
  TGIcon::SetPosition) comes only from the parent read into a local before the test. `tools/branchload.py` finds such a read
  in a diff (MetaNebula::CreateExterior's exterior before its fabs ternary's sign test). The `mov al` / `test al` pair
  is fused into `test byte [mem], imm` after scheduling when nothing lands between them.
  The same holds for any instruction across a branch or a join (a store, a `setne`): regions end at both, so the
  instruction's side is the source's statement order, except where a region was cut at 81 tuples (docs/rulings.md,
  2026-11-24, widened).
  The rule doesn't decide a single-use local: the optimiser substitutes it at its use below the test, so a load of
  a global retail has above the test comes from the allocator keeping it in a register (TGObject::ResetNextID's
  nextID), and branchload's crossing there is a register wall.
- **A tuple that emits nothing takes an issue slot.** Under /G5 a no-code node (op 0x162, the float held in a
  register, and the other `opNNN` nodes `c2trace --sched` prints) is scheduled like an instruction: it is picked in
  the U slot of a cycle of its own, and an x87 instruction doesn't pair beside it, so a chain through one is a cycle
  longer. In TGIconGroup::GetIconScreenWidth `fld scale; op162; fmul` puts the fmul at cycle 2 instead of 1. Which
  source makes the op 0x162 node (scratch compiles, docs "Float copies" for the mechanism): a member at a non-zero
  offset of a global object read through an inline accessor (`g.GetScale()`; at offset 0 the inliner folds it to the
  variable), any accessor through a pointer (`m->GetScale()`), a single-use named local holding a float load
  (`float s = g.GetScale(); return s * x;`, or an accessor that names its local); the member read directly
  (`g.scale * x`) gives none. "Reading a global manager through its accessors instead of its members changes the load
  schedule" (docs/levers/locals.md) is this rule.
- **The deciding site, mechanically** (`tools/c2order.py <addr>`): the first divergence between ours and retail is
  classified (`reorder`, `reorder-regs`, `x87-swap`, `base-index`, `register`, `float-copy`, `frame`, `other`); for a
  reorder the tool maps each of our instructions to its scheduler node, rewrites the region's sequence numbers to
  retail's order and runs the real scheduler again (the probe: the scheduler reads the sequence number only to break
  ties). **Input order** means the probe gives retail's order, so retail's code generator emitted the nodes in
  another order (a statement order, an evaluation order inside a statement, a hoisted load placed elsewhere); it
  lists the ties that decide it with our source line (STMenu::GetDesiredSize and ReticleWindow's constructor are
  exact with the value retail loads first named in a local before the statement, MATCH-PENDING: a carrier local
  without evidence). **Not the input order** means the graph differs: a node that
  wasn't ready (the chain that held it, every no-code node on it marked) or had the lower priority (the heights to
  make up), and a pair of memory operations retail keeps in order with no dependence in ours is named as the memory
  rule above. `python tools/c2order.py triage <addr>... | --group G [--open]` prints the kind only, without the
  probe. c2order's probe gives *every* node of the region its position in retail's output as its sequence number, so
  it also reorders the ties among nodes retail didn't move, and can say "not the input order" for a tie:
  PlacementEditor::CreateSaveDialog's fadd against the AddChild `this` load is one (`schedwant --probe`, which keeps
  the other nodes' input order, gets retail's order from the real scheduler).
- **The inverse** (`tools/schedwant.py <addr>`): every region whose order differs from retail's, its first diverging
  pick from the real scheduler's log (what was ready, the two priorities or the earliest cycle), and the smallest
  change of the graph that makes the replay above give retail's order. The classes, by what has to differ:
  - **tie**: the sequence numbers alone (retail's code generator emitted the two in the other order); `--probe`
    checks it on the real scheduler. **tie-loads**: the tied nodes are the allocator's loads (head loads, reloads
    after a call), emitted by variable or piece id: they move with the declarations the unit sees (both such cases
    in the open set, WeaponSystem_GetTargetList and NiMultiTextureProperty::CreateClone, are in
    `config/declaration_sensitive.txt`);
  - **memory**: an edge the disambiguation made or didn't (`unalias`, `alias`): TriShapeOrientedParticles'
    constructor needs its vptr store ordered before the size stores (a store through a second pointer into the
    object), ObjectClass::GetRelativePositionInfo the argument's `fstp [esp]` before a tuple item's store;
  - **height**: a node with k more levels (ShieldClass::VirtualSlot29's property load: +2, the loop's charge chain
    being two edges longer than the property's);
  - **latency**: an edge a cycle or more shorter. The x87 cases of the open set are mostly here: an x87 instruction
    retail issues one cycle earlier with the same instructions around it (STButton::JustifyText's fsubp,
    TGIconGroup::GetIconScreenWidth's fdiv, DamageDisplay, TractorBeamShape::SetDirection, BackdropSphere,
    OptimizedFireScript::ShouldFirePhasers). Removing the op 0x162 node on the chain (`drop`) is tried as its own
    class (**nocode**) and doesn't give retail's order in any of them: in GetIconScreenWidth it issues the fmul a
    cycle earlier but the epilogue's pops still go ahead of the fdiv; retail's needs the fmul -> fdiv edge at 2;
  - **cut81** (a neighbouring region holds 81 tuples: PhaserGraphic::Start, EngRepairPane::Resize), **cut** (another
    region boundary), **registers** (the same instructions only with registers masked);
  - **input**: no single change (nor a pair of the non-height ones) does it: the code generator's order differs in a
    way that rebuilds the graph (a statement moved changes register dependences, not only ties), or several inputs
    differ (STMissionLog's constructor, TGTextButton::TileFrame, NiSphericalCollider::Apply).
  The class says which input differs; the source levers per class are docs/levers/walls.md, "A schedule-only
  function: schedwant's class".
- **Expression temporaries rotate.** In STStylizedWindow's constructor the first value loaded into a scratch register
  after a constant took eax and the next one ecx, whatever was free: swapping two assignments swaps their registers
  as well as their order (the rotating-pointer rule byte-tactics read in VC5, `0x107ADFF4`; observed, not re-read).
  A store order that needs one value's load first and its store last is spelled by moving both statements.
- **Validation.** LODModelPart's constructor: the zero register's `xor ebx, ebx` (height 5) tied with the first
  float store (height 5) and lost on input order; `loaded = false;` first, as the default constructor begins, gives
  the xor the lower sequence number and matches. STStylizedWindow's constructor: the maximum width's store tied with
  eight other stores (height 8) and went in input order; assigning the maximum size after the scroll speed matches.
  TGActionModule::RegisterClasses: two hoisted loads tie (priority 0x14000) and go in input order, the order the
  inlined NiTArray::Add's loop names the members (a shared header). TGTextButton::TileFrame,
  OptimizedFireScript::ShouldFirePhasers and PhysicsObjectClass::ReadNetState differ at an x87 store whose earliest
  cycle (fld/fadd + 2 to 4) or float-store bonus decides the pick; no spelling found *(open)*.
- **Reloads after a call follow the members' variable numbers.** After the inlined NiTArray::SetSize frees the old
  block, the enregistered size and maximum of a global array are reloaded in an order the front end's numbering of
  the two members sets: on a scratch copy, `holder::tables.Add( x )` reloads the size first (retail's order in
  TGActionModule::RegisterClasses and four other module registrations), while the same Add through an inline
  accessor returning `&tables` (pointer or reference) reloads the maximum first. The order of the statements inside
  the inlines doesn't move it.
- **Loads at a block's head go in ascending variable id** (read). The global allocator inserts the loads of the
  values a block holds in registers on entry, each before a fixed position, so they reach the scheduler in insertion
  order, and they tie (no predecessor in the region, priority 0x14000): the input order decides. `sub_10724689`
  (block, mode), for each edge into the block: the set of candidates in registers at the block's entry
  (`block +0x40`) less those in registers at the predecessor's exit (`+0x44`), iterated in ascending bit order
  (`sub_1070260E`), one load each (`sub_107249B8`: a copy tuple, op 0x163, before the position); in mode 1 the bit is
  the candidate's id (`sub_107258DA`), in mode 0 a variable's index (`0x1079D85C`). `sub_1072E603` does the same at a
  loop's entry (mode 0). The allocator numbers the candidates of a function in its variables' order, so the key is the
  variable id the scheduler trace prints (`mov edx, [temp#23]`: 23), and those ids follow each variable's **first
  reference in the front end's IL**, not its declaration: on scratch loops, moving a declaration leaves the ids alone,
  moving a statement renumbers them (`toY = ...` before `fromX = ...` gives toY the lower id); within a statement the
  front end's evaluation order counts (`a = x < y ? x : y` numbered `y`, `a`, `x`; `a = x > y ? x : y` `a`, `x`, `y`). A load hoisted out of a loop by
  the global optimiser (`sub_1074775C`) is a separate tuple inserted earlier, ahead of the head loads.
  `c2order` names the ids a head-load tie needs. DamageVoxelGrid::Overlaps: after the x loop ours reloads toY (#16),
  z (#22), y (#23) in that order, retail y, toY, z: retail's y was first referenced before toY and z after it, which
  no loop or declaration order of this body gives *(open)*. MetaSurfacePolygonizer::ProcessMesh: ours hoists the
  loads of params #9 and #10 and head-loads #5 after them; retail's order (#9, #5, #10) is one hoisted load and two
  head loads in ascending id, i.e. retail kept #10 a register candidate across the loop *(open)*.
- **Two null tests on one position merge only when the second tests the caller's own variable:** FocusManager's
  list walks load the next item and the element under one test when `GetNextPos( item )` comes first and
  `item != NULL ? Get( item ) : 0` second (the inline's test is on its parameter copy); written the other way round
  the tests split, so the element-first order retail shows needs another spelling *(open)*.
- **`/G6` (the GameSpy units)** weighs `(height + successors) << 10`, `reads << 15` and the fold bit `<< 23`, as the
  shift table says; bw1-decomp (built with `/G6`, `docs/msvc6_scheduler.md` there, CC0) logged the same formula on
  every region of a function, saw the fold bit only on the compare before a branch, and an issue model of one
  integer instruction a cycle with at most one x87 instruction beside it (pipe classes 0 and 2). A tuple that emits
  nothing still takes an integer slot there, so the float-parenthesis tuple (op 0x59, "Cost" above; their log shows
  a no-op node, op 0x162) can delay an `fstp` behind pushes: they matched a function by its redundant parentheses. Under our
  default `/G5` the pairing rules differ; read `c2trace --sched` before assuming either.
- **Not the scheduler.** A difference in the order of an address's base and index registers (`[ecx+eax-8]` against
  `[eax+ecx-8]`) is in the instruction before scheduling: it is the commutative sort's order on the address sum
  ("Base and index of a two-register address"), read with `c2trace --addr`.

## What a unit's object holds, and in which order

How the front end and C2 order a unit's sections. Read by bw1-decomp (`docs/msvc6_comdat.md`, `msvc6_data_order.md`
and `msvc6_pch.md` there, CC0) and re-run here on scratch files with our flags (`/O2 /GX`, no `/GR`); where ours
differ it says so. `tools/comdat.py order <unit>` compares a unit's order with retail's.

- **Every function is its own COMDAT under `/O2`** (`/Gy`): an out-of-line function NODUPLICATES, an inline function,
  implicit member, `??_G` or template instance ANY. A vftable is a COMDAT too (LARGEST with `/GR`, ANY without; ours
  have no `/GR`, so no RTTI and `??_7` at offset 0).
- **Out-of-line functions come in definition order; the inline functions one needs come right after it**, before the
  next. Template instances come at the end of the unit, after every other function, in first-call order (instances
  reached only from another instance's body after those). A `static` function is held back and emitted right after
  its first caller (scratch: `A, B, C, Helper, D` for a static `Helper` defined between A and B and first called by C).
- **Held-back statics: the rule, and what retail's order says about linkage** (2026-11-20). The front end defers
  every function with internal linkage (`static`, C and C++ alike) and, before each function with external linkage
  and at the end of the file, emits the deferred ones that are by then referenced, starting from the referenced
  roots and following their references (so not in definition order); one never referenced is not emitted. Scratch:
  a static whose address only a data initialiser takes after its definition (`fp gp = Helper;`, a static table)
  comes out at its definition; one referenced before its definition through a prototype (TGAssert's
  `assertHandler = DefaultAssertHandler`) still waits for the next external function; an extern function is never
  held. The same in every compiler and flag tried: SP5, SP4 (c1xx 8867, c2 8799), RTM, the Processor Pack back end,
  `/O1 /O2 /Ox /Od /Ob0 /Ob1 /Zi /Z7 /Gf /GR /YX`, and `c1` for C. **So a function retail places at its definition,
  before its first caller, had external linkage in the original** (a global or a class's static member; an
  anonymous namespace also places it there): no build setting gives that order to a `static`. A/B in the units
  where retail does it, `static` removed from the definitions and prototypes (experiment only, reverted): bytes
  unchanged in every unit, sections in retail's order before → after: TGAssert 6→8 of 8 (all five statics),
  CharacterClass 135→138 (MarkSkinControllers, FindSkinController, AttachLights), CollisionTestDisplay 9→10
  (TestTriangle, IsTriangleLarge), LensFlare 23→24 (CreateFan), LODModel 75→76 (BuildTexturePath), OBBNode 37→38
  (CompareSortKeys), SetClass 112→114 (GetDetailTexturePath, CompareDepthEdges), CameraMode 215→216
  (NebulaClearDistance), NiOBBLeaf 9→12 (all four), NiRendererDialog 6→10 (all five). Lineage confirms it for
  NiOBBLeaf: Gamebryo 1.1.2's `NICOLLISION11VC60.LIB` exports them as protected static members,
  `?ComputeBarycenter@NiOBBLeaf@@KAXABVNiPoint3@@000QAM@Z`, `TentativeCollision`, `TestEdgeTri` and two
  `FindIntersection` overloads (our ComputeBarycenter, FindSegmentContact, FindEdgeContact, FindTriangleContact by
  their parameter lists). Retail statics placed after their first caller (CollisionTestDisplay's TestPoint,
  NiClusterSorter's CompareDepth, NiSGIReader's GetByteChannel, NiDDImage's NextMipmapLevel) fit either linkage.
  Which class owns each of the game ones is *(open)*: an identity question for the class's lane, not an order fix.
- **A vftable group** (the vftable, then its inline virtuals, then `??_G`) follows the constructor or destructor whose
  vptr store survives optimisation. Its inline virtuals follow the source order of their bodies, not the slot order:
  inherited, non-overridden bodies first (the base is earlier in the source), then the class's own in declaration
  order, `??_G` last; then the base's group. Scratch (`D : A`, D declares `N1, A3, N2, A1`): `MakeD`, `A::A2`,
  `D::N1, A3, N2, A1`, `??_GD`, `A::A1, A3`, `??_GA`, then the next function. **Under `/GX` the implicit destructor
  of `D` (a compiler-generated `??1D` storing A's vptr) is called by `??_GD` and emitted right after it**; without
  `/GX` it is expanded into `??_GD`, as bw1-decomp's (`/GR`, no `/GX`) build shows.
- **`??_E`**: a vftable's slot 0 refers to a weak `??_E` that defaults to `??_G`; only a unit with `new X[n]` defines a
  strong `??_E` (with the vector constructor and destructor iterators) and no `??_G` (bw1-decomp; not re-run).
- **`.bss` without a precompiled header is in a hash order of the names**, the same whatever the definition order
  (scratch: `Alpha, Beta, Gamma, Delta, Cls::Mem, Decl` in two definition orders both gave `Mem, Gamma, Beta, Decl,
  Alpha, Delta`). With `/Yu` the order is the reverse of each symbol's first mention in the unit (bw1-decomp). Our
  `.bss` is placed at retail's address datum by datum, so this decides nothing we gate, but a real link would lay it
  out in the object's order. `tools/linkready.py` compares the two over every `.bss` datum an exact function
  reaches: the units with no PCH and the original names (Python, the CRT, the C++ runtime) are in retail's order in
  all 35 measured, so the hash order holds there; the game and NetImmerse units, built with `/YX` since 2026-11-18,
  are in another order in 552 of 591 (PyEmbed's statics are neither in hash, definition nor reverse order; its bools
  are packed together). Whether the original game build's order follows its names' hash, a PCH's first mentions or
  something else is *(open)*: renamed placeholders and missing statics both move it.
- **With a PCH** (bw1-decomp): the PCH's inline bodies are emitted when the unit's own IL stream passes their offset
  in the PCH's stream, so they come after the unit's own bodies in a small unit and in the middle of a large one;
  `_$E` numbers continue from the PCH's. The game and NetImmerse units build with `/YX` (the user's ruling,
  2026-11-18). A whole-tree A/B of their code order against retail's (`tools/linkready.py` over two builds, 2026-11-19):
  509 of 607 units are in the same order either way; NetImmerse is closer to retail with `/YX` in 29 units and
  without it in 1; the game is closer with `/YX` in 27 and without it in 41 (TGActionModule: 37 of 76 sections in
  retail's order with `/YX`, 68 without, its inline copies following their first callers as retail has them). Matches
  moved in 11 units (21,853 with `/YX`, 21,844 without). So the PCH mode explains a minority of the order differences;
  most are the source's definition order. Which game units the original built with a PCH, and where its boundary
  was, is *(open)*.
- **What places a PCH's inline copies** (2026-11-20, scratch with three headers and address-taken inlines; real units
  through a probe build). Three modes differ in a small scratch: no PCH, each copy right after its first caller; the
  compile that *creates* the `.pch` (what our build does, a fresh `.pch` per unit), every PCH copy at the end of the
  unit in header order; a compile that *uses* an existing `.pch`, the copies spread through the unit by the IL
  stream's offset. In real units creating and using give the same object (TGActionModule compiled twice against its
  own `.pch`: identical section order; a whole-tree build that way: identical matches and order), so a shared
  project `.pch` would change nothing by reuse. Nor does a `.pch` seeded by another unit: `/YX` recreates it when the
  unit's leading includes differ (TGActionModule after a seed of `<iostream>` + TGAction.h: `.pch` rewritten, 38 of 76
  as before). With `/YX`, then, a unit's PCH copies follow their first callers only for the headers after the
  boundary, and the boundary is the end of the leading include block unless the source ends it earlier (`#pragma
  hdrstop`, or code before an include). TGActionModule's sweep of `#pragma hdrstop` positions: 69 of 76 in retail's
  order with the boundary before TGAnimAction.h, falling to 63, 57, 49, 43 and 38 as each later header enters the
  PCH; matches unchanged. SP4 (c1xx 8867, c2 8799) gives the same order and bytes as SP5 in TGActionModule,
  UtopiaModule, TGAssert and OBBNode.
- **A/B over the tree** (sections with a retail address in retail's order, `comdat.py order`'s rising run summed
  over the units; matches without the `_$E` stubs, whose numbers move with the includes):

  | game units built | game in order (of 15,506) | units better / worse than `/YX` | matches vs `/YX` |
  |---|---|---|---|
  | `/YX` (today) | 14,448 | | |
  | no PCH (= `#pragma hdrstop` before the first include) | 14,792 | 42 / 28 (+395 / −51 sections) | +3 −5 |
  | PCH of NiMain.h only, then `#pragma hdrstop` | 14,795 | 43 / 28 (+397 / −50) | +4 −6 |

  NetImmerse: 3,028 of 3,128 with `/YX`, 2,991 without (27 units better with it, 1 without); its matches lose 8
  without it. The game's gain is mostly three registration units (UtopiaModule +188, InterfaceModule +42,
  TGActionModule +31); the units better with `/YX` gain 1 to 6 each (TGSoundModule, PlacementEditor). The matches that
  move are declaration-count flips, not order: without the PCH the game loses MetaVolumePolygonizer::CreateUnknown138,
  PhaserProperty's Unknown686C80 and Unknown687A60, PositionOrientationProperty::UpdateAxisLines,
  ViewScreenNode::SetOffTexture (and BinaryVoxelizer's ~BinaryVoxelizer::BoundaryData with NiMain.h alone) and gains
  ServerListCallBack, DisableGlossMaps, GetArcPosition (and _wrap_ObjectGroup_ForceToGroup with NiMain.h);
  PhaserProperty's sweep holds its two only with TGPointerMap.h, and then NiMain.h, inside the PCH, whatever the
  order. So no one setting reproduces retail's copy placement: it is a per-unit boundary, the original's include
  block, which our reconstructed include order doesn't carry. *(open)*: whether a unit's boundary can be placed from
  its retail order (the last header whose copies sit at the end) with a real `#pragma hdrstop` or include order as
  the evidence, and whether that is admissible source.
  **Per-unit `/YX` (`auto_pch_units`, src/game).** A unit is added only when its matches improve with `/YX` (none lost
  anywhere) and its sections in retail's order increase (functions plus `_$E` stubs, `comdat.py order`). Whole-game
  sweep of every `src/game` unit, built with and without `/YX`; the units whose matches moved:

  | unit | matches without -> with | in retail's order (functions + stubs) without -> with | verdict |
  |---|---|---|---|
  | game/DamagePolygonizer (CreateUnknown138 0x4C2940) | +1 (51 -> 52 in the unit's own count) | 97 -> 98 | added |
  | game/PhaserProperty (Unknown686C80, Unknown687A60, Unknown687730) | +3 | 126 -> 126 | not added: order unchanged |
  | game/PositionOrientationProperty (UpdateAxisLines) | +1 | 115 -> 115 | not added: order unchanged |
  | game/ViewScreenNode (SetOffTexture 0x676B20) | +1 | 116 -> 116 | not added: order unchanged |
  | game/GameSpyServerList (ServerListCallBack 0x69CF30) | -1 | 116 -> 116 | not added: match lost |
  | game/PhaserBank (GetArcPosition 0x571AB0) | -1 | 155 -> 155 | not added: match lost |
  | game/NetFile (0x6A4560) | -1 | 170 -> 167 (functions 60 -> 53, stubs 110 -> 114) | not added: match and function order lost |
  | game/ModelHelpers (DisableGlossMaps 0x45CD20) | 0 | 121 -> 121 | not added: no gain (the full-tree sweep's flip is absent in this tree) |

  No other game unit's matches change. Most units' order moves by a few sections either way (135 units with `/YX`
  better, 82 worse, by stubs mostly; UtopiaModule 500 -> 308 and STColors 180 -> 280 are the large ones), which
  alone doesn't qualify a unit.

- **What doesn't change the order**: bw1-decomp found RTTI order follows the front end's heap addresses (the checkout
  path's length moves it); we build without `/GR`, so there is no RTTI to order.

## The threading memo and the path's length (`sub_1073CDF8`)

A conditional branch's target can depend on heap addresses: the back end remembers the last branch it threaded by
the addresses of its tuples and never forgets them between functions. DisableGlossMaps (0x45CD20) shows it: its
loop's back edge (`cmp eax, esi; ja`) goes to the block behind the inlined `GetAt`'s bounds test (retail, +0x15A) or
to the bounds test's own `ja` (+0x154). The two functions are the same in every other byte. Read on our DLL (8966) and
traced with `tools/c2memo.py`; the lead for the pass names was c2scope's reading of a later back end's
`FgDoLateFlowOpts` (`docs/c2/il_fg.md` §7 there, MIT).

- **The pass.** `sub_10735042` (called by the per-function driver `sub_10757FC2` and by `sub_10760803`) runs
  `sub_10735067` until it reports no change, at most 17 times (c2scope's `FgDoLateFlowOpts` and `...Once`). `sub_10735067` walks the tuples; for a conditional branch (kind 0x11) it tries
  `sub_10723996`, `sub_10723D95`, `sub_1073CCB9`, `sub_1073CD28`, `sub_10723E43`, then `sub_1073CDF8` (c2scope's
  `FgFixJccToJcc`), then `sub_1073CF09` and `sub_1073D024`.
- **The threading.** `sub_1073CDF8` takes the first instruction at the branch's target label (`sub_1070399B`). If it is
  a conditional branch whose condition the bit table at `0x107A2E38` relates to this one's (indexed by the branch's
  condition at +0x0A, bit = the other's), it retargets at once (`sub_1070429B`). Otherwise it follows up to four
  conditional branches whose conditions table `0x107A2DF4` admits, each to its target label, and retargets the branch
  to the last label reached (`0x1073CE8B`). That chain retarget is refused when the pair (branch tuple, new label)
  equals the pair in `0x107AC728` (branch) and `0x107AC72C` (label), the pair it last retargeted (`0x1073CE83`). The
  pair is written only after a retarget (`0x1073CE98`). The two globals have no other reference in the DLL, so they
  are never cleared, between functions included. (What the two tables mean is not decoded. In DisableGlossMaps the
  back edge's `count > i` and the bounds test's `count > i` are the same condition.)
- **The coincidence.** Tuples live in pool pages: `sub_10701011(pool, size)` bumps a pointer in the pool's current
  4 KB page and takes a new page from the free list at `0x1079F4F8` (last freed, first reused) or from `malloc`.
  The previous function's pages go back on that list, so code of the same shape compiled right after can get its
  branch and label at the very addresses the previous function's last chain retarget had. Then its first chain
  retarget is refused at every repetition of the pass, and the branch keeps its target. In ModelHelpers,
  EnableGlossMaps' last chain retarget (a loop over `node->GetAt( i )`) leaves the pair, and DisableGlossMaps' back
  edge meets it: branch 0x025A027C, label 0x025A0150 in both functions (the other state), or DisableGlossMaps' pair
  on another page (0x025345E4/0x025344B8: retail's state). The state follows the refusal exactly: over 1,334
  compiles of the grow sweep below, the bytes are the other state when, and only when, the check refused, and
  writing DisableGlossMaps' own pair into the memo at its first check (`c2memo --force 0x45CD20`) at the slot's path,
  where it is exact, gives the other state's bytes exactly.
- **What carries the path.** Pool 0 lasts the whole unit and holds the unit's symbol names and file names, copied by
  `sub_10742499` (a strdup into a pool) from `0x1074244D`. Before the first function it holds 123 full header paths
  for ModelHelpers (the file names the front end's `#line` records give the IL, `gl`), 80 KB with the symbol names.
  Each character added to the `src/` root adds about 123 bytes there. Inferred, not traced page by page: that moves
  the points at which pool 0 takes its next page during the functions (it takes one in EnableGlossMaps and one in
  DisableGlossMaps), and with them the order in which the free list hands out pages. One input at a time, from a
  preprocessed copy of the unit:
  - the `#line` file names alone (the same text, the root in them rewritten): the other state at root lengths
    37-38 and 59-60, out of 24-75;
  - the existing header names lengthened by L characters in all, nothing else changed: the other state for L in
    972-1164, 3576-3876, 5488-5716, 10300-10744, 13012-13864 and 15328-15676 (sampled every 12), out of 0-16,000
    (203 of 1,334 compiles). The windows are irregular, 1,900 to 4,800 bytes apart, so there is no period;
  - none of these flips it at the slot's root: the environment's size (0-117 extra characters), the current
    directory, the `/Fo` path, the name the compiler is given for the main file (pool 7; the `#line` name inside is
    pool 0's), the command line's length;
  - unused `typedef`s and `extern`s (0-100 of them, at the top or directly above the definition) never move it, at
    either state, because they don't reach the back end's pools. Two or more defined globals, or one unused inline
    function, do (each adds a name to pool 0).

  From copies of the whole tree (headers, `/I` paths and source all moved), at root lengths 40-120: the other state
  at 44-47, 62-66, 80-83 and 101-103.
- **Why this function alone.** A coincidence needs two functions in a row whose chain retargets have the same
  shape: the branch and label the same distance apart, at the same offsets of their pages. `c2memo --all` finds 253
  functions with a chain retarget in the tree's 1,008 units. Only six are a first retarget with the previous one's
  distance (0x12C): in ModelHelpers, DisableGlowAlphaMaps, TouchTextureImages, EnableGlossMaps, DisableGlossMaps
  and UnshareTriShapeData, and DisableSpecularMaps in LODModel (after EnableSpecularMaps). These are the
  `Enable*`/`Disable*` tree walks. Forced to meet its own pair (`--force`), each of them changes its bytes, so each
  could flip. At the slot's path none meets it. Over the sweeps above only DisableGlossMaps ever did, and
  LODModel's copies at root lengths 40-120 never did. Same shape is necessary, not sufficient: the pages must
  coincide as well (not derived; see "Not read yet").
- **What retail's state implies.** Retail's bytes are the retarget done: in the original build, DisableGlossMaps'
  back edge did not meet EnableGlossMaps' pair. That is the common outcome (about 85% of the shifts measured), and it
  depends on the bytes of every name the back end kept before the function: the developers' header paths, the
  headers the unit saw, its symbol names. It implies no particular path, and no source spelling fixes it: the
  function's own text is the same in both states. The earlier reading of the ruling of 2026-11-19 (ctxscan: exact
  with 1-63 extra `extern`s, the other state with 0) is not reproduced on the current tree. The header change that
  flipped it then (NiDynamicEffectState.h's inline Get/SetCachedState, NiPropertyState.h's SwapProperties) adds inline
  functions, which do reach pool 0.

## Not read yet

- Where the alias classes and points-to lists come from (the global optimiser builds them before the scheduler reads
  them): the rules under "Memory dependences" for which pointers share a class, which get refined and which locals a
  class reaches are measured on scratch compiles.
- The front end's tuples for constructs not measured above (EH, `new`/`delete`, temporaries of class type, string
  literals): measure them with `c2trace --cost` on a scratch file.
- The rest of fppeeps.c (the 0x5C-0x5E path and `sub_10763C4E`), the EH candidate list's exact lifetime and EH
  temporaries (ehgen.c).
- Which page each pool takes in a given function, from the free list's history: why a coincidence of the threading
  memo ("The threading memo and the path's length") lands in the windows it does is measured, not derived.
