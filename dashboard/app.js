const $ = (id) => document.getElementById(id);
const paths = {
  activity: "M2 12h5l3-9 4 18 3-9h5",
  columns: "M3 4h7v16H3z M14 4h7v16h-7z",
  download: "M12 3v12m-5-5 5 5 5-5M4 15v5h16v-5",
  reset: "M3 4v6h6M4 9a9 9 0 1 1 1 9",
  settings: "M3 7h4m4 0h10M3 17h10m4 0h4M7 5h4v4H7zM13 15h4v4h-4z",
  play: "M6 4v16l13-8z",
  pause: "M7 5h3v14H7zM15 5h3v14h-3z",
  next: "M5 5v14l10-7zM19 5v14",
  prev: "M19 5v14L9 12zM5 5v14",
  copy: "M8 8h12v13H8zM4 16H3V3h12v1",
  chart: "M3 5h8v3H3zM9 11h12v3H9zM5 17h10v3H5z",
  memory: "M2 6h20v11H2zM6 10v3m4-3v3m4-3v3m4-3v3M5 18v2m4-2v2m6-2v2m4-2v2",
  bolt: "M14 2 4 14h7l-1 8 10-12h-7z",
  list: "M3 6h1m4 0h13M3 12h1m4 0h13M3 18h1m4 0h13",
  cpu: "M5 5h14v14H5zM9 9h6v6H9zM9 2v3m6-3v3M9 19v3m6-3v3M2 9h3m-3 6h3m14-6h3m-3 6h3",
  clock: "M21 12a9 9 0 1 1-18 0 9 9 0 1 1 18 0M12 7v5l3 2",
  alert: "M12 3 2 20h20zM12 9v4m0 3v.2",
};
function icon(key) {
  return `<svg aria-hidden="true" height="17" width="17" viewBox="0 0 24 24" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round" fill="${["play", "pause", "next", "prev"].includes(key) ? "currentColor" : "none"}"><path d="${paths[key]}"/></svg>`;
}
document
  .querySelectorAll("[data-icon]")
  .forEach((el) => el.insertAdjacentHTML("afterbegin", icon(el.dataset.icon)));
const colors = [
  "#5c57e9",
  "#0ca697",
  "#eb9141",
  "#4386ed",
  "#ce5d9a",
  "#8d65c9",
  "#459237",
  "#b56743",
  "#207d98",
  "#946588",
  "#69749a",
  "#b83c68",
];
const color = (p) => colors[p - 1] || "#8892aa";
const tag = (p) => `<span class="tag"><i style="--c:${color(p)}"></i>P${p}</span>`;
const workloads = {
  custom: "Custom workload",
  studio: "Mixed workload · 5 processes",
  contention: "Page contention",
  mixed: "Short CPU & I/O",
  cpu: "CPU intensive",
  io: "I/O intensive",
  long: "Six-process mix",
};
const algorithms = {
  rr: "Round Robin",
  fcfs: "First come, first served",
  sjf: "Shortest job first",
  stcf: "Shortest time to completion",
  mlfq: "Multilevel feedback",
};
const policy = { lru: "LRU", fifo: "FIFO", random: "Random" };
const defaults = {
  workload: "studio",
  algorithm: "rr",
  cores: 2,
  quantum: 4,
  policy: "lru",
  frames: 8,
  tlb: 4,
  "disk-ticks": 2,
  "switch-ticks": 0,
  "walk-ticks": 1,
  levels: 1,
  "page-size": 4096,
  boost: 10,
  seed: 42,
  regions: 4,
  locality: 80,
};
const labels = {};
const runs = [null, null],
  drafts = [{ ...defaults }, { ...defaults, algorithm: "fcfs" }];
let active = 0,
  comparing = false,
  tick = 0,
  timer = null,
  span = 0,
  busy = false;
const current = () => runs[active];
const field = (k, title, spec, wide = false) => {
  labels[k] = title;
  const input = Array.isArray(spec)
    ? `<input name="${k}" type="number" required min="${spec[0]}" max="${spec[1]}">`
    : `<select name="${k}">${Object.entries(spec)
        .map(([v, t]) => `<option value="${v}">${t}</option>`)
        .join("")}</select>`;
  return `<label class="${wide ? "wide" : ""}">${title}${input}</label>`;
};
const group = (title, body) => `<fieldset><h3>${title}</h3><div class="fields">${body}</div></fieldset>`;
$("controls").innerHTML =
  field("workload", "Workload", workloads) +
  '<button id="custom" type="button">+ Create workload</button>' +
  group(
    "CPU scheduling",
    field("algorithm", "Scheduler", algorithms, true) +
      field("cores", "CPU cores", [1, 8]) +
      field("quantum", "Quantum", [1, 1000]),
  ) +
  group(
    "Virtual memory",
    field("policy", "Page replacement", policy, true) +
      field("frames", "Frames", [1, 128]) +
      field("tlb", "TLB entries", [0, 128]),
  ) +
  group(
    "Timing · ticks",
    field("disk-ticks", "Disk latency", [1, 100]) + field("switch-ticks", "Switch cost", [0, 20]),
  ) +
  '<fieldset><details><summary>Advanced settings</summary><div class="fields">' +
  field("walk-ticks", "Walk / level", [0, 10]) +
  field("levels", "Table levels", [1, 2]) +
  field(
    "page-size",
    "Page size",
    Object.fromEntries([1, 2, 4, 8, 16, 32, 64].map((n) => [n * 1024, n + " KiB"])),
  ) +
  field("boost", "MLFQ boost", [0, 10000]) +
  field("seed", "Seed", [0, 2147483647]) +
  field("regions", "Regions", [1, 1048576]) +
  field("locality", "Locality (%)", [0, 100]) +
  "</div></details></fieldset>";
const input = (k) => $("controls").elements.namedItem(k);
function sync() {
  $("custom").textContent =
    drafts[active].workload === "custom"
      ? "Edit processes · " + drafts[active].jobs?.split("_").length
      : "+ Create workload";
  const d = drafts[active];
  input("quantum").disabled = !["rr", "mlfq"].includes(d.algorithm);
  input("boost").disabled = d.algorithm !== "mlfq";
  input("regions").disabled = input("locality").disabled = d.workload === "contention";
  const dirty = runs.some(
    (r, i) =>
      r &&
      Object.keys(defaults).some(
        (k) => String(drafts[i][k]) !== String(r.cfg[k]) || drafts[i].jobs !== r.cfg.jobs,
      ),
  );
  $("status").textContent = busy ? "Simulating…" : dirty ? "Unapplied changes" : "Engine ready";
  $("run").disabled = busy;
  $("copy").disabled = busy || !runs[0];
  $("export").disabled = busy || !runs.every(Boolean);
}
function form() {
  for (const k in defaults) input(k).value = drafts[active][k];
  $("a").classList.toggle("active", active === 0);
  $("b").classList.toggle("active", active === 1);
  $("copy").innerHTML = icon("copy") + "Copy to " + (active ? "A" : "B");
  $("error").textContent = "";
  sync();
}
$("controls").oninput = (e) => {
  if (e.target.name === "workload") {
    if (e.target.value === "custom") {
      e.target.value = drafts[active].workload;
      openBuilder();
      return;
    }
    delete drafts[active].jobs;
  }
  drafts[active][e.target.name] = e.target.value;
  sync();
};
$("controls").addEventListener("invalid", () => (document.querySelector("details").open = true), true);

// All simulation decisions come from the C++ engine.
async function load(cfg) {
  const res = await fetch("/run?" + new URLSearchParams(cfg));
  if (!res.ok) throw Error(await res.text());
  const r = await res.json();
  r.cfg = { ...cfg };
  r.end = r.metrics.makespan;
  r.tracks = Array.from({ length: +cfg.cores + 1 }, () => []);
  for (const [core, p, a, b] of r.schedule) r.tracks[core].push({ p, a, b });
  for (const [t, , p, k] of r.events)
    if (k === "page-ready") r.tracks.at(-1).push({ p, a: t - cfg["disk-ticks"], b: t });
  return r;
}
async function submit(i, cfg, initial = false) {
  if (busy) return;
  const copying = i !== active;
  pause();
  busy = true;
  sync();
  try {
    const both = initial ? await Promise.all(drafts.map(load)) : null;
    if (initial) runs.splice(0, 2, ...both);
    else runs[i] = await load({ ...cfg });
    if (i !== active && !initial) {
      drafts[i] = { ...runs[i].cfg };
      active = i;
      form();
    }
    if (i === active || initial) {
      tick = initial ? Math.floor(current().end * 0.4) : 0;
      span = 0;
    }
    $("error").textContent = "";
    render();
    if (!initial && !comparing && !copying) closePanel();
  } catch (e) {
    $("error").textContent = e.message;
  } finally {
    busy = false;
    sync();
  }
}
$("controls").onsubmit = (e) => {
  e.preventDefault();
  submit(active, drafts[active], !runs[0]);
};
$("copy").onclick = () => {
  if (!busy && runs[0] && $("controls").reportValidity())
    submit(1 - active, drafts[active]).then(() => view(true));
};
$("reset").onclick = () => {
  drafts[active] = { ...defaults, algorithm: active ? "fcfs" : "rr" };
  form();
};
function choose(i) {
  if (busy || !runs[i]) return;
  pause();
  active = i;
  tick = 0;
  span = 0;
  form();
  render();
}
$("a").onclick = () => choose(0);
$("b").onclick = () => choose(1);
function view(dual, lab = false) {
  if (!runs.every(Boolean) || busy) return;
  pause();
  comparing = dual;
  $("lab").hidden = !lab;
  $("experiments").classList.toggle("active", lab);
  $("dual").hidden = !dual;
  $("single").hidden = dual || lab;
  $("compare").classList.toggle("active", dual);
  $("sim").classList.toggle("active", !dual && !lab);
  render();
}
$("compare").onclick = () => view(true);
$("sim").onclick = () => view(false);
const aside = document.querySelector("aside");
const heading = aside.querySelector("h2");
function closePanel() {
  aside.classList.remove("open");
  heading.ariaExpanded = "false";
}
heading.onclick = () => {
  heading.ariaExpanded = String(aside.classList.toggle("open"));
};
heading.onkeydown = (e) => {
  if (["Enter", " "].includes(e.key)) {
    e.preventDefault();
    heading.click();
  }
};
window.addEventListener("resize", () => {
  if (current()) render();
});

// Full-run summaries with cumulative curves sampled at tick boundaries.
const metrics = {
  cpu: ["CPU utilization", "cpu", "#574ee9"],
  faults: ["Page faults", "alert", "#e28934"],
  tlb: ["TLB hit rate", "bolt", "#079e8c"],
  makespan: ["Makespan", "clock", "#4081df"],
  wait: ["Avg. ready wait"],
  turnaround: ["Avg. turnaround"],
  response: ["Avg. response"],
  throughput: ["Completions / tick"],
  switches: ["Context switches"],
  walk: ["Walk ticks"],
  queue: ["Disk queue ticks"],
  disk: ["Disk wait ticks"],
  evictions: ["Evictions"],
  references: ["References"],
  service: ["Disk service ticks"],
  diskPct: ["Disk utilization"],
  ready: ["Ready wait ticks"],
  io: ["I/O burst ticks"],
  switchTime: ["Switch ticks"],
};
function spark(r, key) {
  let i = 0,
    done = 0,
    access = 0,
    hits = 0,
    faults = 0,
    finished = 0;
  const points = [];
  for (let n = 0; n <= 40; n++) {
    const end = Math.ceil((r.end * n) / 40);
    while (i < r.events.length) {
      const [t, , , kind] = r.events[i];
      if (t > end || (t === end && kind !== "finish")) break;
      i++;
      if (kind === "tlb-hit" || kind === "retire") done++;
      if (["fault", "walk", "tlb-hit"].includes(kind)) access++;
      if (kind === "fault") faults++;
      if (kind === "tlb-hit") hits++;
      if (kind === "finish") finished++;
    }
    points.push(
      { cpu: done / (end || 1) / r.cfg.cores, faults, tlb: hits / (access || 1), makespan: finished }[
        key
      ],
    );
  }
  const max = Math.max(...points) || 1;
  const d = points.map((v, i) => (i ? "L" : "M") + i * 2.5 + "," + (31 - (v * 28) / max)).join(" ");
  return `<svg class="spark" aria-hidden="true" viewBox="0 0 100 34" preserveAspectRatio="none"><defs><linearGradient id="g${key}" x2="0" y2="1"><stop stop-color="var(--c)" stop-opacity=".22"/><stop offset="1" stop-color="var(--c)" stop-opacity="0"/></linearGradient></defs><path d="${d} L100 34H0Z" fill="url(#g${key})"/><path d="${d}" stroke="var(--c)" stroke-width="2" fill="none" vector-effect="non-scaling-stroke"/></svg>`;
}
function fmt(k, v) {
  if (["cpu", "tlb", "diskPct"].includes(k)) return v.toFixed(1) + "%";
  return Number.isInteger(v) ? v : v.toFixed(k === "throughput" ? 4 : 2);
}
function summary(r) {
  return [
    workloads[r.cfg.workload].split(" ·")[0],
    algorithms[r.cfg.algorithm],
    r.cfg.cores + " core" + (+r.cfg.cores === 1 ? "" : "s"),
    policy[r.cfg.policy],
  ].join("  ·  ");
}
function render() {
  if (!current()) return;
  if (!$("lab").hidden) return showLab();
  if (comparing) return compare();
  $("diagnosis").innerHTML = analysisCard(current());
  const r = current();
  $("summary").textContent = summary(r);
  $("runLabel").textContent = active ? "Run B" : "Run A";
  $("metrics").innerHTML = Object.entries(metrics)
    .slice(0, 4)
    .map(([k, [name, ic, c]]) => {
      const off = k === "tlb" && !+r.cfg.tlb;
      return `<div class="card" style="--c:${c}" title="Full run · ${k === "makespan" ? "curve shows completed processes" : name}"><div class="tag">${icon(ic)}${name}</div><div class="value">${off ? "Off" : fmt(k, r.metrics[k])}${k === "makespan" ? " <small>ticks</small>" : ""}</div>${off ? "" : spark(r, k)}</div>`;
    })
    .join("");
  $("legend").innerHTML =
    r.jobs.map(([p]) => tag(p)).join("") + '<span class="tag"><i style="--c:#e9edf5"></i>Idle</span>';
  $("graph").dataset.range = "";
  $("seek").max = r.end;
  draw();
}

// CPU intervals include translation and switch overhead. Disk bands show service only.
function chart(r, start, stop, small = false) {
  const width = stop - start,
    steps = Math.min(width, small || innerWidth < 700 ? 4 : 8);
  let html = '<div class="chart"><div class="axis">';
  for (let i = 0; i <= steps; i++) {
    const offset = Math.round((i * width) / steps);
    html += `<span style="left:${(100 * offset) / width}%">${start + offset}</span>`;
  }
  html += '</div><div class="tracks">';
  r.tracks.forEach((list, j) => {
    const name = j === r.tracks.length - 1 ? "Disk" : "CPU " + j;
    html += '<div class="track"><label>' + name + "</label>";
    for (const { p, a, b } of list) {
      if (a >= stop || b <= start) continue;
      const x = Math.max(a, start),
        w = (100 * (Math.min(stop, b) - x)) / width;
      html += `<div class="bar" data-tip="${name} · P${p} · [${a}, ${b}) · ${b - a} ticks" style="--c:${color(p)};left:${(100 * (x - start)) / width}%;width:${w}%">${w > (small || innerWidth < 760 ? 12 : 4) ? "P" + p : ""}</div>`;
    }
    html += "</div>";
  });
  return html + "</div>" + (small ? "" : '<div class="cursor"></div>') + "</div>";
}
let start = 0,
  stop = 0;
function draw() {
  const r = current();
  const width = span || r.end;
  start = Math.max(0, Math.min(r.end - width, tick - Math.floor(width / 2)));
  stop = start + width;
  if ($("graph").dataset.range !== [active, start, stop, innerWidth].join("-")) {
    $("graph").innerHTML = chart(r, start, stop);
    $("graph").dataset.range = [active, start, stop, innerWidth].join("-");
  }
  const fault = r.events.find((e) => e[0] > tick && e[3] === "fault");
  $("fault").disabled = !fault;
  $("fault").onclick = () => {
    if (fault) jump(fault[0]);
  };
  $("graph").querySelector(".cursor").style.left = (100 * (tick - start)) / width + "%";
  $("time").textContent = tick + " / " + r.end;
  $("seek").value = tick;
  $("prev").disabled = tick === 0;
  $("next").disabled = tick === r.end;
  $("in").disabled = width <= 4;
  $("out").disabled = width === r.end;
  snapshot();
}
$("graph").onclick = (e) => {
  const b = $("graph").querySelector(".chart").getBoundingClientRect();
  jump(Math.round(start + ((e.clientX - b.left) / b.width) * (stop - start)));
};
document.onpointermove = (e) => {
  const tip = e.target.dataset.tip;
  $("tip").hidden = !tip;
  if (tip) {
    $("tip").textContent = tip;
    $("tip").style.left = Math.min(innerWidth - 235, e.clientX + 8) + "px";
    $("tip").style.top = Math.max(4, e.clientY - 40) + "px";
  }
};
$("in").onclick = () => {
  span = Math.min(current().end, Math.max(4, Math.ceil((span || current().end) / 2)));
  draw();
};
$("out").onclick = () => {
  span = Math.min(current().end, span * 2);
  draw();
};
$("fit").onclick = () => {
  span = 0;
  draw();
};
function pause() {
  clearInterval(timer);
  timer = null;
  $("play").innerHTML = icon("play");
  $("play").ariaLabel = "Play";
}
function jump(t) {
  pause();
  tick = Math.max(0, Math.min(current().end, t));
  draw();
}
function play() {
  if (timer) return pause();
  if (tick >= current().end) jump(0);
  $("play").innerHTML = icon("pause");
  $("play").ariaLabel = "Pause";
  const speed = parseFloat($("speed").value);
  timer = setInterval(
    () => {
      tick = Math.min(current().end, tick + Math.max(1, speed / 4));
      draw();
      if (tick === current().end) pause();
    },
    Math.max(50, 400 / speed),
  );
}
$("play").onclick = play;
$("speed").onchange = () => {
  if (timer) {
    pause();
    play();
  }
};
$("seek").oninput = (e) => jump(+e.target.value);
$("restart").onclick = () => jump(0);
$("prev").onclick = () => jump(tick - 1);
$("next").onclick = () => jump(tick + 1);
document.onkeydown = (e) => {
  if (
    !$("lab").hidden ||
    $("editor").open ||
    comparing ||
    !current() ||
    e.target.closest("input,select,summary") ||
    (e.key === " " && e.target.closest("button,[role=button]"))
  )
    return;
  if (e.key === " ") {
    e.preventDefault();
    play();
  }
  if (e.key === "ArrowRight") jump(tick + 1);
  if (e.key === "ArrowLeft") jump(tick - 1);
};

// Rebuild the visible instant from the trace so reverse seeks are deterministic.
const kinds = {
  arrive: "Arrived",
  dispatch: "Dispatched",
  switch: "Context switch",
  preempt: "Preempted",
  quantum: "Slice expired",
  finish: "Finished",
  boost: "Priority boost",
  "io-block": "I/O started",
  "io-ready": "I/O complete",
  fault: "Page fault",
  walk: "Page walk",
  "disk-block": "Disk request",
  "page-ready": "Page loaded",
  evict: "Evicted",
  "tlb-hit": "TLB hit",
  retire: "Access complete",
};
const memory = ["fault", "walk", "disk-block", "page-ready", "evict", "tlb-hit", "retire"];
function table(head, rows) {
  const row = (cells, cell) =>
    "<tr>" + cells.map((c) => "<" + cell + ">" + c + "</" + cell + ">").join("") + "</tr>";
  return (
    "<thead>" + row(head, "th") + "</thead><tbody>" + rows.map((r) => row(r, "td")).join("") + "</tbody>"
  );
}
function snapshot() {
  const r = current(),
    frames = Array(+r.cfg.frames).fill(null),
    tlb = [],
    state = {},
    events = [];
  const filter = $("filter").value;
  for (const [t, c, p, k, v, d, f] of r.events) {
    if (t > tick) break;
    const id = "P" + p + " · " + v;
    if (k === "page-ready") frames[f] = { id, p };
    if (["page-ready", "walk", "tlb-hit", "evict"].includes(k)) {
      const index = tlb.findIndex((x) => x.id === id);
      if (index >= 0) tlb.splice(index, 1);
      if (k !== "evict" && +r.cfg.tlb) {
        tlb.unshift({ id, p, frame: frames.findIndex((x) => x?.id === id) });
        if (tlb.length > +r.cfg.tlb) tlb.pop();
      }
    }
    if (["arrive", "page-ready", "io-ready", "preempt", "quantum"].includes(k)) state[p] = "Ready";
    if (k === "dispatch" || k === "tlb-hit" || k === "retire") state[p] = "CPU " + c;
    if (k === "switch" && d) state[p] = "Switching";
    if (k === "walk" && d) state[p] = "Walking";
    if (k === "fault") state[p] = "Fault";
    if (k === "finish") state[p] = "Finished";
    if (k === "disk-block") state[p] = tick < t + d - r.cfg["disk-ticks"] ? "Disk queue" : "Disk I/O";
    if (k === "io-block") state[p] = "I/O";
    if (
      (filter === "Memory" && !memory.includes(k)) ||
      (filter === "Scheduling" && memory.includes(k)) ||
      (filter === "Faults" && k !== "fault")
    )
      continue;
    events.push([t, p, k, v, c, d, f]);
  }
  const ready = r.jobs.filter(([p]) => state[p] === "Ready").map(([p]) => tag(p));
  const queue = r.events
    .filter(
      ([t, , p, k, d, len]) => k === "disk-block" && t <= tick && tick < t + len - r.cfg["disk-ticks"],
    )
    .map(([, , p]) => tag(p));
  $("queues").innerHTML =
    "<div>Ready " +
    (ready.join("") || "—") +
    "</div><div>Disk queue " +
    (queue.join("") || "—") +
    "</div>";
  const occupied = frames.filter(Boolean).length;
  $("occupied").textContent = occupied + " / " + frames.length + " frames";
  $("tlbCount").textContent = +r.cfg.tlb ? tlb.length + " / " + r.cfg.tlb + " entries" : "Disabled";
  const tile = (x, title) =>
    `<div class="tile ${x ? "" : "empty"}" style="--c:${color(x?.p)}" title="${x ? x.id.replace(" · ", " page ") : "Empty"}"><small>${title}</small>${x?.id || "—"}</div>`;
  $("frames").innerHTML = frames.map((x, i) => tile(x, "F" + i)).join("");
  $("tlb").innerHTML = Array.from({ length: +r.cfg.tlb }, (_, i) =>
    tile(tlb[i], tlb[i] ? "→ F" + tlb[i].frame : "Free"),
  ).join("");
  $("events").innerHTML =
    events
      .slice(-200)
      .reverse()
      .map(
        ([t, p, k, v, c, d, f]) =>
          `<button data-tick="${t}" class="${t === tick ? "now" : ""}"><code>t=${t}</code><b style="--c:${color(p)}">${p > 0 ? "P" + p : "OS"}</b><span>${kinds[k] || k}${v >= 0 ? " · page " + v : ""}${f >= 0 ? " → F" + f : ""}${c >= 0 ? " · CPU " + c : ""}${d ? " · " + d + "t" : ""}</span></button>`,
      )
      .join("") || "No matching events yet";
  $("process").innerHTML = table(
    [
      "Process",
      "State",
      "Arrival",
      "Finish",
      "Ready wait",
      "Response",
      "Faults",
      "Disk wait",
      "References",
    ],
    r.jobs.map(([p, ...values]) => [tag(p), state[p] || "Pending", ...values]),
  );
}
$("filter").onchange = snapshot;
$("events").onclick = (e) => {
  const btn = e.target.closest("button");
  if (btn) {
    jump(+btn.dataset.tick);
    $("events").scrollTop = 0;
  }
};

// Both comparisons use a common time scale and signed changes in the original units.
function compare() {
  const [a, b] = runs;
  const diff = Object.keys(defaults).filter((k) => String(a.cfg[k]) !== String(b.cfg[k]));
  if (a.cfg.jobs !== b.cfg.jobs) diff.push("jobs");
  const fixed = a.cfg.workload === "contention";
  const changed = diff.some(
    (k) => k === "jobs" || k === "workload" || (!fixed && ["regions", "seed", "locality"].includes(k)),
  );
  $("fair").textContent = changed
    ? "Different workload inputs. Changes may also reflect the reference streams."
    : "Same workload and address streams · timelines share a tick scale";
  $("fair").className = changed ? "bad" : "";
  $("pair").innerHTML = runs
    .map(
      (r, i) =>
        `<article><div class="line"><h2>Run ${i ? "B" : "A"}</h2><button class="border" data-open="${i}">View replay →</button></div><p>${summary(r)}<br>${r.cfg.frames} frames · ${r.cfg.tlb} TLB entries · ${r.end} ticks</p>${chart(r, 0, Math.max(a.end, b.end), true)}</article>`,
    )
    .join("");
  $("results").innerHTML = table(
    ["Metric", "Run A", "Run B", "Δ"],
    Object.entries(metrics).map(([k, [title]]) => {
      const off = (r) => k === "tlb" && !+r.cfg.tlb;
      const values = runs.map((r) => (off(r) ? "Off" : fmt(k, r.metrics[k])));
      const d = b.metrics[k] - a.metrics[k],
        better = ["cpu", "tlb", "throughput"].includes(k) ? d > 0 : d < 0;
      const pct = ["cpu", "tlb", "diskPct"].includes(k);
      const neutral = ["switches", "references", "diskPct", "io"].includes(k);
      const delta = pct ? d.toFixed(2) + " pp" : fmt(k, d);
      return [
        title,
        ...values,
        off(a) || off(b)
          ? "—"
          : `<b class="${!d || neutral ? "" : better ? "good" : "bad"}">${d > 0 ? "+" : ""}${delta}</b>`,
      ];
    }),
  );
  $("diff").innerHTML = diff.length
    ? table(
        ["Setting", "Run A", "Run B"],
        diff.map((k) => [
          labels[k] || "Process rows",
          ...runs.map((r) =>
            k === "jobs"
              ? r.cfg.jobs || "Preset"
              : ({ algorithm: algorithms, workload: workloads, policy }[k]?.[r.cfg[k]] ?? r.cfg[k]),
          ),
        ]),
      )
    : "<tbody><tr><td>Identical configurations</td></tr></tbody>";
}
$("pair").onclick = (e) => {
  if (e.target.hasAttribute("data-open")) {
    choose(+e.target.dataset.open);
    view(false);
  }
};
$("export").onclick = () => csv(runs, "runs");
function csv(data, name) {
  const headers = {
    tlb: "tlb_hit_pct",
    cpu: "useful_cpu_pct",
    wait: "avg_ready_wait",
    response: "avg_response",
    turnaround: "avg_turnaround",
    queue: "queue_wait",
    disk: "disk_wait",
    diskPct: "disk_busy_pct",
    switchTime: "switch_ticks_total",
    service: "disk_service",
    ready: "ready_wait_total",
    io: "io_bursts_total",
    walk: "walk_ticks",
  };
  const rows = [
    ["run", "jobs", ...Object.keys(defaults), ...Object.keys(metrics).map((k) => headers[k] || k)],
    ...data.map((r, i) => [
      name === "runs" ? (i ? "B" : "A") : i + 1,
      r.cfg.jobs || "",
      ...Object.keys(defaults).map((k) => r.cfg[k]),
      ...Object.keys(metrics).map((k) => (k === "tlb" && !+r.cfg.tlb ? "" : r.metrics[k])),
    ]),
  ];
  const link = document.createElement("a");
  link.href = URL.createObjectURL(
    new Blob([rows.map((row) => row.join(",")).join("\n") + "\n"], { type: "text/csv" }),
  );
  link.download = "kernelscope-" + name + ".csv";
  link.click();
  setTimeout(() => URL.revokeObjectURL(link.href), 1000);
}
