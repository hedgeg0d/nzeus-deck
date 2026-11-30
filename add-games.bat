@echo off
rem Copies your own games from the games folder onto the R36S SD card (for Retro Games). Windows will ask once for administrator rights.
set "S=%~dp0more\installer"
if not exist "%S%" set "S=%~dp0installer"
powershell -NoProfile -ExecutionPolicy Bypass -File "%S%\add-games.ps1"
