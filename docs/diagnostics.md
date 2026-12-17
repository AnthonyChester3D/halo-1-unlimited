# What the Xbox build's log says (oxbox_log.txt)

Beside the XBE, written as the game runs. Lines worth looking for, from port/oxbox/oxbox_diagnostics.c, game_state.c
and oxbox_entry.c:

| Line | When | Cost when nothing happens |
|---|---|---|
| `limit: <pool> is full (<max>): first at <map>, BSP n, (x y z), t s` | the first time in a map a game state pool (actors, objects, particles, script threads...) or the sound or texture cache is full | none: runs only when a pool is already full |
| `limit: <pool> was full N times in that map` | as the next map starts | none |
| `bookmark N: <map>, BSP n, (x y z), t s, fps, KB free` | both thumbsticks clicked together on any controller ("Bookmark N" on the HUD) | a look at two buttons a frame |
| `bookmark N: ...; moment M saved` | the bookmark in a campaign game on this Xbox (v1.315; not a network game, not multiplayer): "Moment M saved" on the HUD, the whole game state in `core\moment_M.bin` beside the XBE (Bungie's core save, ~3.3 MB) and a line in `core\moments.txt` (level key, file, local players). The perf sweep plays each saved moment as a run of its own, `<key> moment M` (oxbox_perf.c) | none until pressed; a 3.3 MB write at the press |
| `perf sweep: marked <key> (<name>) for a look later` | White pressed on any controller during a perf sweep's run (v1.221): "Marked: <name>" on screen for 6 s, the run not interrupted, a line in `perf\sweep_marks.txt` (utc, key, identity, run, bots, name) | a look at one button a frame |
| `checkpoint: ...` | each checkpoint saved, each revert, and maps that save none (they lend that memory to the textures) | none |
| `crash: exception <code> at <address>`, registers, `crash: stack ...` | a crash (the exception handler around main) | none |
| `halt: stack ...` | the game halting on an error | none |
| `memory: the tag cache (...) couldn't be had: N blocks of 64 KB taken; trying again` | start-up: the game state's or tag cache's fixed memory was taken (seen once in xemu), with the taken blocks; tried again for up to 2 s | none |
| `co-op: this map's scripts know co-op` / `name player0 alone` | the first co-op frame of a campaign map: whether the other players follow player0 (PC maps) or the map's own scripts place them (Bungie's) | none |
| `co-op: a script moved a player to (x y z): N other players follow` | a script teleports a player in co-op, on a map that names player0 alone | none |
| `shared: <map> opened with <name>.shared` / `... isn't cached` / `... neither beside it nor in the folder above` | a map drawing on a shared file (docs/shared_maps.md) opens, or can't | none |
| `load: <map>: N ms: copied into the cache ..., the loading animation's end ..., tags read ..., rebuilt ..., checked ...; first BSP ...; set up ...; objects and AI placed ...; to the first frame ...` | each map load, once its first frame is drawn, with the perf log or the perf sweep on (v1.178; the marks in game.c, cache_files.c, scenario.c). A map a lobby copied before its game started shows no copy here | off: a call that finds no log at 10 points of a load; on: the log's |
| `net up Ns: M machines, X KB/s each (most Y), S sends/s each, R% reliable; kinds KB/s: k:v ...` | every 10 s while this Xbox hosts a game with a client (v1.316; every 60 s on a server): what the netcode sends each client, from network_server_message_handler.c's sends; the kinds are network_distributed.h's message numbers (2 unit states, 5 object changes, 6 object states, 64 actor states, 71 co-op events, 72 co-op object transforms, ...), batched or whole. UDP/IP and the internet tunnel's own headers aren't in it (the tunnel's `Internet play: ... out N packets (K KB)` line has those) | a few adds a message; the line every 10 s |
| `pools: <pool> used/max ...` | every 10 s of a map, with opence.ini `log_pools = 1` | off: one test a frame; on: 1.5 KB and a walk of the pools every 10 s |

Memory: the code and its tables take about 5 KB of the image (measured in xemu on Precipice: 644 KB free in v1.89,
640 KB in v1.90). The per-frame work with everything off is about 30 instructions.

Crash and halt addresses are the game's (and, among them, some of its data's): look them up in the oxbox.elf of the
same build, e.g. `llvm-symbolizer --obj=oxbox.elf 0x00102a96`. The first `crash: stack` addresses are the nearest
callers.
