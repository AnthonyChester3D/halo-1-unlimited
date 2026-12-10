/*
HALO_PORT_LIMITS.H

Multiplayer session limits of the native builds (Windows, Linux, Android),
force-included by halo_linux_prefix.h and halo_windows_prefix.h.

The Xbox game allows 16 players on at most 4 machines (up to 4 players each
on split screen). The native builds allow 128 players on up to 128
machines; split screen stays at 4 players per machine.

128 is the largest session that fits the game's existing records: player,
machine and team indices are stored in signed chars (0..127 with NONE), and
a finishing place in 7 bits.
*/

#ifndef __HALO_PORT_LIMITS_H
#define __HALO_PORT_LIMITS_H

/* ---------- session limits */

/* oxbox: the most players of a game an Xbox joins, on every build: the Xbox's own record's size, and what a dedicated
server's game may have for the Xboxes to list it as theirs (network_server_manager.c oxbox_server_xbox_joinable). 32
since release 11 (v1.290; Llama, 2026-12-09: 24 plays well, and a server decides its size): v1.193 had tried 32 when
a client of a 32-player game spent over 33 ms a tick on the other players' bodies (1 fps); far players, resting bodies
and weapons, the lighting sample and the bodies' drapes since (v1.195-v1.289) brought Tryhard's 32 to ~20-24 fps.
Releases 3-10 joined 16: a server marks its games of more than HALO_PORT_XBOX_SMALL_JOINED_PLAYERS with a mark of
their own (OXBOX_ADVERTISED_BIG_XBOX_FLAG, the listing's "OB"), which those don't know. A lab build may set another
with -DHALO_PORT_XBOX_JOINED_PLAYERS=N (its Xboxes play only with each other) */
#if !defined(HALO_PORT_XBOX_JOINED_PLAYERS)
#define HALO_PORT_XBOX_JOINED_PLAYERS 32
#endif
/* ... what releases 3-10 join (and every Xbox's own games hold) */
#define HALO_PORT_XBOX_SMALL_JOINED_PLAYERS 16

#if defined(HALO_XBOX_TARGET)
/* oxbox: an Xbox JOINS games of up to HALO_PORT_XBOX_JOINED_PLAYERS players on as many machines (v1.193 tried 32 for
dedicated and PC servers' game nights); it HOSTS at most 16 (HALO_PORT_MAXIMUM_HOSTED_PLAYERS: a host runs every
player's physics and sends to every console). The game record, the update queues and the clients' tables hold that many
(a PC game's 128 are made that many when it joins one) */
#define HALO_PORT_MAXIMUM_NETWORK_PLAYERS HALO_PORT_XBOX_JOINED_PLAYERS
#define HALO_PORT_MAXIMUM_NETWORK_MACHINES HALO_PORT_XBOX_JOINED_PLAYERS
#define HALO_PORT_MAXIMUM_HOSTED_PLAYERS 16
/* ... on as many machines at most, its own included: the slots a host gives client machines (network_server_manager.c
network_game_server_add_new_client) and the host's tables by machine (v1.295) */
#define HALO_PORT_MAXIMUM_HOSTED_MACHINES 16
/* (the scoreboard's and the postgame table's rows: a bigger game's first 16 by its ranking) */
#define HALO_PORT_MAXIMUM_SHOWN_PLAYERS 16
#else
#define HALO_PORT_MAXIMUM_NETWORK_PLAYERS 128
#define HALO_PORT_MAXIMUM_NETWORK_MACHINES 128
#endif
/* the most players a game this machine hosts may have (the record holds HALO_PORT_MAXIMUM_NETWORK_PLAYERS) */
#if !defined(HALO_PORT_MAXIMUM_HOSTED_PLAYERS)
#define HALO_PORT_MAXIMUM_HOSTED_PLAYERS HALO_PORT_MAXIMUM_NETWORK_PLAYERS
#endif
#if !defined(HALO_PORT_MAXIMUM_HOSTED_MACHINES)
#define HALO_PORT_MAXIMUM_HOSTED_MACHINES HALO_PORT_MAXIMUM_NETWORK_MACHINES
#endif
#if !defined(HALO_PORT_MAXIMUM_SHOWN_PLAYERS)
#define HALO_PORT_MAXIMUM_SHOWN_PLAYERS HALO_PORT_MAXIMUM_NETWORK_PLAYERS
#endif

/* a host polls its listening socket and one socket per machine; the Xbox's
Winsock headers default to 64 (the prefix headers define FD_SETSIZE from
this before any of them is read) */
#define HALO_PORT_FD_SETSIZE 256

/* ---------- memory capacity for these limits (game state and pools) */

#include "halo_port_capacity.h"

/* ---------- struct network_game layout

The game settings record (struct network_game) is declared separately in
several networking and interface units; its layout follows from the limits.
Every copy checks its offsets against these values. The Xbox values (4
machines, 16 players) are 0x226 and 0x434. */

#define HALO_PORT_NETWORK_MACHINE_SIZE 0x44
#define HALO_PORT_NETWORK_PLAYER_SIZE 0x20
#define HALO_PORT_NETWORK_GAME_MACHINES_OFFSET 0x114
#define HALO_PORT_NETWORK_GAME_PLAYER_COUNT_OFFSET \
	(HALO_PORT_NETWORK_GAME_MACHINES_OFFSET + HALO_PORT_MAXIMUM_NETWORK_MACHINES * HALO_PORT_NETWORK_MACHINE_SIZE)
#define HALO_PORT_NETWORK_GAME_PLAYERS_OFFSET (HALO_PORT_NETWORK_GAME_PLAYER_COUNT_OFFSET + 2)
#define HALO_PORT_NETWORK_GAME_PLAYERS_END \
	(HALO_PORT_NETWORK_GAME_PLAYERS_OFFSET + HALO_PORT_MAXIMUM_NETWORK_PLAYERS * HALO_PORT_NETWORK_PLAYER_SIZE)
#define HALO_PORT_NETWORK_GAME_RANDOM_SEED_OFFSET (HALO_PORT_NETWORK_GAME_PLAYERS_END + 2)
/* (then the gametype's PC options, struct game_variant_options: 0x2C bytes, OpenCE's gametypes' included) */
#define HALO_PORT_NETWORK_GAME_VARIANT_OPTIONS_OFFSET (HALO_PORT_NETWORK_GAME_PLAYERS_END + 0xA)
#define HALO_PORT_NETWORK_GAME_LOCAL_DATA_OFFSET (HALO_PORT_NETWORK_GAME_PLAYERS_END + 0x36)
#define HALO_PORT_NETWORK_GAME_SIZE (HALO_PORT_NETWORK_GAME_PLAYERS_END + 0x3A + 64) /* MCC content and metadata SHA-256 */

/* ---------- system link protocol

The native builds' messages differ from the Xbox game's (longer arrays, the
game settings record in fragments), so they search for games with their own
protocol version and never see the Xbox game's, or it theirs. */

#define HALO_PORT_NETWORK_GAME_MESSAGE_VERSION 2

/* The native builds' network code has a version of its own (an unsigned
16-bit number): machines of different versions cannot play together, and a
client does not join a host of another version, but tells the player which
is newer (network_client_manager.c). A host advertises it, with its netcode,
in its game's advertisement's reserved bytes (network_server_message_handler.c),
which hosts built before there was a version send as zeros: version 0.
Raise it with any change to what the machines send each other. */
#if defined(OXBOX_CROSSPLAY)
/* oxbox: the Xboxes' own games' version: 35 since the game record holds 32 players on 32 machines again (v1.290,
release 11); 34 since it was back to 16 players on 16 machines (v1.194); 33
since it held 32 (v1.193); 32 since the distributed messages carry OpenCE's checkpoint epoch (their
header 12 bytes: its version 42) and the join request its version; 31 since the game settings record carries OpenCE's
gametypes (its options 0x2C bytes, not 0x1C); 30 since the join request took OpenCE's version 40's pass (29 before) */
#define HALO_PORT_NETWORK_VERSION 35
#else
/* (OpenCE's version 44: the distributed header's checkpoint epoch (42), the join request's version (42), the record's
MCC identity (42), unit states' scripted pose (42) and deck (43) parts) */
#define HALO_PORT_NETWORK_VERSION 44
#endif
#if defined(OXBOX_CROSSPLAY)
/* oxbox: the crossplay experiment: the PC builds' version this Xbox's games say with crossplay = 1, and the oldest
PC builds' version it joins (44: the distributed header's epoch, the join request's version, the record's MCC identity) */
#define OXBOX_CROSSPLAY_VERSION 44
#define OXBOX_CROSSPLAY_VERSION_FIRST 44
/* ... and the advertisement's flag an Xbox host sets (HALO_PORT_ADVERTISED_FLAGS_OFFSET; the PC builds use the low
three, and look at no other): an Xbox's game of the PC builds' version is still an Xbox's (its folder maps are shared
with other Xboxes; the games list shows an Xbox beside it) */
#define OXBOX_ADVERTISED_XBOX_FLAG_DEFINED
#define OXBOX_ADVERTISED_XBOX_FLAG 0x80
/* ... and a dedicated server's game of more players than releases 3-10 join (HALO_PORT_XBOX_SMALL_JOINED_PLAYERS), up
to HALO_PORT_XBOX_JOINED_PLAYERS: the Xbox flag's meaning for the Xboxes that know it (release 11 on), and not set with
it, so older ones take the game for a PC's (which they list only up to their 16 players) */
#define OXBOX_ADVERTISED_BIG_XBOX_FLAG 0x40
#define OXBOX_ADVERTISED_XBOX_FLAGS (OXBOX_ADVERTISED_XBOX_FLAG | OXBOX_ADVERTISED_BIG_XBOX_FLAG)
/* ... and the PC builds' flag of a dedicated server's game (network version 39 on) */
#define OXBOX_ADVERTISED_DEDICATED_FLAG 0x04
#endif
#if !defined(OXBOX_ADVERTISED_XBOX_FLAG_DEFINED)
/* (the PC builds' dedicated server sets it too, on a game Halo 1 Unlimited's Xboxes join: network_server_manager.c's
oxbox_server_xbox_joinable) */
#define OXBOX_ADVERTISED_XBOX_FLAG 0x80
/* ... and on a game of more players than releases 3-10 join, the mark only release 11 on knows (above) */
#define OXBOX_ADVERTISED_BIG_XBOX_FLAG 0x40
#endif
/* ... the advertisement's reserved bytes: the version (a little-endian word),
then flags, then the game's kind (an OpenCE gametype's mode, and Hardcore:
port/linux/game/game_modes.h's game_modes_kind), for the server browser */
#define HALO_PORT_ADVERTISED_VERSION_OFFSET 0
#define HALO_PORT_ADVERTISED_FLAGS_OFFSET 2
#define HALO_PORT_ADVERTISED_KIND_OFFSET 3
/* ... and a dedicated server's linked game (port/linux/game/linked_maps.c): the Xbox map's version (a little-endian
long) and its key ("+folder", up to 18 characters, not terminated when it fills them), which Halo 1 Unlimited's
Xboxes list the game by in place of the Custom Edition map they haven't got (the PC builds look at none of it) */
#define HALO_PORT_ADVERTISED_LINKED_VERSION_OFFSET 4
#define HALO_PORT_ADVERTISED_LINKED_KEY_OFFSET 8
#define HALO_PORT_ADVERTISED_LINKED_KEY_SIZE 18
/* ... the host plays the distributed netcode (always, since the lockstep
netcode was removed; hosts of version 4 built before then may not) */
#define HALO_PORT_ADVERTISED_DISTRIBUTED_FLAG 0x01
/* ... the game is under way (loading, playing or over), not in its lobby:
the menus show it before joining it (hosts built before then never set it) */
#define HALO_PORT_ADVERTISED_IN_PROGRESS_FLAG 0x02
/* ... the host is a dedicated server, with no player of its own (halo
--server: port/linux/src/server_mode.c): the menus say so (from version 39) */
#define HALO_PORT_ADVERTISED_DEDICATED_FLAG 0x04

/* a message header's 12-bit length allows messages of up to 0xFFF bytes,
header included; the per-tick update of 128 players is 3,857 */
#define HALO_PORT_MAXIMUM_NETWORK_MESSAGE_SIZE 0x1000

/* the packet codec's limit on a decoded or encoded packet; the per-tick
update of 128 players decodes to 0x1010 bytes */
#define HALO_PORT_NETWORK_PACKET_SIZE 0x1100

/* the game settings record (HALO_PORT_NETWORK_GAME_SIZE, 13,200 bytes at 128
machines and players) does not fit one message; it is sent in pieces of
this many bytes (4 pieces), each 3,594 bytes on the wire */
#define HALO_PORT_NETWORK_GAME_SETTINGS_FRAGMENT_SIZE 0xE00

#endif /* __HALO_PORT_LIMITS_H */
