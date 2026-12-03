# racers2-pc-decomp

A work-in-progress decompilation of **LEGO Racers 2** for Windows (`LEGO Racers 2.exe`, built with
MSVC 6.0 / DirectX 8): a C++ reimplementation whose goal is byte-identical output from the original
compiler, function by function.

**This repository contains no game code or data.** You need your own legally obtained copy of the game,
plus the original toolchain, to build or verify anything. Retail binaries, symbol maps, toolchains and SDKs
are deliberately excluded, as are the per-function "goldens" (disassembly of the original code) that the
matcher compares against.

## Layout

| Path | What |
|---|---|
| `src/`, `include/` | the reconstruction: one `src/` file per original object file; shared class layouts in `include/` |
| `tools/` | the match / audit pipeline (VC6 compile, instruction-level diff vs the original, byte-accuracy gate) |
| `docs/evidence/_db/dump/` | the project ledger (functions, match verdicts, PC/PS2 pairings) as JSONL |
| `.claude/agents/` | agent role definitions used by the workflow |

## Method in one paragraph

The PS2 release and its link map are used as the oracle for names, class layouts and source-file
boundaries; the PC executable is the target. Each function is rebuilt in C++, compiled with the original
MSVC 6.0 toolchain and diffed instruction-by-instruction against the retail binary. A function counts as
done only when it is byte-identical **and** written with real classes and members: no inline assembly, no
hard-coded addresses, no raw offset arithmetic.

## License

All rights reserved. See `LICENSE`. LEGO and LEGO Racers are trademarks of the LEGO Group; this project is
not affiliated with or endorsed by the LEGO Group or the game's developers.
