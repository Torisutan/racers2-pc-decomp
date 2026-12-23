"""Ours, not STBC-DECOMP's: gives its tracers our SP5 toolchain and our include order."""
import os
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import match_function_2 as _m  # noqa: E402

COMPILERS = {None: Path(_m.SP5_BIN)}


def env():
    e = dict(os.environ)
    msdev = os.path.join(_m.SP5, "Common", "MSDev98", "Bin")   # MSPDB60.DLL
    e["PATH"] = os.pathsep.join([_m.SP5_BIN, msdev, e.get("PATH", "")])
    e["INCLUDE"] = _m._include_path([])
    return e
