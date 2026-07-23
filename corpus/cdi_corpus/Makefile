# CDI "Beacon" corpus - build with GCC.
#
# `make`        compiles every unit to an object (no link: HAL is intentionally undefined).
# `make pre`    emits a preprocessed .i for every unit (what the CanDoIt engine consumes).
# `make clean`  removes the build outputs.
#
# Works with Unix `make` and with `mingw32-make` run from a POSIX shell (git-bash).
# The recipes use POSIX `mkdir -p`; run `make`/`mingw32-make` from a POSIX shell
# (git-bash), or use the shell-free `compile_check.sh`, which is the primary CI gate.

CC      := gcc
CFLAGS  := -std=c11 -Wall -Wextra -Iinclude -c
PPFLAGS := -std=c11 -Iinclude -E

SRC := $(wildcard src/*.c)
OBJ := $(patsubst src/%.c,build/%.o,$(SRC))
PRE := $(patsubst src/%.c,build/%.i,$(SRC))

all: $(OBJ)

build/%.o: src/%.c
	@mkdir -p build
	$(CC) $(CFLAGS) $< -o $@

pre: $(PRE)

build/%.i: src/%.c
	@mkdir -p build
	$(CC) $(PPFLAGS) $< -o $@

clean:
	rm -rf build

.PHONY: all pre clean
