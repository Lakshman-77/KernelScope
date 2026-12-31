#pragma once
#include <cstdint>
#include <vector>
namespace kernelscope::memory
{
// A direct VPN index and linked slot indices keep lookups and LRU updates constant time.
class FastTLB
{
  private:
    int N;

    std::vector<uint32_t> vpn_;
    std::vector<uint32_t> frame_;
    std::vector<int> prev_, next_;
    int head = -1, tail = -1;
    int count = 0;
    std::vector<int> freeStack;
    int freeTop = 0;

    std::vector<int> slotOf;

    void unlink(int s)
    {
        if (prev_[s] != -1)
            next_[prev_[s]] = next_[s];
        else
            head = next_[s];
        if (next_[s] != -1)
            prev_[next_[s]] = prev_[s];
        else
            tail = prev_[s];
    }

    void pushFront(int s)
    {
        prev_[s] = -1;
        next_[s] = head;
        if (head != -1) prev_[head] = s;
        head = s;
        if (tail == -1) tail = s;
    }

  public:
    uint64_t hits = 0;
    uint64_t misses = 0;

    FastTLB(int capacity, uint32_t pages)
        : N(capacity), vpn_(N), frame_(N), prev_(N), next_(N), freeStack(N),
          slotOf(N ? pages : 0, -1)
    {
    }

    bool lookup(uint32_t vpn, uint32_t &frame)
    {
        if (!N) return false;
        int s = slotOf[vpn];
        if (s < 0) {
            misses++;
            return false;
        }

        frame = frame_[s];
        if (s != head) {
            unlink(s);
            pushFront(s);
        }
        hits++;
        return true;
    }

    void insert(uint32_t vpn, uint32_t frame)
    {
        if (!N) return;
        int s = slotOf[vpn];
        if (s >= 0) {
            frame_[s] = frame;
            if (s != head) {
                unlink(s);
                pushFront(s);
            }
            return;
        }

        if (freeTop > 0)
            s = freeStack[--freeTop];
        else if (count < N)
            s = count++;
        else {
            s = tail;
            slotOf[vpn_[s]] = -1;
            unlink(s);
        }

        vpn_[s] = vpn;
        frame_[s] = frame;
        slotOf[vpn] = (int)s;
        pushFront(s);
    }

    // Eviction must invalidate the translation before the frame is reused.
    void invalidate(uint32_t vpn)
    {
        if (!N) return;
        int s = slotOf[vpn];
        if (s < 0) return;
        unlink(s);
        slotOf[vpn] = -1;
        freeStack[freeTop++] = s;
    }

    uint64_t totalAccesses() const { return hits + misses; }

    double hitRate() const
    {
        if (totalAccesses() == 0) return 0.0;
        return (double)hits / (double)totalAccesses();
    }
};

} // namespace kernelscope::memory
