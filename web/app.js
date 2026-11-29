/* ============================================================================
 *  Urban Traffic Signal Coordinator — Interactive Visualizer & Max-Flow Engine
 *  Author: Vedansh Singh
 * ========================================================================== */

const INF_CAP = 1e15;
const MAX_CAP = 1e9;
const BRUTE_MAX_NODES = 16;

// ---- Built-in Presets ----
const PRESETS = {
  city: `# Sample city network (Dehradun corridor model; capacities in vehicles/min)
NODE,ISBT
NODE,Rispana
NODE,Premnagar
NODE,Dilaram
NODE,Survey
NODE,Ballupur
NODE,ClockTower
NODE,RaceCourse
NODE,Rajpur
NODE,MussoorieRd
ENTRY,ISBT,30
ENTRY,Rispana,25
ENTRY,Premnagar,20
EXIT,Rajpur
EXIT,MussoorieRd
edge_id,from_node,to_node,capacity,time_window,road_type,status
R1,ISBT,ClockTower,22,peak,arterial,open
R2,ISBT,Dilaram,12,peak,collector,open
R3,Rispana,Survey,15,peak,arterial,open
R4,Rispana,Dilaram,10,peak,collector,open
R5,Premnagar,Ballupur,14,peak,arterial,open
R6,Premnagar,Survey,8,peak,collector,open
R7,Dilaram,ClockTower,9,peak,collector,open
R8,Survey,ClockTower,12,peak,arterial,open
R9,Survey,RaceCourse,10,peak,collector,open
R10,Ballupur,RaceCourse,9,peak,collector,open
R11,Ballupur,Dilaram,6,peak,local,open
R12,RaceCourse,ClockTower,7,peak,local,closed
R13,ClockTower,Rajpur,20,peak,arterial,open
R14,ClockTower,MussoorieRd,10,peak,arterial,incident
R15,RaceCourse,Rajpur,10,peak,collector,open
R16,RaceCourse,MussoorieRd,8,peak,collector,open`,

  small: `edge_id,from,to,capacity,status
E1,N1,N2,10,open
E2,N1,N3,8,open
E3,N2,N3,2,open
E4,N2,N4,8,open
E5,N3,N4,9,open`,

  invalid: `# Validation & Data Cleaning Demo
NODE,A
NODE,B
NODE,C
NODE,T
ENTRY,A,14
ENTRY,B,6
EXIT,T
edge_id,from_node,to_node,capacity,time_window,road_type,status
R1,A,B,5,peak,arterial,open
R2,A,B,3,peak,arterial,open
R3,B,T,-4,peak,arterial,open
R4,B,GhostNode,6,peak,collector,open
R5,B,B,6,peak,local,open
R6,B,T,,peak,arterial,open
R7,A,C,9,peak,collector,closed
R8,C,T,abc,peak,local,open
R9,A,T,6,peak,arterial,incident
R10,B,T,8,peak,arterial,open
R11,C,T,7,peak,collector,unknown_status`
};

const CITY_COORDS = {
  ISBT: [140, 125],
  Rispana: [140, 265],
  Premnagar: [140, 405],
  Dilaram: [340, 115],
  Survey: [340, 265],
  Ballupur: [340, 415],
  ClockTower: [545, 175],
  RaceCourse: [545, 365],
  Rajpur: [740, 175],
  MussoorieRd: [740, 365]
};

const SMALL_COORDS = {
  N1: [160, 260],
  N2: [430, 130],
  N3: [430, 390],
  N4: [700, 260]
};

// ---- Data Ingestion & Validation ----
function parseCSV(text, sourceName) {
  const ds = {
    source: sourceName,
    names: [],
    nameToId: new Map(),
    roads: [],
    entries: [],
    exits: [],
    linesRead: 0,
    accepted: 0,
    rejected: 0,
    merged: 0,
    closedRoads: 0,
    log: []
  };

  const lines = text.split(/\r?\n/);
  let sawNode = false;
  let compact5 = false;

  const reject = (lineNo, why) => {
    ds.rejected++;
    ds.log.push({ type: "err", text: `line ${lineNo}: REJECTED - ${why}` });
  };

  const addNode = (name) => {
    if (ds.nameToId.has(name)) return ds.nameToId.get(name);
    const id = ds.names.length;
    ds.names.push(name);
    ds.nameToId.set(name, id);
    return id;
  };

  lines.forEach((raw, idx) => {
    const lineNo = idx + 1;
    const s = raw.trim();
    if (!s || s.startsWith("#")) return;
    const f = s.split(",").map((x) => x.trim());
    if (f[0] === "edge_id") {
      if (f.length === 5 && f[4] === "status") compact5 = true;
      return;
    }
    ds.linesRead++;

    if (f[0] === "NODE") {
      sawNode = true;
      if (!f[1]) return reject(lineNo, "NODE has no name");
      if (ds.nameToId.has(f[1])) {
        ds.accepted++;
        ds.log.push({ type: "warn", text: `line ${lineNo}: warning - node ${f[1]} declared twice, ignored` });
        return;
      }
      addNode(f[1]);
      ds.accepted++;
      return;
    }

    if (f[0] === "ENTRY") {
      if (f.length < 3 || f[2] === "") return reject(lineNo, "ENTRY has no demand");
      const node = ds.nameToId.get(f[1]);
      if (node === undefined) return reject(lineNo, "ENTRY uses unknown node");
      const dem = Number(f[2]);
      if (!Number.isInteger(dem) || dem < 0 || dem > MAX_CAP) return reject(lineNo, "ENTRY demand invalid");
      ds.entries.push({ node, demand: dem });
      ds.accepted++;
      return;
    }

    if (f[0] === "EXIT") {
      const node = f[1] ? ds.nameToId.get(f[1]) : undefined;
      if (node === undefined) return reject(lineNo, "EXIT uses unknown node");
      ds.exits.push(node);
      ds.accepted++;
      return;
    }

    if (f.length < 4) return reject(lineNo, "too few fields in road record");
    const id = f[0];
    const fromName = f[1];
    const toName = f[2];
    const capStr = f[3];
    let window = "peak", type = "road", status = "open";
    if (compact5 || (f.length === 5 && ["open", "closed", "incident"].includes(f[4]))) {
      status = f[4] || "open";
      type = "arterial";
    } else {
      window = f[4] || "peak";
      type = f[5] || "road";
      status = f[6] || "open";
    }

    if (!id || !fromName || !toName) return reject(lineNo, "missing road id or endpoint");
    let u = ds.nameToId.get(fromName);
    let v = ds.nameToId.get(toName);
    if (!sawNode) {
      if (u === undefined) u = addNode(fromName);
      if (v === undefined) v = addNode(toName);
    }
    if (u === undefined || v === undefined) return reject(lineNo, "unknown node");
    if (u === v) return reject(lineNo, "self loop");
    if (capStr === "") return reject(lineNo, "missing capacity");
    if (!/^-?\d+$/.test(capStr)) return reject(lineNo, "capacity is not a number");
    let cap = Number(capStr);
    if (cap < 0) return reject(lineNo, "negative capacity");
    if (cap > MAX_CAP) return reject(lineNo, "capacity too large (> 1e9)");
    if (!["open", "closed", "incident"].includes(status)) return reject(lineNo, "status must be open / closed / incident");

    if (status === "closed") {
      cap = 0;
      ds.closedRoads++;
      ds.log.push({ type: "warn", text: `line ${lineNo}: note - road ${id} is closed, capacity set to 0` });
    } else if (status === "incident") {
      ds.log.push({ type: "warn", text: `line ${lineNo}: note - road ${id} has an incident, verify capacity` });
    }

    const dup = ds.roads.find((r) => r.from === u && r.to === v);
    if (dup) {
      dup.cap += cap;
      dup.origCap = dup.cap;
      ds.merged++;
      ds.accepted++;
      ds.log.push({ type: "warn", text: `line ${lineNo}: warning - duplicate ${fromName}->${toName}, merged into ${dup.id}` });
      return;
    }

    ds.roads.push({ id, from: u, to: v, cap, origCap: cap, window, type, status, origStatus: status });
    ds.accepted++;
  });

  if (!sawNode && ds.names.length > 0) {
    ds.log.push({ type: "ok", text: `note - auto-registered ${ds.names.length} junctions from edge list` });
    inferEntriesAndExits(ds);
  }
  return ds;
}

function parseJSONNetwork(text, sourceName) {
  const raw = JSON.parse(text);
  const ds = {
    source: sourceName,
    names: [],
    nameToId: new Map(),
    roads: [],
    entries: [],
    exits: [],
    linesRead: 0,
    accepted: 0,
    rejected: 0,
    merged: 0,
    closedRoads: 0,
    log: []
  };

  (raw.nodes || []).forEach((n) => {
    ds.linesRead++;
    if (!ds.nameToId.has(n)) {
      ds.nameToId.set(n, ds.names.length);
      ds.names.push(n);
    }
    ds.accepted++;
  });

  (raw.entries || []).forEach((e, idx) => {
    ds.linesRead++;
    const u = ds.nameToId.get(e.node);
    if (u === undefined || typeof e.demand !== "number" || e.demand < 0) {
      ds.rejected++;
      ds.log.push({ type: "err", text: `entry[${idx}]: REJECTED - invalid entry` });
    } else {
      ds.entries.push({ node: u, demand: e.demand });
      ds.accepted++;
    }
  });

  (raw.exits || []).forEach((name, idx) => {
    ds.linesRead++;
    const u = ds.nameToId.get(name);
    if (u === undefined) {
      ds.rejected++;
      ds.log.push({ type: "err", text: `exit[${idx}]: REJECTED - unknown node` });
    } else {
      ds.exits.push(u);
      ds.accepted++;
    }
  });

  (raw.roads || []).forEach((r, idx) => {
    ds.linesRead++;
    const u = ds.nameToId.get(r.from);
    const v = ds.nameToId.get(r.to);
    const status = r.status || "open";
    let cap = Number(r.capacity);
    if (u === undefined || v === undefined || u === v || !Number.isFinite(cap) || cap < 0) {
      ds.rejected++;
      ds.log.push({ type: "err", text: `road[${idx}]: REJECTED - invalid road` });
      return;
    }
    if (status === "closed") {
      cap = 0;
      ds.closedRoads++;
      ds.log.push({ type: "warn", text: `road ${r.id}: closed, capacity set to 0` });
    }
    ds.roads.push({
      id: r.id || `R${idx + 1}`,
      from: u,
      to: v,
      cap,
      origCap: cap,
      window: r.window || "peak",
      type: r.type || "road",
      status,
      origStatus: status
    });
    ds.accepted++;
  });

  return ds;
}

function inferEntriesAndExits(ds) {
  const n = ds.names.length;
  const inDeg = new Int32Array(n);
  const outDeg = new Int32Array(n);
  const outCap = new Array(n).fill(0);
  ds.roads.forEach((r) => {
    inDeg[r.to]++;
    outDeg[r.from]++;
    outCap[r.from] += r.cap;
  });
  if (ds.entries.length === 0) {
    for (let u = 0; u < n; u++) {
      if (inDeg[u] === 0 && outDeg[u] > 0) {
        ds.entries.push({ node: u, demand: outCap[u] });
        ds.log.push({ type: "ok", text: `auto-inferred ENTRY ${ds.names[u]} (demand ${outCap[u]})` });
      }
    }
    if (ds.entries.length === 0 && n > 0) ds.entries.push({ node: 0, demand: outCap[0] || 100 });
  }
  if (ds.exits.length === 0) {
    for (let u = 0; u < n; u++) {
      if (outDeg[u] === 0 && inDeg[u] > 0) {
        ds.exits.push(u);
        ds.log.push({ type: "ok", text: `auto-inferred EXIT ${ds.names[u]}` });
      }
    }
    if (ds.exits.length === 0 && n > 1) ds.exits.push(n - 1);
  }
}

function generateGrid(rows, cols) {
  let seed = 12345;
  const rnd = (lo, hi) => {
    seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0;
    return lo + ((seed >>> 8) % (hi - lo + 1));
  };
  const ds = {
    source: `synthetic grid ${rows}x${cols}`,
    names: [],
    nameToId: new Map(),
    roads: [],
    entries: [],
    exits: [],
    linesRead: 0,
    accepted: 0,
    rejected: 0,
    merged: 0,
    closedRoads: 0,
    log: [{ type: "ok", text: `generated ${rows}x${cols} synthetic road grid (seed 12345)` }]
  };
  for (let i = 0; i < rows * cols; i++) {
    const name = `N${i}`;
    ds.nameToId.set(name, i);
    ds.names.push(name);
  }
  let k = 0;
  const addBoth = (u, v) => {
    const c1 = rnd(5, 30);
    const c2 = rnd(5, 30);
    ds.roads.push({ id: `G${++k}`, from: u, to: v, cap: c1, origCap: c1, window: "peak", type: "street", status: "open", origStatus: "open" });
    ds.roads.push({ id: `G${++k}`, from: v, to: u, cap: c2, origCap: c2, window: "peak", type: "street", status: "open", origStatus: "open" });
  };
  for (let r = 0; r < rows; r++) {
    for (let c = 0; c < cols; c++) {
      const u = r * cols + c;
      if (c + 1 < cols) addBoth(u, u + 1);
      if (r + 1 < rows) addBoth(u, u + cols);
    }
  }
  for (let r = 0; r < rows; r++) {
    ds.entries.push({ node: r * cols, demand: 40 });
    ds.exits.push(r * cols + cols - 1);
  }
  ds.linesRead = ds.accepted = ds.names.length + ds.roads.length + ds.entries.length + ds.exits.length;
  return ds;
}

// ---- Flow Network & Algorithms ----
function buildGraph(ds) {
  const nReal = ds.names.length;
  const S = nReal;
  const T = nReal + 1;
  const n = nReal + 2;
  const edges = [];
  const adj = Array.from({ length: n }, () => []);

  const addEdge = (u, v, cap, roadIdx) => {
    const e = edges.length;
    edges.push({ from: u, to: v, cap, orig: cap, roadIdx });
    edges.push({ from: v, to: u, cap: 0, orig: 0, roadIdx });
    adj[u].push(e);
    adj[v].push(e + 1);
  };

  ds.roads.forEach((r, idx) => addEdge(r.from, r.to, r.cap, idx));
  ds.entries.forEach((en) => addEdge(S, en.node, en.demand, -1));
  ds.exits.forEach((ex) => addEdge(ex, T, INF_CAP, -1));

  adj.forEach((list) =>
    list.sort((a, b) => (edges[a].to !== edges[b].to ? edges[a].to - edges[b].to : a - b))
  );

  return { ds, n, nReal, S, T, edges, adj };
}

function resetGraph(g) {
  for (let e = 0; e < g.edges.length; e++) g.edges[e].cap = g.edges[e].orig;
}

function runEdmondsKarp(g, recordTrace = false) {
  const n = g.n;
  const parent = new Int32Array(n);
  const queue = new Int32Array(n);
  let flow = 0;
  const cnt = { searches: 0, augmentations: 0, relaxations: 0 };
  const steps = [];

  while (true) {
    parent.fill(-1);
    parent[g.S] = -2;
    let head = 0, tail = 0;
    queue[tail++] = g.S;
    cnt.searches++;
    let found = false;

    while (head < tail && !found) {
      const u = queue[head++];
      for (const e of g.adj[u]) {
        const edge = g.edges[e];
        cnt.relaxations++;
        if (edge.cap > 0 && parent[edge.to] === -1) {
          parent[edge.to] = e;
          if (edge.to === g.T) {
            found = true;
            break;
          }
          queue[tail++] = edge.to;
        }
      }
    }
    if (!found) break;

    let b = Infinity;
    const pathEdges = [];
    const pathNodes = [];
    for (let v = g.T; v !== g.S; v = g.edges[parent[v]].from) {
      const e = parent[v];
      pathEdges.push(e);
      pathNodes.push(v);
      if (g.edges[e].cap < b) b = g.edges[e].cap;
    }
    pathNodes.push(g.S);
    pathNodes.reverse();
    pathEdges.reverse();

    for (const e of pathEdges) {
      g.edges[e].cap -= b;
      g.edges[e ^ 1].cap += b;
    }
    flow += b;
    cnt.augmentations++;

    if (recordTrace) {
      const roadFlows = g.ds.roads.map((_, idx) => {
        const e = 2 * idx;
        return g.edges[e].orig - g.edges[e].cap;
      });
      steps.push({
        step: cnt.augmentations,
        pathNodes,
        pathEdges,
        bottleneck: b,
        totalFlow: flow,
        roadFlows
      });
    }
  }
  return { flow, cnt, steps };
}

function runDinic(g) {
  const n = g.n;
  const level = new Int32Array(n);
  const queue = new Int32Array(n);
  const cur = new Int32Array(n);
  const stack = new Int32Array(n);
  const parent = new Int32Array(n);
  let flow = 0;
  const cnt = { searches: 0, augmentations: 0, relaxations: 0 };

  while (true) {
    level.fill(-1);
    level[g.S] = 0;
    let head = 0, tail = 0;
    queue[tail++] = g.S;
    cnt.searches++;
    while (head < tail) {
      const u = queue[head++];
      for (const e of g.adj[u]) {
        const edge = g.edges[e];
        cnt.relaxations++;
        if (edge.cap > 0 && level[edge.to] === -1) {
          level[edge.to] = level[u] + 1;
          queue[tail++] = edge.to;
        }
      }
    }
    if (level[g.T] === -1) break;
    cur.fill(0);

    while (true) {
      let sp = 0;
      let found = false;
      stack[sp++] = g.S;
      parent[g.S] = -2;
      while (sp > 0) {
        const u = stack[sp - 1];
        if (u === g.T) { found = true; break; }
        let advanced = false;
        const adjU = g.adj[u];
        while (cur[u] < adjU.length) {
          const e = adjU[cur[u]];
          const edge = g.edges[e];
          cnt.relaxations++;
          if (edge.cap > 0 && level[edge.to] === level[u] + 1) {
            parent[edge.to] = e;
            stack[sp++] = edge.to;
            advanced = true;
            break;
          }
          cur[u]++;
        }
        if (!advanced) {
          level[u] = -1;
          sp--;
          if (sp > 0) cur[stack[sp - 1]]++;
        }
      }
      if (!found) break;

      let b = Infinity;
      for (let v = g.T; v !== g.S; v = g.edges[parent[v]].from) {
        b = Math.min(b, g.edges[parent[v]].cap);
      }
      for (let v = g.T; v !== g.S; v = g.edges[parent[v]].from) {
        const e = parent[v];
        g.edges[e].cap -= b;
        g.edges[e ^ 1].cap += b;
      }
      flow += b;
      cnt.augmentations++;
    }
  }
  return { flow, cnt };
}

function runDfsFordFulkerson(g) {
  const n = g.n;
  const parent = new Int32Array(n);
  const it = new Int32Array(n);
  const stack = new Int32Array(n);
  let flow = 0;
  const cnt = { searches: 0, augmentations: 0, relaxations: 0 };

  while (true) {
    parent.fill(-1);
    it.fill(0);
    parent[g.S] = -2;
    let sp = 0, found = false;
    stack[sp++] = g.S;
    cnt.searches++;
    while (sp > 0) {
      const u = stack[sp - 1];
      if (u === g.T) { found = true; break; }
      const adjU = g.adj[u];
      if (it[u] < adjU.length) {
        const e = adjU[it[u]++];
        const edge = g.edges[e];
        cnt.relaxations++;
        if (edge.cap > 0 && parent[edge.to] === -1) {
          parent[edge.to] = e;
          stack[sp++] = edge.to;
        }
      } else sp--;
    }
    if (!found) break;
    let b = Infinity;
    for (let v = g.T; v !== g.S; v = g.edges[parent[v]].from) b = Math.min(b, g.edges[parent[v]].cap);
    for (let v = g.T; v !== g.S; v = g.edges[parent[v]].from) {
      const e = parent[v];
      g.edges[e].cap -= b;
      g.edges[e ^ 1].cap += b;
    }
    flow += b;
    cnt.augmentations++;
  }
  return { flow, cnt };
}

function runGreedyShortest(g) {
  const n = g.n;
  const parent = new Int32Array(n);
  const queue = new Int32Array(n);
  let flow = 0;
  const cnt = { searches: 0, augmentations: 0, relaxations: 0 };

  while (true) {
    parent.fill(-1);
    parent[g.S] = -2;
    let head = 0, tail = 0, found = false;
    queue[tail++] = g.S;
    cnt.searches++;
    while (head < tail && !found) {
      const u = queue[head++];
      for (const e of g.adj[u]) {
        const edge = g.edges[e];
        cnt.relaxations++;
        if (edge.orig > 0 && edge.cap > 0 && parent[edge.to] === -1) {
          parent[edge.to] = e;
          if (edge.to === g.T) { found = true; break; }
          queue[tail++] = edge.to;
        }
      }
    }
    if (!found) break;
    let b = Infinity;
    for (let v = g.T; v !== g.S; v = g.edges[parent[v]].from) b = Math.min(b, g.edges[parent[v]].cap);
    for (let v = g.T; v !== g.S; v = g.edges[parent[v]].from) {
      const e = parent[v];
      g.edges[e].cap -= b;
      g.edges[e ^ 1].cap += b;
    }
    flow += b;
    cnt.augmentations++;
  }
  return { flow, cnt };
}

function computeMinCut(g) {
  const reach = new Uint8Array(g.n);
  const q = [g.S];
  reach[g.S] = 1;
  for (let i = 0; i < q.length; i++) {
    const u = q[i];
    for (const e of g.adj[u]) {
      const edge = g.edges[e];
      if (edge.cap > 0 && !reach[edge.to]) {
        reach[edge.to] = 1;
        q.push(edge.to);
      }
    }
  }
  let cutCap = 0;
  const cutRoads = new Set();
  for (let e = 0; e < g.edges.length; e += 2) {
    const edge = g.edges[e];
    if (edge.orig > 0 && reach[edge.from] && !reach[edge.to]) {
      cutCap += edge.orig;
      if (edge.roadIdx >= 0) cutRoads.add(edge.roadIdx);
    }
  }
  return { reach, cutCap, cutRoads };
}

function bruteForceMinCut(g) {
  const k = g.nReal;
  if (k > BRUTE_MAX_NODES) return null;
  const inR = new Uint8Array(g.n);
  let best = Infinity;
  let subsets = 0;
  const total = 1 << k;
  for (let mask = 0; mask < total; mask++) {
    for (let i = 0; i < k; i++) inR[i] = (mask >> i) & 1;
    inR[g.S] = 1;
    inR[g.T] = 0;
    let cut = 0;
    for (let e = 0; e < g.edges.length; e++) {
      const edge = g.edges[e];
      if (edge.orig > 0 && inR[edge.from] && !inR[edge.to]) cut += edge.orig;
    }
    if (cut < best) best = cut;
    subsets++;
  }
  return { best, subsets };
}

// ---- App State ----
const state = {
  presetKey: "city",
  ds: null,
  g: null,
  baselineFlow: null,
  result: null,
  minCut: null,
  coords: {},
  showST: false,
  selectedRoadIdx: null,
  traceStepIdx: -1, // -1 = steady state final flow
  playTimer: null
};

function computeLayout(ds, presetKey) {
  const coords = {};
  if (presetKey === "city") {
    for (const name of ds.names) {
      if (CITY_COORDS[name]) coords[name] = [...CITY_COORDS[name]];
    }
  } else if (presetKey === "small") {
    for (const name of ds.names) {
      if (SMALL_COORDS[name]) coords[name] = [...SMALL_COORDS[name]];
    }
  }

  if (Object.keys(coords).length === ds.names.length) {
    coords.SOURCE = [38, 260];
    coords.SINK = [822, 260];
    return coords;
  }

  // BFS-layered automatic layout for arbitrary CSV/JSON or grids
  const n = ds.names.length;
  const dist = new Array(n).fill(-1);
  const q = [];
  ds.entries.forEach((e) => {
    if (dist[e.node] === -1) { dist[e.node] = 0; q.push(e.node); }
  });
  if (q.length === 0 && n > 0) { dist[0] = 0; q.push(0); }

  const out = Array.from({ length: n }, () => []);
  ds.roads.forEach((r) => out[r.from].push(r.to));
  for (let i = 0; i < q.length; i++) {
    const u = q[i];
    for (const v of out[u]) {
      if (dist[v] === -1) { dist[v] = dist[u] + 1; q.push(v); }
    }
  }
  let maxLayer = 0;
  for (let i = 0; i < n; i++) {
    if (dist[i] === -1) dist[i] = 1;
    if (dist[i] > maxLayer) maxLayer = dist[i];
  }
  const layers = Array.from({ length: maxLayer + 1 }, () => []);
  for (let i = 0; i < n; i++) layers[dist[i]].push(i);

  const leftPad = 120, rightPad = 740, topPad = 75, botPad = 445;
  layers.forEach((nodes, li) => {
    const x = maxLayer === 0 ? 430 : leftPad + (li / maxLayer) * (rightPad - leftPad);
    nodes.forEach((u, idx) => {
      const y = nodes.length === 1 ? 260 : topPad + (idx / (nodes.length - 1)) * (botPad - topPad);
      coords[ds.names[u]] = [x, y];
    });
  });
  coords.SOURCE = [38, 260];
  coords.SINK = [822, 260];
  return coords;
}

function loadDataset(ds, presetKey = "custom") {
  stopPlayback();
  state.presetKey = presetKey;
  state.ds = ds;
  state.selectedRoadIdx = null;
  state.coords = computeLayout(ds, presetKey);
  state.baselineFlow = null;
  recompute(true);
}

function recompute(isInitial = false) {
  stopPlayback();
  state.g = buildGraph(state.ds);
  state.result = runEdmondsKarp(state.g, true);
  state.minCut = computeMinCut(state.g);
  if (isInitial || state.baselineFlow === null) {
    state.baselineFlow = state.result.flow;
  }
  state.traceStepIdx = -1;
  renderAll();
}

function stopPlayback() {
  if (state.playTimer) {
    clearInterval(state.playTimer);
    state.playTimer = null;
    document.getElementById("stepPlayBtn").textContent = "Play Trace";
  }
}

// ---- Rendering ----
function renderAll() {
  renderKPIs();
  renderGraphSVG();
  renderTraceBar();
  renderOfficerReport();
  renderWhatIfPanel();
  renderCleaningLog();
}

function renderKPIs() {
  const ds = state.ds;
  const flow = state.result.flow;
  const demand = ds.entries.reduce((s, e) => s + e.demand, 0);
  const unmet = Math.max(0, demand - flow);
  const pct = demand > 0 ? ((unmet / demand) * 100).toFixed(1) : "0.0";
  const delta = flow - state.baselineFlow;

  document.getElementById("kpiFlow").textContent = flow;
  document.getElementById("kpiDemand").textContent = demand;
  document.getElementById("kpiUnmet").textContent = unmet;
  document.getElementById("kpiUnmetPct").textContent = `${pct}% of entry demand`;
  document.getElementById("kpiCut").textContent = state.minCut.cutCap;
  document.getElementById("kpiCutMatch").textContent =
    state.minCut.cutCap === flow ? "verified: flow = min-cut" : "mismatch";

  const deltaEl = document.getElementById("kpiDelta");
  deltaEl.textContent = delta > 0 ? `+${delta}` : `${delta}`;
  deltaEl.style.color = delta > 0 ? "var(--emerald)" : delta < 0 ? "var(--crimson)" : "var(--muted)";
  document.getElementById("kpiDeltaSub").textContent =
    delta === 0 ? "matches initial baseline" : `vs baseline ${state.baselineFlow} veh/min`;
}

function renderTraceBar() {
  const steps = state.result.steps;
  const info = document.getElementById("traceInfo");
  if (state.traceStepIdx < 0) {
    info.textContent = `Steady-state optimal flow: ${state.result.flow} veh/min (${steps.length} augmenting paths total)`;
  } else if (state.traceStepIdx === 0 && steps.length === 0) {
    info.textContent = "No augmenting paths available (flow = 0).";
  } else {
    const st = steps[state.traceStepIdx];
    const labels = st.pathNodes.map((id) =>
      id === state.g.S ? "S" : id === state.g.T ? "T" : state.ds.names[id]
    );
    info.textContent = `Step ${st.step}/${steps.length}: ${labels.join(" \u2192 ")}  |  +${st.bottleneck} veh/min  |  total = ${st.totalFlow}`;
  }
}

function renderGraphSVG() {
  const svg = document.getElementById("networkSvg");
  const ds = state.ds;
  const g = state.g;
  const activeStep = state.traceStepIdx >= 0 ? state.result.steps[state.traceStepIdx] : null;
  const activeEdgeSet = new Set(activeStep ? activeStep.pathEdges : []);

  const hasReverse = new Set();
  ds.roads.forEach((r) => {
    if (ds.roads.some((o) => o.from === r.to && o.to === r.from)) {
      hasReverse.add(`${r.from}-${r.to}`);
    }
  });

  const defs = `
    <defs>
      <marker id="arr-norm" markerWidth="8" markerHeight="8" refX="7" refY="4" orient="auto">
        <path d="M0,1 L7,4 L0,7 Z" fill="#4b6289" />
      </marker>
      <marker id="arr-flow" markerWidth="8" markerHeight="8" refX="7" refY="4" orient="auto">
        <path d="M0,1 L7,4 L0,7 Z" fill="#38bdf8" />
      </marker>
      <marker id="arr-cut" markerWidth="9" markerHeight="9" refX="7" refY="4" orient="auto">
        <path d="M0,1 L7,4 L0,7 Z" fill="#f59e0b" />
      </marker>
      <marker id="arr-path" markerWidth="9" markerHeight="9" refX="7" refY="4" orient="auto">
        <path d="M0,1 L7,4 L0,7 Z" fill="#10b981" />
      </marker>
      <marker id="arr-closed" markerWidth="8" markerHeight="8" refX="7" refY="4" orient="auto">
        <path d="M0,1 L7,4 L0,7 Z" fill="#ef4444" />
      </marker>
    </defs>`;

  let html = defs;

  // Draw optional S -> Entry and Exit -> T links
  if (state.showST) {
    ds.entries.forEach((en, idx) => {
      const [x1, y1] = state.coords.SOURCE;
      const [x2, y2] = state.coords[ds.names[en.node]];
      const eSlot = 2 * (ds.roads.length + idx);
      const used = g.edges[eSlot].orig - g.edges[eSlot].cap;
      html += `<line x1="${x1}" y1="${y1}" x2="${x2}" y2="${y2}" stroke="#334155" stroke-width="1.6" stroke-dasharray="4 4" />`;
      html += `<text x="${(x1 + x2) / 2}" y="${(y1 + y2) / 2 - 6}" fill="#64748b" font-size="10" text-anchor="middle">${used}/${en.demand}</text>`;
    });
    ds.exits.forEach((ex) => {
      const [x1, y1] = state.coords[ds.names[ex]];
      const [x2, y2] = state.coords.SINK;
      html += `<line x1="${x1}" y1="${y1}" x2="${x2}" y2="${y2}" stroke="#334155" stroke-width="1.6" stroke-dasharray="4 4" />`;
    });
  }

  // Draw road edges
  ds.roads.forEach((r, idx) => {
    const [x1, y1] = state.coords[ds.names[r.from]];
    const [x2, y2] = state.coords[ds.names[r.to]];
    const dx = x2 - x1, dy = y2 - y1;
    const len = Math.hypot(dx, dy) || 1;
    const ux = dx / len, uy = dy / len;
    const rNode = ds.names.length > 20 ? 13 : 20;

    const sx = x1 + ux * rNode;
    const sy = y1 + uy * rNode;
    const ex = x2 - ux * (rNode + 5);
    const ey = y2 - uy * (rNode + 5);

    const curve = hasReverse.has(`${r.from}-${r.to}`) ? 20 : 0;
    const mx = (sx + ex) / 2 - uy * curve;
    const my = (sy + ey) / 2 + ux * curve;
    const dAttr = curve ? `M ${sx} ${sy} Q ${mx} ${my} ${ex} ${ey}` : `M ${sx} ${sy} L ${ex} ${ey}`;

    const eSlot = 2 * idx;
    const currentFlow = activeStep ? activeStep.roadFlows[idx] : g.edges[eSlot].orig - g.edges[eSlot].cap;
    const isCut = !activeStep && state.minCut.cutRoads.has(idx);
    const isAug = activeEdgeSet.has(eSlot) || activeEdgeSet.has(eSlot ^ 1);
    const isClosed = r.status === "closed" || r.cap === 0;
    const isSelected = state.selectedRoadIdx === idx;

    let stroke = "#4b6289";
    let marker = "url(#arr-norm)";
    let width = 2.2;
    let dash = "";

    if (isClosed) {
      stroke = "#ef4444";
      marker = "url(#arr-closed)";
      dash = "5 4";
    } else if (isAug) {
      stroke = "#10b981";
      marker = "url(#arr-path)";
      width = 4.0;
    } else if (isCut) {
      stroke = "#f59e0b";
      marker = "url(#arr-cut)";
      width = 3.8;
    } else if (currentFlow > 0) {
      stroke = "#38bdf8";
      marker = "url(#arr-flow)";
      width = 2.8;
    }

    if (isSelected) width += 1.8;

    html += `<g class="edge-group" data-road="${idx}" style="cursor:pointer">`;
    html += `<path d="${dAttr}" fill="none" stroke="transparent" stroke-width="14" />`;
    html += `<path d="${dAttr}" fill="none" stroke="${stroke}" stroke-width="${width}" ${dash ? `stroke-dasharray="${dash}"` : ""} marker-end="${marker}" />`;

    if (ds.roads.length <= 40) {
      const lx = curve ? (sx + 2 * mx + ex) / 4 : (sx + ex) / 2;
      const ly = curve ? (sy + 2 * my + ey) / 4 : (sy + ey) / 2;
      const pillBg = isCut ? "#78350f" : isAug ? "#064e3b" : isClosed ? "#450a0a" : "#0f172a";
      const pillStroke = isSelected ? "#ffffff" : stroke;
      html += `<rect x="${lx - 26}" y="${ly - 10}" width="52" height="18" rx="5" fill="${pillBg}" stroke="${pillStroke}" stroke-width="${isSelected ? 1.5 : 0.9}" />`;
      html += `<text x="${lx}" y="${ly + 2.5}" fill="#f8fafc" font-size="10.5" font-family="monospace" font-weight="700" text-anchor="middle">${currentFlow}/${r.cap}</text>`;
    }
    html += `</g>`;
  });

  // Draw S & T super-nodes if enabled
  if (state.showST) {
    [["SOURCE", "S", "#38bdf8"], ["SINK", "T", "#a78bfa"]].forEach(([key, label, col]) => {
      const [x, y] = state.coords[key];
      html += `<circle cx="${x}" cy="${y}" r="18" fill="#0f172a" stroke="${col}" stroke-width="2.5" />`;
      html += `<text x="${x}" y="${y + 4}" fill="${col}" font-size="13" font-weight="800" text-anchor="middle">${label}</text>`;
    });
  }

  // Draw junction nodes
  const entrySet = new Set(ds.entries.map((e) => e.node));
  const exitSet = new Set(ds.exits);
  const rNode = ds.names.length > 20 ? 13 : 20;

  ds.names.forEach((name, u) => {
    const [x, y] = state.coords[name];
    const inR = state.minCut.reach[u] === 1;
    const isEntry = entrySet.has(u);
    const isExit = exitSet.has(u);
    const ring = isEntry ? "#38bdf8" : isExit ? "#a78bfa" : inR ? "#0ea5e9" : "#64748b";
    const fill = inR ? "#10233f" : "#1b1a33";

    html += `<g class="node-group" data-node="${name}" style="cursor:grab">`;
    html += `<circle cx="${x}" cy="${y}" r="${rNode}" fill="${fill}" stroke="${ring}" stroke-width="2.6" />`;
    html += `<text x="${x}" y="${y + (ds.names.length > 20 ? 3.5 : 4)}" fill="#f1f5f9" font-size="${ds.names.length > 20 ? 9 : 11}" font-weight="700" text-anchor="middle">${name.slice(0, 10)}</text>`;
    html += `</g>`;
  });

  svg.innerHTML = html;

  // Bind click events on edges
  svg.querySelectorAll(".edge-group").forEach((el) => {
    el.addEventListener("click", (ev) => {
      ev.stopPropagation();
      state.selectedRoadIdx = Number(el.dataset.road);
      switchTab("whatif");
      renderGraphSVG();
      renderWhatIfPanel();
    });
  });

  // Bind drag events on nodes
  svg.querySelectorAll(".node-group").forEach((el) => {
    el.addEventListener("mousedown", (ev) => {
      const name = el.dataset.node;
      const pt = svg.createSVGPoint();
      const onMove = (mEv) => {
        pt.x = mEv.clientX;
        pt.y = mEv.clientY;
        const ctm = svg.getScreenCTM().inverse();
        const loc = pt.matrixTransform(ctm);
        state.coords[name] = [Math.max(30, Math.min(830, loc.x)), Math.max(30, Math.min(490, loc.y))];
        renderGraphSVG();
      };
      const onUp = () => {
        window.removeEventListener("mousemove", onMove);
        window.removeEventListener("mouseup", onUp);
      };
      window.addEventListener("mousemove", onMove);
      window.addEventListener("mouseup", onUp);
    });
  });
}

function renderOfficerReport() {
  const ds = state.ds;
  const g = state.g;
  const flow = state.result.flow;
  const demand = ds.entries.reduce((s, e) => s + e.demand, 0);
  const unmet = Math.max(0, demand - flow);
  const cutRoads = [...state.minCut.cutRoads];

  const adviceEl = document.getElementById("adviceList");
  const advice = [];
  if (unmet === 0) {
    advice.push({ cls: "ok", text: "All entry demand is served cleanly. No green-time extension needed." });
  } else if (cutRoads.length === 0) {
    advice.push({ cls: "info", text: "Throughput is capped at entry junctions rather than internal roads." });
  } else {
    cutRoads.slice(0, 8).forEach((idx) => {
      const r = ds.roads[idx];
      advice.push({
        cls: "",
        text: `Extend green time on Road ${r.id} (${ds.names[r.from]} \u2192 ${ds.names[r.to]}). Saturated at ${r.cap} veh/min.`
      });
    });
    advice.push({
      cls: "info",
      text: "Widening any road NOT in the minimum cut will not increase network throughput."
    });
  }
  adviceEl.innerHTML = advice.map((a) => `<li class="${a.cls}">${a.text}</li>`).join("");

  const bBody = document.querySelector("#bottleneckTable tbody");
  if (cutRoads.length === 0) {
    bBody.innerHTML = `<tr><td colspan="4" style="color:var(--muted)">No internal road bottlenecks.</td></tr>`;
  } else {
    bBody.innerHTML = cutRoads.map((idx) => {
      const r = ds.roads[idx];
      const f = g.edges[2 * idx].orig - g.edges[2 * idx].cap;
      return `<tr>
        <td class="mono">${r.id}</td>
        <td>${ds.names[r.from]} &rarr; ${ds.names[r.to]}</td>
        <td class="mono">${f} / ${r.cap}</td>
        <td><span class="pill cut">Min-Cut</span></td>
      </tr>`;
    }).join("");
  }

  const eBody = document.querySelector("#entryTable tbody");
  eBody.innerHTML = ds.entries.map((en, idx) => {
    const eSlot = 2 * (ds.roads.length + idx);
    const served = g.edges[eSlot].orig - g.edges[eSlot].cap;
    return `<tr>
      <td>${ds.names[en.node]}</td>
      <td class="mono">${en.demand}</td>
      <td class="mono">${served}</td>
      <td class="mono" style="color:${en.demand - served > 0 ? "var(--crimson)" : "var(--emerald)"}">${en.demand - served}</td>
    </tr>`;
  }).join("");
}

function renderWhatIfPanel() {
  const ds = state.ds;
  const g = state.g;
  const card = document.getElementById("selectedRoadCard");

  if (state.selectedRoadIdx !== null && ds.roads[state.selectedRoadIdx]) {
    const idx = state.selectedRoadIdx;
    const r = ds.roads[idx];
    const maxSlider = Math.max(40, r.origCap * 2, r.cap);
    card.innerHTML = `
      <div style="display:flex;justify-content:space-between;align-items:center;">
        <strong>${r.id}: ${ds.names[r.from]} &rarr; ${ds.names[r.to]}</strong>
        <span class="pill ${r.status}">${r.status}</span>
      </div>
      <div class="whatif-row">
        <label style="font-size:12px;color:var(--muted);">Capacity (green time): <strong class="mono">${r.cap}</strong> veh/min</label>
        <input type="range" id="capSlider" min="0" max="${maxSlider}" value="${r.cap}" style="flex:1;" />
      </div>
      <div class="whatif-row">
        <button id="toggleCloseBtn">${r.cap === 0 ? "Reopen Road" : "Simulate Closure (0)"}</button>
        <button id="boostCapBtn" class="primary">+50% Green Time</button>
      </div>`;

    document.getElementById("capSlider").addEventListener("input", (e) => {
      r.cap = Number(e.target.value);
      r.status = r.cap === 0 ? "closed" : "open";
      recompute(false);
    });
    document.getElementById("toggleCloseBtn").addEventListener("click", () => {
      if (r.cap === 0) {
        r.cap = r.origCap || 10;
        r.status = "open";
      } else {
        r.cap = 0;
        r.status = "closed";
      }
      recompute(false);
    });
    document.getElementById("boostCapBtn").addEventListener("click", () => {
      r.cap = Math.max(5, Math.round((r.cap || r.origCap || 10) * 1.5));
      r.status = "open";
      recompute(false);
    });
  }

  const tbody = document.querySelector("#roadEditorTable tbody");
  tbody.innerHTML = ds.roads.slice(0, 60).map((r, idx) => {
    const f = g.edges[2 * idx].orig - g.edges[2 * idx].cap;
    return `<tr>
      <td class="mono">${r.id}</td>
      <td>${ds.names[r.from]} &rarr; ${ds.names[r.to]}</td>
      <td class="mono">${f}/${r.cap}</td>
      <td><span class="pill ${r.status}">${r.status}</span></td>
      <td><button data-edit="${idx}" style="padding:3px 8px;font-size:11px;">Adjust</button></td>
    </tr>`;
  }).join("");

  tbody.querySelectorAll("button[data-edit]").forEach((btn) => {
    btn.addEventListener("click", () => {
      state.selectedRoadIdx = Number(btn.dataset.edit);
      renderGraphSVG();
      renderWhatIfPanel();
    });
  });
}

function renderCleaningLog() {
  const ds = state.ds;
  document.getElementById("cleaningSummary").innerHTML =
    `Source: <strong>${ds.source}</strong> &middot; Read: <strong>${ds.linesRead}</strong> &middot; Accepted: <strong style="color:var(--emerald)">${ds.accepted}</strong> &middot; Rejected: <strong style="color:var(--crimson)">${ds.rejected}</strong> &middot; Merged: <strong style="color:var(--amber)">${ds.merged}</strong> &middot; Closed: <strong>${ds.closedRoads}</strong>`;

  const box = document.getElementById("cleaningLogBox");
  if (ds.log.length === 0) {
    box.innerHTML = `<div class="log-ok">Data is clean. No anomalies detected.</div>`;
  } else {
    box.innerHTML = ds.log
      .map((item) => `<div class="log-${item.type}">${item.text}</div>`)
      .join("");
  }
}

function runBenchmarksUI() {
  const runs = Math.max(1, Math.min(200, Number(document.getElementById("benchRunsInput").value) || 15));
  const algos = [
    { name: "Edmonds-Karp", fn: (g) => runEdmondsKarp(g, false) },
    { name: "Dinic's", fn: (g) => runDinic(g) },
    { name: "DFS Ford-Fulk.", fn: (g) => runDfsFordFulkerson(g) },
    { name: "Greedy shortest", fn: (g) => runGreedyShortest(g) }
  ];

  const g = buildGraph(state.ds);
  const rows = algos.map((a) => {
    let sum = 0;
    let last = null;
    for (let i = 0; i < runs; i++) {
      resetGraph(g);
      const t0 = performance.now();
      last = a.fn(g);
      sum += performance.now() - t0;
    }
    return {
      name: a.name,
      flow: last.flow,
      meanMs: sum / runs,
      searches: last.cnt.searches,
      aug: last.cnt.augmentations,
      relax: last.cnt.relaxations
    };
  });

  const opt = rows[0].flow;
  const maxMs = Math.max(...rows.map((r) => r.meanMs), 1e-4);

  let html = `<table><thead><tr><th>Algorithm</th><th>Flow</th><th>Gap%</th><th>Mean ms</th><th>Searches</th><th>Augment.</th><th>Relaxations</th></tr></thead><tbody>`;
  rows.forEach((r) => {
    const gap = opt > 0 ? (((opt - r.flow) / opt) * 100).toFixed(2) : "0.00";
    html += `<tr>
      <td><strong>${r.name}</strong></td>
      <td class="mono">${r.flow}</td>
      <td class="mono">${gap}%</td>
      <td class="mono">${r.meanMs.toFixed(3)}</td>
      <td class="mono">${r.searches}</td>
      <td class="mono">${r.aug}</td>
      <td class="mono">${r.relax}</td>
    </tr>`;
  });
  html += `</tbody></table><div class="section-title">Mean Runtime Comparison</div>`;
  rows.forEach((r) => {
    const w = Math.max(5, Math.round((r.meanMs / maxMs) * 100));
    html += `<div class="bar-row"><span>${r.name}</span><div class="bar-track"><div class="bar-fill" style="width:${w}%"></div></div><span class="mono">${r.meanMs.toFixed(3)} ms</span></div>`;
  });

  const V = g.n;
  const E = g.edges.length / 2;
  const worst = V * E * E;
  html += `<div class="whatif-card" style="margin-top:12px;font-size:12px;">
    <strong>Asymptotic Check (Edmonds-Karp):</strong> V = ${V}, E = ${E}, theoretical worst-case V&middot;E&sup2; = ${worst.toLocaleString()}, measured relaxations = ${rows[0].relax.toLocaleString()} (${((rows[0].relax / (worst || 1)) * 100).toFixed(3)}% of worst case).
  </div>`;

  document.getElementById("benchOutput").innerHTML = html;
}

function runBruteForceUI() {
  const out = document.getElementById("bruteOutput");
  if (state.ds.names.length > BRUTE_MAX_NODES) {
    out.innerHTML = `<div class="whatif-card" style="color:var(--amber);">Brute-force min-cut examines 2<sup>V</sup> subsets (limit V &le; ${BRUTE_MAX_NODES}; current V = ${state.ds.names.length}).</div>`;
    return;
  }
  const t0 = performance.now();
  const res = bruteForceMinCut(state.g);
  const ms = (performance.now() - t0).toFixed(2);
  const match = res.best === state.result.flow;
  out.innerHTML = `<div class="whatif-card" style="border-color:${match ? "var(--emerald)" : "var(--crimson)"};">
    <strong>Brute-Force Min-Cut Verification:</strong> Examined ${res.subsets.toLocaleString()} cuts (2<sup>${state.ds.names.length}</sup>) in ${ms} ms.
    Smallest cut = <strong class="mono">${res.best}</strong>, Edmonds-Karp max flow = <strong class="mono">${state.result.flow}</strong> &mdash;
    <strong style="color:${match ? "var(--emerald)" : "var(--crimson)"}">${match ? "EXACT MATCH" : "MISMATCH"}</strong>
  </div>`;
}

function switchTab(tabName) {
  document.querySelectorAll(".tab-btn").forEach((b) => b.classList.toggle("active", b.dataset.tab === tabName));
  document.querySelectorAll(".tab-pane").forEach((p) => p.classList.toggle("active", p.id === `tab-${tabName}`));
}

// ---- Wire Controls ----
document.querySelectorAll(".tab-btn").forEach((btn) => {
  btn.addEventListener("click", () => switchTab(btn.dataset.tab));
});

document.getElementById("presetSelect").addEventListener("change", (e) => {
  const key = e.target.value;
  if (key === "grid5") loadDataset(generateGrid(5, 6), key);
  else loadDataset(parseCSV(PRESETS[key], `${key} preset`), key);
});

document.getElementById("fileInput").addEventListener("change", (e) => {
  const file = e.target.files[0];
  if (!file) return;
  const reader = new FileReader();
  reader.onload = () => {
    const text = String(reader.result);
    const ds = file.name.toLowerCase().endsWith(".json")
      ? parseJSONNetwork(text, file.name)
      : parseCSV(text, file.name);
    loadDataset(ds, "custom");
  };
  reader.readAsText(file);
});

document.getElementById("toggleSTBtn").addEventListener("click", (e) => {
  state.showST = !state.showST;
  e.target.textContent = state.showST ? "Hide S & T" : "Show S & T";
  renderGraphSVG();
});

document.getElementById("resetSimBtn").addEventListener("click", () => {
  state.ds.roads.forEach((r) => {
    r.cap = r.origCap;
    r.status = r.origStatus;
  });
  recompute(true);
});

document.getElementById("runBenchBtn").addEventListener("click", () => {
  switchTab("bench");
  runBenchmarksUI();
});

document.getElementById("benchGoBtn").addEventListener("click", runBenchmarksUI);
document.getElementById("bruteBtn").addEventListener("click", runBruteForceUI);

document.getElementById("stepResetBtn").addEventListener("click", () => {
  stopPlayback();
  state.traceStepIdx = -1;
  renderGraphSVG();
  renderTraceBar();
});

document.getElementById("stepNextBtn").addEventListener("click", () => {
  stopPlayback();
  const maxIdx = state.result.steps.length - 1;
  if (maxIdx < 0) return;
  state.traceStepIdx = Math.min(maxIdx, state.traceStepIdx + 1);
  renderGraphSVG();
  renderTraceBar();
});

document.getElementById("stepPrevBtn").addEventListener("click", () => {
  stopPlayback();
  if (state.traceStepIdx <= 0) state.traceStepIdx = -1;
  else state.traceStepIdx--;
  renderGraphSVG();
  renderTraceBar();
});

document.getElementById("stepPlayBtn").addEventListener("click", (e) => {
  if (state.playTimer) {
    stopPlayback();
    return;
  }
  if (state.result.steps.length === 0) return;
  if (state.traceStepIdx >= state.result.steps.length - 1) state.traceStepIdx = -1;
  e.target.textContent = "Pause";
  state.playTimer = setInterval(() => {
    if (state.traceStepIdx >= state.result.steps.length - 1) {
      stopPlayback();
      return;
    }
    state.traceStepIdx++;
    renderGraphSVG();
    renderTraceBar();
  }, 1100);
});

// Boot with Dehradun corridor network
loadDataset(parseCSV(PRESETS.city, "sample_city.csv"), "city");
