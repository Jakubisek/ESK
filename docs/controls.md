# ESK Controls

## In-game actions:
| key | action |
|---|---|
| `W A S D` or the arrows | move: step, push a block, or pull the block you are grabbing |
| `1 2 3` or the mouse wheel | set delay between ticks: slow (10 s), normal (200 ms), fast (50 ms) |
| `F` | skip to the next tick as fast as possible, but keep 50 ms of delay  |
| `C` | centre the world view |
| `Esc` | open the menu and freeze the world  |
| `Space` | open rewind (see below) |
| `Ctrl+S` | save currently played world |
| `Ctrl+C` | save and quit ESK |

> while in the menus, the actions differ per menu and selection in it
> recognized inputs are either specified at the bottom or top for rewind menu

## In-game view:
| key | shows |
|---|---|
| `Tab` | status lines (cycle): info, info extended with statistics, none (hidden) |
| `L` | legends (cycle): only recipes, only blocks, both, none (use PgUp and PgDn to scroll) |
| `I` | label view (toggle): every block's letter on its colour, the block you hold marked |

---

# Moving

While in the game, you control the player tile shown as ` @ `.
Use `W A S D` or the arrow keys to attempt a step in the respective direction.
Stepping into any tile will **push it**, but only if the tile behind it is free.

When your step succeeds, the tile is pushed in the same direction, while the player tile
takes its previous position. A step will fail if you attempt to push 2 or more blocks at once,
when that happens you will **grab** the block you are pushing into. The next move will **pulls** it
with you, again in the same direction you moved.
> the above is only true if warp space is ignored, for more info check the full rules

To visually verify if a block is grabbed, toggle label view with `I`, a grabbed block will
be shown as white as long as the grab lasts.

# Main menu

Accessed by pressing `Esc` from a loaded world.

- **continue**: return back to the world
- **rewind world**: the same as pressing `Space` in game
- **upgrades**: spend score, only in freeplay and survival (section **Game modes and score**)
- **new world**: create a new world (see section **Worlds**)
- **load world**: the worlds next to the game (only `*.eskw` or `*.txt` files)
- **export as text**: the world's blocks as a text file (section **Worlds**)
- **export proof**: the world's proof as a proof file (section **Rewinding**)
- **help**: this help; left and right switch its three parts
- **save and quit**: same as pressing `Ctrl+C` in game


# Worlds

Worlds are kept next to the game executable: world saves end in `*.eskw`.
The game treats `world.eskw` as the default world file and will load it automatically,
and if there is no world named that, it offers to make it.
> you can force any world to be loaded on start by passing its path to the executable:
> `esk_base your_world.eskw`

Every world has a name matching its filename (to rename a world simply rename the file), there
are also other settings:
- **mode**:  freeplay, creative or survival (see below)
- **size**:  how many tiles the world should hold (always a square)
- **background**:  empty of matter, chosen tile fills the world
- **border**: on places a square wall of borders around the world

The surface of worlds is a torus, it wraps around horizontally and vertically. If anything
consistently moves in one direction it will eventually return to its starting location unless
the border is enabled.

The state of any world can be exported in text notation, and can be loaded back into ESK.
The format follows these rules:
- whitespace are ignored except newlines, those start new row of the world
- only other allowed symbols are: `. @ # M N P G W F B S C` (following tile notation)
- the world may only contain at most one `@` symbol

> a loaded `*.txt` files are treated as read only saving creates a new `.eskw` world
> the mode is forced into creative mode (see below)

# Game modes and score

## Freeplay
Every ` S ` (score block) destroyed, by you directly or by the world gives 1000 (or 1k) score.
Every matter a generator makes costs score, the exact cost grows with the count of blocks in
the world: 1 up to 50 blocks, 2 from 51, 3 from 101 and so on.
All the matter of one tick is paid together, or none of it is made. **The score starts at 1000**,
and the goal is reaching 1000k (or 1M) score.
> large numbers are shortened with the above units so for example 10000 would show as 10.00k

## Survival
Like freeplay but every step that actually changes your position costs 1 score.
Reaching a score of 0 loses the world, you cannot continue playing and you cannot save.
> but you can still rewind a lost world (see section **Rewinding and proofs** below).

## Creative
Score cannot be gained or spent, its per tick gain is still measured but a sum is not kept.
Additional generator **you** pull away from any block copies it, (at no cost of score).
> generators in machines (without player interaction) run the same as in freeplay or survival

## Spending score (upgrades)
| upgrade | what a level does |
|---|---|
| block capacity | 20 more blocks before matter gets more expensive to generate |
| score block reward (you) | 100 more for every score block **you destroy** |
| score block reward (machines) | 100 more for every score block **the world destroys** |
> the cost of upgrade grows with every level purchase, but at different rates

# Rewinding and proofs

Every world internally keeps its **proof**. It described the worlds starting configuration
and everything that happened in it from there in chronological order. This information can
be used to reconstruct any point in the past from the start of the world to the present.

Pressing `Space` in the game stops the word and enters rewinding, simply put you can undo
your actions together with everything else that happened in the world.

| key | action |
|---|---|
| left, right arrow keys (or `A`, `D`) | a step back, forth |
| up, down (`W`, `S`) | 100 steps |
| the mouse wheel | 10 steps |
| `Home`, `End` | jump to the very start, resp. the present |
| `Enter` | play on from the state shown |
| `Esc` or `Space` | return back to the present (as if rewind did not happen) |

Returning and playing from a past state starts a new branch, and the world you rewound from
is kept, pressing `Ctrl+R` jump from to its end (and back again).
> at most only two branches are kept: the current working one and the one in the `.eskw` file