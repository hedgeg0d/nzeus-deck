@echo off
rem Installs NZEUS Deck on a NEW, empty SD card (your original card is only read). Windows will ask once for administrator rights.
rem Lost the console's original card? Choose 2 in step 1: NZEUS then uses its own board file (more\installer\rescue-board.scr).
set "S=%~dp0more\installer"
if not exist "%S%" set "S=%~dp0installer"
powershell -NoProfile -ExecutionPolicy Bypass -File "%S%\new-card.ps1"
