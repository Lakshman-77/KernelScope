#include "system_internal.hpp"
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>

namespace kernelscope::system
{
using namespace std;
using Resident = memory::detail::ResidentSet;

// Each row supplies one process's complete stream of decimal virtual byte addresses.
Streams loadStreams(const string &path)
{
    ifstream input(path);
    if (!input) throw runtime_error("cannot open references: " + path);
    Streams streams;
    string line;
    int n = 0;
    while (getline(input, line)) {
        ++n;
        istringstream row(line.substr(0, line.find('#')));
        if ((row >> ws).eof()) continue;
        auto invalid = [&] {
            throw invalid_argument(path + ":" + to_string(n) +
                                   ": expected a unique PID and 32-bit addresses");
        };
        int pid;
        if (!(row >> pid) || pid <= 0 || streams.count(pid)) invalid();
        auto &values = streams[pid];
        while (!(row >> ws).eof()) {
            long long address;
            if (!(row >> address) || address < 0 || address > UINT32_MAX) invalid();
            values.push_back(uint32_t(address));
        }
        if (values.empty()) invalid();
    }
    if (input.bad()) throw runtime_error("error reading references");
    return streams;
}

static size_t work(const cpu::Process &p)
{
    size_t ticks = 0;
    for (size_t i = 0; i < p.bursts.size(); i += 2) {
        if (p.bursts[i] <= 0 || ticks + size_t(p.bursts[i]) > 10000000)
            throw invalid_argument("expected 1 to 10000000 useful ticks per process");
        ticks += p.bursts[i];
    }
    return ticks;
}

// The generator uses fixed 4 KiB regions even when the simulated page size changes.
Streams generate(const vector<cpu::Process> &jobs, uint32_t seed, uint32_t regions, int locality)
{
    if (!regions || regions > (1u << 20) || locality < 0 || locality > 100)
        throw invalid_argument("regions must be 1-1048576 and locality 0-100");
    Streams out;
    for (const auto &p : jobs) {
        mt19937 rng(seed ^ uint32_t(p.pid) * 2654435761u);
        auto &v = out[p.pid];
        auto n = work(p);
        v.reserve(n);
        uint32_t region = rng() % regions;
        for (size_t i = 0; i < n; i++) {
            if (rng() % 100 >= unsigned(locality)) region = rng() % regions;
            v.push_back(region * 4096u + (rng() % 4096u));
        }
    }
    return out;
}

Machine::Machine(const vector<cpu::Process> &jobs, const Streams &refs, const Config &c,
                 const Observer &obs)
    : config(c), observe(obs)
{
    if (jobs.empty() || jobs.size() != refs.size())
        throw invalid_argument("need one address stream per process");
    if (c.policy == memory::Policy::Optimal)
        throw invalid_argument("optimal requires an offline trace. Use memory mode");
    if (c.cpu.numCPUs < 1 || c.cpu.numCPUs > 1024 || c.diskTicks < 1 || c.switchTicks < 0 ||
        c.walkTicks < 0 || c.levels < 1 || c.levels > 2 || !c.frames || c.frames > (1u << 22) ||
        c.tlbEntries > (1u << 22) || c.pageSize < 1024 || c.pageSize > 65536 ||
        (c.pageSize & (c.pageSize - 1)))
        throw invalid_argument("invalid system configuration");
    cores.resize(c.cpu.numCPUs);
    long long bound = 0, last = 0;
    unordered_map<uint64_t, uint32_t> index;
    for (const auto &p : jobs) {
        auto it = refs.find(p.pid);
        if (it == refs.end() || it->second.size() != work(p) || tasks.count(p.pid))
            throw invalid_argument("P" + to_string(p.pid) +
                                   " needs exactly one reference per CPU tick");
        last = max(last, (long long)p.arrivalTime);
        bound += it->second.size() *
                 (1LL + c.switchTicks * 2LL + c.diskTicks + max(1LL, 1LL * c.levels * c.walkTicks));
        for (size_t i = 1; i < p.bursts.size(); i += 2)
            bound += p.bursts[i];
        if (bound + last >= numeric_limits<int>::max())
            throw overflow_error("workload exceeds clock range");
        // Intern (PID, VPN) pairs so identical virtual addresses never alias across processes.
        auto &task = tasks[p.pid];
        for (auto addr : it->second) {
            uint32_t vpn = addr / c.pageSize;
            auto key = (uint64_t(p.pid) << 32) | vpn;
            auto [entry, created] = index.emplace(key, uint32_t(tags.size()));
            if (created) tags.push_back({p.pid, vpn});
            task.keys.push_back(entry->second);
        }
    }
    memory::Config m;
    m.frames = min<size_t>(c.frames, tags.size());
    m.tlbEntries = min<size_t>(c.tlbEntries, tags.size());
    m.levels = c.levels;
    m.policy = c.policy;
    m.seed = c.seed;
    pages = make_unique<Resident>(m, tags.size());
}

void Machine::log(int now, int core, int pid, const char *kind, int64_t page, int duration,
                  int frame) const
{
    if (observe) observe({now, core, pid, kind, page, duration, frame});
}

// Publish end-of-tick transitions only after every core has issued its events.
void Machine::post(int now, int core, int pid, const char *kind, int64_t page, int duration)
{
    if (observe) pending.push_back({now, core, pid, kind, page, duration});
}

void Machine::flush()
{
    for (const auto &event : pending)
        observe(event);
    pending.clear();
}

void Machine::dispatch(int core, int pid, int now)
{
    auto &c = cores[core];
    c.until = now;
    log(now, core, pid, "dispatch");
    if (c.lastPid != -1 && c.lastPid != pid && c.released == now) {
        c.until += config.switchTicks;
        tasks.at(pid).metrics.switchTime += config.switchTicks;
        result.switchTime += config.switchTicks;
        log(now, core, pid, "switch", -1, config.switchTicks);
    }
}

void Machine::release(int core, int pid, int now)
{
    auto &c = cores[core];
    c.lastPid = pid;
    c.released = now;
}

int Machine::wake(int pid) const { return tasks.at(pid).readyAt; }

// Install pages at disk completion. A buffered response can retire even after a later eviction.
void Machine::complete(int pid, int now)
{
    auto &t = tasks.at(pid);
    auto key = t.keys.at(t.metrics.references - 1);
    uint32_t frame = 0;
    if (auto victim = pages->fill(key, frame)) {
        auto [owner, vpn] = tags[*victim];
        ++result.evictions;
        log(now, -1, owner, "evict", vpn);
    }
    t.readyAt = -1;
    t.buffered = true;
    log(now, -1, pid, "page-ready", tags[key].second, 0, int(frame));
}

// One reference is issued per useful tick. A walk occupies the core, disk I/O releases it.
Machine::Action Machine::step(int core, int pid, int now)
{
    auto &c = cores[core];
    auto &t = tasks.at(pid);
    auto &m = t.metrics;
    if (!c.issued && now < c.until) return Action::Stall;
    if (t.buffered) {
        t.buffered = false;
        log(now, core, pid, "retire", tags[t.keys.at(m.references - 1)].second);
        return Action::Execute;
    }
    if (!c.issued) {
        uint32_t frame = 0, key = t.keys.at(m.references++);
        ++result.accesses;
        auto status = pages->probe(key, frame);
        auto vpn = tags[key].second;
        if (status == Resident::Lookup::Hit) {
            ++result.hits;
            ++m.tlbHits;
            log(now, core, pid, "tlb-hit", vpn);
            return Action::Execute;
        }
        if (config.tlbEntries) ++result.misses;
        c.issued = true;
        c.fault = status == Resident::Lookup::Fault;
        int stall = max(c.fault ? 1 : 0, int(config.levels) * config.walkTicks);
        c.until = now + stall;
        result.walkTime += stall;
        m.walkTime += stall;
        log(now, core, pid, c.fault ? "fault" : "walk", vpn, stall);
    }
    if (!c.fault && now < c.until) return Action::Stall;
    if (c.fault && now + 1 < c.until) return Action::Stall;
    c.issued = false;
    if (!c.fault) {
        log(now, core, pid, "retire", tags[t.keys.at(m.references - 1)].second);
        return Action::Execute;
    }
    c.fault = false;
    ++result.faults;
    ++m.faults;
    int queued = now + 1, start = max(queued, diskFree);
    diskFree = start + config.diskTicks;
    t.readyAt = diskFree;
    m.diskWait += diskFree - queued;
    result.diskWait += diskFree - queued;
    result.queueWait += start - queued;
    result.diskBusy += config.diskTicks;
    post(queued, core, pid, "disk-block", tags[t.keys.at(m.references - 1)].second,
         diskFree - queued);
    return Action::Block;
}

void Machine::summarize(cpu::SimResult &r)
{
    r.avgWaiting = 0;
    for (auto &p : r.finishedProcesses) {
        auto &t = tasks.at(p.pid);
        auto &m = t.metrics;
        p.waitingTime -= m.diskWait + m.walkTime + m.switchTime;
        if (p.waitingTime < 0 || size_t(m.references) != t.keys.size())
            throw logic_error("invalid process accounting");
        r.avgWaiting += p.waitingTime;
        result.processes.emplace(p.pid, m);
    }
    r.avgWaiting /= r.finishedProcesses.size();
}

Result simulate(vector<cpu::Process> jobs, const Streams &refs, const Config &config,
                const Observer &observer)
{
    Machine machine(jobs, refs, config, observer);
    machine.result.cpu = cpu::run(std::move(jobs), config.cpu, &machine);
    return std::move(machine.result);
}
} // namespace kernelscope::system
