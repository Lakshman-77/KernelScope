#include "kernelscope/memory.hpp"
#include "kernelscope/scheduler.hpp"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>

void experiment(int argc, char **argv);

using namespace kernelscope;
using namespace std;

static void usage()
{
    cout << R"(KernelScope | CPU and virtual memory experiments

  kernelscope system FILE [--refs FILE | --regions 8 --locality 70] [--seed 42]
      [--algorithm fcfs|sjf|stcf|rr|mlfq|all] [--policy fifo|lru|random|all]
      [--cores 1] [--quantum 2] [--boost 0] [--frames 8] [--tlb 4] [--levels 1]
      [--page-size 4096] [--disk-ticks 8] [--walk-ticks 1] [--switch-ticks 0]
      [--csv | --events --timeline]  Sweep with comma lists, e.g. --frames 2,4,8.

  kernelscope cpu FILE [--algorithm fcfs|sjf|stcf|rr|mlfq|all]
      [--cores N] [--quantum N] [--boost N] [--timeline] [--csv]

  kernelscope memory FILE [--policy lru|fifo|random|optimal|all]
      [--frames N] [--tlb N] [--page-size BYTES] [--levels 1|2] [--seed N]
      [--tlb-cycles N] [--memory-cycles N] [--disk-cycles N] [--translations] [--csv]

Use --csv for summary tables, --timeline or --translations for detailed runs.
Standalone defaults: FCFS, 1 core, 2-tick slices, boost off. LRU, 64 frames, 128 TLB entries,
4096-byte pages, one level. TLB size 0 bypasses translation caching.
)";
}

static uint32_t number(const string &s)
{
    uint32_t n;
    auto parsed = from_chars(s.data(), s.data() + s.size(), n);
    if (parsed.ec != errc{} || parsed.ptr != s.data() + s.size())
        throw invalid_argument("invalid number: " + s);
    return n;
}

static void cpuRun(const string &file, string selected, const cpu::SimParams &params, bool timeline,
                   bool csv)
{
    using A = cpu::Algorithm;
    if (selected == "fifo") selected = "fcfs";
    auto workload = cpu::loadWorkload(file);
    bool found = false;
    if (csv)
        cout << "algorithm,cores,quantum,boost,processes,makespan,avg_turnaround,max_turnaround,"
                "avg_wait,avg_response,utilization_pct,throughput,switches\n";
    for (auto [name, alg] : vector<pair<string, A>>{{"fcfs", A::FIFO},
                                                    {"sjf", A::SJF},
                                                    {"stcf", A::STCF},
                                                    {"rr", A::RR},
                                                    {"mlfq", A::MLFQ}}) {
        if (selected != "all" && selected != name) continue;
        found = true;
        auto p = params;
        p.algorithm = alg;
        auto r = cpu::simulate(workload, p);
        if (csv) {
            cout << name << ',' << p.numCPUs << ',' << p.quantum << ',' << p.boostInterval << ','
                 << workload.size() << ',' << r.makespan << ',' << r.avgTurnaround << ','
                 << r.maxTurnaround << ',' << r.avgWaiting << ',' << r.avgResponse << ','
                 << 100 * r.utilization << ',' << r.throughput << ',' << r.contextSwitches << '\n';
            continue;
        }
        cout << name << " | cores " << p.numCPUs << " | processes " << workload.size()
             << " | makespan " << r.makespan << " ticks\n"
             << "  turnaround avg/max " << r.avgTurnaround << "/" << r.maxTurnaround
             << " | avg waiting " << r.avgWaiting << " | avg response " << r.avgResponse
             << "\n  utilization " << 100 * r.utilization << "% | completions/tick " << r.throughput
             << " | switches " << r.contextSwitches << "\n";
        if (timeline) {
            for (auto &e : r.schedule)
                cout << "  CPU" << e.cpu << "  [" << e.startTime << ", " << e.endTime << ")  P"
                     << e.pid << " burst " << e.burstNumber << '\n';
            for (auto &proc : r.finishedProcesses)
                cout << "  P" << proc.pid << "  completion " << proc.completionTime
                     << "  turnaround " << proc.turnaroundTime << "  wait " << proc.waitingTime
                     << "  response " << proc.responseTime << '\n';
        }
    }
    if (!found) throw invalid_argument("unknown scheduling algorithm: " + selected);
}

static void memoryRun(const string &file, const string &selected, const memory::Config &params,
                      bool details, bool csv)
{
    using P = memory::Policy;
    bool found = false;
    if (csv)
        cout << "policy,frames,tlb,page_size,levels,seed,accesses,faults,evictions,fault_pct,tlb_"
                "hits,tlb_misses,tlb_hit_pct,cycles,avg_cycles,frame_hash\n";
    for (auto [name, policy] : vector<pair<string, P>>{
             {"lru", P::LRU}, {"fifo", P::FIFO}, {"random", P::Random}, {"optimal", P::Optimal}}) {
        if (selected != "all" && selected != name) continue;
        found = true;
        auto p = params;
        p.policy = policy;
        memory::Observer observer;
        if (!csv)
            cout << name << " | frames " << p.frames << " | TLB " << p.tlbEntries << " | page "
                 << p.pageSize << " B | levels " << p.levels << '\n';
        if (details)
            observer = [&](const memory::Translation &t) {
                cout << "  VA " << t.address << " -> page " << t.page << " -> frame " << t.frame
                     << " -> PA " << t.physical << " | "
                     << (t.tlbHit  ? "TLB hit"
                         : t.fault ? "page fault"
                                   : "page table hit");
                if (t.evictedPage) cout << " | evict page " << *t.evictedPage;
                cout << " | " << t.cycles << " cycles\n";
            };
        auto s = memory::simulateFile(file, p, observer);
        if (csv) {
            cout << name << ',' << p.frames << ',' << p.tlbEntries << ',' << p.pageSize << ','
                 << p.levels << ',' << p.seed << ',' << s.accesses << ',' << s.faults << ','
                 << s.evictions << ',' << 100 * s.faultRate() << ',' << s.hits << ',' << s.misses
                 << ',' << 100 * s.hitRate() << ',' << s.cycles << ',' << s.averageCycles() << ','
                 << s.frameHash << '\n';
            continue;
        }
        cout << "  accesses " << s.accesses << " | faults " << s.faults << " ("
             << 100 * s.faultRate() << "%) | evictions " << s.evictions << '\n'
             << "  TLB hits " << s.hits << " | misses " << s.misses << " | hit rate "
             << 100 * s.hitRate() << "%\n"
             << "  total cycles " << s.cycles << " | cycles/access " << s.averageCycles()
             << " | frame hash " << s.frameHash << "\n";
    }
    if (!found) throw invalid_argument("unknown replacement policy: " + selected);
}

int main(int argc, char **argv)
try {
    if (argc < 2 || string(argv[1]) == "--help" || (argc > 2 && string(argv[2]) == "--help")) {
        usage();
        return argc < 2;
    }
    if (argc < 3) throw invalid_argument("missing input file");
    if (string(argv[1]) == "system") {
        experiment(argc, argv);
        return 0;
    }
    bool cpuMode = string(argv[1]) == "cpu";
    if (!cpuMode && string(argv[1]) != "memory") throw invalid_argument("choose cpu or memory");
    cpu::SimParams c;
    memory::Config m;
    bool details = false, csv = false;
    string selected = cpuMode ? "fcfs" : "lru";
    for (int i = 3; i < argc; i++) {
        string key = argv[i];
        if (key == "--csv") {
            csv = true;
            continue;
        }
        if (key == (cpuMode ? "--timeline" : "--translations")) {
            details = true;
            continue;
        }
        if (++i == argc) throw invalid_argument("missing value for " + key);
        string arg = argv[i];
        if (key == (cpuMode ? "--algorithm" : "--policy")) {
            selected = arg;
            for (auto &ch : selected)
                ch = tolower(static_cast<unsigned char>(ch));
            continue;
        }
        auto n = number(arg);
        if (cpuMode) {
            if (n > 2147483647) throw invalid_argument("CPU parameter too large");
            if (key == "--cores")
                c.numCPUs = n;
            else if (key == "--quantum")
                c.quantum = n;
            else if (key == "--boost")
                c.boostInterval = n;
            else
                throw invalid_argument("unknown CPU option: " + key);
        } else {
            if (key == "--frames")
                m.frames = n;
            else if (key == "--tlb")
                m.tlbEntries = n;
            else if (key == "--page-size")
                m.pageSize = n;
            else if (key == "--levels")
                m.levels = n;
            else if (key == "--seed")
                m.seed = n;
            else if (key == "--disk-cycles")
                m.diskCycles = n;
            else if (key == "--memory-cycles")
                m.memoryCycles = n;
            else if (key == "--tlb-cycles")
                m.tlbCycles = n;
            else
                throw invalid_argument("unknown memory option: " + key);
        }
    }
    if (details && csv) throw invalid_argument("choose summary CSV or detailed output");
    cout << fixed << setprecision(csv ? 8 : 3);
    if (cpuMode)
        cpuRun(argv[2], selected, c, details, csv);
    else
        memoryRun(argv[2], selected, m, details, csv);
} catch (const exception &e) {
    cerr << "kernelscope: " << e.what() << "\n";
    return 1;
}
