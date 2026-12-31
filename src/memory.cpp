#include "kernelscope/memory.hpp"
#include "resident.hpp"
#include "trace.hpp"
#include <algorithm>
#include <limits>
#include <list>
#include <queue>
#include <random>
#include <stdexcept>

namespace kernelscope::memory
{
namespace
{
using namespace std;

uint32_t validate(const Config &c)
{
    if (c.pageSize < 1024 || c.pageSize > 65536 || (c.pageSize & (c.pageSize - 1)))
        throw invalid_argument("page size must be a power of two from 1024 to 65536 bytes");
    auto pages = uint32_t((1ULL << 32) / c.pageSize);
    if (!c.frames || c.frames > pages || c.tlbEntries > pages)
        throw invalid_argument("invalid frame or TLB count for 32-bit addresses");
    if (c.levels != 1 && c.levels != 2) throw invalid_argument("levels must be 1 or 2");
    return pages;
}

class Memory
{
    Config config;
    detail::ResidentSet pages;
    Stats result;

  public:
    Memory(const Config &c, uint32_t count) : config(c), pages(c, count) {}
    void access(uint32_t address, const Observer &observe, size_t nextUse = 0)
    {
        uint32_t vpn = address / config.pageSize, frame = 0;
        auto status = pages.probe(vpn, frame, nextUse);
        bool hit = status == detail::ResidentSet::Lookup::Hit;
        bool fault = status == detail::ResidentSet::Lookup::Fault;
        optional<uint32_t> evicted;
        uint64_t cycles = config.memoryCycles;
        if (config.tlbEntries) cycles += config.tlbCycles;
        if (!hit) cycles += uint64_t(config.levels) * config.memoryCycles;
        if (fault) {
            ++result.faults;
            evicted = pages.fill(vpn, frame, nextUse);
            if (evicted) {
                ++result.evictions;
                cycles += config.diskCycles;
            }
        }
        if (cycles > numeric_limits<uint64_t>::max() - result.cycles)
            throw overflow_error("cycle counter overflow");
        result.cycles += cycles;
        ++result.accesses;
        result.frameHash = result.frameHash * 31ULL + frame;
        if (observe)
            observe({address, vpn, frame, frame * config.pageSize + address % config.pageSize, hit,
                     fault, evicted, cycles});
    }
    Stats stats() const
    {
        Stats s = result;
        s.hits = pages.hits();
        s.misses = pages.misses();
        return s;
    }
};
} // namespace

// Precompute next references in one reverse pass instead of rescanning the trace per victim.
Stats simulate(const std::vector<uint32_t> &addresses, const Config &c, const Observer &observe)
{
    auto pages = validate(c);
    Memory memory(c, pages);
    if (c.policy == Policy::Optimal) {
        std::vector<size_t> next(addresses.size(), addresses.size());
        std::vector<size_t> last(pages, addresses.size());
        for (size_t i = addresses.size(); i-- > 0;) {
            auto &pos = last[addresses[i] / c.pageSize];
            next[i] = pos;
            pos = i;
        }
        for (size_t i = 0; i < addresses.size(); i++)
            memory.access(addresses[i], observe, next[i]);
    } else
        for (auto address : addresses)
            memory.access(address, observe);
    return memory.stats();
}

Stats simulateFile(const std::string &path, const Config &c, const Observer &observe)
{
    auto pages = validate(c);
    TraceReader reader(path.c_str());
    uint32_t address;
    if (!reader.next(address)) throw std::runtime_error("trace contains no addresses");
    if (c.policy == Policy::Optimal) {
        std::vector<uint32_t> addresses;
        do {
            addresses.push_back(address);
        } while (reader.next(address));
        return simulate(addresses, c, observe);
    }
    Memory memory(c, pages);
    do {
        memory.access(address, observe);
    } while (reader.next(address));
    return memory.stats();
}
} // namespace kernelscope::memory
