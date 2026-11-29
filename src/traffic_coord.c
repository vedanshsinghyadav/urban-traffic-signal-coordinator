/*
 * ============================================================================
 *   URBAN TRAFFIC SIGNAL COORDINATOR
 *   Challenge 6 : Network Throughput Optimisation using Maximum Flow
 *   Subject     : Design and Analysis of Algorithms (DAA)
 *   Author      : Vedansh Singh
 * ============================================================================
 *
 *   HOW TO COMPILE AND RUN
 *   ----------------------
 *       gcc -O2 -Wall -Wextra src/traffic_coord.c -o traffic
 *       ./traffic                 (interactive TUI)
 *       ./traffic --test          (run automated verification suite)
 *       ./traffic --help          (CLI options for scripted runs & JSON export)
 *
 *   ARCHITECTURE
 *   ------------
 *       SHARED      constants, structs, portable timers, memory helpers
 *       COMPONENT 1 Data Ingestion & Validation (CSV 5/7-col + JSON + generators)
 *       COMPONENT 2 Graph Model Builder (CSR residual network, super source/sink)
 *       COMPONENT 3 Maximum Flow Engine (Edmonds-Karp + Dinic's + Min-Cut + Invariants)
 *       COMPONENT 4 Baseline & Benchmarking (DFS Ford-Fulkerson, Greedy, Brute-Force)
 *       COMPONENT 5 Explanation, Officer Report & What-If Road Closure Simulator
 *       COMPONENT 6 Automated Test & Evaluation Suite
 *       MAIN        CLI flags + interactive menu loop
 * ============================================================================
 */

#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
  #define _POSIX_C_SOURCE 200809L
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <limits.h>
#include <errno.h>
#include <ctype.h>

#ifdef _WIN32
  #include <windows.h>
  #ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
    #define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
  #endif
#else
  #include <time.h>
#endif


/* ============================================================================
 *   SHARED SECTION  (constants, structs, small helpers)
 * ========================================================================== */

#define NAME_LEN         24
#define FIELD_LEN        16
#define LOG_MAX          300
#define LOG_LEN          110
#define INF_CAP          1000000000000000LL   /* "infinite" capacity = 1e15 */
#define MAX_CAP          1000000000LL         /* largest capacity accepted  */
#define BRUTE_MAX_NODES  20                   /* brute force only up to 2^20 */
#define TRACE_LIMIT      30
#define LINE_W           72

typedef struct {
    char id[FIELD_LEN];
    int  from, to;
    long long cap;
    char window[FIELD_LEN];
    char type[FIELD_LEN];
    char status[FIELD_LEN];
} Road;

typedef struct {
    char (*names)[NAME_LEN];  int nNodes, capNodes;
    Road *roads;              int nRoads, capRoads;
    int       *entryNode;
    long long *entryDemand;   int nEntry, capEntry;
    int       *exitNode;      int nExit,  capExit;

    int linesRead, accepted, rejected, merged, closedRoads;
    char log[LOG_MAX][LOG_LEN];
    int  nLog, logDropped;
    char source[120];
} Dataset;

typedef struct {
    const Dataset *ds;
    int n, m;
    int S, T, nReal;
    int *from, *to, *roadIdx;
    long long *cap;
    long long *orig;
    int *adjStart, *adj;
} Graph;

typedef struct {
    long long searches;
    long long augmentations;
    long long relaxations;
} Counters;

static int g_trace = 0;
static int useColor = 1;

#define GROW(p, n, cap) do { \
    if ((n) >= (cap)) { \
        (cap) = (cap) ? (cap) * 2 : 16; \
        void *tmp_ = realloc((p), (size_t)(cap) * sizeof(*(p))); \
        if (!tmp_) { puts("Out of memory."); exit(1); } \
        (p) = tmp_; \
    } } while (0)

static void *xmalloc(size_t sz) {
    void *p = malloc(sz ? sz : 1);
    if (!p) { puts("Out of memory."); exit(1); }
    return p;
}

static void *xcalloc(size_t n, size_t sz) {
    void *p = calloc(n ? n : 1, sz ? sz : 1);
    if (!p) { puts("Out of memory."); exit(1); }
    return p;
}

static void *xrealloc(void *ptr, size_t sz) {
    void *p = realloc(ptr, sz ? sz : 1);
    if (!p) { puts("Out of memory."); exit(1); }
    return p;
}

#ifdef _WIN32
static double now_ms(void) {
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return 1000.0 * (double)c.QuadPart / (double)f.QuadPart;
}
#else
static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1000000.0;
}
#endif

static unsigned int rngState = 12345u;
static int rnd_range(int lo, int hi) {
    rngState = rngState * 1664525u + 1013904223u;
    return lo + (int)((rngState >> 8) % (unsigned int)(hi - lo + 1));
}

static int ends_with_ci(const char *s, const char *suffix) {
    size_t ls = strlen(s), lsf = strlen(suffix);
    if (ls < lsf) return 0;
    s += ls - lsf;
    for (size_t i = 0; i < lsf; i++) {
        if (tolower((unsigned char)s[i]) != tolower((unsigned char)suffix[i])) return 0;
    }
    return 1;
}


/* ============================================================================
 *   COMPONENT 1 : DATA INGESTION AND VALIDATION MODULE
 *   Supports:
 *     - Full 7-column CSV with NODE / ENTRY / EXIT directives
 *     - Compact 5-column CSV (edge_id,from,to,capacity,status) with auto-inference
 *     - Structured JSON network files (.json)
 *     - Synthetic small / medium / large dataset generators
 * ========================================================================== */

static void ds_init(Dataset *d) { memset(d, 0, sizeof(*d)); }

static void ds_free(Dataset *d) {
    free(d->names); free(d->roads);
    free(d->entryNode); free(d->entryDemand); free(d->exitNode);
    memset(d, 0, sizeof(*d));
}

static void log_msg(Dataset *d, const char *fmt, ...) {
    if (d->nLog >= LOG_MAX) { d->logDropped++; return; }
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(d->log[d->nLog], LOG_LEN, fmt, ap);
    va_end(ap);
    d->nLog++;
}

static char *trim(char *s) {
    while (*s == ' ' || *s == '\t') s++;
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t' ||
                       s[len - 1] == '\r' || s[len - 1] == '\n')) {
        s[--len] = '\0';
    }
    return s;
}

static int split_csv(char *line, char **f, int maxf) {
    int n = 0;
    char *p = line;
    while (n < maxf) {
        f[n++] = p;
        char *c = strchr(p, ',');
        if (!c || n == maxf) break;
        *c = '\0';
        p = c + 1;
    }
    for (int i = 0; i < n; i++) f[i] = trim(f[i]);
    return n;
}

static int parse_ll(const char *s, long long *out) {
    char *end;
    if (*s == '\0') return 0;
    errno = 0;
    long long v = strtoll(s, &end, 10);
    if (*end != '\0' || errno != 0) return 0;
    *out = v;
    return 1;
}

static int ds_new_node(Dataset *d, const char *name) {
    GROW(d->names, d->nNodes, d->capNodes);
    strncpy(d->names[d->nNodes], name, NAME_LEN - 1);
    d->names[d->nNodes][NAME_LEN - 1] = '\0';
    return d->nNodes++;
}

static int find_node(const Dataset *d, const char *name) {
    for (int i = 0; i < d->nNodes; i++)
        if (strcmp(d->names[i], name) == 0) return i;
    return -1;
}

static int find_road(const Dataset *d, int from, int to) {
    for (int i = 0; i < d->nRoads; i++)
        if (d->roads[i].from == from && d->roads[i].to == to) return i;
    return -1;
}

static int find_road_by_id(const Dataset *d, const char *id) {
    for (int i = 0; i < d->nRoads; i++)
        if (strcmp(d->roads[i].id, id) == 0) return i;
    return -1;
}

static void ds_add_road(Dataset *d, const char *id, int from, int to, long long cap,
                        const char *window, const char *type, const char *status) {
    GROW(d->roads, d->nRoads, d->capRoads);
    Road *r = &d->roads[d->nRoads++];
    strncpy(r->id, id, FIELD_LEN - 1);         r->id[FIELD_LEN - 1] = '\0';
    strncpy(r->window, window, FIELD_LEN - 1); r->window[FIELD_LEN - 1] = '\0';
    strncpy(r->type, type, FIELD_LEN - 1);     r->type[FIELD_LEN - 1] = '\0';
    strncpy(r->status, status, FIELD_LEN - 1); r->status[FIELD_LEN - 1] = '\0';
    r->from = from; r->to = to; r->cap = cap;
}

static void ds_add_entry(Dataset *d, int node, long long demand) {
    if (d->nEntry >= d->capEntry) {
        int newCap = d->capEntry ? d->capEntry * 2 : 16;
        d->entryNode = xrealloc(d->entryNode, (size_t)newCap * sizeof(int));
        d->entryDemand = xrealloc(d->entryDemand, (size_t)newCap * sizeof(long long));
        d->capEntry = newCap;
    }
    d->entryNode[d->nEntry] = node;
    d->entryDemand[d->nEntry] = demand;
    d->nEntry++;
}

static void ds_add_exit(Dataset *d, int node) {
    GROW(d->exitNode, d->nExit, d->capExit);
    d->exitNode[d->nExit++] = node;
}

static void reject(Dataset *d, int lineNo, const char *why) {
    d->rejected++;
    log_msg(d, "line %d: REJECTED - %s", lineNo, why);
}

static int is_valid_status(const char *s) {
    return strcmp(s, "open") == 0 || strcmp(s, "closed") == 0 || strcmp(s, "incident") == 0;
}

/* Shared validation & treatment policy for a parsed road record */
static void ingest_road_record(Dataset *d, int lineNo, const char *id,
                               const char *fromName, const char *toName,
                               const char *capStr, const char *window,
                               const char *type, const char *status,
                               int autoNodes) {
    if (!id[0] || !fromName[0] || !toName[0]) {
        reject(d, lineNo, "missing road id or endpoint");
        return;
    }
    int u = find_node(d, fromName);
    int v = find_node(d, toName);
    if (autoNodes) {
        if (u < 0 && strlen(fromName) < NAME_LEN) u = ds_new_node(d, fromName);
        if (v < 0 && strlen(toName) < NAME_LEN) v = ds_new_node(d, toName);
    }
    if (u < 0 || v < 0) { reject(d, lineNo, "unknown node"); return; }
    if (u == v)         { reject(d, lineNo, "self loop"); return; }
    if (!capStr[0])     { reject(d, lineNo, "missing capacity"); return; }

    long long cap = 0;
    if (!parse_ll(capStr, &cap)) { reject(d, lineNo, "capacity is not a number"); return; }
    if (cap < 0)                 { reject(d, lineNo, "negative capacity"); return; }
    if (cap > MAX_CAP)           { reject(d, lineNo, "capacity too large (> 1e9)"); return; }
    if (!is_valid_status(status)) {
        reject(d, lineNo, "status must be open / closed / incident");
        return;
    }

    if (strcmp(status, "closed") == 0) {
        cap = 0;
        d->closedRoads++;
        log_msg(d, "line %d: note - road %s is closed, capacity set to 0", lineNo, id);
    } else if (strcmp(status, "incident") == 0) {
        log_msg(d, "line %d: note - road %s has an incident, verify capacity", lineNo, id);
    }

    int old = find_road(d, u, v);
    if (old >= 0) {
        d->roads[old].cap += cap;
        d->merged++;
        d->accepted++;
        log_msg(d, "line %d: warning - duplicate %s->%s, capacity merged into %s",
                lineNo, fromName, toName, d->roads[old].id);
        return;
    }
    ds_add_road(d, id, u, v, cap, window, type, status);
    d->accepted++;
}

/* Infer entry/exit junctions when a simple edge-only CSV omits ENTRY/EXIT */
static void infer_entries_and_exits(Dataset *d) {
    if (d->nNodes == 0 || d->nRoads == 0) return;
    int *inDeg = xcalloc((size_t)d->nNodes, sizeof(int));
    int *outDeg = xcalloc((size_t)d->nNodes, sizeof(int));
    long long *outCap = xcalloc((size_t)d->nNodes, sizeof(long long));

    for (int i = 0; i < d->nRoads; i++) {
        inDeg[d->roads[i].to]++;
        outDeg[d->roads[i].from]++;
        outCap[d->roads[i].from] += d->roads[i].cap;
    }
    if (d->nEntry == 0) {
        for (int u = 0; u < d->nNodes; u++) {
            if (inDeg[u] == 0 && outDeg[u] > 0) {
                ds_add_entry(d, u, outCap[u]);
                log_msg(d, "auto-inferred ENTRY %s with demand %lld veh/min", d->names[u], outCap[u]);
            }
        }
        if (d->nEntry == 0) {
            ds_add_entry(d, 0, outCap[0] > 0 ? outCap[0] : 100);
            log_msg(d, "auto-inferred ENTRY %s (fallback)", d->names[0]);
        }
    }
    if (d->nExit == 0) {
        for (int u = 0; u < d->nNodes; u++) {
            if (outDeg[u] == 0 && inDeg[u] > 0) {
                ds_add_exit(d, u);
                log_msg(d, "auto-inferred EXIT %s", d->names[u]);
            }
        }
        if (d->nExit == 0 && d->nNodes > 1) {
            ds_add_exit(d, d->nNodes - 1);
            log_msg(d, "auto-inferred EXIT %s (fallback)", d->names[d->nNodes - 1]);
        }
    }
    free(inDeg); free(outDeg); free(outCap);
}

/* ---- CSV loader (supports both 7-col structured CSV & 5-col edge CSV) ---- */
static int load_csv(Dataset *d, const char *path) {
    FILE *fp = fopen(path, "r");
    if (!fp) return -1;
    strncpy(d->source, path, sizeof(d->source) - 1);
    d->source[sizeof(d->source) - 1] = '\0';

    char line[512];
    int lineNo = 0;
    int sawNodeDirective = 0;
    int compactFiveCol = 0;

    while (fgets(line, sizeof(line), fp)) {
        lineNo++;
        char *s = trim(line);
        if (s[0] == '\0' || s[0] == '#') continue;

        char *f[8];
        int nf = split_csv(s, f, 8);
        if (strcmp(f[0], "edge_id") == 0) {
            if (nf == 5 && strcmp(f[4], "status") == 0) compactFiveCol = 1;
            continue;
        }

        d->linesRead++;

        if (strcmp(f[0], "NODE") == 0) {
            sawNodeDirective = 1;
            if (nf < 2 || f[1][0] == '\0') { reject(d, lineNo, "NODE has no name"); continue; }
            if (strlen(f[1]) >= NAME_LEN)  { reject(d, lineNo, "node name too long"); continue; }
            if (find_node(d, f[1]) >= 0) {
                d->accepted++;
                log_msg(d, "line %d: warning - node %s declared twice, ignored", lineNo, f[1]);
                continue;
            }
            ds_new_node(d, f[1]);
            d->accepted++;
            continue;
        }

        if (strcmp(f[0], "ENTRY") == 0) {
            long long dem;
            if (nf < 3 || f[2][0] == '\0') { reject(d, lineNo, "ENTRY has no demand"); continue; }
            int node = find_node(d, f[1]);
            if (node < 0)                  { reject(d, lineNo, "ENTRY uses unknown node"); continue; }
            if (!parse_ll(f[2], &dem))     { reject(d, lineNo, "ENTRY demand is not a number"); continue; }
            if (dem < 0 || dem > MAX_CAP)  { reject(d, lineNo, "ENTRY demand out of range"); continue; }
            ds_add_entry(d, node, dem);
            d->accepted++;
            continue;
        }

        if (strcmp(f[0], "EXIT") == 0) {
            int node = (nf >= 2) ? find_node(d, f[1]) : -1;
            if (node < 0) { reject(d, lineNo, "EXIT uses unknown node"); continue; }
            ds_add_exit(d, node);
            d->accepted++;
            continue;
        }

        if (nf < 4) { reject(d, lineNo, "too few fields in road record"); continue; }

        const char *id = f[0];
        const char *window = "peak";
        const char *type = "road";
        const char *status = "open";

        if (compactFiveCol || (nf == 5 && f[4][0] && is_valid_status(f[4]))) {
            status = f[4];
            type = "arterial";
        } else {
            window = (nf > 4 && f[4][0]) ? f[4] : "peak";
            type   = (nf > 5 && f[5][0]) ? f[5] : "road";
            status = (nf > 6 && f[6][0]) ? f[6] : "open";
        }

        ingest_road_record(d, lineNo, id, f[1], f[2], f[3], window, type, status, !sawNodeDirective);
    }
    fclose(fp);

    if (!sawNodeDirective && d->nNodes > 0) {
        log_msg(d, "note - no NODE lines in CSV; auto-registered %d junctions", d->nNodes);
        infer_entries_and_exits(d);
    } else if (d->nNodes == 0) {
        log_msg(d, "warning - file has no NODE lines");
    }
    return 0;
}

/* ---- Lightweight JSON loader for structured city networks ---- */
static const char *skip_ws(const char *p) {
    while (*p && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
    return p;
}

static int read_json_string(const char **pp, char *out, size_t maxLen) {
    const char *p = skip_ws(*pp);
    if (*p != '"') return 0;
    p++;
    size_t i = 0;
    while (*p && *p != '"') {
        if (*p == '\\' && *(p + 1)) p++;
        if (i + 1 < maxLen) out[i++] = *p;
        p++;
    }
    if (*p != '"') return 0;
    out[i] = '\0';
    *pp = p + 1;
    return 1;
}

static int read_json_token_as_str(const char **pp, char *out, size_t maxLen) {
    const char *p = skip_ws(*pp);
    if (*p == '"') return read_json_string(pp, out, maxLen);
    size_t i = 0;
    while (*p && *p != ',' && *p != '}' && *p != ']' &&
           *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') {
        if (i + 1 < maxLen) out[i++] = *p;
        p++;
    }
    out[i] = '\0';
    *pp = p;
    return i > 0;
}

static const char *find_json_key(const char *p, const char *key) {
    char kbuf[64];
    size_t klen = strlen(key);
    if (klen + 3 >= sizeof(kbuf)) return NULL;
    snprintf(kbuf, sizeof(kbuf), "\"%s\"", key);
    const char *cur = p;
    int depth = 0, inStr = 0;
    while (*cur) {
        if (*cur == '"' && (cur == p || *(cur - 1) != '\\')) inStr = !inStr;
        if (!inStr) {
            if (*cur == '{' || *cur == '[') depth++;
            else if (*cur == '}' || *cur == ']') depth--;
        }
        if (depth == 1 && strncmp(cur, kbuf, strlen(kbuf)) == 0) {
            const char *after = skip_ws(cur + strlen(kbuf));
            if (*after == ':') return skip_ws(after + 1);
        }
        cur++;
    }
    return NULL;
}

static int load_json(Dataset *d, const char *path) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return -1;
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (sz <= 0 || sz > 16 * 1024 * 1024) { fclose(fp); return -1; }
    char *buf = xmalloc((size_t)sz + 1);
    size_t nr = fread(buf, 1, (size_t)sz, fp);
    fclose(fp);
    buf[nr] = '\0';

    strncpy(d->source, path, sizeof(d->source) - 1);
    d->source[sizeof(d->source) - 1] = '\0';

    const char *pNodes = find_json_key(buf, "nodes");
    if (pNodes && *pNodes == '[') {
        const char *p = pNodes + 1;
        while (*p) {
            p = skip_ws(p);
            if (*p == ']') break;
            if (*p == ',') { p++; continue; }
            char name[NAME_LEN];
            if (!read_json_string(&p, name, sizeof(name))) break;
            d->linesRead++;
            if (find_node(d, name) < 0) ds_new_node(d, name);
            d->accepted++;
        }
    }

    const char *pEntries = find_json_key(buf, "entries");
    if (pEntries && *pEntries == '[') {
        const char *p = pEntries + 1;
        while (*p) {
            p = skip_ws(p);
            if (*p == ']') break;
            if (*p == ',') { p++; continue; }
            if (*p != '{') break;
            p++;
            char nodeName[NAME_LEN] = "", demStr[32] = "";
            while (*p && *p != '}') {
                p = skip_ws(p);
                if (*p == ',') { p++; continue; }
                char key[32];
                if (!read_json_string(&p, key, sizeof(key))) break;
                p = skip_ws(p);
                if (*p == ':') p++;
                if (strcmp(key, "node") == 0) read_json_token_as_str(&p, nodeName, sizeof(nodeName));
                else if (strcmp(key, "demand") == 0) read_json_token_as_str(&p, demStr, sizeof(demStr));
                else { char skip[64]; read_json_token_as_str(&p, skip, sizeof(skip)); }
            }
            if (*p == '}') p++;
            d->linesRead++;
            int node = find_node(d, nodeName);
            long long dem = 0;
            if (node >= 0 && parse_ll(demStr, &dem) && dem >= 0 && dem <= MAX_CAP) {
                ds_add_entry(d, node, dem);
                d->accepted++;
            } else {
                reject(d, d->linesRead, "invalid JSON entry object");
            }
        }
    }

    const char *pExits = find_json_key(buf, "exits");
    if (pExits && *pExits == '[') {
        const char *p = pExits + 1;
        while (*p) {
            p = skip_ws(p);
            if (*p == ']') break;
            if (*p == ',') { p++; continue; }
            char name[NAME_LEN];
            if (!read_json_string(&p, name, sizeof(name))) break;
            d->linesRead++;
            int node = find_node(d, name);
            if (node >= 0) { ds_add_exit(d, node); d->accepted++; }
            else reject(d, d->linesRead, "JSON exit uses unknown node");
        }
    }

    const char *pRoads = find_json_key(buf, "roads");
    if (pRoads && *pRoads == '[') {
        const char *p = pRoads + 1;
        int rec = 0;
        while (*p) {
            p = skip_ws(p);
            if (*p == ']') break;
            if (*p == ',') { p++; continue; }
            if (*p != '{') break;
            p++;
            rec++;
            char id[FIELD_LEN] = "", from[NAME_LEN] = "", to[NAME_LEN] = "";
            char capStr[32] = "", win[FIELD_LEN] = "peak", type[FIELD_LEN] = "road", status[FIELD_LEN] = "open";
            while (*p && *p != '}') {
                p = skip_ws(p);
                if (*p == ',') { p++; continue; }
                char key[32];
                if (!read_json_string(&p, key, sizeof(key))) break;
                p = skip_ws(p);
                if (*p == ':') p++;
                if (strcmp(key, "id") == 0) read_json_token_as_str(&p, id, sizeof(id));
                else if (strcmp(key, "from") == 0) read_json_token_as_str(&p, from, sizeof(from));
                else if (strcmp(key, "to") == 0) read_json_token_as_str(&p, to, sizeof(to));
                else if (strcmp(key, "capacity") == 0) read_json_token_as_str(&p, capStr, sizeof(capStr));
                else if (strcmp(key, "window") == 0) read_json_token_as_str(&p, win, sizeof(win));
                else if (strcmp(key, "type") == 0) read_json_token_as_str(&p, type, sizeof(type));
                else if (strcmp(key, "status") == 0) read_json_token_as_str(&p, status, sizeof(status));
                else { char skip[64]; read_json_token_as_str(&p, skip, sizeof(skip)); }
            }
            if (*p == '}') p++;
            d->linesRead++;
            ingest_road_record(d, rec, id, from, to, capStr, win, type, status, 0);
        }
    }

    free(buf);
    if (d->nNodes == 0) {
        log_msg(d, "warning - JSON had no nodes");
        return -1;
    }
    return 0;
}

static int load_dataset_auto(Dataset *d, const char *path) {
    if (ends_with_ci(path, ".json")) return load_json(d, path);
    return load_csv(d, path);
}

/* ---- dataset generators ---- */

static void generate_small(Dataset *d) {
    strcpy(d->source, "built-in small example");
    int a = ds_new_node(d, "A");
    int b = ds_new_node(d, "B");
    int t = ds_new_node(d, "T");
    ds_add_entry(d, a, 10);
    ds_add_entry(d, b, 8);
    ds_add_exit(d, t);
    ds_add_road(d, "R1", a, b, 2, "peak", "arterial", "open");
    ds_add_road(d, "R2", a, t, 8, "peak", "arterial", "open");
    ds_add_road(d, "R3", b, t, 9, "peak", "arterial", "open");
    log_msg(d, "built-in example, no cleaning needed");
    d->linesRead = d->accepted = 9;
}

static void generate_grid(Dataset *d, int rows, int cols, int diag, long long capScale) {
    char name[NAME_LEN], id[FIELD_LEN];
    snprintf(d->source, sizeof(d->source), "synthetic grid %dx%d", rows, cols);
    rngState = 12345u;

    for (int i = 0; i < rows * cols; i++) {
        snprintf(name, sizeof(name), "N%d", i);
        ds_new_node(d, name);
    }
    int k = 0;
    #define ADD_BOTH(U, V) do { \
        snprintf(id, sizeof(id), "G%d", ++k); \
        ds_add_road(d, id, (U), (V), (long long)rnd_range(5, 30) * capScale, "peak", "street", "open"); \
        snprintf(id, sizeof(id), "G%d", ++k); \
        ds_add_road(d, id, (V), (U), (long long)rnd_range(5, 30) * capScale, "peak", "street", "open"); \
    } while (0)

    for (int r = 0; r < rows; r++) {
        for (int c = 0; c < cols; c++) {
            int u = r * cols + c;
            if (c + 1 < cols) ADD_BOTH(u, u + 1);
            if (r + 1 < rows) ADD_BOTH(u, u + cols);
            if (diag && r + 1 < rows && c + 1 < cols) ADD_BOTH(u, u + cols + 1);
        }
    }
    #undef ADD_BOTH

    for (int r = 0; r < rows; r++) {
        ds_add_entry(d, r * cols, 40 * capScale);
        ds_add_exit(d, r * cols + cols - 1);
    }
    log_msg(d, "synthetic data, generated with fixed seed 12345, no cleaning needed");
    d->linesRead = d->accepted = d->nNodes + d->nRoads + d->nEntry + d->nExit;
}

static void print_cleaning_report(const Dataset *d) {
    printf(" Source file      : %s\n", d->source[0] ? d->source : "(none)");
    printf(" Records read     : %d\n", d->linesRead);
    printf(" Records accepted : %d\n", d->accepted);
    printf(" Records rejected : %d\n", d->rejected);
    printf(" Duplicates merged: %d\n", d->merged);
    printf(" Closed roads     : %d\n", d->closedRoads);
    printf("\n Cleaning log:\n");
    if (d->nLog == 0) printf("   (nothing to report, data was clean)\n");
    for (int i = 0; i < d->nLog; i++) printf("   %s\n", d->log[i]);
    if (d->logDropped) printf("   ... %d more messages not shown\n", d->logDropped);
}


/* ============================================================================
 *   COMPONENT 2 : GRAPH MODEL BUILDER
 * ========================================================================== */

static const Graph *sortG;

static int cmp_adj(const void *a, const void *b) {
    int x = *(const int *)a, y = *(const int *)b;
    if (sortG->to[x] != sortG->to[y]) return sortG->to[x] - sortG->to[y];
    return x - y;
}

static void add_edge(Graph *g, int *k, int u, int v, long long c, int road) {
    int e = *k;
    g->from[e] = u;     g->to[e] = v;     g->cap[e] = c; g->orig[e] = c;   g->roadIdx[e] = road;
    g->from[e + 1] = v; g->to[e + 1] = u; g->cap[e + 1] = 0; g->orig[e + 1] = 0; g->roadIdx[e + 1] = road;
    *k += 2;
}

static void build_graph(const Dataset *d, Graph *g) {
    int nEdges = d->nRoads + d->nEntry + d->nExit;
    memset(g, 0, sizeof(*g));
    g->ds = d;
    g->nReal = d->nNodes;
    g->n = d->nNodes + 2;
    g->S = d->nNodes;
    g->T = d->nNodes + 1;
    g->m = 2 * nEdges;

    g->from    = xmalloc((size_t)g->m * sizeof(int));
    g->to      = xmalloc((size_t)g->m * sizeof(int));
    g->roadIdx = xmalloc((size_t)g->m * sizeof(int));
    g->cap     = xmalloc((size_t)g->m * sizeof(long long));
    g->orig    = xmalloc((size_t)g->m * sizeof(long long));

    int k = 0;
    for (int i = 0; i < d->nRoads; i++)
        add_edge(g, &k, d->roads[i].from, d->roads[i].to, d->roads[i].cap, i);
    for (int i = 0; i < d->nEntry; i++)
        add_edge(g, &k, g->S, d->entryNode[i], d->entryDemand[i], -1);
    for (int i = 0; i < d->nExit; i++)
        add_edge(g, &k, d->exitNode[i], g->T, INF_CAP, -1);

    g->adjStart = xcalloc((size_t)(g->n + 1), sizeof(int));
    g->adj = xmalloc((size_t)g->m * sizeof(int));
    for (int e = 0; e < g->m; e++) g->adjStart[g->from[e] + 1]++;
    for (int u = 0; u < g->n; u++) g->adjStart[u + 1] += g->adjStart[u];
    int *pos = xmalloc((size_t)g->n * sizeof(int));
    memcpy(pos, g->adjStart, (size_t)g->n * sizeof(int));
    for (int e = 0; e < g->m; e++) g->adj[pos[g->from[e]]++] = e;
    free(pos);

    sortG = g;
    for (int u = 0; u < g->n; u++)
        qsort(g->adj + g->adjStart[u], (size_t)(g->adjStart[u + 1] - g->adjStart[u]), sizeof(int), cmp_adj);
}

static void free_graph(Graph *g) {
    free(g->from); free(g->to); free(g->roadIdx);
    free(g->cap);  free(g->orig);
    free(g->adjStart); free(g->adj);
    memset(g, 0, sizeof(*g));
}

static void reset_flow(Graph *g) {
    for (int e = 0; e < g->m; e++) g->cap[e] = g->orig[e];
}

static size_t graph_bytes(const Graph *g) {
    return (size_t)g->m * (3 * sizeof(int) + 2 * sizeof(long long) + sizeof(int))
         + (size_t)(g->n + 1) * sizeof(int);
}

static void node_label(const Graph *g, int id, char *buf, size_t size) {
    if (id == g->S)      snprintf(buf, size, "SOURCE");
    else if (id == g->T) snprintf(buf, size, "SINK");
    else                 snprintf(buf, size, "%s", g->ds->names[id]);
}


/* ============================================================================
 *   COMPONENT 3 : MAXIMUM FLOW ENGINE
 *   1. Edmonds-Karp  O(V * E^2)  - BFS shortest augmenting paths
 *   2. Dinic's       O(V^2 * E)  - Level graph + current-arc blocking flow
 *   3. Min-Cut & Loop-Invariant verifier
 * ========================================================================== */

static int bfs_find_path(Graph *g, int *parent, int *queue, Counters *c, int forwardOnly) {
    for (int i = 0; i < g->n; i++) parent[i] = -1;
    parent[g->S] = -2;
    int head = 0, tail = 0;
    queue[tail++] = g->S;
    c->searches++;

    while (head < tail) {
        int u = queue[head++];
        for (int k = g->adjStart[u]; k < g->adjStart[u + 1]; k++) {
            int e = g->adj[k];
            int v = g->to[e];
            c->relaxations++;
            if (g->cap[e] > 0 && parent[v] == -1 && (!forwardOnly || g->orig[e] > 0)) {
                parent[v] = e;
                if (v == g->T) return 1;
                queue[tail++] = v;
            }
        }
    }
    return 0;
}

static long long path_bottleneck(const Graph *g, const int *parent) {
    long long b = LLONG_MAX;
    for (int v = g->T; v != g->S; v = g->from[parent[v]])
        if (g->cap[parent[v]] < b) b = g->cap[parent[v]];
    return b;
}

static void apply_path(Graph *g, const int *parent, long long b) {
    for (int v = g->T; v != g->S; v = g->from[parent[v]]) {
        int e = parent[v];
        g->cap[e]     -= b;
        g->cap[e ^ 1] += b;
    }
}

static void trace_step(const Graph *g, const int *parent, long long step, long long b, long long total) {
    int *nodes = xmalloc((size_t)g->n * sizeof(int));
    int len = 0;
    for (int v = g->T; v != g->S; v = g->from[parent[v]]) nodes[len++] = v;
    nodes[len++] = g->S;

    char lab[NAME_LEN + 8];
    printf("  %3lld. ", step);
    for (int i = len - 1; i >= 0; i--) {
        if (len > 12 && i == len - 7) { printf("... -> "); i = 3; }
        node_label(g, nodes[i], lab, sizeof(lab));
        printf("%s%s", lab, i > 0 ? " -> " : "");
    }
    printf("   bottleneck=%lld  total=%lld\n", b, total);
    free(nodes);
}

long long edmonds_karp(Graph *g, Counters *c) {
    int *parent = xmalloc((size_t)g->n * sizeof(int));
    int *queue  = xmalloc((size_t)g->n * sizeof(int));
    long long flow = 0;

    while (bfs_find_path(g, parent, queue, c, 0)) {
        long long b = path_bottleneck(g, parent);
        c->augmentations++;
        flow += b;
        if (g_trace) {
            if (c->augmentations <= TRACE_LIMIT) trace_step(g, parent, c->augmentations, b, flow);
            else if (c->augmentations == TRACE_LIMIT + 1) printf("  ... (trace stops after %d steps)\n", TRACE_LIMIT);
        }
        apply_path(g, parent, b);
    }
    free(parent); free(queue);
    return flow;
}

/* ---- Dinic's Algorithm: Level graph BFS + iterative DFS blocking flow ---- */
static int dinic_bfs(Graph *g, int *level, int *queue, Counters *c) {
    for (int i = 0; i < g->n; i++) level[i] = -1;
    level[g->S] = 0;
    int head = 0, tail = 0;
    queue[tail++] = g->S;
    c->searches++;

    while (head < tail) {
        int u = queue[head++];
        for (int k = g->adjStart[u]; k < g->adjStart[u + 1]; k++) {
            int e = g->adj[k];
            int v = g->to[e];
            c->relaxations++;
            if (g->cap[e] > 0 && level[v] == -1) {
                level[v] = level[u] + 1;
                queue[tail++] = v;
            }
        }
    }
    return level[g->T] != -1;
}

long long dinic_max_flow(Graph *g, Counters *c) {
    int *level  = xmalloc((size_t)g->n * sizeof(int));
    int *queue  = xmalloc((size_t)g->n * sizeof(int));
    int *cur    = xmalloc((size_t)g->n * sizeof(int));
    int *stack  = xmalloc((size_t)g->n * sizeof(int));
    int *parent = xmalloc((size_t)g->n * sizeof(int));
    long long flow = 0;

    while (dinic_bfs(g, level, queue, c)) {
        for (int i = 0; i < g->n; i++) cur[i] = g->adjStart[i];
        /* Iterative blocking flow using current-arc pointer */
        for (;;) {
            int sp = 0, found = 0;
            stack[sp++] = g->S;
            parent[g->S] = -2;

            while (sp > 0) {
                int u = stack[sp - 1];
                if (u == g->T) { found = 1; break; }
                int advanced = 0;
                while (cur[u] < g->adjStart[u + 1]) {
                    int e = g->adj[cur[u]];
                    int v = g->to[e];
                    c->relaxations++;
                    if (g->cap[e] > 0 && level[v] == level[u] + 1) {
                        parent[v] = e;
                        stack[sp++] = v;
                        advanced = 1;
                        break;
                    }
                    cur[u]++;
                }
                if (!advanced) {
                    level[u] = -1; /* dead end in this phase */
                    sp--;
                    if (sp > 0) cur[stack[sp - 1]]++;
                }
            }
            if (!found) break;

            long long b = path_bottleneck(g, parent);
            apply_path(g, parent, b);
            flow += b;
            c->augmentations++;
        }
    }

    free(level); free(queue); free(cur); free(stack); free(parent);
    return flow;
}

static void reachable_from_source(const Graph *g, char *reach) {
    int *queue = xmalloc((size_t)g->n * sizeof(int));
    memset(reach, 0, (size_t)g->n);
    int head = 0, tail = 0;
    queue[tail++] = g->S;
    reach[g->S] = 1;
    while (head < tail) {
        int u = queue[head++];
        for (int k = g->adjStart[u]; k < g->adjStart[u + 1]; k++) {
            int e = g->adj[k];
            if (g->cap[e] > 0 && !reach[g->to[e]]) {
                reach[g->to[e]] = 1;
                queue[tail++] = g->to[e];
            }
        }
    }
    free(queue);
}

static long long min_cut_value(const Graph *g, const char *reach) {
    long long cut = 0;
    for (int e = 0; e < g->m; e++)
        if (g->orig[e] > 0 && reach[g->from[e]] && !reach[g->to[e]]) cut += g->orig[e];
    return cut;
}

static int check_constraints(const Graph *g) {
    int bad = 0;
    long long *net = xcalloc((size_t)g->n, sizeof(long long));
    for (int e = 0; e < g->m; e += 2) {
        long long f = g->orig[e] - g->cap[e];
        if (f < 0 || f > g->orig[e]) bad++;
        if (g->cap[e + 1] != f) bad++;
        net[g->from[e]] -= f;
        net[g->to[e]]   += f;
    }
    for (int v = 0; v < g->n; v++)
        if (v != g->S && v != g->T && net[v] != 0) bad++;
    free(net);
    return bad;
}


/* ============================================================================
 *   COMPONENT 4 : BASELINE AND BENCHMARKING MODULE
 * ========================================================================== */

long long dfs_ford_fulkerson(Graph *g, Counters *c) {
    int *parent = xmalloc((size_t)g->n * sizeof(int));
    int *it     = xmalloc((size_t)g->n * sizeof(int));
    int *stack  = xmalloc((size_t)g->n * sizeof(int));
    long long flow = 0;

    for (;;) {
        for (int i = 0; i < g->n; i++) { parent[i] = -1; it[i] = g->adjStart[i]; }
        parent[g->S] = -2;
        int sp = 0, found = 0;
        stack[sp++] = g->S;
        c->searches++;

        while (sp > 0) {
            int u = stack[sp - 1];
            if (u == g->T) { found = 1; break; }
            if (it[u] < g->adjStart[u + 1]) {
                int e = g->adj[it[u]++];
                int v = g->to[e];
                c->relaxations++;
                if (g->cap[e] > 0 && parent[v] == -1) {
                    parent[v] = e;
                    stack[sp++] = v;
                }
            } else sp--;
        }
        if (!found) break;

        long long b = path_bottleneck(g, parent);
        apply_path(g, parent, b);
        flow += b;
        c->augmentations++;
    }
    free(parent); free(it); free(stack);
    return flow;
}

long long greedy_shortest_path(Graph *g, Counters *c) {
    int *parent = xmalloc((size_t)g->n * sizeof(int));
    int *queue  = xmalloc((size_t)g->n * sizeof(int));
    long long flow = 0;
    while (bfs_find_path(g, parent, queue, c, 1)) {
        long long b = path_bottleneck(g, parent);
        apply_path(g, parent, b);
        flow += b;
        c->augmentations++;
    }
    free(parent); free(queue);
    return flow;
}

static long long brute_force_min_cut(const Graph *g, long long *subsets) {
    int k = g->nReal;
    if (k > BRUTE_MAX_NODES) return -1;
    char *inR = xcalloc((size_t)g->n, 1);
    long long best = LLONG_MAX;
    *subsets = 0;

    for (unsigned long mask = 0; mask < (1UL << k); mask++) {
        for (int i = 0; i < k; i++) inR[i] = (char)((mask >> i) & 1);
        inR[g->S] = 1;
        inR[g->T] = 0;
        long long cut = 0;
        for (int e = 0; e < g->m; e++)
            if (g->orig[e] > 0 && inR[g->from[e]] && !inR[g->to[e]]) cut += g->orig[e];
        if (cut < best) best = cut;
        (*subsets)++;
    }
    free(inR);
    return best;
}

typedef long long (*FlowFn)(Graph *, Counters *);

typedef struct {
    const char *name;
    FlowFn fn;
    long long flow;
    double mean, min, max;
    Counters c;
    size_t memBytes;
} BenchRes;

static void bench_one(Graph *g, BenchRes *r, int runs) {
    double sum = 0;
    r->min = 1e30; r->max = 0;
    for (int i = 0; i < runs; i++) {
        Counters c = {0, 0, 0};
        reset_flow(g);
        double t0 = now_ms();
        long long f = r->fn(g, &c);
        double t = now_ms() - t0;
        sum += t;
        if (t < r->min) r->min = t;
        if (t > r->max) r->max = t;
        r->flow = f;
        r->c = c;
    }
    r->mean = sum / runs;
}

static void complexity_check(const Graph *g, const Counters *ek) {
    double V = g->n, E = g->m / 2.0;
    double worst = V * E * E;
    printf("\n Asymptotic analysis (Edmonds-Karp)\n");
    printf("   V = %.0f , E = %.0f\n", V, E);
    printf("   worst case  V*E^2              = %.3e\n", worst);
    printf("   measured edge relaxations      = %lld\n", ek->relaxations);
    printf("   measured / worst case          = %.2e\n", worst > 0 ? (double)ek->relaxations / worst : 0.0);
    printf("   augmentations (bound V*E = %.0f) = %lld\n", V * E, ek->augmentations);
    printf("   -> real road-like graphs run far below the worst case because\n");
    printf("      BFS stops early and few edges become the bottleneck.\n");
}

static void run_benchmark(Graph *g, int runs) {
    BenchRes res[4] = {
        { "Edmonds-Karp",    edmonds_karp,         0, 0, 0, 0, {0,0,0}, 0 },
        { "Dinic's",         dinic_max_flow,       0, 0, 0, 0, {0,0,0}, 0 },
        { "DFS Ford-Fulk.",  dfs_ford_fulkerson,   0, 0, 0, 0, {0,0,0}, 0 },
        { "Greedy shortest", greedy_shortest_path, 0, 0, 0, 0, {0,0,0}, 0 }
    };
    int saveTrace = g_trace;
    g_trace = 0;

    for (int i = 0; i < 4; i++) bench_one(g, &res[i], runs);
    g_trace = saveTrace;

    size_t base = graph_bytes(g);
    res[0].memBytes = base + 2 * (size_t)g->n * sizeof(int);
    res[1].memBytes = base + 5 * (size_t)g->n * sizeof(int);
    res[2].memBytes = base + 3 * (size_t)g->n * sizeof(int);
    res[3].memBytes = base + 2 * (size_t)g->n * sizeof(int);

    printf("\n Each algorithm run %d times on the same network.\n\n", runs);
    printf(" %-16s %9s %6s %9s %9s %9s %11s %7s\n",
           "Algorithm", "Flow", "Gap%", "Mean ms", "Searches", "Augment.", "Relaxations", "Mem KB");
    printf(" %.*s\n", LINE_W + 8, "------------------------------------------------------------------------------------");
    for (int i = 0; i < 4; i++) {
        double gap = res[0].flow > 0 ? 100.0 * (double)(res[0].flow - res[i].flow) / (double)res[0].flow : 0.0;
        printf(" %-16s %9lld %6.2f %9.3f %9lld %9lld %11lld %7.1f\n",
               res[i].name, res[i].flow, gap, res[i].mean,
               res[i].c.searches, res[i].c.augmentations, res[i].c.relaxations,
               res[i].memBytes / 1024.0);
    }
    printf("\n Gap%% = distance from the optimal answer (Edmonds-Karp & Dinic's are exact).\n");
    printf(" Memory is an estimate of the arrays allocated, not measured from the OS.\n");

    double top = res[0].mean;
    for (int i = 1; i < 4; i++) if (res[i].mean > top) top = res[i].mean;
    if (top <= 0) top = 1e-9;
    printf("\n Mean runtime plot (each # is about %.4f ms)\n", top / 40.0);
    for (int i = 0; i < 4; i++) {
        int bars = (int)(40.0 * res[i].mean / top + 0.5);
        if (bars < 1) bars = 1;
        printf(" %-16s |", res[i].name);
        for (int j = 0; j < bars; j++) putchar('#');
        printf(" %.3f ms  (min %.3f, max %.3f)\n", res[i].mean, res[i].min, res[i].max);
    }
    complexity_check(g, &res[0].c);
}


/* ============================================================================
 *   COMPONENT 5 : EXPLANATION, REPORTING, WHAT-IF SIMULATOR & JSON EXPORT
 * ========================================================================== */

#define CLR_RESET "\033[0m"
#define CLR_HEAD  "\033[30;47m"
#define CLR_GREY  "\033[90m"

static void ui_clear(void) {
    if (useColor) printf("\033[2J\033[H");
    else printf("\n\n");
}

static void ui_rule(void) {
    if (useColor) printf(CLR_GREY);
    for (int i = 0; i < LINE_W; i++) putchar('-');
    if (useColor) printf(CLR_RESET);
    putchar('\n');
}

static void ui_head(const char *title) {
    if (useColor) printf(CLR_HEAD);
    printf(" %-*s ", LINE_W - 2, title);
    if (useColor) printf(CLR_RESET);
    putchar('\n');
}

static void ui_grey(const char *text) {
    if (useColor) printf(CLR_GREY "%s" CLR_RESET, text);
    else printf("%s", text);
}

static void read_line(const char *prompt, char *buf, int size) {
    printf("%s", prompt);
    fflush(stdout);
    if (!fgets(buf, size, stdin)) { printf("\n"); exit(0); }
    buf[strcspn(buf, "\r\n")] = '\0';
}

static void pause_screen(void) {
    char tmp[16];
    read_line("\n Press Enter to continue...", tmp, sizeof(tmp));
}

static void enable_ansi(void) {
#ifdef _WIN32
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (h != INVALID_HANDLE_VALUE && GetConsoleMode(h, &mode))
        SetConsoleMode(h, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
#endif
}

static Dataset DS;
static Graph   G;
static int dsLoaded = 0, graphBuilt = 0, flowDone = 0;
static long long lastFlow = 0;
static Counters  lastCnt;
static double    lastMs = 0;

static void drop_results(void) {
    if (graphBuilt) free_graph(&G);
    graphBuilt = flowDone = 0;
    lastFlow = 0;
    memset(&lastCnt, 0, sizeof(lastCnt));
}

static void new_dataset(void) {
    drop_results();
    if (dsLoaded) ds_free(&DS);
    ds_init(&DS);
    dsLoaded = 0;
}

static long long total_demand(const Dataset *d) {
    long long s = 0;
    for (int i = 0; i < d->nEntry; i++) s += d->entryDemand[i];
    return s;
}

static void solve_current(int trace) {
    if (graphBuilt) free_graph(&G);
    build_graph(&DS, &G);
    graphBuilt = 1;
    memset(&lastCnt, 0, sizeof(lastCnt));
    g_trace = trace;
    double t0 = now_ms();
    lastFlow = edmonds_karp(&G, &lastCnt);
    lastMs = now_ms() - t0;
    g_trace = 0;
    flowDone = 1;
}

static void report_officer(void) {
    Graph *g = &G;
    Dataset *d = &DS;
    long long demand = total_demand(d);
    long long unmet = demand - lastFlow;
    char *reach = xcalloc((size_t)g->n, 1);
    reachable_from_source(g, reach);
    long long cut = min_cut_value(g, reach);
    int violations = check_constraints(g);

    ui_head("OFFICER REPORT");
    printf("\n");
    printf(" Network throughput (max flow)  : %lld vehicles/min\n", lastFlow);
    printf(" Total demand at entry points   : %lld vehicles/min\n", demand);
    printf(" Unmet demand                   : %lld vehicles/min (%.1f%%)\n",
           unmet, demand > 0 ? 100.0 * (double)unmet / (double)demand : 0.0);
    printf(" Minimum cut capacity           : %lld   %s\n", cut,
           cut == lastFlow ? "(equals the flow, so the flow is maximum)" : "(MISMATCH!)");
    printf(" Constraint violations          : %d\n", violations);
    printf(" Closed roads (carry no traffic): %d\n", d->closedRoads);

    printf("\n Entry points\n");
    ui_rule();
    printf(" %-16s %10s %10s %10s\n", "Junction", "Demand", "Served", "Unmet");
    int shown = 0;
    for (int i = 0; i < d->nEntry; i++) {
        int e = 2 * (d->nRoads + i);
        long long served = g->orig[e] - g->cap[e];
        if (shown < 12) {
            printf(" %-16s %10lld %10lld %10lld\n", d->names[d->entryNode[i]],
                   d->entryDemand[i], served, d->entryDemand[i] - served);
            shown++;
        }
    }
    if (d->nEntry > shown) { ui_grey(" ...\n"); printf(" (%d more entry points not shown)\n", d->nEntry - shown); }

    printf("\n Bottleneck roads (minimum cut)\n");
    ui_rule();
    int count = 0;
    for (int e = 0; e < g->m; e += 2) {
        if (g->roadIdx[e] < 0 || g->orig[e] <= 0) continue;
        if (reach[g->from[e]] && !reach[g->to[e]]) {
            if (count < 15) {
                Road *r = &d->roads[g->roadIdx[e]];
                printf(" %-8s %-12s -> %-12s  full at %lld veh/min\n", r->id,
                       d->names[r->from], d->names[r->to], g->orig[e]);
            }
            count++;
        }
    }
    if (count == 0) printf(" None. No road is holding traffic back.\n");
    if (count > 15) printf(" ... and %d more bottleneck roads\n", count - 15);

    printf("\n Advice\n");
    ui_rule();
    if (unmet == 0) {
        printf(" All demand can be served. No signal change is needed.\n");
    } else if (count == 0) {
        printf(" Demand is limited by the entry points, not by the roads.\n");
    } else {
        int printed = 0;
        for (int e = 0; e < g->m && printed < 10; e += 2) {
            if (g->roadIdx[e] < 0 || g->orig[e] <= 0) continue;
            if (reach[g->from[e]] && !reach[g->to[e]]) {
                Road *r = &d->roads[g->roadIdx[e]];
                printf(" - Extend green time on Road %s (%s -> %s). It is full at %lld veh/min.\n",
                       r->id, d->names[r->from], d->names[r->to], g->orig[e]);
                printed++;
            }
        }
        if (count > printed) printf(" - (%d more roads in the bottleneck list above)\n", count - printed);
        printf(" - Widening any road that is NOT in the list will not raise throughput.\n");
    }
    if (g->n > 5000)
        printf(" - Network is large: Dinic's algorithm O(V^2 E) is faster than Edmonds-Karp.\n");
    printf(" - If journey time matters, use min cost max flow (this model ignores delay).\n");
    free(reach);
}

/* ---- Export solved graph + min-cut report as JSON ---- */
static int export_json_report(const char *outPath) {
    if (!flowDone) return -1;
    FILE *fp = fopen(outPath, "w");
    if (!fp) return -1;

    char *reach = xcalloc((size_t)G.n, 1);
    reachable_from_source(&G, reach);
    long long demand = total_demand(&DS);

    fprintf(fp, "{\n");
    fprintf(fp, "  \"source\": \"%s\",\n", DS.source);
    fprintf(fp, "  \"maxFlow\": %lld,\n", lastFlow);
    fprintf(fp, "  \"totalDemand\": %lld,\n", demand);
    fprintf(fp, "  \"unmetDemand\": %lld,\n", demand - lastFlow);
    fprintf(fp, "  \"minCutCapacity\": %lld,\n", min_cut_value(&G, reach));
    fprintf(fp, "  \"runtimeMs\": %.3f,\n", lastMs);
    fprintf(fp, "  \"searches\": %lld,\n", lastCnt.searches);
    fprintf(fp, "  \"augmentations\": %lld,\n", lastCnt.augmentations);
    fprintf(fp, "  \"relaxations\": %lld,\n", lastCnt.relaxations);
    fprintf(fp, "  \"violations\": %d,\n", check_constraints(&G));

    fprintf(fp, "  \"nodes\": [\n");
    for (int i = 0; i < DS.nNodes; i++) {
        fprintf(fp, "    {\"id\": \"%s\", \"reachableFromSource\": %s}%s\n",
                DS.names[i], reach[i] ? "true" : "false", i + 1 < DS.nNodes ? "," : "");
    }
    fprintf(fp, "  ],\n");

    fprintf(fp, "  \"roads\": [\n");
    for (int e = 0; e < 2 * DS.nRoads; e += 2) {
        int rIdx = G.roadIdx[e];
        const Road *r = &DS.roads[rIdx];
        long long flow = G.orig[e] - G.cap[e];
        int isCut = (G.orig[e] > 0 && reach[G.from[e]] && !reach[G.to[e]]);
        fprintf(fp,
                "    {\"id\": \"%s\", \"from\": \"%s\", \"to\": \"%s\", "
                "\"capacity\": %lld, \"flow\": %lld, \"status\": \"%s\", \"inMinCut\": %s}%s\n",
                r->id, DS.names[r->from], DS.names[r->to],
                G.orig[e], flow, r->status, isCut ? "true" : "false",
                e + 2 < 2 * DS.nRoads ? "," : "");
    }
    fprintf(fp, "  ]\n}\n");

    free(reach);
    fclose(fp);
    return 0;
}

/* ---- Interactive What-If Road Closure / Capacity Simulator ---- */
static void screen_what_if(void) {
    ui_head("WHAT-IF SIMULATOR (ROAD CLOSURE / GREEN-TIME EXTENSION)");
    if (!dsLoaded) { printf("\n Load or generate a dataset first.\n"); return; }
    if (!flowDone) solve_current(0);

    long long baseline = lastFlow;
    printf("\n Baseline max flow: %lld veh/min\n", baseline);

    if (DS.nRoads <= 25) {
        printf("\n Roads in current network:\n");
        for (int i = 0; i < DS.nRoads; i++) {
            printf("   %-6s  %-12s -> %-12s  cap=%-6lld  [%s]\n",
                   DS.roads[i].id, DS.names[DS.roads[i].from],
                   DS.names[DS.roads[i].to], DS.roads[i].cap, DS.roads[i].status);
        }
    }

    char id[FIELD_LEN], capBuf[32];
    read_line("\n Road ID to modify (e.g. R13): ", id, sizeof(id));
    int idx = find_road_by_id(&DS, id);
    if (idx < 0) { printf(" Road '%s' not found.\n", id); return; }

    Road *r = &DS.roads[idx];
    printf(" Current: %s (%s -> %s), capacity = %lld, status = %s\n",
           r->id, DS.names[r->from], DS.names[r->to], r->cap, r->status);
    read_line(" New capacity (0 to simulate closure, or larger for extra green time): ", capBuf, sizeof(capBuf));

    long long newCap = 0;
    if (!parse_ll(capBuf, &newCap) || newCap < 0 || newCap > MAX_CAP) {
        printf(" Invalid capacity.\n");
        return;
    }

    r->cap = newCap;
    if (newCap == 0) {
        strcpy(r->status, "closed");
        DS.closedRoads++;
    } else {
        strcpy(r->status, "open");
    }

    solve_current(0);
    long long delta = lastFlow - baseline;
    printf("\n Simulation result:\n");
    printf("   Baseline max flow : %lld veh/min\n", baseline);
    printf("   Updated max flow  : %lld veh/min  (%+lld veh/min)\n", lastFlow, delta);
    if (delta < 0)
        printf("   Impact: Closing/reducing %s caused %lld veh/min throughput loss.\n", r->id, -delta);
    else if (delta > 0)
        printf("   Impact: Extending capacity on %s raised network throughput by +%lld veh/min.\n", r->id, delta);
    else
        printf("   Impact: Throughput unchanged (this road is not the sole bottleneck).\n");
}

static void screen_status(void) {
    if (dsLoaded)
        printf(" Dataset : %s  (%d junctions, %d roads, %d entries, %d exits)\n",
               DS.source, DS.nNodes, DS.nRoads, DS.nEntry, DS.nExit);
    else
        printf(" Dataset : none loaded\n");
    if (graphBuilt)
        printf(" Graph   : built  (%d nodes incl. source/sink, %d edges)\n", G.n, G.m / 2);
    else
        printf(" Graph   : not built\n");
    if (flowDone)
        printf(" Result  : max flow = %lld veh/min  (%.3f ms)\n", lastFlow, lastMs);
    else
        printf(" Result  : not computed\n");
}

static void screen_menu(void) {
    ui_clear();
    ui_head("URBAN TRAFFIC SIGNAL COORDINATOR");
    ui_grey(" DAA Challenge 6  |  Network Throughput Optimisation  |  Vedansh Singh\n");
    ui_rule();
    screen_status();
    ui_rule();
    printf("  [1]  Load road data from CSV or JSON file\n");
    printf("  [2]  Generate a dataset (small / medium / large)\n");
    printf("  [3]  Show data cleaning report\n");
    printf("  [4]  Build graph and run maximum flow (Edmonds-Karp)\n");
    printf("  [5]  Officer report (throughput, bottlenecks, advice)\n");
    printf("  [6]  Benchmark: Edmonds-Karp vs Dinic's vs DFS vs Greedy\n");
    printf("  [7]  Verify min cut with brute force (small data only)\n");
    printf("  [8]  Extreme capacity test\n");
    printf("  [9]  Run test suite\n");
    printf("  [W]  What-if simulator (close road / extend green time)\n");
    printf("  [E]  Export solved network & min-cut report to JSON\n");
    printf("  [C]  Colours on/off        [0]  Exit\n");
    ui_rule();
}

static void screen_load(void) {
    char path[120];
    ui_head("LOAD CSV OR JSON FILE");
    ui_grey(" Try: data/sample_small.csv, data/sample_city.csv, data/sample_invalid.csv, data/sample_city.json\n\n");
    read_line(" File name: ", path, sizeof(path));
    if (path[0] == '\0') { printf(" No file name given.\n"); return; }
    new_dataset();
    if (load_dataset_auto(&DS, path) != 0) {
        printf(" Could not open or parse '%s'.\n", path);
        ds_free(&DS); ds_init(&DS);
        return;
    }
    dsLoaded = 1;
    printf("\n Loaded %d junctions, %d roads. %d records rejected, %d merged.\n",
           DS.nNodes, DS.nRoads, DS.rejected, DS.merged);
    if (DS.rejected || DS.merged || DS.nLog) printf(" Choose option 3 to read the cleaning log.\n");
}

static void screen_generate(void) {
    char buf[16];
    ui_head("GENERATE DATASET");
    printf("\n  [1] Small   - 3 junctions, hand verifiable example (answer 17)\n");
    printf("  [2] Medium  - 20 x 25 grid, about 500 junctions, 1,900 roads\n");
    printf("  [3] Large   - 100 x 110 grid, 11,000 junctions, 65,000 roads\n\n");
    read_line(" Choice: ", buf, sizeof(buf));
    int c = atoi(buf);
    if (c < 1 || c > 3) { printf(" Cancelled.\n"); return; }
    new_dataset();
    if (c == 1) generate_small(&DS);
    if (c == 2) generate_grid(&DS, 20, 25, 0, 1);
    if (c == 3) generate_grid(&DS, 100, 110, 1, 1);
    dsLoaded = 1;
    printf("\n Generated: %d junctions, %d roads, %d entries, %d exits.\n",
           DS.nNodes, DS.nRoads, DS.nEntry, DS.nExit);
}

static void screen_run(void) {
    char buf[16];
    ui_head("MAXIMUM FLOW  (Edmonds-Karp)");
    if (!dsLoaded) { printf("\n Load or generate a dataset first (option 1 or 2).\n"); return; }
    int trace = 0;
    if (DS.nNodes <= 30) {
        read_line("\n Show every augmenting path? (y/n): ", buf, sizeof(buf));
        trace = (buf[0] == 'y' || buf[0] == 'Y');
    } else {
        printf("\n Large network, trace is off. Running...\n");
    }
    printf("\n");
    solve_current(trace);
    printf("\n Max flow        : %lld vehicles/min\n", lastFlow);
    printf(" Time            : %.3f ms\n", lastMs);
    printf(" BFS searches    : %lld\n", lastCnt.searches);
    printf(" Augmentations   : %lld\n", lastCnt.augmentations);
    printf(" Edge relaxations: %lld\n", lastCnt.relaxations);
    printf(" Violations      : %d\n", check_constraints(&G));
    printf("\n Use option 5 for the officer report.\n");
}

static void screen_benchmark(void) {
    char buf[16];
    ui_head("BENCHMARK");
    if (!dsLoaded) { printf("\n Load or generate a dataset first.\n"); return; }
    if (!graphBuilt) solve_current(0);
    int runs = 10;
    if (G.n > 5000) {
        read_line("\n Large network, each run takes a while. Number of runs (default 3): ", buf, sizeof(buf));
        runs = atoi(buf); if (runs < 1) runs = 3;
    } else {
        read_line("\n Number of runs (default 10): ", buf, sizeof(buf));
        runs = atoi(buf); if (runs < 1) runs = 10;
    }
    printf("\n Running...\n");
    run_benchmark(&G, runs);
    solve_current(0);
}

static void screen_brute(void) {
    ui_head("BRUTE FORCE MIN CUT CHECK");
    if (!dsLoaded) { printf("\n Load or generate a dataset first.\n"); return; }
    if (!flowDone) solve_current(0);
    if (DS.nNodes > BRUTE_MAX_NODES) {
        printf("\n Brute force needs 2^V cuts. %d junctions is too many (limit %d).\n",
               DS.nNodes, BRUTE_MAX_NODES);
        return;
    }
    long long subsets = 0;
    double t0 = now_ms();
    long long best = brute_force_min_cut(&G, &subsets);
    double ms = now_ms() - t0;
    printf("\n Cuts examined (2^%d)  : %lld\n", DS.nNodes, subsets);
    printf(" Smallest cut found    : %lld\n", best);
    printf(" Edmonds-Karp max flow : %lld\n", lastFlow);
    printf(" Brute force time      : %.3f ms\n", ms);
    printf("\n %s\n", best == lastFlow ? "MATCH: max flow = min cut, the answer is verified."
                                      : "MISMATCH: something is wrong!");
}

static void screen_extreme(void) {
    ui_head("EXTREME CAPACITY TEST");
    printf("\n Same 10 x 10 grid, every capacity multiplied by a large factor.\n");
    printf(" If an algorithm depends on the flow value, it will slow down.\n\n");
    printf(" %-10s %-14s | %-22s | %-22s\n", "Scale", "Max flow", "Edmonds-Karp", "DFS Ford-Fulkerson");
    printf(" %-10s %-14s | %-10s %-10s | %-10s %-10s\n", "", "", "augment.", "ms", "augment.", "ms");
    ui_rule();
    long long scales[3] = { 1, 1000, 1000000 };
    for (int i = 0; i < 3; i++) {
        Dataset *d = xmalloc(sizeof(Dataset));
        Graph g;
        Counters c1 = {0,0,0}, c2 = {0,0,0};
        ds_init(d);
        generate_grid(d, 10, 10, 0, scales[i]);
        build_graph(d, &g);
        double t0 = now_ms();
        long long f1 = edmonds_karp(&g, &c1);
        double t1 = now_ms() - t0;
        reset_flow(&g);
        t0 = now_ms();
        long long f2 = dfs_ford_fulkerson(&g, &c2);
        double t2 = now_ms() - t0;
        printf(" x%-9lld %-14lld | %-10lld %-10.3f | %-10lld %-10.3f %s\n",
               scales[i], f1, c1.augmentations, t1, c2.augmentations, t2,
               f1 == f2 ? "" : "(flows differ!)");
        free_graph(&g); ds_free(d); free(d);
    }
    printf("\n Observation: the flow value grew a million times but the work did not.\n");
    printf(" O(E*|f*|) for DFS Ford-Fulkerson is a WORST case bound. It is reached only\n");
    printf(" when the DFS keeps picking paths with tiny bottlenecks. Edmonds-Karp's\n");
    printf(" O(V*E^2) bound never depends on capacities, which is why it is the safe choice.\n");
}

static void screen_export(void) {
    char path[120];
    ui_head("EXPORT JSON REPORT");
    if (!flowDone) { printf("\n Run option 4 first.\n"); return; }
    read_line("\n Output JSON file name (e.g. report.json): ", path, sizeof(path));
    if (!path[0]) { printf(" Cancelled.\n"); return; }
    if (export_json_report(path) == 0) printf(" Exported solved network and min-cut report to '%s'.\n", path);
    else printf(" Failed to write '%s'.\n", path);
}


/* ============================================================================
 *   COMPONENT 6 : TESTING AND EVALUATION SUITE
 * ========================================================================== */

static int testsPassed = 0, testsFailed = 0;

static void check(const char *name, int ok) {
    printf("  [%s] %s\n", ok ? "PASS" : "FAIL", name);
    if (ok) testsPassed++; else testsFailed++;
}

static long long solve_dataset(Dataset *d, Graph *g, Counters *c) {
    memset(c, 0, sizeof(*c));
    build_graph(d, g);
    return edmonds_karp(g, c);
}

static int run_all_tests(void) {
    Dataset *d = xmalloc(sizeof(Dataset));
    Graph g;
    Counters c;
    long long f, subsets;
    testsPassed = testsFailed = 0;
    g_trace = 0;

    ui_head("TEST SUITE");
    printf("\n Verified answers and edge cases\n");
    ui_rule();

    /* 1 + 2 : hand verified example + Dinic parity */
    ds_init(d); generate_small(d);
    f = solve_dataset(d, &g, &c);
    check("hand example: max flow = 17 (worked out on paper)", f == 17);
    check("hand example: brute force min cut = 17 (independent check)",
          brute_force_min_cut(&g, &subsets) == 17);
    {
        char *reach = xcalloc((size_t)g.n, 1);
        reachable_from_source(&g, reach);
        check("hand example: min cut capacity equals the flow", min_cut_value(&g, reach) == f);
        free(reach);
    }
    check("hand example: zero constraint violations", check_constraints(&g) == 0);
    {
        Counters cd = {0, 0, 0};
        reset_flow(&g);
        long long fd = dinic_max_flow(&g, &cd);
        check("hand example: Dinic's algorithm matches 17", fd == 17 && check_constraints(&g) == 0);
    }
    free_graph(&g); ds_free(d);

    /* 3 : empty input */
    ds_init(d);
    f = solve_dataset(d, &g, &c);
    check("edge case 1: empty input -> flow 0, no crash", f == 0);
    free_graph(&g); ds_free(d);

    /* 4 : single node that is both entry and exit */
    ds_init(d);
    { int a = ds_new_node(d, "A"); ds_add_entry(d, a, 5); ds_add_exit(d, a); }
    f = solve_dataset(d, &g, &c);
    check("edge case 2: single node (entry = exit) -> flow = demand 5", f == 5);
    free_graph(&g); ds_free(d);

    /* 5 : disconnected source and sink */
    ds_init(d);
    {
        int a = ds_new_node(d, "A"), b = ds_new_node(d, "B"), t = ds_new_node(d, "T");
        ds_add_entry(d, a, 9); ds_add_exit(d, t);
        ds_add_road(d, "R1", a, b, 5, "peak", "main", "open");
    }
    f = solve_dataset(d, &g, &c);
    check("edge case 3: source and sink disconnected -> flow 0", f == 0);
    free_graph(&g); ds_free(d);

    /* 6 : zero capacity bottleneck */
    ds_init(d);
    {
        int a = ds_new_node(d, "A"), b = ds_new_node(d, "B"), t = ds_new_node(d, "T");
        ds_add_entry(d, a, 9); ds_add_exit(d, t);
        ds_add_road(d, "R1", a, b, 9, "peak", "main", "open");
        ds_add_road(d, "R2", b, t, 0, "peak", "main", "closed");
    }
    f = solve_dataset(d, &g, &c);
    check("edge case 4: zero capacity bottleneck -> flow 0", f == 0);
    free_graph(&g); ds_free(d);

    /* 7 : tied equal length paths */
    ds_init(d);
    {
        int p = ds_new_node(d, "P"), q1 = ds_new_node(d, "Q1"), q2 = ds_new_node(d, "Q2"), t = ds_new_node(d, "T");
        ds_add_entry(d, p, 4); ds_add_exit(d, t);
        ds_add_road(d, "R1", p, q1, 3, "peak", "main", "open");
        ds_add_road(d, "R2", p, q2, 3, "peak", "main", "open");
        ds_add_road(d, "R3", q1, t, 3, "peak", "main", "open");
        ds_add_road(d, "R4", q2, t, 3, "peak", "main", "open");
    }
    f = solve_dataset(d, &g, &c);
    {
        long long f1 = g.orig[0] - g.cap[0];
        long long f2 = g.orig[2] - g.cap[2];
        check("edge case 5: tied paths -> lowest node ID used first (3 and 1)",
              f == 4 && f1 == 3 && f2 == 1);
    }
    free_graph(&g); ds_free(d);

    /* 8 : compact 5-column CSV auto-inference */
    printf("\n CSV (5-col & invalid) and JSON loader tests\n");
    ui_rule();
    {
        const char *tmp5 = "tmp_5col_test.csv";
        FILE *fp = fopen(tmp5, "w");
        if (fp) {
            fputs("edge_id,from,to,capacity,status\n"
                  "E1,N1,N2,10,open\n"
                  "E2,N1,N3,8,open\n"
                  "E3,N2,N3,2,open\n"
                  "E4,N2,N4,8,open\n"
                  "E5,N3,N4,9,open\n", fp);
            fclose(fp);
            ds_init(d);
            int rc = load_csv(d, tmp5);
            long long f5 = solve_dataset(d, &g, &c);
            check("5-column CSV auto-registers nodes and solves to 17", rc == 0 && d->nNodes == 4 && f5 == 17);
            free_graph(&g); ds_free(d);
            remove(tmp5);
        } else check("could not create 5-col CSV test file", 0);
    }

    /* 9 : invalid input file */
    {
        const char *tmp = "tmp_invalid_test.csv";
        FILE *fp = fopen(tmp, "w");
        if (fp) {
            fputs("NODE,A\nNODE,B\nNODE,T\nENTRY,A,10\nEXIT,T\n"
                  "R1,A,B,5,peak,main,open\n"
                  "R2,A,B,3,peak,main,open\n"
                  "R3,B,T,-4,peak,main,open\n"
                  "R4,B,Z,6,peak,main,open\n"
                  "R5,B,B,6,peak,main,open\n"
                  "R6,B,T,,peak,main,open\n"
                  "R7,B,T,9,peak,main,closed\n"
                  "R8,A,T,abc,peak,main,open\n", fp);
            fclose(fp);
            ds_init(d);
            int rc = load_csv(d, tmp);
            check("loader opens invalid CSV file", rc == 0);
            check("5 bad records rejected (negative, unknown node, self loop, missing, text)",
                  d->rejected == 5);
            check("duplicate edge merged (capacity 5 + 3 = 8)",
                  d->merged == 1 && d->nRoads == 2 && d->roads[0].cap == 8);
            check("closed road accepted with capacity 0",
                  d->closedRoads == 1 && d->roads[1].cap == 0);
            ds_free(d);
            remove(tmp);
        } else check("could not create temporary test file", 0);
    }

    /* 10 : JSON loader test */
    {
        const char *tmpj = "tmp_json_test.json";
        FILE *fp = fopen(tmpj, "w");
        if (fp) {
            fputs("{\"nodes\":[\"A\",\"B\",\"T\"],\"entries\":[{\"node\":\"A\",\"demand\":10},{\"node\":\"B\",\"demand\":8}],"
                  "\"exits\":[\"T\"],\"roads\":[{\"id\":\"R1\",\"from\":\"A\",\"to\":\"B\",\"capacity\":2},"
                  "{\"id\":\"R2\",\"from\":\"A\",\"to\":\"T\",\"capacity\":8},"
                  "{\"id\":\"R3\",\"from\":\"B\",\"to\":\"T\",\"capacity\":9}]}\n", fp);
            fclose(fp);
            ds_init(d);
            int rc = load_json(d, tmpj);
            long long fj = solve_dataset(d, &g, &c);
            check("JSON loader parses network and solves to 17", rc == 0 && fj == 17);
            free_graph(&g); ds_free(d);
            remove(tmpj);
        } else check("could not create temporary JSON test file", 0);
    }

    /* 11 : extreme capacities */
    printf("\n Extreme values\n");
    ui_rule();
    {
        Counters ca, cb, cd;
        long long fa, fb, fd;
        ds_init(d);
        int a = ds_new_node(d, "A"), b = ds_new_node(d, "B"), t = ds_new_node(d, "T");
        long long C = 1000000000LL;
        ds_add_entry(d, a, C); ds_add_entry(d, b, C); ds_add_exit(d, t);
        ds_add_road(d, "R1", a, b, 1, "peak", "main", "open");
        ds_add_road(d, "R2", a, t, C, "peak", "main", "open");
        ds_add_road(d, "R3", b, t, C, "peak", "main", "open");
        fa = solve_dataset(d, &g, &ca);
        reset_flow(&g); memset(&cb, 0, sizeof(cb)); fb = dfs_ford_fulkerson(&g, &cb);
        reset_flow(&g); memset(&cd, 0, sizeof(cd)); fd = dinic_max_flow(&g, &cd);
        check("capacities of 1e9: Edmonds-Karp gives 2e9", fa == 2 * C);
        check("capacities of 1e9: Dinic & DFS Ford-Fulkerson agree", fb == fa && fd == fa);
        check("capacities of 1e9: Edmonds-Karp needs only a few augmentations", ca.augmentations <= 4);
        free_graph(&g); ds_free(d);
    }

    /* 12 : medium comparison */
    printf("\n Baseline comparison on medium data\n");
    ui_rule();
    {
        Counters c1, c2, c3, c4;
        long long f1, f2, f3, f4;
        ds_init(d); generate_grid(d, 20, 25, 0, 1);
        f1 = solve_dataset(d, &g, &c1);
        int viol = check_constraints(&g);
        reset_flow(&g); memset(&c2, 0, sizeof(c2)); f2 = dfs_ford_fulkerson(&g, &c2);
        reset_flow(&g); memset(&c3, 0, sizeof(c3)); f3 = greedy_shortest_path(&g, &c3);
        reset_flow(&g); memset(&c4, 0, sizeof(c4)); f4 = dinic_max_flow(&g, &c4);
        printf("     Edmonds-Karp = %lld, Dinic = %lld, DFS = %lld, Greedy = %lld\n", f1, f4, f2, f3);
        check("medium: zero constraint violations", viol == 0);
        check("medium: Dinic & DFS Ford-Fulkerson reach the exact same flow", f1 == f4 && f1 == f2);
        check("medium: greedy heuristic never beats the optimum", f3 <= f1);
        free_graph(&g); ds_free(d);
    }

    /* 13 : stress test */
    printf("\n Stress test (large data, may take a few seconds)\n");
    ui_rule();
    {
        ds_init(d); generate_grid(d, 100, 110, 1, 1);
        double t0 = now_ms();
        f = solve_dataset(d, &g, &c);
        double ms = now_ms() - t0;
        Counters cd = {0, 0, 0};
        reset_flow(&g);
        double td0 = now_ms();
        long long fd = dinic_max_flow(&g, &cd);
        double dms = now_ms() - td0;
        printf("     V = %d, E = %d, EK flow = %lld (%.1f ms), Dinic = %lld (%.1f ms)\n",
               g.n, g.m / 2, f, ms, fd, dms);
        check("large: finished and flow is positive", f > 0 && fd == f);
        check("large: zero constraint violations", check_constraints(&g) == 0);
        free_graph(&g); ds_free(d);
    }

    free(d);
    printf("\n");
    ui_rule();
    printf(" Result: %d passed, %d failed\n", testsPassed, testsFailed);
    return testsFailed == 0 ? 0 : 1;
}


/* ============================================================================
 *   MAIN : CLI flags + interactive menu loop
 * ========================================================================== */

static void print_help(const char *prog) {
    printf("Urban Traffic Signal Coordinator (Maximum Flow Engine)\n\n");
    printf("Usage: %s [options]\n\n", prog);
    printf("Options (if none given, starts interactive TUI):\n");
    printf("  --load <path>         Load CSV or JSON road network file\n");
    printf("  --small               Generate built-in 3-junction example (flow = 17)\n");
    printf("  --medium              Generate 20x25 synthetic city grid\n");
    printf("  --large               Generate 100x110 synthetic stress grid\n");
    printf("  --solve               Run Edmonds-Karp maximum flow\n");
    printf("  --report              Print traffic officer report (implies --solve)\n");
    printf("  --benchmark [runs]    Benchmark EK vs Dinic vs DFS vs Greedy\n");
    printf("  --export-json <file>  Export solved flows & min-cut to JSON\n");
    printf("  --test                Run full automated test suite\n");
    printf("  --no-color            Disable ANSI escape colours\n");
    printf("  --help                Show this help message\n");
}

int main(int argc, char **argv) {
    enable_ansi();
    ds_init(&DS);

    if (argc > 1) {
        int doSolve = 0, doReport = 0, doBench = 0, benchRuns = 10;
        const char *exportPath = NULL;

        for (int i = 1; i < argc; i++) {
            if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
                print_help(argv[0]);
                return 0;
            } else if (strcmp(argv[i], "--no-color") == 0) {
                useColor = 0;
            } else if (strcmp(argv[i], "--test") == 0) {
                int rc = run_all_tests();
                return rc;
            } else if (strcmp(argv[i], "--load") == 0 && i + 1 < argc) {
                new_dataset();
                if (load_dataset_auto(&DS, argv[++i]) != 0) {
                    fprintf(stderr, "Error: could not open or parse '%s'\n", argv[i]);
                    return 1;
                }
                dsLoaded = 1;
            } else if (strcmp(argv[i], "--small") == 0) {
                new_dataset(); generate_small(&DS); dsLoaded = 1;
            } else if (strcmp(argv[i], "--medium") == 0) {
                new_dataset(); generate_grid(&DS, 20, 25, 0, 1); dsLoaded = 1;
            } else if (strcmp(argv[i], "--large") == 0) {
                new_dataset(); generate_grid(&DS, 100, 110, 1, 1); dsLoaded = 1;
            } else if (strcmp(argv[i], "--solve") == 0) {
                doSolve = 1;
            } else if (strcmp(argv[i], "--report") == 0) {
                doSolve = 1; doReport = 1;
            } else if (strcmp(argv[i], "--benchmark") == 0) {
                doBench = 1;
                if (i + 1 < argc && isdigit((unsigned char)argv[i + 1][0])) {
                    benchRuns = atoi(argv[++i]);
                    if (benchRuns < 1) benchRuns = 1;
                }
            } else if (strcmp(argv[i], "--export-json") == 0 && i + 1 < argc) {
                doSolve = 1; exportPath = argv[++i];
            } else {
                fprintf(stderr, "Unknown argument: %s (try --help)\n", argv[i]);
                return 1;
            }
        }

        if (!dsLoaded) {
            fprintf(stderr, "Error: specify a dataset (--load, --small, --medium, --large) or --test.\n");
            return 1;
        }
        if (doSolve || doBench) solve_current(0);
        if (doSolve && !doReport && !doBench) {
            printf("Dataset : %s\nMax flow: %lld veh/min (%.3f ms, %lld augmentations, violations=%d)\n",
                   DS.source, lastFlow, lastMs, lastCnt.augmentations, check_constraints(&G));
        }
        if (doReport) report_officer();
        if (doBench) run_benchmark(&G, benchRuns);
        if (exportPath) {
            if (export_json_report(exportPath) != 0) {
                fprintf(stderr, "Error: could not write JSON report to '%s'\n", exportPath);
                return 1;
            }
            printf("\nExported JSON report to '%s'\n", exportPath);
        }
        drop_results();
        ds_free(&DS);
        return 0;
    }

    char buf[32];
    for (;;) {
        screen_menu();
        read_line(" Your choice: ", buf, sizeof(buf));
        printf("\n");

        switch (buf[0]) {
            case '1': screen_load();      break;
            case '2': screen_generate();  break;
            case '3':
                ui_head("DATA CLEANING REPORT");
                printf("\n");
                if (dsLoaded) print_cleaning_report(&DS);
                else printf(" No dataset yet.\n");
                break;
            case '4': screen_run();       break;
            case '5':
                if (!flowDone) { ui_head("OFFICER REPORT"); printf("\n Run option 4 first.\n"); }
                else report_officer();
                break;
            case '6': screen_benchmark(); break;
            case '7': screen_brute();     break;
            case '8': screen_extreme();   break;
            case '9': run_all_tests();    break;
            case 'w': case 'W': screen_what_if(); break;
            case 'e': case 'E': screen_export();  break;
            case 'c': case 'C':
                useColor = !useColor;
                printf(" Colours %s.\n", useColor ? "on" : "off");
                break;
            case '0':
                drop_results();
                if (dsLoaded) ds_free(&DS);
                printf(" Goodbye.\n");
                return 0;
            default:
                printf(" Please type a valid option from the menu.\n");
        }
        pause_screen();
    }
}
