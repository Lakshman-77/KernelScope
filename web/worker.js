// Load the C++ engine once and reuse its embedded workload files across runs.
importScripts("kernelscope.js");
const ready = createKernelScope().then((module) => module.cwrap("run_config", "string", ["string"]));

self.onmessage = async ({ data: { id, query } }) => {
  try {
    const run = await ready;
    const text = run(query);
    if (!text.startsWith("{")) throw Error(text);
    self.postMessage({ id, result: JSON.parse(text) });
  } catch (error) {
    self.postMessage({ id, error: error.message || String(error) });
  }
};
