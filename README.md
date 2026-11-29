# Urban Traffic Signal Coordinator

**Network Throughput Optimisation & Bottleneck Analysis using Maximum Flow**  
*Design and Analysis of Algorithms (DAA) · Challenge 6* · **Author:** Vedansh Singh

[![Build & Test C Engine](https://github.com/vedanshsinghyadav/urban-traffic-signal-coordinator/actions/workflows/ci.yml/badge.svg)](https://github.com/vedanshsinghyadav/urban-traffic-signal-coordinator/actions/workflows/ci.yml)

---

## Overview

City traffic officers and junction planners need actionable answers from raw road-network data:

1. **Maximum Throughput:** How many vehicles per minute can move from all entry points to all exit corridors?
2. **Unmet Demand:** How much incoming demand spills back due to congestion?
3. **Signal Action Plan:** Which exact road segments form the **minimum cut** bottleneck — and where should green signal time be extended?

This project models any city road network as a directed flow graph $G = (V, E)$ with a super-source $S$ and super-sink $T$, computes exact maximum flow using **Edmonds–Karp** $O(V E^2)$ and **Dinic's Algorithm** $O(V^2 E)$, verifies optimality via **Max-Flow Min-Cut Duality** (and exhaustive $2^V$ brute-force checking on small graphs), benchmarks against **DFS Ford–Fulkerson** and a **Greedy non-cancelling baseline**, and ships with both a **C CLI/TUI engine** and an **Interactive Browser Visualizer**.

---

## Features

- **Data Ingestion & Cleaning Policy (`CSV` & `JSON`):**
  - Supports rich 7-column city CSVs (`NODE`, `ENTRY`, `EXIT` + `edge_id,from,to,capacity,window,type,status`), compact 5-column edge-list CSVs (`edge_id,from,to,capacity,status` with automatic junction/entry/exit inference), and structured `.json` network files.
  - Rejects negative capacities, self-loops, unknown junctions, non-numeric or missing capacities, and invalid statuses with a full audit log.
  - Merges duplicate parallel roads by summing capacity and sets `closed` roads to `0` capacity.
- **Dual Exact Max-Flow Engines + Baselines:**
  - **Edmonds–Karp** $O(V E^2)$ with step-by-step augmenting path trace.
  - **Dinic's Algorithm** $O(V^2 E)$ using BFS level graphs and iterative current-arc DFS blocking flow.
  - **DFS Ford–Fulkerson** $O(E |f^*|)$, **Greedy Shortest Path** heuristic, and **Brute-Force Min-Cut** $O(2^V E)$.
  - Runtime loop-invariant checker verifying $0 \le f \le c$, reverse residual consistency, and flow conservation at every junction.
- **Plain-Language Officer Report & What-If Simulator:**
  - Computes throughput, unmet demand %, entry-point utilization, and min-cut bottleneck edges.
  - Generates clear advice such as `Extend green time on Road R13 (ClockTower -> Rajpur)`.
  - Interactive **What-If Simulator** to test road closures or green-time capacity boosts and measure throughput delta.
  - **JSON Report Export** (`--export-json`) for downstream dashboards.
- **Interactive Web Visualizer (`web/index.html`):**
  - Zero-dependency HTML5/SVG network visualizer with draggable nodes, animated min-cut highlights, step-by-step augmenting path playback, live what-if sliders, benchmark charts, and data-cleaning log viewer.

---

## Repository Structure

```text
traffic_coordinator/
├── src/
│   └── traffic_coord.c         # Complete C11 engine (CLI + interactive TUI + tests)
├── web/
│   ├── index.html              # Interactive Urban Traffic Signal Coordinator UI
│   ├── style.css               # Dark control-room dashboard styling
│   └── app.js                  # Graph visualizer, stepper, what-if & JS benchmark suite
├── data/
│   ├── sample_small.csv        # 5-edge hand-verified network (max flow = 17)
│   ├── sample_city.csv         # 10-junction Dehradun corridor network (16 roads)
│   ├── sample_city.json        # JSON format equivalent of the corridor network
│   └── sample_invalid.csv      # Data-cleaning & rejection policy demonstration
├── docs/
│   └── ALGORITHM_ANALYSIS.md   # Formal model, correctness proof & complexity bounds
├── tests/
│   └── verify_samples.py       # Automated dataset & algorithm verification script
├── .github/workflows/ci.yml    # GitHub Actions GCC build & test CI
├── Makefile
├── LICENSE
└── README.md
```

---

## Quick Start

### 1. C Engine (Interactive TUI & CLI)

```bash
# Compile
gcc -O2 -Wall -Wextra -Werror -std=c11 src/traffic_coord.c -o traffic
# or simply:
make

# Launch interactive menu
./traffic

# Or run non-interactively via CLI flags:
./traffic --test
./traffic --load data/sample_city.csv --report
./traffic --load data/sample_city.json --benchmark 10
./traffic --small --solve --export-json report.json
```

### 2. Interactive Web Visualizer

Open `web/index.html` directly in any modern browser, or serve locally:

```bash
python -m http.server 8000
# Visit http://localhost:8000/web/
```

---

## Hand-Verified Example (`data/sample_small.csv`)

```text
  [N1] --10--> [N2] --8--> [N4]
    \           |           ^
     8          2           9
      \         v          /
       +-----> [N3] ------+
```

1. `S → N1 → N2 → N4 → T` pushes **8** (`total = 8`)
2. `S → N1 → N3 → N4 → T` pushes **8** (`total = 16`)
3. `S → N1 → N2 → N3 → N4 → T` pushes **1** (`total = 17`)

**Maximum Flow = 17 vehicles/min.** Minimum cut $\{N2 \to N4, N3 \to N4\} = 8 + 9 = 17$.  
See [docs/ALGORITHM_ANALYSIS.md](docs/ALGORITHM_ANALYSIS.md) for the full correctness proof and asymptotic analysis.

---

## Limitations & Future Scope

- **Static steady-state capacities:** Models peak-window throughput rather than travel-time delay (extendable via Min-Cost Max-Flow).
- **Uniform vehicle classes:** Treats all vehicles identically without lane-turn or signal-phase conflict matrices.
- **Future integrations:** Live loop/camera sensor ingestion and incremental residual updates on sudden road incidents.

---

## License

MIT License — Copyright (c) 2026 **Vedansh Singh**.
