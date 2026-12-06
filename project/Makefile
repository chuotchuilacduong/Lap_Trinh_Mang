CC = gcc
CFLAGS = -Wall -Wextra -O2 -Icommon
LDLIBS = -lm
PYTHON ?= python3
BIN = bin

all: $(BIN)/garden_sim $(BIN)/controller

$(BIN)/garden_sim: device/garden_sim.c device/device.c common/net.c | $(BIN)
	$(CC) $(CFLAGS) -Idevice -o $@ $^ $(LDLIBS)

$(BIN)/controller: controller/controller.c controller/garden_store.c common/net.c | $(BIN)
	$(CC) $(CFLAGS) -Icontroller -o $@ $^

$(BIN)/test_garden_store: tests/test_garden_store.c controller/garden_store.c controller/garden_store.h | $(BIN)
	$(CC) $(CFLAGS) -Icontroller -o $@ tests/test_garden_store.c controller/garden_store.c

test: $(BIN)/test_garden_store
	./$(BIN)/test_garden_store

test-integration: all
	$(PYTHON) tests/test_clear_schedule.py
	$(PYTHON) tests/test_garden_resources.py
	$(PYTHON) tests/test_garden_power.py

$(BIN):
	mkdir -p $(BIN)

clean:
	rm -rf $(BIN)

# Xoa du lieu chay thu (trang thai thiet bi, log, du lieu app)
reset-data:
	rm -rf state logs data

.PHONY: all clean reset-data test test-integration
