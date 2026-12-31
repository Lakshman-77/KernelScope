const { chromium } = require("playwright"),
  assert = require("node:assert/strict"),
  fs = require("node:fs");
(async () => {
  const browser = await chromium.launch({
    channel: process.env.BROWSER_CHANNEL || "chrome",
    headless: true,
  });
  try {
    const p = await browser.newPage({ viewport: { width: 1370, height: 970 } });
    p.setDefaultTimeout(15000);
    const errors = [];
    p.on("pageerror", (e) => {
      errors.push(e.message);
      console.error(e);
    });
    const url = process.env.SITE_URL || "http://127.0.0.1:" + (process.argv[2] || 8842);
    const photo = async (key) => {
      if (process.env.SHOTS)
        await p.screenshot({ path: process.env.SHOTS + key + ".png", fullPage: key !== "builder" });
    };
    await p.goto(url);
    await p.waitForSelector(".bar");
    await p.click("#experiments");
    await p.waitForSelector("#matrixResults tbody tr");
    assert.equal(await p.locator(".cluster button").count(), 18);
    await photo("sweep");
    const save = async (id) => {
      const dl = p.waitForEvent("download");
      await p.click(id);
      return fs.readFileSync(await (await dl).path(), "utf8");
    };
    const csv = await save("#saveSweep");
    assert.equal(csv.trim().split("\n").length, 19);
    assert.equal(csv.trim(), fs.readFileSync("experiments/dashboard.csv", "utf8").trim());
    if (process.env.SHOTS) fs.writeFileSync(process.env.SHOTS + "sweep.csv", csv);
    await p.click("#custom");
    await p.click("#addJob");
    await p.fill("#rows .job:last-child input:last-of-type", "5 6");
    await p.click("#apply");
    assert.match(await p.innerText("#jobError"), /odd/);
    await p.fill("#rows .job:last-child input:last-of-type", "5 6 8");
    await photo("builder");
    const file = await save("#saveJobs");
    assert.match(file, /5 6 8 -1/);
    await p.setInputFiles("#file", {
      name: "jobs.txt",
      mimeType: "text/plain",
      buffer: Buffer.from("0 6 3 5 -1\n2 9 -1\n"),
    });
    await p.waitForFunction(() => document.querySelectorAll("#rows .job").length === 2);
    await p.click("#apply");
    await p.waitForFunction(() =>
      document.querySelector("#basis").textContent.includes("Custom workload"),
    );
    await p.selectOption("#y", "");
    await p.fill("#xs", "2,4,8");
    await p.click("#go");
    await p.waitForFunction(() => document.querySelectorAll(".cluster button").length === 3);
    await p.selectOption("#metric", "faults");
    await p.click('.cluster button[data-pick="1"]');
    const cells = await p.locator("#matrixResults tbody tr:nth-child(2) td").allTextContents();
    const expected = +cells[3];
    await p.click("#loadB");
    await p.waitForSelector("#single:visible");
    assert.equal(await p.locator("#process tbody tr").count(), 2);
    assert.equal(await p.inputValue("[name=frames]"), "4");
    assert.equal(await p.inputValue("#seek"), "0");
    assert.equal(+(await p.getAttribute("#seek", "max")), expected);
    const info = await p.evaluate(() =>
      simulateConfig({
        workload: "custom",
        jobs: "0.6.3.5_2.9",
        frames: 4,
        cores: 2,
        algorithm: "rr",
        quantum: 4,
        regions: 4,
        locality: 80,
        "disk-ticks": 2,
      }),
    );
    const m = info.metrics;
    assert.equal(m.makespan, expected);
    assert.equal(m.references, 20);
    assert.equal(m.io, 3);
    assert.equal(
      m.ready + m.disk + m.io + m.references + m.walk + m.switchTime,
      info.jobs.reduce((n, j) => n + j[2] - j[1], 0),
    );
    await assert.rejects(
      p.evaluate(() => simulateConfig({ workload: "custom", jobs: "0.4.2" })),
      /invalid workload/,
    );
    await p.setViewportSize({ width: 390, height: 850 });
    await p.click("#experiments");
    await photo("lab-mobile");
    assert(await p.evaluate(() => document.documentElement.scrollWidth <= innerWidth));
    await p.fill("#xs", "0,12");
    assert(await p.isDisabled("#go"));
    assert.deepEqual(errors, []);
    console.log(
      "Workload import, validation, sweeps, replay, CSV, mobile layout and delay accounting passed",
    );
  } finally {
    await browser.close();
  }
})();
