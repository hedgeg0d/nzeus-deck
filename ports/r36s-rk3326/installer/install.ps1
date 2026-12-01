# install.ps1 - updates NZEUS Deck on a card made by install-new-card.bat (R36S with a
# Rockchip RK3326). Started by install.bat. Writes the new system and boot files; your
# files on the card (the data area) are kept.
$ErrorActionPreference = "Stop"
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$me = [Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()
if (-not $me.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    Start-Process powershell -Verb RunAs -ArgumentList @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", "`"$PSCommandPath`"")
    exit
}
Import-Module (Join-Path $here "NzeusRk3326.psm1") -Force
$release = Split-Path -Parent $here
if (-not (Test-Path (Join-Path $release "card"))) { $release = Split-Path -Parent $release }
function Finish([string]$text) {
    Write-Host ""; Write-Host $text; Write-Host ""
    # (an Enter pressed twice before must not close the window before the message is read)
    Start-Sleep -Milliseconds 800; try { $Host.UI.RawUI.FlushInputBuffer() } catch { }
    Read-Host "Press Enter to close" | Out-Null; exit
}
try {

$version = (Get-Content (Join-Path $release "card/boot/nzeus/VERSION") -Raw).Trim()
$cards = @(Get-RkCardDisks | Where-Object { $_.Kind -eq "nzeus" })
if ($cards.Count -eq 0) { Write-Host "What Windows shows:"; Get-RkDiskReport | ForEach-Object { Write-Host $_ }; Finish "No NZEUS card found. Put the card made by install-new-card.bat in the card reader (or take it out and put it back) and run me again. A new card? Use install-new-card.bat." }
if ($cards.Count -gt 1) { Finish "More than one NZEUS card is plugged in. Leave only the one to update and run me again." }
$card = $cards[0]
Write-Host ("NZEUS Deck {0} will be put on: {1}, {2:N1} GB. Your files on it are kept." -f $version, $card.FriendlyName, ($card.SizeBytes / 1GB))
$ok = Read-Host "Type Y and press Enter to start"
if ($ok -ne "Y" -and $ok -ne "y") { Finish "Nothing was changed." }
Write-Host "Writing the new system (a few minutes, then it is read back and checked). Don't take the card out..."
Write-RkSystem -Path $card.Path -Release $release
$root = Get-RkBootRoot $card.Number
if (-not $root) { Finish "The system was written, but Windows did not show the card's boot partition. Take the card out, put it back and run install.bat again." }
$v = Install-RkBootFiles -Root $root -Release $release
Finish "Done: NZEUS Deck $v. Put the card back in the console and switch it on."
} catch {
    Finish "Something went wrong: $($_.Exception.Message) Put the card back in the card reader (if it was taken out) and run install.bat again."
}
