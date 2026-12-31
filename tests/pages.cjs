const { chromium } = require("playwright");
const assert = require("node:assert/strict");
const http = require("node:http");
const fs = require("node:fs");
const { spawn } = require("node:child_process");

// Serve the built artifact under the same subpath as GitHub Pages.
const prefix = "/KernelScope/";
const types = { html: "text/html", css: "text/css", js: "text/javascript", wasm: "application/wasm" };
const site = http.createServer((req, res) => {
  const file = req.url === prefix ? "index.html" : req.url.slice(prefix.length);
  if (
    !req.url.startsWith(prefix) ||
    !/^[a-z]+\.(html|js|css|wasm)$/.test(file) ||
    !fs.existsSync("build/site/" + file)
  ) {
    res.writeHead(404).end();
    return;
  }
  res.setHeader("Content-Type", types[file.split(".").pop()]);
  fs.createReadStream("build/site/" + file).pipe(res);
});

function suite(file, url) {
  return new Promise((resolve, reject) => {
    const child = spawn(process.execPath, ["tests/" + file + ".cjs"], {
      stdio: "inherit",
      env: { ...process.env, SITE_URL: url },
    });
    child.on("error", reject);
    child.on("exit", (code) => (code === 0 ? resolve() : reject(Error(file + " suite failed"))));
  });
}

// Compare all events, intervals, process rows and summary values with native C++.
async function parity(url) {
  const browser = await chromium.launch({
    channel: process.env.BROWSER_CHANNEL || "chrome",
    headless: true,
  });
  try {
    const page = await browser.newPage();
    const requests = [];
    page.on("request", (r) => requests.push(r.url()));
    page.on("pageerror", (e) => console.error(e));
    await page.goto(url);
    await page.waitForSelector(".bar", { timeout: 30000 });
    const base = "http://127.0.0.1:" + process.argv[2] + "/run?";
    const configs = [
      {
        workload: "studio",
        algorithm: "rr",
        cores: 2,
        quantum: 4,
        regions: 4,
        locality: 80,
        "disk-ticks": 2,
      },
      { workload: "contention", frames: 4, tlb: 8, "disk-ticks": 3 },
      {
        workload: "cpu",
        algorithm: "sjf",
        policy: "random",
        seed: 724,
        frames: 7,
        levels: 2,
        "page-size": 1024,
      },
      { workload: "mixed", algorithm: "stcf", cores: 4, tlb: 0, "switch-ticks": 3 },
      { workload: "io", algorithm: "mlfq", boost: 10, frames: 1, policy: "fifo" },
      { workload: "long", algorithm: "mlfq", cores: 8, policy: "random", frames: 16, levels: 2 },
      { workload: "custom", jobs: "0.6.3.5_2.9", algorithm: "rr", levels: 2, frames: 2 },
      { workload: "custom", jobs: "0.1500", compact: 1 },
    ];
    for (const cfg of configs) {
      const native = await (await page.request.get(base + new URLSearchParams(cfg))).json();
      const wasm = await page.evaluate((c) => simulateConfig(c), cfg);
      assert.deepEqual(wasm, native, JSON.stringify(cfg));
    }
    assert(!requests.some((r) => r.includes("/run?")));
    console.log("Full WebAssembly parity passed for", configs.length, "configurations");
  } finally {
    await browser.close();
  }
}

(async () => {
  try {
    let url = process.env.SITE_URL;
    if (!url) {
      await new Promise((resolve) => site.listen(0, "127.0.0.1", resolve));
      url = "http://127.0.0.1:" + site.address().port + prefix;
    }
    await parity(url);
    await suite("dashboard", url);
    await suite("lab", url);
  } finally {
    site.close();
  }
})().catch((err) => {
  console.error(err);
  process.exitCode = 1;
});
