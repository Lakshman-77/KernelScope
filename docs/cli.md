[KernelScope](../README.md) / [Architecture](architecture.md) / [Experiments](../experiments/README.md)

# CLI and C++ library

From the project root, use a C++17 compiler and Make. No third-party runtime libraries are required.

```sh
make -j4 test
./build/kernelscope --help
./build/kernelscope system examples/mixed.txt --algorithm fcfs,rr --frames 4,16 --tlb 2,8
./build/kernelscope cpu examples/mixed.txt --algorithm rr --quantum 2 --timeline
./build/kernelscope memory examples/belady.csv --frames 3 --policy all
```

Alternatively, configure CMake in a separate directory with `cmake -S . -B build/cmake`, then use `cmake --build build/cmake` and `ctest --test-dir build/cmake`.

## How scheduling and memory interact

Run a small experiment with three processes. Each alternates between two private pages. The [workload](../examples/contention.txt) fixes arrivals and CPU bursts, and the [address streams](../examples/contention.refs) fix all 36 references. The command compares eight configurations with one core, LRU replacement, two-tick RR slices and a three-tick disk.

```sh
./build/kernelscope system examples/contention.txt --refs examples/contention.refs --algorithm fcfs,rr --frames 4,6 --tlb 4,8 --disk-ticks 3 --csv
```

| Scheduler | Frames | TLB entries | Faults | Walk ticks | Switches | Useful CPU | Finish tick |
|---|---:|---:|---:|---:|---:|---:|---:|
| FCFS | 4 | 8 | 9 | 9 | 5 | 70.59% | 51 |
| RR | 4 | 8 | 13 | 13 | 17 | 67.92% | 53 |
| RR | 6 | 8 | 6 | 6 | 19 | 80.00% | 45 |
| RR | 6 | 4 | 6 | 28 | 19 | 53.73% | 67 |

With four frames, RR interleaves the working sets more often and incurs four more faults than FCFS. Increasing capacity to six frames under RR lets every page stay resident. Processes spend fewer ticks blocked and the number of direct switches changes from 17 to 19. Shrinking only the TLB then adds 22 walk ticks without causing another page fault. These effects depend on the workload and timing assumptions. [All eight results](../experiments/contention.csv)

### Follow one run

```sh
./build/kernelscope system examples/mixed.txt --cores 2 --algorithm rr --events --timeline
```

- Each useful CPU tick consumes one address. PID tags separate virtual address spaces. All cores share physical frames and a tagged TLB. Eviction invalidates translations. Pages remain eligible for replacement after process exit.
- A TLB hit takes one useful tick. A resident miss adds `levels × walk-ticks` on the core. With `--tlb 0`, every access walks and TLB hit and miss counters stay zero.
- Every fault, including first touch, takes at least one detection tick, then blocks the process on the shared disk. Other ready tasks can run. At disk completion the process rejoins its queue with a buffered result, so even if the page is evicted it can finish that access in one useful tick. Same-tick requests are issued in core order.
- RR and MLFQ slices count useful work. Blocking ends a slice. STCF respects in-flight accesses and switches. A direct PID change on a core costs `--switch-ticks`. Dispatch after idle is free.
- `--events` prints chronological transitions. `--timeline` lists half-open core intervals including overhead and a per-process breakdown. Response measures time to first dispatch. Ready wait excludes useful work, ordinary I/O, walks, switches and disk blocking.
- Useful CPU percentage divides useful ticks by cores × makespan. Throughput counts completed processes per tick. Disk wait sums service and queue time across processes, so it can exceed elapsed time. All times in system mode are simulated ticks.

### Compare 135 configurations

```sh
./build/kernelscope system examples/workloads/process5.txt --algorithm all --policy all --frames 4,16,64 --tlb 0,8,32 --cores 2 --quantum 2 --boost 10 --seed 42 --disk-ticks 4 --switch-ticks 1 --csv
```

[Recorded results](../experiments/integrated.csv) cover five schedulers, three replacement policies, three frame counts and three TLB sizes. Use comma-separated values for any numeric option, scheduler or policy. The CLI expands every combination up to 10,000 runs. Use one configuration for detailed logs. Optimal replacement requires a known future access order and is available in standalone memory mode.

By default each PID receives a seeded stream using eight 4 KiB regions. At each step there is a 70% chance of retaining the current region, otherwise the generator samples a region again. Set `--regions`, `--locality` (0–100) and `--seed` to vary this pattern. The seed also controls random eviction. Keep these inputs fixed when comparing policies. Changing page size preserves the byte addresses. The engine uses an explicit rejection sampler for repeatable random eviction.

For exact replay use `--refs FILE` with one row per process, starting with its 1-based PID followed by one decimal 32-bit byte address per useful CPU tick across all bursts. Generated and explicit streams are limited to ten million references per process and a signed 32-bit simulation clock. The [C++ system API](../include/kernelscope/system.hpp) accepts these streams and an optional event observer. [Integration tests](../tests/system.cpp) cover the shared clock, disk contention, PID isolation, event ordering and time accounting.

## Standalone models

The CPU and memory commands isolate each subsystem. CPU mode uses ticks with free dispatch. Memory mode uses its own cycle costs and cold-fill rules.


### Experiment 1 · Which scheduler wins?

```sh
./build/kernelscope cpu examples/workloads/process5.txt --algorithm all --cores 2 --quantum 2 --boost 10 --csv
```

On this six-process workload, STCF minimized average turnaround (95 ticks) and average waiting time (20 ticks). Round Robin completed the last process sooner (129 vs 135 ticks) but made 105 direct switches versus 58 for STCF. The model charges no switch overhead. [See all five results](../experiments/schedulers.csv).

| Policy | Behavior |
| --- | --- |
| `fcfs` or `fifo` | Dispatch in ready-queue order |
| `sjf` | Select the shortest next CPU burst without preemption |
| `stcf` | Preempt the longest remaining burst only for a strictly shorter one |
| `rr` | Rotate at each quantum boundary |
| `mlfq` | Three priority queues with demotion after a full slice and optional periodic boosts |

Set `--cores` from 1 to 1024. The default is 1. The default quantum is 2 ticks for RR and MLFQ. A boost interval of zero disables boosts. MLFQ preserves the OS3 dispatch rules. Arrivals join the top queue, I/O completions retain their level, and boosts affect running and ready processes without resetting their slices.

Each line of a workload contains an arrival tick followed by alternating positive CPU and I/O durations, ending with a CPU burst and `-1`. For example, `2 5 3 4 -1` arrives at tick 2, runs for 5 ticks, waits for 3 ticks of I/O and needs another 4 ticks on a CPU. PIDs follow input order. I/O completions enter the ready queues before same-tick arrivals.

Use `--timeline` for half-open CPU intervals and per-process results. Waiting time excludes CPU and I/O bursts. Response time is the delay until first dispatch. Utilization equals busy core-ticks divided by cores × makespan, starting at tick zero. A switch counts only adjacent intervals on the same core with different PIDs. Throughput is completions per tick.

### Experiment 2 · Does extra memory always help?

```sh
./build/kernelscope memory examples/belady.csv --policy fifo --frames 3 --translations
./build/kernelscope memory examples/belady.csv --policy fifo --frames 4
```

With 4 KiB pages, the trace references pages `1 2 3 4 1 2 5 1 2 3 4 5`. FIFO produces **9 faults with 3 frames and 10 faults with 4 frames**. This is Belady's anomaly. With three frames, Optimal produces 7 faults and LRU produces 10.

Input files contain one decimal byte address per line. The OS4 format `address,I/D,R/W` is accepted with an optional header. Only the low 32 bits of the address are used. The instruction/data and read/write fields do not affect cost. Dirty-page writeback is not modeled.

| Option | Default | Meaning |
| --- | ---: | --- |
| `--policy` | lru | lru, fifo, random, optimal or all |
| `--frames` | 64 | Physical capacity in pages |
| `--page-size` | 4096 | Power of two from 1024 to 65536 bytes |
| `--levels` | 1 | Flat table or two-level table with 1024 entries per leaf |
| `--tlb` | 128 | Fully associative LRU translation cache. Zero bypasses lookup and its cost |
| `--seed` | 42 | Seed for repeatable random replacement |
| `--tlb-cycles` | 1 | Cost per enabled lookup |
| `--memory-cycles` | 200 | Cost per table level on a miss and one final data access |
| `--disk-cycles` | 20000000 | Additional cost per eviction |

The original OS4 cost model counts first fills as faults but only charges disk cycles when replacing a resident page. Evicting a page invalidates its TLB entry. A disabled TLB reports zero hits and misses. The frame hash accumulates `hash × 31 + frame` modulo 2⁶⁴. Online policies stream traces. Optimal uses a reverse next-use pass and scans resident frames on eviction, so it needs the full trace in memory.

### Experiment 3 · How many TLB entries help?

Run `make reproduce` and examine [the five-entry sweep](../experiments/translation.csv). The original OS4 study also used three large traces. See the [optional trace instructions](../experiments/README.md).

For GCC, increasing the TLB from 8 to 128 entries raised the hit rate from 96.03% to 99.89%. Faults stayed at 4,994. Cache capacity changes translation cost while the page reference order and physical replacement decisions remain fixed. These cycle counts come from the simulator.

## Library and validation

Link `build/libkernelscope.a` and include the headers under `include/`. The [CPU API](../include/kernelscope/scheduler.hpp) accepts a workload vector and simulation parameters. The [memory API](../include/kernelscope/memory.hpp) accepts an address vector or file and an optional callback for each translation. No module requires the CLI.

The [test suite](../tests/test.cpp) checks hand-computed timing cases, CPU ownership, preemption, frame replacement, TLB invalidation, address offsets, seeded runs and invalid configurations. During the refactor, a separate reference check compared 100 complete schedules against OS3 and 45 deterministic memory configurations against OS4. Random is tested for repeatability because the original implementation seeded from the operating system.
