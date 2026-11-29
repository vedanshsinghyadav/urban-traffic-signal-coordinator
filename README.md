# Urban Traffic Signal Coordinator

**Network Throughput Optimisation & Bottleneck Analysis using Maximum Flow**  
*Design and Analysis of Algorithms (DAA) · Challenge 6* · **Author:** Vedansh Singh

[![Build & Test C Engine](https://github.com/vedanshsinghyadav/urban-traffic-signal-coordinator/actions/workflows/ci.yml/badge.svg)](https://github.com/vedanshsinghyadav/urban-traffic-signal-coordinator/actions/workflows/ci.yml)
![C11](https://img.shields.io/badge/Core_Engine-C11-00599C?logo=c&logoColor=white)
![HTML5](https://img.shields.io/badge/Web_UI-HTML5-E34F26?logo=html5&logoColor=white)
![CSS3](https://img.shields.io/badge/Styling-CSS3-1572B6?logo=css3&logoColor=white)
![JavaScript](https://img.shields.io/badge/Visualizer-JavaScript-F7DF1E?logo=javascript&logoColor=black)
![Python 3](https://img.shields.io/badge/Verification-Python_3-3776AB?logo=python&logoColor=white)
![Makefile](https://img.shields.io/badge/Build-GNU_Make-427819?logo=gnu&logoColor=white)

---

## Overview

City traffic officers and junction planners need actionable answers from raw road-network data:

1. **Maximum Throughput:** How many vehicles per minute can move from all entry points to all exit corridors?
2. **Unmet Demand:** How much incoming demand spills back due to congestion?
3. **Signal Action Plan:** Which exact road segments form the **minimum cut** bottleneck — and where should green signal time be extended?

This project models any city road network as a directed flow graph $G = (V, E)$ with a super-source $S$ and super-sink $T$, computes exact maximum flow using **Edmonds–Karp** $O(V E^2)$ and **Dinic's Algorithm** $O(V^2 E)$, verifies optimality via **Max-Flow Min-Cut Duality** (and exhaustive $2^V$ brute-force checking on small graphs), benchmarks against **DFS Ford–Fulkerson** and a **Greedy non-cancelling baseline**, and ships with both a **C11 CLI/TUI engine** and an **Interactive Browser Visualizer**.

---

## Tech Stack & Languages

| Language / Tool | Role in Project | File(s) |
| :--- | :--- | :--- |
| **C (C11)** | High-speed Max-Flow engine (Edmonds–Karp, Dinic's, DFS, Greedy, Brute-Force, CSV/JSON parser, What-If simulator, CLI/TUI) | [src/traffic_coord.c](src/traffic_coord.c) |
| **HTML5 / CSS3 / JavaScript** | Zero-dependency interactive network visualizer, step-by-step BFS trace player, live What-If sliders & benchmarks | [web/index.html](web/index.html), [web/style.css](web/style.css), [web/app.js](web/app.js) |
| **Python 3** | Independent dataset & Max-Flow Min-Cut invariant verification suite | [tests/verify_samples.py](tests/verify_samples.py) |
| **GNU Make (Makefile)** | Unified build, test, benchmark, web server, and cleanup automation | [Makefile](Makefile) |
| **GitHub Actions (YAML)** | Automated GCC strict-warning build & test CI | [.github/workflows/ci.yml](.github/workflows/ci.yml) |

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
urban-traffic-signal-coordinator/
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
│   └── verify_samples.py       # Automated Python dataset & algorithm verification script
├── .github/workflows/ci.yml    # GitHub Actions GCC + Python CI
├── Makefile
├── LICENSE
└── README.md
```

---

## Quick Start

### 1. Using Make (All Languages & Tasks)

```bash
make            # Compile C11 engine -> ./traffic
make test-all   # Run both C11 tests and Python verification suite
make bench      # Benchmark Edmonds-Karp, Dinic's, DFS, and Greedy
make run        # Launch interactive C TUI
make web        # Serve interactive HTML/CSS/JS visualizer on http://localhost:8000/web/
make help       # Show all available Make targets
```

### 2. Direct C Engine (Interactive TUI & CLI)

```bash
gcc -O2 -Wall -Wextra -Werror -std=c11 src/traffic_coord.c -o traffic

./traffic                                           # Interactive menu
./traffic --test                                    # Run built-in test suite
./traffic --load data/sample_city.csv --report      # Officer report
./traffic --load data/sample_city.json --benchmark 10
./traffic --small --solve --export-json report.json
```

### 3. Direct Web Visualizer & Python Tests

```bash
python3 tests/verify_samples.py
python3 -m http.server 8000
# Open http://localhost:8000/web/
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
