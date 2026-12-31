# Generated and maintained by Claude; not reviewed by Jakubisek.
# It builds and tests the project and is meant to be read only when the build breaks.
#
# ESK build
#
#   make            build everything: the libraries, the engines (build/<mode>/esk_base) and the tests
#   make test       build and run all tests
#   make DEBUG=1    the same with sanitizers, debug info and assertions, in build/debug
#   make release    the engines alone, as they are handed out: link-time optimized and
#                   stripped, in build/package; then packed with the README and the licence
#                   into build/esk-<version>/ and build/esk-<version>.tar.gz (the version
#                   from git describe; worlds are kept next to the engines, so the folder
#                   is the game), and the oldest glibc they run with is printed
#   make release-local  the same engines for this machine alone (-march=native), in
#                   build/native, not packed: they may not run on another processor
#   make docs       the code's documentation (doxygen), in build/doxygen/html
#   make test CHUNK_BITS=2
#                   the tests with tiny chunks (2^2 x 2^2 cells), so nearly every
#                   cell is next to a chunk boundary
#   make crosscheck compare the automata with the reference evaluator on every
#                   world in tests/worlds (tools/crosscheck.sh)
#   make fuzz [FUZZ_COUNT=200] [FUZZ_SEED=1]
#                   the crosscheck on generated worlds (tools/gen_worlds.py)
#   make bench      time whole ticks and their phases (always a release build)
#   make clean      remove build/
#   make compile_commands.json (for clangd)
#
# Layout: every library directory (src/automata, later src/engines/common and
# src/render) becomes a static archive, every test file tests/<lib>/test_*.c an
# executable linked against its library. Everything built goes under build/.
# A library's public headers sit at the top of its directory; src/automata/internal
# holds the automata's private files (src/automata/internal/cache those of the cache
# of periodic regions), and check-includes keeps them private.

# C23 with _BitInt (used by arrows.h): GCC 14 or newer, clang 19 or newer
STD     := c23
CFLAGS  := -std=$(STD) -Wall -Wextra -Wpedantic -Isrc -MMD -MP


ifeq ($(DEBUG)$(RELEASE),11)
$(error DEBUG=1 and RELEASE=1 are two different builds: pick one)
endif

ifeq ($(DEBUG),1)
BUILD   := build/debug
CFLAGS  += -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all
LDFLAGS += -fsanitize=address,undefined
else ifeq ($(RELEASE),1)
# what `make release` builds: link-time optimization across the libraries, symbols stripped;
# archives of LTO objects need the compiler's own ar (gcc-ar, or gcc-ar-14 for gcc-14);
# NATIVE=1 (make release-local) also tunes it for this machine's processor
ifeq ($(NATIVE),1)
BUILD   := build/native
CFLAGS  += -march=native
else
BUILD   := build/package
endif
CFLAGS  += -O2 -DNDEBUG -flto=auto
LDFLAGS += -flto=auto -s
ifneq ($(findstring gcc,$(CC)),)
AR      := $(subst gcc,gcc-ar,$(CC))
endif
else
BUILD   := build/release
CFLAGS  += -O2 -DNDEBUG
endif

# a different chunk size is a different build, kept apart from the default one
ifdef CHUNK_BITS
BUILD   := $(BUILD)-chunk$(CHUNK_BITS)
CFLAGS  += -DCHUNK_BITS=$(CHUNK_BITS)
endif

# ---- the automata library ----------------------------------------------------

AUTOMATA_SRC := $(wildcard src/automata/*.c src/automata/internal/*.c src/automata/internal/*/*.c)
AUTOMATA_OBJ := $(AUTOMATA_SRC:src/%.c=$(BUILD)/%.o)
AUTOMATA_LIB := $(BUILD)/libautomata.a

# the archive is made anew each time: updating it in place would keep the objects of
# deleted or moved source files (an old definition of a function can then win at link
# time), and would merge objects with the same file name from different directories
$(AUTOMATA_LIB): $(AUTOMATA_OBJ)
	@mkdir -p $(@D)
	@rm -f $@
	$(AR) qcs $@ $^

# ---- the engines' common library ---------------------------------------------

COMMON_SRC := $(wildcard src/engines/common/*.c)
COMMON_OBJ := $(COMMON_SRC:src/%.c=$(BUILD)/%.o) $(BUILD)/generated/docs.o $(BUILD)/generated/version.o

# the version the package is named for and the game reports (--version): the last tag and the
# commits since, or the commit
VERSION ?= $(shell git describe --tags --always --dirty 2>/dev/null || echo unknown)

# written on every build, but replaced only when the version changed, so nothing is rebuilt
# otherwise (FORCE: a target that never exists, so this rule always runs)
$(BUILD)/generated/version.c: FORCE
	@mkdir -p $(@D)
	@printf '#include "engines/common/version.h"\nconst char ESK_VERSION[] = "%s";\n' '$(VERSION)' > $@.new
	@cmp -s $@.new $@ && rm $@.new || mv $@.new $@

$(BUILD)/generated/version.o: $(BUILD)/generated/version.c
	$(CC) $(CFLAGS) -c -o $@ $<

FORCE:
COMMON_LIB := $(BUILD)/libesk_common.a

# the help documents, built in as C arrays of their lines (see src/engines/common/docs.h)
DOCS := $(wildcard docs/*.md)

# (the directory too, as docs/. so it is not the phony target docs: a document renamed or
# added changes the directory, though no document is newer)
$(BUILD)/generated/docs.c: $(DOCS) docs/. tools/embed_docs.awk
	@mkdir -p $(@D)
	awk -f tools/embed_docs.awk $(DOCS) > $@

$(BUILD)/generated/docs.o: $(BUILD)/generated/docs.c
	$(CC) $(CFLAGS) -c -o $@ $<

$(COMMON_LIB): $(COMMON_OBJ)
	@mkdir -p $(@D)
	@rm -f $@
	$(AR) qcs $@ $^

# ---- the render library (the only part that uses curses) -----------------------

RENDER_SRC := $(wildcard src/render/*.c)
RENDER_OBJ := $(RENDER_SRC:src/%.c=$(BUILD)/%.o)
RENDER_LIB := $(BUILD)/libesk_render.a
# The wide ncurses: every distribution has it (Arch has no other); the game uses only its plain
# calls. A package (make release) carries it inside, so it runs wherever its glibc does: Debian
# and Ubuntu split ncurses into libncursesw.so.6 and libtinfo.so.6, with versioned symbols, and
# Arch has neither of those names. Only the terminfo database is then needed from the system.
ifeq ($(RELEASE)$(NATIVE),1)
STATIC_CURSES := $(shell $(CC) -print-file-name=libncursesw.a)
STATIC_TINFO  := $(shell $(CC) -print-file-name=libtinfo.a)
CURSES     := -Wl,-Bstatic -lncursesw $(if $(filter /%,$(STATIC_TINFO)),-ltinfo) -Wl,-Bdynamic
else
CURSES     := -lncursesw
endif

$(RENDER_LIB): $(RENDER_OBJ)
	@mkdir -p $(@D)
	@rm -f $@
	$(AR) qcs $@ $^

# ---- the engines: src/engines/<name> (other than common) is the executable <name> ---

ENGINES     := $(sort $(patsubst src/engines/%/,%,$(dir $(wildcard src/engines/esk_*/*.c))))
ENGINE_BINS := $(ENGINES:%=$(BUILD)/%)
ENGINE_OBJ  := $(patsubst src/%.c,$(BUILD)/%.o,$(wildcard src/engines/esk_*/*.c))

engine_obj   = $(patsubst src/%.c,$(BUILD)/%.o,$(wildcard src/engines/$(1)/*.c))

# (relinked when this file changes too: how they link, ncurses above all, is set here)
.SECONDEXPANSION:
$(ENGINE_BINS): $(BUILD)/%: $$(call engine_obj,$$*) $(COMMON_LIB) $(RENDER_LIB) $(AUTOMATA_LIB) Makefile
	$(CC) $(CFLAGS) -o $@ $(filter %.o,$^) $(COMMON_LIB) $(RENDER_LIB) $(AUTOMATA_LIB) $(CURSES) $(LDFLAGS)

# ---- tests -------------------------------------------------------------------

AUTOMATA_TESTS := $(patsubst tests/%.c,$(BUILD)/tests/%,$(wildcard tests/automata/test_*.c))
# not a test: the runner tools/crosscheck.sh drives
RUN_WORLD      := $(BUILD)/tests/automata/run_world
BENCH          := $(BUILD)/tests/automata/bench

$(BUILD)/tests/automata/%: tests/automata/%.c $(AUTOMATA_LIB)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -o $@ $< $(AUTOMATA_LIB) $(LDFLAGS)

COMMON_TESTS := $(patsubst tests/%.c,$(BUILD)/tests/%,$(wildcard tests/common/test_*.c))

$(BUILD)/tests/common/%: tests/common/%.c $(COMMON_LIB) $(AUTOMATA_LIB)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -o $@ $< $(COMMON_LIB) $(AUTOMATA_LIB) $(LDFLAGS)

# the render's tests use none of curses (only what lays out text), so they link without it
RENDER_TESTS := $(patsubst tests/%.c,$(BUILD)/tests/%,$(wildcard tests/render/test_*.c))

$(BUILD)/tests/render/%: tests/render/%.c $(RENDER_LIB) $(COMMON_LIB) $(AUTOMATA_LIB)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -o $@ $< $(RENDER_LIB) $(COMMON_LIB) $(AUTOMATA_LIB) $(LDFLAGS)

# ---- common rules ------------------------------------------------------------

$(BUILD)/%.o: src/%.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c -o $@ $<

.PHONY: FORCE all engines release release-local docs test crosscheck fuzz bench clean check-includes compile_commands.json
.DEFAULT_GOAL := all

all: check-includes $(AUTOMATA_LIB) $(COMMON_LIB) $(RENDER_LIB) $(ENGINE_BINS) $(AUTOMATA_TESTS) $(COMMON_TESTS) $(RENDER_TESTS) $(RUN_WORLD) $(BENCH)

engines: check-includes $(ENGINE_BINS)

PACKAGE := build/esk-$(VERSION)

release:
ifeq ($(DEBUG),1)
	@echo "release: a release is never a DEBUG=1 build"; exit 1
endif
	@[ -f "$$($(CC) -print-file-name=libncursesw.a)" ] || { echo "release: a package carries ncurses inside, \
		and $(CC) finds no libncursesw.a (libncurses-dev on Debian and Ubuntu; Arch ships none)"; exit 1; }
	@$(MAKE) --no-print-directory RELEASE=1 engines
	@rm -rf $(PACKAGE) $(PACKAGE).tar.gz
	@mkdir -p $(PACKAGE)
	@cp $(ENGINES:%=build/package/%) README.md LICENSE $(PACKAGE)/
	@tar -C build -czf $(PACKAGE).tar.gz esk-$(VERSION)
	@echo "packed $(PACKAGE)/ and $(PACKAGE).tar.gz: $(ENGINES), README.md and LICENSE"
	@# the newest glibc symbol version the engines use: the oldest glibc they run with
	@command -v objdump >/dev/null && echo "needs glibc $$(objdump -T $(ENGINES:%=build/package/%) \
		| grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -1 | cut -d_ -f2) or newer" || true

release-local:
ifeq ($(DEBUG),1)
	@echo "release-local: a release is never a DEBUG=1 build"; exit 1
endif
	@$(MAKE) --no-print-directory RELEASE=1 NATIVE=1 engines
	@echo "built $(ENGINES:%=build/native/%) for this machine"

# the code's documentation: doxygen reads the comments of the headers and sources
docs:
	@command -v doxygen >/dev/null || { echo "docs: doxygen is not installed"; exit 1; }
	@mkdir -p build/doxygen
	doxygen Doxyfile
	@echo "open build/doxygen/html/index.html"

test: check-includes $(AUTOMATA_TESTS) $(COMMON_TESTS) $(RENDER_TESTS)
	@for t in $(AUTOMATA_TESTS) $(COMMON_TESTS) $(RENDER_TESTS); do $$t || exit 1; done

crosscheck: $(RUN_WORLD)
	@sh tools/crosscheck.sh $(RUN_WORLD)

# the crosscheck on generated worlds (tools/gen_worlds.py); worlds that differ are
# copied to $(BUILD)/fuzz/failed, and can be made again from their names
FUZZ_COUNT ?= 200
FUZZ_SEED  ?= 1
fuzz: $(RUN_WORLD)
	@rm -rf $(BUILD)/fuzz
	@python3 tools/gen_worlds.py $(BUILD)/fuzz/worlds --count $(FUZZ_COUNT) --seed $(FUZZ_SEED)
	@FAILED=$(BUILD)/fuzz/failed sh tools/crosscheck.sh $(RUN_WORLD) $(BUILD)/fuzz/worlds

# timings only mean something with optimizations on and checks off
bench: $(BENCH)
ifeq ($(DEBUG),1)
	@echo "bench: DEBUG=1 builds measure the sanitizers, not the automata"; exit 1
endif
	@$(BENCH)

# src/automata/internal is private to the automata: anything else under src/ that
# includes it fails the build (the tests may, they test the internals on purpose)
check-includes:
	@if grep -rn --include='*.[ch]' --exclude-dir=automata '"automata/internal/' src; then \
	    echo "error: only src/automata may include automata/internal/ (see the lines above)"; \
	    exit 1; \
	fi

clean:
	rm -rf build

# one entry per source file, with the flags of the release build
# clangd also uses them for the headers next to those files (so headers are read as C23)
ALL_SRC := $(wildcard src/*/*.c src/*/*/*.c src/*/*/*/*.c tests/*/*.c)

compile_commands.json:
	@{ echo '['; sep=''; \
	   for f in $(ALL_SRC); do \
	     printf '%b  {"directory": "%s", "file": "%s", "command": "%s %s -O2 -c %s"}' \
	       "$$sep" "$(CURDIR)" "$$f" "$(CC)" "-std=$(STD) -Wall -Wextra -Wpedantic -Isrc" "$$f"; \
	     sep=',\n'; \
	   done; printf '\n]\n'; } > $@
	@echo "wrote $@ ($(words $(ALL_SRC)) files)"

-include $(BUILD)/generated/docs.d $(RENDER_TESTS:=.d) $(AUTOMATA_OBJ:.o=.d) $(COMMON_OBJ:.o=.d) $(RENDER_OBJ:.o=.d) $(ENGINE_OBJ:.o=.d) $(AUTOMATA_TESTS:=.d) $(COMMON_TESTS:=.d) $(RUN_WORLD).d $(BENCH).d
