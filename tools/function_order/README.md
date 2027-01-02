# Function order tuning

The PSP has a 16 KB instruction cache, much less than the emulator needs for a
frame. Which functions evict each other depends on where the linker puts them.
`src/psp/function_order.txt` lists the most used functions in an order that causes
few cache misses, and `makefile_multi` makes the linker follow it. The SA-1 core has
functions with the same names as the main CPU core, so they are listed as
`sa1cpu:name`.

The build without the Media Engine emulates the sound on the main CPU as well, which
takes about half of its time. It has an order of its own, in
`src/psp/function_order_cm.txt`. Run the tool with `-c` to update that one.

The order fits the sizes the functions had when it was made. After larger changes
to the CPU, PPU, SuperFX or drawing code it still works, but gains less: a stale
order can be as slow as none. That is the time to run this tool.

## Usage

In Linux or WSL, with the PSP toolchain in `PATH` or `PSPDEV` set, and `g++`:

    tools/function_order/tune.sh game.smc [game.smc ...]

It takes 5 to 15 minutes and prints the simulated time per frame before and after. If
the new order is faster, it goes into `src/psp/function_order.txt`: build the
emulator again then. Differences below 1% are noise.

**Give all games that matter in one run.** Functions that none of them use are
left out, and the previous games are not remembered. The current order was made
with Super Mario World, Yoshi's Island, Kirby Super Star, Kirby's Dream Land 3,
Super Mario RPG, Chrono Trigger, Mega Man X3 and PGA Tour 96.

| Option | |
|---|---|
| `-c` | for the build without the Media Engine: simulate the sound too, and write `function_order_cm.txt` |
| `-s seconds` | time for the search, 60 by default. With four games, use 240 or more: more games make every step slower |
| `-n` | don't change the order file |

| Variable | |
|---|---|
| `BUILD` | folder for builds and results, `out/function_order` by default. A folder outside `/mnt` is much faster in WSL |
| `JOBS` | number of parallel jobs, half of the processors by default |

## How it works

1. `tune.sh` builds the emulator twice: the real build with the Media Engine, for
   the sizes and addresses of its functions, and the core of the other build,
   linked with `harness.cpp` instead of `psp.cpp`.
2. `sim.cpp` runs the second one and records which code runs, in frames 500 to 600
   and 800 to 900. The input is random, but always the same. It does the same
   without input in frames 340 to 400 (`intro`) and 1900 to 1960 (`demo`): the
   lens effect of Super Mario World and the stork of Yoshi's Island are there. In
   frames 1880 to 1940 (`menus`), Start and B were pressed in turns until then: the
   PGA Tour games draw a course there, with both CPUs busy.
3. `order.cpp` replays that through a model of the cache and moves functions
   around as long as it helps. The search is random: results differ a little
   between runs.
4. The simulator runs the current and the new order. It also runs frames 930 to
   1010 with other input, which the search has not seen (`check` in the table). The
   state of the machine and the picture must be the same in both.

## Limits

- The simulator is a simple model: no VFPU, no graphics hardware, and
  rough costs for stalls. Use it to compare builds, and measure real speed on a PSP.
- The search uses the function sizes of the real build, but the simulator runs the
  other one. A few functions differ, so the table is an estimate for the real build.
  With `-c`, both are the same.
- If the core starts to use a new system function, linking fails with an undefined
  reference. Add its name to `stubs.txt` if it can return 0, or else to
  `harness.S` and `sim.cpp`.
- New source files of the core go into the list in `tune.sh`.

## Finding slow code

The simulator also shows where the time goes. After a run of `tune.sh`, for the 20
slowest functions and the 20 data cache lines with the most misses in frames 500
to 600 (the arguments are the game, last frame, input seed and first frame):

    out/function_order/sim --functions 20 --data-misses 20 out/function_order/after.elf game.smc 600 1 500

Several busy addresses in the same set evict each other, as the data cache holds
only two lines per set.
