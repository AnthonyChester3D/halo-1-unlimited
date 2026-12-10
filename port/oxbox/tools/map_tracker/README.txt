H1U Map Releases, on your own PC
================================

Start it: double-click "Map Tracker.bat". A window opens (leave it open while you use the sheet) and the sheet
opens in your browser at http://127.0.0.1:8770/. Close the window to stop it.

After Send logs on the Xbox: press "Update now" at the top of the sheet. It fetches the new Send logs into
uploads\, rebuilds the sheet from them and from Halo Map Porter's folder (output\Copy to Xbox maps, map_library,
Logs\HMT_Maps), and shows what it did. Changes in HMP's output or the library show up the same way: press it.

One row a converted copy: maps with the same .map name in different folders (a pack's own Deathtrap and the
standalone one, a CE and an MCC version) are separate rows, each with its own sweep and call; a row says which
others share its name. Maps not converted yet are one row a .map name.

Your calls (Pick, Library, Later, No, notes) are saved in calls.json as you make them; picks.json lists the Picks
alone. "Sweep list" saves sweep_list_p60.txt to your downloads.

Needs: Python 3 (the one the library manager uses), and logs.conf in this folder (the logs Worker's address and
read key). Nothing leaves the PC but the request for new Send logs; the sheet answers only this PC.

Files: tracker.py (the server and the update), build.py (makes maps.json), fetch_logs.py and library.py (copies of
the repo's tools), index.html (the sheet). Their source is port/oxbox/tools/map_tracker in the repo.
