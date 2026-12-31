[KernelScope](../README.md) / [Experiments](../experiments/README.md)

# Building and testing

Run commands from the repository root. The build uses C++17, Make or CMake and the platform socket API. The dashboard reads its assets and workloads relative to the repository root.

## Native checks

```sh
make -j4 verify
```

The [standalone tests](../tests/test.cpp) exercise hand-calculated schedules, ownership across 100 workload configurations, Belady's anomaly, address translation, seeded frame selection and error handling. The [integrated tests](../tests/system.cpp) add isolation, disk queueing, event ordering and 135 combinations of scheduler, replacement policy, core count and capacity. That accounting matrix is separate from the 135-row performance sweep.

`make verify` also runs [five CSV comparisons](../experiments/README.md). To use CMake and CTest instead, use a recent CMake release with `--test-dir` support.

```sh
cmake -S . -B build/cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build/cmake --parallel 4
ctest --test-dir build/cmake --output-on-failure
```

For local sanitizer checks, use a separate build directory so existing release objects cannot mask a flag change.

```sh
cmake -S . -B build/sanitize -DCMAKE_CXX_COMPILER=clang++ \
  -DCMAKE_CXX_FLAGS="-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all"
cmake --build build/sanitize --parallel 4
ctest --test-dir build/sanitize --output-on-failure
```

## Browser checks

Use Node.js 20 or newer, npm, curl and an installed Google Chrome. The [lockfile](../package-lock.json) pins the test dependencies.

```sh
npm ci --ignore-scripts
make browser-test
```

For Playwright-managed Chromium, run `npx playwright install chromium` and then `BROWSER_CHANNEL=chromium make browser-test`. Linux CI also installs Chromium's operating-system dependencies. [The harness](../scripts/browser.sh) starts a temporary server at port 18842 and stops it on exit. Set `TEST_PORT` to use another free port. It leaves the main dashboard on port 8842 alone.

- [Playback and comparison](../tests/dashboard.cjs) checks navigation, fault jumps, the known 51- and 45-tick runs, CSV export, narrow screens and TLB bypass.
- [Experiment tests](../tests/lab.cjs) validate custom job input, loading a file, the 18-row sweep export, replaying a chart point, accounting and invalid requests.

## Continuous integration

The [Actions workflow](../.github/workflows/ci.yml) runs on pushes, pull requests and manual dispatch. The native job checks Make and CMake on Linux and macOS. Independent Linux jobs run Clang sanitizers and headless browser tests. The workflow has read-only repository access and no publish step.

## WebAssembly and deployment

Use the [Emscripten SDK](https://github.com/emscripten-core/emsdk) to install and activate version 4.0.23, then source its `emsdk_env.sh` in your shell. From the project root, `make pages` builds the static site in `build/site/`. Serve that directory over HTTP to preview it. Opening the HTML directly from the filesystem can prevent workers and WebAssembly from loading.

With the browser test dependencies above installed, run

```sh
make pages-test
```

The [Pages tests](../tests/pages.cjs) serve the site under `/KernelScope/`, compare eight reference cases against the native executable and run both browser suites. Coverage includes all six bundled workloads, imported custom rows, seeded random eviction, disabled TLBs, compact results and complete traces.

The [Pages workflow](../.github/workflows/pages.yml) builds and tests changes on pull requests and pushes to main. Only a successful main build following a push or manual dispatch can deploy. GitHub Pages serves the static output. The native server and CLI remain available independently.
