CC      := gcc
NASM    := nasm
CFLAGS  := -O3 -mavx2 -mfma -Wall -Wextra -Wpedantic -std=gnu11 -D_POSIX_C_SOURCE=200809L -Iinclude
GTK_CFLAGS := $(shell pkg-config --cflags gtk+-3.0)
GTK_LIBS   := $(shell pkg-config --libs gtk+-3.0)
LDFLAGS := -lm -lpthread $(GTK_LIBS)
NASMFLAGS := -f elf64 -g -F dwarf

BUILD_DIR := build
BIN       := $(BUILD_DIR)/cachelens

C_SRCS := \
	src/main.c \
	src/image_io.c \
	src/ref_c.c \
	src/bench.c \
	src/log.c \
	src/gui.c

ASM_SRCS := \
	asm/rdtsc.asm \
	asm/gray_naive.asm \
	asm/gray_simd.asm \
	asm/sobel_naive.asm \
	asm/sobel_tiled.asm \
	asm/blur_naive.asm \
	asm/blur_tiled.asm

C_OBJS   := $(patsubst src/%.c,$(BUILD_DIR)/c_%.o,$(C_SRCS))
ASM_OBJS := $(patsubst asm/%.asm,$(BUILD_DIR)/asm_%.o,$(ASM_SRCS))

.PHONY: all clean check-nasm verify bench disasm cachegrind graphs

all: check-nasm $(BIN)

check-nasm:
	@command -v $(NASM) >/dev/null 2>&1 || { \
		echo "ERROR: 'nasm' is not installed. Run: sudo apt install -y nasm valgrind"; \
		exit 1; \
	}

$(BUILD_DIR):
	@mkdir -p $(BUILD_DIR)

$(BUILD_DIR)/c_gui.o: src/gui.c include/cachelens.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(GTK_CFLAGS) -c $< -o $@

$(BUILD_DIR)/c_%.o: src/%.c include/cachelens.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/asm_%.o: asm/%.asm | $(BUILD_DIR)
	$(NASM) $(NASMFLAGS) $< -o $@

$(BIN): $(C_OBJS) $(ASM_OBJS)
	$(CC) $(C_OBJS) $(ASM_OBJS) -o $@ $(LDFLAGS)
	@echo "Built $(BIN) successfully."

# Compile-only check for C modules (useful even before nasm is installed)
c-check: $(C_OBJS)
	@echo "All C modules compiled cleanly with GCC -O3 -Wall -Wextra -Wpedantic."

verify: all
	taskset -c 2 ./$(BIN) --verify

bench: all
	./scripts/run_benchmarks.sh

disasm: all
	./scripts/inspect_disasm.sh

cachegrind: all
	./scripts/verify_cachegrind.sh

graphs:
	python3 ./scripts/plot_results.py results/benchmark_results.csv

clean:
	rm -rf $(BUILD_DIR)
