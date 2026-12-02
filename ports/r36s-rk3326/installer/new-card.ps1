# new-card.ps1 - puts NZEUS Deck on a NEW SD card for the R36S with a Rockchip RK3326
# (board R36S-V12, e.g. XRetro Engine XRE3326W). Started by install-new-card.bat.
# A new card (16 GB or bigger) is erased and written, then read back and checked.
# Use the ZIP's start-up files or choose a working card as a read-only source.
$ErrorActionPreference = "Stop"
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
# Writing a card directly needs administrator rights: ask Windows once.
$me = [Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()
if (-not $me.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    Start-Process powershell -Verb RunAs -ArgumentList @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", "`"$PSCommandPath`"")
    exit
}
Import-Module (Join-Path $here "NzeusRk3326.psm1") -Force
# the release folder = the one holding card\ (the scripts sit in more\installer or installer)
$release = Split-Path -Parent $here
if (-not (Test-Path (Join-Path $release "card"))) { $release = Split-Path -Parent $release }
$console = Join-Path $here "your-console"
function Finish([string]$text) {
    Write-Host ""; Write-Host $text; Write-Host ""
    # (an Enter pressed twice before must not close the window before the message is read)
    Start-Sleep -Milliseconds 800; try { $Host.UI.RawUI.FlushInputBuffer() } catch { }
    Read-Host "Press Enter to close" | Out-Null; exit
}
# What the installer saw, for a photo when no card was found
function Show-Disks { Write-Host ""; Write-Host "What Windows shows:"; Get-RkDiskReport | ForEach-Object { Write-Host $_ } }
function Pick($list, [string]$what) {
    if ($list.Count -eq 1) { return $list[0] }
    Write-Host "More than one $what is plugged in:"
    for ($i = 0; $i -lt $list.Count; $i++) { Write-Host ("  {0}. {1}, {2:N1} GB" -f ($i + 1), $list[$i].FriendlyName, ($list[$i].SizeBytes / 1GB)) }
    $n = Read-Host "Type the number of the one to use"
    if (-not ($n -match '^[0-9]+$') -or [int]$n -lt 1 -or [int]$n -gt $list.Count) { Finish "Nothing chosen. Nothing was changed." }
    return $list[[int]$n - 1]
}
$installLog = ""
try {

$version = (Get-Content (Join-Path $release "card/boot/nzeus/VERSION") -Raw).Trim()
Write-Host "NZEUS Deck $version on a NEW SD card, for the R36S with a Rockchip RK3326 (board R36S-V12)."
Write-Host ""

$standalone = Test-RkStandaloneRelease $release
if ($standalone) {
    $choice = Read-Host "Press Enter to use the ZIP with a spare card, or type SOURCE to use a working card's start-up files"
    $standalone = $choice -ne "SOURCE"
}

# Optional read-only source for releases that bundle their own start-up files.
if ($standalone) {
    Write-Host "Using the start-up files included in the ZIP. Keep your working card aside."
} elseif (Test-RkConsoleFiles $console) {
    Write-Host "Step 1 of 2: put your console's ORIGINAL SD card (the one it came with) in the card reader."
    Read-Host "Press Enter when it's in" | Out-Null
    $all = @(Get-RkCardDisks)
    $cards = @($all | Where-Object { $_.Kind -eq "original" })
    if ($cards.Count -gt 0) {
        $card = Pick $cards "console card"
        Write-Host "Copying the console's start-up files (about 500 MB, only reading the card)..."
        Write-Host (Save-RkConsoleFiles $card.Path $console)
        Write-Host ""
        Write-Host "Now take the original card OUT of the card reader and keep it safe."
    } else {
        # No original card. A card that starts this console with another system (e.g.
        # ArkOS4Clone) has a start-up loader NZEUS can borrow: only reading it.
        $others = @($all | Where-Object { $_.Kind -ne "nzeus" -and -not (Test-RkLoaderCard $_.Path) })
        if ($others.Count -eq 0) { Show-Disks; Finish "No R36S RK3326 card found. Put the console's original card in the card reader (or take it out and put it back) and run me again. Original card gone? A card that starts this console with ArkOS4Clone works too." }
        $card = Pick $others "card that starts the console"
        Write-Host ""
        Write-Host ("This is not the console's original card ({0}, {1:N1} GB), but it has a start-up loader for this" -f $card.FriendlyName, ($card.SizeBytes / 1GB))
        Write-Host "console (for example ArkOS4Clone). NZEUS can borrow that loader: the card is only read."
        Write-Host "TEST: a card made this way has not been tried on a console yet. If the new card does not start,"
        Write-Host "put this card back in the console: it is not changed."
        $ok = Read-Host "Type YES and press Enter to use this card's loader"
        if ($ok -cne "YES") { Finish "Nothing was changed." }
        Write-Host (Save-RkLoaderOnly $card.Path $console)
        Write-Host ""
        Write-Host "Now take that card OUT of the card reader and keep it safe."
    }
} else {
    Write-Host "Step 1 of 2: done before (the console's start-up files are in installer\your-console)."
}
$mode = if ($standalone) { "standalone" } else { Get-RkConsoleMode $console }

# The selected target is the only card that is erased.
Write-Host ""
Write-Host "Put the NEW SD card in the card reader (16 GB or bigger)."
Read-Host "Press Enter when it's in" | Out-Null
$disks = @(Get-RkCardDisks | Where-Object { Test-RkCardSize $_.SizeBytes })
if ($disks.Count -eq 0) { Show-Disks; Finish "No SD card of 16 GB or bigger found. Put the new card in the card reader (or take it out and put it back) and run me again." }
$disk = Pick $disks "card"
Write-Host ""
Write-Host ("This card will be ERASED: {0}, {1:N1} GB. Everything on it is deleted." -f $disk.FriendlyName, ($disk.SizeBytes / 1GB))
if ($disk.BusType -notin @("USB", "SD", "MMC")) { Write-Host ("(Windows says it is connected as `"{0}`": check the name and size above are your SD card's.)" -f $disk.BusType) }
if ($disk.Kind -eq "original") { Write-Host "WARNING: this card has the console's own system on it. If it is your ORIGINAL card, stop now (just press Enter)." }
elseif ($disk.Kind -eq "nzeus") { Write-Host "(This card already has NZEUS on it. To keep your files and only update NZEUS, use install.bat instead.)" }
elseif (-not (Test-RkLoaderCard $disk.Path)) { Write-Host "WARNING: this card has a system that starts the console (ArkOS or similar). If it is the card you use in the console, stop now (just press Enter)." }
$ok = Read-Host "Type ERASE and press Enter to continue"
if ($ok -cne "ERASE") { Finish "Nothing was changed." }

Write-Host "Preparing and writing NZEUS (about 9 GB, then it is all read back and checked). Don't take the card out..."
$installLog = Start-RkInstallLog -DiskNumber $disk.Number -Mode $mode -Version $version
if ($installLog) { Write-Host "Installer log saved at $installLog" }
else { Write-Host "Could not save a local installer log." }
$progress = @{ Stage = "" }
Set-RkProgress ({
    param($what, $fraction)
    if ($what -ne $progress.Stage) { Write-Host "  $what"; $progress.Stage = $what }
}.GetNewClosure())
Write-RkNewCard -Path $disk.Path -SizeBytes $disk.SizeBytes -ConsoleDir $console -Release $release -DiskNumber $disk.Number -Standalone:$standalone
if ($standalone) {
    Write-RkInstallLog "Done. New card written and verified."
    Finish "Done: NZEUS Deck $version is on the new card. Put it in the console's OS slot (TF1) and switch it on. The first start takes about a minute longer."
}
Send-RkProgress "Waiting for Windows to mount the boot partition" 1
$mountError = ""
$root = Get-RkBootRoot $disk.Number -MountError ([ref]$mountError)
if (-not $root) {
    $details = if ($mountError) { " ($mountError)" } else { "" }
    $retry = if ($mode -eq "loader-only") { "Keep ArkOS aside. Reinsert only the spare and run install-new-card.bat. Type ERASE only for that spare." }
             else { "Take the card out, put it back and run install.bat." }
    $message = "The card was written, but Windows did not show its boot partition$details. $retry"
    Write-RkInstallLog "Failed: $message"
    Finish $message
}
Send-RkProgress "Copying the NZEUS start-up files" 1
try { $v = Install-RkBootFiles -Root $root -Release $release -BootIni:($mode -eq "loader-only") }
catch { throw "Copying the NZEUS start-up files: $($_.Exception.Message)" }
Write-RkInstallLog "Done. New card written and verified."
if ($mode -eq "loader-only") { Finish "Done: NZEUS Deck $v is on the new card (TEST: with a borrowed start-up loader). Put it in the console and switch it on. The first start takes about a minute longer. If the screen stays black or shows an error, take a photo, and put your other card back: it was not changed." }
Finish "Done: NZEUS Deck $v is on the new card. Put it in the console and switch it on. The first start takes about a minute longer (the card's free space is set up then)."
} catch {
    if ($installLog) { Write-RkInstallLog "Failed: $($_.Exception.Message)" }
    Finish "Something went wrong: $($_.Exception.Message) Put the card back in the card reader (if it was taken out) and run install-new-card.bat again."
}
