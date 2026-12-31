# ESK Controls

## In-game actions
| key | action |
|---|---|
| `W A S D` or the arrows | move: step, push a block, or pull the block you are grabbing |
| `1 2 3` or the mouse wheel | set the delay between ticks: slow (10 s), normal (default: 200 ms), fast (50 ms); the mouse wheel goes one speed at a time |
| `F` | bring the next tick forward, but no sooner than 50 ms after the last one (if held, it runs at the fast speed) |
| `C` | centre the view on the player |
| `Esc` | open the menu and freeze the world |
| `Space` | open rewind (see [Rewinding and proofs](#rewinding-and-proofs)) |
| `Ctrl+R` | jump to the end of the branch you rewound from (see [below](#rewinding-and-proofs)) |
| `Ctrl+S` | save the world you play |
| `Ctrl+C` | save and quit ESK |

> in the menus, the keys depend on the menu and the selected row
> each menu lists its keys at the bottom (rewinding lists them at the top)

## In-game view
| key | shows |
|---|---|
| `Tab` | status lines (cycle): info, info extended with statistics, none (hidden) |
| `L` | legends (cycle): only recipes, only blocks, both, none (use PgUp and PgDn to scroll) |
| `I` | label view (toggle): every block's letter on its colour, the block you grab in the player's black on white |

---


# Moving

While in the game, you control the player, shown as ` @ `. Use `W A S D` or the arrow keys to attempt a step in the respective direction. Stepping into any block will **push it**, but only if the cell behind it is empty (drawn black, with no block in it).

When your step succeeds, the block is pushed in the same direction, while the player takes its place. You never push more than one block, so a step fails when the cell behind the block holds anything; when that happens you **grab** the block you are pushing into. Your next move in any other direction **pulls** it with you: it moves one cell in the same direction you moved, if that cell is empty (or it is the one you just left). Moving towards the block again only tries the push again.
> the above is only true away from [warp space](basics.md#warp) and [fusion](basics.md#fusion), for more info check the [rules](rules.md)

To visually verify if a block is grabbed, toggle label view with `I`: a grabbed block is shown black on white like the player, as long as the grab lasts.


# Main menu

Accessed by pressing `Esc` from a loaded world.

- **continue**: return to the world
- **rewind world**: the same as pressing `Space` in game
- **upgrades**: spend score, only in freeplay and survival (see [Spending score](#spending-score-upgrades))
- **new world**: create a new world (see [Worlds](#worlds))
- **load world**: the worlds next to the game (only `*.eskw` or `*.txt` files)
- **export as text**: the world's blocks as a text file (see [Worlds](#worlds)), not for text worlds
- **export proof**: the world's proof as a proof file (see [Rewinding and proofs](#rewinding-and-proofs))
- **help**: this help; left and right switch its three parts, `Tab` marks a link, `Enter` follows it and `Backspace` goes back
- **save and quit**: the same as pressing `Ctrl+C` in game


# Worlds

Worlds are kept next to the game executable: world saves end in `*.eskw`.

The game treats `world.eskw` as the default world file and loads it automatically; if there is no world of that name, it offers to make one.
> you can force any world to be loaded on start by passing its path to the executable:
> `esk_base your_world.eskw`

Every world has a name matching its filename (to rename a world, simply rename the file); there are also other settings:
- **mode**: freeplay, creative or survival (see [Game modes and score](#game-modes-and-score))
- **size**: how many cells the world holds, always a square: small (1024 x 1024), normal (65536 x 65536, the default) or large (2^32 x 2^32)
- **background**: empty, or filled with matter
- **border**: on places a square wall of border blocks around the world

The surface of worlds is a torus: it wraps around horizontally and vertically. If anything consistently moves in one direction it will eventually return to its starting location unless the border is enabled.

The state of any world can be exported in text notation, and can be loaded back into ESK.
The format follows these rules:
- every line is one row of the world, shorter rows are filled with empty cells; a `/` also ends a row, so a small world fits on one line (`P.N/M@` is two rows)
- spaces and tabs are ignored, so rows can be aligned
- the only other allowed symbols are: `. @ M N P G W F B S C` (the blocks' letters); borders cannot be written
- the world may contain at most one `@` symbol (without one, the player starts just above the top left tile)

> a loaded `*.txt` file is never written to: saving creates a new `.eskw` world beside it
> the mode is forced into [creative](#creative), in a normal world without a border


# Game modes and score

## Freeplay
Every ` S ` (score block) that fusion destroys or transforms, by your push or in the world, gives 1000 (or 1k) score. Every matter block a generator makes costs score; the exact cost grows with the count of blocks in the world: 1 up to 50 blocks, 2 from 51, 3 from 101 and so on. All the matter of one tick is paid together, or none of it is made. **The score starts at 1000**, and the goal is reaching 1000k (or 1M) score.
> where room is short (the status line, upgrades), large numbers are shortened with the above
> units, so for example 10000 shows as 10.00k

## Survival
Like freeplay but every step that actually changes your position costs 1 score. Reaching a score of 0 loses the world: you cannot continue playing, but it is still saved as it is.
> you can rewind a lost world and play on from before, even after loading it again (see [Rewinding and proofs](#rewinding-and-proofs))

## Creative
Score cannot be gained or spent: its gain per tick is still measured, but no total is kept. Additionally, a generator **you** pull directly away from any block leaves a copy of that block, the way it leaves matter when pulled away from matter.
> generators in machines (without player interaction) run as in freeplay, except that without a
> score they never run short

## Spending score (upgrades)
| upgrade | what a level does |
|---|---|
| block capacity | 20 more blocks before matter gets more expensive to generate |
| score block reward (you) | 100 more for every score block **you destroy** |
| score block reward (machines) | 100 more for every score block **the world destroys** |
> the cost of an upgrade grows with every level bought, at a different rate for each


# Rewinding and proofs

Every world internally keeps its **proof**. It holds the world's starting configuration and everything that happened in it from there in chronological order. This information can be used to reconstruct any point in the past from the start of the world to the present.

Pressing `Space` in the game stops the world and enters rewinding: simply put, you can undo your actions together with everything else that happened in the world.

| key | action |
|---|---|
| left, right arrow keys (or `A`, `D`) | a step back, forth |
| up, down (`W`, `S`) | 100 steps |
| the mouse wheel | 10 steps |
| `Home`, `End` | jump to the very start, or to the present |
| `Enter` | play on from the state shown |
| `Esc` or `Space` | return to the present (as if the rewind did not happen) |

Playing on from a past state starts a new branch, and the world you rewound from is kept: pressing `Ctrl+R` jumps to its end (and back again).
> only two branches are kept: the one you play and the one you rewound from; saving writes
> the one you play into the `.eskw` file (it asks first if that drops 500 or more saved steps)

Proofs can be exported from the menu (using **export proof**), and are saved beside the world as `*.eskp` files of the same name (an existing file is never overwritten). ESK treats them as read-only; they can be used in two different modes.

### Visual replay
Running `esk_base your.proof.eskp` shows the rewind menu (view-only); it is impossible to return to the world. Pressing `Space` or `Esc` exits ESK instead of returning to the game.

### Automatic verification
For simple facts like the amount of score obtained, a proof may be verified automatically without any visual interface.

- `esk_base --verify your.proof.eskp` replays the entire proof and prints its final score (or an error if the replay did not succeed).
- `esk_base --verify-full your.proof.eskp` also adds other useful information on top of the score (rule versions, world settings, upgrades, block counts, and more).
- `esk_base --version` prints the game's version, and the versions of the rules and files it accepts.
