"""Measure fresh CLI subprocesses. Publish timings only, never process data."""
import argparse
import csv
import json
import random
import statistics
import subprocess
import sys
import time
from pathlib import Path

from verify import BINARY, listener

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--baseline", type=Path, help="compare another Portwho binary using --lsof")
args = parser.parse_args()
root = Path(__file__).resolve().parents[1]
rng = random.Random(42)
writer = csv.writer(sys.stdout, lineterminator="\n")
writer.writerow(["workload", "round", "program", "elapsed_ns"])
with listener(root) as (pid, port):
    for case in ("one", "all"):
        single = case == "one"
        commands = {
            "portwho": [BINARY, "--json"] + ([str(port)] if single else []),
            "lsof": ["lsof", "-w", "-nP", f"-iTCP:{port}" if single else "-iTCP",
                     "-sTCP:LISTEN", "-F0pcn"],
        }
        if sys.platform.startswith("linux"):
            commands["ss"] = ["ss", "-H", "-ltnp"] + (["sport", "=", str(port)] if single else [])
            commands["portwho-lsof"] = [BINARY, "--lsof", *commands["portwho"][1:]]
        if args.baseline:
            commands["baseline-lsof"] = [args.baseline.resolve(), "--lsof", *commands["portwho"][1:]]
        names = list(commands)
        samples = {name: [] for name in names}
        for iteration in range(22):
            rng.shuffle(names)
            for name in names:
                start = time.perf_counter_ns()
                data = subprocess.check_output(commands[name])
                ns = time.perf_counter_ns() - start
                if name in ("portwho", "portwho-lsof", "baseline-lsof"):
                    assert any(row["pid"] == pid and row["port"] == port
                               and row["project"] == str(root) for row in json.loads(data))
                elif name == "lsof":
                    owner = data.split(f"p{pid}\0".encode(), 1)[1].split(b"\np", 1)[0]
                    assert f"n127.0.0.1:{port}\0".encode() in owner
                else:
                    assert any(f"127.0.0.1:{port} ".encode() in line and f"pid={pid},".encode() in line
                               for line in data.splitlines())
                if iteration:
                    samples[name].append(ns)
                    writer.writerow([case, iteration, name, ns])
        for name, values in samples.items():
            print(f"{case} {name} {statistics.median(values) / 1e6:.3f} ms", file=sys.stderr)
