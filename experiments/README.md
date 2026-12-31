[KernelScope](../README.md) / [Architecture](../docs/architecture.md) / [CLI](../docs/cli.md)

# Reproducing the experiments

From the repository root, run

```sh
make reproduce
```

This builds the C++ CLI and runs [the experiment script](../scripts/reproduce.sh). It writes new CSV files to the ignored `results/` directory and compares each file to its checked-in counterpart with `diff -u`. Any difference fails the command. All **171 configurations** below use bundled inputs. The runner uses the C locale, fixed order and seeded generation. It omits host runtime from the comparisons.

| Results | Configurations | Input and question |
|---|---:|---|
| [schedulers.csv](schedulers.csv) | 5 | [Six jobs](../examples/workloads/process5.txt), two cores, no memory stalls. Which policy minimizes turnaround? |
| [contention.csv](contention.csv) | 8 | [Three jobs](../examples/contention.txt) with [fixed addresses](../examples/contention.refs). How do two schedulers behave with four or six frames and four or eight TLB entries? |
| [integrated.csv](integrated.csv) | 135 | Five schedulers × three policies × three frame counts × three TLB sizes. [Six jobs](../examples/workloads/process5.txt), two cores, one tick per switch and four per disk request. |
| [studio.csv](studio.csv) | 18 | [Five jobs](../examples/studio.txt), three schedulers × six frame counts. Matches the initial dashboard sweep. |
| [translation.csv](translation.csv) | 5 | [Twelve accesses](../examples/belady.csv), five frames, two-level page table and LRU. How does TLB capacity affect walk cost? |

## Two checks you can do by hand

**Scheduling and locality.** Each of the three contention jobs alternates between two pages. Six frames fit all six private pages. With eight TLB slots and RR, the six-frame run has six cold faults and zero evictions. Four frames lead to 13 faults and nine evictions. Changing only the scheduler to FCFS at four frames yields nine faults and five evictions.

**Cost of a walk.** In standalone memory mode, the translation trace fits in five frames. All five runs incur five cold faults and zero evictions. With the TLB disabled, twelve references each cost three 200-cycle accesses, giving 7,200 cycles. An eight-entry TLB hits seven times. Twelve lookups, twelve data accesses and five two-level walks cost 12 + 2,400 + 2,000 = **4,412 cycles**. Look at the frame hashes to confirm the mappings stayed the same.

## Dashboard parity

[dashboard.csv](dashboard.csv) is the browser export for the same 18 cases as [studio.csv](studio.csv). It is a second representation of those runs. The dashboard includes aggregate ready time and explicit I/O ticks. The CLI reports additional translation counters. Browser tests compare the export to the checked-in dashboard CSV. See [test setup](../docs/testing.md).

For a manual check, reload the default dashboard, open **Experiments** and select **Sweep CSV**. Match rows by scheduler and frame count. For FCFS with two frames, the 29 faults require 58 service ticks and 57 queue ticks, giving 115 blocked process ticks. Disk utilization is 58 / 70 = 82.86%. Blocked process time can exceed wall-clock simulation time.

## Optional large traces

[tlb.csv](tlb.csv) records 15 additional measurements from the original OS4 traces. These three large input files are excluded from the repository. If you have the same traces, put `fotonik3d_memoryTrace.txt`, `gcc_memoryTrace.txt` and `x264_memoryTrace.txt` in a directory and run

```sh
TRACE_DIR="/absolute/path/to/traces" make reproduce
```

The script reads those files in place, varies the TLB from disabled to 256 entries and checks the additional CSV. A different trace revision can yield different counts. CI runs the bundled suite without this optional directory.

## Changing a baseline

Start with the first differing row. Check the workload, seed, page size and timing parameters, then replay that single configuration with `--events --timeline`. If a model change intentionally changes the result, review the new rows, update only the affected baseline and document the change alongside the code.
