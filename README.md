# VERSUS // Structure Arena

A head-to-head comparison harness for spatial data structures. Two simulation
panels run the **same scenario with the same seed** — evolution is identical by
construction — but each panel is driven by a *different* strategy. The faster
structure simply completes more simulation steps per second. Watch the
`st/s` readouts diverge in real time.

![orbital kessler](assets/orbital_kessler.png)

*Orbital physics — Kessler syndrome debris field. Left: KD-tree, right: brute
force. Same orbits, wildly different cost per step.*

## Scenes

| Scene | Workload | Sub-scenarios |
|---|---|---|
| `orbital_physics` | N-body gravity + close-encounter detection | `close-encounter`, `debris-field`, `kessler` |
| `cellular_biology` | 2D cellular automata, dirty-frontier tracking | `brians-brain`, `growth-decay`, `highlife` |
| `reaction_chemistry` | 3D particle reactions (A+B→C) | `mix`, `fuel-rich`, `dense-core` |

## Strategies under test

| Scene | Strategies |
|---|---|
| orbital_physics | `kd` (median-split KD-tree), `spatial_hash` (uniform grid), `brute_force` |
| cellular_biology | `frontier_dirty` (visit only cells adjacent to last gen's changes), `tile_skipper` (16×16 active tiles), `brute_grid` (full scan) |
| reaction_chemistry | `cell_list` (27-cell probe), `sweep_prune` (x-sorted sweep), `brute_force` |

Every strategy in a scene produces **bit-identical evolution** — verified by a
state hash in `--bench` (`PARITY OK`). Only the cost of *finding* the work
differs.

## Benchmark (30 steps/scenario, same seed)

```
scene              scenario         left            right           ms L / ms R    speedup
orbital_physics    close-encounter  kd              brute_force     0.05 / 0.04     x0.7
orbital_physics    debris-field     kd              brute_force     77.6 / 678.9    x8.7
orbital_physics    kessler          kd              brute_force     606.7 / 21208   x35.0
cellular_biology   brians-brain     frontier_dirty  brute_grid      14.2 / 22.3     x1.6
cellular_biology   growth-decay     frontier_dirty  brute_grid      5.4 / 19.7      x3.6
cellular_biology   highlife         frontier_dirty  brute_grid      22.4 / 27.1     x1.2
reaction_chemistry mix              cell_list       brute_force     10.0 / 7.4      x0.7
reaction_chemistry fuel-rich        cell_list       brute_force     17.8 / 17.9     x1.0
reaction_chemistry dense-core       cell_list       brute_force     26.2 / 33.1     x1.3
```

All pairs: **PARITY OK**.

![cellular biology](assets/bio_growth.png)

*Growth-decay energy field — frontier_dirty only visits cells near active
fronts, so it stays cheap even as the pattern fills the grid.*

![reaction chemistry](assets/chem_dense.png)

*Dense-core reaction vessel — cell_list probes 27 neighboring grid cells per
particle instead of all n² pairs.*

![brian's brain](assets/bio_brain.gif)

*Brian's Brain CA evolving — refractory states visible as dim cells.*

## GUI (Windows)

`versus.exe` — native Win32, arcade theme:

- **START / STOP / RESET** — transport controls
- **Knob** (or mouse wheel, or keys `1`–`3`) — switch scene
- **Scenario combo** — switch sub-scenario
- **Speed fader** — `0.1×` to `8×` simulation rate
- **TUNABLES** — per-scene parameters (`dt`, `threshold`, `mu`, `reaction_dist`)
  with hover tooltips; applied to both panels
- **P1 / P2 panels** — strategy picker per panel, live `st/s`, events, work
  units, and per-step cost
- `SPACE` pause · `ESC` quit

## CLI

```
versus --list-scenes                     # scenes, scenarios, strategies, params
versus --bench [--steps N]               # headless benchmark, all scenes
versus --scene kessler --bench           # one scenario
versus --scene cellular_biology --scenario highlife \
       --engine-left frontier_dirty --engine-right brute_grid
versus --scene reaction_chemistry --dt 0.02 --reaction_dist 0.05
versus --shot out --scene orbital_physics --scenario kessler --steps 250   # PPM render
versus --shot seq --shot-frames 16 --shot-every 12                          # frame sequence
```

## Build

```
make        # Linux binary (headless: --bench / --shot / --list-scenes)
make win    # versus.exe via mingw-w64
```

## Architecture

- `include/scene.h` — `ScenePlugin` interface: scenarios, state lifecycle,
  strategy vtable, tunables, step, software renderer, stats
- `src/simulation.c` — scene-agnostic panel: state + strategy + timing
- `src/registry.c` — plugin registry
- `src/scenes/<scene>/` — self-contained scene: `scene.c` + `data_structures/`
- `src/gui/win32_ui.c` — Win32 front-end (owner-drawn arcade theme)
- `src/main.c` — CLI parsing, `--bench`, `--shot`, GUI wiring

Adding a scene = one directory + one registry line. Adding a strategy = one
file in `data_structures/` + one vtable entry.
