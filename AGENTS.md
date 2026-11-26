# kingdom

Menu-driven kingdom / colony sim for Pebble (watchapp, C). Targets emery + basalt. Each turn is a season (80 turns = 20 years):
allocate workers, set taxes, build, research, deal with 3 AI neighbours, end the season, answer event cards.

## Repo
- Public: https://github.com/selbereth/kingdom-pebble (branch `main`, published 2026-11-26). Commits use the GitHub noreply
  email (set in the repo config). `.gitignore` keeps out `build/`, `.lock-waf*` (holds the full shell environment,
  including session tokens), `.login.log` and `shots/`; README images are in `screenshots/`.

## Key files
- `src/c/kingdom.c` / `kingdom.h`: ALL game rules, no Pebble headers. Data tables (`BLD[]`, `TECH[]`, `FD[]` factions) at the top.
  API is `k_*` (k_advance, k_build, k_dip, k_event, ...); text results go into `k_msg` / `k_report`.
- `src/c/main.c`: UI only. Same generic `Screen` + MenuLayer pattern as `space-trader` (hub, allocate, build, research, diplomacy,
  faction actions, market, event card, confirm). Custom windows: scrollable message (with an `s_after` hook run after dismissal) and the
  worker adjust window (UP add, DOWN take, SELECT cycles x1/x5/x10). State is one `K` struct saved on persist key 1 (SAVE_VER in kingdom.h), best score key 2.
- `tools/sim.py`: Python prototype of the same rules plus 5 bot personas. KEEP IN SYNC with kingdom.c (every number lives in both).
  `python3 -I tools/sim.py [wonder|warlord|diplomat|tycoon|idle]`; `python3 -I tools/sim.py parity` prints the per-season log of a fixed policy.
- `tools/shot.sh NAME [buttons...]`: press emulator buttons then save `shots/NAME.png` (`PLAT=basalt` for the other platform).

## Rules in one paragraph
Food swings by season (winter ~0 harvest; stockpile in autumn; storage cap 150 + 100/Storehouse). Idle people still eat and pay tax.
Pop grows 8%/season if fed and under housing (30 + 8/House). Mood (tax, temples, hunger, war) scales output (<30 = -25%, <=0 = revolt loss).
Smithies turn 3 ore into 2 arms; power = (guards + armed guards) x barracks/steel bonus. Raids/ultimatums start turn 6; refusing an
ultimatum or attacking a faction means war, and at war with defense*4 < their strength the capital can fall. Win: WONDER (Architecture +
6 Cathedral stages W120 O120 G450), CONQUEST (3 vassals), CONCORD (3 allies at once; Diplomacy tech, relations threshold per faction), GOLD (18000).
Lose: all die, mood 0, capital falls. Otherwise score at turn 80 (rank by score).

## Balance (sim, 40 seeds, 2026-11-22)
wonder bot 27/40 wins (turn ~43, 13 overrun), warlord 26/40 (turn ~41, 13 overrun), diplomat 40/40 (turn ~47), tycoon 40/40 (turn ~63),
idle bot 0/40 (always dies). Bots are tighter than humans, so real wins should land later (turns 50-75). Concord and Gold are the easy ones;
make them harder first (raise ally thresholds `FAC_ALLY_REL`, `GOLD_WIN`) if play-testing shows it. Not play-tested by a human yet.

## Gotchas
- The app stack is tiny (about 2 KB). Menu row/header callbacks run deep inside window pushes: keep `Econ`, `EvText` and
  text buffers in the static scratch variables in main.c. Putting them back on the stack crashed basalt (2026-11-26).
- Rows wrap and size themselves (`sc_rowh`); the header is a fixed layer above the menu whose height is measured when the
  screen opens, so give a header that can grow an explicit break with `HDR_SEP`.
- No C compiler on this host and auto mode blocked installing one (ziglang from PyPI), so kingdom.c can only run in the emulator.
  Parity proof: build with `-DKINGDOM_DEBUG` (add `#define KINGDOM_DEBUG 1` at the top of main.c; adds a hub row "DEBUG parity run" that logs 40
  seasons with APP_LOG), run `pebble logs --emulator emery`, press SELECT on the row, and diff the `T..` lines against `sim.py parity`.
  Verified identical for 40 seasons (12/12 techs, 38 buildings, pop 257) on 2026-11-22. NOT covered by parity: attack, tribute, peace,
  alliance, wonder (same code paths reviewed by hand).
- Keep Python `//` vs C `/` in mind on negatives: kingdom.c uses `fdiv()` where a value can be negative (mood step, relations).
- Pebble `snprintf` handles `%+d`/`%d` fine; no `vsnprintf` (SDK static assert), so appends use the `APPENDN`/`REPORT`/`MSG` macros.
- Hub row arrays are `int a[12]` (max rows is 11 with the debug row): raise them if you add rows.
- A select handler that pops its own window must return false. Windows are destroyed via `app_timer_register(0, deferred_destroy, w)`.
- Pending event survives BACK: hub shows a "! Event" row on top and End Season refuses until it is resolved.
- Emulator quirk: if `pebble install` says "QEMU is already running" then fails with "Connection refused", the state file
  `/tmp/pb-emulator.json` points at a defunct zombie PID. Delete that file and install again (see `../pebble/AGENTS.md`).

## Verified 2026-11-22
emery + basalt: intro, hub, allocate + adjust window, build (incl. wonder row + not-enough-resources msg), research, diplomacy list and
faction actions, season report, event card (read / choose / result), market buy/sell, game over (defeat, new best, new reign).
Not verified: a victory screen (text only), a human full playthrough, aplite/diorite/chalk (not targeted).
