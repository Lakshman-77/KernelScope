#include "dashboard_run.hpp"
#include "options.hpp"
#include <set>
#include <sstream>

using namespace std;
using namespace options;

// Decode only numeric burst rows and reuse the CLI workload parser.
static vector<kernelscope::cpu::Process> customJobs(string rows)
{
    if (rows.empty() || rows.size() > 2800 ||
        rows.find_first_not_of("0123456789._") != string::npos)
        throw invalid_argument("Expected arrival and alternating CPU / I/O bursts");
    replace(rows.begin(), rows.end(), '.', ' ');
    istringstream encoded(rows);
    string row;
    stringstream file;
    while (getline(encoded, row, '_'))
        file << row << " -1\n";
    auto jobs = kernelscope::cpu::readWorkload(file, "Custom process");
    if (jobs.size() > 12) throw invalid_argument("Use at most 12 processes");
    long long total = 0;
    for (auto &p : jobs) {
        if (p.arrivalTime > 10000 || p.bursts.size() > 31)
            throw invalid_argument("Use arrival up to 10000 and at most 31 bursts");
        for (int n : p.bursts)
            total += n;
    }
    if (total > 1500) throw invalid_argument("Use at most 1500 total CPU and I/O ticks");
    return jobs;
}

// Sweep requests skip the event stream and return only aggregate statistics.
string simulateRun(string query)
{
    Run r;
    string work = "studio", rows;
    bool compact = false;
    istringstream args(query);
    set<string> seen;
    string item;
    while (getline(args, item, '&')) {
        auto pos = item.find('=');
        string key = item.substr(0, pos);
        if (pos == string::npos || !seen.insert(key).second)
            throw invalid_argument("Invalid parameter");
        auto value = item.substr(pos + 1);
        if (key == "jobs")
            rows = value;
        else if (key == "compact")
            compact = value == "1";
        else if (key == "workload")
            work = value;
        else
            setOption(r, "--" + key, value);
    }
    static const map<string, string> files = {
        {"studio", "studio"},         {"mixed", "mixed"},
        {"contention", "contention"}, {"cpu", "workloads/process1"},
        {"io", "workloads/process3"}, {"long", "workloads/process5"}};
    auto &c = r.config;
    if ((!files.count(work) && work != "custom") || c.cpu.numCPUs > 8 || c.frames > 128 ||
        c.tlbEntries > 128 || c.diskTicks > 100 || c.walkTicks > 10 || c.switchTicks > 20)
        throw invalid_argument("Outside dashboard limits");
    auto jobs = work == "custom"
                    ? customJobs(rows)
                    : kernelscope::cpu::loadWorkload("examples/" + files.at(work) + ".txt");
    auto refs = work == "contention" ? ks::loadStreams("examples/contention.refs")
                                     : ks::generate(jobs, c.seed, r.regions, r.locality);
    ostringstream out;
    out << setprecision(12) << "{\"events\":[";
    bool first = true;
    ks::Observer observe;
    if (!compact)
        observe = [&](auto &e) {
            if (!first) out << ',';
            first = false;
            out << '[' << e.tick << ',' << e.core << ',' << e.pid << ",\"" << e.kind << "\","
                << e.page << ',' << e.duration << ',' << e.frame << ']';
        };
    auto s = ks::simulate(jobs, refs, c, observe);
    auto &a = s.cpu;
    long long ready = 0, io = 0;
    for (auto &p : a.finishedProcesses) {
        ready += p.waitingTime;
        for (size_t i = 1; i < p.bursts.size(); i += 2)
            io += p.bursts[i];
    }
    out << "],\"schedule\":[";
    first = true;
    if (!compact)
        for (auto &e : a.schedule) {
            if (!first) out << ',';
            first = false;
            out << '[' << e.cpu << ',' << e.pid << ',' << e.startTime << ',' << e.endTime << ']';
        }
    out << "],\"jobs\":[";
    first = true;
    if (!compact)
        for (auto &p : a.finishedProcesses) {
            if (!first) out << ',';
            first = false;
            auto &m = s.processes.at(p.pid);
            out << '[' << p.pid << ',' << p.arrivalTime << ',' << p.completionTime << ','
                << p.waitingTime << ',' << p.responseTime << ',' << m.faults << ',' << m.diskWait
                << ',' << m.references << ']';
        }
    out << "],\"metrics\":{\"makespan\":" << a.makespan << ",\"cpu\":" << 100 * a.utilization
        << ",\"faults\":" << s.faults << ",\"tlb\":" << 100 * s.hitRate()
        << ",\"wait\":" << a.avgWaiting << ",\"turnaround\":" << a.avgTurnaround
        << ",\"response\":" << a.avgResponse << ",\"throughput\":" << a.throughput
        << ",\"switches\":" << a.contextSwitches << ",\"walk\":" << s.walkTime
        << ",\"queue\":" << s.queueWait << ",\"disk\":" << s.diskWait
        << ",\"evictions\":" << s.evictions << ",\"references\":" << s.accesses
        << ",\"service\":" << s.diskBusy << ",\"ready\":" << ready << ",\"io\":" << io
        << ",\"switchTime\":" << s.switchTime << ",\"diskPct\":" << 100.0 * s.diskBusy / a.makespan
        << "}}";
    return out.str();
}
