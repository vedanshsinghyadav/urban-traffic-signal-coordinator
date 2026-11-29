CC      ?= gcc
CFLAGS  ?= -O2 -Wall -Wextra -Werror -std=c11
PYTHON  ?= python3
PORT    ?= 8000
TARGET   = traffic

.PHONY: all test verify test-all bench run web clean help

all: $(TARGET)

$(TARGET): src/traffic_coord.c
	$(CC) $(CFLAGS) src/traffic_coord.c -o $(TARGET)

test: $(TARGET)
	./$(TARGET) --test --no-color

verify:
	$(PYTHON) tests/verify_samples.py

test-all: test verify

bench: $(TARGET)
	./$(TARGET) --medium --benchmark 10 --no-color

run: $(TARGET)
	./$(TARGET)

web:
	@echo "Serving Urban Traffic Signal Coordinator at http://localhost:$(PORT)/web/"
	$(PYTHON) -m http.server $(PORT)

clean:
ifeq ($(OS),Windows_NT)
	-del /Q $(TARGET).exe tmp_* report.json 2>nul
else
	rm -f $(TARGET) $(TARGET).exe tmp_* report.json
endif

help:
	@echo "Urban Traffic Signal Coordinator - Make Targets"
	@echo "  make          Compile C11 engine (src/traffic_coord.c)"
	@echo "  make test     Run C unit, edge-case, and stress tests"
	@echo "  make verify   Run Python dataset & max-flow checks"
	@echo "  make test-all Run both C and Python verification suites"
	@echo "  make bench    Benchmark Edmonds-Karp, Dinic's, DFS, Greedy"
	@echo "  make run      Launch interactive C TUI"
	@echo "  make web      Serve interactive HTML/CSS/JS dashboard"
	@echo "  make clean    Remove compiled binaries and temp files"
