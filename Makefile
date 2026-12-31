CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Wpedantic
CPPFLAGS += -Iinclude
CORE = build/scheduler.o build/workload.o build/memory.o build/system.o

all: build/kernelscope build/dashboard

build/dashboard: build/dashboard.o build/dashboard_run.o build/libkernelscope.a
	$(CXX) $(CXXFLAGS) $^ -o $@

.PHONY: dashboard
dashboard: build/dashboard
	./build/dashboard

build/%.o: src/%.cpp
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -MMD -MP -c $< -o $@

build/libkernelscope.a: $(CORE)
	$(AR) rcs $@ $^

build/kernelscope: build/main.o build/experiments.o build/libkernelscope.a
	$(CXX) $(CXXFLAGS) $^ -o $@

build/test: tests/test.cpp build/libkernelscope.a
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $^ -o $@

build/test_system: tests/system.cpp build/libkernelscope.a
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $^ -o $@

.PHONY: all test
test: build/dashboard build/kernelscope build/test build/test_system
	./build/test
	./build/test_system

-include $(CORE:.o=.d) build/dashboard.d build/dashboard_run.d build/main.d build/experiments.d

.PHONY: reproduce verify browser-test
reproduce: build/kernelscope
	bash scripts/reproduce.sh

verify: test reproduce

browser-test: build/dashboard
	bash scripts/browser.sh

.PHONY: pages
pages:
	mkdir -p build/site
	em++ -std=c++17 -O3 -fexceptions -Iinclude -Isrc --no-entry \
	    web/bindings.cpp src/dashboard_run.cpp src/scheduler.cpp src/workload.cpp src/system.cpp \
	    --embed-file examples -sMODULARIZE=1 -sEXPORT_NAME=createKernelScope \
	    -sENVIRONMENT=worker -sALLOW_MEMORY_GROWTH=1 -sEXPORTED_RUNTIME_METHODS=cwrap \
	    -o build/site/kernelscope.js
	cp dashboard/index.html dashboard/*.css dashboard/app.js dashboard/lab.js web/*.js build/site/

.PHONY: pages-test
pages-test: pages build/dashboard
	bash scripts/browser.sh pages
