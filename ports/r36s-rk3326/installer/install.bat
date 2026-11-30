@echo off
rem Updates NZEUS Deck on a card made by install-new-card.bat (R36S with a Rockchip RK3326). Your files on the card are kept.
rem Windows will ask once for administrator rights.
set "S=%~dp0more\installer"
if not exist "%S%" set "S=%~dp0installer"
powershell -NoProfile -ExecutionPolicy Bypass -File "%S%\install.ps1"
