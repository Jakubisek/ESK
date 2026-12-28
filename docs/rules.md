# ESK Rules (short version)

This is version of rules does not cover all interaction, it is deliberately shortened to be useful for understanding the core mechanics.

The world is a grid of cells, either empty or holding exactly one block. It is processed in **ticks**: in a tick every block decides what it wants from the world as it was, and then everything happens at once. Every interaction is the same regardless of orientation rotation or mirroring as long as the block that take part are the same.

When addressing **neighbors** of a block, it means only the cells up, down, left and right of it, never the diagonals. Saying a block is **next to** another block means they are neighbors.


# The blocks

Block properties (or tags) are always marked in *italic*, see section **Block properties** below.

| letter | block | what it does |
|---|---|---|
| ` M ` | matter | does nothing on its own |
| ` N ` | negative force | pushes away an ` N ` it touches, pulls a ` P ` across one empty cell |
| ` P ` | positive force | pushes away a ` P ` it touches, pulls an ` N ` across one empty cell |
| ` G ` | generator | creates new matter when it is pulled away from matter |
| ` W ` | warp | compresses space for *warpable* blocks next to it (see section **Warp**) |
| ` B ` | bonding | sticks to any of its *bondable* neighbors forming one solid body |
| ` F ` | fusion | destroys or merges whatever *fusible* block it is pushed into |
| ` S ` | score | gives score whenever it is destroyed by ` F ` |
| ` C ` | corrosion | converts its *corrodible* neighbor into corrosion  |
| ` # ` | border | the edge of the world: nothing moves it |
| ` @ ` | player (you) | you can move this block freely between ticks |
> in the text notation, empty tiles are denoted as dots: ` . ` (because spaces are ignored)
> the world does not ever render empty cells with any symbols even in the label view

## Block properties
They are behaviors multiple blocks share, this is denoted by a certain property which informs block interactions. But block is more then just its properties, knowing the all its properties does not tell you everything about a block.
> all the properties of all blocks are shown in legend view (press `L` twice in-game)

| block property | what it does |
|---|---|
| *movable* | can be moved by force blocks (and the player) |
| *bondable* | sticks to bonding blocks (but not to other *bondable* blocks) |
| *fusible* | fusion can transform or destroy it (see section **Fusion**) |
| *warpable* | the block is affected by warp blocks (see section **Warp**) |
| *corrodible* | corrosion is able to spread to it (when next to each other) |
| *active* | this block may act on its own and affect other block |
> you can push even those blocks that are not movable, but always one at a time 

## Forces
Force blocks are the only blocks that move on their own. Two touching blocks of the same sign repel. Those with opposite sign attract, so a `P` and an `N` with one empty cell between them pull together. What moves and what doesn't is among other things informed by weight (see below).
> note that attraction stops applying force immediately after the blocks pull together

A player can overpower the force that force block apply when it moves, so you can push two force of matching signs together. But that only works until the world steps one tick forward, then a force block can move you too. 

## Weight
| weight | the blocks that have it |
|---|---|
| *light* | ` M ` ` N ` ` G ` ` W ` ` B ` ` C ` |
| *heavy* | ` P ` ` F ` ` S ` |
| no weight (weightless) | ` @ ` |
> since the border does not move under any circumstances, its weight is not defined

On top of properties, blocks can also be either *light*, *heavy*, or have no weight at all. Weight informs how willing a block (or a bonded structure of block) is to move under applied forces.
> so in this situation: ` N . P ` because ` N ` is light it moves, ` P ` stays
Weight is added along moving lines of blocks or for all blocks in a bonded structure, it is this sum that influences which side moves. For repulsion (of a single force block pair), if both sides weigh the same they both move, of not only the lighter moves. Here are some examples:
| start | end | explanation
|---|---|---|
| ` . P P . `   -> |  ` P . . P ` | their weight is the same, both move |
| ` . . P P M ` -> | ` . P . P M ` | the right side weighs more so it stays | 
| ` . M P P F ` -> | ` . P . P F ` | right side still still weighs more since ` M ` is *light* | 
> a single *heavy* block weights more then **any number** of *light* blocks

Weight is not always sufficient to decide in this scenario:
` P . N . P ` -> ` . P N P . `
The ` N ` wants to move both left and right equally, so the forces cancel, since ` N ` remains still, the two ` P ` on the side move since they are still take part in attraction. The situation works exactly the same with signs reversed:
` N . P . N ` -> ` N . P . N `
> blocks that are not movable stay where they are: ` S N N S ` is stable 


# Generating matter

Generators ` G ` can duplicate matter at the cost of score. When a generator moves directly away from a matter block that stays put, it leaves new matter in the empty cell it left:
` @ G M ` -> grab ` G ` by moving right, then move left ->  ` @ G M M `
> you can repeat this from the end state again to create a third ` M `

You grab a block if you attempt to push it and that push fails, in this scenario the push fails because it would move two blocks at once.
**You can only ever push one block at a time** otherwise the push will fail and you will grab the block you are touching, it moves with you for the next move. 


# Fusion

A fusion block never pushes what it can destroy. When it is moved into a block, that block is destroyed, and the block behind it may turn into something new by a **recipe**, for example two matter make a positive force block:
` @ F M M ` -> move right -> ` . @ F N `
> the full list of all recipes can be viewed in-game by pressing `L`


# Bonded structures

A bonding block ` B ` sticks to every *bondable* block next to it. The joined blocks form a **body**, it moves as one: the forces of all its force blocks add up. A body with a ` P ` and an ` N ` inside it pulling at each other continues moving:
```
 . . . . .
 . N . P .
 . B B B .
 . . . . .
```
> it will moving right, if ` N ` and ` P ` are swapped it move left


# Corrosion

At the end of every tick, *corrodible* block next to corrosion ` C ` turns into corrosion. It spreads one cell per tick, and anything block that is not *corrodible* stops its spread (it does not spread through block)

# Warp

> this section skips a lot of complex interactions of ` W ` with other blocks 
> check the full rules if you want to learn the details

The empty cells next to a warp block are **warp space**: for a moving *warpable* block it is as if they did not exist, so it crosses a whole corridor of them in one step. Blocks that are not *warpable* ignore warp space completely and move through it cell by cell. Since the player tile ` @ ` is *warpable*, you can use long lines of warp blocks to cover long distances instantly.
> trying to push *warpable* blocks next to warp will not work, for fusion **push ` W ` instead**