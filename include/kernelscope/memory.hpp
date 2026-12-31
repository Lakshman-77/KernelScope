#pragma once
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace kernelscope::memory
{
enum class Policy { LRU, FIFO, Random, Optimal };

struct Config {
    Policy policy = Policy::LRU;
    uint32_t frames = 64, tlbEntries = 128, pageSize = 4096;
    uint32_t levels = 1, seed = 42;
    uint32_t tlbCycles = 1, memoryCycles = 200, diskCycles = 20000000;
};

struct Stats {
    uint64_t accesses = 0, faults = 0, evictions = 0, hits = 0, misses = 0;
    uint64_t cycles = 0, frameHash = 0;
    double faultRate() const { return accesses ? double(faults) / accesses : 0; }
    double hitRate() const { return hits + misses ? double(hits) / (hits + misses) : 0; }
    double averageCycles() const { return accesses ? double(cycles) / accesses : 0; }
};

struct Translation {
    uint32_t address, page, frame, physical;
    bool tlbHit, fault;
    std::optional<uint32_t> evictedPage;
    uint64_t cycles;
};
using Observer = std::function<void(const Translation &)>;

// Online policies stream the input. Optimal needs the complete future reference order.
Stats simulateFile(const std::string &path, const Config &config, const Observer &observe = {});
Stats simulate(const std::vector<uint32_t> &addresses, const Config &config,
               const Observer &observe = {});
} // namespace kernelscope::memory
