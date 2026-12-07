CC = gcc
CFLAGS = -Wall -Wextra -O2 -Icommon
LDLIBS = -lm
BIN = bin
HEADERS = $(wildcard common/*.h device/*.h controller/*.h)

all: $(BIN)/garden_sim $(BIN)/controller

$(BIN)/garden_sim: device/garden_sim.c device/device.c common/net.c $(HEADERS) | $(BIN)
	$(CC) $(CFLAGS) -Idevice -o $@ $(filter %.c,$^) $(LDLIBS)

$(BIN)/controller: controller/controller.c controller/garden_store.c common/net.c $(HEADERS) | $(BIN)
	$(CC) $(CFLAGS) -Icontroller -o $@ $(filter %.c,$^)

$(BIN):
	mkdir -p $(BIN)

# ===================== Unit test + do do phu (gcov) =====================
COV = build/cov
COVFLAGS = -Wall -Wextra -O0 -g --coverage -Icommon -Idevice -Icontroller -Itests/unit
UNIT_TESTS = test_net test_store test_device test_sim test_controller

vpath %.c common device controller tests/unit

$(COV)/%.o: %.c $(HEADERS) tests/unit/test.h | $(COV)
	$(CC) $(COVFLAGS) -c $< -o $@

$(COV)/test_net: $(COV)/test_net.o $(COV)/net.o
$(COV)/test_store: $(COV)/test_store.o $(COV)/garden_store.o
$(COV)/test_device: $(COV)/test_device.o $(COV)/device.o $(COV)/net.o
$(COV)/test_sim: $(COV)/test_sim.o $(COV)/device.o $(COV)/net.o
$(COV)/test_controller: $(COV)/test_controller.o $(COV)/garden_store.o $(COV)/net.o
# Ban garden_sim co do do phu, duoc test_controller chay lam thiet bi that
$(COV)/garden_sim: $(COV)/garden_sim.o $(COV)/device.o $(COV)/net.o

$(addprefix $(COV)/,$(UNIT_TESTS)) $(COV)/garden_sim:
	$(CC) --coverage -o $@ $^ -lm -lpthread

# test_sim.c va test_controller.c nhung truc tiep file nguon
$(COV)/test_sim.o: device/garden_sim.c
$(COV)/test_controller.o: controller/controller.c

$(COV):
	mkdir -p $(COV)

test: $(addprefix $(COV)/,$(UNIT_TESTS)) $(COV)/garden_sim
	./tests/run_unit_tests.sh $(COV) $(UNIT_TESTS)
	python3 tests/coverage_report.py $(COV) --min 90

# ===================== Kiem thu chiu tai =====================
$(BIN)/load_test: tests/load/load_test.c common/net.c $(HEADERS) | $(BIN)
	$(CC) $(CFLAGS) -o $@ $(filter %.c,$^) -lpthread -lm

load-test: $(BIN)/garden_sim $(BIN)/load_test
	./tests/load/run_load_test.sh

clean:
	rm -rf $(BIN) build

# Xoa du lieu chay thu (trang thai thiet bi, log, du lieu app)
reset-data:
	rm -rf state logs data

.PHONY: all test load-test clean reset-data
