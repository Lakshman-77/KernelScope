#pragma once
#include <istream>
#include <string>
#include <vector>
namespace kernelscope::cpu
{
// CPU and I/O bursts alternate, starting and ending on the CPU.
struct Process {
    int pid = 0;
    int arrivalTime = 0;

    std::vector<int> bursts;

    int burstIndex = 0;
    int remaining = 0;
    int ioReadyTime = -1;
    int mlfqLevel = 0;

    bool finished = false;
    bool inSystem = false;

    int completionTime = -1;
    int firstRun = -1, waitingTime = 0, responseTime = 0;
    int turnaroundTime = 0;

    bool isCPUBurst() const { return burstIndex % 2 == 0; }

    int cpuBurstNumber() const { return burstIndex / 2 + 1; }
};

enum class Algorithm { FIFO, SJF, STCF, RR, MLFQ };

struct ScheduleEntry {
    int cpu;
    int pid;
    int burstNumber;
    int startTime;
    int endTime;
};

struct SimResult {
    std::vector<ScheduleEntry> schedule;
    std::vector<Process> finishedProcesses;

    double avgWaiting = 0, avgResponse = 0, utilization = 0, throughput = 0;
    long long busyTicks = 0, contextSwitches = 0;
    double avgTurnaround = 0.0;
    int maxTurnaround = 0;
    int makespan = 0;
    double simRuntimeMs = 0.0;
};

struct SimParams {
    Algorithm algorithm = Algorithm::FIFO;
    int numCPUs = 1;
    int quantum = 2;

    int boostInterval = 0;
};

SimResult simulate(std::vector<Process> processes, const SimParams &params);

std::vector<Process> readWorkload(std::istream &file, const std::string &filename);
std::vector<Process> loadWorkload(const std::string &filename);
} // namespace kernelscope::cpu