# ESK Controls

## Actions:
| key | action |
|---|---|
| `W A S D` or the arrows | move: step, push a block, or pull the block you are grabbing |
| `1 2 3` or the mouse wheel | set delay between ticks: slow (10 s), normal (200 ms), fast (50 ms) |
| `F` | skip to the next tick as fast as possible, but keep 50 ms of delay  |
| `C` | centre the world view |
| `Esc` | open the menu and freeze the world  |
| `Space` | open rewind (see below) |
| `Ctrl+S` | save currently played world|
| `Ctrl+C` | quit without saving (you progress is lost) |

> while in the menus, the actions differ per menu and selection in it
> recognized inputs are either specified at the bottom or top for rewind menu

## View:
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

# Worlds

Worlds are kept next to the game: world saves end in `.eskw`. The game treats `world.eskw` as
the default world file and will load it automatically (if there is none, it offers to make it).
> you can force any world  to be loaded on start by passing its path to the executable:
> `esk_base your_world.eskw`

Every world has a name matching its filename (to rename a world simply rename the file), there
are also other settings:
- **mode**:  freeplay, creative or survival (see below)
- **size**:  how many tiles the world holds (always a square)
- 