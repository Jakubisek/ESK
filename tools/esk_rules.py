#!/usr/bin/env python3
# Generated and maintained by Claude; not reviewed by Jakubisek.
# The reference evaluator: a deliberately naive, unoptimized implementation of
# the rules, used only to check the automata (tools/crosscheck.sh).
"""Reference evaluator for the ESK rules (see RULES.md for the full rules).

usage:  python3 esk_rules.py WORLD.txt STEPS [-v] [-i KEYS]
        python3 esk_rules.py WORLD.txt --wishes
        python3 esk_rules.py WORLD.txt --cells TICKS [-i KEYS]

World file, one row per line (spaces and tabs are ignored, alignment only):
  .  empty            P  positive force    N  negative force
  M  matter           F  fusion            W  warp
  B  bonding          G  generator         S  score
  C  corrosion        #  border            @  player
The world is infinite; the file only places tiles.  The run stops after
STEPS ticks or as soon as a tick changes nothing.  A state seen before is
marked "(same as tick k)", so oscillators are easy to spot.

  -v       list every wish per tick: direction, cost (nH+m = n heavy and m
           light tiles), and why it failed, if it did
  -i KEYS  player input, applied in order and instantly between ticks:
           > < ^ v  move / push / pull        .  one world tick
           When the keys run out, the world keeps ticking up to STEPS.
  --wishes the wishes of the world as loaded (those its first tick
           contests), one per line, sorted, and nothing else:
             X Y DIR HEAVY LIGHT OUTCOME
           X Y is the mover's top left tile (lowest y, then lowest x) in file
           coordinates, HEAVY and LIGHT the counts of its step's cost, OUTCOME
           what its contest decided: ok, row (row blocked) or lost.
  --cells  the world after each action of the -i keys and each of the first
           TICKS ticks (the keys' ticks included): a line "action K" or
           "tick K", a line "score S" (the score so far), then every tile as
           "X Y LETTER", in file coordinates, sorted by y, then x.
"""
import sys

BIG = 10**15                      # one heavy tile outweighs any number of light
IMMOVABLE = float("inf")          # the weight of an arrow whose partner can't step
NAMES = {(0, -1): "up", (0, 1): "down", (-1, 0): "left", (1, 0): "right"}
MAGNETS = "PN"
TILES = set("PNMFWBSGC#@")
# property tags.  Each tile also has its own behaviour (magnet force,
# merging, bonding, warping, spawning, spreading), which tags do not cover.
TAGS = {
    "P": {"heavy", "active", "corrodible"},
    "N": {"light", "active", "corrodible"},
    "M": {"light", "corrodible"},
    "G": {"light"},
    "B": {"light", "corrodible"},
    "F": {"indestructible", "heavy", "static"},
    "W": {"light", "inert", "static"},
    "S": {"inert", "heavy", "immovable", "static"},
    "C": {"light", "inert", "active"},
    "@": {"indestructible", "inert", "active"},
    "#": {"indestructible", "inert", "immovable", "static"},     # weightless: it never moves, nor is it a victim
}


def tagged(tag):
    return {t for t, tags in TAGS.items() if tag in tags}


BONDABLE = set(TAGS) - tagged("inert")
WALLS = tagged("immovable")                  # stop every push but the player's
UNMERGEABLE = tagged("indestructible")       # never a heavy's victim
HEAVY_PUSHES = UNMERGEABLE - WALLS           # a heavy pushes these instead
IMMUNE = tagged("static")                    # never warp
HEAVY = tagged("heavy")                      # counted in the higher cost tier
LIGHT = tagged("light")                      # counted in the regular tier
CORRODIBLE = tagged("corrodible")            # corrosion spreads into these
assert not HEAVY & LIGHT, "one weight tag per tile"


def weight(t):
    """Cost of one tile: heavy tier, light tier, or nothing (no weight tag)."""
    return BIG if t in HEAVY else 1 if t in LIGHT else 0


def add(p, d):
    return (p[0] + d[0], p[1] + d[1])


def neg(d):
    return (-d[0], -d[1])


def sign(v):
    return 1 if v > 0 else -1


def fmt_cost(c):
    h, rest = divmod(c, BIG)
    return str(c) if h == 0 else f"{h if h > 1 else ''}H+{rest}"


def parse(text):
    grid = {}
    for y, line in enumerate(text.replace("/", "\n").splitlines()):     # a slash ends a row too
        for x, c in enumerate(line.replace(" ", "").replace("\t", "")):
            if c == ".":
                continue
            if c not in TILES:
                sys.exit(f"unknown tile {c!r} on line {y + 1}")
            grid[(x, y)] = c
    return grid


def warped(grid, p):
    return p not in grid and any(grid.get(add(p, d)) == "W" for d in NAMES)


def in_warp(grid, p):
    """A tile in warp space: it stands where an empty cell would be warped."""
    return any(grid.get(add(p, d)) == "W" for d in NAMES)


def ahead(grid, p, d, immune=False):
    """The next cell from p in direction d: real for immune tiles, otherwise
    the first cell that is not warped."""
    q = add(p, d)
    if not immune:
        while warped(grid, q):
            q = add(q, d)
    return q


def bodies_of(grid, cut=None):
    """Bonded bodies from the snapshot: B bonds to its orthogonal B, M, P, N,
    F and G neighbours (real adjacency only; never W, S, C, @ or #, never non-B
    to non-B).  Returns tile -> frozenset of its body (singleton if loose)."""
    parent = {p: p for p in grid}

    def find(p):
        while parent[p] != p:
            parent[p] = parent[parent[p]]
            p = parent[p]
        return p

    for p, t in grid.items():
        if t == "B":
            for d in NAMES:
                q = add(p, d)
                if grid.get(q) in BONDABLE:
                    if cut and grid[q] == "F" and p == add(q, cut):
                        continue        # retry: a heavy ignores the bond ahead
                    parent[find(q)] = find(p)
    groups = {}
    for p in grid:
        groups.setdefault(find(p), []).append(p)
    body = {}
    for members in groups.values():
        fs = frozenset(members)
        for p in members:
            body[p] = fs
    return body


def push(grid, body, start, d):
    """One step of the tiles in start in direction d, with everything they
    push.  Cargo that belongs to a body brings its whole body.  Every tile
    looks ahead in its own space, bonded or not (static tiles in real cells).
    None if the step is impossible.  dest maps every moving tile to
    its new cell."""
    def group(p):
        return body[p]

    def immune(p):
        # a warpable tile looks across warp space, bonded or not: a member
        # whose real neighbour is warp space jumps the corridor and leaves its
        # body (the rest moves one real cell); only static tiles look in real cells
        return grid[p] in IMMUNE

    moving, dest = set(start), {}
    queue = list(start)
    i = 0
    while i < len(queue):
        t = queue[i]
        i += 1
        p = ahead(grid, t, d, immune(t))
        dest[t] = p
        if p not in grid or p in moving:
            continue
        if grid[t] == "F" and grid[p] not in HEAVY_PUSHES:
            continue                    # first destruction consumes the push
        if grid[p] in WALLS:
            return None                 # score and border stop every push
        for m in group(p):
            if m not in moving:
                moving.add(m)
                queue.append(m)
    if len(set(dest.values())) != len(dest):
        return None                              # tiles would land together
    heavies = [t for t in moving if grid[t] == "F"]          # mergers
    victims = 0
    for h in heavies:
        q = dest[h]
        if q in grid and q not in moving:
            if grid[q] == "#":
                return None                      # border ahead
            victims += weight(grid[q])
            r = add(q, d)
            if r in grid and r not in moving and grid[r] not in UNMERGEABLE:
                victims += weight(grid[r])
    cost = victims + sum(weight(grid[t]) for t in moving)
    return {"tiles": moving, "start": frozenset(start), "dest": dest,
            "heavies": heavies, "cost": cost, "dir": d}


def interactions(grid):
    """(kind, a, b, step of a, step of b) for every interacting pair."""
    out = []
    for p, t in grid.items():
        if t not in MAGNETS:
            continue
        for d in ((1, 0), (0, 1)):               # each unordered pair once
            q = ahead(grid, p, d)
            u = grid.get(q)
            if u == t:
                out.append(("rep", p, q, neg(d), d))
            elif u is None:
                r = ahead(grid, q, d)
                w = grid.get(r)
                if w is not None and w in MAGNETS and w != t:
                    out.append(("att", p, r, d, neg(d)))
    return out


def resolve(arrows):
    """Sum the weights per direction, net each axis, the larger axis wins.
    IMMOVABLE saturates: it absorbs any finite weight, and two of them on
    opposite sides of an axis cancel."""
    total = {}
    for d, w in arrows:
        total[d] = total.get(d, 0) + w

    def net(pos, neg):
        a, b = total.get(pos, 0), total.get(neg, 0)
        return 0 if a == b else a - b

    sx = net((1, 0), (-1, 0))
    sy = net((0, 1), (0, -1))
    if sx == 0 and sy == 0:
        return None
    if sy == 0 or abs(sx) > abs(sy):
        return (sign(sx), 0)
    if sx == 0 or abs(sy) > abs(sx):
        return (0, sign(sy))
    return None                                  # exact diagonal


def arrow_weight(other):
    """A kept arrow weighs as much as the partner's step costs."""
    return IMMOVABLE if other is None else other


def compute_wishes(grid):
    body = bodies_of(grid)
    cache = {}

    cut_bodies = {}

    def step(start, d):
        """Bonded move first; if impossible, retry with every heavy ignoring
        its bond to the tile directly ahead (that tile becomes a victim)."""
        key = (start, d)
        if key not in cache:
            s = push(grid, body, start, d)
            if s is None:
                if d not in cut_bodies:
                    cut_bodies[d] = bodies_of(grid, d)
                cb = cut_bodies[d]
                if cb != body:
                    magnets = [m for m in start if grid[m] in MAGNETS]
                    new = frozenset().union(*(cb[m] for m in magnets)) \
                        if magnets else start
                    s = push(grid, cb, new, d)
            cache[key] = s
        return cache[key]

    def cost(s):
        return None if s is None else s["cost"]

    arrows = {}                                  # body -> list of arrows
    attractions = []
    for kind, a, b, da, db in interactions(grid):
        internal = body[a] == body[b]    # both in one multi-tile body
        ca = cost(step(body[a], da))
        cb = cost(step(body[b], db))

        def keeps(me, other, c_me, c_other):
            # on a tie in an attraction the block of the lighter kind keeps
            # the arrow, and nobody does if both kinds weigh the same
            if c_me is None:
                return False
            if c_other is None or c_me < c_other:
                return True
            if c_me != c_other:
                return False
            return kind == "rep" or weight(grid[me]) < weight(grid[other])

        def key(m):
            return body[m]

        ka, kb = keeps(a, b, ca, cb), keeps(b, a, cb, ca)
        if ka:
            arrows.setdefault(key(a), []).append((da, arrow_weight(cb)))
        if kb:
            arrows.setdefault(key(b), []).append((db, arrow_weight(ca)))
        if kind == "att" and ka != kb and not internal:
            attractions.append((key(a), key(b), db, ca, cb) if ka
                               else (key(b), key(a), da, cb, ca))

    first = {k: resolve(ar) for k, ar in arrows.items()}
    extra = {}
    for keeper, partner, d_partner, c_keeper, c_partner in attractions:
        if first.get(keeper) is None and c_partner is not None:
            extra.setdefault(partner, []).append(
                (d_partner, arrow_weight(c_keeper)))
    dirs = {}
    for k in set(arrows) | set(extra):
        dirs[k] = (resolve(arrows.get(k, []) + extra[k]) if k in extra
                   else first[k])

    wishes = []
    for bd, d in dirs.items():
        if d is not None:
            s = step(bd, d)
            if s is not None:
                rep = min(bd, key=lambda p: (p[1], p[0]))
                label = (f"{grid[rep]}{rep}" if len(bd) == 1
                         else f"body of {len(bd)} at {rep}")
                wishes.append(dict(s, label=label, rep=rep))
    return wishes


def print_wishes(grid):
    """The --wishes listing: X Y DIR HEAVY LIGHT OUTCOME per wish, sorted."""
    lines = []
    wishes = compute_wishes(grid)
    hold_contests(grid, wishes)
    for w in wishes:
        x, y = w["rep"]
        heavy, light = divmod(w["cost"], BIG)
        fail = w["fail"] or ""
        outcome = "row" if fail.startswith("row") else "lost" if fail else "ok"
        lines.append(((y, x), f"{x} {y} {NAMES[w['dir']]} {heavy} {light} {outcome}"))
    for _, line in sorted(lines):
        print(line)


def print_cells(grid, ticks, keys=""):
    """The --cells listing: every tile after each action and each of the first
    ticks, with the score so far."""
    players = [p for p, t in grid.items() if t == "@"]
    if keys and len(players) != 1:
        sys.exit("player input needs exactly one @ in the world")
    st = {"pos": players[0] if players else None, "grab": None}
    events = [c for c in keys if c in KEYS or c == "."]
    score, done, actions = 0, 0, 0
    while events or done < ticks:
        c = events.pop(0) if events else "."
        if c == ".":
            cur = grid
            grid, _, gained, moved = tick(cur)
            if st["grab"] is not None:       # the grabbed tile escaped
                cell = st["grab"][0]
                if cell in moved or grid.get(cell) != cur.get(cell):
                    st["grab"] = None
            if st["pos"] is not None:        # a tick may move the player too
                st["pos"] = next((p for p, t in grid.items() if t == "@"), None)
            done += 1
            title = f"tick {done}"
        else:
            grid = dict(grid)
            _, gained = player_move(grid, st, KEYS[c])
            actions += 1
            title = f"action {actions}"
        score += gained
        print(title)
        print(f"score {score}")
        for (x, y), t in sorted(grid.items(), key=lambda c: (c[0][1], c[0][0])):
            print(f"{x} {y} {t}")


RECIPE_LIST = [            # order-free pairs -> product
    ("M", "M", "N"), ("M", "N", "P"), ("M", "P", "N"), ("P", "N", "G"),
    ("G", "G", "W"),
    ("W", "N", "B"), ("W", "P", "F"), ("B", "B", "S"), ("S", "S", "C"),
    ("G", "C", "W"),
]
RECIPES = {tuple(sorted((a, b))): c for a, b, c in RECIPE_LIST}


def recipe(a, b):
    return RECIPES.get(tuple(sorted((a, b))))


def corrode(g):
    """Last step of a tick: every corrodible tile with a corrosion neighbour
    (counted across warp space) becomes corrosion, all at once, so new
    corrosion does not spread until the next tick."""
    changes = [p for p, t in g.items() if t in CORRODIBLE and
               any(g.get(ahead(g, p, d, t in IMMUNE)) == "C" for d in NAMES)]
    for p in changes:
        g[p] = "C"
    return len(changes)


def hold_contests(grid, wishes):
    """Sets w["fail"] of every wish: None, or why it failed."""
    own = {}                                     # tile -> its own wish dir
    for i, w in enumerate(wishes):
        w["id"], w["fail"] = i, None
        w["claims"] = ({("t", p) for p in w["tiles"]}
                       | {("d", w["dest"][p]) for p in w["tiles"]})
        for p in w["start"]:
            own[p] = w["dir"]

    for w in wishes:                             # a row must be rigid
        for p in sorted(w["tiles"] - w["start"]):
            od = own.get(p)
            if od is not None and od != w["dir"]:
                w["fail"] = f"row blocked by {grid[p]}{p} wanting {NAMES[od]}"
                break

    def compatible(a, b):
        return a["dir"] == b["dir"] and bool(a["start"] & b["tiles"]
                                             or b["start"] & a["tiles"])

    by_claim = {}                                # rigid-row failures claim nothing
    for w in wishes:
        if w["fail"]:
            continue
        for c in w["claims"]:
            by_claim.setdefault(c, []).append(w)
    for w in wishes:
        if w["fail"]:
            continue
        rivals = {v["id"] for c in w["claims"] for v in by_claim[c]}
        rivals.discard(w["id"])
        for vid in sorted(rivals):
            v = wishes[vid]
            if not compatible(w, v) and v["cost"] >= w["cost"] and not w["fail"]:
                w["fail"] = (f"contest with {v['label']}"
                             f" (cost {fmt_cost(v['cost'])})")



def tick(grid):
    wishes = compute_wishes(grid)
    hold_contests(grid, wishes)
    ok = [w for w in wishes if not w["fail"]]
    g = dict(grid)

    # stage 2 holds every wish that moves a fusion block, and every wish that
    # is the same motion as one of those (they share a moving tile): one
    # motion always moves in one stage
    late = {w["id"] for w in ok if w["heavies"]}
    late_tiles = {p for w in ok if w["id"] in late for p in w["tiles"]}
    grew = True
    while grew:
        grew = False
        for w in ok:
            if w["id"] not in late and w["tiles"] & late_tiles:
                late.add(w["id"])
                late_tiles |= w["tiles"]
                grew = True

    def lift(ws):
        moves = {p: w["dest"][p] for w in ws for p in w["tiles"]}
        return moves, {p: g.pop(p) for p in moves}

    def place(moves, lifted):
        for p, t in lifted.items():
            q = moves[p]
            if q in g:
                raise RuntimeError(f"overlap at {q}: rules produced a collision")
            g[q] = t

    place(*lift([w for w in ok if w["id"] not in late]))     # stage 1
    stage2 = [w for w in ok if w["id"] in late]                # stage 2
    moves, lifted = lift(stage2)
    near, far = {}, {}                    # victim roles of every heavy step
    fused = set()                         # each heavy counts once, however many
    for w in stage2:                      # wishes of the same motion move it
        for h in w["heavies"]:
            if h in fused:
                continue
            fused.add(h)
            n = add(h, w["dir"])
            f = add(n, w["dir"])
            if n in g and g[n] not in UNMERGEABLE:
                near[n] = h
                if f in g and g[f] not in UNMERGEABLE:
                    far.setdefault(f, []).append((h, n))
    score, ate_corrosion = 0, set()
    near_type = {p: g[p] for p in near}
    for p, h in near.items():             # near for anyone -> destroyed
        t = g.pop(p)
        score += t == "S"
        if t == "C":
            ate_corrosion.add(h)
    for p, hs in far.items():             # far for exactly one -> recipe
        if len(hs) == 1 and p not in near:
            h, n = hs[0]
            product = recipe(near_type[n], g[p])
            if product:                   # a far C does not convert the heavy
                score += g[p] == "S"
                g[p] = product
    place(moves, lifted)
    for h in ate_corrosion:               # a heavy that destroyed C becomes S
        g[moves[h]] = "S"

    # generator: it moved directly away from matter it saw next to it (across
    # warp space too) that stayed put, so the gap it opened gets new matter;
    # none if the vacated cell is warp space (it still sees the matter) or
    # if something else landed there
    moved = {p for w in ok for p in w["tiles"]}
    spawned = 0
    for w in ok:
        d = w["dir"]
        for p in w["tiles"]:
            behind = ahead(grid, p, neg(d))
            if (grid[p] == "G" and grid.get(behind) == "M"
                    and behind not in moved and not in_warp(grid, p)
                    and p not in g):
                g[p] = "M"
                spawned += 1

    converted = corrode(g)

    log = []
    for w in wishes:
        status = "FAILED: " + w["fail"] if w["fail"] else "ok"
        log.append(f"  {w['label']} {NAMES[w['dir']]:5} "
                   f"cost {fmt_cost(w['cost']):>6}  {status}")
    if spawned:
        log.append(f"  generator spawned {spawned} matter")
    if converted:
        log.append(f"  corrosion: {converted} tiles converted")
    return g, log, score, moved


def render(grid, box):
    x0, x1, y0, y1 = box
    return "\n".join(" ".join(grid.get((x, y), ".") for x in range(x0, x1 + 1))
                     for y in range(y0, y1 + 1))


# ---------------------------------------------------------------- player

KEYS = {">": (1, 0), "<": (-1, 0), "^": (0, -1), "v": (0, 1)}


def player_push_heavy(g, h, d):
    """A heavy pushed by the player: merges what is ahead, as in the tick."""
    r = add(h, d)
    if r not in g:
        g[r] = g.pop(h)
        return True, 0
    if g[r] in UNMERGEABLE:
        return False, 0
    f = add(r, d)
    near_t = g.pop(r)
    score, ate = near_t == "S", near_t == "C"
    if f in g and g[f] not in UNMERGEABLE:
        product = recipe(near_t, g[f])
        if product:
            score += g[f] == "S"
            g[f] = product
    g[r] = "S" if ate else g.pop(h)
    if ate:
        del g[h]
    return True, score


def player_move(g, st, d):
    """One instant player move on grid g (changed in place).
    st["grab"] is (cell, direction of the failed push) or None.
    Returns (message, score gained)."""
    pos = st["pos"]
    grab = st["grab"]
    st["grab"] = None                    # any new move ends the grab...
    if grab is not None and grab[0] not in g:
        grab = None

    if grab is not None and d != grab[1]:                    # pull
        cell = grab[0]
        nxt = ahead(g, pos, d)
        if nxt != add(pos, d):           # player jumps: pull broken
            msg, score = player_move(g, st, d)
            return "pull broken by warp; " + msg, score
        tdest = add(cell, d)
        if nxt in g or (tdest in g and tdest != pos):
            return "pull blocked", 0
        snapshot = dict(g)
        tile = g.pop(cell)
        del g[pos]
        g[nxt] = "@"
        g[tdest] = tile
        st["pos"] = nxt
        msg = f"pulled {tile}"
        behind = ahead(snapshot, cell, neg(d))
        if (tile == "G" and snapshot.get(behind) == "M"
                and not in_warp(snapshot, cell) and cell not in g):
            g[cell] = "M"
            msg += ", generator spawned matter"
        return msg, 0

    q = ahead(g, pos, d)                                     # move / push
    if q not in g:
        del g[pos]
        g[q] = "@"
        st["pos"] = q
        return ("moved" if q == add(pos, d) else "jumped"), 0
    t = g[q]
    score, moved = 0, False              # bonds never matter to the player
    if t == "F":
        moved, score = player_push_heavy(g, q, d)
    else:
        r = ahead(g, q, d, t in IMMUNE)
        if r not in g:
            g[r] = g.pop(q)
            moved = True
    if moved:
        del g[pos]
        g[q] = "@"
        st["pos"] = q
        return f"pushed {t}", score
    if q != add(pos, d):                 # no bond (grab) through warped cells
        return f"push blocked ({t} across warp, not grabbed)", 0
    if t in WALLS:                       # immovable: never pulled
        return f"push blocked ({t} is immovable, not grabbed)", 0
    st["grab"] = (q, d)                  # ...except repeating the failed push
    return f"push blocked, grabbed {t}", 0


def main():
    argv = sys.argv[1:]
    verbose = "-v" in argv
    argv = [a for a in argv if a != "-v"]
    keys = ""
    if "-i" in argv:
        k = argv.index("-i")
        keys = argv[k + 1]
        del argv[k:k + 2]
    if len(argv) == 2 and argv[1] == "--wishes":
        with open(argv[0]) as f:
            print_wishes(parse(f.read()))
        return
    if len(argv) == 3 and argv[1] == "--cells":
        with open(argv[0]) as f:
            print_cells(parse(f.read()), int(argv[2]), keys)
        return
    if len(argv) != 2:
        sys.exit(__doc__.split("\n\n")[1])
    with open(argv[0]) as f:
        grid = parse(f.read())
    steps = int(argv[1])
    players = [p for p, t in grid.items() if t == "@"]
    if keys and len(players) != 1:
        sys.exit("player input needs exactly one @ in the world")
    st = {"pos": players[0] if players else None, "grab": None}

    frames = [("tick 0", grid, [])]
    seen = {frozenset(grid.items()): 0}
    score, ticks, end = 0, 0, None
    events = [c for c in keys if c in KEYS or c == "."]
    while True:
        cur = frames[-1][1]
        if events:
            c = events.pop(0)
            if c == ".":
                kind = "tick"
            else:
                g = dict(cur)
                msg, gained = player_move(g, st, KEYS[c])
                score += gained
                frames.append((f"player {c}: {msg}", g, []))
                continue
        else:
            if ticks >= steps:
                end = f"reached {ticks} ticks"
                break
            kind = "tick"
        g, log, gained, moved = tick(cur)
        if st["grab"] is not None:       # the grabbed tile escaped
            cell = st["grab"][0]
            if cell in moved or g.get(cell) != cur.get(cell):
                st["grab"] = None
                log = log + ["  grab broken: the grabbed tile moved"]
        ticks += 1
        score += gained
        if gained:
            log = log + [f"  score +{gained} (total {score})"]
        if st["pos"] is not None:
            st["pos"] = next((p for p, t in g.items() if t == "@"), None)
        note = ""
        if g == cur:
            note = "  (no change)"
            if not events:
                if verbose:
                    frames.append((f"tick {ticks}{note}", g, log))
                end = f"stable: tick {ticks} changes nothing"
                break
        else:
            key = frozenset(g.items())
            if key in seen:
                note = f"  (same as tick {seen[key]})"
            seen.setdefault(key, ticks)
        frames.append((f"tick {ticks}{note}", g, log))

    cells = [p for _, s, _ in frames for p in s] or [(0, 0)]
    box = (min(p[0] for p in cells), max(p[0] for p in cells),
           min(p[1] for p in cells), max(p[1] for p in cells))
    for title, s, log in frames:
        print(title)
        if verbose and log:
            print("\n".join(log))
        print(render(s, box))
        print()
    print(end + (f", score {score}" if score else ""))


if __name__ == "__main__":
    main()
