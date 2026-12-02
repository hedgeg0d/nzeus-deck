# GUI test of gui-new-card.ps1 with the REAL release zip: the window is opened off
# screen and driven by its own buttons through a whole "original card gone" install
# onto card IMAGE files (an ArkOS4Clone-style stand-in + a blank "16 GB card"), and a
# picture of every page is saved in OUT_DIR\shots (look at them). No admin, no card.
#   powershell -NoProfile -ExecutionPolicy Bypass -File tests\test-gui-rk3326.ps1 RELEASE.zip OUT_DIR
param([Parameter(Mandatory = $true)][string]$Zip, [Parameter(Mandatory = $true)][string]$Out)
$ErrorActionPreference = "Stop"
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$fail = 0
function Check([string]$name, [bool]$ok, [string]$d = "") { if ($ok) { "PASS $name" } else { "FAIL $name $d"; $script:fail++ } }
function New-SparseFile([string]$p, [long]$size) {
    [IO.File]::WriteAllBytes($p, [byte[]]@()); & fsutil sparse setflag $p | Out-Null
    $fs = [IO.File]::Open($p, "Open", "ReadWrite"); $fs.SetLength($size); $fs.Close()
}
if (Test-Path $Out) { Remove-Item -Recurse -Force $Out }
New-Item -ItemType Directory "$Out\shots", "$Out\bootroot" | Out-Null
Add-Type -AssemblyName System.IO.Compression.FileSystem
[IO.Compression.ZipFile]::ExtractToDirectory((Resolve-Path $Zip).Path, (Join-Path $Out "rel"))
$rel = (Get-ChildItem (Join-Path $Out "rel") -Directory | Select-Object -First 1).FullName

# the "cards": an ArkOS4Clone-style card (old MBR table + Rockchip loader at the usual
# sectors) and a blank 16 GB card
$ark = Join-Path $Out "arkos.img"; New-SparseFile $ark ([long]16GB)
$fs = [IO.File]::Open($ark, "Open", "ReadWrite")
$mbr = New-Object byte[] 512; $mbr[450] = 0x0C; $mbr[455] = 0x80; $mbr[510] = 0x55; $mbr[511] = 0xAA
$fs.Position = 0; $fs.Write($mbr, 0, 512)
foreach ($x in @(@(64, [byte[]](0x3b, 0x8c, 0xdc, 0xfc)), @(16384, [Text.Encoding]::ASCII.GetBytes("LOADER  ")), @(24576, [Text.Encoding]::ASCII.GetBytes("BL3X")))) {
    $fs.Position = [long]$x[0] * 512; $fs.Write($x[1], 0, $x[1].Length)
}
$fs.Close()
$arkSha = (Get-FileHash $ark).Hash
$blank = Join-Path $Out "blank.img"; New-SparseFile $blank 15931539456
@(@{ Number = 7; FriendlyName = "SD card slot"; BusType = "SD"; Size = 16GB; Path = $ark; BootRoot = "" },
  @{ Number = 8; FriendlyName = "USB card reader"; BusType = "USB"; Size = 15931539456; Path = $blank; BootRoot = "$Out\bootroot" }) |
    ConvertTo-Json | Set-Content "$Out\disks.json" -Encoding ASCII
$env:NZ_RK_FAKE_DISKS = "$Out\disks.json"; $env:NZ_RK_RELEASE = $rel; $env:NZ_RK_CONSOLE_DIR = "$Out\your-console"

# the window, off screen
. (Join-Path $here "..\gui-new-card.ps1") -NoShow
$form.StartPosition = "Manual"; $form.Location = New-Object Drawing.Point(-3000, -3000); $form.ShowInTaskbar = $false
$form.Show(); [Windows.Forms.Application]::DoEvents()
$n = 0
function Shot([string]$name) {
    [Windows.Forms.Application]::DoEvents()
    $b = New-Object Drawing.Bitmap($form.Width, $form.Height)
    $form.DrawToBitmap($b, (New-Object Drawing.Rectangle(0, 0, $form.Width, $form.Height)))
    $script:n++; $b.Save(("{0}\shots\{1:D2}-{2}.png" -f $Out, $script:n, $name), [Drawing.Imaging.ImageFormat]::Png); $b.Dispose()
}
function Wait-Until([scriptblock]$cond, [int]$seconds, [scriptblock]$during = $null) {
    $t0 = Get-Date; $did = $false
    while (-not (& $cond)) {
        [Windows.Forms.Application]::DoEvents(); Start-Sleep -Milliseconds 40
        if ($during -and -not $did -and ((Get-Date) - $t0).TotalSeconds -gt 3) { & $during; $did = $true }
        if (((Get-Date) - $t0).TotalSeconds -gt $seconds) { return $false }
    }
    return $true
}
try {
    Shot "welcome"
    if ($standaloneRelease) {
        Check "standalone_offers_working_card_option" $bSourceOption.Visible
        $bStart.PerformClick(); [Windows.Forms.Application]::DoEvents()
        Check "standalone_start_goes_straight_to_target" ($script:current -eq "target" -and $script:useStandalone)
        Check "standalone_target_includes_blank_card" ([bool]($listTarget.Items | Where-Object { $_.Disk.Number -eq 8 }))
        Check "standalone_target_needs_confirmation" (-not $bWrite.Enabled)
        Shot "standalone-target"
        Show-Page "welcome"
        $bSourceOption.PerformClick()
    } else {
        $bStart.PerformClick()
    }
    [Windows.Forms.Application]::DoEvents()
    Check "working_card_route_goes_to_console_card" ($script:current -eq "source" -and -not $script:useStandalone)
    Check "source_lists_both_cards" ($listSource.Items.Count -eq 2)
    if ($script:current -ne "source" -or $listSource.Items.Count -ne 2) { throw "The expected source cards were not shown." }
    $i = 0; for ($k = 0; $k -lt $listSource.Items.Count; $k++) { if ($listSource.Items[$k].Good) { $i = $k } }
    $listSource.SelectedIndex = $i; [Windows.Forms.Application]::DoEvents()
    Check "arkos_card_marked_usable" ($listSource.Items[$i].Note -like "*starts the console*")
    Check "use_needs_the_test_tick" (-not $bUse.Enabled -and $okTest.Visible)
    Shot "console-card"
    $okTest.Checked = $true; [Windows.Forms.Application]::DoEvents()
    Check "tick_enables_use" ($bUse.Enabled)
    $bUse.PerformClick()
    Check "loader_saved" (Wait-Until { $script:current -ne "work" } 60)
    Check "then_the_new_card_page" ($script:current -eq "target") $endText.Text
    Check "arkos_card_only_read" ((Get-FileHash $ark).Hash -eq $arkSha)
    $j = 0; for ($k = 0; $k -lt $listTarget.Items.Count; $k++) { if ($listTarget.Items[$k].Disk.Number -eq 8) { $j = $k } }
    Check "target_lists_16gb_cards_with_warnings" ($listTarget.Items.Count -eq 2 -and ($listTarget.Items | Where-Object { $_.Note -like "WARNING*ArkOS*" }))
    $listTarget.SelectedIndex = $j; [Windows.Forms.Application]::DoEvents()
    Check "write_needs_ERASE" (-not $bWrite.Enabled)
    $eraseBox.Text = "erase"; [Windows.Forms.Application]::DoEvents()
    Check "lower_case_erase_not_enough" (-not $bWrite.Enabled)
    $eraseBox.Text = "ERASE"; [Windows.Forms.Application]::DoEvents()
    Check "ERASE_enables_write" ($bWrite.Enabled)
    Shot "new-card"
    $bWrite.PerformClick()
    $ok = Wait-Until { $script:current -eq "end" } 600 { Shot "writing" }
    Check "write_finished" $ok
    Shot "done"
    Check "done_page" ($endTitle.Text -eq "Done") ($endTitle.Text + ": " + $endText.Text)
    Check "card_is_nzeus" ((Get-RkCardKind $blank) -eq "nzeus")
    Check "boot_ini_on_card" ((Test-Path "$Out\bootroot\boot.ini") -and (Test-Path "$Out\bootroot\nzeus\Image"))
    # an error page: a card that's too small
    $small = Join-Path $Out "small.img"; New-SparseFile $small ([long]8GB)
    $script:busy = $false; Show-Page "target"
    Start-Work @{ Kind = "write"; Path = $small; Number = 9; Size = [long]8GB; Fake = $true; BootRoot = "$Out\bootroot"; Console = $console; Release = $release; Mode = "loader-only" } {
        Show-Error $sync.Error "target" }
    [void](Wait-Until { $script:current -eq "end" } 60)
    Shot "error"
    Check "error_page_says_why" ($endTitle.Text -eq "Something went wrong" -and $endText.Text -like "*too small*") $endText.Text
} finally {
    $script:busy = $false; $form.Close()
    Remove-Item Env:NZ_RK_FAKE_DISKS, Env:NZ_RK_RELEASE, Env:NZ_RK_CONSOLE_DIR -ErrorAction SilentlyContinue
}
"pictures: $Out\shots"
"RK3326 GUI TEST: $(if ($fail) { 'FAILED' } else { 'ALL PASS' })"
if ($fail) { exit 1 }
