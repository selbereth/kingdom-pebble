# Kingdom

A menu-driven kingdom and colony sim for Pebble smartwatches, written in C. Each turn is a season, and you have 80 of
them (20 years) to build a realm that lasts.

![Hub](screenshots/hub.png) ![Build](screenshots/build.png) ![Event](screenshots/event.png)

## Features

- Assign workers, set taxes, build, and research a 12-tech tree
- Seasonal food supply, population growth and mood
- 3 AI factions with diplomacy, war, raids and ultimatums
- Event cards
- 4 ways to win: Wonder, Conquest, Concord and Gold
- Saves automatically and keeps your best score

## Controls

Menus use UP / DOWN / SELECT / BACK. On the worker screen UP adds, DOWN removes and SELECT cycles x1 / x5 / x10.

## Build

Targets `emery` and `basalt`. With the [Pebble SDK](https://developer.repebble.com):

```sh
pebble build
pebble install --emulator emery
```

The game rules live in `src/c/kingdom.c` with no Pebble dependencies. `tools/sim.py` is a Python port of the same rules
with bot players (`python3 -I tools/sim.py`).

## Status

Balanced with simulated players; not yet play-tested through by a person.
