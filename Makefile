CC      ?= cc
CFLAGS  := -std=c11 -Wall -Wextra -Werror -Wpedantic -O2 -I Core/Inc
BUILD   := build

CORE_SRC := Core/Src/fire_alarm.c
SIM_SRC  := Sim/sim_main.c
TEST_SRC := Tests/test_fire_alarm.c

SIM_BIN  := $(BUILD)/sim_fire_alarm
TEST_BIN := $(BUILD)/test_fire_alarm

.PHONY: all test sim clean

all: test sim

$(BUILD):
	@mkdir -p $(BUILD)

$(TEST_BIN): $(CORE_SRC) $(TEST_SRC) Core/Inc/fire_alarm.h Core/Inc/board_config.h | $(BUILD)
	$(CC) $(CFLAGS) $(CORE_SRC) $(TEST_SRC) -o $@

$(SIM_BIN): $(CORE_SRC) $(SIM_SRC) Core/Inc/fire_alarm.h Core/Inc/board_config.h | $(BUILD)
	$(CC) $(CFLAGS) $(CORE_SRC) $(SIM_SRC) -o $@

test: $(TEST_BIN)
	./$(TEST_BIN)

sim: $(SIM_BIN)
	./$(SIM_BIN)

clean:
	rm -rf $(BUILD)
