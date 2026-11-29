@echo off
cd /d "%~dp0"
python train_runner.py
if errorlevel 1 pause
