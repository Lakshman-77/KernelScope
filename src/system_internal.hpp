#pragma once
#include "kernelscope/system.hpp"
#include "resident.hpp"
#include <memory>
#include <unordered_map>

namespace kernelscope::system
{
struct Task {
    std::vector<uint32_t> keys;
    int readyAt = -1;
    bool buffered = false;
    ProcessMetrics metrics;
};

struct Core {
    int lastPid = -1, released = -1, until = 0;
    bool issued = false, fault = false;
    bool locked(int now) const { return issued || until >= now; }
};

class Machine
{
    const Config &config;
    Observer observe;
    std::unordered_map<int, Task> tasks;
    std::vector<std::pair<int, uint32_t>> tags;
    std::unique_ptr<memory::detail::ResidentSet> pages;
    std::vector<Core> cores;
    std::vector<Event> pending;
    int diskFree = 0;

  public:
    Result result;
    Machine(const std::vector<cpu::Process> &, const Streams &, const Config &, const Observer &);
    void log(int now, int core, int pid, const char *kind, int64_t page = -1, int duration = 0,
             int frame = -1) const;
    void post(int now, int core, int pid, const char *kind, int64_t page = -1, int duration = 0);
    void flush();
    void dispatch(int core, int pid, int now);
    void release(int core, int pid, int now);
    bool locked(int core, int now) const { return cores[core].locked(now); }
    int wake(int pid) const;
    void complete(int pid, int now);
    enum class Action { Stall, Block, Execute };
    Action step(int core, int pid, int now);
    void summarize(cpu::SimResult &r);
};
} // namespace kernelscope::system
namespace kernelscope::cpu
{
SimResult run(std::vector<Process> jobs, const SimParams &params, system::Machine *machine);
}
