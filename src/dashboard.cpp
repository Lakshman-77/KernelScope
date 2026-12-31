#include "options.hpp"
#include <arpa/inet.h>
#include <csignal>
#include <fstream>
#include <set>
#include <sstream>
#include <unistd.h>

using namespace std;
using namespace options;

// Decode only numeric burst rows and reuse the CLI workload parser.
vector<kernelscope::cpu::Process> customJobs(string rows)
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

// Serve local assets and simulation data without exposing filesystem paths.
void serve(int fd, int port)
{
    timeval timeout{2, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
    string req;
    char buf[2048];
    while (req.find("\r\n\r\n") == string::npos) {
        auto n = recv(fd, buf, sizeof(buf), 0);
        if (n <= 0 || req.size() > 8192) return;
        req.append(buf, n);
    }
    istringstream input(req);
    string verb, path, status = "200 OK", type = "text/plain", data;
    input >> verb >> path;
    if (verb != "GET" ||
        req.find("\r\nHost: 127.0.0.1:" + to_string(port) + "\r\n") == string::npos)
        return;
    try {
        if (path.rfind("/run?", 0) == 0) {
            type = "application/json";
            data = simulateRun(path.substr(5));
        } else if (path == "/" || path == "/style.css" || path == "/app.js" || path == "/lab.js" ||
                   path == "/lab.css") {
            type = path == "/"                                    ? "text/html"
                   : (path == "/style.css" || path == "/lab.css") ? "text/css"
                                                                  : "text/javascript";
            ifstream file("dashboard" + (path == "/" ? string("/index.html") : path));
            if (!file) throw runtime_error("Start the dashboard from the KernelScope project root");
            data.assign(istreambuf_iterator<char>(file), {});
        } else
            status = "404 Not Found";
    } catch (const exception &e) {
        type = "text/plain";
        status = "400 Bad Request";
        data = e.what();
    }
    auto response =
        "HTTP/1.1 " + status + "\r\nContent-Type: " + type +
        "; charset=utf-8\r\nCache-Control: no-store\r\nX-Content-Type-Options: "
        "nosniff\r\nContent-Security-Policy: default-src 'self'; style-src 'self' 'unsafe-inline'; "
        "frame-ancestors 'none'\r\nConnection: close\r\nContent-Length: " +
        to_string(data.size()) + "\r\n\r\n" + data;
    for (size_t sent = 0; sent < response.size();) {
        auto n = send(fd, response.data() + sent, response.size() - sent, 0);
        if (n <= 0) break;
        sent += n;
    }
}

int main(int argc, char **argv)
try {
    int port = argc > 1 ? parseNumber(argv[1]) : 8842;
    if (port < 1024 || port > 65535) throw invalid_argument("Choose port 1024-65535");
    signal(SIGPIPE, SIG_IGN);
    int server = socket(AF_INET, SOCK_STREAM, 0), one = 1;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);
    setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    if (::bind(server, (sockaddr *)&addr, sizeof(addr)) || listen(server, 12))
        throw runtime_error("Cannot listen. Try ./build/dashboard 8843");
    cout << "KernelScope   http://127.0.0.1:" << port << "   Ctrl+C to stop" << endl;
    while (true) {
        int fd = accept(server, nullptr, nullptr);
        if (fd < 0) continue;
        serve(fd, port);
        close(fd);
    }
} catch (const exception &e) {
    cerr << e.what() << '\n';
    return 1;
}
