#!/usr/bin/env python3
"""ProXPL-only micro-benchmark runner.

Times benchmarks/micro/bench_*.prox with the built `prox`
executable (median of --runs runs) and prints a table. Unlike
run_benchmarks.py (cross-language comparison), this needs only
Python 3 and a ProXPL binary, so it can run anywhere the language
builds -- useful for quick regression checks between commits.

Usage:
    python3 benchmarks/run_prox_benchmarks.py [--executable ./prox]
            [--runs 3] [--filter SUBSTR] [--all]
"""
import argparse
import glob
import os
import statistics
import subprocess
import sys
import time

HEADER = "{:<28} {:<12} {:<6} {:<10} {}"
ROW = "{:<28} {:<12} {:<6} {:<10} {}"


def time_one(exe, path, timeout=120):
    start = time.perf_counter()
    proc = subprocess.run(
        [exe, "run", path],
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        timeout=timeout,
    )
    elapsed = time.perf_counter() - start
    return proc, elapsed


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", default="./prox",
                        help="path to the prox binary (default ./prox)")
    parser.add_argument("--runs", type=int, default=3,
                        help="timed repetitions per benchmark (default 3)")
    parser.add_argument("--filter", default="",
                        help="substring filter on benchmark file names")
    parser.add_argument("--all", action="store_true",
                        help="include every micro/*.prox, not just bench_*")
    args = parser.parse_args()

    exe = os.path.abspath(args.executable)
    if not os.path.isfile(exe):
        print(f"error: executable not found: {exe}", file=sys.stderr)
        return 2

    pattern = os.path.join(here, "micro", "*.prox" if args.all else "bench_*.prox")
    files = sorted(glob.glob(pattern))
    if args.filter:
        files = [f for f in files if args.filter in os.path.basename(f)]
    if not files:
        print("error: no benchmarks matched", file=sys.stderr)
        return 2

    print(HEADER.format("benchmark", "median (s)", "runs", "rc", "last output line"))
    print("-" * 90)
    failures = 0
    for path in files:
        name = os.path.basename(path)
        times = []
        last_line = ""
        rc = -1
        for _ in range(max(1, args.runs)):
            try:
                proc, elapsed = time_one(exe, path)
            except subprocess.TimeoutExpired:
                print(ROW.format(name, "TIMEOUT", args.runs, "-", ""))
                failures += 1
                break
            rc = proc.returncode
            if rc != 0:
                err = proc.stderr.decode("utf-8", "replace").strip().splitlines()
                print(ROW.format(name, "-", args.runs, rc, err[-1] if err else ""))
                failures += 1
                break
            times.append(elapsed)
            out = proc.stdout.decode("utf-8", "replace").strip().splitlines()
            last_line = out[-1] if out else ""
        else:
            print(ROW.format(name, f"{statistics.median(times):.3f}",
                             args.runs, rc, last_line))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
