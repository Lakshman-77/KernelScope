#pragma once
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>
namespace kernelscope::memory
{
// Refill a 1 MiB buffer only when the current block is exhausted.
class TraceReader
{
  private:
    FILE *f;
    static const size_t BUF = 1 << 20;
    std::vector<char> buf;
    size_t pos = 0, len = 0;
    bool eof = false;

    int get()
    {
        if (pos == len) {
            if (eof) return -1;
            len = fread(buf.data(), 1, BUF, f);
            pos = 0;
            if (len == 0 && ferror(f)) throw std::runtime_error("trace read failed");
            if (len == 0) {
                eof = true;
                return -1;
            }
        }
        return (unsigned char)buf[pos++];
    }

  public:
    TraceReader(const char *name) : buf(BUF)
    {
        f = fopen(name, "rb");
        if (!f) throw std::runtime_error(std::string("cannot open trace: ") + name);
    }

    ~TraceReader()
    {
        if (f) fclose(f);
    }

    TraceReader(const TraceReader &) = delete;
    TraceReader &operator=(const TraceReader &) = delete;
    bool next(uint32_t &address)
    {
        for (;;) {
            int c;
            do {
                c = get();
            } while (c == '\n' || c == '\r' || c == ' ' || c == '\t');
            if (c < 0) return false;
            if (c == '#' || (first && (c == '<' || c == 'a' || c == 'A'))) {
                if (c != '#') first = false;
                while (c >= 0 && c != '\n')
                    c = get();
                continue;
            }
            first = false;
            if (c < '0' || c > '9') throw std::runtime_error("expected decimal trace address");
            uint32_t v = 0;
            while (c >= '0' && c <= '9') {
                v = v * 10u + unsigned(c - '0');
                c = get();
            }
            while (c == ' ' || c == '\t')
                c = get();
            if (c != ',' && c != '\n' && c != '\r' && c >= 0)
                throw std::runtime_error("invalid trace address suffix");
            while (c >= 0 && c != '\n')
                c = get();
            address = v;
            return true;
        }
    }

  private:
    bool first = true;
};
} // namespace kernelscope::memory
