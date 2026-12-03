"""tools/gate_driver_2026-10-18.py -- launch the global byte-gate run, record its returncode.

The returncode comes from subprocess.run(...).returncode (a piped $LASTEXITCODE under PowerShell 5 is
meaningless). The child's stdout+stderr go straight to the log file handle, so nothing sits in a pipe
nobody drains, and the log can be tailed with Get-Content -Tail while the run is in flight.
Run under the build lock. Writes only the four audit-all-2026-10-18-postfixups.* evidence artifacts.
"""
import json
import os
import subprocess
import sys
import time

ROOT = r"C:/Games/decompLR2.rep"
AUD = os.path.join(ROOT, "docs", "evidence", "_audit")
LOG = os.path.join(AUD, "audit-all-2026-10-18-postfixups.log")
JSONP = os.path.join(AUD, "audit-all-2026-10-18-postfixups.json")
RC = os.path.join(AUD, "audit-all-2026-10-18-postfixups.rc")
OBS = os.path.join(AUD, "audit-all-2026-10-18-postfixups.fixup-outside.json")
META = os.path.join(AUD, "audit-all-2026-10-18-postfixups.meta.json")

cmd = [sys.executable, os.path.join(ROOT, "tools", "gate_run_2026-10-18.py"), OBS, "--",
       "--all", "--inc", os.path.join(ROOT, "include"), "--fixup-json", JSONP]
t0 = time.time()
with open(LOG, "w", encoding="utf-8") as fh:
    p = subprocess.run(cmd, cwd=ROOT, stdout=fh, stderr=subprocess.STDOUT)
t1 = time.time()
with open(RC, "w", encoding="utf-8") as fh:
    fh.write("%d\n" % p.returncode)
meta = {"argv": cmd, "start": time.strftime("%Y-%m-%d %H:%M:%S", time.localtime(t0)),
        "end": time.strftime("%Y-%m-%d %H:%M:%S", time.localtime(t1)),
        "elapsed_s": round(t1 - t0, 1), "returncode": p.returncode,
        "log_bytes": os.path.getsize(LOG), "fixup_json_bytes": os.path.getsize(JSONP),
        "observer_json_bytes": os.path.getsize(OBS) if os.path.exists(OBS) else None}
json.dump(meta, open(META, "w", encoding="utf-8"), indent=1)
print("GATE RUN DONE  rc=%d  elapsed=%.1fs  log=%dB" % (p.returncode, t1 - t0, meta["log_bytes"]))
raise SystemExit(p.returncode)