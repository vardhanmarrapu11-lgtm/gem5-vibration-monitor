#!/usr/bin/env python3
"""Read runs/*/stats.txt and write results.csv and per_window.csv."""
import csv, glob, os

N = 20
KEYS = {
    "sim_seconds": "simSeconds", "sim_ticks": "simTicks",
    "instructions": "simInsts", "cycles": "system.cpu.numCycles",
    "cpi": "system.cpu.cpi", "ipc": "system.cpu.ipc",
    "l1d_miss_rate": "system.cpu.dcache.overallMissRate::total",
    "l1i_miss_rate": "system.cpu.icache.overallMissRate::total",
    "l2_miss_rate": "system.l2.overallMissRate::total",
    "mem_bytes_read": "system.mem_ctrls.bytesReadSys",
    "mem_bytes_written": "system.mem_ctrls.bytesWrittenSys",
}

rows = []
for path in sorted(glob.glob("runs/*/stats.txt")):
    stats = {}
    with open(path) as f:
        for line in f:
            if "End Simulation Statistics" in line:
                break                       # first dump only
            p = line.split()
            if len(p) >= 2:
                stats[p[0]] = p[1]
    if not stats:
        print("WARNING: empty", path); continue
    cpu, l1, l2, mode = os.path.basename(os.path.dirname(path)).split("_")
    row = dict(cpu=cpu, l1=l1, l2=l2, mode=mode)
    for name, key in KEYS.items():
        row[name] = stats.get(key, "")
        if row[name] == "":
            print(f"WARNING: {key} missing in {path}")
    try:
        total = float(row["mem_bytes_read"]) + float(row["mem_bytes_written"])
        row["mem_bandwidth_MBps"] = round(total / float(row["sim_seconds"]) / 1e6, 3)
    except (ValueError, ZeroDivisionError):
        row["mem_bandwidth_MBps"] = ""
    rows.append(row)

if not rows:
    raise SystemExit("No results found under runs/")

def save(name, data):
    with open(name, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(data[0])); w.writeheader(); w.writerows(data)
    print(f"{name}: {len(data)} rows")

save("results.csv", rows)
base = {(r["cpu"], r["l1"], r["l2"]): r for r in rows if r["mode"] == "none"}
per = []
for r in rows:
    k = (r["cpu"], r["l1"], r["l2"])
    if r["mode"] == "none" or k not in base:
        continue
    ms = (float(r["sim_seconds"]) - float(base[k]["sim_seconds"])) * 1000 / N
    ins = (int(r["instructions"]) - int(base[k]["instructions"])) / N
    per.append(dict(cpu=k[0], l1=k[1], l2=k[2], mode=r["mode"],
                    ms_per_window=round(ms, 6), instructions_per_window=round(ins),
                    meets_100ms="yes" if ms < 100 else "no"))
if per:
    save("per_window.csv", per)
