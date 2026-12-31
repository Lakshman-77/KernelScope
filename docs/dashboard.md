[KernelScope](../README.md) / [Architecture](architecture.md) / [Experiments](../experiments/README.md)

# Dashboard guide

[Launch the live demo](https://lakshman-77.github.io/KernelScope/) to use the simulator without installation. The C++ simulation runs in a Web Worker using WebAssembly. All editor inputs, imported workload rows and results stay in the current browser tab unless you export them.

To run the native version on macOS or Linux, use these commands from the project root with Make and a C++17 compiler.

```sh
make dashboard
```

Open [KernelScope](http://127.0.0.1:8842) in a browser. Use Ctrl+C in the terminal to stop it. If that port is busy, run `./build/dashboard 8843` and open the URL it prints. The dashboard runs on loopback, with all assets served locally. The C++ executable calls the same simulator as the CLI. Browser JavaScript handles controls, playback and CSV downloads.

1. **Replay a run.** The opening example is paused partway through. Restart at tick zero, step in either direction, drag the slider or click a timeline. Use **Next fault** to find the next tick with a page fault. Zoom centers on the playhead. One unit of speed advances 2.5 simulated ticks per second.
2. **Inspect the state.** CPU bands include switches and walks. Disk bands show service. Each frame tile shows the PID and virtual page. The translation cache lists entries from most to least recently used. Ready processes are listed by PID and the disk queue follows service order. The event log shows up to 200 recent matching events through the current tick. Select an event to seek to its tick.
3. **Change one variable.** Select Run A or B, edit settings, then choose **Run simulation**. On small screens tap **Configuration** to expand it. To isolate a setting, apply Run A, choose **Copy to B** to replace B, then change one value in B and run again.
4. **Compare runs.** The charts use a common tick scale. The table reports B minus A, with percentages compared in percentage points. A warning flags different workload inputs. The top cards and comparison table always summarize completed runs. The mobile view stacks the charts.
5. **Save your results.** **Export A/B** downloads both applied configurations and metrics. Runs are held in the current browser tab and reset on reload.

The dashboard offers a custom editor and six bundled workloads, up to eight cores, 128 frames and 128 TLB entries. Page contention uses fixed addresses. Other workloads use the seeded generator. Use the CLI for larger configurations and batch experiments.

## Create a workload

Select **Create workload** under Configuration. Each row holds one arrival tick and an odd number of positive bursts. For example, arrival `2` and bursts `8 3 5` describe a process that becomes ready at tick 2, executes eight useful ticks, blocks for three I/O ticks and executes five more. Memory stalls can extend the elapsed time.

Add or remove rows, then choose **Run workload** to apply it to the active A/B slot. **Save .txt** downloads a CLI-compatible workload. **Import .txt** reads files such as [mixed.txt](../examples/mixed.txt). Each line ends in `-1` in the file. The editor adds this terminator on export. The browser sends only the numeric rows to the loopback simulator. No workload file is stored by the server.

The editor supports 1–12 processes, arrival ticks 0–10,000, up to 31 bursts per process and 1,500 combined CPU and I/O ticks. Address streams come from the selected seed, region count and locality. Use the CLI for explicit address files.

![Creating an alternating CPU and I/O workload](images/workload.png)

## Sweep settings and replay a result

Open **Experiments** to run the initial 18 configurations. Each sweep uses the active slot's last applied configuration. Apply sidebar edits with **Run simulation** first. **Vary** defines the horizontal axis and **Group by** optionally adds another parameter. Enter comma-separated values, then select **Run sweep**. Duplicate values are collapsed. Each sweep allows up to 24 horizontal values, 8 series and 96 configurations overall. Cancelling preserves the previous completed sweep.

Select a metric to redraw the grouped bars. A dash indicates that the TLB is disabled. Click a bar or table row to inspect its breakdown. **Replay in A** or **Replay in B** replaces that slot with the selected configuration and regenerates the complete trace. You can return to Experiments to pick a second point and use **Compare runs**. **Sweep CSV** saves every completed configuration with its inputs and 19 metrics. For custom jobs in the CSV, dots delimit fields and underscores separate process rows.

With the initial five-process example, FCFS took 70 simulated ticks with two frames and 56 with six. With six frames, RR and STCF both completed in 54 ticks. Increasing capacity to 16 frames lowered the RR fault count from 15 to 13 but raised makespan to 55 ticks. These findings apply to this workload. See the [18-run CSV](../experiments/dashboard.csv). Reproduce its metrics in the CLI with

```sh
./build/kernelscope system examples/studio.txt --algorithm fcfs,rr,stcf --cores 2 --quantum 4 --boost 10 --policy lru --frames 2,4,6,8,12,16 --tlb 4 --disk-ticks 2 --regions 4 --locality 80 --seed 42 --csv
```

![Frame and scheduling sweep with disk wait breakdown](images/experiments.png)

## Read the bottleneck analysis

The breakdown accounts for each process from arrival to completion. It adds useful CPU work, ready wait, ordinary I/O, translation walks, switch overhead and disk wait. Disk wait includes both service and FIFO queue time. The largest share uses this combined disk time. The bars show service and queueing separately. Several processes can be blocked at once, so summed process time can exceed makespan. Disk utilization uses service time divided by makespan.

The largest share points to a candidate for investigation. It cannot establish causality on its own. When a sweep contains a faster configuration that differs by just one parameter, the panel reports the measured makespan change. Sweeps varying reference generation inputs skip this suggestion. Keep seed, regions and locality fixed to compare policies on the same references.
