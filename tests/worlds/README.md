<!-- Generated and maintained by Claude; not reviewed by Jakubisek. -->
# Test worlds

Worlds for the crosscheck (`tools/crosscheck.sh`), which runs each of them in the automata and
in the reference evaluator (`tools/esk_rules.py`) and compares the results.

## Format

One row per line (a `/` ends a row too), one letter per tile (see `tools/esk_rules.py`), `.` for
empty. Spaces and tabs are ignored, so rows may be spaced for alignment, and shorter rows are
padded with empty cells. Coordinates are file coordinates: x is the column after removing
spaces, y the row, both from 0 at the top left.

A world without a player gets one by the automata's convention: the start is placed with its
top left corner at the origin, and the player in the first cell past the border band, far
away from everything (see `automata_create()`). The evaluator needs no player.

`WORLD.keys`, next to `WORLD.txt`, holds player input for that world, as the evaluator's
`-i` option takes it.

## machines/

Machines built the way a player builds them, used as larger test cases and benchmarks. All of
them are periodic, and the name of each starts with its period: `<period>t_<name>.txt`, so
`9t_pnpn_gen.txt` repeats every 9 ticks. The crosscheck lets one period pass first (a machine
may need a few ticks to settle into its cycle), then checks that every later period ends in
the same state.

## Generated worlds

`make fuzz` runs the same crosscheck on worlds made by `tools/gen_worlds.py` (random soups,
dense packs, the worlds of this folder placed and turned at random, and walkers sent into
them), written to `build/<build>/fuzz/worlds`. Worlds that differ are copied to
`build/<build>/fuzz/failed`; each one's name holds its seed, so it can be made again, and a
small one is worth adding here as a regression test. `make fuzz FUZZ_COUNT=2000 FUZZ_SEED=7`
runs more of them, from another seed.
