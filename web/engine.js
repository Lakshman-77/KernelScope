// Match responses to concurrent A/B runs without blocking the playback UI.
let nextRequest = 0;
const pending = new Map();
let engine;

function simulateConfig(cfg) {
  return new Promise((resolve, reject) => {
    if (!engine) {
      engine = new Worker("worker.js");
      engine.onmessage = ({ data: { id, result, error } }) => {
        const task = pending.get(id);
        pending.delete(id);
        if (error) task.reject(Error(error));
        else task.resolve(result);
      };
      engine.onerror = () => {
        engine.terminate();
        engine = null;
        for (const task of pending.values())
          task.reject(Error("Engine failed to load. Reload the page to retry."));
        pending.clear();
      };
    }
    const id = ++nextRequest;
    pending.set(id, { resolve, reject });
    engine.postMessage({ id, query: new URLSearchParams(cfg).toString() });
  });
}
