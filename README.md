[README.md](https://github.com/user-attachments/files/35901550/README.md)
# gem5-based motor and bearing vibration monitor

Code and results for the paper **"A gem5-Based Framework for Motor and Bearing Vibration Monitoring in Predictive Maintenance"** (Marrapu Vishnu Vardhan and Srikanth Annamareddy, Koneru Lakshmaiah Education Foundation).

The program generates synthetic motor vibration windows, extracts time-domain, spectral and envelope features, scores them against calibrated limits and runs a monitor state machine (Off, Startup, Normal, Warning, Latched). It is evaluated natively for detection performance and run in the gem5 simulator to measure its computing cost.

**All signals are synthetic. The results have not been validated on measured machine data.**

## Files

| File | Purpose |
| --- | --- |
| `vib_monitor.c` | Main program: signal model, features, fault score, state machine, detection evaluation and the gem5 workload |
| `vib_analysis.c` | Copy of the program with the latency and sensitivity experiments (noise, fault amplitude, speed, limit scaling) |
| `run_all.sh` | Runs all 66 gem5 simulations |
| `collect.py` | Reads `runs/*/stats.txt` and writes `results.csv` and `per_window.csv` |
| `results.csv` | One row per gem5 run: simulated time, instructions, cycles, CPI, IPC, cache miss rates, memory traffic |
| `per_window.csv` | Processing time per window, `(T_mode - T_none) / 20`, for each configuration |
| `eval_host.txt` | Output of `./vib_monitor eval` (detection tables and state trace) |
| `analysis_out.txt` | Output of the latency and sensitivity program |

## Requirements

- GCC (the program is compiled statically for gem5 syscall-emulation mode) and `libm`
- Python 3 (for `collect.py`, standard library only)
- gem5 25.1.0.1 built for X86 (`scons build/X86/gem5.opt`). Only needed to repeat the gem5 runs.

## Run the detection evaluation (native)

```
gcc -O2 -std=gnu99 vib_monitor.c -o vib_monitor -lm
./vib_monitor eval > eval_host.txt
```

Usage of the program:

```
./vib_monitor eval                  detection performance
./vib_monitor none|td|full [N]      gem5 workload on N windows (default 20)
```

- `none`: initialisation and signal generation only
- `td`: adds the time-domain features
- `full`: adds the FFT, kurtosis and envelope analysis and the decision

## Run the latency and sensitivity analysis (native)

```
gcc -O2 -std=gnu99 vib_analysis.c -o vib_analysis -lm
./vib_analysis > analysis_out.txt
```

## Repeat the gem5 runs

Put `vib_monitor.c`, `run_all.sh` and `collect.py` in one folder, then:

```
bash run_all.sh
python3 collect.py
```

`run_all.sh` assumes gem5 is in `$HOME/gem5`. Override this with `G=/path/to/gem5 bash run_all.sh`. The ISA defaults to X86 (`ISA=X86`).

The script compiles the program and starts 66 runs, 20 windows each:

- four processor models (AtomicSimpleCPU, TimingSimpleCPU, MinorCPU, O3CPU) at a 32 kB L1 and a 128 kB L2
- an L1 size sweep (4, 8, 16, 64 kB) for the three timing models
- an L2 size sweep (64, 256 kB) for the three timing models
- three modes (`none`, `td`, `full`) for each configuration

Common settings in all runs: 1 GHz CPU and system clock, DDR3_1600_8x8 memory, 2-way L1 caches, 8-way L2 cache, 64-byte cache lines, syscall-emulation mode with `configs/deprecated/example/se.py`.

Each run writes `runs/<cpu>_<l1>_<l2>_<mode>/log.txt` and `stats.txt`. Runs that already finished are skipped when you start the script again. Version information is written to `runs/versions.txt`.

## Notes

- gem5 prints warnings in every run (for example that `se.py` is deprecated and that the DDR3 device capacity differs from the 512 MB address range). They do not affect the results.
- Processing time per window is the difference between the `full` or `td` run and the `none` run, divided by 20.
- The gem5 runs use x86 processor models. They do not represent a specific microcontroller.
- Energy values in the paper are estimated from gem5 event counts, not measured and not computed with McPAT.

## Citation

If you use this code, please cite the paper above.

## License

No license has been chosen yet. Add one (for example MIT) before others reuse the code.
