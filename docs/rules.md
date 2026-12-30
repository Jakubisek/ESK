# ESK Rules

These are all the rules of ESK, exactly as the game follows them: what the blocks are, how they move and how they act on each other. Unlike the [basics](basics.md), this document is not meant to be read in full: it documents every interaction in detail, for reference and to clarify specific scenarios.

Examples write every block as its [letter](basics.md#the-blocks), one per cell, with ` . ` for an empty cell:
` P . N ` -> ` P N . ` shows a world before and after one tick. The examples are never shifted: the cells of both states line up.

## Contents
- [Terms](#terms)
- [The world](#the-world)
- [Block properties](#block-properties)
- [Bodies](#bodies)
- [Steps](#steps)
- [Forces](#forces)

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
- **action**: one move of the player between ticks, alone or with a block it pushes or pulls.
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
> the game does not show what lies beyond the border

## Time
The world changes in two ways:
- **ticks**: every block decides what it wants from the snapshot, and then everything happens at once, as the rest of these rules describe. The player takes part as a block: it stands in the way, and it can be carried, but it never moves on its own in a tick.
- **actions**: the player's own moves, between ticks, as often as the player acts. An action moves only the player and the block it pushes or pulls, with what that causes directly (a fusion, a generator's new matter); nothing else acts during it.

The player also chooses how often ticks come (every 10 s, 200 ms or 50 ms), but the world never stops while the player can act in it. Only the menu and rewinding freeze both.

## Principles
The rules follow from these principles:
- **Only the grid matters.** Blocks carry no hidden state: what a world does next follows from its cells alone. The one exception is the player's grab, which belongs to the player, not to the world.
- **No block goes first, and no direction is special.** A tick goes through its phases in a fixed order, and each phase looks at every block, but it treats them all alike: whatever order the blocks are looked at in, the result is the same. Rotating or mirroring a world rotates or mirrors everything it does, so a machine works the same whichever way it is built.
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

A *weightless* block adds nothing to a cost, but it still takes up its cell, so it can stand in the way, in one of two ways:

| what is blocked | blocked | resolution without ` @ ` in the way |
|---|---|---|
| step | ` S N N @ S ` is stable | ` S N N . S ` -> ` S N . N S ` |
| interaction | ` P @ N ` is stable | ` P . N ` -> ` P N . ` |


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


# Bodies

A bonding block ` B ` bonds to every *bondable* block next to it in real space, other bonding blocks included. No other blocks ever bond to each other directly: two blocks of matter that touch only belong together through a bonding block.

Bonds are found anew from the snapshot every tick, and nothing remembers them between ticks: blocks that end up next to each other in real space are bonded in the next tick, and blocks that end up apart are not.

A body always takes one step as a whole: the forces of all its force blocks count for the body together (see [Forces](#forces)), and anything that stops one of its blocks stops all of them.

```
S N N    ->    S N . N
. M B          . . M B
```

The right ` N `, the ` B ` and the ` M ` belong to one body. Its step to the left would carry the ` S `, so only the step to the right is possible, and the whole body takes it.

Warp space can tear a body apart. A *warpable* block of a moving body whose next cell lies across a corridor jumps it, while the rest of the body moves one cell: its bonds cannot follow, so it leaves the body. Blocks that are not *warpable* step into the corridor with their body.

| start | what happens | end |
|---|---|---|
| ` S N N B B . W ` | the front ` B ` jumps, carrying the ` W ` | ` S N . N B . B W ` |


# Steps

A step moves a body one move in one direction. What moves, where to, and what it costs follows from the body and the snapshot:
1. Every block of the body moves to its next cell in that direction.
2. A moving block whose next cell holds a block that is not moving yet carries that block, and the carried block moves too, together with its whole body. Every block that moves this way carries in turn, each looking at its own next cell, until no moving block has anything more to carry.
3. A moving fusion block carries only blocks that are not *fusible*. A *fusible* block in its next cell is its **near victim** instead, and the block right behind that one (in real space) its **far victim**: the step carries nothing further there (see **Fusion**).

A step is **impossible** if it would carry a block that is not *movable*, or if two moving blocks would land in the same cell. Since a fusion block carries what it cannot destroy, a fusion block facing the border ` # ` cannot step.

The **cost** of a step counts every block that moves, and every victim of a moving fusion block that is *fusible* and not moving itself, each by its [weight](#weight).

| start | what happens | end |
|---|---|---|
| ` S N N M M . ` | the right ` N ` carries both ` M ` | ` S N . N M M ` |
| ` S N N M M S ` | both steps would carry an ` S ` | ` S N N M M S ` |
| ` S N N F F M ` | the front ` F ` destroys the ` M ` | ` S N . N F F ` |
| ` S N N F M M ` | destroys one ` M `, turns the other into ` N ` | ` S N . N F N ` |

**Bonded first, then fusion.** A step that is impossible with all its bonds intact is tried once more, with every fusion block ignoring its bond to a bonding block right in front of it, in the direction of the step. That bonding block becomes the fusion block's near victim. Bonds behind and beside a fusion block always hold.

| start | what happens | end |
|---|---|---|
| ` S P P F B B S ` | the ` F ` cuts its bond and fuses the ` B B ` | ` S P . P F S S ` |


# Forces

The positive force block ` P ` and the negative force block ` N ` are the only blocks that move on their own. They do it by **interactions**, in pairs.

## Interactions
Two force blocks interact if one sees the other, or sees an empty cell beyond which it sees the other (each in its own space):
- two of the same kind that see each other **repel**: each wants to step away from the other;
- two of opposite kinds with exactly one empty cell between them **attract**: each wants to step towards the other.

Opposite kinds that see each other do not interact at all: attraction ends as soon as the two have pulled together. Force blocks see across corridors like any *warpable* block, so a corridor between two of them does not count as a cell.

| start | what happens | end |
|---|---|---|
| ` . P P . ` | they repel | ` P . . P ` |
| ` P . N ` | they attract | ` P N . ` |
| ` P N ` | they see each other: no interaction | ` P N ` |

If the cell between them is warp space, the two also see each other, and do not attract:

```
P . N    ->    P . N
. W .          . W .
```

Force blocks of the same body interact as well: what that does is described under [Wishes](#wishes).

## Keeping arrows
Each side of an interaction gets an **arrow**: the direction it wants to step in. Which arrows count is decided by the two sides' steps, the steps of their bodies in the arrows' directions:
- a side whose step is impossible never keeps its arrow;
- otherwise, the side whose step is cheaper keeps its arrow, and the other side drops it (a side keeps it too when the other side's step is impossible);
- if both steps cost the same, both sides keep their arrows in a repulsion; in an attraction, only the side of the lighter kind keeps it: the ` N `.

A kept arrow weighs as much as the other side's step costs: pulling a heavy partner towards you is hard, so stepping to it pulls hard. If the other side's step is impossible, the arrow outweighs every arrow that is not like it.

| start | what happens | end |
|---|---|---|
| ` P . N ` | the ` N `'s step is cheaper: only it moves | ` P N . ` |
| ` . P P M M ` | the left step is cheaper: only it happens | ` P . P M M ` |
| ` S N N . ` | the left step is impossible: the right one keeps | ` S N . N ` |

## Wishes
A body's kept arrows add up to its **wish**, the one direction it steps in, if any:
1. The weights of all its kept arrows are added up per direction.
2. On each axis, the two opposite directions cancel out: what is left is the difference between them. Two arrows that outweigh everything cancel each other out on an axis too.
3. The axis with more left wins, in the direction that is left. If both axes have nothing left, or exactly as much, the body has no wish.

The body then wishes for its step in that direction. If that step is impossible, it has no wish.

| start | what happens | end |
|---|---|---|
| ` P . N N . ` | the left ` N ` is pulled left harder than pushed right | ` P N . . N ` |

**The partner comes instead.** If the side that kept an attraction's arrow ends up with no wish, because its arrows cancelled out, the arrow goes to its partner instead (if the partner's step is possible), weighing as much as the keeper's step costs. The partner's wish is then decided again, with that arrow added. This never happens between two force blocks of one body.

| start | what happens | end |
|---|---|---|
| ` P . N . P ` | the ` N ` is pulled both ways equally, so both ` P ` come to it | ` . P N P . ` |

```
. . P          . . .
. . .    ->    . . P
P . N          . P N
```

The ` N ` is pulled up and left equally, so it has no wish, and both ` P ` come to it.

**Why it works this way.** An interaction always moves something if either side can step: arrows exist to decide which side moves, not to cancel each other out.
- Two blocks that repel want to move apart, and never into each other, so both may move. Cost decides which one does; only on a tie, where nothing can decide, do both.
- Two blocks that attract both want the one cell between them, so only one may move. Cost decides which; on a tie, the ` N `: an attraction is never symmetric, since its two blocks are of different kinds. If the side chosen ends up with no wish, the partner comes instead.

So an interaction stalls only if neither side can step. Inside one body, both sides' steps are steps of that same body, which changes how the two kinds of interaction end:
- an attraction keeps only one arrow, even on a tie, so the body walks;
- a repulsion keeps both arrows on a tie, which cancel out, so the body stalls until something makes one of its steps cheaper or impossible.

```
. P . N    ->    P . N .
. B B B          B B B .
```

The ` N ` keeps its arrow and the whole body steps left, and again every tick after. The partner never comes instead within a body: its step would be the same body stepping the other way.
