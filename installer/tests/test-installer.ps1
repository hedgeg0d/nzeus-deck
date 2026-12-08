# Tests for installer\NzeusCard.psm1. No admin rights, no card: fake card IMAGES
# (only sector 0, the FAT32 boot sector and the top folder are real) and plain folders.
#   powershell -NoProfile -ExecutionPolicy Bypass -File installer\tests\test-installer.ps1
$ErrorActionPreference = "Stop"
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
Import-Module (Join-Path $here "..\NzeusCard.psm1") -Force
$script:failures = @()
$script:total = 0
function Check([string]$name, [bool]$ok, [string]$detail = "") {
    $script:total++
    if ($ok) { Write-Output "PASS $name" } else { Write-Output "FAIL $name $detail"; $script:failures += $name }
}
$tmp = Join-Path ([IO.Path]::GetTempPath()) ("nzpub-installer-" + [guid]::NewGuid().ToString("N").Substring(0, 8))
New-Item -ItemType Directory $tmp | Out-Null

# ---- fixtures ----
function Set-U16($b, $o, $v) { $b[$o] = $v -band 0xFF; $b[$o + 1] = ($v -shr 8) -band 0xFF }
function Set-U32($b, $o, [long]$v) { for ($i = 0; $i -lt 4; $i++) { $b[$o + $i] = ($v -shr (8 * $i)) -band 0xFF } }
# A fake card image: MBR (one FAT32 partition at 2048), FAT32 boot sector, top folder with CUBEGM.
function New-FakeCardImage([string]$path, [switch]$Open, [switch]$NoCubegm, [switch]$TwoPartitions, [switch]$BootCode) {
    # -BootCode: like the real 16 GB stock card - start-up code in sector 0, FAT32 at sector 32
    $start = if ($BootCode) { 32 } else { 2048 }; $count = 65536; $reserved = 32; $fatSize = 512
    $fs = [IO.File]::Open($path, [IO.FileMode]::Create)
    try {
        $fs.SetLength(([long]$start + $count) * 512)
        $mbr = New-Object byte[] 512
        Set-U32 $mbr 440 0x1234ABCD
        $mbr[446 + 4] = 0x0C; Set-U32 $mbr (446 + 8) $start; Set-U32 $mbr (446 + 12) $count
        if ($TwoPartitions) { $mbr[462 + 4] = 0x83; Set-U32 $mbr (462 + 8) 9000; Set-U32 $mbr (462 + 12) 100 }
        $mbr[510] = 0x55; $mbr[511] = 0xAA
        if ($BootCode) { for ($i = 0; $i -lt 440; $i++) { $mbr[$i] = ($i * 7 + 3) -band 0xFF } }
        if (-not $Open) { $mbr = Switch-R36sScramble $mbr }
        $fs.Position = 0; $fs.Write($mbr, 0, 512)
        $boot = New-Object byte[] 512
        Set-U16 $boot 11 512; $boot[13] = 1; Set-U16 $boot 14 $reserved; $boot[16] = 2
        Set-U32 $boot 0x1C $start; Set-U32 $boot 0x20 $count; Set-U32 $boot 36 $fatSize; Set-U32 $boot 44 2
        $t = [Text.Encoding]::ASCII.GetBytes("FAT32   "); [Array]::Copy($t, 0, $boot, 0x52, 8)
        $boot[510] = 0x55; $boot[511] = 0xAA
        $fs.Position = [long]$start * 512; $fs.Write($boot, 0, 512)
        $root = New-Object byte[] 512
        $name = if ($NoCubegm) { "PHOTOS     " } else { "CUBEGM     " }
        $n = [Text.Encoding]::ASCII.GetBytes($name); [Array]::Copy($n, 0, $root, 0, 11); $root[11] = 0x10
        $fs.Position = ([long]$start + $reserved + 2 * $fatSize) * 512; $fs.Write($root, 0, 512)
    } finally { $fs.Close() }
    return $path
}
# What a stock card's FAT32 holds (only what the installer cares about).
function New-StockFolder([string]$path) {
    New-Item -ItemType Directory (Join-Path $path "cubegm") -Force | Out-Null
    [IO.File]::WriteAllBytes((Join-Path $path "cubegm\advapi32.dll"), [Text.Encoding]::ASCII.GetBytes("stock kernel"))
    [IO.File]::WriteAllBytes((Join-Path $path "cubegm\ApplicationFrame.dll"), [Text.Encoding]::ASCII.GetBytes("stock avp"))
    [IO.File]::WriteAllBytes((Join-Path $path "cubegm\Bubbles.scr"), [Text.Encoding]::ASCII.GetBytes("stock dtb"))
    [IO.File]::WriteAllBytes((Join-Path $path "cubegm\xgame-logo.bmp"), [Text.Encoding]::ASCII.GetBytes("stock start-up picture"))
    New-Item -ItemType Directory (Join-Path $path "games") -Force | Out-Null
    [IO.File]::WriteAllBytes((Join-Path $path "games\game.nes"), [byte[]](1, 2, 3))
    return $path
}
# A release's card\ folder (small stand-ins for the real 3.5 GiB / 1 GiB images).
function New-Release([string]$path, [string]$version = "v1") {
    $c = Join-Path $path "card"
    New-Item -ItemType Directory (Join-Path $c "cubegm") -Force | Out-Null
    New-Item -ItemType Directory (Join-Path $c "nzeus") -Force | Out-Null
    [IO.File]::WriteAllBytes((Join-Path $c "cubegm\advapi32.dll"), [Text.Encoding]::ASCII.GetBytes("nzeus kernel $version"))
    [IO.File]::WriteAllBytes((Join-Path $c "cubegm\ApplicationFrame.dll"), [Text.Encoding]::ASCII.GetBytes("nzeus avp stand-in"))
    [IO.File]::WriteAllBytes((Join-Path $c "cubegm\xgame-logo.bmp"), [Text.Encoding]::ASCII.GetBytes("NZEUS start-up picture"))
    $root = New-Object byte[] 1048576; $root[0] = [byte][char]$version[1]
    [IO.File]::WriteAllBytes((Join-Path $c "nzeus\nzroot.img"), $root)
    [IO.File]::WriteAllBytes((Join-Path $c "nzeus\nzdata.img"), (New-Object byte[] 524288))
    Set-Content -Path (Join-Path $c "nzeus\VERSION") -Value $version -NoNewline
    return $path
}
function Hash([string]$p) { (Get-FileHash -Algorithm SHA256 $p).Hash }
function Sector0([string]$img) { $fs = [IO.File]::OpenRead($img); try { $b = New-Object byte[] 512; [void]$fs.Read($b, 0, 512); $b } finally { $fs.Close() } }

$rel = New-Release (Join-Path $tmp "rel1") "v1"
$rel2 = New-Release (Join-Path $tmp "rel2") "v2"
$big = 100GB

# 1. only real R36S cards are offered
$imgs = @(
    (New-FakeCardImage (Join-Path $tmp "card.img")),
    (New-FakeCardImage (Join-Path $tmp "stick.img") -NoCubegm),
    (New-FakeCardImage (Join-Path $tmp "two.img") -TwoPartitions))
$found = @(Get-R36sCards -DiskImages $imgs)
Check "test_finds_only_r36s_cards" ($found.Count -eq 1 -and $found[0].Image -eq $imgs[0] -and $found[0].State -eq "closed") "found $($found.Count)"
# the real 16 GB stock card (2026-11-18): start-up code in sector 0, FAT32 at sector 32
$real16 = New-FakeCardImage (Join-Path $tmp "real16.img") -BootCode
$found = @(Get-R36sCards -DiskImages @($real16))
Check "test_finds_card_with_boot_code" ($found.Count -eq 1 -and $found[0].State -eq "closed") "found $($found.Count)"

# 2-3. fresh install: layout, backups
$card = New-StockFolder (Join-Path $tmp "fresh")
$before = @{ k = (Hash "$card\cubegm\advapi32.dll"); a = (Hash "$card\cubegm\ApplicationFrame.dll") }
Install-NzeusFiles -Root $card -Release $rel -FreeBytes $big | Out-Null
$want = @("cubegm\advapi32.dll", "cubegm\ApplicationFrame.dll", "nzeus\nzroot.img", "nzeus\nzdata.img", "nzeus\VERSION")
$ok = $true
foreach ($f in $want) { if ((Hash "$card\$f") -ne (Hash "$rel\card\$f")) { $ok = $false } }
Check "test_fresh_install_layout" ($ok -and (Test-Path "$card\nzeus\install-log.txt") -and (Test-Path "$card\games\game.nes"))
Check "test_backup_holds_originals" (((Hash "$card\nzeus\backup\advapi32.dll") -eq $before.k) -and
    ((Hash "$card\nzeus\backup\ApplicationFrame.dll") -eq $before.a) -and (Test-Path "$card\nzeus\backup\SHA256SUMS"))

# 4. second run with a newer release = update: system replaced, the user's data kept
[IO.File]::WriteAllBytes("$card\nzeus\nzdata.img", [Text.Encoding]::ASCII.GetBytes("my files"))
Install-NzeusFiles -Root $card -Release $rel2 -FreeBytes $big | Out-Null
Check "test_second_run_updates_keeps_data" (((Hash "$card\nzeus\nzroot.img") -eq (Hash "$rel2\card\nzeus\nzroot.img")) -and
    ([IO.File]::ReadAllText("$card\nzeus\nzdata.img") -eq "my files") -and ((Hash "$card\nzeus\backup\advapi32.dll") -eq $before.k))

# 5-6. uninstall: originals back byte for byte, data kept unless asked
Uninstall-NzeusFiles -Root $card | Out-Null
Check "test_uninstall_restores_byte_identical" (((Hash "$card\cubegm\advapi32.dll") -eq $before.k) -and
    ((Hash "$card\cubegm\ApplicationFrame.dll") -eq $before.a) -and -not (Test-Path "$card\nzeus\nzroot.img") -and -not (Test-Path "$card\nzeus\VERSION"))
Check "test_uninstall_keeps_data_by_default" ([IO.File]::ReadAllText("$card\nzeus\nzdata.img") -eq "my files")

# 7. a folder without cubegm is refused and left alone
$stick = Join-Path $tmp "stickfolder"; New-Item -ItemType Directory $stick | Out-Null
$threw = $false; try { Install-NzeusFiles -Root $stick -Release $rel -FreeBytes $big } catch { $threw = $_.Exception.Message -like "*not an R36S card*" }
Check "test_not_r36s_card_refused" ($threw -and @(Get-ChildItem $stick).Count -eq 0)

# 8. too little space: refused with the exact message, the card closed again, nothing copied
$img = New-FakeCardImage (Join-Path $tmp "full.img")
$full = New-StockFolder (Join-Path $tmp "full")
$msg = Invoke-NzeusInstall -DiskImage $img -Root $full -Release $rel -FreeBytes 1MB
Check "test_refuses_low_space_and_recloses" (($msg -like "Not enough free space: NZEUS needs * GB, the card has * GB free.") -and
    ((Get-R36sCards -DiskImages @($img))[0].State -eq "closed") -and -not (Test-Path "$full\nzeus")) $msg

# 9. interrupted after two files: a rerun finishes, no half files left
$cut = New-StockFolder (Join-Path $tmp "cut")
try { Install-NzeusFiles -Root $cut -Release $rel -FreeBytes $big -FailAfterFiles 2 | Out-Null } catch { }
$midVersion = Test-Path "$cut\nzeus\VERSION"
Install-NzeusFiles -Root $cut -Release $rel -FreeBytes $big | Out-Null
$parts = @(Get-ChildItem $cut -Recurse -Filter "*.part")
Check "test_install_resumes_after_interrupt" ((-not $midVersion) -and $parts.Count -eq 0 -and
    ((Hash "$cut\cubegm\advapi32.dll") -eq (Hash "$rel\card\cubegm\advapi32.dll")) -and
    ((Hash "$cut\nzeus\backup\advapi32.dll") -eq $before.k))

# 10. a card that was left open (old tool, crash) is closed at the end
$openImg = New-FakeCardImage (Join-Path $tmp "open.img") -Open
$openRoot = New-StockFolder (Join-Path $tmp "openroot")
$msg = Invoke-NzeusInstall -DiskImage $openImg -Root $openRoot -Release $rel -FreeBytes $big
Check "test_open_card_is_closed_at_end" (((Get-R36sCards -DiskImages @($openImg))[0].State -eq "closed") -and $msg -like "Done.*") $msg

# 11. Bubbles.scr is never touched by install, update or uninstall
$b = New-StockFolder (Join-Path $tmp "bubbles")
$bh = Hash "$b\cubegm\Bubbles.scr"; $bt = (Get-Item "$b\cubegm\Bubbles.scr").LastWriteTimeUtc
Install-NzeusFiles -Root $b -Release $rel -FreeBytes $big | Out-Null
Install-NzeusFiles -Root $b -Release $rel2 -FreeBytes $big | Out-Null
Uninstall-NzeusFiles -Root $b | Out-Null
Check "test_bubbles_never_touched" (((Hash "$b\cubegm\Bubbles.scr") -eq $bh) -and ((Get-Item "$b\cubegm\Bubbles.scr").LastWriteTimeUtc -eq $bt))

# ---- final-review fixes ----
# R1. a card installed by hand (backup files, no SHA256SUMS) keeps its stock backup on the next install
$hand = New-StockFolder (Join-Path $tmp "hand")
New-Item -ItemType Directory "$hand\nzeus\backup" -Force | Out-Null
Copy-Item "$hand\cubegm\advapi32.dll" "$hand\nzeus\backup\advapi32.dll"; Copy-Item "$hand\cubegm\ApplicationFrame.dll" "$hand\nzeus\backup\ApplicationFrame.dll"
Copy-Item "$rel\card\cubegm\advapi32.dll" "$hand\cubegm\advapi32.dll" -Force; Copy-Item "$rel\card\cubegm\ApplicationFrame.dll" "$hand\cubegm\ApplicationFrame.dll" -Force
Install-NzeusFiles -Root $hand -Release $rel2 -FreeBytes $big | Out-Null
Check "test_hand_installed_backup_kept" (((Hash "$hand\nzeus\backup\advapi32.dll") -eq $before.k) -and (Test-Path "$hand\nzeus\backup\SHA256SUMS"))

# R2. NZEUS on the card but no backup at all: refuse, change nothing (never back up NZEUS as "stock")
$nob = New-StockFolder (Join-Path $tmp "nobackup")
Copy-Item "$rel\card\cubegm\advapi32.dll" "$nob\cubegm\advapi32.dll" -Force
# (an OLDER NZEUS kernel can't be recognised without the key: it is recognised by what it left in nzeus/)
New-Item -ItemType Directory "$nob\nzeus" -Force | Out-Null; [IO.File]::WriteAllBytes("$nob\nzeus\nzdata.img", [byte[]](1, 2))
$threw = ""; try { Install-NzeusFiles -Root $nob -Release $rel2 -FreeBytes $big | Out-Null } catch { $threw = $_.Exception.Message }
Check "test_refuses_when_nzeus_but_no_backup" ($threw -like "*saved stock files*" -and -not (Test-Path "$nob\nzeus\backup")) $threw

# R3. a stale half copy from a pulled card is cleared before the space check
$st = New-StockFolder (Join-Path $tmp "stale")
New-Item -ItemType Directory "$st\nzeus" -Force | Out-Null
[IO.File]::WriteAllBytes("$st\nzeus\nzroot.img.part", (New-Object byte[] 2097152))
# free space is ~1 MB short UNLESS the 2 MB leftover counts as space NZEUS can take back
$threw = ""; try { Install-NzeusFiles -Root $st -Release $rel -FreeBytes (100MB + 600000) | Out-Null } catch { $threw = $_.Exception.Message }
Check "test_stale_part_removed" ((@(Get-ChildItem $st -Recurse -Filter "*.part").Count -eq 0) -and (Test-Path "$st\nzeus\VERSION")) $threw

# R4. cut off during the copies: NOTHING under the real names changed yet (no mixed versions)
$mix = New-StockFolder (Join-Path $tmp "mix")
try { Install-NzeusFiles -Root $mix -Release $rel -FreeBytes $big -FailAfterFiles 3 | Out-Null } catch { }
Check "test_interrupted_copy_changes_nothing" (((Hash "$mix\cubegm\advapi32.dll") -eq $before.k) -and
    ((Hash "$mix\cubegm\ApplicationFrame.dll") -eq $before.a) -and -not (Test-Path "$mix\nzeus\nzroot.img") -and -not (Test-Path "$mix\nzeus\VERSION"))

# R5. the read-back check catches a file that isn't what the release has
$rb = New-StockFolder (Join-Path $tmp "readback")
Install-NzeusFiles -Root $rb -Release $rel -FreeBytes $big | Out-Null
[IO.File]::WriteAllBytes("$rb\nzeus\nzroot.img", [byte[]](9, 9, 9))
$threw = ""; try { Test-NzeusFiles -Root $rb -Release $rel } catch { $threw = $_.Exception.Message }
Check "test_readback_check_catches_bad_copy" ($threw -like "*nzroot.img*") $threw

# R6. any failure half-way: the card is closed and the message says what to do
$fimg = New-FakeCardImage (Join-Path $tmp "fail.img")
$froot = New-StockFolder (Join-Path $tmp "failroot")
$msg = Invoke-NzeusInstall -DiskImage $fimg -Root $froot -Release $rel -FreeBytes $big -FailAfterFiles 2
Check "test_failed_install_message_says_rerun" (($msg -like "*run install.bat again*") -and ((Get-R36sCards -DiskImages @($fimg))[0].State -eq "closed")) $msg

# R7. uninstall that fails (no backup) still closes the card
$uimg = New-FakeCardImage (Join-Path $tmp "uninst.img")
$uroot = New-StockFolder (Join-Path $tmp "uninstroot")
$msg = Invoke-NzeusUninstall -DiskImage $uimg -Root $uroot
Check "test_uninstall_failure_closes_card" (((Get-R36sCards -DiskImages @($uimg))[0].State -eq "closed") -and $msg -like "*No NZEUS backup*") $msg

# ---- a full stock card: the installer removes the games itself (the card is closed, so a
# Windows user can't delete them by hand) ----
function Add-Games([string]$root) {
    New-Item -ItemType Directory "$root\GBA", "$root\MAME\images", "$root\roms", "$root\rootfs", "$root\BGM", "$root\mystuff" -Force | Out-Null
    [IO.File]::WriteAllBytes("$root\GBA\a.zip", (New-Object byte[] 2097152))           # 2 MB of "games"
    [IO.File]::WriteAllBytes("$root\MAME\images\p.png", (New-Object byte[] 1048576))   # 1 MB
    [IO.File]::WriteAllBytes("$root\roms\b.nes", (New-Object byte[] 1048576))          # 1 MB
    [IO.File]::WriteAllBytes("$root\rootfs\sys.bin", [byte[]](1, 2))                   # console files: keep
    [IO.File]::WriteAllBytes("$root\BGM\m.mp3", [byte[]](3, 4))
    [IO.File]::WriteAllBytes("$root\mystuff\f.txt", [byte[]](5, 6))                    # unknown folder: keep
}
# G1. only game folders are emptied; the folders themselves, the console's files and unknown folders stay
$g = New-StockFolder (Join-Path $tmp "games1"); Add-Games $g
$freed = Remove-NzeusGames -Root $g
Check "test_remove_games_keeps_console_files" (($freed -eq 4194304 -or $freed -eq 4194307) -and
    (Test-Path "$g\GBA") -and (Test-Path "$g\MAME") -and (Test-Path "$g\roms") -and
    @(Get-ChildItem "$g\GBA", "$g\MAME", "$g\roms" -Force).Count -eq 0 -and
    (Test-Path "$g\rootfs\sys.bin") -and (Test-Path "$g\BGM\m.mp3") -and (Test-Path "$g\mystuff\f.txt") -and
    ((Hash "$g\cubegm\advapi32.dll") -eq $before.k)) "freed=$freed"

# G2. too little space, -RemoveGames: the stock boot files are saved FIRST, then the games go, then NZEUS goes on
$need = 100MB + (Get-ChildItem "$rel\card" -Recurse -File | Measure-Object Length -Sum).Sum
$g2 = New-StockFolder (Join-Path $tmp "games2"); Add-Games $g2
$threw = ""; try { Install-NzeusFiles -Root $g2 -Release $rel -FreeBytes ($need - 1MB) | Out-Null } catch { $threw = $_.Exception.Message }
$keptGames = Test-Path "$g2\GBA\a.zip"
Install-NzeusFiles -Root $g2 -Release $rel -FreeBytes ($need - 1MB) -RemoveGames | Out-Null
$log = Get-Content "$g2\nzeus\install-log.txt"
$iSaved = [array]::FindIndex([string[]]$log, [Predicate[string]] { param($l) $l -like "*saved the stock*" })
$iGames = [array]::FindIndex([string[]]$log, [Predicate[string]] { param($l) $l -like "*removed the games*" })
Check "test_remove_games_makes_room" (($threw -like "Not enough free space*") -and $keptGames -and
    -not (Test-Path "$g2\GBA\a.zip") -and (Test-Path "$g2\nzeus\VERSION") -and
    ((Hash "$g2\nzeus\backup\advapi32.dll") -eq $before.k) -and $iSaved -ge 0 -and $iGames -gt $iSaved) "$threw | $($log -join ' / ')"

# G3. even the games aren't enough: refused BEFORE anything is deleted
$g3 = New-StockFolder (Join-Path $tmp "games3"); Add-Games $g3
$threw = ""; try { Install-NzeusFiles -Root $g3 -Release $rel -FreeBytes 1MB -RemoveGames | Out-Null } catch { $threw = $_.Exception.Message }
Check "test_remove_games_refused_when_not_enough" (($threw -like "*even without the games*bigger*") -and
    (Test-Path "$g3\GBA\a.zip") -and (Test-Path "$g3\roms\b.nes") -and -not (Test-Path "$g3\nzeus")) $threw

# G4. the whole run with -RemoveGames: done, and the card is closed again
$gimg = New-FakeCardImage (Join-Path $tmp "games4.img")
$g4 = New-StockFolder (Join-Path $tmp "games4"); Add-Games $g4
$msg = Invoke-NzeusInstall -DiskImage $gimg -Root $g4 -Release $rel -FreeBytes ($need - 1MB) -RemoveGames
Check "test_invoke_remove_games" (($msg -like "Done.*") -and ((Get-R36sCards -DiskImages @($gimg))[0].State -eq "closed") -and
    -not (Test-Path "$g4\GBA\a.zip")) $msg

# G5. install.ps1 offers to remove the games when the card is full (asks first, Y only)
$ip = Get-Content (Join-Path (Join-Path $here "..") "install.ps1") -Raw
Check "test_install_script_offers_game_removal" (($ip -match 'Not enough free space') -and ($ip -match '-RemoveGames') -and
    ($ip -match 'Read-Host'))

# H1. real card, 2026-11-18 (twice): after a big copy, writing sector 0 worked but Windows then
# said "Access to the path is denied" when the handle was closed. The card state is judged by
# reading the card back, so the install finishes ("Done.") and the card ends up closed.
$himg = New-FakeCardImage (Join-Path $tmp "closethrows.img")
$hroot = New-StockFolder (Join-Path $tmp "closethrows")
Set-NzeusTestHook -CloseThrows $true
try { $msg = Invoke-NzeusInstall -DiskImage $himg -Root $hroot -Release $rel -FreeBytes $big } finally { Set-NzeusTestHook -CloseThrows $false }
Check "test_close_complaint_after_write_is_ignored" (($msg -like "Done.*") -and
    ((Get-R36sCards -DiskImages @($himg))[0].State -eq "closed")) $msg

# H2. real card, 2026-11-18 19:46: right after closing it, Windows refused the write that opens
# it again ("Flush": Access to the path is denied) while it was still looking at the card's
# changed layout. The sector-0 write is tried again after a pause, so the install finishes.
$wimg = New-FakeCardImage (Join-Path $tmp "writedenied.img")
$wroot = New-StockFolder (Join-Path $tmp "writedenied")
Set-NzeusTestHook -WriteDeniedTimes 2
try { $msg = Invoke-NzeusInstall -DiskImage $wimg -Root $wroot -Release $rel -FreeBytes $big } finally { Set-NzeusTestHook -WriteDeniedTimes 0 }
Check "test_sector0_write_retried_when_windows_refuses" (($msg -like "Done.*") -and
    ((Get-R36sCards -DiskImages @($wimg))[0].State -eq "closed")) $msg
# ... and when Windows never lets go, the message says what to do and the card is not half done
$nimg = New-FakeCardImage (Join-Path $tmp "neverwrites.img")
$nroot = New-StockFolder (Join-Path $tmp "neverwrites")
Set-NzeusTestHook -WriteDeniedTimes 1000
try { $msg = Invoke-NzeusInstall -DiskImage $nimg -Root $nroot -Release $rel -FreeBytes $big } finally { Set-NzeusTestHook -WriteDeniedTimes 0 }
Check "test_sector0_write_refused_for_good_is_reported" (($msg -like "*run install.bat again*") -and
    ((Get-R36sCards -DiskImages @($nimg))[0].State -eq "closed")) $msg

# ---- the start-up picture (cubegm\xgame-logo.bmp): the console shows it at power-on ----
# L1. install: the stock picture is saved first, then the NZEUS one goes on; uninstall puts the stock one back
$lg = New-StockFolder (Join-Path $tmp "logo1")
$stockLogo = Hash "$lg\cubegm\xgame-logo.bmp"
Install-NzeusFiles -Root $lg -Release $rel -FreeBytes $big | Out-Null
$sums = @(Get-Content "$lg\nzeus\backup\SHA256SUMS")
$installed = ((Hash "$lg\cubegm\xgame-logo.bmp") -eq (Hash "$rel\card\cubegm\xgame-logo.bmp")) -and
    ((Hash "$lg\nzeus\backup\xgame-logo.bmp") -eq $stockLogo) -and ($sums -match 'xgame-logo\.bmp$').Count -eq 1
$readback = $true; try { Test-NzeusFiles -Root $lg -Release $rel } catch { $readback = $false }
Uninstall-NzeusFiles -Root $lg | Out-Null
Check "test_logo_saved_installed_and_restored" ($installed -and $readback -and ((Hash "$lg\cubegm\xgame-logo.bmp") -eq $stockLogo)) ($sums -join ' / ')

# L2. a card installed by an older release (backup of 2 files, stock picture still on): the update
# saves the stock picture now, puts the NZEUS one on, and uninstall still brings the stock one back
$lo = New-StockFolder (Join-Path $tmp "logo-old")
$oldStock = Hash "$lo\cubegm\xgame-logo.bmp"
New-Item -ItemType Directory "$lo\nzeus\backup" -Force | Out-Null
foreach ($n in "advapi32.dll", "ApplicationFrame.dll") { Copy-Item "$lo\cubegm\$n" "$lo\nzeus\backup\$n" }
Set-Content "$lo\nzeus\backup\SHA256SUMS" -Value @("advapi32.dll", "ApplicationFrame.dll" | ForEach-Object { "$((Get-FileHash -Algorithm SHA256 "$lo\nzeus\backup\$_").Hash.ToLower())  $_" })
foreach ($f in "advapi32.dll", "ApplicationFrame.dll") { Copy-Item "$rel\card\cubegm\$f" "$lo\cubegm\$f" -Force }
Set-Content "$lo\nzeus\VERSION" -Value "v0" -NoNewline
$threw = ""; try { Install-NzeusFiles -Root $lo -Release $rel2 -FreeBytes $big | Out-Null } catch { $threw = $_.Exception.Message }
$mid = ((Hash "$lo\cubegm\xgame-logo.bmp") -eq (Hash "$rel2\card\cubegm\xgame-logo.bmp")) -and ((Hash "$lo\nzeus\backup\xgame-logo.bmp") -eq $oldStock)
Uninstall-NzeusFiles -Root $lo | Out-Null
Check "test_logo_added_on_update_of_older_card" (-not $threw -and $mid -and ((Hash "$lo\cubegm\xgame-logo.bmp") -eq $oldStock) -and
    ((Hash "$lo\cubegm\advapi32.dll") -eq $before.k)) $threw

# L3. the NZEUS picture is already on the card but no saved stock one (can't know the stock picture):
# install still works and never saves NZEUS's picture as "stock"
$ln = New-StockFolder (Join-Path $tmp "logo-nzeus")
Copy-Item "$rel\card\cubegm\xgame-logo.bmp" "$ln\cubegm\xgame-logo.bmp" -Force
$threw = ""; try { Install-NzeusFiles -Root $ln -Release $rel -FreeBytes $big | Out-Null } catch { $threw = $_.Exception.Message }
Check "test_logo_never_backs_up_nzeus_picture" (-not $threw -and -not (Test-Path "$ln\nzeus\backup\xgame-logo.bmp") -and
    (Test-Path "$ln\nzeus\VERSION")) $threw

# ---- collect-logs.bat: NZEUS's logs off a closed card, for a bug report ----
# C1. the logs are copied to a new folder, the card's files stay exactly as they were, the card is closed
$cimg = New-FakeCardImage (Join-Path $tmp "logs.img")
$croot = New-StockFolder (Join-Path $tmp "logsroot")
New-Item -ItemType Directory "$croot\nzeus" -Force | Out-Null
Set-Content "$croot\nzeus\boot-log.txt" -Value "== NZEUS boot log, part 1 ==" -NoNewline
Set-Content "$croot\nzeus\boot-log-previous.txt" -Value "the start before" -NoNewline
Set-Content "$croot\nzeus\install-log.txt" -Value "installed NZEUS Deck v1" -NoNewline
Set-Content "$croot\nzeus\VERSION" -Value "v1" -NoNewline
$beforeHashes = @(Get-ChildItem "$croot\nzeus" -File | ForEach-Object { Hash $_.FullName })
$dest = Join-Path $tmp "collected"
# ---- add-games.bat: the user's games into nzeus\games\roms\<system> ----
$aimg = Join-Path $tmp "add.img"; New-FakeCardImage $aimg
$aroot = Join-Path $tmp "addroot"; New-Item -ItemType Directory $aroot | Out-Null
$agames = Join-Path $tmp "games"
Check "test_add_games_folder_made" ((Initialize-NzeusGamesFolder $agames) -eq 0 -and (Test-Path (Join-Path $agames "psx")) -and (Test-Path (Join-Path $agames "sg1000")))
$msg = Invoke-NzeusAddGames -DiskImage $aimg -Root $aroot -Games $agames -FreeBytes 1GB
Check "test_add_games_empty_changes_nothing" (($msg -like "No games in the games folder yet*") -and -not (Test-Path "$aroot\nzeus")) $msg
Set-Content -LiteralPath (Join-Path $agames "psx\Game (Track 1).bin") -Value ("x" * 1000) -NoNewline
Set-Content -LiteralPath (Join-Path $agames "psx\Game.cue") -Value "FILE x" -NoNewline
Set-Content -LiteralPath (Join-Path $agames "snes\Other.sfc") -Value "y" -NoNewline
New-Item -ItemType Directory (Join-Path $agames "n64") | Out-Null
Set-Content -LiteralPath (Join-Path $agames "n64\x.z64") -Value "z" -NoNewline
$msg = Invoke-NzeusAddGames -DiskImage $aimg -Root $aroot -Games $agames -FreeBytes 1GB
Check "test_add_games_copies_to_roms_system" ((Test-Path -LiteralPath "$aroot\nzeus\games\roms\psx\Game (Track 1).bin") -and
    (Test-Path -LiteralPath "$aroot\nzeus\games\roms\psx\Game.cue") -and (Test-Path -LiteralPath "$aroot\nzeus\games\roms\snes\Other.sfc") -and
    -not (Test-Path "$aroot\nzeus\games\roms\n64") -and $msg -like "Done. Copied 3 file(s)*" -and $msg -like "*n64*" -and
    ((Get-R36sCards -DiskImages @($aimg))[0].State -eq "closed")) $msg
$msg = Invoke-NzeusAddGames -DiskImage $aimg -Root $aroot -Games $agames -FreeBytes 1GB
Check "test_add_games_again_skips_what_is_there" ($msg -like "Done. Copied 0 file(s)*3 were on the card already*") $msg
Set-Content -LiteralPath (Join-Path $agames "psx\Big.iso") -Value ("b" * 5000) -NoNewline
$msg = Invoke-NzeusAddGames -DiskImage $aimg -Root $aroot -Games $agames -FreeBytes 100
Check "test_add_games_no_room_copies_nothing" (($msg -like "Not enough room on the card*") -and -not (Test-Path "$aroot\nzeus\games\roms\psx\Big.iso") -and
    ((Get-R36sCards -DiskImages @($aimg))[0].State -eq "closed")) $msg

$msg = Invoke-NzeusCollectLogs -DiskImage $cimg -Root $croot -Dest $dest
$got = @(Get-ChildItem $dest -File -ErrorAction SilentlyContinue | ForEach-Object Name | Sort-Object)
$afterHashes = @(Get-ChildItem "$croot\nzeus" -File | ForEach-Object { Hash $_.FullName })
$want = @("boot-log.txt", "boot-log-previous.txt", "install-log.txt", "VERSION" | Sort-Object)
Check "test_collect_logs_copies_and_closes" (($got -join ",") -eq ($want -join ",") -and
    ([IO.File]::ReadAllText("$dest\boot-log.txt") -eq "== NZEUS boot log, part 1 ==") -and
    (($beforeHashes -join ",") -eq ($afterHashes -join ",")) -and
    ((Get-R36sCards -DiskImages @($cimg))[0].State -eq "closed") -and $msg -like "*$dest*") "$msg | $($got -join ',')"

# C2. a card without NZEUS logs: says so, copies nothing, card closed
$nimg2 = New-FakeCardImage (Join-Path $tmp "nologs.img")
$nroot2 = New-StockFolder (Join-Path $tmp "nologsroot")
$dest2 = Join-Path $tmp "collected2"
$msg = Invoke-NzeusCollectLogs -DiskImage $nimg2 -Root $nroot2 -Dest $dest2
Check "test_collect_logs_none_found" (($msg -like "*No NZEUS logs*") -and -not (Test-Path $dest2) -and
    ((Get-R36sCards -DiskImages @($nimg2))[0].State -eq "closed")) $msg

# C3. something fails half-way (the destination can't be made): the card is still closed again
$fimg2 = New-FakeCardImage (Join-Path $tmp "logsfail.img")
$froot2 = New-StockFolder (Join-Path $tmp "logsfailroot")
New-Item -ItemType Directory "$froot2\nzeus" -Force | Out-Null
Set-Content "$froot2\nzeus\boot-log.txt" -Value "x" -NoNewline
Set-Content (Join-Path $tmp "blocker") -Value "a file, not a folder" -NoNewline
$msg = Invoke-NzeusCollectLogs -DiskImage $fimg2 -Root $froot2 -Dest (Join-Path $tmp "blocker\sub")
Check "test_collect_logs_failure_closes_card" (((Get-R36sCards -DiskImages @($fimg2))[0].State -eq "closed") -and
    $msg -like "*collect-logs.bat again*") $msg

# ---- new (empty) cards: install-new-card.bat ----
# N1. the FAT32 layout fits the card, starts its data on a cluster boundary and has a big enough FAT
$layoutOk = $true; $layoutDetail = ""
foreach ($size in @(7948206080, 15931539456, 31914983424, 63864569856, 127865454592, 1TB)) {
    $L = Get-NewCardLayout $size
    $ok = ($L.Start -eq 2048) -and ((($L.Start + $L.Reserved + $L.Fats * $L.FatSize) % $L.SectorsPerCluster) -eq 0) -and
        ($L.FatSize * 128 -ge $L.Clusters + 2) -and ((($L.Start + $L.Count) * 512) -le $size) -and ($L.Clusters -ge 65525) -and
        (($L.Start + $L.Reserved + $L.Fats * $L.FatSize + $L.Clusters * $L.SectorsPerCluster) -le ($L.Start + $L.Count))
    if (-not $ok) { $layoutOk = $false; $layoutDetail += "$size; " }
}
$tooSmall = try { Get-NewCardLayout 512MB | Out-Null; "" } catch { $_.Exception.Message }
$tooBig = try { Get-NewCardLayout 3TB | Out-Null; "" } catch { $_.Exception.Message }
Check "test_new_card_layout" ($layoutOk -and $tooSmall -like "*too small*" -and $tooBig -like "*2 TB*") "$layoutDetail $tooSmall $tooBig"

# fixtures: an empty "new card" image (only its first megabytes are ever written) and a board file
function New-BlankImage([string]$path, [long]$size) { $fs = [IO.File]::Open($path, [IO.FileMode]::Create); try { $fs.SetLength($size) } finally { $fs.Close() }; return $path }
$boardFile = Join-Path $tmp "Bubbles.scr"
$bf = New-Object byte[] 300; [Array]::Copy([byte[]](0xD0, 0x0D, 0xFE, 0xED), $bf, 4); $bf[100] = 7
[IO.File]::WriteAllBytes($boardFile, $bf)

# N2. a new card: flagged + scrambled table, an R36S card afterwards, board file + NZEUS on it, closed
$nimg = New-BlankImage (Join-Path $tmp "newcard.img") 1536MB
$nroot = Join-Path $tmp "newcardroot"; New-Item -ItemType Directory $nroot | Out-Null
$msg = Invoke-NzeusNewCard -DiskImage $nimg -Release $rel -BoardFile $boardFile -Root $nroot -FreeBytes $big
$s0 = Sector0 $nimg
$plain = Switch-R36sScramble $s0
$state = @(Get-R36sCards -DiskImages @($nimg))
Check "test_new_card_install" (($msg -like "Done*") -and $s0[444] -eq 0x69 -and $s0[445] -eq 0x96 -and
    $plain[510] -eq 0x55 -and $plain[511] -eq 0xAA -and [BitConverter]::ToUInt32($plain, 454) -eq 2048 -and
    $state.Count -eq 1 -and $state[0].State -eq "closed" -and
    (Hash "$nroot\cubegm\Bubbles.scr") -eq (Hash $boardFile) -and
    (Get-Content "$nroot\nzeus\VERSION" -Raw) -eq "v1" -and (Test-Path "$nroot\nzeus\new-card") -and
    -not (Test-Path "$nroot\nzeus\backup")) "$msg | 444-445 $($s0[444]) $($s0[445])"

# N3. later updates with install.bat work on a new card; uninstall explains instead of breaking it
$v = Install-NzeusFiles -Root $nroot -Release $rel2 -FreeBytes $big
$un = try { Uninstall-NzeusFiles -Root $nroot; "" } catch { $_.Exception.Message }
Check "test_new_card_update_and_uninstall" ($v -eq "v2" -and -not (Test-Path "$nroot\nzeus\backup") -and
    $un -like "*install-new-card.bat*Nothing was changed*" -and (Test-Path "$nroot\nzeus\nzroot.img")) "$v | $un"

# N4. a file that isn't a board file is refused before the card is touched
$junk = Join-Path $tmp "junk.scr"; [IO.File]::WriteAllBytes($junk, (New-Object byte[] 300))
$jimg = New-BlankImage (Join-Path $tmp "junkcard.img") 1536MB
$jroot = Join-Path $tmp "junkroot"; New-Item -ItemType Directory $jroot | Out-Null
$msg = Invoke-NzeusNewCard -DiskImage $jimg -Release $rel -BoardFile $junk -Root $jroot -FreeBytes $big
$js0 = Sector0 $jimg
Check "test_new_card_refuses_bad_board_file" ($msg -like "*Nothing was changed*" -and ($js0 | Measure-Object -Sum).Sum -eq 0 -and
    @(Get-ChildItem $jroot).Count -eq 0) $msg

# N5. a card too small for FAT32 is refused before it is touched
$simg = New-BlankImage (Join-Path $tmp "smallcard.img") 256MB
$msg = Invoke-NzeusNewCard -DiskImage $simg -Release $rel -BoardFile $boardFile -Root $jroot -FreeBytes $big
Check "test_new_card_refuses_small_card" ($msg -like "*too small*Nothing was changed*" -and ((Sector0 $simg) | Measure-Object -Sum).Sum -eq 0) $msg

# N6. step 1 copies the board file off the original card, which ends closed and unchanged
$oimg = New-FakeCardImage (Join-Path $tmp "original.img")
$oroot = New-StockFolder (Join-Path $tmp "originalroot")
Copy-Item $boardFile "$oroot\cubegm\Bubbles.scr" -Force
$before = Hash $oimg
$dest = Join-Path $tmp "saved\Bubbles.scr"
$msg = Invoke-NzeusSaveBoardFile -DiskImage $oimg -Root $oroot -Dest $dest
Check "test_save_board_file" (($msg -like "Saved*") -and (Hash $dest) -eq (Hash $boardFile) -and (Hash $oimg) -eq $before) $msg

# N7. a card whose Bubbles.scr isn't a board file: nothing saved, card closed again
$bimg = New-FakeCardImage (Join-Path $tmp "badoriginal.img")
$broot = New-StockFolder (Join-Path $tmp "badoriginalroot")       # its Bubbles.scr is plain text
$dest2 = Join-Path $tmp "saved2\Bubbles.scr"
$msg = Invoke-NzeusSaveBoardFile -DiskImage $bimg -Root $broot -Dest $dest2
Check "test_save_board_file_refuses_non_board_file" (($msg -like "Could not read*") -and -not (Test-Path $dest2) -and
    ((Get-R36sCards -DiskImages @($bimg))[0].State -eq "closed")) $msg

# N8. the new-card disk list marks cards that already have the console's system (or NZEUS) on them
$list = @(Get-NewCardDisks -DiskImages @($oimg, $simg))
Check "test_new_card_disks_mark_r36s_cards" ($list.Count -eq 2 -and $list[0].IsR36s -and -not $list[1].IsR36s) ($list | Out-String)

# ---- no original card: NZEUS's own board file (rescue-board.scr) ----
# The release ships it next to the installer. In the repo it is built here from
# ports\r36s-hichip\rescue-board.dts with dtc in WSL, the same command ports/r36s-hichip/make-release.sh runs.
function ConvertTo-WslPath([string]$p) { return "/mnt/" + $p.Substring(0, 1).ToLower() + ($p.Substring(2) -replace '\\', '/') }
$rescueFile = Join-Path $tmp "rescue-board.scr"
$shipped = Join-Path $here "..\rescue-board.scr"
if (Test-Path $shipped) {
    Copy-Item $shipped $rescueFile
} else {
    $dts = (Resolve-Path (Join-Path $here "..\..\ports\r36s-hichip\rescue-board.dts")).Path
    try { & wsl.exe -e dtc -q -I dts -O dtb -o (ConvertTo-WslPath $rescueFile) (ConvertTo-WslPath $dts) } catch { }
}
$rescueSha = "39c32ffb787b16b76f9a76b99e8c6aecdcc6df85ceb5117221595c7133615c49"   # the PC-proven 410-byte file
$haveRescue = Test-Path $rescueFile
# RB1. the built file is exactly the proven one and the installer accepts it; anything else is refused
$changed = Join-Path $tmp "rescue-changed.scr"
if ($haveRescue) { $cb = [IO.File]::ReadAllBytes($rescueFile); $cb[200] = $cb[200] -bxor 1; [IO.File]::WriteAllBytes($changed, $cb) }
Check "test_rescue_board_file_is_ours" ($haveRescue -and (Hash $rescueFile) -eq $rescueSha -and (Get-Item $rescueFile).Length -eq 410 -and
    (Test-RescueBoardFile $rescueFile) -eq "" -and (Test-RescueBoardFile $changed) -ne "" -and (Test-RescueBoardFile $boardFile) -ne "") `
    $(if ($haveRescue) { "sha256 $(Hash $rescueFile)" } else { "no rescue-board.scr: put dtc in WSL (sudo apt install device-tree-compiler) or copy the release's file to installer\" })

# RB2. dry run of "I don't have the original card" on a card IMAGE: flagged + scrambled sector 0,
# Bubbles.scr = our file, no dtb.bin, no maker file, the rescue marker, card closed
$rimg = New-BlankImage (Join-Path $tmp "rescuecard.img") 1536MB
$rroot = Join-Path $tmp "rescueroot"; New-Item -ItemType Directory $rroot | Out-Null
$msg = Invoke-NzeusNewCard -DiskImage $rimg -Release $rel -BoardFile $rescueFile -Root $rroot -FreeBytes $big -Rescue
$rs0 = Sector0 $rimg
$onCard = @(Get-ChildItem $rroot -Recurse -File | ForEach-Object { $_.FullName.Substring($rroot.Length + 1) } | Sort-Object)
$wantOnCard = @("cubegm\advapi32.dll", "cubegm\ApplicationFrame.dll", "cubegm\Bubbles.scr", "cubegm\xgame-logo.bmp",
    "nzeus\install-log.txt", "nzeus\new-card", "nzeus\nzdata.img", "nzeus\nzroot.img", "nzeus\rescue-card", "nzeus\VERSION" | Sort-Object)
# maker files: the stock fixture's files, plus a real stock card's cubegm\ when NZ_STOCK_CUBEGM names one
$makerDir = New-StockFolder (Join-Path $tmp "makerfiles")
$maker = @(Get-ChildItem $makerDir -Recurse -File | ForEach-Object { Hash $_.FullName })
if ($env:NZ_STOCK_CUBEGM -and (Test-Path $env:NZ_STOCK_CUBEGM)) { $maker += @(Get-ChildItem $env:NZ_STOCK_CUBEGM -File | ForEach-Object { Hash $_.FullName }) }
$makerHits = @(Get-ChildItem $rroot -Recurse -File | Where-Object { $maker -contains (Hash $_.FullName) })
Check "test_rescue_new_card_dry_run" (($msg -like "Done*NZEUS only*") -and $rs0[444] -eq 0x69 -and $rs0[445] -eq 0x96 -and
    ((Get-R36sCards -DiskImages @($rimg))[0].State -eq "closed") -and (Hash "$rroot\cubegm\Bubbles.scr") -eq $rescueSha -and
    ($onCard -join ",") -eq ($wantOnCard -join ",") -and $makerHits.Count -eq 0 -and
    @(Get-ChildItem $rroot -Recurse -Filter "dtb.bin").Count -eq 0) "$msg | $($onCard -join ',') | maker: $($makerHits.Count)"

# RB3. later updates work; uninstall explains there is no stock system and changes nothing
$v = try { Install-NzeusFiles -Root $rroot -Release $rel2 -FreeBytes $big } catch { $_.Exception.Message }
$beforeUn = @(Get-ChildItem $rroot -Recurse -File | ForEach-Object { Hash $_.FullName })
$un = try { Uninstall-NzeusFiles -Root $rroot; "" } catch { $_.Exception.Message }
$afterUn = @(Get-ChildItem $rroot -Recurse -File | ForEach-Object { Hash $_.FullName })
Check "test_rescue_card_update_and_uninstall" ($v -eq "v2" -and -not (Test-Path "$rroot\nzeus\backup") -and
    $un -like "*without the console's original card*no stock system to go back to*Nothing was changed*" -and
    ($beforeUn -join ",") -eq ($afterUn -join ",")) "$v | $un"

# RB4. uninstall.bat looks first and stops before asking anything: the card is only opened and closed
$beforeImg = Hash $rimg
$why = Get-NzeusNoStockReason -DiskImage $rimg -Root $rroot
$whyNew = Get-NzeusNoStockReason -DiskImage $nimg -Root $nroot                     # N2's card (with the original)
$simg2 = New-FakeCardImage (Join-Path $tmp "stockcheck.img"); $sroot2 = New-StockFolder (Join-Path $tmp "stockcheck")
$whyStock = Get-NzeusNoStockReason -DiskImage $simg2 -Root $sroot2
Check "test_uninstall_stops_on_rescue_card" ($why -like "*no stock system to go back to*" -and $whyNew -like "*install-new-card.bat*" -and
    $whyStock -eq "" -and (Hash $rimg) -eq $beforeImg -and ((Get-R36sCards -DiskImages @($rimg, $simg2)) | Where-Object { $_.State -ne "closed" }).Count -eq 0) "$why | $whyNew | $whyStock"
$up = Get-Content (Join-Path (Join-Path $here "..") "uninstall.ps1") -Raw
Check "test_uninstall_script_checks_before_asking" ($up.IndexOf("Get-NzeusNoStockReason") -gt 0 -and
    $up.IndexOf("Get-NzeusNoStockReason") -lt $up.IndexOf("Type Y and press Enter to start"))

# RB5. -Rescue with any other board file (even a real device tree) is refused before the card is touched
$oimg2 = New-BlankImage (Join-Path $tmp "rescuewrong.img") 1536MB
$oroot2 = Join-Path $tmp "rescuewrongroot"; New-Item -ItemType Directory $oroot2 | Out-Null
$msg = Invoke-NzeusNewCard -DiskImage $oimg2 -Release $rel -BoardFile $boardFile -Root $oroot2 -FreeBytes $big -Rescue
Check "test_rescue_refuses_other_board_file" ($msg -like "*Nothing was changed*" -and ((Sector0 $oimg2) | Measure-Object -Sum).Sum -eq 0 -and
    @(Get-ChildItem $oroot2).Count -eq 0) $msg

# RB6. our file saved as "the console's board file" (the 2026-11-29 test kit did this) still makes a rescue card
$kimg = New-BlankImage (Join-Path $tmp "rescuekit.img") 1536MB
$kroot = Join-Path $tmp "rescuekitroot"; New-Item -ItemType Directory $kroot | Out-Null
$msg = Invoke-NzeusNewCard -DiskImage $kimg -Release $rel -BoardFile $rescueFile -Root $kroot -FreeBytes $big
Check "test_rescue_file_as_saved_board_marks_rescue_card" (($msg -like "Done*NZEUS only*") -and (Test-Path "$kroot\nzeus\rescue-card")) $msg

# RB7. install-new-card.bat offers the choice and warns; the release ships the file, built and checked
$np = Get-Content (Join-Path (Join-Path $here "..") "new-card.ps1") -Raw
$mr = Get-Content (Join-Path $here "..\..\ports\r36s-hichip\make-release.sh") -Raw
$cr = Get-Content (Join-Path $here "..\..\tools\check-release.py") -Raw
Check "test_new_card_script_offers_rescue" ($np -match "I don't have the original card" -and $np -match 'rescue-board\.scr' -and
    $np -match 'Test-RescueBoardFile' -and $np -match '-Rescue:\$rescue' -and $np -match 'HC16E3100V20' -and $np -notmatch 'dtb\.bin')
Check "test_release_ships_rescue_board_file" ($mr -match 'dtc -q -I dts -O dtb -o "\$WORK/rescue-board\.scr" "\$R/ports/r36s-hichip/rescue-board\.dts"' -and
    $mr -match "'more/installer/rescue-board\.scr': work / 'rescue-board\.scr'" -and $mr -match 'RescueBoardSha' -and
    $cr -match "'more/installer/rescue-board\.scr'")

# 12. the scripts people double-click parse cleanly
$errs = @()
foreach ($f in @("install.ps1", "uninstall.ps1", "collect-logs.ps1", "new-card.ps1")) {
    $e = $null; [void][Management.Automation.Language.Parser]::ParseFile((Join-Path (Join-Path $here "..") $f), [ref]$null, [ref]$e); $errs += $e
}
Check "test_scripts_parse" ($errs.Count -eq 0) ($errs -join "; ")

Remove-Item -Recurse -Force $tmp
if ($script:failures.Count) { Write-Output "FAILED: $($script:failures -join ', ')"; exit 1 }
Write-Output "$($script:total)/$($script:total) passed"
exit 0
