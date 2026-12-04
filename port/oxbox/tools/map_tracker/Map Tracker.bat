@echo off
rem The H1U Map Releases sheet: starts tracker.py (Python 3) and opens the sheet in your browser. Close this window to stop it.
cd /d "%~dp0"
where py >nul 2>nul
if %errorlevel%==0 (py -3 tracker.py) else (python tracker.py)
if errorlevel 1 pause
