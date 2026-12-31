// Workload rows use the same alternating CPU and I/O format as the CLI.
const rows = $("rows");
function newJob([arrival, ...bursts] = [0, 8]) {
  const div = document.createElement("div");
  div.className = "job";
  div.innerHTML =
    '<span></span><input aria-label="Arrival" required type="number" min="0" max="10000"><input required maxlength="155" aria-label="Bursts"><button type="button" aria-label="Remove process">×</button>';
  div.children[1].value = arrival;
  div.children[2].value = bursts.join(" ");
  div.lastChild.onclick = () => {
    div.remove();
    budget();
  };
  rows.append(div);
}
function validate(jobs) {
  if (!jobs.length || jobs.length > 12) throw Error("Choose 1 to 12 processes.");
  let total = 0;
  jobs.forEach(([arrival, ...bursts], i) => {
    if (!/^\d+$/.test(arrival) || +arrival > 10000)
      throw Error("P" + (i + 1) + " needs an arrival from 0 to 10,000.");
    if (bursts.length % 2 !== 1 || bursts.length > 31 || bursts.some((v) => !/^\d+$/.test(v) || +v < 1))
      throw Error("P" + (i + 1) + " needs an odd number of positive bursts, up to 31.");
    total += bursts.reduce((n, v) => n + Number(v), 0);
  });
  if (total > 1500) throw Error("Reduce total CPU and I/O time to 1,500 ticks or fewer.");
  return jobs.map((row) => row.map(Number));
}
function readRows() {
  return validate(
    Array.from(rows.children, (row) => [
      row.children[1].value,
      ...row.children[2].value.trim().split(/[\s,]+/),
    ]),
  );
}
function budget() {
  $("jobError").textContent = "";
  $("budget").textContent = "";
  $("addJob").disabled = rows.childElementCount >= 12;
  Array.from(rows.children).forEach((row, i) => {
    row.firstChild.innerHTML = tag(i + 1);
    row.lastChild.disabled = rows.childElementCount === 1;
  });
  try {
    const jobs = readRows();
    $("budget").textContent =
      jobs.flatMap((r) => r.slice(1)).reduce((a, b) => a + b, 0) + " / 1,500 burst ticks";
    return jobs;
  } catch (e) {
    $("jobError").textContent = e.message;
  }
}
function populate(jobs) {
  rows.replaceChildren();
  jobs.forEach(newJob);
  budget();
}
function openBuilder() {
  pause();
  populate(
    drafts[active].jobs?.split("_").map((row) => row.split(".")) || [
      [0, 12, 3, 6],
      [1, 8],
      [3, 4, 6, 8],
    ],
  );
  $("editor").showModal();
}
$("custom").onclick = openBuilder;
$("addJob").onclick = () => {
  newJob();
  budget();
  rows.lastChild.children[1].focus();
};
rows.oninput = budget;
$("cancel").onclick = () => $("editor").close();
$("builder").onsubmit = (e) => {
  e.preventDefault();
  const jobs = budget();
  if (!jobs) return;
  drafts[active] = {
    ...drafts[active],
    workload: "custom",
    jobs: jobs.map((r) => r.join(".")).join("_"),
  };
  $("editor").close();
  form();
  if ($("controls").reportValidity()) submit(active, drafts[active]);
};
$("saveJobs").onclick = () => {
  const jobs = budget();
  if (!jobs) return;
  const link = document.createElement("a");
  link.download = "kernelscope-workload.txt";
  link.href = URL.createObjectURL(
    new Blob([jobs.map((row) => row.join(" ") + " -1\n").join("")], { type: "text/plain" }),
  );
  link.click();
  setTimeout(() => URL.revokeObjectURL(link.href), 1000);
};
$("importJobs").onclick = () => $("file").click();
$("file").onchange = async (e) => {
  const file = e.target.files[0];
  if (!file) return;
  try {
    if (file.size > 65536) throw Error("Choose a workload under 64 KiB.");
    const jobs = (await file.text())
      .split(/\r?\n/)
      .map((line) => line.split("#")[0].trim())
      .filter(Boolean)
      .map((line) => {
        const parts = line.split(/\s+/);
        if (parts.pop() !== "-1") throw Error("End each process row with -1.");
        return parts;
      });
    populate(validate(jobs));
  } catch (err) {
    $("jobError").textContent = err.message;
  } finally {
    e.target.value = "";
  }
};

// Attribute aggregate turnaround to mutually exclusive process states.
const causes = [
  [
    "ready",
    "Ready queue",
    "Compare core counts or schedulers to test whether runnable jobs are competing for CPU time.",
  ],
  [
    "queue",
    "Disk queue",
    "Page requests are waiting behind other requests. Try a shorter disk latency or more frames.",
  ],
  [
    "service",
    "Disk service",
    "Check the fault count. Compare frame counts and disk latency to separate capacity from I/O cost.",
  ],
  [
    "walk",
    "Page walks",
    "Compare TLB sizes and page table depth. Fault detection also takes walk time.",
  ],
  ["switchTime", "Switches", "Compare a longer time slice or lower switch cost."],
  [
    "io",
    "Program I/O",
    "These waits come from explicit I/O bursts in the workload. More frames cannot remove them.",
  ],
  [
    "references",
    "CPU work",
    "Useful work accounts for the largest share. Check ready time before increasing the core count.",
  ],
];
function breakdown(r) {
  const parts = causes
    .map(([key, title, tip], i) => ({ title, tip, n: r.metrics[key], color: colors[i] }))
    .sort((a, b) => b.n - a.n);
  const groups = parts.filter((v) => v.title !== "Disk queue" && v.title !== "Disk service");
  groups.push({
    n: r.metrics.disk,
    title: "Disk wait",
    tip:
      r.metrics.queue > r.metrics.service
        ? "Queueing takes longer than service. Test shorter disk latency or more frames to reduce contention."
        : "Compare frame counts and disk latency to separate page faults from the cost of servicing them.",
  });
  groups.sort((a, b) => b.n - a.n);
  return { parts, top: groups[0], total: parts.reduce((s, v) => s + v.n, 0) };
}
function analysisCard(r, actions = "") {
  const { parts, total, top } = breakdown(r),
    m = r.metrics;
  return `<article class="analysis"><div class="line"><h2>${icon("activity")}Bottleneck analysis</h2>${actions}</div>
 <div class="split"><div><h3>Largest share of process time</h3>
 <div class="lead">${top.title} <b>${((100 * top.n) / total).toFixed(1)}%</b></div>
 <p>${top.tip}</p><p>${m.faults} faults across ${m.references} references · Disk busy ${fmt("diskPct", m.diskPct)}</p></div>
 <div class="parts">${parts
   .filter((v) => v.n)
   .map(
     (v) =>
       `<div><span>${v.title}</span><div><i style="width:${(100 * v.n) / total}%;background:${v.color}"></i></div><b>${v.n} t</b></div>`,
   )
   .join("")}</div></div>
 <p class="hint">Across all processes, ${total} turnaround ticks include overlapping waits. Disk wait combines queue and service time. Use these shares to choose what to test next.</p></article>`;
}

// Expand two dimensions against one immutable, applied run.
const presets = {
  frames: "2,4,6,8,12,16",
  tlb: "0,2,4,8,16",
  algorithm: "fcfs,rr,stcf",
  policy: "lru,fifo,random",
  cores: "1,2,4,8",
  quantum: "1,2,4,8,16",
  "disk-ticks": "1,2,4,8,16",
  "switch-ticks": "0,1,2,4",
  "walk-ticks": "0,1,2,4",
  "page-size": "1024,2048,4096,8192,16384",
  levels: "1,2",
  boost: "0,5,10,20",
  locality: "0,25,50,75,100",
  regions: "2,4,8,16,32",
  seed: "1,2,3,4,5",
};
const option = (k, v) => `<option value="${k}">${v}</option>`;
const axes = Object.keys(presets)
  .map((k) => option(k, labels[k]))
  .join("");
$("x").innerHTML = axes;
$("y").innerHTML = option("", "None") + axes;
$("metric").innerHTML = Object.entries(metrics)
  .map(([k, [name]]) => option(k, name))
  .join("");
$("metric").value = "makespan";
let batch = null,
  running = false,
  stopSweep = false,
  selected = 0;
function axis(key, raw) {
  if (!key) return [null];
  const type = input(key);
  const items = raw
    .toLowerCase()
    .split(",")
    .map((v) => v.trim())
    .map((v) => {
      if (type.tagName === "SELECT") {
        if (!Array.from(type.options).some((o) => o.value === v))
          throw Error(
            labels[key] + " accepts " + Array.from(type.options, (o) => o.value).join(", ") + ".",
          );
        return v;
      }
      if (!/^\d+$/.test(v) || +v < +type.min || +v > +type.max)
        throw Error(labels[key] + " needs integers from " + type.min + " to " + type.max + ".");
      return +v;
    });
  return [...new Set(items)];
}
function matrix() {
  const x = $("x").value,
    y = $("y").value;
  if (x === y) throw Error("Choose two different parameters.");
  const xs = axis(x, $("xs").value),
    ys = axis(y, $("ys").value);
  if (xs.length < 2 || xs.length > 24 || ys.length > 8 || xs.length * ys.length > 96)
    throw Error("Use 2–24 x values and up to 8 series, with at most 96 combinations.");
  const base = { ...current().cfg };
  const dims = [x, y];
  if (base.workload === "contention" && dims.some((k) => ["locality", "regions"].includes(k)))
    throw Error("Page contention has fixed references. Choose another workload.");
  const alg = x === "algorithm" ? xs : y === "algorithm" ? ys : [base.algorithm];
  if (dims.includes("quantum") && !alg.some((k) => ["rr", "mlfq"].includes(k)))
    throw Error("Quantum requires RR or MLFQ.");
  if (dims.includes("boost") && !alg.includes("mlfq")) throw Error("Boost requires MLFQ.");
  const configs = xs.flatMap((v) => ys.map((w) => ({ ...base, [x]: v, ...(y ? { [y]: w } : {}) })));
  return {
    x,
    y,
    xs,
    ys,
    configs,
    base,
    rows: [],
    source: active,
    xText: $("xs").value,
    yText: $("ys").value,
  };
}
function count() {
  if (!current() || running) return;
  if (batch) plot();
  try {
    const n = matrix().configs.length;
    $("count").textContent = n + " configurations";
    $("labError").textContent = "";
    $("go").disabled = false;
  } catch (e) {
    $("labError").textContent = e.message;
    $("go").disabled = true;
    $("count").textContent = "";
  }
}
for (const id of ["x", "y"]) {
  $(id).value = id === "x" ? "frames" : "algorithm";
  $(id).onchange = () => {
    $(id + "s").value = presets[$(id).value] || "";
    $(id + "s").disabled = !$(id).value;
    count();
  };
  $(id).onchange();
  $(id + "s").oninput = count;
}
function showLab() {
  const base = current().cfg;
  $("basis").textContent =
    "Based on applied Run " +
    (active ? "B" : "A") +
    " · " +
    summary(current()) +
    " · seed " +
    base.seed +
    ". Apply sidebar edits before sweeping.";
  count();
}
$("experiments").onclick = () => {
  view(false, true);
  if (!batch && !running && !$("lab").hidden) runSweep();
};
$("matrix").onsubmit = (e) => {
  e.preventDefault();
  if (running) stopSweep = true;
  else runSweep();
};
async function runSweep() {
  let next;
  try {
    next = matrix();
  } catch (e) {
    $("labError").textContent = e.message;
    return;
  }
  running = true;
  stopSweep = false;
  $("labError").textContent = "";
  $("go").textContent = "Cancel";
  $("matrix")
    .querySelectorAll("input,select")
    .forEach((el) => (el.disabled = true));
  try {
    for (const cfg of next.configs) {
      $("count").textContent = next.rows.length + " / " + next.configs.length + " completed";
      const res = await fetch("/run?" + new URLSearchParams({ ...cfg, compact: 1 }));
      if (!res.ok) throw Error(await res.text());
      const { metrics } = await res.json();
      if (stopSweep) return;
      next.rows.push({ cfg, metrics });
    }
    batch = next;
    selected = 0;
    $("plots").hidden = false;
    $("saveSweep").disabled = false;
    plot();
  } catch (e) {
    $("labError").textContent = e.message;
  } finally {
    running = false;
    $("matrix")
      .querySelectorAll("input,select")
      .forEach((el) => (el.disabled = false));
    $("ys").disabled = !$("y").value;
    $("go").innerHTML = icon("play") + "Run sweep";
    $("count").textContent = stopSweep
      ? "Cancelled"
      : next.rows.length + " / " + next.configs.length + " completed";
  }
}
$("saveSweep").onclick = () => csv(batch.rows, "sweep");

// Each bar, table row and replay selects the same configuration index.
const nameOf = (key, v) => (["algorithm", "policy"].includes(key) ? v.toUpperCase() : v);
function legend(r) {
  return [batch.x, batch.y]
    .filter(Boolean)
    .map((k) => labels[k] + " " + nameOf(k, r.cfg[k]))
    .join(" · ");
}
function plot() {
  const { rows, x, y, xs, ys, base, source } = batch,
    k = $("metric").value;
  const val = (r) => (k === "tlb" && !+r.cfg.tlb ? null : r.metrics[k]);
  const printable = (r) => (val(r) === null ? "Off" : fmt(k, val(r)));
  const max = Math.max(...rows.map(val)) || 1;
  const changed = [x, y].some((d) => ["seed", "locality", "regions"].includes(d));
  const stale =
    source !== active ||
    JSON.stringify(base) !== JSON.stringify(current().cfg) ||
    $("x").value !== x ||
    $("y").value !== y ||
    $("xs").value !== batch.xText ||
    $("ys").value !== batch.yText;
  $("context").textContent =
    (stale ? "Previous sweep · " : "") +
    "Run " +
    (source ? "B" : "A") +
    " · " +
    workloads[base.workload] +
    " · " +
    rows.length +
    " configurations · " +
    (changed ? "Workload inputs vary" : "Fixed references");
  $("keys").innerHTML = ys
    .map(
      (v, i) =>
        `<span class="tag"><i style="--c:${colors[i]}"></i>${y ? nameOf(y, v) : metrics[k][0]}</span>`,
    )
    .join("");
  $("plot").innerHTML =
    `<div class="bars" style="min-width:${xs.length * Math.max(62, ys.length * 24 + 16)}px">
 ${[0, 0.25, 0.5, 0.75, 1].map((f) => `<div class="gridline" style="bottom:${100 * f}%"><span>${+(max * f).toPrecision(4)}</span></div>`).join("")}
 ${xs
   .map(
     (v, i) =>
       `<div class="cluster">${ys
         .map((w, j) => {
           const idx = i * ys.length + j,
             r = rows[idx],
             h = (100 * val(r)) / max;
           const tip = legend(r) + " · " + printable(r);
           if (val(r) === null)
             return `<button data-pick="${idx}" data-tip="${tip}" aria-label="${tip}" aria-pressed="${idx === selected}"><small>–</small></button>`;
           return `<button type="button" data-pick="${idx}" data-tip="${tip}" aria-label="${tip}" aria-pressed="${idx === selected}" style="--c:${colors[j]}"><i style="height:${h}%"></i></button>`;
         })
         .join("")}<small>${nameOf(x, v)}</small></div>`,
   )
   .join("")}</div>`;
  $("axisLabel").textContent = labels[x] + (y ? " · grouped by " + labels[y].toLowerCase() : "");
  const r = rows[selected];
  const available = rows.filter((v) => val(v) !== null),
    higher = ["cpu", "tlb", "throughput"].includes(k);
  const best = available.sort((a, b) => (higher ? -1 : 1) * (val(a) - val(b)))[0];
  $("finding").innerHTML =
    `<b>${legend(r)} · ${printable(r)}</b><span>${best ? (higher ? "Highest" : "Lowest") + " measured " + metrics[k][0].toLowerCase() + " · " + printable(best) + " at " + legend(best) : "TLB disabled throughout"}</span>`;
  $("analysis").innerHTML = analysisCard(
    r,
    '<div class="buttons"><button id="loadA" class="border">Replay in A</button><button id="loadB" class="border">Replay in B</button></div>',
  );
  const candidates = rows
    .filter(
      (other) =>
        [x, y].filter((key) => key && other.cfg[key] !== r.cfg[key]).length === 1 &&
        other.metrics.makespan < r.metrics.makespan,
    )
    .sort((a, b) => a.metrics.makespan - b.metrics.makespan);
  if (candidates.length && !changed) {
    const alt = candidates[0],
      key = x && alt.cfg[x] !== r.cfg[x] ? x : y;
    $("analysis")
      .querySelector("article")
      .insertAdjacentHTML(
        "beforeend",
        `<p class="evidence">Changing only ${labels[key].toLowerCase()} from ${nameOf(key, r.cfg[key])} to ${nameOf(key, alt.cfg[key])} reduced makespan from ${r.metrics.makespan} to ${alt.metrics.makespan} ticks in this sweep. <button data-pick="${rows.indexOf(alt)}">Inspect result →</button></p>`,
      );
  }
  $("loadA").onclick = () => replay(0, r);
  $("loadB").onclick = () => replay(1, r);
  const dims = [x, y].filter(Boolean);
  $("matrixResults").innerHTML = table(
    [
      "Run",
      ...dims.map((k) => labels[k]),
      ...new Set([metrics[k][0], "Makespan", "CPU utilization", "Page faults", "TLB hit rate"]),
      "Largest share",
    ],
    rows.map((row, i) => [
      `<button data-pick="${i}" aria-pressed="${i === selected}">#${i + 1}</button>`,
      ...dims.map((d) => nameOf(d, row.cfg[d])),
      ...[...new Set([k, "makespan", "cpu", "faults", "tlb"])].map((d) =>
        d === "tlb" && !+row.cfg.tlb ? "Off" : fmt(d, row.metrics[d]),
      ),
      breakdown(row).top.title,
    ]),
  );
}
$("metric").onchange = plot;
$("plots").onclick = (e) => {
  const el =
    e.target.closest("[data-pick]") || e.target.closest("tbody tr")?.querySelector("[data-pick]");
  if (!el) return;
  selected = +el.dataset.pick;
  const scroll = $("plot").scrollLeft;
  const fromTable = el.closest("table");
  $("tip").hidden = true;
  plot();
  $("plot").scrollLeft = scroll;
  if (fromTable) $("finding").scrollIntoView({ block: "center" });
};
async function replay(i, r) {
  if (busy) return;
  drafts[i] = { ...r.cfg };
  choose(i);
  await submit(i, r.cfg);
  if (!$("error").textContent) {
    view(false);
    closePanel();
    window.scrollTo(0, 0);
  }
}
form();
submit(0, defaults, true);
