# ESK Rules

These are all the rules of ESK, exactly as the game follows them: what the blocks are, how they move and how they act on each other. Unlike [basics](basics.md), this section is not meant to be read in full, it is meant to document all interaction in detail for reference and for helping to clarify specific scenarios.

Examples write every block as its [letter](basics.md#the-blocks), one per cell, with ` . ` for an empty cell:
` P . N ` -> ` P N . ` shows a world before and after one tick. The examples are also never shifted, the cell positions between both states match.

## Contents
- [Terms](#terms)
- [The world](#the-world)
- [Block properties](#block-properties)

---


# Terms

Every term below is used in exactly this sense throughout the rules.

## Cells and blocks
- **cell**: one square of the world's grid. A cell is **empty**, or it holds exactly one block.
- **block**: anything a cell can hold. The player ` @ ` and the border ` # ` are blocks too.
- **line**: cells in a straight row or column, followed in one of the four **directions**: up, down, left or right.

## Space
- **real neighbourhood**: the four cells directly up, down, left and right of a cell, never the diagonals. It is what the screen shows: two blocks are **next to each other in real space** when they are in each other's real neighbourhood.
- **warp space**: every empty cell in the real neighbourhood of a warp block ` W `, judged as the tick begins. A cell that holds a block is never warp space.
- **corridor**: cells of warp space one after another along a line.
- **own space**: how a block counts the cells of a line. A *warpable* block skips warp space, as if it did not exist; any other block counts every cell, warp space included.
- **next cell**: the first cell along a line from a block, in the block's own space. A *warpable* block's next cell lies beyond any corridor in its way; for any other block, it is a cell of its real neighbourhood.
- **own neighbourhood**: a block's next cells in the four directions.
- **sees**: a block sees whatever is in its next cell in a direction (a block, or nothing). Blocks that see each other are **next to each other in own space**.

## Bodies
- **bond**: holds together a bonding block ` B ` and a *bondable* block next to it in real space. Bonds form anew every tick, from the world as it then is.
- **body**: blocks connected by bonds, directly or through other blocks. A block without any bond is a body of its own, a **loose block**; a body of two or more blocks is a **bonded body**.

## Movement
- **move**: a block going to its next cell, so a *warpable* block crosses a whole corridor in one move.
- **carry**: a moving block whose next cell holds a block moves that block too, together with its whole body. Only *movable* blocks can be carried.
- **step**: everything that happens when a body moves in a direction: every block that moves (the body itself and everything it carries) and where each one lands. Some steps are **impossible**.
- **cost**: what a step weighs: every block it moves, and every block a fusion block in it would destroy or change, each counted by its weight.
- **push**, **pull** and **grab**: the player's own ways of moving blocks, between ticks. Nothing in the world pushes or pulls; it carries.

## Ticks
- **tick**: one update of the world, decided entirely from the **snapshot**, the world as it was when the tick began.
- **interaction**: two force blocks acting on each other: they either **repel** or **attract**.
- **arrow**: what an interaction gives each of its two sides: a direction to step in, and a weight.
- **keeping an arrow**: of an interaction's two arrows, usually only one is kept; the other is dropped.
- **wish**: the one direction a body's kept arrows add up to, if any.
- **claim**: every block a wish would move, and every cell they would land on.
- **contest**: two wishes claiming the same block or the same cell.
- **one motion**: wishes in the same direction that carry each other's blocks; they never contest.
- **victims**: the blocks a moving fusion block hits: the **near victim** it lands on, which is destroyed, and the **far victim** behind that one, which may change into a **product** by a **recipe**.


# The world

## The grid
The world is a square grid of cells, with a side of a power of two (see [Worlds](controls.md#worlds) for the sizes the game offers). It wraps around: a line that leaves one edge comes back in at the opposite one, so the surface of the world is a torus. Two blocks never share a cell.

A world may have a **border**: a band of border blocks ` # ` along the seam where it wraps, one block wide on each side of the seam, so two blocks wide in all. Nothing crosses the band.
> the world does not show its state beyond the border

## Time
The world advances in ticks. Every block decides what it wants from the snapshot, and then everything happens at once: the order in which the blocks are looked at never matters.

The player is no part of a tick: the player's moves happen between ticks, as often as the player acts. The player also chooses how often ticks come (every 10 s, 200 ms or 50 ms), but the world never stops while the player can act in it. Only the menu and rewinding freeze both.

## Principles
The rules follow from these principles:
- **Only the grid matters.** Blocks carry no hidden state: what a world does next follows from its cells alone. The one exception is the player's grab, which belongs to the player, not to the world.
- **No order and no direction.** Nothing is ever processed in a particular order, and no direction is special. Rotating or mirroring a world rotates or mirrors everything it does, so a machine works the same whichever way it is built.
- **Symmetric conflicts stall.** A perfectly symmetric conflict has no fair winner, so nothing in it moves. This follows from the principle above.


# Block properties

Blocks share **properties** (also called tags), which the rules refer to by name. A property never tells everything about a block: most blocks also have rules of their own.

| block | weight | movable | fusible | bondable | warpable | corrodible | active |
|---|---|---|---|---|---|---|---|
| ` M ` | light | x | x | x | x | x | |
| ` N ` | light | x | x | x | x | x | x |
| ` P ` | heavy | x | x | x | x | x | x |
| ` G ` | light | x | x | x | x | | |
| ` W ` | light | x | x | | | | |
| ` B ` | light | x | x | x | x | x | |
| ` F ` | heavy | x | | x | | | |
| ` S ` | heavy | | x | | | | |
| ` C ` | light | x | x | | x | | x |
| ` # ` | weightless | | | | | | |
| ` @ ` | weightless | x | | | x | | x |

## Weight
Every block is *light*, *heavy* or *weightless*. To compare two costs, the *heavy* blocks of each are counted first, and only if both have as many do the *light* blocks decide. *Weightless* blocks are never counted. So a single *heavy* block weighs more than any number of *light* ones.

A *weightless* block can still decide a contest by standing in the way.
> for example: ` P @ N . P ` -> ` P @ . N P `
> but without the player in the way ` N ` does not move: ` P . N . P ` -> ` . P N P . `

## Movable
The world can carry the block. A block that is not *movable* stops every step that would carry it. The player can push any block, *movable* or not, but can only grab and pull a *movable* one.

## Fusible
A fusion block can destroy or change the block. A fusion block carries a block that is not *fusible* instead, if that block is *movable*; if it is not, the fusion block is stopped.

## Bondable
The block bonds to a bonding block next to it in real space.

## Warpable
The block's own space skips warp space: it looks across a corridor, and moves across it in one move. A block that is not *warpable* moves through warp space cell by cell, and can stop in it.

## Corrodible
Corrosion spreads into the block. A block that is not *corrodible* is safe next to corrosion, and stops it from spreading further.

## Active
The block acts on its own: every change in the world starts at an *active* block. No rule depends on this property; it helps when reading a world, since blocks that are not *active* never change by themselves.
