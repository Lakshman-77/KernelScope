#pragma once
#include "kernelscope/memory.hpp"
#include "tlb.hpp"
#include <algorithm>
#include <list>
#include <queue>
#include <random>
#include <stdexcept>

namespace kernelscope::memory::detail
{
using namespace std;
// A second-level table is allocated only on the first access to its directory entry.
class PageTable
{
    vector<int32_t> flat;
    vector<vector<int32_t>> level1;

  public:
    PageTable(uint32_t pages, uint32_t levels)
    {
        if (levels == 1)
            flat.assign(pages, -1);
        else
            level1.resize((uint64_t(pages) + 1023) / 1024);
    }
    int32_t &operator[](uint32_t vpn)
    {
        if (!flat.empty()) return flat[vpn];
        auto &level2 = level1[vpn >> 10];
        if (level2.empty()) level2.assign(1024, -1);
        return level2[vpn & 0x3ff];
    }
};

class ResidentSet
{
    Config config;
    PageTable page_table;
    FastTLB tlb;
    vector<uint32_t> frames;
    uint32_t next_free_frame = 0;
    list<uint32_t> lru_list;
    vector<list<uint32_t>::iterator> lru_position;
    queue<uint32_t> fifo_queue;
    mt19937 rng;
    vector<size_t> future;
    uint32_t randomMask = 0;

    // Break optimal-policy ties by the lowest frame number, as in the original scan.
    uint32_t victim()
    {
        switch (config.policy) {
        case Policy::LRU: {
            auto frame = lru_list.back();
            lru_list.pop_back();
            return frame;
        }
        case Policy::FIFO: {
            auto frame = fifo_queue.front();
            fifo_queue.pop();
            return frame;
        }
        case Policy::Random: {
            // Use the same unbiased mapping on libc++ and libstdc++.
            if (config.frames == 1) return 0;
            uint32_t frame;
            do {
                frame = rng() & randomMask;
            } while (frame >= config.frames);
            return frame;
        }
        case Policy::Optimal:
            return uint32_t(max_element(future.begin(), future.end()) - future.begin());
        }
        throw logic_error("unknown replacement policy");
    }

  public:
    ResidentSet(const Config &c, uint32_t pages)
        : config(c), page_table(pages, c.levels), tlb(c.tlbEntries, pages), frames(c.frames),
          lru_position(c.policy == Policy::LRU ? c.frames : 0), rng(c.seed),
          future(c.policy == Policy::Optimal ? c.frames : 0)
    {
        if (c.policy == Policy::Random)
            while (randomMask < c.frames - 1)
                randomMask = (randomMask << 1) | 1u;
    }

    enum class Lookup { Hit, Walk, Fault };

    // Probing never installs a missing page. A disk completion can fill it later.
    Lookup probe(uint32_t vpn, uint32_t &frame, size_t nextUse = 0)
    {
        bool cached = tlb.lookup(vpn, frame);
        if (!cached) {
            auto entry = page_table[vpn];
            if (entry < 0) return Lookup::Fault;
            frame = uint32_t(entry);
            tlb.insert(vpn, frame);
        }
        if (config.policy == Policy::LRU)
            lru_list.splice(lru_list.begin(), lru_list, lru_position[frame]);
        if (config.policy == Policy::Optimal) future[frame] = nextUse;
        return cached ? Lookup::Hit : Lookup::Walk;
    }

    // Replacing a frame invalidates the old mapping in both translation structures.
    optional<uint32_t> fill(uint32_t vpn, uint32_t &frame, size_t nextUse = 0)
    {
        optional<uint32_t> evicted;
        if (next_free_frame < config.frames)
            frame = next_free_frame++;
        else {
            frame = victim();
            evicted = frames[frame];
            page_table[*evicted] = -1;
            tlb.invalidate(*evicted);
        }
        page_table[vpn] = frame;
        frames[frame] = vpn;
        if (config.policy == Policy::FIFO) fifo_queue.push(frame);
        if (config.policy == Policy::LRU) {
            lru_list.push_front(frame);
            lru_position[frame] = lru_list.begin();
        }
        if (config.policy == Policy::Optimal) future[frame] = nextUse;
        tlb.insert(vpn, frame);
        return evicted;
    }
    uint64_t hits() const { return tlb.hits; }
    uint64_t misses() const { return tlb.misses; }
};
} // namespace kernelscope::memory::detail
