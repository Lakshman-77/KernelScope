#include "dashboard_run.hpp"
#include <emscripten.h>
#include <exception>

// The browser copies this result before the worker handles its next request.
extern "C" EMSCRIPTEN_KEEPALIVE const char *run_config(const char *query)
{
    static std::string result;
    try {
        result = simulateRun(query);
    } catch (const std::exception &e) {
        result = e.what();
    }
    return result.c_str();
}
