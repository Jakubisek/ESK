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
| ` W ` | warp | compresses space for *warpable* blocks next to it (see section **Warp space**) |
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

| block property | what it does |
|---|---|
| *movable* | can be moved by force blocks (and the player) |
| *bondable* | sticks to bonding blocks (but not to other *bondable* blocks) |
| *fusible* | fusion can transform or destroy it (see section **Fusion**) |
| *warpable* | the block is affected by warp blocks (see section **Warp space**) |
| *corrodible* | corrosion is able to spread to it () |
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

On top of properties, blocks can also be either *light*, *heavy*, or have no weight at all. Intuitively, weight defines how willing a block (or a bonded structure of block) is to move under applied force. When two block want to move at once, who moves and who stays is decided by their weight.
> so in this situation ` N . P ` because ` N ` is light it moves, ` P ` stays
Weight is added along lines of blocks or for all blocks in a bonded structure.


