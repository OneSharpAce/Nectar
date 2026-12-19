"""Checks Nectar's easing curves against the game's HOTween.dll.

    python -I tools/verify-t4.py

1. tools/tweencapture (C#) samples HOTween's 31 easing curves (101 points,
   default and custom overshoot/period) into work/t4/hotween_ease.csv
2. tools/ease-dump (C++) evaluates Nectar's curves at the same points
3. Every value must agree within 1e-5 (both run in 32-bit floats)

Needs the .NET SDK and the host build. Outputs stay in work/ (git-ignored).
"""

import csv
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
WORK = ROOT / "work" / "t4"
DUMP = ROOT / "build" / "host" / "tools" / "ease-dump" / "ease-dump.exe"
NAMES = ["Linear"] + [f"{d}{c}" for c in ("Sine", "Quad", "Cubic", "Quart", "Quint", "Expo", "Circ", "Elastic", "Back", "Bounce")
                      for d in ("In", "Out", "InOut")]


def main():
    WORK.mkdir(parents=True, exist_ok=True)
    hot = WORK / "hotween_ease.csv"
    ours = WORK / "nectar_ease.csv"
    r = subprocess.run(["dotnet", "run", "-c", "Release", "--project", str(ROOT / "tools" / "tweencapture"), "--", str(hot)],
                       capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit(f"tweencapture failed:\n{r.stdout}{r.stderr}")
    if not DUMP.exists():
        sys.exit(f"build the host tools first ({DUMP} missing)")
    r = subprocess.run([str(DUMP), str(hot), str(ours)], capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit(f"ease-dump failed:\n{r.stdout}{r.stderr}")

    worst = {}
    with open(hot, newline="") as a, open(ours, newline="") as b:
        for ra, rb in zip(csv.DictReader(a), csv.DictReader(b)):
            e = int(ra["ease"])
            diff = abs(float(ra["value"]) - float(rb["value"]))
            if diff > worst.get(e, (0, None))[0]:
                worst[e] = (diff, (ra["time"], ra["overshoot"], ra["period"], ra["value"], rb["value"]))
            worst.setdefault(e, (0, None))
    bad = 0
    for e in sorted(worst):
        diff, where = worst[e]
        ok = diff <= 1e-5
        bad += not ok
        detail = "" if ok else f"  at t={where[0]} overshoot={where[1]} period={where[2]}: HOTween {where[3]} vs {where[4]}"
        print(f"  {NAMES[e]:14s} max diff {diff:.2e} {'ok' if ok else 'MISMATCH'}{detail}")
    print(f"\n{'PASS' if bad == 0 else 'FAIL'}: {len(worst)} curves, {bad} mismatched")
    return 0 if bad == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
