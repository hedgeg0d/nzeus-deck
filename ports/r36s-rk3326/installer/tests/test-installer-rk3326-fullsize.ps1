# Full-size check of the RK3326 installer with the REAL release zip: a new "16 GB card"
# (a sparse image file) is written from the console's original card image (only read),
# exactly as install-new-card.bat does, minus Windows' disk handling. No admin, no card.
#   powershell -NoProfile -ExecutionPolicy Bypass -File tests\test-installer-rk3326-fullsize.ps1 RELEASE.zip ORIGINAL.img OUT_DIR
# OUT_DIR keeps newcard.img + bootroot\ for the Linux check (check-newcard-linux.sh).
param([Parameter(Mandatory = $true)][string]$Zip, [Parameter(Mandatory = $true)][string]$Original,
      [Parameter(Mandatory = $true)][string]$Out)
$ErrorActionPreference = "Stop"
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
Import-Module (Join-Path $here "..\NzeusRk3326.psm1") -Force
$fail = 0
function Check([string]$name, [bool]$ok, [string]$d = "") { if ($ok) { "PASS $name" } else { "FAIL $name $d"; $script:fail++ } }
if (Test-Path $Out) { Remove-Item -Recurse -Force $Out }
New-Item -ItemType Directory $Out | Out-Null
Add-Type -AssemblyName System.IO.Compression.FileSystem
[IO.Compression.ZipFile]::ExtractToDirectory((Resolve-Path $Zip).Path, (Join-Path $Out "rel"))
$rel = (Get-ChildItem (Join-Path $Out "rel") -Directory | Select-Object -First 1).FullName
Check "zip_has_what_people_click" ((Test-Path "$rel\install-new-card.bat") -and (Test-Path "$rel\install.bat") -and
    (Test-Path "$rel\more\installer\new-card.ps1") -and (Test-Path "$rel\more\installer\NzeusRk3326.psm1"))
Check "zip_has_no_console_files" (-not (Get-ChildItem $rel -Recurse -Include "bootarea.bin", "boot.img", "uInitrd", "logo.bmp"))

$console = Join-Path $Out "your-console"
[void](Save-RkConsoleFiles $Original $console)
$card = Join-Path $Out "newcard.img"
[IO.File]::WriteAllBytes($card, [byte[]]@()); & fsutil sparse setflag $card | Out-Null
$fs = [IO.File]::Open($card, "Open", "ReadWrite"); $fs.SetLength(15931539456); $fs.Close()
$t0 = Get-Date
Write-RkNewCard -Path $card -ConsoleDir $console -Release $rel
$secs = [int]((Get-Date) - $t0).TotalSeconds
Check "new_card_written_and_read_back" ((Get-RkCardKind $card) -eq "nzeus") "($secs s)"
$root = Join-Path $Out "bootroot"; New-Item -ItemType Directory "$root\extlinux" -Force | Out-Null
Copy-Item "$rel\card\boot\extlinux\extlinux.conf" "$root\extlinux\extlinux.conf"   # (stands in for the stock one)
$v = Install-RkBootFiles -Root $root -Release $rel
Check "boot_files_version_matches_zip" ($v -eq (Get-Content "$rel\card\boot\nzeus\VERSION" -Raw).Trim()) $v
"seconds to write + read back: $secs"
"RK3326 FULLSIZE: $(if ($fail) { 'FAILED' } else { 'ALL PASS' })"
if ($fail) { exit 1 }
