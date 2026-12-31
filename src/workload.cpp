#include "kernelscope/scheduler.hpp"
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace kernelscope::cpu
{
// Keep the original arrival, CPU, I/O, CPU, ..., -1 format.
std::vector<Process> loadWorkload(const std::string &filename)
{
    std::ifstream file(filename);
    if (!file) throw std::runtime_error("cannot open workload: " + filename);
    return readWorkload(file, filename);
}

std::vector<Process> readWorkload(std::istream &file, const std::string &filename)
{
    std::vector<Process> processes;
    std::string line;
    int lineNumber = 0;
    while (std::getline(file, line)) {
        ++lineNumber;
        std::stringstream ss(line.substr(0, line.find('#')));
        if ((ss >> std::ws).eof()) continue;
        auto invalid = [&] {
            throw std::runtime_error(filename + ":" + std::to_string(lineNumber) +
                                     ": invalid workload");
        };
        Process p;
        p.pid = int(processes.size()) + 1;
        if (!(ss >> p.arrivalTime) || p.arrivalTime < 0) invalid();
        int value;
        while (ss >> value && value != -1) {
            if (value <= 0) invalid();
            p.bursts.push_back(value);
        }
        if (!ss || p.bursts.size() % 2 == 0 || !(ss >> std::ws).eof()) invalid();
        p.remaining = p.bursts.front();
        processes.push_back(std::move(p));
    }
    if (file.bad() || processes.empty()) throw std::runtime_error("empty or unreadable workload");
    return processes;
}
} // namespace kernelscope::cpu
