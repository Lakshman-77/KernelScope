#pragma once
#include "memory.hpp"
#include "scheduler.hpp"
#include <map>

namespace kernelscope::system
{
using Streams = std::map<int, std::vector<uint32_t>>;

struct Config {
    cpu::SimParams cpu;
    memory::Policy policy = memory::Policy::LRU;
    uint32_t frames = 8, tlbEntries = 4, pageSize = 4096, levels = 1, seed = 42;
    int diskTicks = 8, walkTicks = 1, switchTicks = 0;
};

struct ProcessMetrics {
    int references = 0, faults = 0, tlbHits = 0, diskWait = 0, walkTime = 0, switchTime = 0;
};

struct Result {
    cpu::SimResult cpu;
    std::map<int, ProcessMetrics> processes;
    long long accesses = 0, hits = 0, misses = 0, faults = 0, evictions = 0;
    long long diskBusy = 0, diskWait = 0, queueWait = 0, walkTime = 0, switchTime = 0;
    double faultRate() const { return accesses ? double(faults) / accesses : 0; }
    double hitRate() const { return hits + misses ? double(hits) / (hits + misses) : 0; }
};

struct Event {
    int tick, core, pid;
    std::string kind;
    int64_t page = -1;
    int duration = 0, frame = -1;
};
using Observer = std::function<void(const Event &)>;

// Addresses are indexed by useful CPU work, independent of interleaving or blocking.
Streams loadStreams(const std::string &path);
Streams generate(const std::vector<cpu::Process> &jobs, uint32_t seed, uint32_t pages,
                 int locality);
Result simulate(std::vector<cpu::Process> jobs, const Streams &refs, const Config &config,
                const Observer &observe = {});
} // namespace kernelscope::system
