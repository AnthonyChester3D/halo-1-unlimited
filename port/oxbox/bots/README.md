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
