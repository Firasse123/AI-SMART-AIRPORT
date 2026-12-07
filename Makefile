CC     = gcc
CFLAGS = -std=gnu11 -Wall -Wextra -Wshadow -O2 -g -pthread -Icommon -Isim
LDLIBS = -lm
HDR    = $(wildcard common/*.h sim/*.h nodes/*.h tests/*.h lab/*.h)

NODES = bin/node_a bin/node_b bin/node_c bin/node_d
BINS  = bin/injector bin/rt_demo bin/race_demo bin/inversion_demo bin/rt_sched bin/net_bench $(NODES)
TESTS = bin/test_msg bin/test_model bin/test_rt bin/test_sync bin/test_net

all: $(BINS)

NET = common/net.c common/queue.c common/rt.c common/msg.c
NODE = nodes/node.c common/flights.c $(NET)
bin/injector: sim/injector.c sim/scenario.c $(NET)
bin/node_a: nodes/node_a.c common/gates.c $(NODE)
bin/node_b: nodes/node_b.c common/model.c $(NODE)
bin/node_c: nodes/node_c.c common/model.c $(NODE)
bin/node_d: nodes/node_d.c common/pool.c $(NODE)
bin/test_msg: tests/test_msg.c common/msg.c
bin/test_model: tests/test_model.c common/model.c
bin/test_rt: tests/test_rt.c common/rt.c common/queue.c common/msg.c
bin/test_sync: tests/test_sync.c common/gates.c common/pool.c common/rt.c
bin/test_net: tests/test_net.c $(NET)
bin/net_bench: lab/net_bench.c $(NET)
bin/race_demo: lab/race_demo.c common/gates.c common/pool.c common/rt.c
bin/inversion_demo: lab/inversion_demo.c common/rt.c
bin/rt_sched: lab/rt_sched.c common/rt.c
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

test: $(TESTS) $(BINS)
	@set -e; for t in $(TESTS); do ./$$t; done
	@python3 lab/sched.py --test
	@python3 tests/test_system.py

clean:
	rm -rf bin out
.PHONY: all venv train test clean

# Etude d'ordonnancement : mesures reelles (root, environ 4 min) puis analyse et figures
sched: bin/rt_sched
	rm -f results/m5/charge_reelle.csv
	for f in 1.0 1.4 1.8 1.9 2.0 2.2 2.4; do for p in RM DM EDF; do ./bin/rt_sched $$p $$f 10 results/m5/charge_reelle.csv; done; done
	$(PY) lab/sched.py
.PHONY: sched

# Demonstration et essais de charge (root : SCHED_FIFO)
demo: all
	python3 dashboard.py
load: all
	$(PY) lab/load_test.py
.PHONY: demo load
