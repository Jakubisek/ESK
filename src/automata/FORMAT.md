<!-- Generated and maintained by Claude; not reviewed by Jakubisek. -->
# The world snapshot format

What `automata_encode()` writes and `automata_decode()` reads: the state of one world, as an
opaque piece of bytes inside a file the engine builds (the engine adds its own magic number,
checksum, score, actions and the snapshot's length around it).

Every version ever used is described here, newest first. A section is never edited once a
newer version exists, so that converters (in `tools/`) can always read old snapshots.

## Version 2

The same as version 1 in everything (its numbers, layout and refusals) but two things: the
version byte is 2, and the tiles have new values, in the order of what they cost to make out
of matter. So the background byte of a matter world is 1. Only this version is read: a
version 1 snapshot is refused (no converter is written yet; `tools/` is where one would go).

### Tiles

| value | tile | letter |
|---|---|---|
| 0 | empty | `.` |
| 1 | matter | `M` |
| 2 | negative force | `N` |
| 3 | positive force | `P` |
| 4 | generator | `G` |
| 5 | warp | `W` |
| 6 | bonding | `B` |
| 7 | fusion | `F` |
| 8 | score | `S` |
| 9 | corrosion | `C` |
| 10 | border | `#` |
| 11 | player | `@` |

### Example

The world of version 1's example:

```
02 10 00 00 05 07 00   version 2, side bits 16, background empty, border 0, origin (5, 7), no grab
01                     one row
07 01                  y = 7, one stretch
05 02 1B               x = 5, two cells: @ (11, low bits) and M (1, high bits)
```

## Version 1

The snapshot is canonical: the same world always gives the same bytes. It holds only what
cannot be derived: the setup, the grab and every cell that differs from the background. The
tile totals, the hash, the player's position and all working memory are rebuilt on decode. It
does not depend on how the automata stores the world (the chunk size), so a snapshot from one
build loads in any other that can create a world of its size at all (a build's chunks may not
be larger than the world).

### Numbers

`byte` is one byte. `varint` is an unsigned number of up to 64 bits in LEB128: seven bits per
byte, least significant group first, the top bit of each byte set when another byte follows.
So 0 to 127 take one byte, 300 is `AC 02`. A varint may not be longer than needed (no
trailing `80` groups), and may not exceed what its field allows.

### Tiles

| value | tile | letter |
|---|---|---|
| 0 | empty | `.` |
| 1 | positive force | `P` |
| 2 | negative force | `N` |
| 3 | matter | `M` |
| 4 | fusion | `F` |
| 5 | warp | `W` |
| 6 | bonding | `B` |
| 7 | generator | `G` |
| 8 | score | `S` |
| 9 | corrosion | `C` |
| 10 | border | `#` |
| 11 | player | `@` |

### Layout

| field | type | meaning |
|---|---|---|
| version | byte | 1 |
| side bits | byte | the world is 2^side bits cells on each side (1 to 32) |
| background | byte | the tile of every cell not listed: empty (0) or matter (3) |
| border | varint | the width of the border band on each side of the seam |
| origin x, origin y | varint, varint | the setup's origin |
| grab | byte | 0 if the player holds nothing, else 1 + the direction of the failed push that grabbed (up 1, down 2, left 3, right 4) |
| grab x, grab y | varint, varint | only if grab is not 0: where the grabbed tile is |
| rows | varint | how many rows hold listed cells |
| each row | | see below |

A row lists, from left to right, every cell of one line that differs from the background, as
stretches of neighbouring cells. Rows come in order of increasing y and stretches in order of
increasing x, in the world's own coordinates (0 to 2^side bits − 1, no wrapping), so every
distance below is positive or zero.

| field | type | meaning |
|---|---|---|
| dy | varint | the row's y minus the previous row's y (the first row: its y itself) |
| stretches | varint | how many stretches the row has (at least 1) |
| each stretch: dx | varint | the gap: the stretch's first x minus the end of the previous stretch (the first stretch: its x itself); the end of a stretch is the x right after its last cell |
| each stretch: length | varint | how many cells the stretch has (at least 1) |
| each stretch: tiles | ⌈length / 2⌉ bytes | the cells' tiles, two per byte, the first in the low four bits; an odd length leaves the last high four bits 0 |

Two stretches of one row never touch (dx is at least 1 after the first stretch), and no
listed tile equals the background. Nothing follows the last row.

### Decoding refuses

A snapshot comes from outside, so decoding trusts nothing and refuses (gives no world) when:
- the version is unknown, the bytes end early, or bytes are left over after the last row,
- a varint is longer than needed or larger than its field allows,
- the setup is one `automata_create()` would refuse (side bits, border, background),
- the grab byte is above 4, or a grab position is outside the world,
- a row is not strictly below the previous one, or has no stretches,
- a stretch is empty, touches the previous one, or runs past the edge of the world,
- a tile value is 12 or more, equals the background, or lies in the border band,
- the high four bits after an odd stretch's last tile are not 0,
- the world does not hold exactly one player,
- the grabbed cell holds nothing a failed push could have grabbed (empty, the player, or an
  immovable tile).

### Example

A world of side bits 16, empty background, no border, origin (5, 7), the player on the origin
and matter right of it, nothing grabbed:

```
01 10 00 00 05 07 00   version 1, side bits 16, background empty, border 0, origin (5, 7), no grab
01                     one row
07 01                  y = 7, one stretch
05 02 3B               x = 5, two cells: @ (11, low bits) and M (3, high bits)
```
