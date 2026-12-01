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
    # A failed Windows preparation must stop before the writer can run.
    $preparation = & (Get-Module NzeusRk3326) {
        function Get-Disk {
            [CmdletBinding()] param([int]$Number)
            [pscustomobject]@{ Number = $Number; BusType = 'USB'; PartitionStyle = 'MBR'; Size = 16GB }
        }
        function Clear-Disk {
            [CmdletBinding(SupportsShouldProcess)] param([int]$Number, [switch]$RemoveData, [switch]$RemoveOEM)
            Write-Error 'simulated storage access denied'
        }
        try { Initialize-RkTargetDisk -Number 999 -SizeBytes 16GB } catch { $_.Exception.Message }
    }
    Check "target_prepare_propagates_clear_disk_error" ($preparation -like '*Clearing partitions on disk 999*simulated storage access denied*') $preparation

    # Simulate asynchronous Windows mounting without querying or changing any real disks.
    $mount = & (Get-Module NzeusRk3326) {
        $state = @{ Poll = 0; Assigned = $false; Deny = $false }
        function Update-Disk { [CmdletBinding()] param([int]$Number) $state.Poll++ }
        function Get-Partition {
            [CmdletBinding()] param([int]$DiskNumber, [int]$PartitionNumber)
            if ($state.Poll -eq 1) { Write-Error 'simulated partition not visible yet'; return }
            [pscustomobject]@{ DriveLetter = if ($state.Assigned) { 'X' } else { [char]0 } }
        }
        function Add-PartitionAccessPath {
            [CmdletBinding()] param([Parameter(ValueFromPipeline)]$Partition, [switch]$AssignDriveLetter)
            if ($state.Deny) { Write-Error 'simulated drive-letter access denied'; return }
            $state.Assigned = $true
        }
        function Get-Volume {
            [CmdletBinding()] param([Parameter(ValueFromPipeline)]$Partition)
            [pscustomobject]@{ FileSystem = 'FAT32' }
        }
        function Start-Sleep { param([int]$Milliseconds) }
        $transient = ""
        $root = Get-RkBootRoot 999 -MountError ([ref]$transient)
        $firstPolls = $state.Poll
        $state.Poll = 0
        $state.Assigned = $false
        $state.Deny = $true
        $permanent = ""
        $failedRoot = Get-RkBootRoot 999 -MountError ([ref]$permanent)
        [pscustomobject]@{ Root = $root; Transient = $transient; FirstPolls = $firstPolls
            FailedRoot = $failedRoot; Permanent = $permanent; FinalPolls = $state.Poll }
    }
    Check "boot_mount_retries_and_assigns_a_drive_letter" ($mount.Root -eq 'X:\' -and -not $mount.Transient -and $mount.FirstPolls -eq 2)
    Check "boot_mount_reports_windows_error_after_retries" (-not $mount.FailedRoot -and $mount.FinalPolls -eq 30 -and
        $mount.Permanent -like '*simulated drive-letter access denied*') $mount.Permanent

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
    # real "16 GB" cards are 14.4-14.9 GB in Windows' counting: they must be offered
    Check "card_size_real_16gb_cards_ok" ((Test-RkCardSize 15931539456) -and (Test-RkCardSize 15523119104) -and -not (Test-RkCardSize ([long]8GB)))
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
    # the loader-only parts: an empty boot partition (a small stand-in) and boot.ini
    New-Item -ItemType Directory -Force "$rel\card\loader-only" | Out-Null
    $bempty = New-Object byte[] (1MB); [Array]::Copy([Text.Encoding]::ASCII.GetBytes("FAT32   "), 0, $bempty, 82, 8); $bempty[510] = 0x55; $bempty[511] = 0xAA
    [IO.File]::WriteAllBytes("$rel\card\loader-only\boot-empty.img", $bempty); Gzip "$rel\card\loader-only\boot-empty.img" "$rel\card\loader-only\boot-empty.img.gz"
    $iniText = "odroidgoa-uboot-config`n`n# NZEUS Deck v1.0-test`nbooti`n"
    [IO.File]::WriteAllBytes("$rel\card\loader-only\boot.ini", [Text.Encoding]::ASCII.GetBytes($iniText))
    $lines = @()
    foreach ($f in @("system.img", "data.img", "loader-only/boot-empty.img", "boot/nzeus/Image", "boot/nzeus/rk3326-r36s-v12.dtb", "boot/nzeus/VERSION", "boot/extlinux/extlinux.conf", "loader-only/boot.ini")) {
        $lines += "$(Get-Sha "$rel\card\$f")  card/$f"
    }
    Set-Content -LiteralPath "$rel\card\SHA256SUMS" -Value $lines -Encoding ASCII
    Remove-Item "$rel\card\system.img", "$rel\card\data.img", "$rel\card\loader-only\boot-empty.img"   # (only the .gz ship)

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
    Check "new_card_bad_data_refused_no_table" ($m -like "Checking the data area:*data.img.gz read back differently*" -and (Get-RkCardKind $card2) -eq "") $m
    # no console files saved yet
    $m = ""; try { Write-RkNewCard -Path $card2 -ConsoleDir (Join-Path $tmp "none") -Release $rel } catch { $m = $_.Exception.Message }
    Check "new_card_needs_console_files" ($m -like "*not saved yet*") $m

    # A standalone release uses only its own boot files and the target card.
    Check "old_release_has_no_standalone_mode" (-not (Test-RkStandaloneRelease $rel))
    $standalone = Join-Path $rel "card/standalone"
    $areaFile = Join-Path $tmp "standalone-area.bin"
    $area = New-Object byte[] (32734 * 512)
    $area[(64 - 34) * 512] = 0x6e
    [IO.File]::WriteAllBytes($areaFile, $area)
    $bootFile = Join-Path $tmp "standalone-boot.img"
    New-SparseFile $bootFile (500MB)
    $fs = [IO.File]::Open($bootFile, "Open", "ReadWrite")
    try { $fs.Write($bempty, 0, $bempty.Length) } finally { $fs.Close() }
    $areaSum = "$(Get-Sha $areaFile)  card/standalone/bootarea.bin"
    $bootSum = "$(Get-Sha $bootFile)  card/standalone/boot.img"
    Add-Content -LiteralPath "$rel\card\SHA256SUMS" -Value @($areaSum, $bootSum) -Encoding ASCII
    Check "standalone_manifest_detected_before_payload_exists" (Test-RkStandaloneRelease $rel)
    $standCard = Join-Path $tmp "standalone-card.img"
    New-SparseFile $standCard ($cardSectors * 512)
    $fs = [IO.File]::Open($standCard, "Open", "ReadWrite")
    try { $fs.WriteByte(0xAB); $fs.Position = 24576L * 512; $fs.WriteByte(0xBC) } finally { $fs.Close() }
    $m = ""; try { Write-RkNewCard -Path $standCard -Standalone -Release $rel } catch { $m = $_.Exception.Message }
    Check "standalone_missing_payload_leaves_card_untouched" ($m -like "*bootarea.bin.gz*missing*" -and (Bytes $standCard 0 1)[0] -eq 0xAB) $m
    New-Item -ItemType Directory -Force $standalone | Out-Null
    Gzip $areaFile (Join-Path $standalone "bootarea.bin.gz")
    Gzip $bootFile (Join-Path $standalone "boot.img.gz")
    Set-Content -LiteralPath "$rel\card\SHA256SUMS" -Value ($lines + @($areaSum, "$('0' * 64)  card/standalone/boot.img")) -Encoding ASCII
    $m = ""; try { Write-RkNewCard -Path $standCard -Standalone -Release $rel } catch { $m = $_.Exception.Message }
    Check "standalone_bad_boot_hash_leaves_card_untouched" ($m -like "*boot.img.gz*SHA-256*" -and (Bytes $standCard 0 1)[0] -eq 0xAB) $m
    Set-Content -LiteralPath "$rel\card\SHA256SUMS" -Value ($lines + @($areaSum, $bootSum)) -Encoding ASCII
    Gzip "$rel\card\boot\nzeus\Image" (Join-Path $standalone "bootarea.bin.gz")
    $m = ""; try { Write-RkNewCard -Path $standCard -Standalone -Release $rel } catch { $m = $_.Exception.Message }
    Check "standalone_short_bootarea_leaves_card_untouched" ($m -like "*bootarea.bin.gz*wrong size*" -and (Bytes $standCard 0 1)[0] -eq 0xAB) $m
    Gzip $areaFile (Join-Path $standalone "bootarea.bin.gz")
    Write-RkNewCard -Path $standCard -Standalone -Release $rel
    $written = Bytes $standCard (34L * 512) $area.Length
    $sha = [Security.Cryptography.SHA256]::Create()
    try { $actual = ($sha.ComputeHash($written) | ForEach-Object { $_.ToString("x2") }) -join "" } finally { $sha.Dispose() }
    Check "standalone_writes_and_replaces_entire_reserved_region" ($actual -eq (Get-Sha $areaFile))
    Check "standalone_writes_boot_without_a_source_card" ((Get-RkCardKind $standCard) -eq "nzeus" -and
        (Bytes $standCard (32768L * 512 + 510) 1)[0] -eq 0x55)

    # ---- 4b) original card gone: borrow the start-up loader of a card that starts the
    # console (an ArkOS4Clone-style card: old MBR table, loader at the usual sectors)
    $ark = Join-Path $tmp "arkos.img"; New-SparseFile $ark ([long]16GB)
    $fs = [IO.File]::Open($ark, "Open", "ReadWrite")
    $mbr = New-Object byte[] 512; $mbr[450] = 0x0C; $mbr[454] = 0x00; $mbr[455] = 0x80; $mbr[510] = 0x55; $mbr[511] = 0xAA   # one FAT32 partition at sector 32768
    $fs.Position = 0; $fs.Write($mbr, 0, 512)
    foreach ($s in @(@(64, [byte[]](0x3b, 0x8c, 0xdc, 0xfc, 0xbe, 0x9f)), @(16384, [Text.Encoding]::ASCII.GetBytes("LOADER  ark")), @(24576, [Text.Encoding]::ASCII.GetBytes("BL3Xark")))) {
        $fs.Position = [long]$s[0] * 512; $fs.Write($s[1], 0, $s[1].Length)
    }
    $fs.Close()
    $arkSha = Get-Sha $ark
    Check "arkos_card_not_original_or_nzeus" ((Get-RkCardKind $ark) -eq "")
    Check "arkos_card_has_loader" ((Test-RkLoaderCard $ark) -eq "")
    Check "plain_disk_has_no_loader" ((Test-RkLoaderCard $notcard) -like "no Rockchip start-up loader*")
    $lo = Join-Path $tmp "loader-only"
    $m = Save-RkLoaderOnly $ark $lo
    Check "loader_only_saved" ((Test-RkConsoleFiles $lo) -eq "" -and (Get-RkConsoleMode $lo) -eq "loader-only" -and -not (Test-Path "$lo\boot.img")) $m
    Check "loader_only_card_only_read" ((Get-Sha $ark) -eq $arkSha)
    Check "loader_only_bootarea_is_the_cards" ([Convert]::ToBase64String([IO.File]::ReadAllBytes("$lo\bootarea.bin")) -eq [Convert]::ToBase64String((Bytes $ark (34 * 512) (32734 * 512))))
    $m = ""; try { Save-RkLoaderOnly $orig (Join-Path $tmp "lo2") | Out-Null } catch { $m = $_.Exception.Message }
    Check "loader_only_refuses_original_card" ($m -like "this is the console's original card*" -and -not (Test-Path (Join-Path $tmp "lo2"))) $m
    $m = ""; try { Save-RkLoaderOnly $notcard (Join-Path $tmp "lo3") | Out-Null } catch { $m = $_.Exception.Message }
    Check "loader_only_refuses_card_without_loader" ($m -like "*can't start an R36S RK3326*" -and -not (Test-Path (Join-Path $tmp "lo3"))) $m
    $m = ""; try { Save-RkLoaderOnly $card (Join-Path $tmp "lo4") | Out-Null } catch { $m = $_.Exception.Message }
    Check "loader_only_refuses_nzeus_card" ($m -like "*use install.bat*") $m
    # the new card: the borrowed loader + the release's empty boot partition
    $card3 = Join-Path $tmp "card3.img"; New-SparseFile $card3 ($cardSectors * 512)
    Write-RkNewCard -Path $card3 -ConsoleDir $lo -Release $rel
    Check "loader_only_new_card_is_nzeus_kind" ((Get-RkCardKind $card3) -eq "nzeus")
    Check "loader_only_new_card_loader" ([Convert]::ToBase64String((Bytes $card3 (34 * 512) (32734L * 512))) -eq [Convert]::ToBase64String([IO.File]::ReadAllBytes("$lo\bootarea.bin")))
    Check "loader_only_new_card_empty_boot_partition" ([Convert]::ToBase64String((Bytes $card3 (32768L * 512) $bempty.Length)) -eq [Convert]::ToBase64String($bempty))
    Check "loader_only_new_card_system" ([Convert]::ToBase64String((Bytes $card3 (1056768L * 512) $sys.Length)) -eq [Convert]::ToBase64String($sys))
    # an older release without the loader-only files says so, and writes nothing
    $old = Join-Path $tmp "oldrel"; Copy-Item $rel $old -Recurse
    (Get-Content "$old\card\SHA256SUMS") | Where-Object { $_ -notlike "*loader-only*" } | Set-Content "$old\card\SHA256SUMS" -Encoding ASCII
    $card4 = Join-Path $tmp "card4.img"; New-SparseFile $card4 ($cardSectors * 512)
    $m = ""; try { Write-RkNewCard -Path $card4 -ConsoleDir $lo -Release $old } catch { $m = $_.Exception.Message }
    Check "loader_only_old_release_refused" ($m -like "*without the console's original card*" -and (Get-RkCardKind $card4) -eq "") $m
    # the original card later found: it takes over again
    $sw = Join-Path $tmp "switch"; [void](Save-RkLoaderOnly $ark $sw); [void](Save-RkConsoleFiles $orig $sw)
    Check "original_card_replaces_loader_only" ((Get-RkConsoleMode $sw) -eq "maker" -and (Test-RkConsoleFiles $sw) -eq "")

    # ---- 4c) card slots: a USB card reader and a laptop's own slot (whatever its driver
    # calls it), never the PC's own disks
    Check "bus_card_slots_are_listed" ((Test-RkCardBus "USB") -and (Test-RkCardBus "SD") -and (Test-RkCardBus "MMC") -and
        (Test-RkCardBus "SCSI") -and (Test-RkCardBus "Unknown") -and (Test-RkCardBus ""))
    Check "bus_pc_disks_are_not" (-not (Test-RkCardBus "NVMe") -and -not (Test-RkCardBus "SATA") -and -not (Test-RkCardBus "RAID") -and
        -not (Test-RkCardBus "SAS") -and -not (Test-RkCardBus "ATA") -and -not (Test-RkCardBus "Storage Spaces") -and -not (Test-RkCardBus "File Backed Virtual"))
    # the "what Windows shows" lines (a photo of them says why no card was found)
    $fake = @(
        [pscustomobject]@{ Number = 0; FriendlyName = "PC disk"; BusType = "NVMe"; Size = 2TB; IsSystem = $true; IsBoot = $true; Path = $notcard },
        [pscustomobject]@{ Number = 1; FriendlyName = "data disk"; BusType = "SATA"; Size = 1TB; IsSystem = $false; IsBoot = $false; Path = $notcard },
        [pscustomobject]@{ Number = 2; FriendlyName = "empty slot"; BusType = "USB"; Size = 0; IsSystem = $false; IsBoot = $false; Path = $notcard },
        [pscustomobject]@{ Number = 3; FriendlyName = "laptop slot"; BusType = "SD"; Size = 16GB; IsSystem = $false; IsBoot = $false; Path = $ark },
        [pscustomobject]@{ Number = 4; FriendlyName = "stick"; BusType = "USB"; Size = 1GB; IsSystem = $false; IsBoot = $false; Path = $notcard },
        [pscustomobject]@{ Number = 5; FriendlyName = "reader"; BusType = "USB"; Size = 20GB; IsSystem = $false; IsBoot = $false; Path = $orig },
        [pscustomobject]@{ Number = 6; FriendlyName = "nz"; BusType = "SCSI"; Size = 16GB; IsSystem = $false; IsBoot = $false; Path = $card })
    $rep = @(Get-RkDiskReport $fake)
    Check "report_one_line_per_disk" ($rep.Count -eq 7) ($rep -join " | ")
    Check "report_says_why" ($rep[0] -like "*disk 0: PC disk, NVMe*Windows disk: never used" -and $rep[1] -like "*PC's own disk: never used" -and
        $rep[2] -like "*empty (no card in it)" -and $rep[3] -like "*laptop slot, SD*a card that starts the console*" -and
        $rep[4] -like "*not a console card: no Rockchip start-up loader*" -and $rep[5] -like "*ORIGINAL card" -and $rep[6] -like "*a card with NZEUS on it") ($rep -join " | ")
    Check "report_only_reads" ((Get-Sha $ark) -eq $arkSha -and (Get-Sha $orig) -eq $origSha)

    # ---- 5) the boot files (a folder stands in for the mounted boot partition)
    $root = Join-Path $tmp "bootroot"; New-Item -ItemType Directory "$root\extlinux" -Force | Out-Null
    [IO.File]::WriteAllBytes("$root\extlinux\extlinux.conf", [Text.Encoding]::ASCII.GetBytes("stock conf"))
    $v = Install-RkBootFiles -Root $root -Release $rel
    Check "boot_files_version" ($v -eq "v1.0-test")
    Check "boot_files_no_boot_ini_on_maker_card" (-not (Test-Path "$root\boot.ini"))
    Check "boot_files_stock_conf_kept" ([IO.File]::ReadAllText("$root\extlinux\extlinux.conf.arkos") -eq "stock conf" -and
        [IO.File]::ReadAllText("$root\extlinux\extlinux.conf") -eq "nzeus conf")
    # a loader-only card (empty boot partition): boot.ini goes in, and an update replaces it
    $lroot = Join-Path $tmp "loaderroot"; New-Item -ItemType Directory $lroot | Out-Null
    $v = Install-RkBootFiles -Root $lroot -Release $rel -BootIni
    Check "loader_only_boot_ini_added" ([IO.File]::ReadAllText("$lroot\boot.ini") -eq $iniText -and -not (Test-Path "$lroot\extlinux\extlinux.conf.arkos") -and
        [IO.File]::ReadAllText("$lroot\extlinux\extlinux.conf") -eq "nzeus conf")
    # The real Windows boot mount is a drive root. It already exists.
    $mountFolder = Join-Path $tmp "boot-drive"
    New-Item -ItemType Directory $mountFolder | Out-Null
    $freeLetter = 'Z', 'Y', 'X', 'W', 'V' | Where-Object { -not (Get-PSDrive -Name $_ -ErrorAction SilentlyContinue) } | Select-Object -First 1
    if (-not $freeLetter) { throw "no free fixture drive letter" }
    $mountDrive = "${freeLetter}:"
    & subst.exe $mountDrive $mountFolder
    if ($LASTEXITCODE -ne 0) { throw "could not map fixture boot drive $mountDrive" }
    try {
        $message = ""
        try { $v = Install-RkBootFiles -Root "$mountDrive\" -Release $rel -BootIni }
        catch { $message = $_.Exception.Message }
        Check "loader_only_boot_ini_at_windows_drive_root" (-not $message -and $v -eq "v1.0-test" -and
            (Test-Path -LiteralPath "$mountFolder\boot.ini") -and [IO.File]::ReadAllText("$mountFolder\boot.ini") -eq $iniText) $message
    } finally { & subst.exe $mountDrive /D }
    [IO.File]::WriteAllText("$lroot\boot.ini", "odroidgoa-uboot-config`n# NZEUS Deck v0.9-old`n")
    $v = Install-RkBootFiles -Root $lroot -Release $rel                # an update (install.bat): no switch
    Check "loader_only_update_replaces_our_boot_ini" ([IO.File]::ReadAllText("$lroot\boot.ini") -eq $iniText)
    # someone else's boot.ini: an update leaves it, and -BootIni refuses to overwrite it
    $froot = Join-Path $tmp "foreignroot"; New-Item -ItemType Directory $froot | Out-Null
    [IO.File]::WriteAllText("$froot\boot.ini", "odroidgoa-uboot-config`n# ArkOS`n")
    [void](Install-RkBootFiles -Root $froot -Release $rel)
    Check "foreign_boot_ini_left_alone" ([IO.File]::ReadAllText("$froot\boot.ini") -like "*# ArkOS*")
    $m = ""; try { Install-RkBootFiles -Root $froot -Release $rel -BootIni | Out-Null } catch { $m = $_.Exception.Message }
    Check "foreign_boot_ini_not_overwritten" ($m -like "*not NZEUS's*" -and [IO.File]::ReadAllText("$froot\boot.ini") -like "*# ArkOS*") $m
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
