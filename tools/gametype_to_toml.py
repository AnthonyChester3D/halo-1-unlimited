#!/usr/bin/env python3
"""gametype_to_toml.py IN... OUT_DIR: saved Xbox Halo gametypes (each a folder holding blam.lst, copied from the
console's E:\\UDATA\\4d530004\\..., or a blam.lst itself) as the dedicated server's gametype files
(OUT_DIR/<name>.toml, docs/dedicated_server.md "Gametypes").

blam.lst starts with the game's struct game_variant (source/game/game_engine.h, 0x68 bytes): the name (12 UTF-16
characters), the game engine, the universal rules, the engine's own. Every rule is written out, so the file plays the
same whatever its base's defaults are. The Xbox's gametypes have none of the PC options ([options]): those stay the
server's defaults, but for the radar's players, written to match the radar rule."""
import os
import re
import struct
import sys

ENGINES = {1: "ctf", 2: "slayer", 3: "oddball", 4: "king", 5: "race"}
WEAPON_SETS = ["normal", "pistols", "rifles", "plasma", "sniper", "no_sniping", "rocket_launchers", "shotguns",
               "short_range", "human", "no_grenades", "covenant", "classic", "heavy"]
VEHICLE_SETS = ["default", "none", "warthog", "ghost", "scorpion"]
GOAL_RADARS = ["motion_tracker", "nav_point", "none"]
TICKS = 30
FLAGS = [(0, "radar"), (1, "friend_indicators"), (2, "infinite_grenades"), (3, "no_shields"), (4, "invisible"),
         (5, "generic_equipment")]


def word(table, value, what):
    if 0 <= value < len(table):
        return '"%s"' % table[value]
    raise ValueError("%s %d isn't one the server knows" % (what, value))


def boolean(value):
    return "true" if value else "false"


def seconds(ticks):
    return ticks // TICKS


def convert(data):
    if len(data) < 0x68:
        raise ValueError("%d bytes: too short for a gametype" % len(data))
    name = data[0:24].decode("utf-16-le", "replace").split("\0")[0].strip()
    engine, = struct.unpack_from("<i", data, 0x18)
    if engine not in ENGINES:
        raise ValueError("game engine %d (not a multiplayer gametype)" % engine)
    (teams, flags, goal_radar, odd_man_out, growth, respawn, suicide, lives, health, score, weapons,
     vehicles) = struct.unpack_from("<B3xIiB3xiiiifiii", data, 0x1C)
    union = data[0x4C:0x66]
    base = ENGINES[engine]
    lines = ["# %s (a saved Xbox gametype, tools/gametype_to_toml.py)" % (name or "?"), 'base = "%s"' % base,
             'name = "%s"' % (name.replace("\\", "\\\\").replace('"', '\\"') or base), "", "[universal]",
             "teams = %s" % boolean(teams), "score_to_win = %d" % score, "lives = %d" % lives,
             "respawn_time = %d" % seconds(respawn), "respawn_time_growth = %d" % seconds(growth),
             "suicide_penalty = %d" % seconds(suicide), "health = %d" % round(health * 100),
             "odd_man_out = %s" % boolean(odd_man_out)]
    lines += ["%s = %s" % (key, boolean(flags & (1 << bit))) for bit, key in FLAGS]
    lines += ["weapon_set = %s" % word(WEAPON_SETS, weapons, "weapon set"),
              "vehicle_set = %s" % word(VEHICLE_SETS, vehicles, "vehicle set"),
              "goal_radar = %s" % word(GOAL_RADARS, goal_radar, "goal radar"),
              "", "[options]", 'radar_players = "%s"' % ("all" if flags & 1 else "none"), "", "[%s]" % base]
    if base == "ctf":
        assault, reset, must_reset, at_home, single = struct.unpack_from("<BBBBi", union, 0)
        lines += ["assault = %s" % boolean(assault), "reset_on_capture = %s" % boolean(reset),
                  "flag_must_reset = %s" % boolean(must_reset), "flag_at_home_to_score = %s" % boolean(at_home),
                  "single_flag_time = %d" % seconds(single)]
    elif base == "slayer":
        death, kill, order = struct.unpack_from("<BBB", union, 0)
        lines += ["no_death_bonus = %s" % boolean(death), "no_kill_penalty = %s" % boolean(kill),
                  "kill_in_order = %s" % boolean(order)]
    elif base == "king":
        moving, = struct.unpack_from("<B", union, 0)
        lines += ["moving_hill = %s" % boolean(moving)]
    elif base == "oddball":
        random_start, delay, speed, with_ball, without, ball_type, count = struct.unpack_from("<BB2xiiiii", union, 0)
        lines += ["random_start = %s" % boolean(random_start), "ball_spawn_delay = %s" % boolean(delay),
                  "speed_with_ball = %d" % speed, "trait_with_ball = %d" % with_ball,
                  "trait_without_ball = %d" % without, "ball_type = %d" % ball_type,
                  "ball_spawn_count = %d" % max(1, count)]
    elif base == "race":
        race_type, team_scoring = struct.unpack_from("<ii", union, 0)
        lines += ["race_type = %d" % race_type, "team_scoring = %d" % team_scoring]
    return name, "\n".join(lines) + "\n"


def file_name(label):
    """a gametype file's name: a-z, 0-9, _ and - (32 at most), the folder's leading number left out"""
    label = re.sub(r"^\d+\s+", "", label.strip())
    name = re.sub(r"[^a-z0-9]+", "_", label.lower()).strip("_")
    return (name or "gametype")[:32]


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    out = sys.argv[-1]
    os.makedirs(out, exist_ok=True)
    taken = set()
    failed = 0
    for path in sys.argv[1:-1]:
        blam = os.path.join(path, "blam.lst") if os.path.isdir(path) else path
        label = os.path.basename(os.path.normpath(path if os.path.isdir(path) else os.path.dirname(path)))
        try:
            with open(blam, "rb") as f:
                name, text = convert(f.read())
        except (OSError, ValueError) as error:
            print("%s: %s" % (path, error))
            failed += 1
            continue
        base = file_name(label)
        stem, n = base, 2
        while stem in taken:
            stem = "%s_%d" % (base[:29], n)
            n += 1
        taken.add(stem)
        with open(os.path.join(out, stem + ".toml"), "w", newline="\n") as f:
            f.write(text)
        print("%s -> %s.toml (%s)" % (label, stem, name))
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
