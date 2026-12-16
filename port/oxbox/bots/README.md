# Stock maps' bot files

The bots' waypoints for Halo's 13 stock multiplayer maps (`<map>.txt`: `node`, `ladder` and `link` lines, made by
Halo Map Porter, by Llama, 2026-11-29). The game reads a stock map's from `maps\bots\<map>.txt` in the Halo 1
Unlimited folder (`port/linux/game/bots.c`); a folder map's are its own `bots.txt`. The package carries them:

    python3 port/oxbox/tools/mkpackage.py ... --showcase port/oxbox/showcase --bots port/oxbox/bots

and the installer (82 and later) writes them to `maps\bots\` on installs and updates, by the showcase files' rules:
a file the player changed or deleted is left as they left it (`installer/main.c` install_stock_files,
`opence_bots.txt`). What the bots learn in play stays in `T:\bots_<map>.txt` (E:\TDATA\4c4a4855\), never here.

mkpackage.py packages every `.txt` in this folder, each named after a map, plain ASCII and at most 64 KB: notes go in
this `.md` file, not in a `.txt`.

## Training (v1.309)

Since v1.309 each file also carries what bots learned on the laptop's training servers (`server.bot_training`,
2026-12-09 to 12-12: 120 to 655 bot-hours a map), merged over Halo Map Porter's waypoints the way HMP's own "Train
bots" keeps training (`tools/bot_trainer/to_hmp.py`, with the map's file as HMP's side and the runner's
`stock~<map>.txt` as the laptop's). Its `trained <seconds> <games> <facts>` line, over an hour, has an Xbox use the
file as it is and learn nothing more on that map (`bots.c` BOTS_TRAINED_ENOUGH_SECONDS); servers always learn. Blood
Gulch's and Sidewinder's training stopped early (each halted a training server twice, fixed after: a dead carrier's
flag); trained further on the fixed server, their files were merged again the same way for v1.311 (2026-12-15: Blood
Gulch 567 bot-hours, Sidewinder 746), from the files as HMP made them (before v1.309), so no training counts twice.
