#!/usr/bin/env python3
"""Offline benchmark harness for Quirewise Imgproc.

Runs the optional imgproc_bench executable in fresh processes, records
process cold-start wall time, first-iteration time, p50/p95/max operation time,
throughput, required/peak temporary bytes and peak working set.  Results are
initial observations only; formal A3 thresholds are set separately.

Usage: python tools/bench_harness.py --bench <path-to-imgproc_bench> --out perf.json
"""

import argparse
import datetime
import json
import os
import platform
import statistics
import subprocess
import sys
import time

CASES = [
    "cold_u8_64",
    "box_u8_512",
    "median_u8_256",
    "gauss_u8_512",
    "affine_u8_512",
    "perspective_u8_256",
    "clahe_u8_256",
    "adaptive_u8_256",
    "composite_u8_512",
    "morph_u8_256",
]


def run_once(bench, case, iterations=None):
    cmd = [bench, case]
    if iterations is not None:
        cmd.append(str(iterations))
    start = time.perf_counter()
    proc = subprocess.run(cmd, capture_output=True, text=True, check=False)
    wall_ms = (time.perf_counter() - start) * 1000.0
    if proc.returncode != 0:
        raise RuntimeError(
            "bench failed for %s (exit %d): %s"
            % (case, proc.returncode, proc.stderr.strip())
        )
    lines = [line for line in proc.stdout.splitlines() if line.strip().startswith("{")]
    if not lines:
        raise RuntimeError("bench produced no JSON for %s: %s" % (case, proc.stderr))
    row = json.loads(lines[-1])
    row["process_wall_ms"] = round(wall_ms, 3)
    return row


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--bench", required=True)
    parser.add_argument("--out", required=True)
    parser.add_argument("--cold-runs", type=int, default=5)
    args = parser.parse_args()

    results = []
    cold = []
    for _ in range(max(1, args.cold_runs)):
        row = run_once(args.bench, "cold_u8_64", 1)
        cold.append(row)
    for row in cold:
        results.append(row)
    for case in CASES:
        if case == "cold_u8_64":
            continue
        results.append(run_once(args.bench, case))

    summary = {}
    if cold:
        summary["cold_start"] = {
            "case": "cold_u8_64",
            "runs": len(cold),
            "process_wall_ms_median": round(
                statistics.median(r["process_wall_ms"] for r in cold), 3
            ),
            "process_wall_ms_min": round(min(r["process_wall_ms"] for r in cold), 3),
            "process_wall_ms_max": round(max(r["process_wall_ms"] for r in cold), 3),
            "first_ns_median": int(statistics.median(r["first_ns"] for r in cold)),
        }
    by_case = {}
    for case in CASES:
        if case == "cold_u8_64":
            continue
        rows = [r for r in results if r["case"] == case]
        summary[case] = rows[0] if rows else None
        by_case[case] = rows[0] if rows else None
    output = {
        "generated_utc": datetime.datetime.now(datetime.timezone.utc).isoformat(),
        "environment": {
            "platform": platform.platform(),
            "python": sys.version.split()[0],
            "cpu_count": os.cpu_count(),
            "bench": os.path.abspath(args.bench),
        },
        "note": "Initial offline observation; no formal A3 threshold is asserted. "
                "process_wall_ms includes process creation/runtime startup and is "
                "the cold-start proxy. Times are wall-clock on the test machine.",
        "summary": summary,
        "raw": results,
    }
    with open(args.out, "w", encoding="utf-8", newline="\n") as handle:
        json.dump(output, handle, indent=2, ensure_ascii=False)
        handle.write("\n")
    print(json.dumps(summary, indent=2, ensure_ascii=False))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
