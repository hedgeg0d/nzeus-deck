# Full-size check of the RK3326 installer with the REAL release zip: a new "16 GB card"
# (a sparse image file) is written from the console's original card image (only read),
# exactly as install-new-card.bat does, minus Windows' disk handling. No admin, no card.
#   powershell -NoProfile -ExecutionPolicy Bypass -File tests\test-installer-rk3326-fullsize.ps1 RELEASE.zip ORIGINAL.img OUT_DIR
# OUT_DIR keeps newcard.img + bootroot\ for the Linux check (check-newcard-linux.sh).
# -LoaderOnly: ORIGINAL is instead a card that starts the console with another system
# (e.g. ArkOS4Clone): only its start-up loader is used (the original-card-lost route).
# -Standalone: uses the module and both boot images from the ZIP, with no ORIGINAL.
#   pwsh -NoProfile -File test-installer-rk3326-fullsize.ps1 -Zip RELEASE.zip -Out NEW_DIR -Standalone
param([Parameter(Mandatory = $true)][string]$Zip, [string]$Original,
      [Parameter(Mandatory = $true)][string]$Out, [switch]$LoaderOnly, [switch]$Standalone)
$ErrorActionPreference = "Stop"
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
if ($Standalone -and ($LoaderOnly -or $Original)) { throw "Standalone takes only the ZIP and a new output directory." }
if (-not $Standalone -and -not $Original) { throw "The original card image is required for this test mode." }
$fail = 0
function Check([string]$name, [bool]$ok, [string]$d = "") { if ($ok) { "PASS $name" } else { "FAIL $name $d"; $script:fail++ } }
if (Test-Path -LiteralPath $Out) {
    if ($Standalone) { throw "Choose a new output directory. This directory already exists: $Out" }
    Remove-Item -LiteralPath $Out -Recurse -Force
}
New-Item -ItemType Directory $Out | Out-Null
Add-Type -AssemblyName System.IO.Compression.FileSystem
[IO.Compression.ZipFile]::ExtractToDirectory((Resolve-Path $Zip).Path, (Join-Path $Out "rel"))
$rel = (Get-ChildItem (Join-Path $Out "rel") -Directory | Select-Object -First 1).FullName
Check "zip_has_what_people_click" ((Test-Path "$rel\install-new-card.bat") -and (Test-Path "$rel\install.bat") -and
    (Test-Path "$rel\more\installer\new-card.ps1") -and (Test-Path "$rel\more\installer\NzeusRk3326.psm1"))
Check "zip_has_no_console_files" (-not (Get-ChildItem $rel -Recurse -Include "bootarea.bin", "boot.img", "uInitrd", "logo.bmp"))

$console = Join-Path $Out "your-console"
if ($Standalone) {
    Import-Module (Join-Path $rel "more/installer/NzeusRk3326.psm1") -Force
    if (-not (Test-RkStandaloneRelease $rel)) { throw "The ZIP does not advertise a standalone install." }
} else {
    Import-Module (Join-Path $here "../NzeusRk3326.psm1") -Force
    if ($LoaderOnly) { [void](Save-RkLoaderOnly $Original $console) } else { [void](Save-RkConsoleFiles $Original $console) }
}
$card = Join-Path $Out "newcard.img"
[IO.File]::WriteAllBytes($card, [byte[]]@())
if ([IO.Path]::DirectorySeparatorChar -eq '\') { & fsutil sparse setflag $card | Out-Null }
$fs = [IO.File]::Open($card, "Open", "ReadWrite"); $fs.SetLength(15931539456); $fs.Close()
$t0 = Get-Date
if ($Standalone) { Write-RkNewCard -Path $card -Release $rel -Standalone }
else { Write-RkNewCard -Path $card -ConsoleDir $console -Release $rel }
$secs = [int]((Get-Date) - $t0).TotalSeconds
Check "new_card_written_and_read_back" ((Get-RkCardKind $card) -eq "nzeus") "($secs s)"
if ($Standalone) {
    Check "standalone_used_no_source_or_windows_boot_copy" (-not (Test-Path -LiteralPath $console) -and
        -not (Test-Path -LiteralPath (Join-Path $Out "bootroot")))
    "seconds to write + read back: $secs"
    "RK3326 STANDALONE FULLSIZE: $(if ($fail) { 'FAILED' } else { 'ALL PASS' })"
    if ($fail) { exit 1 }
    return
}
$root = Join-Path $Out "bootroot"; New-Item -ItemType Directory "$root\extlinux" -Force | Out-Null
if ($LoaderOnly) {
    $v = Install-RkBootFiles -Root $root -Release $rel -BootIni            # (an empty boot partition)
    $ini = [IO.File]::ReadAllText("$root\boot.ini")
    $append = ([IO.File]::ReadAllLines("$rel\card\boot\extlinux\extlinux.conf") | Where-Object { $_ -like "  APPEND *" }) -replace '^  APPEND ', ''
    Check "boot_ini_starts_with_the_loaders_magic" ($ini.StartsWith("odroidgoa-uboot-config`n"))
    Check "boot_ini_same_kernel_line_as_extlinux" ($ini.Contains("setenv bootargs `"$append`"`n")) $append
    Check "boot_ini_loads_nzeus_kernel_and_board_file" ($ini.Contains("nzeus/Image") -and $ini.Contains("nzeus/rk3326-r36s-v12.dtb") -and $ini.Contains("booti "))
    Check "boot_ini_unix_line_ends" (-not $ini.Contains("`r"))
} else {
    Copy-Item "$rel\card\boot\extlinux\extlinux.conf" "$root\extlinux\extlinux.conf"   # (stands in for the stock one)
    $v = Install-RkBootFiles -Root $root -Release $rel
}
Check "boot_files_version_matches_zip" ($v -eq (Get-Content "$rel\card\boot\nzeus\VERSION" -Raw).Trim()) $v
"seconds to write + read back: $secs"
"RK3326 FULLSIZE: $(if ($fail) { 'FAILED' } else { 'ALL PASS' })"
if ($fail) { exit 1 }
