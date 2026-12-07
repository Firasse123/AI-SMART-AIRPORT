CC     = gcc
CFLAGS = -std=gnu11 -Wall -Wextra -Wshadow -O2 -g -pthread -Icommon -Isim
LDLIBS = -lm
COMMON = common/msg.c
HDR    = $(wildcard common/*.h sim/*.h nodes/*.h tests/*.h lab/*.h)

BINS  = bin/injector
TESTS = bin/test_msg

all: $(BINS)

bin/injector: sim/injector.c sim/scenario.c $(COMMON)
bin/test_msg: tests/test_msg.c common/msg.c

$(BINS) $(TESTS): $(HDR) | bin
	$(CC) $(CFLAGS) $(filter %.c,$^) -o $@ $(LDLIBS)
bin:
	@mkdir -p bin out

test: $(TESTS)
	@set -e; for t in $(TESTS); do ./$$t; done

clean:
	rm -rf bin out
.PHONY: all test clean
