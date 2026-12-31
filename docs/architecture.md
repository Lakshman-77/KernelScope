[KernelScope](../README.md) / [Dashboard](dashboard.md) / [Experiments](../experiments/README.md)

# How KernelScope runs a workload

The CLI and dashboard both call [the integrated C++ API](../include/kernelscope/system.hpp). A run receives a list of processes, a byte-address stream per PID, configuration values and an optional event observer. Every run starts with empty frames, an empty TLB and an idle disk.

## From configuration to replay

The two dashboard builds call the same [C++ request handler](../src/dashboard_run.cpp). A local session uses [HTTP](../dashboard/engine.js). On [GitHub Pages](https://lakshman-77.github.io/KernelScope/), [the browser adapter](../web/engine.js) posts each configuration to a [Web Worker](../web/worker.js). The worker initializes one Emscripten module and calls [the C++ binding](../web/bindings.cpp). The bundled examples live in the module’s virtual filesystem. No remote simulation API is involved.

The sequence below shows the native path. The hosted version replaces the server participant with the worker.

```mermaid
sequenceDiagram
    participant U as Browser
    participant H as Local C++ server
    participant M as Simulation engine
    participant S as Scheduler
    participant P as Memory manager
    U->>H: GET /run with configuration
    H->>M: Processes and per-PID reference streams
    M->>S: Start common clock
    loop While processes remain
        S->>M: Dispatch and step each active core
        M->>P: Probe tagged virtual page
        P-->>M: Hit, resident miss or fault
        M-->>S: Execute, stall or block
    end
    S-->>M: Schedule and process totals
    M-->>H: Timings and memory counters
    alt Sweep request
        H-->>U: Metrics only
    else Replay request
        H-->>U: Metrics, events, schedule and process rows
    end
```

The [dashboard server](../src/dashboard.cpp) accepts bundled workloads or validated numeric rows. It binds to IPv4 loopback and serves a fixed set of local assets. A sweep sends one compact request for each combination. Selecting **Replay** runs the chosen configuration again with event recording enabled. The browser reconstructs visible frames, TLB recency, queues and process states from the recorded transitions up to the selected tick.

## One clock, multiple cores

1. [The scheduler](../src/scheduler.cpp) processes completed disk requests and explicit I/O bursts before same-tick arrivals. A process becomes eligible to run when it enters a ready queue.
2. Apply any MLFQ boost, dispatch idle cores, then consider STCF preemption. An in-flight translation or context switch stays on its core.
3. Visit cores in index order. [The machine](../src/system.cpp) issues at most one new reference per useful work unit. Walks occupy the core. A disk request releases it.
4. Retire work, end bursts or rotate an expired time slice. Publish end-of-tick events after all cores have issued their current-tick events. If every core is idle, jump to the next arrival or wakeup.

A process consumes the next address in its own stream when it issues a reference. Interleaving changes the shared reference order without changing any one process's addresses. A compact ID for each PID and virtual-page pair prevents P1's page zero from aliasing P2's page zero.

## Page fault and recovery

```mermaid
flowchart TD
    A["Dispatch process"] --> B{"Buffered response?"}
    B -->|Yes| R["Retire one useful tick"]
    B -->|No| C{"Tagged TLB hit?"}
    C -->|Yes| R
    C -->|Miss or bypass| W["Walk page table on core"]
    W --> D{"Page resident?"}
    D -->|Yes| T["Cache translation if enabled"]
    T --> R
    D -->|No| Q["Release core and join FIFO disk queue"]
    Q --> F{"Free frame?"}
    F -->|No| V["Choose victim and invalidate translation"]
    V --> I["Install page at disk completion"]
    F -->|Yes| I
    I --> J["Buffer response and rejoin ready queue"]
    J --> A
```

For example, one process with references `0 0 0`, a one-tick walk and three-tick disk latency finishes at tick 7 with the TLB enabled. The cold access occupies the core during [0, 1), blocks during [1, 4) and retires during [4, 5). The next two accesses hit. [The integration test](../tests/system.cpp) also checks the nine-tick TLB bypass case and the twelve-tick two-level bypass case.

## Accounting

| Quantity | Definition |
|---|---|
| Turnaround | Finish tick minus arrival tick |
| Ready wait | Turnaround minus useful CPU, explicit I/O, disk wait, walks and switches |
| Response | First dispatch tick minus arrival tick |
| Useful CPU | Useful ticks divided by cores times makespan |
| Disk utilization | Total disk service ticks divided by makespan |
| Disk wait | Sum of service and queue time over all requests |
| TLB hit rate | Hits divided by enabled lookups. Bypass performs no lookups |
| Fault rate | Faults divided by issued references, including cold accesses |

A CPU timeline band records occupancy, including stalls and switches. The utilization metric counts only useful work. The [analysis panel](../dashboard/lab.js) sums process lifetimes, so concurrent waits can make its total exceed makespan. It groups disk service and queueing to identify the largest share. A separate comparison looks for a measured reduction in makespan with one parameter changed.

## Model boundaries

- Cores are simulated in one deterministic loop. A larger core count changes simulated concurrency. It does not request more host threads.
- One fully associative, LRU-managed translation cache and one frame pool are shared. Exiting processes leave pages eligible for eviction. A completed disk response can retire even if its frame is later evicted.
- Integrated mode charges every fault, including cold fills, with at least one tick for detection. A resident miss adds the table depth times the walk cost. Standalone memory mode uses cycles and adds disk cost only on eviction.
- Ordinary process I/O is independent of the modeled page disk. Dirty-page writeback, per-core cache coherence and physical hardware timings are outside the model.
- Offline Optimal requires a known future order. It is available for a standalone memory trace, where future arrivals and blocking cannot change that order.

## Source map

| Responsibility | Implementation |
|---|---|
| Scheduler and process format | [scheduler.cpp](../src/scheduler.cpp) · [workload.cpp](../src/workload.cpp) |
| Clock integration and disk queue | [system.cpp](../src/system.cpp) · [system_internal.hpp](../src/system_internal.hpp) |
| Page tables, replacement and translation | [resident.hpp](../src/resident.hpp) · [tlb.hpp](../src/tlb.hpp) · [memory.cpp](../src/memory.cpp) |
| CLI and sweep expansion | [main.cpp](../src/main.cpp) · [experiments.cpp](../src/experiments.cpp) · [options.hpp](../src/options.hpp) |
| Local HTTP server and browser | [dashboard.cpp](../src/dashboard.cpp) · [app.js](../dashboard/app.js) · [lab.js](../dashboard/lab.js) |
