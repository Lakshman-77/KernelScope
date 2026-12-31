#include "kernelscope/scheduler.hpp"
#include "system_internal.hpp"
#include <limits>
#include <queue>
#include <stdexcept>
#include <unordered_set>

#include <array>
#include <chrono>
#include <deque>

#include <algorithm>

namespace kernelscope::cpu
{

namespace
{

struct CPUState {
    Process *current = nullptr;
    int sliceUsed = 0;
    int entryStart = -1;
    int entryBurstNumber = -1;
    int dispatchLevel = -1;
};

// Record a half-open execution interval before releasing the core.
void closeEntry(CPUState &cpu, int cpuIndex, int endTime, std::vector<ScheduleEntry> &schedule)
{
    schedule.push_back({cpuIndex, cpu.current->pid, cpu.entryBurstNumber, cpu.entryStart, endTime});
    cpu.current = nullptr;
    cpu.sliceUsed = 0;
    cpu.entryStart = -1;
    cpu.entryBurstNumber = -1;
    cpu.dispatchLevel = -1;
}

// A completed CPU burst either starts I/O or finishes the process.
bool advancePastCPUBurst(Process &p, int currentTime)
{
    int nextIndex = p.burstIndex + 1;

    if (nextIndex >= static_cast<int>(p.bursts.size())) {

        p.finished = true;
        p.completionTime = currentTime;
        p.turnaroundTime = p.completionTime - p.arrivalTime;
        return false;
    }

    p.burstIndex = nextIndex;
    p.remaining = p.bursts[nextIndex];
    p.ioReadyTime = currentTime + p.remaining;
    return true;
}

void advancePastIOBurst(Process &p)
{
    int nextIndex = p.burstIndex + 1;

    p.burstIndex = nextIndex;
    p.remaining = p.bursts[nextIndex];
    p.ioReadyTime = -1;
}

} // namespace

SimResult simulate(std::vector<Process> processes, const SimParams &params)
{
    return run(std::move(processes), params, nullptr);
}

SimResult run(std::vector<Process> processes, const SimParams &params, system::Machine *machine)
{
    SimResult result;
    long long nextSequence = 0;
    if (params.numCPUs < 1 || params.numCPUs > 1024 || params.quantum < 1 ||
        params.boostInterval < 0)
        throw std::invalid_argument(
            "expected 1-1024 cores, positive quantum and nonnegative boost");
    std::unordered_set<int> seen;
    long long sum = 0, last = 0;
    for (auto &p : processes) {
        if (p.pid <= 0 || !seen.insert(p.pid).second || p.arrivalTime < 0 ||
            p.bursts.size() % 2 == 0)
            throw std::invalid_argument("invalid process id, arrival or burst sequence");
        last = std::max(last, static_cast<long long>(p.arrivalTime));
        for (int duration : p.bursts) {
            if (duration <= 0) throw std::invalid_argument("burst lengths must be positive");
            sum += duration;
        }
        p = Process{p.pid, p.arrivalTime, std::move(p.bursts)};
        p.remaining = p.bursts.front();
    }
    if (last + sum >= std::numeric_limits<int>::max())
        throw std::overflow_error("workload exceeds clock range");

    if (processes.empty()) return result;

    const int numCPUs = params.numCPUs;
    const bool isMLFQ = (params.algorithm == Algorithm::MLFQ);
    const bool isSJF = (params.algorithm == Algorithm::SJF);
    const bool isSTCF = (params.algorithm == Algorithm::STCF);
    const int mlfqQuantum = params.quantum;

    std::vector<CPUState> cpus(numCPUs);

    std::deque<Process *> readyQueue;
    // Break ties in shortest-job policies by ready-queue insertion order.
    struct ReadyEntry {
        Process *p;
        long long sequence;
    };

    struct Compare {
        bool operator()(const ReadyEntry &a, const ReadyEntry &b) const
        {
            if (a.p->remaining != b.p->remaining) {
                return a.p->remaining > b.p->remaining;
            }

            return a.sequence > b.sequence;
        }
    };

    std::priority_queue<ReadyEntry, std::vector<ReadyEntry>, Compare> priorityQueue;
    std::array<std::deque<Process *>, 3> mlfqQueues;

    auto pushReady = [&](Process *p) {
        if (isMLFQ)
            mlfqQueues[p->mlfqLevel].push_back(p);
        else if (isSJF || isSTCF)
            priorityQueue.push({p, nextSequence++});
        else
            readyQueue.push_back(p);
    };

    auto readyEmpty = [&]() -> bool {
        if (isMLFQ) {
            for (auto &q : mlfqQueues)
                if (!q.empty()) return false;
            return true;
        } else if (isSJF || isSTCF) {
            return priorityQueue.empty();
        }
        return readyQueue.empty();
    };

    auto popReady = [&](int &levelOut) -> Process * {
        if (isMLFQ) {
            for (int lvl = 0; lvl < 3; ++lvl) {
                if (!mlfqQueues[lvl].empty()) {
                    Process *p = mlfqQueues[lvl].front();
                    mlfqQueues[lvl].pop_front();
                    levelOut = lvl;
                    return p;
                }
            }
            return nullptr;
        }
        levelOut = -1;
        if (isSJF || isSTCF) {
            ReadyEntry entry = priorityQueue.top();
            priorityQueue.pop();

            Process *p = entry.p;
            return p;
        }
        Process *p = readyQueue.front();
        readyQueue.pop_front();
        return p;
    };

    int finishedCount = 0;
    const int total = static_cast<int>(processes.size());
    int lastBoostTime = 0;

    auto start = std::chrono::steady_clock::now();

    // Resolve I/O completions before arrivals at the same tick.
    for (int currentTime = 0; finishedCount < total; ++currentTime) {

        for (auto &p : processes) {
            if (machine && machine->wake(p.pid) == currentTime) {
                machine->complete(p.pid, currentTime);
                pushReady(&p);
            }
            if (!p.finished && p.ioReadyTime == currentTime) {
                if (machine) machine->log(currentTime, -1, p.pid, "io-ready");
                advancePastIOBurst(p);
                pushReady(&p);
            }
        }

        for (auto &p : processes) {
            if (!p.inSystem && p.arrivalTime == currentTime) {
                if (machine) machine->log(currentTime, -1, p.pid, "arrive");
                p.inSystem = true;
                p.mlfqLevel = 0;
                pushReady(&p);
            }
        }

        auto dispatch = [&](CPUState &cpu) {
            int level = -1;
            auto *p = popReady(level);
            cpu = {p, 0, currentTime, p->cpuBurstNumber(), level};
            if (machine) machine->dispatch(int(&cpu - cpus.data()), p->pid, currentTime);
        };

        // Boost ready and running processes without resetting their slices.
        if (isMLFQ && params.boostInterval > 0 && currentTime > 0 &&
            (currentTime - lastBoostTime) == params.boostInterval) {
            if (machine) machine->log(currentTime, -1, -1, "boost");
            for (int lvl = 1; lvl < 3; ++lvl) {
                for (auto *p : mlfqQueues[lvl]) {
                    p->mlfqLevel = 0;
                    mlfqQueues[0].push_back(p);
                }
                mlfqQueues[lvl].clear();
            }

            for (auto &cpu : cpus) {
                if (cpu.current != nullptr) {
                    cpu.current->mlfqLevel = 0;
                    cpu.dispatchLevel = 0;
                }
            }
            lastBoostTime = currentTime;
        }

        for (auto &cpu : cpus) {
            if (!cpu.current && !readyEmpty()) dispatch(cpu);
        }

        // STCF only preempts a busy core for a strictly shorter burst.
        while (isSTCF && !priorityQueue.empty()) {
            int victim = -1;
            for (int i = 0; i < numCPUs; ++i) {
                if (machine && machine->locked(i, currentTime)) continue;
                if (victim < 0 || cpus[i].current->remaining > cpus[victim].current->remaining)
                    victim = i;
            }
            if (victim < 0) break;
            auto &longest = cpus[victim];
            auto *running = longest.current;
            if (priorityQueue.top().p->remaining >= running->remaining) break;
            if (machine) {
                machine->log(currentTime, victim, running->pid, "preempt");
                machine->release(victim, running->pid, currentTime);
            }
            closeEntry(longest, victim, currentTime, result.schedule);
            pushReady(running);
            dispatch(longest);
        }

        // Skip intervals with no runnable process.
        if (readyEmpty() &&
            std::none_of(cpus.begin(), cpus.end(), [](auto &c) { return c.current; })) {
            int next = std::numeric_limits<int>::max();
            for (const auto &p : processes) {
                if (machine && machine->wake(p.pid) > currentTime)
                    next = std::min(next, machine->wake(p.pid));
                if (!p.inSystem) next = std::min(next, p.arrivalTime);
                if (p.ioReadyTime > currentTime) next = std::min(next, p.ioReadyTime);
            }
            if (next == std::numeric_limits<int>::max())
                throw std::logic_error("unfinished workload has no next event");
            if (isMLFQ && params.boostInterval)
                lastBoostTime = (next - 1) / params.boostInterval * params.boostInterval;
            currentTime = next - 1;
            continue;
        }

        for (int c = 0; c < numCPUs; ++c) {
            CPUState &cpu = cpus[c];
            if (cpu.current == nullptr) continue;

            if (cpu.current->firstRun < 0) cpu.current->firstRun = currentTime;
            if (machine) {
                const int pid = cpu.current->pid;
                auto action = machine->step(c, pid, currentTime);
                if (action == system::Machine::Action::Block) {
                    machine->release(c, pid, currentTime + 1);
                    closeEntry(cpu, c, currentTime + 1, result.schedule);
                    continue;
                }
                if (action == system::Machine::Action::Stall) continue;
            }
            ++result.busyTicks;
            cpu.current->remaining -= 1;
            cpu.sliceUsed += 1;

            int nowTime = currentTime + 1;

            if (cpu.current->remaining == 0) {

                Process *p = cpu.current;
                bool wentToIO = advancePastCPUBurst(*p, nowTime);
                closeEntry(cpu, c, nowTime, result.schedule);

                if (machine) {
                    machine->release(c, p->pid, nowTime);
                    machine->post(nowTime, c, p->pid, wentToIO ? "io-block" : "finish", -1,
                                  wentToIO ? p->remaining : 0);
                }
                if (!wentToIO) ++finishedCount;
            } else if (params.algorithm == Algorithm::RR && cpu.sliceUsed == params.quantum) {
                Process *p = cpu.current;
                if (machine) {
                    machine->release(c, p->pid, nowTime);
                    machine->post(nowTime, c, p->pid, "quantum");
                }
                closeEntry(cpu, c, nowTime, result.schedule);
                readyQueue.push_back(p);
            } else if (isMLFQ && cpu.sliceUsed == mlfqQuantum) {
                Process *p = cpu.current;
                if (machine) {
                    machine->release(c, p->pid, nowTime);
                    machine->post(nowTime, c, p->pid, "quantum");
                }
                int fromLevel = cpu.dispatchLevel;
                closeEntry(cpu, c, nowTime, result.schedule);

                int newLevel = std::min(fromLevel + 1, 2);
                p->mlfqLevel = newLevel;
                mlfqQueues[newLevel].push_back(p);
            }
        }
        if (machine) machine->flush();
    }

    auto end = std::chrono::steady_clock::now();
    result.simRuntimeMs = std::chrono::duration<double, std::milli>(end - start).count();

    std::sort(result.schedule.begin(), result.schedule.end(),
              [](const ScheduleEntry &a, const ScheduleEntry &b) {
                  if (a.cpu != b.cpu) return a.cpu < b.cpu;
                  return a.startTime < b.startTime;
              });

    // Coalesce adjacent slices of the same CPU burst.
    std::vector<ScheduleEntry> merged;
    for (const auto &e : result.schedule) {
        if (!merged.empty() && merged.back().cpu == e.cpu && merged.back().pid == e.pid &&
            merged.back().burstNumber == e.burstNumber && merged.back().endTime == e.startTime) {
            merged.back().endTime = e.endTime;
        } else {
            merged.push_back(e);
        }
    }
    result.schedule = std::move(merged);

    double totalTurnaround = 0;
    int maxTurnaround = 0;
    int makespan = 0;

    for (auto &p : processes) {
        p.responseTime = p.firstRun - p.arrivalTime;
        p.waitingTime = p.turnaroundTime;
        for (int burst : p.bursts)
            p.waitingTime -= burst;
        result.avgWaiting += p.waitingTime;
        result.avgResponse += p.responseTime;
        totalTurnaround += p.turnaroundTime;
        maxTurnaround = std::max(maxTurnaround, p.turnaroundTime);
        makespan = std::max(makespan, p.completionTime);
    }

    result.avgTurnaround = totalTurnaround / total;
    result.maxTurnaround = maxTurnaround;
    result.makespan = makespan;
    result.avgWaiting /= total;
    result.avgResponse /= total;
    result.throughput = double(total) / makespan;
    result.utilization = double(result.busyTicks) / (double(makespan) * numCPUs);
    // Count only back-to-back switches between different processes.
    int lastCpu = -1, lastPid = -1, lastEnd = -1;
    for (const auto &e : result.schedule) {
        if (e.cpu == lastCpu && e.startTime == lastEnd && e.pid != lastPid)
            ++result.contextSwitches;
        lastCpu = e.cpu;
        lastPid = e.pid;
        lastEnd = e.endTime;
    }
    result.finishedProcesses = std::move(processes);
    if (machine) machine->summarize(result);

    return result;
}

} // namespace kernelscope::cpu
