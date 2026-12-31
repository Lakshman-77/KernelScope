#pragma once
#include "kernelscope/system.hpp"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <iomanip>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>

namespace options
{

using namespace std;
namespace ks = kernelscope::system;
using Algorithm = kernelscope::cpu::Algorithm;
using Policy = kernelscope::memory::Policy;

const map<string, Algorithm> algorithms = {{"fcfs", Algorithm::FIFO},
                                           {"sjf", Algorithm::SJF},
                                           {"stcf", Algorithm::STCF},
                                           {"rr", Algorithm::RR},
                                           {"mlfq", Algorithm::MLFQ}};
const map<string, Policy> policies = {
    {"lru", Policy::LRU}, {"fifo", Policy::FIFO}, {"random", Policy::Random}};

struct Run {
    ks::Config config;
    string algorithm = "fcfs", policy = "lru", file;
    int regions = 8, locality = 70;
};

inline int parseNumber(const string &text)
{
    int n = 0;
    auto result = from_chars(text.data(), text.data() + text.size(), n);
    if (result.ec != errc{} || result.ptr != text.data() + text.size() || n < 0)
        throw invalid_argument("expected a nonnegative integer: " + text);
    return n;
}

inline void setOption(Run &r, const string &key, string value)
{
    auto &c = r.config;
    if (key == "--algorithm" || key == "--policy") {
        for (auto &ch : value)
            ch = tolower(static_cast<unsigned char>(ch));
        if (key == "--algorithm") {
            if (value == "fifo") value = "fcfs";
            if (!algorithms.count(value)) throw invalid_argument("unknown algorithm: " + value);
            c.cpu.algorithm = algorithms.at(value);
            r.algorithm = value;
        } else {
            if (!policies.count(value))
                throw invalid_argument(
                    "use lru, fifo or random. Optimal requires an offline trace");
            c.policy = policies.at(value);
            r.policy = value;
        }
        return;
    }
    int n = parseNumber(value);
    if (key == "--cores")
        c.cpu.numCPUs = n;
    else if (key == "--quantum")
        c.cpu.quantum = n;
    else if (key == "--boost")
        c.cpu.boostInterval = n;
    else if (key == "--frames")
        c.frames = n;
    else if (key == "--tlb")
        c.tlbEntries = n;
    else if (key == "--page-size")
        c.pageSize = n;
    else if (key == "--levels")
        c.levels = n;
    else if (key == "--disk-ticks")
        c.diskTicks = n;
    else if (key == "--walk-ticks")
        c.walkTicks = n;
    else if (key == "--switch-ticks")
        c.switchTicks = n;
    else if (key == "--seed")
        c.seed = n;
    else if (key == "--regions")
        r.regions = n;
    else if (key == "--locality")
        r.locality = n;
    else
        throw invalid_argument("unknown system option: " + key);
}

} // namespace options
