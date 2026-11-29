CC      ?= gcc
CFLAGS  ?= -O2 -Wall -Wextra -Werror -std=c11
TARGET   = traffic

.PHONY: all test bench run clean

all: $(TARGET)

$(TARGET): src/traffic_coord.c
	$(CC) $(CFLAGS) src/traffic_coord.c -o $(TARGET)

test: $(TARGET)
	./$(TARGET) --test --no-color

bench: $(TARGET)
	./$(TARGET) --medium --benchmark 10 --no-color

run: $(TARGET)
	./$(TARGET)

clean:
	rm -f $(TARGET) $(TARGET).exe tmp_* report.json
