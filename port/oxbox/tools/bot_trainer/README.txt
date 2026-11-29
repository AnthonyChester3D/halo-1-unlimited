Halo 1 Unlimited bot trainer (for your PC)

What it does: runs several xemu consoles, each playing the bot trainer (15 bots, 10 minutes a map) on your 27
working-set maps, so the bots learn how to get around them. What they learn is copied into out\ every 15 minutes;
I merge it from the laptop and it ends up in each map's bots.txt for everyone.

To start: double-click train_runner.bat (or: python train_runner.py). The first start copies the training disk once
per console (about 4 GB each, into instances\). xemu windows open, one per console: leave them be.
To stop: close the runner's window, or press Ctrl+C in it, or make an empty file named stop.txt here.
After a crash or a restart of the PC, just start it again: it picks up where it was.

train_settings.ini (made on the first start):
  instances = 5            how many consoles (each takes about 2 of your cores)
  xemu_path =              where xemu.exe is, if it isn't found on its own
  xemu_settings =          your xemu.toml, if it isn't found on its own (its BIOS, MCPX and EEPROM are used)
  extract_minutes = 15     how often the learning is copied out
  stall_minutes = 30       a console whose bots haven't played for this long is started again

out\status.txt says how each console is doing; out\runner.log says what the runner did.
