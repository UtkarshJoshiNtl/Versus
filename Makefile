# Versus - scene comparison harness
#
# Linux / macOS / MSYS2:  make          (bench-only binary; GUI is Win32-only)
# Run:                    ./versus --bench
#                         ./versus --list-scenes
# Debug (ASan/UBSan):     make debug

CC      ?= cc
CSTD    ?= -std=c11
WARN    ?= -Wall -Wextra
OPT     ?= -O2
CFLAGS  ?= $(CSTD) $(OPT) $(WARN)
LDFLAGS ?=
LDLIBS  ?= -lm

CFLAGS += -Iinclude

SRC := src/simulation.c src/registry.c src/main.c \
       src/scenes/orbital_physics/catalog.c \
       src/scenes/orbital_physics/scene.c \
       src/scenes/orbital_physics/data_structures/kd_tree.c \
       src/scenes/orbital_physics/data_structures/spatial_hash.c \
       src/scenes/orbital_physics/data_structures/brute_force.c \
       src/scenes/cellular_biology/scene.c \
       src/scenes/cellular_biology/data_structures/frontier_dirty.c \
       src/scenes/cellular_biology/data_structures/tile_skipper.c \
       src/scenes/cellular_biology/data_structures/brute_grid.c \
       src/scenes/reaction_chemistry/scene.c \
       src/scenes/reaction_chemistry/data_structures/cell_list.c \
       src/scenes/reaction_chemistry/data_structures/sweep_prune.c \
       src/scenes/reaction_chemistry/data_structures/brute_force.c \
       src/gui/win32_ui.c

OBJ := $(patsubst src/%.c,obj/%.o,$(SRC))
BIN := versus

.PHONY: all debug run clean
all: $(BIN)

$(BIN): $(OBJ)
	$(CC) $(OBJ) -o $@ $(LDFLAGS) $(LDLIBS)

obj/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

obj:
	mkdir -p obj

# Sanitizer build (valgrind is often unavailable; ASan/UBSan catch the same bugs)
debug: CFLAGS := $(CSTD) -O1 -g $(WARN) -fsanitize=address,undefined -fno-omit-frame-pointer -Iinclude
debug: LDFLAGS += -fsanitize=address,undefined
debug: clean $(BIN)

run: $(BIN)
	./$(BIN) --bench

# Windows binary via MinGW (x86_64). Produces versus.exe.
MINGW      ?= x86_64-w64-mingw32-gcc
WIN_CFLAGS := $(CSTD) $(OPT) $(WARN) -Iinclude -D_WIN32 -D_WIN32_WINNT=0x0600
WIN_LDLIBS := -luser32 -lgdi32 -lcomctl32 -lm

.PHONY: win
win: clean
	$(MINGW) $(WIN_CFLAGS) $(SRC) -o versus.exe $(WIN_LDLIBS)

clean:
	rm -rf obj $(BIN) versus.exe
