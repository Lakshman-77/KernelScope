const { chromium } = require("playwright"),
  assert = require("node:assert/strict");
(async () => {
  const b = await chromium.launch({ channel: process.env.BROWSER_CHANNEL || "chrome", headless: true });
  try {
    const p = await b.newPage({ viewport: { width: 1380, height: 980 } });
    p.setDefaultTimeout(15000);
    const errors = [];
    p.on("pageerror", (e) => errors.push(e.message));
    await p.goto("http://127.0.0.1:" + (process.argv[2] || 8842));
    await p.waitForSelector(".bar");

    if (process.env.SHOTS) await p.screenshot({ path: process.env.SHOTS + "simulator.png" });
    const text = (s) => p.innerText(s);
    console.log(await text("#time"), await text("#metrics"));
    await p.click("#restart");
    await p.click("#fault");
    assert(+(await p.inputValue("#seek")) > 0);
    await p.click("#restart");
    await p.click("#next");
    assert.match(await text("#time"), /^1 /);
    await p.click("#prev");
    assert.match(await text("#time"), /^0 /);
    await p.click("#play");
    await p.waitForFunction(() => +document.querySelector("#seek").value > 0);
    await p.click("#play");
    await p.click("#in");
    await p.click("#fit");
    await p.click("#compare");
    for (const [id, algo, f] of [
      ["a", "fcfs", 4],
      ["b", "rr", 6],
    ]) {
      await p.click("#" + id);
      for (const [k, v] of Object.entries({ workload: "contention", algorithm: algo }))
        await p.selectOption("[name=" + k + "]", v);
      for (const [k, v] of Object.entries({ frames: f, tlb: 8, cores: 1, quantum: 2, "disk-ticks": 3 }))
        if (await p.isEnabled("[name=" + k + "]")) await p.fill("[name=" + k + "]", String(v));
      const response = p.waitForResponse((r) => r.url().includes("/run?"));
      await p.click("#run");
      await response;
      await p.waitForFunction(() => !document.querySelector("#run").disabled);
    }
    console.log(await text("#results"));
    assert.match(await text("#results"), /Makespan\s+51\s+45/);
    await p.click('[data-open="1"]');
    await p.selectOption("#filter", "Faults");
    await p.fill("#seek", "45");
    assert.equal(await p.locator("#events button").count(), 6);
    assert.equal(await p.locator("#frames .tile").count(), 6);
    const dl = p.waitForEvent("download");
    await p.click("#export");
    const csv = require("node:fs").readFileSync(await (await dl).path(), "utf8");
    assert(csv.includes("tlb_hit_pct"));
    assert.equal(csv.trim().split("\n").length, 3);
    await p.setViewportSize({ width: 390, height: 850 });
    assert(await p.evaluate(() => document.documentElement.scrollWidth <= innerWidth));
    await p.click("aside h2");
    await p.click("#copy");
    await p.waitForSelector("#dual:visible");
    assert.match(await text("#diff"), /Identical/);
    await p.selectOption("[name=algorithm]", "mlfq");
    await p.selectOption("[name=policy]", "random");
    await p.fill("[name=tlb]", "0");
    await p.fill("[name=frames]", "1");
    await p.click("#run");
    await p.waitForFunction(() => document.querySelector("#results").innerText.includes("Off"));
    await p.click('[data-open="0"]');
    assert.equal(await text("#tlbCount"), "Disabled");
    assert(await p.evaluate(() => document.documentElement.scrollWidth <= innerWidth));
    console.log(errors);
    assert.equal(errors.length, 0);
  } finally {
    await b.close();
  }
})();
