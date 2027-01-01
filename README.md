# ESK

A sokoban-inspired automation game played in a terminal.

![ESK](esk.gif)

## About the game

The game is about building machines from coloured blocks. Visually it is as simple as it gets, but the complexity lies in how the blocks interact. The player changes the world by pushing or pulling blocks that are next to them. Those blocks then interact with each other in many ways, some of which can take over the player's actions. Some blocks can move other blocks, or change one block into another.

Progress is measured with score, but the true goal of the game is whatever the player wants it to be. As an initial challenge, there is the goal to gather 1 million score by any means. Whether it is done automatically by a complex machine or one block at a time is up to the player.

The interactions are described in two versions:
- [`docs/basics.md`](docs/basics.md): the basics, a short guide to the rules,
- [`docs/rules.md`](docs/rules.md): the rules in every detail, with examples.

The same texts are in the game's help, with one more part:
- [`docs/controls.md`](docs/controls.md): how to play: the keys, the menu, worlds, modes and score, rewinding, proofs.

At any point the player can export a proof of their world from the menu: where the world started and everything that happened after that. Replaying the proof rebuilds the world exactly, so anyone with the game can verify it.


## Running it

[Download a release](https://github.com/Jakubisek/ESK/releases), unpack it anywhere, and run `esk_base`.
The game saves and loads its files in the folder the executable is in.

It needs:

- **Linux on x86-64**, or Windows through WSL.
- **glibc**, at least the version the release says (`make release` prints it): 2.34 for 1.0.0, so
  Ubuntu 22.04, Debian 12, RHEL 9, Fedora 35 or anything newer will do.
- **The terminfo database** (in `/usr/share/terminfo`), which every distribution has: a release
  carries ncurses inside, so the system's ncurses library is not needed.
- **A terminal with 256 colours**: Konsole, GNOME Terminal, kitty, Windows Terminal, or xterm with
  `TERM=xterm-256color`.

A keyboard is all the game needs; a mouse wheel is optional.

### Files

| file | what it is |
|---|---|
| `world.eskw` | the world the game starts with (if there is none, it offers to make it) |
| `*.eskw` | world saves: the world, its state of play and its whole proof |
| `*.txt` | text worlds: a world written in letters, one per cell, played in creative; read-only (saving makes a `.eskw` beside it) |
| `*.eskp` | proofs: where a world started and every step since, exported from the menu |

A world save loads only in a game of the same save version, and a proof replays only under the
same versions of the rules (`AUTOMATA_RULES` and `GAME_RULES` in the code). Older files are refused,
never converted: a proof made under other rules could replay differently without anyone noticing.
To carry a world over to a new version, export it as text first: it then loads as a text world, in
creative, without its proof, score or history.

The version number says what carries over. A new major version (2.0.0) changes the rules or a file
format, so saves and proofs do not carry over between it and older ones, or adds a new engine. A
minor version (1.1.0) adds features or significant optimizations, and a patch (1.0.1) fixes bugs: both
keep every save and proof working. `esk_base --version` lists the versions of the rules and files a
build accepts.

### Command line

```
esk_base                      load and play the default world (world.eskw)
esk_base WORLD                load a world save (*.eskw) or a text world (*.txt)
esk_base PROOF                open a proof (*.eskp) as a read-only rewind
esk_base --verify PROOF       replay a proof without the screen and print its final score
esk_base --verify-full PROOF  the same, and print everything the replay tells
esk_base --version            print the game's version and the versions of its rules and files
```

## Building it

It needs:

- **GCC 14 or newer**: the code is C23 (GCC 13 does not know `-std=c23`).
- **make**, **awk**, and the **ncurses headers**: `ncurses` on Arch, `libncurses-dev` on Debian
  and Ubuntu.
- For development only: **Python 3** (the crosscheck and the fuzzing), **doxygen** (`make docs`).

On Ubuntu 24.04, for example:

```
sudo apt install gcc-14 make libncurses-dev python3
make CC=gcc-14
```

| command | what it does |
|---|---|
| `make` | everything (the engines, the tests and the tools), optimised, in `build/release` |
| `make DEBUG=1` | the same with sanitizers, debug info and assertions, in `build/debug` |
| `make test` | build and run the unit tests (with `DEBUG=1` under the sanitizers) |
| `make crosscheck` | compare the automata with the reference evaluator on every test world |
| `make fuzz` | the crosscheck on thousands of generated worlds |
| `make bench` | time whole ticks of the automata, split by phase, on its built-in cases |
| `make release` | the engines as executables (link-time optimised, stripped, with ncurses inside), packed with this README and the licence |
| `make release-local` | the same engines tuned for this machine's processor (`-march=native`), in `build/native`; they may not run elsewhere |
| `make docs` | the code's documentation, in `build/doxygen/html` |
| `make compile_commands.json` | the compile commands for clangd and other editors |
| `make clean` | remove `build/` |

Use `CC=gcc-14` (or another compiler) with any of them when the default `gcc` is older.

### Releases

An executable needs the newest glibc version among the functions it uses, which is often older than
the glibc it was built with (1.0.0, built with glibc 2.39, needs 2.34). So releases are built on
an older distribution than the ones they should run on: Ubuntu 24.04 LTS
(`wsl --install Ubuntu-24.04` on Windows). `make release` prints the oldest glibc the engines run
with; to check any executable by hand:

```
objdump -T esk_base | grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -1   # this or newer glibc
ldd esk_base      # the libraries it loads, and from where
ldd --version     # this system's glibc
```

## How it is built

Three parts, each only using the ones below it:

```
engines   src/engines/esk_*       one executable each: the game's loop, menus, files
          src/engines/common      the logic shared by all engines
render    src/render              everything on the screen (the only part that uses ncurses)
automata  src/automata            the rules and the world: no files, no time, no screen
```

- **The automata** (`src/automata`, see `automata.h`) is the world and its rules, and nothing
  else. The world is a torus of 2^n x 2^n cells, kept sparsely in chunks. It takes steps: a tick
  of the world (`automata_step_world`) or one action of the player (`automata_step_action`). It
  knows no time, no score and no files; it can save its whole state as a snapshot
  (`automata_encode`, the format in `src/automata/FORMAT.md`) and be rebuilt from one. A tick
  first decides everything from a snapshot of the world as it was, then applies it all at once,
  so the result never depends on an order and is the same for every rotation and mirror image of
  a world. Large, repetitive machines are calculated once and then replayed from a cache of
  periodic regions, which leaves the result exactly as if everything had been calculated.
- **The engines** (`src/engines`) make a game based on the automata. `common` has what every engine needs:
  - `game`: slots (the input is read every 10 ms), speeds, and the log of every step;
  - `log`, `save`: the **proof**: the world's start, the mode, both rule versions and every
    step, from which any later state can be replayed; it is kept in every save and can be
    exported on its own;
  - `economy`: the score, the cost of matter, upgrades;
  - `rewind`: seeking through the proof, with snapshots spaced by the time the replay takes;
  - `text`: text worlds; `numbers`, `docs`: short numbers, the help texts.

  Each engine is its own executable with its own loop: `esk_base` is the game, and a tutorial is
  planned as `esk_tutorial`.
- **The render** (`src/render`) draws frames: the world (read through a function, never touching
  the automata), status lines, windows at the edges, menus, and markdown for the help. It knows
  nothing of games or rules.

The code is documented in its headers (and before every function); `make docs` turns that into
pages.

### The rest of the repository

| folder | contents |
|---|---|
| `tests/automata`, `tests/common`, `tests/render` | unit tests of each part; `run_world` runs a world for the crosscheck, `bench` times the automata |
| `tests/worlds` | worlds for the crosscheck: machines, interactions, edge cases (see its README) |
| `tools` | `esk_rules.py`, the reference evaluator of the rules; `crosscheck.sh`; `gen_worlds.py`, worlds for fuzzing; `embed_docs.awk`, the help texts built into the game |
| `docs` | the help texts, shown in the game and readable here |

### Testing

The rules are kept right three ways: unit tests of every part (`make test`), the crosscheck,
which runs every test world in the automata and in `tools/esk_rules.py`, a slow but simple
Python evaluator of the same rules, and compares them tick by tick (`make crosscheck`), and
fuzzing, which does the same with thousands of generated worlds (`make fuzz`).

## Status and plans

- The base game is complete: all three modes, the economy and upgrades, rewinding and proofs.
- A tutorial is planned, as an engine of its own.
- There is still room for optimisations, in the automata and its cache.
- The help texts are complete: the controls, the basics and the full rules.

## Use of AI

All of the code was written by Claude (specifically *Claude Opus 5.5*), in conversation with me.
It was built in small patches, with an earlier prototype of the game as the reference for the core
features. The idea, the standard ruleset and the general design decisions are my own.

Some files I do not review, and do not plan to: they are tools that help develop the game, not
part of what a player runs, and I trust their contents. Each of them says so in a one-line notice
at its top:

- `Makefile`, `Doxyfile`: the build and the documentation
- `tools/`: the reference evaluator, the crosscheck, the world generator, the help embedder
- `tests/automata/run_world.c`, `tests/automata/bench.c`: running and timing worlds
- `src/automata/FORMAT.md`, `tests/worlds/README.md`: descriptions of formats

The rest is the game itself (and its unit tests), and I aim to review all of it. So far I have
reviewed the automata in detail, except parts of the region cache; the engines and the render
I have only skimmed, and I plan to go through them in detail. Even where I have reviewed code,
that is not the same as understanding it well enough to meaningfully change or improve it,
especially the render (since I'm not proficient with ncurses).

**Anyone who wants to build on this code should review it themselves, or have it reviewed, as
they would any code, whoever (or whatever) wrote it.**

## Licence

MIT, see [`LICENSE`](LICENSE).
