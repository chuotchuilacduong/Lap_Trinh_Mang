CC = gcc
CFLAGS = -Wall -Wextra -O2 -Icommon
LDLIBS = -lm
PYTHON ?= python3
BIN = bin
HEADERS = $(wildcard common/*.h device/*.h controller/*.h)

all: $(BIN)/garden_sim $(BIN)/controller

$(BIN)/garden_sim: device/garden_sim.c device/device.c device/device_settings.c device/sim_session.c common/net.c common/atomic_file.c $(HEADERS) | $(BIN)
	$(CC) $(CFLAGS) -Idevice -o $@ $(filter %.c,$^) $(LDLIBS)

$(BIN)/controller: controller/controller.c controller/device_menu.c controller/garden_menu.c controller/garden_store.c controller/device_client.c common/net.c common/atomic_file.c $(HEADERS) | $(BIN)
	$(CC) $(CFLAGS) -Icontroller -o $@ $(filter %.c,$^)

# Giao dien do hoa: can GTK 3 (sudo apt install libgtk-3-dev pkg-config). Khong nam trong `all`
# de garden_sim va controller van build duoc tren may khong co GTK.
PKG_CONFIG ?= pkg-config
GUI_SRC = gui/gui_main.c gui/gui_task.c gui/gui_detail.c gui/gui_dialogs.c \
	controller/device_client.c controller/garden_store.c common/net.c common/atomic_file.c

gui: $(BIN)/controller_gui

$(BIN)/controller_gui: $(GUI_SRC) gui/gui.h $(HEADERS) | $(BIN)
	@$(PKG_CONFIG) --exists gtk+-3.0 || \
		{ echo "Thieu GTK 3. Cai dat: sudo apt install libgtk-3-dev pkg-config"; exit 1; }
	$(CC) $(CFLAGS) -Icontroller -Igui $$($(PKG_CONFIG) --cflags gtk+-3.0) -o $@ $(GUI_SRC) \
		$$($(PKG_CONFIG) --libs gtk+-3.0) $(LDLIBS)

# Kiem thu tich hop bang Python: chay binary that qua stdin/stdout
test-integration: all
	$(PYTHON) tests/test_clear_schedule.py
	$(PYTHON) tests/test_garden_resources.py
	$(PYTHON) tests/test_garden_power.py
	$(PYTHON) tests/test_resume_session.py

$(BIN):
	mkdir -p $(BIN)

# ===================== Unit test + do do phu (gcov) =====================
COV = build/cov
COVFLAGS = -Wall -Wextra -O0 -g --coverage -Icommon -Idevice -Icontroller -Itests/unit
UNIT_TESTS = test_net test_store test_garden_store test_device test_sim test_controller

vpath %.c common device controller tests/unit tests

$(COV)/%.o: %.c $(HEADERS) tests/unit/test.h | $(COV)
	$(CC) $(COVFLAGS) -c $< -o $@

$(COV)/test_net: $(COV)/test_net.o $(COV)/net.o
$(COV)/test_store: $(COV)/test_store.o $(COV)/garden_store.o $(COV)/atomic_file.o
$(COV)/test_garden_store: $(COV)/test_garden_store.o $(COV)/garden_store.o $(COV)/atomic_file.o
$(COV)/test_device: $(COV)/test_device.o $(COV)/device.o $(COV)/device_settings.o $(COV)/net.o $(COV)/atomic_file.o
$(COV)/test_sim: $(COV)/test_sim.o $(COV)/device.o $(COV)/device_settings.o $(COV)/sim_session.o $(COV)/net.o $(COV)/atomic_file.o
$(COV)/test_controller: $(COV)/test_controller.o $(COV)/device_menu.o $(COV)/garden_menu.o $(COV)/device_client.o $(COV)/garden_store.o $(COV)/net.o $(COV)/atomic_file.o
# Ban garden_sim co do do phu, duoc test_controller chay lam thiet bi that
$(COV)/garden_sim: $(COV)/garden_sim.o $(COV)/device.o $(COV)/device_settings.o $(COV)/sim_session.o $(COV)/net.o $(COV)/atomic_file.o

$(addprefix $(COV)/,$(UNIT_TESTS)) $(COV)/garden_sim:
	$(CC) --coverage -o $@ $^ -lm -lpthread

# test_sim.c va test_controller.c nhung truc tiep file nguon
$(COV)/test_sim.o: device/garden_sim.c
$(COV)/test_controller.o: controller/controller.c

$(COV):
	mkdir -p $(COV)

test: $(addprefix $(COV)/,$(UNIT_TESTS)) $(COV)/garden_sim
	bash tests/run_unit_tests.sh $(COV) $(UNIT_TESTS)
	$(PYTHON) tests/coverage_report.py $(COV) --min 90

# Bao cao HTML (dong, ham, nhanh) tu so lieu cua `make test`. Can: sudo apt install lcov
# Pham vi: server, controller dong lenh va phan dung chung; gui/ chua co unit test nen khong tinh.
LCOV ?= lcov
GENHTML ?= genhtml
COV_HTML = build/coverage-html

check-lcov:
	@command -v $(LCOV) >/dev/null || { echo "Thieu LCOV. Cai dat: sudo apt install lcov"; exit 1; }

coverage-html: check-lcov test
	$(LCOV) --quiet --capture --directory $(COV) --base-directory . --rc branch_coverage=1 \
		--include '$(CURDIR)/common/*' --include '$(CURDIR)/device/*' --include '$(CURDIR)/controller/*' \
		--output-file $(COV)/coverage.info
	rm -rf $(COV_HTML)
	$(GENHTML) --quiet --rc branch_coverage=1 --prefix $(CURDIR) --title "Vuon cay tu dong - Unit tests" \
		--output-directory $(COV_HTML) $(COV)/coverage.info
	$(LCOV) --summary $(COV)/coverage.info --rc branch_coverage=1
	@echo "==> Mo $(COV_HTML)/index.html"

# ===================== Kiem thu chiu tai =====================
$(BIN)/load_test: tests/load/load_test.c common/net.c $(HEADERS) | $(BIN)
	$(CC) $(CFLAGS) -o $@ $(filter %.c,$^) -lpthread -lm

load-test: $(BIN)/garden_sim $(BIN)/load_test
	bash tests/load/run_load_test.sh

clean:
	rm -rf $(BIN) build

# Xoa du lieu chay thu (trang thai thiet bi, log, du lieu app)
reset-data:
	rm -rf state logs data

.PHONY: all gui test test-integration check-lcov coverage-html load-test clean reset-data

.PHONY: test-gui
test-gui: $(BIN)/garden_sim $(BIN)/test_gui
	$(PYTHON) tests/test_gui.py

$(BIN)/test_gui: tests/test_gui.c $(GUI_SRC) gui/gui.h $(HEADERS) | $(BIN)
	$(CC) $(CFLAGS) -Icontroller -Igui $$($(PKG_CONFIG) --cflags gtk+-3.0) -o $@ \
		tests/test_gui.c $(filter-out gui/gui_main.c gui/gui_detail.c,$(GUI_SRC)) \
		$$($(PKG_CONFIG) --libs gtk+-3.0) $(LDLIBS)
