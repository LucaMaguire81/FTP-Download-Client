CC      ?= cc
CFLAGS  ?= -Wall -Wextra -O2 -std=gnu11

BIN := download

all: $(BIN)

$(BIN): src/download.c
	$(CC) $(CFLAGS) -o $@ $<

test:
	./tests/run_tests.sh

clean:
	rm -f $(BIN)

.PHONY: all test clean
