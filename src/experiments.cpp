#include "options.hpp"
namespace
{
using namespace options;
// Expand comma-separated dimensions into a deterministic experiment matrix.
vector<Run> parse(int argc, char **argv, bool &csv, bool &events, bool &timeline)
{
    vector<Run> runs(1);
    map<string, bool> used;
    for (int i = 3; i < argc; i++) {
        string key = argv[i];
        if (used[key]) throw invalid_argument("duplicate option: " + key);
        used[key] = true;
        if (key == "--csv") {
            csv = true;
            continue;
        }
        if (key == "--events") {
            events = true;
            continue;
        }
        if (key == "--timeline") {
            timeline = true;
            continue;
        }
        if (++i >= argc) throw invalid_argument("missing value for " + key);
        string arg = argv[i];
        if (key == "--refs") {
            for (auto &run : runs)
                run.file = arg;
            continue;
        }
        if (arg == "all" && key == "--algorithm") arg = "fcfs,sjf,stcf,rr,mlfq";
        if (arg == "all" && key == "--policy") arg = "fifo,lru,random";
        vector<Run> next;
        for (auto &run : runs) {
            size_t start = 0;
            while (true) {
                auto end = arg.find(',', start);
                Run copy = run;
                setOption(copy, key, arg.substr(start, end - start));
                next.push_back(std::move(copy));
                if (next.size() > 10000)
                    throw invalid_argument(
                        "split the sweep into batches of at most 10000 configurations");
                if (end == string::npos) break;
                start = end + 1;
            }
        }
        runs = std::move(next);
    }
    if (used["--refs"] && (used["--regions"] || used["--locality"]))
        throw invalid_argument("choose explicit references or generation options");
    if ((events || timeline) && (csv || runs.size() != 1))
        throw invalid_argument("events and timeline require one non-CSV configuration");
    return runs;
}

void report(const Run &run, const ks::Result &s, bool csv, bool timeline)
{
    auto &c = run.config;
    auto &r = s.cpu;
    double disk = 100.0 * s.diskBusy / r.makespan;
    if (csv) {
        cout << run.algorithm << ',' << run.policy << ',' << c.cpu.numCPUs << ',' << c.cpu.quantum
             << ',' << c.cpu.boostInterval << ',' << c.frames << ',' << c.pageSize << ','
             << c.tlbEntries << ',' << c.levels << ',' << c.switchTicks << ',' << c.walkTicks << ','
             << c.diskTicks << ',' << c.seed << ',' << (run.file.empty() ? run.regions : 0) << ','
             << (run.file.empty() ? run.locality : 0) << ',' << r.makespan << ',' << r.avgTurnaround
             << ',' << r.avgWaiting << ',' << r.avgResponse << ',' << 100 * r.utilization << ','
             << r.throughput << ',' << r.contextSwitches << ',' << s.switchTime << ',' << s.accesses
             << ',' << s.faults << ',' << 100 * s.faultRate() << ',' << s.evictions << ',' << s.hits
             << ',' << s.misses << ',' << 100 * s.hitRate() << ',' << s.walkTime << ','
             << s.diskBusy << ',' << s.queueWait << ',' << s.diskWait << ',' << disk << '\n';
        return;
    }
    cout << run.algorithm << " / " << run.policy << " | cores " << c.cpu.numCPUs << " | quantum "
         << c.cpu.quantum << " | boost " << c.cpu.boostInterval << " | frames " << c.frames
         << " | page " << c.pageSize << " B | TLB " << c.tlbEntries << " | levels " << c.levels
         << " | switch/walk/disk " << c.switchTicks << "/" << c.walkTicks << "/" << c.diskTicks
         << " | seed " << c.seed;
    if (run.file.empty())
        cout << " | regions " << run.regions << " | locality " << run.locality << "%";
    cout << "\n  makespan " << r.makespan << " | useful CPU " << 100 * r.utilization
         << "% | completions/tick " << r.throughput << " | avg turnaround/wait/response "
         << r.avgTurnaround << "/" << r.avgWaiting << "/" << r.avgResponse << "\n  references "
         << s.accesses << " | faults " << s.faults << " (" << 100 * s.faultRate()
         << "%) | evictions " << s.evictions << " | TLB hits/misses " << s.hits << "/" << s.misses
         << " (" << 100 * s.hitRate() << "% hits)"
         << "\n  switches " << r.contextSwitches << " | switch ticks " << s.switchTime
         << " | walk ticks " << s.walkTime << " | disk busy " << disk << "% | blocked ticks "
         << s.diskWait << " (queued " << s.queueWait << ")\n";
    if (!timeline) return;
    for (auto &e : r.schedule)
        cout << "  CPU" << e.cpu << " [" << e.startTime << "," << e.endTime << ") P" << e.pid
             << " burst " << e.burstNumber << '\n';
    for (auto &p : r.finishedProcesses) {
        auto &m = s.processes.at(p.pid);
        cout << "  P" << p.pid << " finish " << p.completionTime << " turnaround "
             << p.turnaroundTime << " ready-wait " << p.waitingTime << " response "
             << p.responseTime << " faults " << m.faults << " disk-wait " << m.diskWait << " walk "
             << m.walkTime << " switch " << m.switchTime << '\n';
    }
}
} // namespace

void experiment(int argc, char **argv)
{
    bool csv = false, events = false, timeline = false;
    auto runs = parse(argc, argv, csv, events, timeline);
    auto jobs = kernelscope::cpu::loadWorkload(argv[2]);
    ks::Streams refs;
    if (!runs.front().file.empty()) refs = ks::loadStreams(runs.front().file);
    cout << fixed << setprecision(csv ? 8 : 3);
    if (csv)
        cout << "algorithm,policy,cores,quantum,boost,frames,page_size,tlb,levels,switch_ticks,"
                "walk_ticks,disk_ticks,seed,regions,locality,makespan,avg_turnaround,avg_ready_"
                "wait,avg_response,useful_cpu_pct,throughput,switches,switch_time,accesses,faults,"
                "fault_pct,evictions,tlb_hits,tlb_misses,tlb_hit_pct,walk_time,disk_busy,queue_"
                "wait,disk_wait,disk_pct\n";
    for (auto &run : runs) {
        if (run.file.empty()) refs = ks::generate(jobs, run.config.seed, run.regions, run.locality);
        ks::Observer observer;
        if (events)
            observer = [](const ks::Event &e) {
                cout << "t=" << e.tick;
                if (e.core >= 0) cout << " CPU" << e.core;
                if (e.pid >= 0) cout << " P" << e.pid;
                cout << ' ' << e.kind;
                if (e.page >= 0) cout << " page=" << e.page;
                if (e.duration) cout << " duration=" << e.duration;
                cout << '\n';
            };
        auto result = ks::simulate(jobs, refs, run.config, observer);
        report(run, result, csv, timeline);
    }
}
