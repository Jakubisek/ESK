# ESK Rules

These are all the rules of ESK, exactly as the game follows them: what the blocks are, how they move and how they act on each other. Unlike the [basics](basics.md), this document is not meant to be read in full. It documents every interaction in detail, for reference and to clarify specific scenarios.

Examples write every block as its [letter](basics.md#the-blocks), one per cell, with ` . ` for an empty cell:
` P . N ` -> ` P N . ` shows a world before and after one tick. The examples are never shifted: the cells of both states line up.

## Contents
- [Terms](#terms)
- [The world](#the-world)
- [Block properties](#block-properties)
- [Bodies](#bodies)
- [Steps](#steps)
- [Forces](#forces)
- [A tick](#a-tick)
- [The blocks](#the-blocks)
- [The player](#the-player)
- [Good to know](#good-to-know)

---


# Terms

Every term below is used in exactly this sense throughout the rules.

## Cells and blocks
- **cell**: one square of the world's grid. A cell is **empty**, or it holds exactly one block.
- **block**: anything a cell can hold. The player ` @ ` and the border ` # ` are blocks too.
- **line**: cells in a straight row or column, followed in one of the four **directions**: up, down, left or right.

## Space
- **real neighbourhood**: the four cells directly up, down, left and right of a cell, never the diagonals. It is what the screen shows: two blocks are **next to each other in real space** when they are in each other's real neighbourhood.
- **warp space**: every empty cell in the real neighbourhood of a warp block ` W `. A cell that holds a block is never warp space.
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
| ` # ` | undefined | | | | | | |
| ` @ ` | weightless | x | | | x | | x |

## Weight
Every block that can count in a cost is *light*, *heavy* or *weightless*. A block that never can, being neither *movable* nor *fusible*, has no weight at all: its weight is undefined. To compare two costs, the *heavy* blocks of each are counted first, and only if both have as many do the *light* blocks decide. *Weightless* blocks are never counted. So a single *heavy* block weighs more than any number of *light* ones.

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
3. A moving fusion block carries only blocks that are not *fusible*. A *fusible* block in its next cell is its **near victim** instead, and the block right behind that one (in real space) its **far victim**: the step carries nothing further there (see [Fusion](#fusion)).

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


# A tick

A tick goes through these phases, in this order:
1. **Wishes**: every body works out its wish (see [Forces](#forces)).
2. **[Contests](#contests)**: wishes that get in each other's way are decided, and the ones that fail do nothing this tick.
3. **[Moving](#moving)**: every wish left takes its step, in two stages, and the fusion blocks that moved [fuse](#fusion).
4. **[Generators](#generators)**: generators that moved away from matter leave new matter behind.
5. **[Corrosion](#corrosion)**: corrosion spreads by one cell.

Everything, warp space included, is decided from the snapshot, with two exceptions: fusion finds its victims after the first stage of moving, and corrosion looks at the world after moving and generators.

## Claims
A wish **claims** every block its step would move, and every cell those blocks would land on. Two checks decide which wishes fail, both from the claims of all wishes: rigid rows first, then contests.

## Rigid rows
A wish fails if its step would carry a block whose body wishes for a different direction: no body is ever carried against its own wish, however much the wish carrying it costs. A wish that fails this way claims nothing, so it never stands in the way of another wish.

```
. . . .          . . . P
S N N P    ->    S N N .
. . . P          . . . P
. . . S          . . . S
```

The right ` N ` would carry the ` P ` next to it, but that ` P ` wishes up, away from the lower ` P `: the ` N ` fails, and the ` P ` steps up.

## One motion
Two wishes in the same direction, one of which would carry a block of the other's body, are **one motion**: they move the same blocks the same way, so they never contest each other.

| start | what happens | end |
|---|---|---|
| ` S N N N . ` | the middle ` N ` carries the right one, which wishes right too | ` S N . N N ` |

## Contests
Two wishes that claim the same block or the same cell, and are not one motion, **contest** each other. The most expensive wish wins: a wish fails if any wish it contests costs as much or more. So on a tie, both fail.

| start | what happens | end |
|---|---|---|
| ` S N N . P P S ` | the left ` P `'s step costs more: it wins the cell | ` S N N P . P S ` |
| ` S N N . N N S ` | both steps cost the same: both fail | ` S N N . N N S ` |

All contests are decided at once: a wish that loses a contest still makes every cheaper wish it contests fail.

## Moving
The wishes that won move in two stages:
1. every wish whose step moves no fusion block, unless it is one motion with a wish whose step does;
2. all the others, after which every fusion block that moved [fuses](#fusion).

Within a stage, everything moves at once. The stages matter only for fusion: a fusion block's victims are the blocks in front of it after the first stage, so a victim that moves away in the first stage escapes.

```
S N N F N    ->    S N . N F
. . . . .          . . . . N
. . . . P          . . . . P
```

The right ` N ` steps down to the ` P ` in the first stage, so the ` F ` lands on an empty cell and destroys nothing.

## Fusion
Every fusion block that moved in the second stage fuses with its victims, as they are after its move: the *fusible* block in the cell it landed on, if any, is its near victim, and the *fusible* block behind that one (in real space) its far victim.
- Every near victim is destroyed.
- A far victim changes into the product of the recipe for the two victims, if there is one, and if no other fusion block has it as a victim too.
- A fusion block whose near victim was a ` C ` turns into an ` S `.
- An ` S ` that is destroyed or changed gives score (see [Game modes and score](controls.md#game-modes-and-score)).

| start | what happens | end |
|---|---|---|
| ` S N N F C . ` | the ` F ` destroys the ` C ` and turns into an ` S ` | ` S N . N S . ` |

```
S N N F M M M F N N S    ->    S N . N F M F N . N S
```

The middle ` M ` is the far victim of both ` F `, so it stays an ` M `.

The recipes work either way round, so ` M ` and ` N ` make a ` P ` whichever of them is the near victim:

| victims | product |
|---|---|
| ` M ` and ` M ` | ` N ` |
| ` M ` and ` N ` | ` P ` |
| ` M ` and ` P ` | ` N ` |
| ` P ` and ` N ` | ` G ` |
| ` G ` and ` G ` | ` W ` |
| ` W ` and ` N ` | ` B ` |
| ` W ` and ` P ` | ` F ` |
| ` B ` and ` B ` | ` S ` |
| ` S ` and ` S ` | ` C ` |
| ` G ` and ` C ` | ` W ` |

> this table is also one of the [legends](controls.md#in-game-view) of the in-game view

## Generators
A generator ` G ` that moves directly away from an ` M ` it sees (in its own space, so across a corridor too), while that ` M ` does not move, leaves a new ` M ` in the cell it left. It does not if:
- the generator is next to a warp block in real space: the cell it leaves becomes warp space, and it still sees the ` M ` across it;
- a block lands in that cell during the tick.

| start | what happens | end |
|---|---|---|
| ` M G B N . P ` | the body steps right, away from the left ` M ` | ` M M G B N P ` |

How the generator moves does not matter: it may step on its own body's wish, or be carried. In some game modes, every new ` M ` costs score: all the new matter of a tick is paid for together, or none of it appears (see [Game modes and score](controls.md#game-modes-and-score)).

A generator looks at its ` M ` in the snapshot, so it leaves a new ` M ` even if fusion destroys or changes that ` M ` in the same tick. The new ` M ` appears only after fusion, so it is never a victim in the tick it appears.

```
P . N B G M F N N S    ->    P N B G M F N . N S
```

The ` F ` destroys the ` M ` the ` G ` moves away from, but the ` G ` still leaves a new one, which the ` F ` does not fuse.

## Corrosion
Last, corrosion spreads, in the world as it is after moving and generators: every *corrodible* block that sees a ` C ` (in its own space) turns into a ` C `. They all turn at once, so a block that has just turned spreads nothing until the next tick.

| start | what happens | end |
|---|---|---|
| ` S N N . C ` | the ` N ` lands next to the ` C `, and turns in the same tick | ` S N . C C ` |

```
M . C    ->    C . C
. W .          . W .
```

The ` M ` sees the ` C ` across the warp space between them.


# The blocks

Every block in short: what it does, which of its properties matter most, and where its rules are. The properties of every block are in the [table](#block-properties) above.

## Matter block ` M `
Does nothing on its own. It is the raw material of the world: generators copy it, and fusion turns it into other blocks (see [Fusion](#fusion)). Matter has every property but *active*, so anything that moves, bonds, fuses or corrodes blocks can act on it.

## Force blocks (` N ` and ` P `)
The only blocks in the world that move on their own: they repel blocks of their own kind and attract the other kind (see [Forces](#forces)). The negative ` N ` and the positive ` P ` differ only in their kind and weight: the ` N ` is *light* and the ` P ` *heavy*.

## Generator block ` G `
Leaves a new ` M ` behind when it moves directly away from one (see [Generators](#generators)). It is not *active*: it moves only when it is carried, as part of a moving body, or by the player. It is not *corrodible*, so it stops corrosion.

## Warp block ` W `
Turns every empty cell next to it in real space into warp space, which *warpable* blocks skip (see [Terms](#space)). Warp space is part of the world like any cell, so it moves with its warp block, and a block that stands in it makes that cell ordinary again.

A warp block is not *warpable* itself, and it is neither *bondable* nor *active*: it only moves when it is carried, and it never belongs to a bonded body.

A corridor can lead all the way around the world, back to the block looking along it. That block then sees nothing in that direction, and cannot step in it.

## Bonding block ` B `
Bonds to every *bondable* block next to it in real space, other bonding blocks included, which makes bodies (see [Bodies](#bodies)). It is *warpable*, so warp space can tear it from its body. A fusion block can cut its bond to a bonding block in front of it (see [Steps](#steps)).

## Fusion block ` F `
Destroys its near victim, and may change its far victim by a recipe (see [Fusion](#fusion)). Like a generator, it is not *active*, so it moves only when it is carried, as part of a moving body, or by the player. It is not *fusible*, so a fusion block carries another fusion block instead of fusing it, and it is not *warpable*, so it moves through warp space cell by cell. A fusion block whose near victim is a ` C ` turns into an ` S `.

## Score block ` S `
Gives score when fusion destroys or changes it (see [Game modes and score](controls.md#game-modes-and-score)). It is not *movable*, so it stops every step that would carry it: the examples use it as a wall. Only fusion and the player can change where it stands or what it is.

## Corrosion block ` C `
Spreads into every *corrodible* block it sees (see [Corrosion](#corrosion)). It is *active*, since it changes the world on its own, but it never moves on its own.

## Border block ` # `
The edge of a world with a border: nothing moves, changes or crosses it (see [The grid](#the-grid)). It has no properties, so it stops every step and every fusion block that runs into it.
> since it never moves and cannot take part in fusion, its weight is not defined

## Player block ` @ `
The player's own block, which moves only by the player's actions, between ticks. In a tick, it is an ordinary block: *movable*, so the world can carry it, and *warpable*, but *weightless*, so it never makes a step cost more. It is not *fusible*, so a fusion block carries the player instead of destroying it.

| start | what happens | end |
|---|---|---|
| ` S N N F @ . ` | the ` F ` carries the ` @ ` | ` S N . N F @ ` |


# The player

The player acts between ticks: every move key pressed is one action, in its direction (see [Moving](controls.md#moving)). An action moves the player at most one move, and at most one other block with it.

## Moving and pushing
An action looks at the player's next cell, in the player's own space: the player is *warpable*, so it looks across a corridor, and moves across it in one move.
- If the next cell is empty, the player moves there.
- If it holds a block, the player pushes that block: the block moves to its own next cell, which must be empty, and the player takes its place. So a push never moves more than one block.
- A fusion block pushed onto a *fusible* block fuses with it instead, as in a tick: that block is its near victim, and the block behind it its far victim (see [Fusion](#fusion)).

A push ignores bonds and weight, and it can move any block, *movable* or not, out of its body too. Since the border is two blocks wide, a push into it always fails.

| start | what happens | end |
|---|---|---|
| ` @ M . ` | moving right pushes the ` M ` | ` . @ M ` |
| ` @ S . ` | a block that is not *movable* is pushed too | ` . @ S ` |
| ` @ F M M ` | the ` F ` fuses as in a tick | ` . @ F N ` |

```
@ . M .    ->    . . @ M
. W . .          . W . .
```

The player sees the ` M ` across the warp space, pushes it, and takes its place.

## Grabbing
A push that fails **grabs** the block instead, if that block is *movable* and next to the player in real space. Nothing moves: the grab only decides what the next action does.

| start | what happens | end |
|---|---|---|
| ` @ M M . ` | the push would move two blocks: it fails, and grabs the first ` M ` | ` @ M M . ` |

The grab ends with the next action, whatever that action does. In a tick, it also ends if the player or the grabbed block moves, or if the grabbed block changes.

## Pulling
While the player grabs a block, an action in any direction but towards it is a **pull**: the player and the grabbed block both move one real cell in that direction. An action towards the block tries the push again. A pull needs:
- the player's next cell in real space to be empty;
- the block's next cell in real space to be empty, or to be the cell the player leaves.

If either cell is not, nothing happens, though the grab still ends. If the player's next cell lies across a corridor, the pull breaks: the action is an ordinary move or push instead. Like a push, a pull ignores bonds and weight.

| start | what happens | end |
|---|---|---|
| ` . @ M M ` | with the first ` M ` grabbed, moving left pulls it | ` @ M . M ` |

```
@ M S    ->    . . S
. . .          @ M .
```

With the ` M ` grabbed, the player moves down, and the ` M ` moves down with it.

**The pull exception.** A pulled block always moves one real cell, even a *warpable* one.

```
S M @ .    ->    S . M @
. . W .          . . W .
```

With the ` M ` grabbed, the player moves right, and the ` M ` lands next to the ` W `, in a cell it would otherwise skip.

## Pulling a generator
A generator pulled directly away from an ` M ` it sees leaves a new ` M ` behind, under the same conditions as in a tick, and at the same price in score (see [Generators](#generators)).

| start | what happens | end |
|---|---|---|
| ` . @ G M ` | with the ` G ` grabbed, moving left pulls it away from the ` M ` | ` @ G M M ` |

In creative mode, a pulled generator copies whatever block it sees behind it, under the same conditions, except the player and the border, and at no cost (see [Creative](controls.md#creative)).


# Good to know

Nothing in this section is a new rule: it collects consequences of the rules above that are easy to miss.

## Reactive units
A body with two force blocks of the same kind that see each other does nothing on its own: both of its steps cost the same, so both arrows are kept, and they cancel out (see [Wishes](#wishes)). But as soon as something makes one of the two steps cost more, or makes it impossible, only the other side keeps its arrow, and the body steps away. One cell further on, it stalls again, unless whatever it reacted to follows it.

```
S B B .    ->    S . B B
. N N .          . . N N
```

The left step would carry the ` S `, so the body steps right, away from it.

With two such pairs, a body reacts on both axes:

```
. . . S .          . . . S .          . . . S .
. . B N .          . . . . .          . . . . .
. B B N .    ->    . . B N .    ->    . . . B N
. N N . .          . B B N .          . . B B N
S . . . .          S N N . .          S . N N .
```

What the body reacts to does not have to touch its force blocks: anything that makes a step cost more counts, however far along the body it is.

```
M M B . .    ->    M . M B .
. . B . .          . . . B .
. . B . .          . . . B .
. . B B .          . . . B B
. . N N .          . . . N N
```

The left step would carry the loose ` M ` at the tip of the arm, so it costs more, and the body steps right.


## Oscillators
An **oscillator** is a group of blocks that cycles through a finite set of states forever, where this number of states is its **period**. The simplest one has a period of two ticks:

` P N . P `   ->   ` P . N P `   ->   ` P N . P `

It works because the ` N ` is always pulled to the ` P ` it does not touch.

Oscillators of every period exist in ESK, but designing and constructing them is left as an exercise for the player.
