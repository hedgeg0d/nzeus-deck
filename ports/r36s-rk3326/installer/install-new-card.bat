@echo off
rem Installs NZEUS Deck on a NEW SD card (16 GB or bigger) for the R36S with a Rockchip RK3326.
rem Your original card is only read (the console's start-up files are copied off it). Windows will ask once for administrator rights.
set "S=%~dp0more\installer"
if not exist "%S%" set "S=%~dp0installer"
rem The installer window (gui-new-card.ps1). The same in a text window: more\installer\new-card.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File "%S%\gui-new-card.ps1"
