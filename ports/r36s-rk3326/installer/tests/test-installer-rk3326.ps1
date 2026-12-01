# Tests for ports\r36s-rk3326\installer\NzeusRk3326.psm1. No admin rights, no card:
# card IMAGE files (sparse, so a "16 GB card" only takes the space really written)
# and a small stand-in release.
#   powershell -NoProfile -ExecutionPolicy Bypass -File tests\test-installer-rk3326.ps1 [-Original STOCK.img] [-Keep]
# -Original: a full image of the console's original card (the maintainer's backup), only
# read. Without it the loader/boot partition parts are made up and the tests still run.
param([string]$Original = "", [switch]$Keep)
$ErrorActionPreference = "Stop"
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
Import-Module (Join-Path $here "..\NzeusRk3326.psm1") -Force
$script:fail = 0; $script:total = 0
function Check([string]$name, [bool]$ok, [string]$d = "") {
    $script:total++
    if ($ok) { "PASS $name" } else { "FAIL $name $d"; $script:fail++ }
}
function Get-Sha([string]$p) { return (Get-FileHash -Algorithm SHA256 -LiteralPath $p).Hash.ToLower() }
function Bytes([string]$p, [long]$at, [int]$n) {
    $fs = [IO.File]::OpenRead($p)
    try { $b = New-Object byte[] $n; $fs.Position = $at; [void]$fs.Read($b, 0, $n); return , $b } finally { $fs.Close() }
}
# a sparse file of $size bytes (NTFS only stores what is written)
function New-SparseFile([string]$p, [long]$size) {
    [IO.File]::WriteAllBytes($p, [byte[]]@())
    & fsutil sparse setflag $p | Out-Null
    $fs = [IO.File]::Open($p, "Open", "ReadWrite"); $fs.SetLength($size); $fs.Close()
}
function Gzip([string]$from, [string]$to) {
    $in = [IO.File]::OpenRead($from); $out = [IO.File]::Create($to)
    $gz = New-Object IO.Compression.GZipStream($out, [IO.Compression.CompressionMode]::Compress)
    $in.CopyTo($gz); $gz.Close(); $in.Close()
}

$tmp = Join-Path ([IO.Path]::GetTempPath()) ("nzrk-installer-" + [guid]::NewGuid().ToString("N").Substring(0, 8))
New-Item -ItemType Directory $tmp | Out-Null
try {
    # ---- 1) the partition table
    $cardSectors = [long](15931539456 / 512)                       # a typical "16 GB" card
    $g = New-RkGpt $cardSectors
    Check "gpt_front_is_34_sectors" ($g.Front.Length -eq 34 * 512)
    Check "gpt_protective_mbr" ($g.Front[450] -eq 0xEE -and $g.Front[510] -eq 0x55 -and $g.Front[511] -eq 0xAA)
    $hcrc = [BitConverter]::ToUInt32($g.Front, 512 + 16)
    $h = [byte[]]$g.Front[512..(512 + 91)]; $h[16] = 0; $h[17] = 0; $h[18] = 0; $h[19] = 0
    Check "gpt_header_crc" ((Get-Crc32 $h) -eq $hcrc)
    Check "gpt_entries_crc" ((Get-Crc32 ([byte[]]$g.Front[1024..(1024 + 16383)])) -eq [BitConverter]::ToUInt32($g.Front, 512 + 88))
    Check "gpt_backup_at_end" ($g.BackAt -eq $cardSectors - 33)
    $small = ""; try { New-RkGpt ([long](8GB / 512)) | Out-Null } catch { $small = $_.Exception.Message }
    Check "gpt_8gb_card_refused" ($small -like "*too small*16 GB*") $small

    # ---- 2) the console's own files from the original card
    $orig = Join-Path $tmp "original.img"
    if ($Original) {
        $orig = $Original
    } else {                                                 # a made-up original card
        New-SparseFile $orig ([long]20GB)
        $fs = [IO.File]::Open($orig, "Open", "ReadWrite")
        $og = New-RkGpt ([long](20GB / 512))
        $front = $og.Front.Clone()
        $n = [Text.Encoding]::Unicode.GetBytes("primary"); for ($i = 0; $i -lt 72; $i++) { $front[1024 + 256 + 56 + $i] = 0 }
        [Array]::Copy($n, 0, $front, 1024 + 256 + 56, $n.Length)  # (CRCs no longer match: Get-RkCardKind doesn't check them)
        $fs.Position = 0; $fs.Write($front, 0, $front.Length)
        foreach ($s in @(@(64, [byte[]](0x3b, 0x8c, 0xdc, 0xfc)), @(16384, [Text.Encoding]::ASCII.GetBytes("LOADER  ")), @(24576, [Text.Encoding]::ASCII.GetBytes("BL3X")))) {
            $fs.Position = [long]$s[0] * 512; $fs.Write($s[1], 0, $s[1].Length)
        }
        $fat = New-Object byte[] 512; [Array]::Copy([Text.Encoding]::ASCII.GetBytes("FAT16"), 0, $fat, 54, 5)
        $fs.Position = 32768L * 512; $fs.Write($fat, 0, 512)
        $fs.Close()
    }
    $origSha = Get-Sha $orig
    Check "original_card_seen_as_original" ((Get-RkCardKind $orig) -eq "original")
    $console = Join-Path $tmp "your-console"
    $msg = Save-RkConsoleFiles $orig $console
    Check "save_console_files" ((Test-RkConsoleFiles $console) -eq "") $msg
    Check "save_original_only_read" ((Get-Sha $orig) -eq $origSha)
    Check "save_bootarea_is_sectors_34_to_32767" ((Get-Item "$console\bootarea.bin").Length -eq 32734 * 512 -and
        [Convert]::ToBase64String((Bytes "$console\bootarea.bin" 0 4096)) -eq [Convert]::ToBase64String((Bytes $orig (34 * 512) 4096)))
    Check "save_boot_partition" ([Convert]::ToBase64String((Bytes "$console\boot.img" 0 512)) -eq [Convert]::ToBase64String((Bytes $orig (32768L * 512) 512)))
    $notcard = Join-Path $tmp "notcard.img"; New-SparseFile $notcard ([long]1GB)
    $m = ""; try { Save-RkConsoleFiles $notcard (Join-Path $tmp "nc") | Out-Null } catch { $m = $_.Exception.Message }
    Check "save_refuses_other_disk" ($m -like "this is not the console's card*" -and -not (Test-Path (Join-Path $tmp "nc"))) $m

    # ---- 3) a stand-in release
    $rel = Join-Path $tmp "release"
    New-Item -ItemType Directory -Force "$rel\card\boot\nzeus", "$rel\card\boot\extlinux" | Out-Null
    $sys = New-Object byte[] (3MB); (New-Object Random 1).NextBytes($sys); [IO.File]::WriteAllBytes("$rel\card\system.img", $sys)
    $dat = New-Object byte[] (64KB); (New-Object Random 2).NextBytes($dat); [IO.File]::WriteAllBytes("$rel\card\data.img", $dat)
    Gzip "$rel\card\system.img" "$rel\card\system.img.gz"; Gzip "$rel\card\data.img" "$rel\card\data.img.gz"
    [IO.File]::WriteAllBytes("$rel\card\boot\nzeus\Image", [Text.Encoding]::ASCII.GetBytes("kernel"))
    [IO.File]::WriteAllBytes("$rel\card\boot\nzeus\rk3326-r36s-v12.dtb", [Text.Encoding]::ASCII.GetBytes("dtb"))
    [IO.File]::WriteAllBytes("$rel\card\boot\nzeus\VERSION", [Text.Encoding]::ASCII.GetBytes("v1.0-test`n"))
    [IO.File]::WriteAllBytes("$rel\card\boot\extlinux\extlinux.conf", [Text.Encoding]::ASCII.GetBytes("nzeus conf"))
    $lines = @()
    foreach ($f in @("system.img", "data.img", "boot/nzeus/Image", "boot/nzeus/rk3326-r36s-v12.dtb", "boot/nzeus/VERSION", "boot/extlinux/extlinux.conf")) {
        $lines += "$(Get-Sha "$rel\card\$f")  card/$f"
    }
    Set-Content -LiteralPath "$rel\card\SHA256SUMS" -Value $lines -Encoding ASCII
    Remove-Item "$rel\card\system.img", "$rel\card\data.img"          # (only the .gz ship)

    # ---- 4) the new card
    $card = Join-Path $tmp "newcard.img"; New-SparseFile $card ($cardSectors * 512)
    $fs = [IO.File]::Open($card, "Open", "ReadWrite"); $junk = New-Object byte[] 512; for ($i = 0; $i -lt 512; $i++) { $junk[$i] = 0xAB }
    $fs.Position = 512; $fs.Write($junk, 0, 512); $fs.Close()       # an old table's rubbish must go
    Write-RkNewCard -Path $card -ConsoleDir $console -Release $rel
    Check "new_card_is_nzeus_kind" ((Get-RkCardKind $card) -eq "nzeus")
    $p = Get-RkPartitions $card
    Check "new_card_p1_bootable_boot" (($p | Where-Object Number -eq 1).Attributes -eq 4 -and ($p | Where-Object Number -eq 1).Name -eq "boot")
    Check "new_card_p3_fills_card" (($p | Where-Object Number -eq 3).Last -eq $cardSectors - 34)
    Check "new_card_loader_copied" ([Convert]::ToBase64String((Bytes $card (34 * 512) (32734L * 512))) -eq [Convert]::ToBase64String([IO.File]::ReadAllBytes("$console\bootarea.bin")))
    Check "new_card_boot_partition_copied" ([Convert]::ToBase64String((Bytes $card (32768L * 512) 1MB)) -eq [Convert]::ToBase64String((Bytes "$console\boot.img" 0 1MB)))
    Check "new_card_system_written" ([Convert]::ToBase64String((Bytes $card (1056768L * 512) $sys.Length)) -eq [Convert]::ToBase64String($sys))
    Check "new_card_data_written" ([Convert]::ToBase64String((Bytes $card (17833984L * 512) $dat.Length)) -eq [Convert]::ToBase64String($dat))

    # a broken release file is caught by the read-back check
    $bad = Join-Path $tmp "badrel"; Copy-Item $rel $bad -Recurse
    (Get-Content "$bad\card\SHA256SUMS") -replace '^[0-9a-f]{64}(  card/data.img)$', ('0' * 64 + '$1') | Set-Content "$bad\card\SHA256SUMS" -Encoding ASCII
    $card2 = Join-Path $tmp "card2.img"; New-SparseFile $card2 ($cardSectors * 512)
    $m = ""; try { Write-RkNewCard -Path $card2 -ConsoleDir $console -Release $bad } catch { $m = $_.Exception.Message }
    Check "new_card_bad_data_refused_no_table" ($m -like "data.img.gz read back differently*" -and (Get-RkCardKind $card2) -eq "") $m
    # no console files saved yet
    $m = ""; try { Write-RkNewCard -Path $card2 -ConsoleDir (Join-Path $tmp "none") -Release $rel } catch { $m = $_.Exception.Message }
    Check "new_card_needs_console_files" ($m -like "*not saved yet*") $m

    # ---- 5) the boot files (a folder stands in for the mounted boot partition)
    $root = Join-Path $tmp "bootroot"; New-Item -ItemType Directory "$root\extlinux" -Force | Out-Null
    [IO.File]::WriteAllBytes("$root\extlinux\extlinux.conf", [Text.Encoding]::ASCII.GetBytes("stock conf"))
    $v = Install-RkBootFiles -Root $root -Release $rel
    Check "boot_files_version" ($v -eq "v1.0-test")
    Check "boot_files_stock_conf_kept" ([IO.File]::ReadAllText("$root\extlinux\extlinux.conf.arkos") -eq "stock conf" -and
        [IO.File]::ReadAllText("$root\extlinux\extlinux.conf") -eq "nzeus conf")
    $v = Install-RkBootFiles -Root $root -Release $rel                # again (an update): .arkos stays the stock one
    Check "boot_files_again_keeps_stock" ([IO.File]::ReadAllText("$root\extlinux\extlinux.conf.arkos") -eq "stock conf" -and
        -not (Get-ChildItem $root -Recurse -Filter "*.new"))

    # ---- 6) an update writes the system only
    $sys2 = New-Object byte[] (2MB); (New-Object Random 3).NextBytes($sys2)
    [IO.File]::WriteAllBytes("$rel\card\system.img", $sys2); Gzip "$rel\card\system.img" "$rel\card\system.img.gz"
    (Get-Content "$rel\card\SHA256SUMS") -replace '^[0-9a-f]{64}(  card/system.img)$', ((Get-Sha "$rel\card\system.img") + '$1') | Set-Content "$rel\card\SHA256SUMS" -Encoding ASCII
    $dataBefore = [Convert]::ToBase64String((Bytes $card (17833984L * 512) $dat.Length))
    Write-RkSystem -Path $card -Release $rel
    Check "update_system_written" ([Convert]::ToBase64String((Bytes $card (1056768L * 512) $sys2.Length)) -eq [Convert]::ToBase64String($sys2))
    Check "update_data_untouched" ([Convert]::ToBase64String((Bytes $card (17833984L * 512) $dat.Length)) -eq $dataBefore)
    $m = ""; try { Write-RkSystem -Path $orig -Release $rel } catch { $m = $_.Exception.Message }
    Check "update_refuses_original_card" ($m -like "this is not a card made by install-new-card.bat*" -and (Get-Sha $orig) -eq $origSha) $m

    "card image for the Linux check: $card"
} finally {
    if (-not $Keep) { Remove-Item -Recurse -Force $tmp -ErrorAction SilentlyContinue }
}
"RK3326 INSTALLER TEST: $(if ($script:fail) { 'FAILED' } else { 'ALL PASS' }) ($($script:total) checks, $($script:fail) failed)"
if ($script:fail) { exit 1 }
