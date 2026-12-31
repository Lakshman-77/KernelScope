#include "kernelscope/memory.hpp"
#include "kernelscope/scheduler.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
using namespace kernelscope;

void require(bool condition, const std::string &message)
{
    if (!condition) throw std::runtime_error(message);
}

template <class F> void rejects(F fn)
{
    try {
        fn();
    } catch (const std::invalid_argument &) {
        return;
    }
    throw std::runtime_error("expected invalid configuration to fail");
}

// Check hand-computed I/O completion, preemption and response times.
void schedulerCases()
{
    using namespace cpu;
    auto f = simulate({{1, 0, {4}}, {2, 1, {1}}}, {});
    require(f.makespan == 5 && f.avgWaiting == 1.5 && f.avgResponse == 1.5 && f.avgTurnaround == 4,
            "FCFS metrics");
    auto s = simulate({{1, 0, {4}}, {2, 1, {1}}}, {Algorithm::STCF});
    require(s.schedule.size() == 3 && s.schedule[1].pid == 2 &&
                s.finishedProcesses[1].completionTime == 2 && s.contextSwitches == 2,
            "STCF preemption");
    auto io = simulate({{1, 0, {2, 5, 1}}, {2, 7, {3}}}, {});
    require(io.finishedProcesses[0].completionTime == 8 &&
                io.finishedProcesses[0].waitingTime == 0 && io.busyTicks == 6 &&
                io.contextSwitches == 1,
            "I/O tie order");
    auto rr = simulate({{1, 0, {3}}, {2, 0, {3}}}, {Algorithm::RR, 1, 2});
    require(rr.contextSwitches == 3 && rr.schedule[2].pid == 1 && rr.schedule[1].endTime == 4,
            "round robin quantum");
    auto idle = simulate({{1, 1000000, {1, 20, 1}}}, {Algorithm::MLFQ, 2, 2, 5});
    require(idle.makespan == 1000022 && idle.busyTicks == 2, "idle jump");
    rejects([] { simulate({{1, 0, {2, 3}}}, {}); });
    rejects([] { simulate({{1, 0, {0}}}, {}); });
    rejects([] { simulate({{1, 0, {1}}}, {Algorithm::RR, 1, 0}); });
}

// Every CPU burst must run exactly once across all cores, even after preemption.
void workloads()
{
    using namespace cpu;
    for (int i = 1; i <= 5; i++) {
        auto input = loadWorkload("examples/workloads/process" + std::to_string(i) + ".txt");
        for (auto policy :
             {Algorithm::FIFO, Algorithm::SJF, Algorithm::STCF, Algorithm::RR, Algorithm::MLFQ})
            for (int cores = 1; cores <= 4; cores++) {
                auto r = simulate(input, {policy, cores, 2, 10});
                std::vector<int> ends(cores), duration(input.size());
                std::vector<std::vector<bool>> used(input.size(), std::vector<bool>(r.makespan));
                for (auto e : r.schedule) {
                    require(e.startTime >= ends.at(e.cpu) && e.endTime > e.startTime,
                            "core overlap");
                    ends[e.cpu] = e.endTime;
                    int k = e.pid - 1;
                    for (int t = e.startTime; t < e.endTime; t++) {
                        require(!used.at(k).at(t), "same PID on multiple cores");
                        used[k][t] = true;
                        duration[k]++;
                    }
                }
                for (size_t k = 0; k < input.size(); k++) {
                    int expected = 0;
                    for (size_t j = 0; j < input[k].bursts.size(); j += 2)
                        expected += input[k].bursts[j];
                    const auto &p = r.finishedProcesses.at(k);
                    require(duration[k] == expected && p.finished && p.waitingTime >= 0 &&
                                p.responseTime >= 0,
                            "missing CPU time");
                }
                require(r.utilization > 0 && r.utilization <= 1, "utilization");
            }
    }
}

// Compare the classic FIFO anomaly and four independent replacement policies.
void replacement()
{
    using namespace memory;
    Config c;
    c.frames = 3;
    auto faults = [&](Policy p) {
        c.policy = p;
        return simulateFile("examples/belady.csv", c);
    };
    require(faults(Policy::FIFO).faults == 9, "FIFO 3");
    require(faults(Policy::Optimal).faults == 7, "optimal");
    require(faults(Policy::LRU).faults == 10, "LRU");
    auto baseline = faults(Policy::Random);
    require(baseline.frameHash == 874214202759461ULL, "portable random victim sequence");
    require(faults(Policy::Random).frameHash == baseline.frameHash, "seed");
    c.frames = 4;
    require(faults(Policy::FIFO).faults == 10, "FIFO 4");
}

// Exercise TLB invalidation, page offsets and configurable walk costs.
void translations()
{
    using namespace memory;
    Config c;
    c.frames = 1;
    c.diskCycles = 100;
    auto r = simulate({0, 1, 4096, 0}, c);
    require(r.hits == 1 && r.misses == 3 && r.faults == 3 && r.evictions == 2 && r.cycles == 1604,
            "stale TLB");
    c.frames = 3;
    c.tlbEntries = 2;
    r = simulate({0, 4096, 0, 8192, 4096}, c);
    require(r.hits == 1 && r.faults == 3 && !r.evictions, "TLB recency");
    c.levels = 2;
    c.pageSize = 1024;
    c.tlbEntries = 0;
    std::vector<uint32_t> physical;
    r = simulate({0xffffffffu, 5, 0xffffffffu}, c,
                 [&](const Translation &t) { physical.push_back(t.physical); });
    require(physical == std::vector<uint32_t>{1023, 1029, 1023} && !r.hits && !r.misses &&
                r.cycles == 1800,
            "two-level bypass");
    c.pageSize = 3000;
    rejects([&] { simulate({0}, c); });
    c.pageSize = 4096;
    c.frames = 0;
    rejects([&] { simulate({0}, c); });
}

int main()
try {
    schedulerCases();
    workloads();
    replacement();
    translations();
    std::cout << "Passed scheduler cases, 100 workload configurations, page replacement and "
                 "address translation.\n";
} catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}
