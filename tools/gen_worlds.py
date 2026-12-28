#!/usr/bin/env python3
# Generated and maintained by Claude; not reviewed by Jakubisek.
"""Generates random test worlds for the crosscheck (tools/crosscheck.sh), to test the
automata on many worlds nobody would build by hand.

usage:  python3 gen_worlds.py OUT_DIR [--count N] [--seed S]

Writes N worlds (default 100) into OUT_DIR, in the format of tests/worlds (see its
README.md), named KIND_SEED.txt, where SEED is the world's own seed: the same seed
always gives the same world, so a world can be made again from its name alone
(--count 1 --seed SEED, with the kind the seed picks). A world with player input gets
KIND_SEED.keys beside it. S (default 1) is the first world's seed; the others follow.

Kinds:
  soup    a rectangle of random tiles, mostly empty, matter and bonding blocks with
          force blocks, and fewer fusion, generator, score and warp blocks; corrosion
          only in some soups, and rarely, since it eats everything around it
  motifs  worlds and machines from tests/worlds (rotated and mirrored at random)
          placed apart in a larger empty world, some close enough to touch, with
          sparse random tiles between them: periodic regions next to things that
          move, which is what the cache must tell apart
  dense   a small rectangle packed with tiles: long rows, crowded contests, big bodies
  traffic a walker (tests/worlds/t6_pulled.txt, which moves one cell a tick and leaves a
          row of matter behind) heading for a motif far ahead, which it reaches after the
          cache had time to cache the motif: periodic regions that something reaches later

About half of the worlds with a player get random input: a mix of moves and ticks.
(The crosscheck repeats it late in its long cached run, so it also reaches cached regions.)
"""
import os
import random
import sys

TILES = "PNMFWBGSC"
SOUP_WEIGHTS = {"M": 20, "B": 18, "P": 12, "N": 12, "F": 6, "G": 4, "S": 5, "W": 4}
HERE = os.path.dirname(os.path.abspath(__file__))
WORLDS = os.path.join(HERE, "..", "tests", "worlds")


def pick(rng, weights):
    return rng.choices(list(weights), weights=list(weights.values()))[0]


def blank(w, h):
    return [["."] * w for _ in range(h)]


def soup(rng):
    w, h = rng.randint(8, 40), rng.randint(6, 28)
    density = rng.uniform(0.15, 0.55)
    weights = dict(SOUP_WEIGHTS)
    if rng.random() < 0.3:
        weights["C"] = 1
    grid = blank(w, h)
    for y in range(h):
        for x in range(w):
            if rng.random() < density:
                grid[y][x] = pick(rng, weights)
    return grid


def dense(rng):
    w, h = rng.randint(4, 14), rng.randint(3, 10)
    weights = dict(SOUP_WEIGHTS)
    grid = blank(w, h)
    for y in range(h):
        for x in range(w):
            if rng.random() < 0.85:
                grid[y][x] = pick(rng, weights)
    return grid


def load_motifs():
    """Every world of tests/worlds and its machines, as rows of letters, without players."""
    motifs = []
    for folder in (WORLDS, os.path.join(WORLDS, "machines")):
        for name in sorted(os.listdir(folder)):
            if not name.endswith(".txt"):
                continue
            with open(os.path.join(folder, name)) as f:
                rows = [line.replace(" ", "").replace("\t", "") for line in f.read().replace("/", "\n").splitlines()]
            rows = [r.replace("@", ".") for r in rows]
            while rows and not rows[-1].strip("."):
                rows.pop()
            while rows and not rows[0].strip("."):
                rows.pop(0)
            if not rows:
                continue
            w = max(len(r) for r in rows)
            motifs.append([list(r.ljust(w, ".")) for r in rows])
    return motifs


def turned(rng, motif):
    """The motif rotated by a multiple of 90 degrees, and maybe mirrored."""
    for _ in range(rng.randrange(4)):
        motif = [list(row) for row in zip(*motif[::-1])]
    if rng.random() < 0.5:
        motif = [row[::-1] for row in motif]
    return motif


def motifs(rng, library):
    w, h = rng.randint(40, 90), rng.randint(30, 60)
    grid = blank(w, h)
    taken = []      # boxes already used, with their margins
    for _ in range(rng.randint(2, 7)):
        m = turned(rng, rng.choice(library))
        mh, mw = len(m), len(m[0])
        if mw + 2 > w or mh + 2 > h:
            continue
        # mostly 3 or more cells apart (separate regions), sometimes closer (one region)
        gap = rng.choice([1, 2, 3, 3, 4, 6])
        for _attempt in range(30):
            x, y = rng.randint(1, w - mw - 1), rng.randint(1, h - mh - 1)
            box = (x - gap, y - gap, x + mw + gap, y + mh + gap)
            if all(box[2] <= t[0] or t[2] <= box[0] or box[3] <= t[1] or t[3] <= box[1] for t in taken):
                taken.append((x, y, x + mw, y + mh))
                for dy in range(mh):
                    for dx in range(mw):
                        if m[dy][dx] != ".":
                            grid[y + dy][x + dx] = m[dy][dx]
                break
    debris = rng.uniform(0.0, 0.02)
    for y in range(h):
        for x in range(w):
            if grid[y][x] == "." and rng.random() < debris:
                grid[y][x] = pick(rng, SOUP_WEIGHTS)
    return grid


def place(grid, motif, x, y):
    for dy, row in enumerate(motif):
        for dx, c in enumerate(row):
            if c != ".":
                grid[y + dy][x + dx] = c


def transformed(grid, turns, mirror):
    for _ in range(turns):
        grid = [list(row) for row in zip(*grid[::-1])]
    if mirror:
        grid = [row[::-1] for row in grid]
    return grid


def traffic(rng, library, walker):
    """Built with the walker heading left (as in its file), then turned as a whole."""
    target = turned(rng, rng.choice(library))
    th, tw = len(target), len(target[0])
    wh, ww = len(walker), len(walker[0])
    distance = rng.randint(140, 260)
    h = max(th, wh) + 2 * 6
    w = tw + distance + ww + 2 * 4
    grid = blank(w, h)
    wy = rng.randint(6, h - 6 - wh)
    place(grid, walker, w - 4 - ww, wy)
    # the target overlaps the walker's rows, so the walker's row of matter runs into it
    ty = min(max(wy + wh - 1 - rng.randint(0, th - 1), 1), h - th - 1)
    place(grid, target, 4, ty)
    if rng.random() < 0.5:      # a neighbour of the target, which may share its entry
        other = turned(rng, rng.choice(library))
        oh, ow = len(other), len(other[0])
        if 4 + tw + 3 + ow < w - ww - 8 and oh < h - 2:
            place(grid, other, 4 + tw + rng.choice([3, 4, 6]), rng.randint(1, h - oh - 1))
    return transformed(grid, rng.randrange(4), rng.random() < 0.5)


def keys(rng):
    """Random player input: bursts of moves with ticks between them."""
    out = []
    for _ in range(rng.randint(2, 12)):
        out.append("." * rng.randint(0, 25))
        out.append("".join(rng.choice("<>^v") for _ in range(rng.randint(1, 6))))
    return "".join(out)


def world(seed, library, walker):
    rng = random.Random(seed)
    kind = rng.choices(["soup", "motifs", "dense", "traffic"], weights=[5, 4, 2, 2])[0]
    if kind == "soup":
        grid = soup(rng)
    elif kind == "dense":
        grid = dense(rng)
    elif kind == "motifs":
        grid = motifs(rng, library)
    else:
        grid = traffic(rng, library, walker)
    has_player = rng.random() < 0.7
    if has_player:
        empty = [(x, y) for y, row in enumerate(grid) for x, c in enumerate(row) if c == "."]
        if empty:
            x, y = rng.choice(empty)
            grid[y][x] = "@"
        else:
            has_player = False
    return kind, grid, keys(rng) if has_player and rng.random() < 0.5 else None


def main():
    argv = sys.argv[1:]
    count, seed = 100, 1
    for flag in ("--count", "--seed"):
        if flag in argv:
            k = argv.index(flag)
            value = int(argv[k + 1])
            del argv[k:k + 2]
            if flag == "--count":
                count = value
            else:
                seed = value
    if len(argv) != 1:
        sys.exit(__doc__.split("\n\n")[1])
    out = argv[0]
    os.makedirs(out, exist_ok=True)
    library = load_motifs()
    with open(os.path.join(WORLDS, "t6_pulled.txt")) as f:
        walker = [list(line.replace(" ", "")) for line in f.read().replace("/", "\n").splitlines() if line.strip()]
    for s in range(seed, seed + count):
        kind, grid, k = world(s, library, walker)
        name = os.path.join(out, f"{kind}_{s}")
        with open(name + ".txt", "w") as f:
            f.write("\n".join("".join(row) for row in grid) + "\n")
        if k is not None:
            with open(name + ".keys", "w") as f:
                f.write(k + "\n")


if __name__ == "__main__":
    main()
