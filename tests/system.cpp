#include "kernelscope/system.hpp"
#include <iostream>
#include <numeric>
#include <stdexcept>
namespace sys = kernelscope::system;
using namespace kernelscope;
using namespace std;

void check(bool ok)
{
    if (!ok) throw logic_error("integrated simulation check failed");
}

template <class F> void invalid(F fn)
{
    try {
        fn();
    } catch (const invalid_argument &) {
        return;
    }
    throw logic_error("accepted invalid input");
}

int main()
{
    // A cold page blocks once, then the two repeated accesses hit.
    vector<cpu::Process> jobs = {{1, 0, {3}}};
    sys::Streams refs = {{1, {0, 0, 0}}};
    sys::Config c;
    c.diskTicks = 3;
    auto a = sys::simulate(jobs, refs, c);
    check(a.cpu.makespan == 7 && a.faults == 1 && a.hits == 2 && a.cpu.avgWaiting == 0);
    c.tlbEntries = 0;
    auto bypass = sys::simulate(jobs, refs, c);
    check(bypass.cpu.makespan == 9 && bypass.hits + bypass.misses == 0 && bypass.walkTime == 3);
    c.levels = 2;
    check(sys::simulate(jobs, refs, c).cpu.makespan == 12);
    invalid([&] { sys::simulate(jobs, {{1, {0}}}, c); });
    c.policy = memory::Policy::Optimal;
    invalid([&] { sys::simulate(jobs, refs, c); });
    c = {};
    c.frames = 0;
    invalid([&] { sys::simulate(jobs, refs, c); });

    // Two private pages with the same address compete for a single disk and frame.
    c.frames = 1;
    c.cpu.numCPUs = 2;
    c.diskTicks = 3;
    auto b = sys::simulate({{1, 0, {1}}, {2, 0, {1}}}, {{1, {0}}, {2, {0}}}, c);
    check(b.faults == 2 && b.evictions == 1 && b.queueWait == 3 && b.diskBusy == 6 &&
          b.diskWait == 9 && b.cpu.makespan == 8);

    // Hold the address streams fixed while changing interleaving and capacity.
    jobs = cpu::loadWorkload("examples/contention.txt");
    refs = sys::loadStreams("examples/contention.refs");
    c.cpu.numCPUs = 1;
    c.frames = 4;
    c.tlbEntries = 8;
    auto fcfs = sys::simulate(jobs, refs, c);
    c.cpu.algorithm = cpu::Algorithm::RR;
    auto rr = sys::simulate(jobs, refs, c);
    c.frames = 6;
    auto larger = sys::simulate(jobs, refs, c);
    check(fcfs.faults == 9 && rr.faults == 13 && larger.faults == 6);
    check(rr.cpu.makespan == 53 && larger.cpu.makespan == 45 &&
          rr.cpu.contextSwitches != larger.cpu.contextSwitches);

    // Reconcile core occupancy and each process's lifetime across policies.
    jobs = cpu::loadWorkload("examples/workloads/process5.txt");
    refs = sys::generate(jobs, 42, 8, 70);
    check(refs == sys::generate(jobs, 42, 8, 70));
    c.cpu.boostInterval = 10;
    c.switchTicks = 2;
    for (auto alg : {cpu::Algorithm::FIFO, cpu::Algorithm::SJF, cpu::Algorithm::STCF,
                     cpu::Algorithm::RR, cpu::Algorithm::MLFQ})
        for (auto pol : {memory::Policy::FIFO, memory::Policy::LRU, memory::Policy::Random})
            for (int cores : {1, 2, 4})
                for (int frames : {1, 4, 64}) {
                    c.cpu.algorithm = alg;
                    c.policy = pol;
                    c.cpu.numCPUs = cores;
                    c.frames = frames;
                    int last = -1, loads = 0;
                    auto r = sys::simulate(jobs, refs, c, [&](const sys::Event &e) {
                        check(e.tick >= last);
                        last = e.tick;
                        if (e.kind == "page-ready") {
                            check(e.frame >= 0 && e.frame < frames);
                            ++loads;
                        }
                    });
                    check(loads == r.faults);
                    check(last == r.cpu.makespan && r.cpu.busyTicks == r.accesses &&
                          r.hits + r.misses == r.accesses);
                    check(r.diskBusy == r.faults * c.diskTicks &&
                          r.diskWait == r.diskBusy + r.queueWait);
                    check(r.switchTime == r.cpu.contextSwitches * c.switchTicks);
                    long long occupied = 0;
                    for (auto &e : r.cpu.schedule)
                        occupied += e.endTime - e.startTime;
                    check(occupied == r.cpu.busyTicks + r.walkTime + r.switchTime);
                    for (auto &p : r.cpu.finishedProcesses) {
                        auto &m = r.processes.at(p.pid);
                        check(p.turnaroundTime == accumulate(p.bursts.begin(), p.bursts.end(), 0) +
                                                      p.waitingTime + m.diskWait + m.walkTime +
                                                      m.switchTime);
                    }
                }
    cout << "Integrated timing, isolation, event order and 135 accounting cases passed\n";
}
