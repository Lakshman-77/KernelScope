# KernelScope

[![Launch the KernelScope live demo](docs/images/live-demo.svg)](https://lakshman-77.github.io/KernelScope/)

**An interactive C++17 simulator for CPU scheduling and virtual memory.** Run a workload, step through a page fault, then change one setting and replay the result. The scheduler and memory manager share a clock, so a blocked process can change which process runs next and which pages stay resident.

The [live simulator](https://lakshman-77.github.io/KernelScope/) runs the C++ engine in your browser through WebAssembly. No installation or login is needed. Custom workloads stay in your browser.

[Dashboard guide](docs/dashboard.md) · [Architecture](docs/architecture.md) · [Experiments](experiments/README.md) · [CLI and library](docs/cli.md) · [CI workflow](.github/workflows/ci.yml)

![Two simulated cores and a disk at tick 22, with physical frames, TLB contents and the event log](docs/images/simulator.png)

## Run locally

From the repository root on macOS or Linux, use Make and a C++17 compiler such as Clang or GCC. The simulator and dashboard have no third-party runtime dependencies.

```sh
make -j4 verify
make dashboard
```

Open [127.0.0.1:8842](http://127.0.0.1:8842). Use **Next fault** to follow a blocked process through the disk queue, then advance a tick at a time. Press Ctrl+C in the terminal to stop the server. If the port is busy, use `./build/dashboard 8843`.

Prefer a terminal? Run a two-core simulation with its event log and schedule.

```sh
./build/kernelscope system examples/mixed.txt --cores 2 --algorithm rr --events --timeline
```

## Can fewer page faults still mean a slower run?

Yes. On the [five-process workload](examples/studio.txt), Round Robin with eight frames incurred one fewer fault than with six frames, yet finished **two ticks later**. Both runs executed the same 84 references on two cores with a four-tick quantum, LRU replacement, four TLB entries and seed 42.

| Frames | Page faults | Disk wait¹ | Page walk ticks | Useful CPU | Makespan |
|---:|---:|---:|---:|---:|---:|
| 6 | 15 | 40 | 19 | 77.78% | 54 ticks |
| 8 | 14 | 37 | 20 | 75.00% | 56 ticks |

¹ Disk wait sums blocked ticks across processes. Some waits overlap other work. The finish time depends on when the work runs, so subtracting three blocked ticks does not predict the change in makespan. These are simulated results for this workload.

**Try it yourself.** Open **Experiments**, select the RR bar for six frames and choose **Replay in A**. Return to the chart, replay eight frames in B and open **Compare runs**. Both timelines use the same scale. [Inspect the measurements](experiments/studio.csv) or run the exact pair below.

```sh
./build/kernelscope system examples/studio.txt --algorithm rr --cores 2 --quantum 4 \
  --frames 6,8 --tlb 4 --policy lru --disk-ticks 2 --regions 4 --locality 80 --seed 42 --csv
```

## Architecture

```mermaid
flowchart TD
    CLI["CLI · workload files"] --> Engine
    UI["Browser · workload editor and sweeps"] --> HTTP["Loopback HTTP server"]
    UI -->|GitHub Pages| WASM["Web Worker and WebAssembly"]
    WASM --> Engine
    HTTP --> Engine["C++17 simulation engine"]
    Engine --> CPU["Ready queues and simulated cores"]
    CPU -->|Private address| VM["Tagged TLB and shared frames"]
    VM -->|Hit or resident page| CPU
    VM -->|Page fault| Disk["FIFO disk queue"]
    Disk -->|Install page and wake process| CPU
    Engine --> Results["Metrics and optional event stream"]
    Results --> CSV["CLI reports and CSV"]
    Results --> Replay["Dashboard replay and analysis"]
```

The [architecture guide](docs/architecture.md) traces a page fault from dispatch to retirement, explains same-tick ordering and shows how the browser reconstructs state.

| Explore | What you can change |
|---|---|
| Scheduling | FCFS, SJF, STCF, Round Robin and multilevel feedback queues, core count, quantum, boosts and switch cost |
| Virtual memory | FIFO, LRU or seeded random replacement, frame count, TLB capacity, page size, page-table depth and disk latency |
| Workloads | Arrival times, alternating CPU and I/O bursts, locality, seed and explicit per-process address streams through the CLI |
| Experiments | Sweep up to 96 configurations in the dashboard or 10,000 per CLI batch. Export results and replay individual cases |

The model uses one reference per useful CPU tick, a shared tagged TLB and a single disk. Standalone memory mode also supports offline Optimal replacement. Its cycle model differs from the shared-clock model. See [assumptions and limits](docs/architecture.md#model-boundaries).

## Verification

| Command | What it checks |
|---|---|
| `make test` | Scheduling, translation, replacement, process isolation, event order and tick accounting |
| `make reproduce` | Five recorded experiments covering 171 configurations. Fresh CSV files go to `results/` |
| `make verify` | Native tests and all bundled experiment comparisons |
| `make pages-test` | WebAssembly build, native parity and both browser suites under the Pages subpath |
| `make browser-test` | Workload imports, playback, comparisons, sweep exports, replay and mobile layout |

The Pages build uses Emscripten 4.0.23. See [WebAssembly and deployment](docs/testing.md#webassembly-and-deployment). The browser tests require Node.js 20 or newer, npm, curl and Chrome. Run `npm ci --ignore-scripts` first. To use Playwright's browser instead, run `npx playwright install chromium` and `BROWSER_CHANNEL=chromium make browser-test`.

[GitHub Actions](.github/workflows/ci.yml) runs Make and CMake builds on Linux and macOS, plus Linux sanitizer and browser jobs. See [building and testing](docs/testing.md) for local equivalents.

## Origins

KernelScope builds on OS3 and OS4 coursework by **CS24BT014 and CS24BT029**. The CPU scheduling algorithms, workload format, trace reader, page tables, TLB bookkeeping and replacement policies originated in those labs. KernelScope adds the integrated clock, blocking and wakeups, experiment runner, interactive dashboard and regression tests.
