CC     = gcc
CFLAGS = -std=gnu11 -Wall -Wextra -Wshadow -O2 -g -pthread -Icommon -Isim
LDLIBS = -lm
COMMON = common/msg.c
HDR    = $(wildcard common/*.h sim/*.h nodes/*.h tests/*.h lab/*.h)

BINS  = bin/injector bin/rt_demo bin/race_demo bin/inversion_demo
TESTS = bin/test_msg bin/test_model bin/test_rt bin/test_sync

all: $(BINS)

bin/injector: sim/injector.c sim/scenario.c $(COMMON)
bin/test_msg: tests/test_msg.c common/msg.c
bin/test_model: tests/test_model.c common/model.c
bin/test_rt: tests/test_rt.c common/rt.c common/queue.c common/msg.c
bin/test_sync: tests/test_sync.c common/gates.c common/pool.c common/rt.c
bin/race_demo: lab/race_demo.c common/gates.c common/pool.c common/rt.c
bin/inversion_demo: lab/inversion_demo.c common/rt.c
bin/rt_demo: lab/rt_demo.c common/rt.c common/queue.c common/model.c common/msg.c

$(BINS) $(TESTS): $(HDR) | bin
	$(CC) $(CFLAGS) $(filter %.c,$^) -o $@ $(LDLIBS)
bin:
	@mkdir -p bin out

PY = .venv/bin/python

venv:
	python3 -m venv .venv && .venv/bin/pip install -q -r requirements.txt

# Regenere les donnees, entraine le modele et exporte ses poids en C
train:
	$(PY) ai/generate.py && $(PY) ai/train.py

test: $(TESTS)
	@set -e; for t in $(TESTS); do ./$$t; done

clean:
	rm -rf bin out
.PHONY: all venv train test clean
