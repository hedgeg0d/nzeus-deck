# NzeusRk3326.psm1 - NZEUS Deck on an SD card for the R36S with a Rockchip RK3326
# (board R36S-V12, e.g. XRetro Engine XRE3326W). Used by new-card.ps1 and update.ps1.
#
# The card (the same places as the console's own card, so its start-up finds it):
#   sectors 0-33            protective MBR + GPT (made here)
#   sectors 34-32767        the console's start-up loader (idbloader, U-Boot, trust):
#                           the MAKER's files, copied off the console's original card
#   p1 "boot"  32768 +500 MiB  FAT: the original card's boot partition (logo, battery
#                           pictures...) + NZEUS's kernel, board file, extlinux.conf, VERSION
#   p2 "root"  1056768 +8 GiB  the NZEUS system (ext4 image from the release)
#   p3 "nzdata" 17833984..end  a small ext4 labelled nzgrow: the console makes a new one over
#                           the whole partition on its first start (nzeus-datamount)
# The standalone release includes its own loader and boot partition. As an alternative,
# Save-RkConsoleFiles copies these files off the user's original card (only read).
# Original card gone ("loader-only", Save-RkLoaderOnly): the loader comes off another
# card that starts the console (e.g. ArkOS4Clone, whose loader runs boot.ini), p1 is the
# release's empty FAT (card/loader-only/boot-empty.img) and gets NZEUS's boot.ini.
#
# Every function takes -Path: a disk ("\\.\PhysicalDrive3", needs admin) or, for the
# PC tests, a plain image file. Every write is read back and compared.

$ErrorActionPreference = "Stop"

$Script:BootAreaFirst = 34          # first sector after the GPT
$Script:BootAreaLast = 32767        # last sector before partition 1
$Script:P1Start = 32768;   $Script:P1Sectors = 1024000      # 500 MiB
$Script:P2Start = 1056768; $Script:P2Sectors = 16777216     # 8 GiB
$Script:P3Start = 17833984
$Script:MinDataSectors = 2097152    # p3 at least 1 GiB: a card of ~9.6 GB or more
$Script:TypeBasicData = [guid]"ebd0a0a2-b9e5-4433-87c0-68b6b72699c7"
$Script:TypeLinux = [guid]"0fc63daf-8483-4772-8e79-3d69d8477de4"

# ---------------------------------------------------------------- small helpers

function Open-Disk([string]$Path, [bool]$Write) {
    $access = if ($Write) { [IO.FileAccess]::ReadWrite } else { [IO.FileAccess]::Read }
    return [IO.File]::Open($Path, [IO.FileMode]::Open, $access, [IO.FileShare]::ReadWrite)
}

function Read-Sectors($fs, [long]$sector, [int]$count) {
    $b = New-Object byte[] ($count * 512)
    $fs.Position = $sector * 512
    $got = 0
    while ($got -lt $b.Length) {
        $n = $fs.Read($b, $got, $b.Length - $got)
        if ($n -le 0) { throw "the card ended early (sector $sector)." }
        $got += $n
    }
    return , $b
}

function Set-Le([byte[]]$b, [int]$o, [long]$v, [int]$n) {
    for ($i = 0; $i -lt $n; $i++) { $b[$o + $i] = [byte](($v -shr (8 * $i)) -band 0xFF) }
}
function Get-Le([byte[]]$b, [int]$o, [int]$n) {
    [long]$v = 0
    for ($i = $n - 1; $i -ge 0; $i--) { $v = ($v -shl 8) -bor $b[$o + $i] }
    return $v
}

# CRC-32 (the one GPT uses), table made once
$Script:CrcTable = $null
function Get-Crc32([byte[]]$b, [int]$o = 0, [int]$n = -1) {
    if ($n -lt 0) { $n = $b.Length - $o }
    # (all in [long]: PowerShell 5.1 reads 0xEDB88320 and 0xFFFFFFFF as NEGATIVE 32-bit numbers)
    [long]$poly = 3988292384; [long]$all = 4294967295
    if (-not $Script:CrcTable) {
        $Script:CrcTable = New-Object 'long[]' 256
        for ($i = 0; $i -lt 256; $i++) {
            [long]$c = $i
            for ($k = 0; $k -lt 8; $k++) { if ($c -band 1) { $c = $poly -bxor ($c -shr 1) } else { $c = $c -shr 1 } }
            $Script:CrcTable[$i] = $c
        }
    }
    [long]$crc = $all
    for ($i = $o; $i -lt $o + $n; $i++) { $crc = $Script:CrcTable[($crc -bxor $b[$i]) -band 255] -bxor ($crc -shr 8) }
    return [long]($crc -bxor $all)
}

function Get-Sha([string]$p) { return (Get-FileHash -Algorithm SHA256 -LiteralPath $p).Hash.ToLower() }

# the size of a disk or image, in bytes
function Get-DiskBytes([string]$Path, [long]$SizeBytes = -1) {
    if ($SizeBytes -ge 0) { return $SizeBytes }
    if (Test-Path -LiteralPath $Path -PathType Leaf) { return (Get-Item -LiteralPath $Path).Length }
    throw "give the card's size for $Path."
}

# Only the selected physical target is prepared. A RAW disk has no old table to clear.
function Initialize-RkTargetDisk([int]$Number, [long]$SizeBytes) {
    Send-RkProgress "Checking disk $Number before erasing" 0
    try { $disk = Get-Disk -Number $Number -ErrorAction Stop }
    catch { throw "Finding disk ${Number}: $($_.Exception.Message)" }
    if (-not $disk -or $disk.IsBoot -or $disk.IsSystem -or
        -not (Test-RkCardBus ([string]$disk.BusType)) -or $disk.Size -ne $SizeBytes) {
        throw "Preparing disk ${Number}: the selected SD card changed or is no longer present. Refresh the card list."
    }
    if ($disk.IsOffline -or $disk.IsReadOnly) {
        throw "Preparing disk ${Number}: Windows lists the selected SD card as offline or read-only."
    }
    if ($disk.PartitionStyle -ne "RAW") {
        Send-RkProgress "Running Windows Clear-Disk on disk $Number" 0
        try { Clear-Disk -Number $Number -RemoveData -RemoveOEM -Confirm:$false -ErrorAction Stop }
        catch { throw "Clearing partitions on disk ${Number}: $($_.Exception.Message)" }
        Write-RkInstallLog "Windows Clear-Disk returned successfully."
    } else {
        Write-RkInstallLog "Disk $Number is RAW. Skipping Clear-Disk."
    }
}

# ---------------------------------------------------------------- the partition table

# The GPT entries on a card (number, type, first, last, attributes, name), or $null.
function Get-RkPartitions([string]$Path) {
    $fs = Open-Disk $Path $false
    try {
        $h = Read-Sectors $fs 1 1
        if ([Text.Encoding]::ASCII.GetString($h, 0, 8) -ne "EFI PART") { return $null }
        $at = Get-Le $h 72 8; $n = Get-Le $h 80 4; $size = Get-Le $h 84 4
        if ($size -ne 128 -or $n -lt 4 -or $n -gt 256) { return $null }
        $e = Read-Sectors $fs $at ([int][math]::Ceiling($n * 128 / 512))
        $list = @()
        for ($i = 0; $i -lt $n; $i++) {
            $o = $i * 128
            $type = New-Object guid (, [byte[]]$e[$o..($o + 15)])
            if ($type -eq [guid]::Empty) { continue }
            $name = [Text.Encoding]::Unicode.GetString($e, $o + 56, 72).TrimEnd([char]0)
            $list += [pscustomobject]@{ Number = $i + 1; Type = $type; First = (Get-Le $e ($o + 32) 8)
                Last = (Get-Le $e ($o + 40) 8); Attributes = (Get-Le $e ($o + 48) 8); Name = $name }
        }
        return , $list
    } finally { $fs.Close() }
}

# What a card is: "original" (the console's own card: boot + root where the start-up
# looks for them), "nzeus" (a card made by this installer), or "" (anything else).
function Get-RkCardKind([string]$Path) {
    $p = Get-RkPartitions $Path
    if (-not $p -or $p.Count -lt 3) { return "" }
    $p1 = $p | Where-Object Number -eq 1; $p2 = $p | Where-Object Number -eq 2; $p3 = $p | Where-Object Number -eq 3
    if (-not ($p1 -and $p2 -and $p3)) { return "" }
    if ($p1.First -ne $Script:P1Start -or $p1.Last -ne $Script:P1Start + $Script:P1Sectors - 1) { return "" }
    if ($p2.First -ne $Script:P2Start -or $p2.Last -ne $Script:P2Start + $Script:P2Sectors - 1) { return "" }
    if ($p3.First -ne $Script:P3Start) { return "" }
    if ($p3.Name -eq "nzdata") { return "nzeus" }
    return "original"
}

# Big enough for the new card? A card sold as "16 GB" holds about 14.4-14.9 GB the way
# Windows counts (1 GB = 1024 x 1024 x 1024 bytes), so the line is at 14 GB, not 15 or 16
# (at 15 every real 16 GB card was left out). NZEUS itself needs about 10.2 GB (New-RkGpt).
function Test-RkCardSize([long]$Bytes) { return $Bytes -ge 14GB }

# A complete GPT for a card of $TotalSectors: returns the first 34 sectors (protective
# MBR + header + entries) and the last 33 (entries + backup header).
function New-RkGpt([long]$TotalSectors) {
    $last = $TotalSectors - 1
    $lastUsable = $TotalSectors - 34
    if ($lastUsable - $Script:P3Start + 1 -lt $Script:MinDataSectors) { throw "this card is too small: NZEUS needs a card of 16 GB or more." }
    $parts = @(
        @{ Type = $Script:TypeBasicData; First = $Script:P1Start; Last = $Script:P1Start + $Script:P1Sectors - 1; Attr = 4; Name = "boot" },   # 4 = "bootable": the start-up looks for it
        @{ Type = $Script:TypeLinux; First = $Script:P2Start; Last = $Script:P2Start + $Script:P2Sectors - 1; Attr = 0; Name = "root" },
        @{ Type = $Script:TypeLinux; First = $Script:P3Start; Last = $lastUsable; Attr = 0; Name = "nzdata" })   # Linux type: Windows doesn't offer to format it
    $entries = New-Object byte[] (128 * 128)
    for ($i = 0; $i -lt $parts.Count; $i++) {
        $o = $i * 128; $q = $parts[$i]
        [Array]::Copy($q.Type.ToByteArray(), 0, $entries, $o, 16)
        [Array]::Copy([guid]::NewGuid().ToByteArray(), 0, $entries, $o + 16, 16)
        Set-Le $entries ($o + 32) $q.First 8; Set-Le $entries ($o + 40) $q.Last 8; Set-Le $entries ($o + 48) $q.Attr 8
        $nb = [Text.Encoding]::Unicode.GetBytes($q.Name); [Array]::Copy($nb, 0, $entries, $o + 56, $nb.Length)
    }
    $entriesCrc = Get-Crc32 $entries
    $diskGuid = [guid]::NewGuid().ToByteArray()
    function Header([long]$my, [long]$other, [long]$entriesAt) {
        $h = New-Object byte[] 512
        [Array]::Copy([Text.Encoding]::ASCII.GetBytes("EFI PART"), 0, $h, 0, 8)
        Set-Le $h 8 0x00010000 4; Set-Le $h 12 92 4
        Set-Le $h 24 $my 8; Set-Le $h 32 $other 8; Set-Le $h 40 34 8; Set-Le $h 48 $lastUsable 8
        [Array]::Copy($diskGuid, 0, $h, 56, 16)
        Set-Le $h 72 $entriesAt 8; Set-Le $h 80 128 4; Set-Le $h 84 128 4; Set-Le $h 88 $entriesCrc 4
        Set-Le $h 16 (Get-Crc32 $h 0 92) 4                     # the header's own CRC, over 92 bytes
        return , $h
    }
    $mbr = New-Object byte[] 512
    [Array]::Copy([byte[]](0x00, 0x00, 0x02, 0x00, 0xEE, 0xFF, 0xFF, 0xFF), 0, $mbr, 446, 8)
    [long]$mbrCount = if ($last -gt 4294967295) { 4294967295 } else { $last }
    Set-Le $mbr 454 1 4; Set-Le $mbr 458 $mbrCount 4
    $mbr[510] = 0x55; $mbr[511] = 0xAA
    $front = New-Object byte[] (34 * 512)
    [Array]::Copy($mbr, 0, $front, 0, 512)
    [Array]::Copy((Header 1 $last 2), 0, $front, 512, 512)
    [Array]::Copy($entries, 0, $front, 1024, $entries.Length)
    $back = New-Object byte[] (33 * 512)
    [Array]::Copy($entries, 0, $back, 0, $entries.Length)
    [Array]::Copy((Header $last 1 ($last - 32)), 0, $back, 32 * 512, 512)
    return [pscustomobject]@{ Front = $front; Back = $back; BackAt = $last - 32 }
}

# ---------------------------------------------------------------- step 1: the original card

# "" when $Path's start-up loader looks like a Rockchip SD card's, else the reason.
function Test-RkBootArea([byte[]]$area) {
    # $area = sectors 34..32767; the loader parts sit at fixed sectors of the card
    function At([long]$sector, [int]$n) { return , [byte[]]$area[(($sector - 34) * 512)..(($sector - 34) * 512 + $n - 1)] }
    $first = At 64 4
    $idb = ($first | ForEach-Object { $_.ToString("x2") }) -join ""
    if ($idb -ne "3b8cdcfc") { return "no Rockchip start-up loader at sector 64" }
    if ([Text.Encoding]::ASCII.GetString((At 16384 6)) -ne "LOADER") { return "no U-Boot at sector 16384" }
    if ([Text.Encoding]::ASCII.GetString((At 24576 4)) -ne "BL3X") { return "no trust image at sector 24576" }
    return ""
}

# Copies the console's start-up loader and boot partition off its ORIGINAL card (only
# read) into $Dest: bootarea.bin, boot.img, card-info.txt. Returns a message.
function Save-RkConsoleFiles([string]$Path, [string]$Dest) {
    $kind = Get-RkCardKind $Path
    if ($kind -eq "") { throw "this is not the console's card (its partitions are not where the R36S RK3326 keeps them). Nothing was copied." }
    $fs = Open-Disk $Path $false
    try {
        $area = Read-Sectors $fs $Script:BootAreaFirst ($Script:BootAreaLast - $Script:BootAreaFirst + 1)
        $why = Test-RkBootArea $area
        if ($why) { throw "this card has ${why}: it is not an R36S RK3326 card. Nothing was copied." }
        $boot = Read-Sectors $fs $Script:P1Start $Script:P1Sectors
    } finally { $fs.Close() }
    if ([Text.Encoding]::ASCII.GetString($boot, 54, 5) -ne "FAT16" -and [Text.Encoding]::ASCII.GetString($boot, 82, 5) -ne "FAT32") {
        throw "the card's boot partition is not FAT. Nothing was copied."
    }
    New-Item -ItemType Directory -Force $Dest | Out-Null
    Remove-Item -LiteralPath (Join-Path $Dest "loader-only.txt") -ErrorAction SilentlyContinue   # (the original card wins)
    [IO.File]::WriteAllBytes((Join-Path $Dest "bootarea.bin"), $area)
    [IO.File]::WriteAllBytes((Join-Path $Dest "boot.img"), $boot)
    Set-Content -LiteralPath (Join-Path $Dest "card-info.txt") -Encoding ASCII -Value @(
        "copied $(Get-Date -Format s) from a card that was: $kind",
        "bootarea.bin sha256 $(Get-Sha (Join-Path $Dest 'bootarea.bin'))",
        "boot.img sha256 $(Get-Sha (Join-Path $Dest 'boot.img'))")
    return "The console's start-up files were copied (the original card was only read)."
}

# "" when $Dir holds usable console files, else the reason. Two kinds (Get-RkConsoleMode):
#   "maker"       bootarea.bin + boot.img, off the console's original card
#   "loader-only" bootarea.bin + loader-only.txt, off another card that starts this console
#                 (e.g. ArkOS4Clone) when the original card is gone: see Save-RkLoaderOnly
function Test-RkConsoleFiles([string]$Dir) {
    $a = Join-Path $Dir "bootarea.bin"; $b = Join-Path $Dir "boot.img"; $o = Join-Path $Dir "loader-only.txt"
    $only = Test-Path -LiteralPath $o
    if (-not (Test-Path -LiteralPath $a) -or (-not $only -and -not (Test-Path -LiteralPath $b))) { return "not saved yet" }
    if ((Get-Item -LiteralPath $a).Length -ne ($Script:BootAreaLast - $Script:BootAreaFirst + 1) * 512) { return "bootarea.bin has the wrong size" }
    if (-not $only -and (Get-Item -LiteralPath $b).Length -ne [long]$Script:P1Sectors * 512) { return "boot.img has the wrong size" }
    $why = Test-RkBootArea ([IO.File]::ReadAllBytes($a))
    if ($why) { return "bootarea.bin has $why" }
    return ""
}

function Get-RkConsoleMode([string]$Dir) {
    if (Test-Path -LiteralPath (Join-Path $Dir "loader-only.txt")) { return "loader-only" }
    return "maker"
}

# "" when the card at $Path has a Rockchip start-up loader at the usual places (whatever
# its partition table: ArkOS-style cards use an old MBR one), else the reason. Only reads.
function Test-RkLoaderCard([string]$Path) {
    $fs = Open-Disk $Path $false
    try { $area = Read-Sectors $fs $Script:BootAreaFirst ($Script:BootAreaLast - $Script:BootAreaFirst + 1) }
    catch { return "it could not be read ($($_.Exception.Message))" }
    finally { $fs.Close() }
    return (Test-RkBootArea $area)
}

# When the console's original card is gone: copies ONLY the start-up loader (sectors
# 34-32767) off another card that starts this console, e.g. one made with ArkOS4Clone
# (github.com/lcdyk0517/arkos4clone). That card is only read. Its loader runs boot.ini
# from the first partition, so a card made this way gets NZEUS's boot.ini (see
# Install-RkBootFiles) and an empty boot partition from the release instead of boot.img.
function Save-RkLoaderOnly([string]$Path, [string]$Dest) {
    $kind = Get-RkCardKind $Path
    if ($kind -eq "original") { throw "this is the console's original card: use it the normal way. Nothing was copied." }
    if ($kind -eq "nzeus") { throw "this card already has NZEUS on it: to update it use install.bat. Nothing was copied." }
    $fs = Open-Disk $Path $false
    try { $area = Read-Sectors $fs $Script:BootAreaFirst ($Script:BootAreaLast - $Script:BootAreaFirst + 1) } finally { $fs.Close() }
    $why = Test-RkBootArea $area
    if ($why) { throw "this card has ${why}: it can't start an R36S RK3326. Nothing was copied." }
    New-Item -ItemType Directory -Force $Dest | Out-Null
    Remove-Item -LiteralPath (Join-Path $Dest "boot.img") -ErrorAction SilentlyContinue   # (never mix two cards' files)
    [IO.File]::WriteAllBytes((Join-Path $Dest "bootarea.bin"), $area)
    Set-Content -LiteralPath (Join-Path $Dest "loader-only.txt") -Encoding ASCII -Value @(
        "copied $(Get-Date -Format s): only the start-up loader, from a card that was not the original",
        "bootarea.bin sha256 $(Get-Sha (Join-Path $Dest 'bootarea.bin'))")
    Remove-Item -LiteralPath (Join-Path $Dest "card-info.txt") -ErrorAction SilentlyContinue
    return "The start-up loader was copied (that card was only read)."
}

# ---------------------------------------------------------------- step 2: the new card

# The release's SHA256SUMS as a table: "card/system.img" -> hash
function Get-ReleaseSums([string]$Release) {
    $sums = @{}
    foreach ($l in Get-Content -LiteralPath (Join-Path $Release "card/SHA256SUMS")) {
        if ($l -match '^([0-9a-f]{64})\s+\*?(.+)$') { $sums[$Matches[2]] = $Matches[1] }
    }
    return $sums
}

# Recognize an advertised standalone release even if a boot file is missing.
function Test-RkStandaloneRelease([string]$Release) {
    if (Test-Path -LiteralPath (Join-Path $Release "card/standalone")) { return $true }
    $sums = Get-ReleaseSums $Release
    return ($sums.ContainsKey("card/standalone/bootarea.bin") -or $sums.ContainsKey("card/standalone/boot.img"))
}

# Both standalone boot images have fixed sizes and must be valid before any erase.
function Assert-RkStandaloneImage([string]$File, [long]$Size, [string]$Sha) {
    $src = $in = $hasher = $null
    try {
        if (-not $Sha) { throw "checksum is missing from card/SHA256SUMS." }
        if (-not (Test-Path -LiteralPath $File -PathType Leaf)) { throw "file is missing. Extract the entire ZIP again." }
        $src = [IO.File]::OpenRead($File)
        $in = New-Object IO.Compression.GZipStream($src, [IO.Compression.CompressionMode]::Decompress)
        $hasher = [Security.Cryptography.SHA256]::Create()
        $buf = New-Object byte[] 4MB
        [long]$total = 0
        while (($n = $in.Read($buf, 0, $buf.Length)) -gt 0) {
            $total += $n
            if ($total -gt $Size) { throw "image has the wrong size." }
            [void]$hasher.TransformBlock($buf, 0, $n, $null, 0)
        }
        if ($total -ne $Size) { throw "image has the wrong size." }
        [void]$hasher.TransformFinalBlock($buf, 0, 0)
        $hex = ($hasher.Hash | ForEach-Object { $_.ToString("x2") }) -join ""
        if ($hex -ne $Sha) { throw "SHA-256 verification failed. Extract the entire ZIP again." }
    } catch { throw "Checking packaged $(Split-Path $File -Leaf): $($_.Exception.Message)" }
    finally {
        if ($hasher) { $hasher.Dispose() }
        if ($in) { $in.Dispose() }
        if ($src) { $src.Dispose() }
    }
}

# Writes $data (bytes) at $sector and reads it back.
function Write-Checked($fs, [long]$sector, [byte[]]$data) {
    $fs.Position = $sector * 512
    $fs.Write($data, 0, $data.Length)
    $fs.Flush()
    $back = Read-Sectors $fs $sector ($data.Length / 512)
    if ([Convert]::ToBase64String($back) -ne [Convert]::ToBase64String($data)) {
        throw "the card read back differently at sector ${sector}: it may be failing or fake. Try another card."
    }
}

# Write only local stage checkpoints. A stopped process cannot catch a Windows bugcheck.
function Write-RkInstallLog([string]$Entry) {
    if (-not $Script:InstallLogPath) { return }
    try {
        $line = "$(Get-Date -Format o)  $($Entry -replace '[\r\n]+', ' ')`r`n"
        $data = [Text.Encoding]::UTF8.GetBytes($line)
        $stream = [IO.FileStream]::new($Script:InstallLogPath, [IO.FileMode]::Append, [IO.FileAccess]::Write,
            [IO.FileShare]::Read, 4096, [IO.FileOptions]::WriteThrough)
        try {
            $stream.Write($data, 0, $data.Length)
            $stream.Flush($true)
        } finally { $stream.Dispose() }
    } catch { $Script:InstallLogPath = "" }     # a log error must not cover a storage failure
}

function Start-RkInstallLog([int]$DiskNumber, [string]$Mode, [string]$Version, [string]$Directory = "") {
    $Script:InstallLogPath = ""
    $Script:LastInstallStage = ""
    try {
        if (-not $Directory) {
            $local = [Environment]::GetFolderPath([Environment+SpecialFolder]::LocalApplicationData)
            if (-not $local) { return "" }
            $Directory = Join-Path $local "NZEUS Deck/Installer"
        }
        [void][IO.Directory]::CreateDirectory($Directory)
        $name = "rk3326-$(Get-Date -Format yyyyMMdd-HHmmss)-$([guid]::NewGuid().ToString('N').Substring(0, 8)).log"
        $Script:InstallLogPath = Join-Path $Directory $name
        Write-RkInstallLog "NZEUS Deck $Version. New card install on disk $DiskNumber ($Mode). ERASE confirmed."
    } catch { $Script:InstallLogPath = "" }
    return $Script:InstallLogPath
}

# Progress used by the GUI and terminal. The journal keeps stage changes, not every percentage.
# is called as each part is written ("writing the system", 0.0 .. 1.0) and read back.
# No hook (the text installer, the tests): nothing happens.
$Script:ProgressHook = $null
function Set-RkProgress([scriptblock]$Hook) { $Script:ProgressHook = $Hook }
function Send-RkProgress([string]$What, [double]$Fraction) {
    if ($What -ne $Script:LastInstallStage) {
        Write-RkInstallLog $What
        $Script:LastInstallStage = $What
    }
    if ($Script:ProgressHook) { & $Script:ProgressHook $What $Fraction }
}

# Copies a file (or the unpacked .gz) to $sector, 4 MB at a time, and checks the
# written sectors against $Sha (the release's SHA256SUMS). Returns the byte count.
# $Label names the part for the progress hook ("the system"...).
function Write-ImageChecked($fs, [long]$sector, [string]$File, [string]$Sha, [long]$MaxBytes, [string]$Label = "") {
    $src = $in = $hasher = $null
    [long]$total = 0
    $what = if ($Label) { $Label } else { Split-Path $File -Leaf }
    $stage = "Opening $what"
    try {
        Send-RkProgress $stage 0
        $src = [IO.File]::OpenRead($File)
        $in = if ($File -like "*.gz") { New-Object IO.Compression.GZipStream($src, [IO.Compression.CompressionMode]::Decompress) } else { $src }
        $buf = New-Object byte[] 4MB
        $stage = "Writing $what"
        Send-RkProgress $stage 0
        $fs.Position = $sector * 512
        while ($true) {
            $fill = 0
            while ($fill -lt $buf.Length) { $n = $in.Read($buf, $fill, $buf.Length - $fill); if ($n -le 0) { break }; $fill += $n }
            if ($fill -eq 0) { break }
            if ($fill % 512) { throw "$File is not a whole number of sectors." }
            if ($total + $fill -gt $MaxBytes) { throw "$File is bigger than its partition." }
            $fs.Write($buf, 0, $fill)
            $total += $fill
            # (how far: the packed file's position, so it works for .gz too)
            if ($Label) { Send-RkProgress "Writing $Label" ([double]$src.Position / [math]::Max([double]1, [double]$src.Length)) }
            if ($fill -lt $buf.Length) { break }
        }
        $stage = "Flushing $what"
        Send-RkProgress $stage 0
        $fs.Flush()
        $stage = "Checking $what"
        Send-RkProgress $stage 0
        $hasher = [Security.Cryptography.SHA256]::Create()
        $fs.Position = $sector * 512
        [long]$left = $total
        while ($left -gt 0) {
            $want = [int][math]::Min([long]$buf.Length, $left)
            $got = 0
            while ($got -lt $want) { $n = $fs.Read($buf, $got, $want - $got); if ($n -le 0) { throw "the card ended early." }; $got += $n }
            [void]$hasher.TransformBlock($buf, 0, $want, $null, 0)
            $left -= $want
            if ($Label) { Send-RkProgress $stage (1 - [double]$left / [math]::Max([double]1, [double]$total)) }
        }
        [void]$hasher.TransformFinalBlock($buf, 0, 0)
        $hex = ($hasher.Hash | ForEach-Object { $_.ToString("x2") }) -join ""
        if ($hex -ne $Sha) { throw "$(Split-Path -Leaf $File) read back differently from the card: it may be failing or fake. Try another card." }
        return $total
    } catch { throw "${stage}: $($_.Exception.Message)" }
    finally {
        if ($hasher) { $hasher.Dispose() }
        if ($in) { $in.Dispose() }
        if ($src -and $src -ne $in) { $src.Dispose() }
    }
}

# Writes the whole NZEUS card at $Path (a disk with NO partitions left, or an image file
# of $SizeBytes): the console's loader + boot partition from $ConsoleDir, then the
# release's system and data area, then the partition table (last, so Windows only
# sees partitions once everything else is in place). The NZEUS boot files go into p1
# afterwards (Install-RkBootFiles) for copied loaders. Standalone p1 already has them.
function Write-RkNewCard([string]$Path, [long]$SizeBytes = -1, [string]$ConsoleDir, [string]$Release, [int]$DiskNumber = -1, [switch]$Standalone) {
    Send-RkProgress "Checking the installation files" 0
    if (-not $Standalone) {
        $why = Test-RkConsoleFiles $ConsoleDir
        if ($why) { throw "the console's start-up files: $why." }
    }
    $bytes = Get-DiskBytes $Path $SizeBytes
    $gpt = New-RkGpt ([long][math]::Floor($bytes / 512))          # (also refuses a too small card)
    $sums = Get-ReleaseSums $Release
    foreach ($k in @("card/system.img", "card/data.img")) { if (-not $sums[$k]) { throw "the release has no $k in card/SHA256SUMS." } }
    if ($Standalone) {
        $bootAreaFile = Join-Path $Release "card/standalone/bootarea.bin.gz"
        $bootAreaSha = $sums["card/standalone/bootarea.bin"]
        $bootAreaSize = ($Script:BootAreaLast - $Script:BootAreaFirst + 1) * 512
        $bootFile = Join-Path $Release "card/standalone/boot.img.gz"
        $bootSha = $sums["card/standalone/boot.img"]
        Send-RkProgress "Checking the packaged start-up files" 0
        Assert-RkStandaloneImage $bootAreaFile $bootAreaSize $bootAreaSha
        Assert-RkStandaloneImage $bootFile ([long]$Script:P1Sectors * 512) $bootSha
    } elseif ((Get-RkConsoleMode $ConsoleDir) -eq "loader-only") {
        if (-not $sums["card/loader-only/boot-empty.img"]) { throw "this release can't make a card without the console's original card." }
        $bootFile = Join-Path $Release "card/loader-only/boot-empty.img.gz"; $bootSha = $sums["card/loader-only/boot-empty.img"]
    } else {
        $bootFile = Join-Path $ConsoleDir "boot.img"; $bootSha = Get-Sha $bootFile
    }
    if ($DiskNumber -ge 0) {
        if ($Path -ne "\\.\PhysicalDrive$DiskNumber") { throw "The selected disk path does not match disk $DiskNumber. Refresh the card list." }
        Initialize-RkTargetDisk -Number $DiskNumber -SizeBytes $bytes
    }
    Send-RkProgress "Opening the card for writing" 0
    try { $fs = Open-Disk $Path $true }
    catch { throw "Opening the card for writing: $($_.Exception.Message)" }
    try {
        # an old partition table must not survive half way: wipe both ends first
        Send-RkProgress "Clearing the old partition tables" 0
        try {
            Write-Checked $fs 0 (New-Object byte[] (34 * 512))
            Write-Checked $fs $gpt.BackAt (New-Object byte[] (33 * 512))
        } catch { throw "Clearing the old partition tables: $($_.Exception.Message)" }
        if ($Standalone) {
            [void](Write-ImageChecked $fs $Script:BootAreaFirst $bootAreaFile $bootAreaSha $bootAreaSize "the start-up loader")
        } else {
            Send-RkProgress "Writing the start-up loader" 0
            try { Write-Checked $fs $Script:BootAreaFirst ([IO.File]::ReadAllBytes((Join-Path $ConsoleDir "bootarea.bin"))) }
            catch { throw "Writing the start-up loader: $($_.Exception.Message)" }
        }
        [void](Write-ImageChecked $fs $Script:P1Start $bootFile $bootSha ([long]$Script:P1Sectors * 512) "the boot partition")
        [void](Write-ImageChecked $fs $Script:P2Start (Join-Path $Release "card/system.img.gz") $sums["card/system.img"] ([long]$Script:P2Sectors * 512) "the system")
        [void](Write-ImageChecked $fs $Script:P3Start (Join-Path $Release "card/data.img.gz") $sums["card/data.img"] ([long]$Script:MinDataSectors * 512) "the data area")
        Send-RkProgress "Writing the partition table" 1
        try {
            Write-Checked $fs $gpt.BackAt $gpt.Back
            Write-Checked $fs 0 $gpt.Front
        } catch { throw "Writing the partition table: $($_.Exception.Message)" }
    } finally { $fs.Close() }
}

# Puts NZEUS's boot files into the card's boot partition, mounted by Windows at $Root
# (or a plain folder in the tests): nzeus\Image, nzeus\rk3326-r36s-v12.dtb, nzeus\VERSION,
# and NZEUS's extlinux\extlinux.conf (the console's own one is kept once, as
# extlinux.conf.arkos). Every file is checked against the release's SHA256SUMS.
# -BootIni (a loader-only card, see Save-RkLoaderOnly): also puts the release's boot.ini
# in the root. On an update, a boot.ini that NZEUS put there is replaced too (the
# console's own boot.ini, if any, is never touched).
function Install-RkBootFiles([string]$Root, [string]$Release, [switch]$BootIni) {
    $sums = Get-ReleaseSums $Release
    $files = @("nzeus/Image", "nzeus/rk3326-r36s-v12.dtb", "nzeus/VERSION", "extlinux/extlinux.conf")
    foreach ($f in $files) { if (-not $sums["card/boot/$f"]) { throw "the release has no card/boot/$f in SHA256SUMS." } }
    # (source in the release -> place on the card, and its checksum)
    $copy = @(foreach ($f in $files) { [pscustomobject]@{ From = "card/boot/$f"; To = $f; Sha = $sums["card/boot/$f"] } })
    $iniOnCard = Join-Path $Root "boot.ini"
    $ours = (Test-Path -LiteralPath $iniOnCard) -and ([IO.File]::ReadAllText($iniOnCard) -match '(?m)^# NZEUS Deck')
    if ($BootIni -or $ours) {
        if (-not $sums["card/loader-only/boot.ini"]) { throw "the release has no card/loader-only/boot.ini in SHA256SUMS." }
        if ($BootIni -and (Test-Path -LiteralPath $iniOnCard) -and -not $ours) { throw "the boot partition already has a boot.ini that is not NZEUS's. Nothing was changed." }
        $copy += [pscustomobject]@{ From = "card/loader-only/boot.ini"; To = "boot.ini"; Sha = $sums["card/loader-only/boot.ini"] }
    }
    $stockConf = Join-Path $Root "extlinux/extlinux.conf"
    $keep = Join-Path $Root "extlinux/extlinux.conf.arkos"
    if ((Test-Path -LiteralPath $stockConf) -and -not (Test-Path -LiteralPath $keep)) { Copy-Item -LiteralPath $stockConf $keep }
    foreach ($c in $copy) {
        $to = Join-Path $Root $c.To
        $parent = Split-Path -Parent $to
        # Windows PowerShell 5.1 rejects New-Item on an existing drive root.
        if (-not (Test-Path -LiteralPath $parent -PathType Container)) {
            New-Item -ItemType Directory -Force -Path $parent | Out-Null
        }
        Copy-Item -LiteralPath (Join-Path $Release $c.From) ($to + ".new") -Force
        if ((Get-Sha ($to + ".new")) -ne $c.Sha) { Remove-Item -LiteralPath ($to + ".new"); throw "$($c.To) was not copied correctly. Try again." }
    }
    # only now replace the old ones (a cut-off copy leaves the old files working)
    foreach ($c in $copy) { Move-Item -LiteralPath ((Join-Path $Root $c.To) + ".new") (Join-Path $Root $c.To) -Force }
    foreach ($c in $copy) {
        if ((Get-Sha (Join-Path $Root $c.To)) -ne $c.Sha) { throw "$($c.To) differs after copying. Try again." }
    }
    return (Get-Content -LiteralPath (Join-Path $Root "nzeus/VERSION") -Raw).Trim()
}

# Update a card made before: the system (p2) is written again, the boot files replaced.
# The data area (p3) is not touched.
function Write-RkSystem([string]$Path, [string]$Release) {
    if ((Get-RkCardKind $Path) -ne "nzeus") { throw "this is not a card made by install-new-card.bat. Nothing was changed." }
    $sums = Get-ReleaseSums $Release
    $fs = Open-Disk $Path $true
    try { [void](Write-ImageChecked $fs $Script:P2Start (Join-Path $Release "card/system.img.gz") $sums["card/system.img"] ([long]$Script:P2Sectors * 512) "the system") }
    finally { $fs.Close() }
}

# ---------------------------------------------------------------- Windows disks

# The ways a PC's OWN disks are connected (Windows' BusType names). A card can come as
# "USB" (card reader), "SD"/"MMC" (a laptop's slot) or, with some laptop slot drivers,
# "SCSI" or "Unknown": so the rule is "not one of the PC's own kinds", not a short list
# of card kinds (a laptop's slot was missed that way). The system/boot disks are always
# left out too (Get-RkCardDisks).
$Script:PcDiskBuses = @("NVMe", "SATA", "ATA", "SAS", "RAID", "ATAPI", "SSA", "iSCSI", "Fibre Channel",
    "Storage Spaces", "File Backed Virtual", "Microsoft Reserved")
function Test-RkCardBus([string]$BusType) { return -not ($BusType -in $Script:PcDiskBuses) }

# Disks that could be SD cards (never the PC's own disks).
# (Tests only: NZ_RK_FAKE_DISKS = a JSON file listing card IMAGE files as disks:
#  [{"Number":7,"FriendlyName":"..","BusType":"SD","Size":..,"Path":"C:\\x.img","BootRoot":"C:\\folder"}])
function Get-RkCardDisks {
    if ($env:NZ_RK_FAKE_DISKS) {
        # (PowerShell 5.1 hands a JSON list on as ONE object: unpack it with @() first)
        $list = Get-Content -Raw -LiteralPath $env:NZ_RK_FAKE_DISKS | ConvertFrom-Json
        return @(foreach ($x in @($list)) {
            [pscustomobject]@{ Number = $x.Number; FriendlyName = $x.FriendlyName; SizeBytes = [long]$x.Size; BusType = $x.BusType
                Path = $x.Path; BootRoot = $x.BootRoot; Kind = (Get-RkCardKind $x.Path) } })
    }
    return @(Get-Disk | Where-Object { (Test-RkCardBus ([string]$_.BusType)) -and -not $_.IsSystem -and -not $_.IsBoot -and $_.Size -gt 0 } |
        ForEach-Object { [pscustomobject]@{ Number = $_.Number; FriendlyName = $_.FriendlyName; SizeBytes = [long]$_.Size
            BusType = [string]$_.BusType
            Path = "\\.\PhysicalDrive$($_.Number)"; Kind = (Get-RkCardKind "\\.\PhysicalDrive$($_.Number)") } })
}

# What a card is, for the lists: Role = "original" (the console's own card), "loader"
# (another system that starts the console, e.g. ArkOS4Clone), "nzeus", or "none"; Text
# says it in words. Only reads.
function Get-RkCardRole([string]$Path) {
    try {
        $k = Get-RkCardKind $Path
        if ($k -eq "original") { return [pscustomobject]@{ Role = "original"; Text = "the console's ORIGINAL card" } }
        if ($k -eq "nzeus") { return [pscustomobject]@{ Role = "nzeus"; Text = "a card with NZEUS on it" } }
        $why = Test-RkLoaderCard $Path
        if ($why) { return [pscustomobject]@{ Role = "none"; Text = "not a console card: $why" } }
        return [pscustomobject]@{ Role = "loader"; Text = "a card that starts the console (ArkOS or similar)" }
    } catch { return [pscustomobject]@{ Role = "none"; Text = "could not be read: $($_.Exception.Message)" } }
}

# One line per disk Windows shows, and what the installer makes of it: printed when no
# card was found, so a photo of the screen says why. $Disks: Get-Disk's objects (or, in
# the tests, objects with the same names plus a Path). Only reads.
function Get-RkDiskReport($Disks = $null) {
    if ($null -eq $Disks) { $Disks = @(Get-Disk) }
    foreach ($d in @($Disks)) {
        $bus = [string]$d.BusType
        $path = if ($d.PSObject.Properties["Path"]) { $d.Path } else { "\\.\PhysicalDrive$($d.Number)" }
        $what = if ($d.IsSystem -or $d.IsBoot) { "the PC's own Windows disk: never used" }
            elseif (-not (Test-RkCardBus $bus)) { "the PC's own disk: never used" }
            elseif (-not ([long]$d.Size -gt 0)) { "empty (no card in it)" }
            else { (Get-RkCardRole $path).Text }
        "  disk {0}: {1}, {2}, {3:N1} GB: {4}" -f $d.Number, $d.FriendlyName, $(if ($bus) { $bus } else { "?" }), ([long]$d.Size / 1GB), $what
    }
}

# Where Windows mounted partition 1 of disk $Number, as a drive ("E:\"), or "".
# (A drive letter is given if Windows didn't: PowerShell 5.1 handles "\\?\Volume" paths badly.)
# Keep transient storage errors quiet while waiting. Give the caller the Windows error on failure.
function Get-RkBootRoot([int]$Number, [ref]$MountError) {
    $refreshErrors = @()
    $mountErrors = @()
    for ($i = 0; $i -lt 30; $i++) {
        Update-Disk -Number $Number -ErrorAction SilentlyContinue -ErrorVariable refreshErrors
        $part = Get-Partition -DiskNumber $Number -PartitionNumber 1 -ErrorAction SilentlyContinue -ErrorVariable +mountErrors
        if ($part) {
            if (-not $part.DriveLetter -or $part.DriveLetter -eq [char]0) {
                $part | Add-PartitionAccessPath -AssignDriveLetter -ErrorAction SilentlyContinue -ErrorVariable +mountErrors
                $part = Get-Partition -DiskNumber $Number -PartitionNumber 1 -ErrorAction SilentlyContinue -ErrorVariable +mountErrors
            }
            if ($part -and $part.DriveLetter -and $part.DriveLetter -ne [char]0) {
                $v = $part | Get-Volume -ErrorAction SilentlyContinue -ErrorVariable +mountErrors
                if ($v -and $v.FileSystem -like "FAT*") { return "$($part.DriveLetter):\" }
            }
        }
        Start-Sleep -Milliseconds 500
    }
    if ($MountError) {
        if ($mountErrors) { $MountError.Value = $mountErrors[-1].Exception.Message }
        elseif ($refreshErrors) { $MountError.Value = $refreshErrors[-1].Exception.Message }
    }
    return ""
}

Export-ModuleMember -Function Get-Crc32, Get-RkPartitions, Get-RkCardKind, New-RkGpt, Test-RkBootArea, Save-RkConsoleFiles,
    Test-RkConsoleFiles, Get-RkConsoleMode, Test-RkLoaderCard, Save-RkLoaderOnly, Get-ReleaseSums, Test-RkStandaloneRelease, Write-RkNewCard,
    Install-RkBootFiles, Write-RkSystem, Test-RkCardBus, Get-RkCardDisks, Get-RkCardRole, Get-RkDiskReport, Get-RkBootRoot,
    Set-RkProgress, Send-RkProgress, Start-RkInstallLog, Write-RkInstallLog, Test-RkCardSize
