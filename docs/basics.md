# ESK Basics

This version of the [rules](rules.md) does not cover every interaction: it is deliberately shortened, to help with understanding the core mechanics.

The world is a grid of cells, either empty or holding exactly one block. It is processed in **ticks**: in a tick every block decides what it wants from the world as it was, and then everything happens at once. Every interaction works the same regardless of orientation (rotation or mirroring), as long as the blocks that take part are the same.

The **neighbours** of a block are only the cells up, down, left and right of it, never the diagonals. Saying a block is **next to** another block means they are neighbours.


# The blocks

Block properties (or tags) are always marked in *italics*; see [Block properties](#block-properties) below.

| letter | block | what it does |
|---|---|---|
| ` M ` | matter | does nothing on its own |
| ` N ` | negative force | pushes away an ` N ` it touches, pulls a ` P ` across one empty cell |
| ` P ` | positive force | pushes away a ` P ` it touches, pulls an ` N ` across one empty cell |
| ` G ` | generator | creates new matter when it moves directly away from matter |
| ` W ` | warp | compresses space for *warpable* blocks next to it (see [Warp](#warp)) |
| ` B ` | bonding | sticks to any of its *bondable* neighbours, forming one solid body |
| ` F ` | fusion | destroys the *fusible* block it is pushed into, may change the one behind |
| ` S ` | score | gives score whenever fusion destroys or transforms it |
| ` C ` | corrosion | converts its *corrodible* neighbours into corrosion |
| ` # ` | border | the edge of the world: nothing moves it |
| ` @ ` | player (you) | you can move this block freely between ticks |
> in the text notation, empty cells are written as dots: ` . ` (because spaces are ignored)
> the game never draws empty cells with a symbol, not even in the label view

## Block properties
Properties are behaviours that several blocks share, and they shape how blocks interact. But a block is more than its properties: knowing all of them does not tell you everything about it.
> all the properties of all blocks are shown in the [legend view](controls.md#in-game-view) (press `L` twice in-game)

| block property | what it does |
|---|---|
| *movable* | can be moved by force blocks, and grabbed and pulled by the player |
| *bondable* | sticks to bonding blocks (but not to other *bondable* blocks) |
| *fusible* | fusion can transform or destroy it (see [Fusion](#fusion)) |
| *warpable* | the block is affected by warp blocks (see [Warp](#warp)) |
| *corrodible* | corrosion is able to spread to it (when next to each other) |
| *active* | this block may act on its own and affect other blocks |
> you can push even blocks that are not movable, but always only one at a time

## Forces
Force blocks are the only blocks that move on their own. Two touching blocks of the same sign repel. Those with opposite signs attract: a ` P ` and an ` N ` with one empty cell between them pull together. Which block moves depends, among other things, on weight (see [Weight](#weight)).
> note that attraction stops applying force immediately after the blocks pull together

The player can overpower force blocks when moving, so you can push two force blocks of the same sign together. But that only lasts until the world steps one tick forward: then a force block can move you too.

## Weight
| weight | the blocks that have it |
|---|---|
| *light* | ` M ` ` N ` ` G ` ` W ` ` B ` ` C ` |
| *heavy* | ` P ` ` F ` ` S ` |
| no weight (weightless) | ` @ ` |
> since the border does not move under any circumstances, its weight is not defined

On top of properties, blocks can also be either *light*, *heavy*, or have no weight at all. Weight decides how willing a block (or a bonded structure of blocks) is to move under applied forces.
> so in ` N . P `, the ` N ` moves because it is light, and the ` P ` stays

For repulsion (of a single pair of force blocks), if both sides weigh the same, they both move; if not, only the lighter one moves. Here are some examples:

| start | end | explanation |
|---|---|---|
| ` . P P . `   -> |  ` P . . P ` | their weight is the same, both move |
| ` . . P P M ` -> | ` . P . P M ` | the right side weighs more, so it stays |
| ` . M P P F ` -> | ` M P . P F ` | the right side still weighs more, since ` M ` is *light* |
> a single *heavy* block weighs more than **any number** of *light* blocks

Weight is not always sufficient to decide, for example in this scenario:
` P . N . P ` -> ` . P N P . `
The ` N ` is pulled left and right equally, so the forces cancel. Since the ` N ` stays still, the two ` P ` at the sides move instead, as they still take part in the attraction. The situation works exactly the same with the signs reversed:
` N . P . N ` -> ` . N P N . `
> blocks that are not movable stay where they are: ` S N N S ` is stable


# Generating matter

Generators ` G ` can duplicate matter at the cost of score. When a generator moves directly away from a matter block that stays put, it leaves new matter in the empty cell it left:
` . @ G M ` -> grab ` G ` by moving right, then move left -> ` @ G M M `
> you can repeat this from the end state again to create a third ` M `

You grab a block if you attempt to push it and that push fails; in this scenario the push fails because it would move two blocks at once.
**You can only ever push one block at a time**: otherwise the push fails and you grab the block you are touching (if it is *movable*), which then moves with you on your next move.


# Fusion

A fusion block never pushes what it can destroy. When it is moved into a block, that block is destroyed, and the block behind it may turn into something new by a **recipe**, for example two matter make a negative force block:
` @ F M M ` -> move right -> ` . @ F N `
> the full list of all recipes can be viewed in the [legend](controls.md#in-game-view) (press `L` in-game)


# Bonded structures

A bonding block ` B ` sticks to every *bondable* block next to it. The joined blocks form a **body**, which moves as one: the forces of all its force blocks add up. A body with a ` P ` and an ` N ` inside it pulling at each other keeps moving:
```
 . . . . .
 . N . P .
 . B B B .
 . . . . .
```
> it keeps moving right; with ` N ` and ` P ` swapped, it moves left

The players push and pull ignore bonds, so you can separate blocks as if they were never bonded.


# Corrosion

At the end of every tick, every *corrodible* block next to corrosion ` C ` turns into corrosion. It spreads one cell per tick, and any block that is not *corrodible* stops it (it does not spread through such blocks).


# Warp

> this section skips a lot of complex interactions of ` W ` with other blocks
> check the [rules](rules.md) if you want to learn the details

The empty cells next to a warp block are **warp space**: for a moving *warpable* block it is as if they did not exist, so it crosses a whole corridor of them in one step. Blocks that are not *warpable* ignore warp space completely and move through it cell by cell. Since the player tile ` @ ` is *warpable*, you can use long lines of warp blocks to cover long distances instantly.
> a *warpable* block is never pushed onto warp space: it jumps over it

A few tips for working with warp blocks:
- to get a *warpable* next to a ` W ` (for fusion, say), push ` W ` instead of the other block
- you can also pull any block next to ` W ` regardless if it is *warpable* or not 

Warp space can also tear apart bonds, in fact it is the only non-destructive way how to separate a body (without player involvement).
