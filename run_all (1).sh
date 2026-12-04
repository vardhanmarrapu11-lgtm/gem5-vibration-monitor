#!/bin/bash
# All gem5 runs for the paper. Usage: bash run_all.sh   (put next to vib_monitor.c)
set -e
G=${G:-$HOME/gem5}
ISA=${ISA:-X86}
BIN=$G/build/$ISA/gem5.opt
SE=$G/configs/deprecated/example/se.py
N=20
[ -x "$BIN" ] || { echo "gem5 not found: $BIN"; exit 1; }
[ -f "$SE" ]  || { echo "se.py not found: $SE"; exit 1; }
gcc -O2 -static -std=gnu99 vib_monitor.c -o vib_monitor -lm
mkdir -p runs
{ echo "ISA=$ISA"; gcc --version | head -1
  git -C "$G" describe --tags --always 2>/dev/null || true; } > runs/versions.txt

run() {  # cpu l1 l2 mode
  d=runs/$1_$2_$3_$4
  if grep -q "End Simulation Statistics" "$d/stats.txt" 2>/dev/null &&
     grep -q "mode=$4" "$d/log.txt" 2>/dev/null; then echo "skip $d"; return; fi
  echo "run  $d"; mkdir -p "$d"
  "$BIN" --outdir="$d" "$SE" --cpu-type=${ISA}$1 \
    --cpu-clock=1GHz --sys-clock=1GHz --mem-type=DDR3_1600_8x8 \
    --caches --l2cache --l1d_size=$2 --l1i_size=$2 --l2_size=$3 \
    --cmd=./vib_monitor --options="$4 $N" > "$d/log.txt" 2>&1 \
    || { echo "FAILED, see $d/log.txt"; exit 1; }
  grep -q "mode=$4" "$d/log.txt" || { echo "no program output, see $d/log.txt"; exit 1; }
}

for mode in none td full; do
  # A. processor models (baseline caches)
  for cpu in AtomicSimpleCPU TimingSimpleCPU MinorCPU O3CPU; do
    run $cpu 32kB 128kB $mode
  done
  for cpu in TimingSimpleCPU MinorCPU O3CPU; do
    # B. L1 sweep
    for l1 in 4kB 8kB 16kB 64kB; do run $cpu $l1 128kB $mode; done
    # C. L2 sweep
    for l2 in 64kB 256kB; do run $cpu 32kB $l2 $mode; done
  done
done
echo "All runs finished. Now: python3 collect.py"
