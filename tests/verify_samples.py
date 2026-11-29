"""Verification suite for datasets and Max-Flow / Min-Cut invariants."""

from collections import deque
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DATA = ROOT / "data"


def load_csv_graph(path: Path):
    names = []
    name_to_id = {}
    roads = []
    entries = []
    exits = []
    rejected = 0
    merged = 0
    closed = 0
    saw_node = False
    compact5 = False

    def add_node(name):
        if name not in name_to_id:
            name_to_id[name] = len(names)
            names.append(name)
        return name_to_id[name]

    for raw in path.read_text(encoding="utf-8").splitlines():
        s = raw.strip()
        if not s or s.startswith("#"):
            continue
        f = [x.strip() for x in s.split(",")]
        if f[0] == "edge_id":
            if len(f) == 5 and f[4] == "status":
                compact5 = True
            continue
        if f[0] == "NODE":
            saw_node = True
            if len(f) >= 2 and f[1]:
                add_node(f[1])
            else:
                rejected += 1
            continue
        if f[0] == "ENTRY":
            if len(f) >= 3 and f[1] in name_to_id and f[2].isdigit():
                entries.append((name_to_id[f[1]], int(f[2])))
            else:
                rejected += 1
            continue
        if f[0] == "EXIT":
            if len(f) >= 2 and f[1] in name_to_id:
                exits.append(name_to_id[f[1]])
            else:
                rejected += 1
            continue

        if len(f) < 4:
            rejected += 1
            continue
        status = f[4] if (compact5 or (len(f) == 5 and f[4] in {"open", "closed", "incident"})) else (f[6] if len(f) > 6 and f[6] else "open")
        u = name_to_id.get(f[1]) if saw_node else add_node(f[1])
        v = name_to_id.get(f[2]) if saw_node else add_node(f[2])
        if u is None or v is None or u == v or not f[3]:
            rejected += 1
            continue
        try:
            cap = int(f[3])
        except ValueError:
            rejected += 1
            continue
        if cap < 0 or status not in {"open", "closed", "incident"}:
            rejected += 1
            continue
        if status == "closed":
            cap = 0
            closed += 1
        dup = next((r for r in roads if r["from"] == u and r["to"] == v), None)
        if dup:
            dup["cap"] += cap
            merged += 1
        else:
            roads.append({"id": f[0], "from": u, "to": v, "cap": cap, "status": status})

    if not saw_node and names:
        indeg = [0] * len(names)
        outdeg = [0] * len(names)
        outcap = [0] * len(names)
        for r in roads:
            indeg[r["to"]] += 1
            outdeg[r["from"]] += 1
            outcap[r["from"]] += r["cap"]
        for u in range(len(names)):
            if indeg[u] == 0 and outdeg[u] > 0:
                entries.append((u, outcap[u]))
            if outdeg[u] == 0 and indeg[u] > 0:
                exits.append(u)

    return {
        "names": names,
        "roads": roads,
        "entries": entries,
        "exits": exits,
        "rejected": rejected,
        "merged": merged,
        "closed": closed,
    }


def load_json_graph(path: Path):
    raw = json.loads(path.read_text(encoding="utf-8"))
    names = list(raw["nodes"])
    name_to_id = {n: i for i, n in enumerate(names)}
    roads = []
    for r in raw["roads"]:
        cap = 0 if r["status"] == "closed" else int(r["capacity"])
        roads.append({"id": r["id"], "from": name_to_id[r["from"]], "to": name_to_id[r["to"]], "cap": cap, "status": r["status"]})
    entries = [(name_to_id[e["node"]], int(e["demand"])) for e in raw["entries"]]
    exits = [name_to_id[x] for x in raw["exits"]]
    return {"names": names, "roads": roads, "entries": entries, "exits": exits}


def edmonds_karp(ds):
    n_real = len(ds["names"])
    S, T = n_real, n_real + 1
    n = n_real + 2
    edges = []
    adj = [[] for _ in range(n)]

    def add_edge(u, v, cap):
        e = len(edges)
        edges.append([u, v, cap, cap])
        edges.append([v, u, 0, 0])
        adj[u].append(e)
        adj[v].append(e + 1)

    for r in ds["roads"]:
        add_edge(r["from"], r["to"], r["cap"])
    for u, dem in ds["entries"]:
        add_edge(S, u, dem)
    for x in ds["exits"]:
        add_edge(x, T, 10**15)

    flow = 0
    while True:
        parent = [-1] * n
        parent[S] = -2
        q = deque([S])
        while q and parent[T] == -1:
            u = q.popleft()
            for e in adj[u]:
                _, v, cap, _ = edges[e]
                if cap > 0 and parent[v] == -1:
                    parent[v] = e
                    q.append(v)
        if parent[T] == -1:
            break
        b = 10**18
        v = T
        while v != S:
            e = parent[v]
            b = min(b, edges[e][2])
            v = edges[e][0]
        v = T
        while v != S:
            e = parent[v]
            edges[e][2] -= b
            edges[e ^ 1][2] += b
            v = edges[e][0]
        flow += b

    reach = [False] * n
    reach[S] = True
    q = deque([S])
    while q:
        u = q.popleft()
        for e in adj[u]:
            _, v, cap, _ = edges[e]
            if cap > 0 and not reach[v]:
                reach[v] = True
                q.append(v)
    min_cut = sum(orig for u, v, _, orig in edges if orig > 0 and reach[u] and not reach[v])
    return flow, min_cut


def main():
    small = load_csv_graph(DATA / "sample_small.csv")
    f_small, c_small = edmonds_karp(small)
    assert f_small == 17 and c_small == 17, (f_small, c_small)

    city_csv = load_csv_graph(DATA / "sample_city.csv")
    f_csv, c_csv = edmonds_karp(city_csv)
    assert f_csv == c_csv and f_csv > 0, (f_csv, c_csv)

    city_json = load_json_graph(DATA / "sample_city.json")
    f_json, c_json = edmonds_karp(city_json)
    assert f_json == f_csv and c_json == f_csv, (f_json, f_csv)

    inv = load_csv_graph(DATA / "sample_invalid.csv")
    assert inv["rejected"] == 6, inv
    assert inv["merged"] == 1, inv
    assert inv["closed"] == 1, inv
    f_inv, c_inv = edmonds_karp(inv)
    assert f_inv == c_inv, (f_inv, c_inv)

    print(f"All dataset & Max-Flow Min-Cut checks PASSED:")
    print(f"  sample_small.csv   -> flow={f_small}, min_cut={c_small}")
    print(f"  sample_city.csv    -> flow={f_csv}, min_cut={c_csv}")
    print(f"  sample_city.json   -> flow={f_json}, min_cut={c_json}")
    print(f"  sample_invalid.csv -> rejected={inv['rejected']}, merged={inv['merged']}, closed={inv['closed']}, flow={f_inv}")


if __name__ == "__main__":
    main()
