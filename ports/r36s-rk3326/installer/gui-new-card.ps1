# gui-new-card.ps1 - the NZEUS Deck installer WINDOW for the R36S with a Rockchip RK3326
# (board R36S-V12). Started by install-new-card.bat. Does what new-card.ps1 does (the
# text version, still there), with the same tested functions from NzeusRk3326.psm1:
# A NEW card (16 GB or more) is erased and NZEUS is written on it, every part checked.
# Use the ZIP's start-up files or choose a working card as a read-only source.
# NZEUS LAB look: black, white, ONE cyan (#00d7ea), JetBrains Mono, the approved bolt and
# wordmark (gui\). The slow parts run in a second PowerShell so the window never freezes.
#
# -NoShow: builds the window but does not open it (the GUI test drives and photographs it).
param([switch]$NoShow)
$ErrorActionPreference = "Stop"
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$fake = [bool]$env:NZ_RK_FAKE_DISKS                  # (tests: card IMAGE files, no admin needed)

# Writing a card directly needs administrator rights: ask Windows once.
if (-not $fake -and -not $NoShow) {
    $me = [Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()
    if (-not $me.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
        Start-Process powershell -Verb RunAs -ArgumentList @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", "`"$PSCommandPath`"")
        exit
    }
}
try {
    Add-Type -AssemblyName System.Windows.Forms, System.Drawing
} catch {
    # no window possible on this PC: the text installer does the same job
    & (Join-Path $here "new-card.ps1"); exit
}
$module = Join-Path $here "NzeusRk3326.psm1"
Import-Module $module -Force
$release = Split-Path -Parent $here
if (-not (Test-Path (Join-Path $release "card"))) { $release = Split-Path -Parent $release }
$console = Join-Path $here "your-console"
# (tests only: another release folder and console-files folder)
if ($env:NZ_RK_RELEASE) { $release = $env:NZ_RK_RELEASE }
if ($env:NZ_RK_CONSOLE_DIR) { $console = $env:NZ_RK_CONSOLE_DIR }
$version = (Get-Content (Join-Path $release "card/boot/nzeus/VERSION") -Raw).Trim()
$standaloneRelease = Test-RkStandaloneRelease $release
$script:useStandalone = $false

# ---------------------------------------------------------------- the look
$C = @{ Bg = [Drawing.Color]::FromArgb(0, 0, 0); Panel = [Drawing.Color]::FromArgb(9, 13, 15)
        Line = [Drawing.Color]::FromArgb(40, 49, 55); White = [Drawing.Color]::FromArgb(240, 245, 246)
        Muted = [Drawing.Color]::FromArgb(169, 186, 193); Cyan = [Drawing.Color]::FromArgb(0, 215, 234) }
# JetBrains Mono from gui\fonts (OFL licence, gui\fonts\OFL.txt); Consolas if it can't load
$fonts = New-Object Drawing.Text.PrivateFontCollection
foreach ($f in "JetBrainsMono-Regular.ttf", "JetBrainsMono-Medium.ttf") {
    $p = Join-Path $here "gui\fonts\$f"; if (Test-Path $p) { try { $fonts.AddFontFile($p) } catch { } }
}
$family = if ($fonts.Families.Count -gt 0) { $fonts.Families[0] } else { New-Object Drawing.FontFamily("Consolas") }
function Font([float]$size, [switch]$Bold) {
    $style = if ($Bold) { [Drawing.FontStyle]::Bold } else { [Drawing.FontStyle]::Regular }
    return New-Object Drawing.Font($family, $size, $style, [Drawing.GraphicsUnit]::Point)
}
# (text boxes draw with GDI, which can't use a font loaded this way: Consolas there)
$boxFont = New-Object Drawing.Font("Consolas", 12)

function New-Label([string]$text, [int]$x, [int]$y, [int]$w, [int]$h, $font, $color) {
    $l = New-Object Windows.Forms.Label
    $l.Text = $text; $l.Location = New-Object Drawing.Point($x, $y); $l.Size = New-Object Drawing.Size($w, $h)
    $l.Font = $font; $l.ForeColor = $color; $l.BackColor = [Drawing.Color]::Transparent
    $l.UseCompatibleTextRendering = $true                 # (so the loaded font is used)
    return $l
}
# Flat buttons: the main one cyan with black letters, the others outlined
function New-Button([string]$text, [int]$x, [int]$y, [int]$w, [switch]$Main) {
    $b = New-Object Windows.Forms.Button
    $b.Text = $text; $b.Location = New-Object Drawing.Point($x, $y); $b.Size = New-Object Drawing.Size($w, 40)
    $b.FlatStyle = "Flat"; $b.Font = Font 10.5 -Bold; $b.UseCompatibleTextRendering = $true; $b.Cursor = "Hand"
    if ($Main) {
        $b.BackColor = $C.Cyan; $b.ForeColor = $C.Bg; $b.FlatAppearance.BorderSize = 0
        # switched off = dark grey, so it never looks pressable
        $b.Add_EnabledChanged({ param($s, $e) $s.BackColor = if ($s.Enabled) { $C.Cyan } else { $C.Line } })
    }
    else { $b.BackColor = $C.Bg; $b.ForeColor = $C.White; $b.FlatAppearance.BorderColor = $C.Line }
    return $b
}
# A card list: each row two lines (name + size, then what the card is), drawn by us
function New-CardList([int]$x, [int]$y, [int]$w, [int]$h) {
    $lb = New-Object Windows.Forms.ListBox
    $lb.Location = New-Object Drawing.Point($x, $y); $lb.Size = New-Object Drawing.Size($w, $h)
    $lb.DrawMode = "OwnerDrawFixed"; $lb.ItemHeight = 52; $lb.BorderStyle = "FixedSingle"
    $lb.BackColor = $C.Panel; $lb.ForeColor = $C.White; $lb.IntegralHeight = $false
    $lb.Add_DrawItem({
        param($s, $e)
        if ($e.Index -lt 0) { return }
        $it = $s.Items[$e.Index]
        $sel = ($e.State -band [Windows.Forms.DrawItemState]::Selected) -ne 0
        $bg = if ($sel) { $C.Line } else { $C.Panel }
        $e.Graphics.FillRectangle((New-Object Drawing.SolidBrush($bg)), $e.Bounds)
        if ($sel) { $e.Graphics.FillRectangle((New-Object Drawing.SolidBrush($C.Cyan)), $e.Bounds.X, $e.Bounds.Y, 4, $e.Bounds.Height) }
        $e.Graphics.TextRenderingHint = "AntiAliasGridFit"
        $e.Graphics.DrawString($it.Title, (Font 11 -Bold), (New-Object Drawing.SolidBrush($C.White)), $e.Bounds.X + 14, $e.Bounds.Y + 7)
        $color = if ($it.Good) { $C.Cyan } else { $C.Muted }
        $e.Graphics.DrawString($it.Note, (Font 9.5), (New-Object Drawing.SolidBrush($color)), $e.Bounds.X + 14, $e.Bounds.Y + 29)
        $e.Graphics.DrawLine((New-Object Drawing.Pen($C.Line)), $e.Bounds.X, $e.Bounds.Bottom - 1, $e.Bounds.Right, $e.Bounds.Bottom - 1)
    })
    return $lb
}
# the rows' text: ToString is what a screen reader says
function New-Row($disk, [string]$note, [bool]$good) {
    $r = [pscustomobject]@{ Disk = $disk; Title = ("{0}   {1:N1} GB" -f $disk.FriendlyName, ($disk.SizeBytes / 1GB)); Note = $note; Good = $good }
    $r | Add-Member ScriptMethod ToString { "$($this.Title): $($this.Note)" } -Force
    return $r
}

# ---------------------------------------------------------------- the window
$form = New-Object Windows.Forms.Form
$form.Text = "NZEUS Deck installer"
$form.ClientSize = New-Object Drawing.Size(820, 600)
$form.FormBorderStyle = "FixedSingle"; $form.MaximizeBox = $false; $form.StartPosition = "CenterScreen"
$form.BackColor = $C.Bg; $form.ForeColor = $C.White; $form.Font = Font 10.5
$symbolFile = Join-Path $here "gui\nzeus-lab-symbol.png"
try { $form.Icon = [Drawing.Icon]::FromHandle((New-Object Drawing.Bitmap($symbolFile)).GetHicon()) } catch { }

# the header on every page: the approved bolt + wordmark, then a thin line
$header = New-Object Windows.Forms.Panel
$header.Location = New-Object Drawing.Point(0, 0); $header.Size = New-Object Drawing.Size(820, 92); $header.BackColor = $C.Bg
$sym = New-Object Windows.Forms.PictureBox
$sym.Image = [Drawing.Image]::FromFile($symbolFile); $sym.SizeMode = "Zoom"
$sym.Location = New-Object Drawing.Point(36, 18); $sym.Size = New-Object Drawing.Size(38, 57)
$word = New-Object Windows.Forms.PictureBox
$word.Image = [Drawing.Image]::FromFile((Join-Path $here "gui\nzeus-lab-wordmark.png")); $word.SizeMode = "Zoom"
$word.Location = New-Object Drawing.Point(88, 34); $word.Size = New-Object Drawing.Size(240, 25)
$product = New-Label "NZEUS DECK`n$version" 384 28 400 44 (Font 8.5) $C.Muted
$product.TextAlign = "MiddleRight"
$rule = New-Object Windows.Forms.Panel
$rule.Location = New-Object Drawing.Point(36, 91); $rule.Size = New-Object Drawing.Size(748, 1); $rule.BackColor = $C.Line
$header.Controls.AddRange(@($sym, $word, $product, $rule))
$form.Controls.Add($header)

# one panel per page; Show-Page shows one
$pages = @{}
function New-Page([string]$name, [string]$step, [string]$title) {
    $p = New-Object Windows.Forms.Panel
    $p.Location = New-Object Drawing.Point(0, 92); $p.Size = New-Object Drawing.Size(820, 508); $p.BackColor = $C.Bg; $p.Visible = $false
    if ($step) { $p.Controls.Add((New-Label $step 36 26 748 22 (Font 9.5 -Bold) $C.Cyan)) }
    $p.Controls.Add((New-Label $title 36 50 748 40 (Font 19 -Bold) $C.White))
    $form.Controls.Add($p); $pages[$name] = $p
    return $p
}
$script:current = ""
function Show-Page([string]$name) {
    foreach ($k in $pages.Keys) { $pages[$k].Visible = ($k -eq $name) }
    $script:current = $name
}

# ---- page: welcome
$pWelcome = New-Page "welcome" "" "Install NZEUS Deck"
$pWelcome.Controls.Add((New-Label "For the R36S with a Rockchip RK3326 (board R36S-V12)." 36 98 748 24 (Font 11) $C.Muted))
$pWelcome.Controls.Add((New-Label "You need" 36 150 748 24 (Font 11 -Bold) $C.White))
$needs = if ($standaloneRelease) { "A spare microSD card of 16 GB or more. It will be erased.`n`nStart uses the boot files included in this ZIP." }
else { "1   The console's ORIGINAL SD card, or a card that starts the console with ArkOS4Clone.`n" +
    "    It is only read, never changed.`n`n" +
    "2   A spare microSD card of 16 GB or more. It will be erased." }
$pWelcome.Controls.Add((New-Label $needs 36 182 748 110 (Font 11) $C.White))
$welcomeNote = New-Label "" 36 318 748 48 (Font 10) $C.Cyan
$pWelcome.Controls.Add($welcomeNote)
$bSourceOption = New-Button "Use a working card instead" 36 440 320
$bSourceOption.Visible = $standaloneRelease
$bStart = New-Button "Start" 624 440 160 -Main
$pWelcome.Controls.AddRange(@($bSourceOption, $bStart))

# ---- page: the console's card
$pSource = New-Page "source" "" "The console's card"
$pSource.Controls.Add((New-Label "Put the console's original card (or your ArkOS4Clone card) in the card reader, then press Refresh." 36 98 748 44 (Font 11) $C.Muted))
$listSource = New-CardList 36 150 748 210
$pSource.Controls.Add($listSource)
$sourceNote = New-Label "" 36 366 748 40 (Font 10) $C.White
$pSource.Controls.Add($sourceNote)
$okTest = New-Object Windows.Forms.CheckBox
$okTest.Text = "I understand: borrowing a loader is a TEST"; $okTest.Font = Font 10; $okTest.ForeColor = $C.Cyan
$okTest.Location = New-Object Drawing.Point(36, 406); $okTest.Size = New-Object Drawing.Size(540, 26); $okTest.Visible = $false
$okTest.UseCompatibleTextRendering = $true   # (Windows' own tick box: a flat one looked ticked when it wasn't)
$pSource.Controls.Add($okTest)
$bRefresh1 = New-Button "Refresh" 36 440 140
$bUse = New-Button "Use this card" 584 440 200 -Main
$pSource.Controls.AddRange(@($bRefresh1, $bUse))

# ---- page: the new card
$pTarget = New-Page "target" "" "The new card"
$targetTop = New-Label "Put the spare card (16 GB or more) in the card reader, then press Refresh." 36 98 748 44 (Font 11) $C.Muted
$pTarget.Controls.Add($targetTop)
$listTarget = New-CardList 36 150 748 210
$pTarget.Controls.Add($listTarget)
$targetNote = New-Label "" 36 368 748 26 (Font 10) $C.White
$pTarget.Controls.Add($targetNote)
$pTarget.Controls.Add((New-Label "Type ERASE to confirm:" 196 449 210 24 (Font 10) $C.Muted))
$eraseBox = New-Object Windows.Forms.TextBox
$eraseBox.Location = New-Object Drawing.Point(404, 444); $eraseBox.Size = New-Object Drawing.Size(110, 30)
$eraseBox.Font = $boxFont; $eraseBox.BackColor = $C.Panel; $eraseBox.ForeColor = $C.White; $eraseBox.BorderStyle = "FixedSingle"; $eraseBox.MaxLength = 5
$pTarget.Controls.Add($eraseBox)
$bRefresh2 = New-Button "Refresh" 36 440 140
$bWrite = New-Button "Write NZEUS" 584 440 200 -Main
$pTarget.Controls.AddRange(@($bRefresh2, $bWrite))

# ---- page: working (a bar we draw: a cyan strip in a dark track)
$pWork = New-Page "work" "" "Writing NZEUS"
$workTitle = $pWork.Controls[$pWork.Controls.Count - 1]
$workWhat = New-Label "" 36 120 748 26 (Font 11) $C.White
$track = New-Object Windows.Forms.Panel
$track.Location = New-Object Drawing.Point(36, 160); $track.Size = New-Object Drawing.Size(748, 14); $track.BackColor = $C.Line
$bar = New-Object Windows.Forms.Panel
$bar.Location = New-Object Drawing.Point(0, 0); $bar.Size = New-Object Drawing.Size(0, 14); $bar.BackColor = $C.Cyan
$track.Controls.Add($bar)
$workNote = New-Label "Don't take the card out. This takes a few minutes: every part is read back and checked." 36 192 748 50 (Font 10) $C.Muted
$workLog = New-Label "" 36 244 748 72 (Font 9) $C.Muted
$pWork.Controls.AddRange(@($workWhat, $track, $workNote, $workLog))

# ---- page: done / something went wrong (the same page, other words)
$pEnd = New-Page "end" "" ""
$endTitle = $pEnd.Controls[$pEnd.Controls.Count - 1]
$endText = New-Label "" 36 110 748 260 (Font 11) $C.White
$pEnd.Controls.Add($endText)
$bBack = New-Button "Back" 36 440 140
$bClose = New-Button "Close" 624 440 160 -Main
$pEnd.Controls.AddRange(@($bBack, $bClose))

# ---------------------------------------------------------------- filling the lists
function Update-SourceList {
    $listSource.Items.Clear(); $okTest.Checked = $false; $okTest.Visible = $false; $bUse.Enabled = $false
    $sourceNote.Text = "Looking at the cards..."; $form.Refresh()
    $disks = @(Get-RkCardDisks)
    foreach ($d in $disks) {
        if ($d.Kind -eq "original") { [void]$listSource.Items.Add((New-Row $d "the console's ORIGINAL card: use this one" $true)) }
        elseif ($d.Kind -eq "nzeus") { [void]$listSource.Items.Add((New-Row $d "has NZEUS on it: to update it, use install.bat" $false)) }
        else {
            $role = Get-RkCardRole $d.Path
            [void]$listSource.Items.Add((New-Row $d $role.Text ($role.Role -eq "loader")))
        }
    }
    if ($listSource.Items.Count -eq 0) { $sourceNote.Text = "No card found. Put the card in (or take it out and put it back) and press Refresh." }
    else { $sourceNote.Text = "Choose the card."; $listSource.SelectedIndex = 0 }
}
function Update-TargetList {
    $listTarget.Items.Clear(); $eraseBox.Text = ""; $bWrite.Enabled = $false
    $targetNote.Text = "Looking at the cards..."; $form.Refresh()
    foreach ($d in @(Get-RkCardDisks | Where-Object { Test-RkCardSize $_.SizeBytes })) {
        $note = switch ($d.Kind) {
            "original" { "WARNING: the console's ORIGINAL card. Don't choose it." }
            "nzeus" { "has NZEUS on it: everything on it is erased (install.bat keeps your files)" }
            default {
                if ((Get-RkCardRole $d.Path).Role -eq "loader") { "WARNING: starts the console (ArkOS?). Don't choose your working card." }
                else { "will be ERASED: everything on it is deleted" }
            }
        }
        [void]$listTarget.Items.Add((New-Row $d $note $false))
    }
    if ($listTarget.Items.Count -eq 0) { $targetNote.Text = "No card of 16 GB or more found. Put it in (or take it out and put it back) and press Refresh." }
    else { $targetNote.Text = "Choose the card to erase."; $listTarget.SelectedIndex = 0 }
}

# ---------------------------------------------------------------- the slow parts
# They run in a second PowerShell; the window reads $sync every 150 ms (what, how far, done).
$sync = [hashtable]::Synchronized(@{ What = ""; Fraction = 0.0; Done = $true; Error = ""; Result = ""; Log = ""; LogTried = $false })
$script:worker = $null; $script:afterWork = $null; $script:busy = $false
$jobScript = {
    param($sync, $module, $job)
    $ErrorActionPreference = "Stop"
    try {
        Import-Module $module -Force
        Set-RkProgress ({ param($what, $fraction) $sync.What = $what; $sync.Fraction = $fraction }.GetNewClosure())
        if ($job.Kind -eq "save-original") { $sync.What = "Reading the console's card (about 500 MB)"; $sync.Result = Save-RkConsoleFiles $job.Path $job.Console }
        elseif ($job.Kind -eq "save-loader") { $sync.What = "Reading the card's start-up loader"; $sync.Result = Save-RkLoaderOnly $job.Path $job.Console }
        else {
            $diskNumber = if ($job.Fake) { -1 } else { $job.Number }
            $standalone = $job.Mode -eq "standalone"
            if (-not $job.Fake) {
                $sync.Log = Start-RkInstallLog -DiskNumber $diskNumber -Mode $job.Mode -Version $job.Version
                $sync.LogTried = $true
            }
            Write-RkNewCard -Path $job.Path -SizeBytes $job.Size -ConsoleDir $job.Console -Release $job.Release -DiskNumber $diskNumber -Standalone:$standalone
            if ($standalone) {
                $sync.Result = (Get-Content (Join-Path $job.Release "card/boot/nzeus/VERSION") -Raw).Trim()
                Write-RkInstallLog "Done. New card written and verified."
                return
            }
            Send-RkProgress "Waiting for Windows to mount the boot partition" 1
            $mountError = ""
            $root = if ($job.Fake) { $job.BootRoot } else { Get-RkBootRoot $job.Number -MountError ([ref]$mountError) }
            if (-not $root) {
                $details = if ($mountError) { " ($mountError)" } else { "" }
                $retry = if ($job.Mode -eq "loader-only") { "Keep ArkOS aside. Reinsert only the spare and run install-new-card.bat. Type ERASE only for that spare." }
                         else { "Take the card out, put it back and run install.bat." }
                throw "the card was written, but Windows did not show its boot partition$details. $retry"
            }
            Send-RkProgress "Copying the NZEUS start-up files" 1
            try { $sync.Result = Install-RkBootFiles -Root $root -Release $job.Release -BootIni:($job.Mode -eq "loader-only") }
            catch { throw "Copying the NZEUS start-up files: $($_.Exception.Message)" }
            Write-RkInstallLog "Done. New card written and verified."
        }
    } catch {
        $sync.Error = $_.Exception.Message
        if ($sync.Log) { Write-RkInstallLog "Failed: $($sync.Error)" }
    }
    finally { $sync.Done = $true }
}
function Start-Work($job, [scriptblock]$after) {
    $sync.What = ""; $sync.Fraction = 0.0; $sync.Error = ""; $sync.Result = ""; $sync.Done = $false
    $sync.Log = ""; $sync.LogTried = $false; $workLog.Text = ""
    $script:afterWork = $after; $script:busy = $true
    $ps = [PowerShell]::Create()
    [void]$ps.AddScript($jobScript).AddArgument($sync).AddArgument($module).AddArgument($job)
    $script:worker = @{ PS = $ps; Handle = $ps.BeginInvoke() }
    $timer.Start()
}
$timer = New-Object Windows.Forms.Timer
$timer.Interval = 150
$timer.Add_Tick({
    $f = [math]::Max([double]0, [math]::Min([double]1, [double]$sync.Fraction))
    $workWhat.Text = if (-not $sync.What) { "Starting..." } elseif ($f -gt 0 -and $f -lt 1) { "{0}...  {1:P0}" -f $sync.What, $f } else { "$($sync.What)..." }
    $bar.Width = [int]($f * $track.Width)
    if ($sync.LogTried) {
        $workLog.Text = if ($sync.Log) { "Installer log saved on this PC`n$($sync.Log)" } else { "Could not save a local installer log." }
    }
    if ($sync.Done) {
        $timer.Stop(); $script:busy = $false
        try { $script:worker.PS.EndInvoke($script:worker.Handle) | Out-Null; $script:worker.PS.Dispose() } catch { }
        & $script:afterWork
    }
})
function Show-End([string]$title, [string]$text, [string]$backTo) {
    $endTitle.Text = $title; $endText.Text = $text
    $bBack.Visible = [bool]$backTo; $script:backTo = $backTo
    Show-Page "end"
}
function Show-Error([string]$message, [string]$backTo) {
    if ($message) { $message = $message.Substring(0, 1).ToUpper() + $message.Substring(1) }   # (a sentence starts with a capital)
    $note = if ($backTo -eq "target") { "The target card may be partially written. Keep your original card aside." }
            else { "This step only reads the source card." }
    $logNote = if ($sync.Log) { "`n`nInstaller log saved at $($sync.Log)" } else { "" }
    Show-End "Something went wrong" ("$message`n`n$note If you ask for help, send a photo of this window.$logNote") $backTo
}

# ---------------------------------------------------------------- what the buttons do
$chooseConsoleSource = {
    $script:useStandalone = $false
    if (Test-RkConsoleFiles $console) { Show-Page "source"; Update-SourceList }
    else { Show-Page "target"; Update-TargetList }
}
$bSourceOption.Add_Click($chooseConsoleSource)
$bStart.Add_Click({
    if ($standaloneRelease) {
        $script:useStandalone = $true
        Show-Page "target"; Update-TargetList
    } else { & $chooseConsoleSource }
})
$bRefresh1.Add_Click({ Update-SourceList })
$listSource.Add_SelectedIndexChanged({
    $row = $listSource.SelectedItem
    $okTest.Visible = $false; $okTest.Checked = $false
    if (-not $row) { $bUse.Enabled = $false; return }
    if ($row.Disk.Kind -eq "original") {
        $sourceNote.Text = "Only read: its start-up loader and boot pictures are copied (about 500 MB)."; $bUse.Enabled = $true
    } elseif ($row.Good) {
        $sourceNote.Text = "Not the original card: NZEUS borrows its start-up loader (only read). TEST: not tried on a console yet. If NZEUS doesn't start, put this card back."
        $okTest.Visible = $true; $bUse.Enabled = $false
    } else { $sourceNote.Text = "This card can't be used for step 1."; $bUse.Enabled = $false }
})
$okTest.Add_CheckedChanged({ $bUse.Enabled = $okTest.Checked })
$bUse.Add_Click({
    $row = $listSource.SelectedItem; if (-not $row) { return }
    $kind = if ($row.Disk.Kind -eq "original") { "save-original" } else { "save-loader" }
    Show-Page "work"; $workTitle.Text = "Reading the card"; $workNote.Text = "Only reading: the card is not changed."
    Start-Work @{ Kind = $kind; Path = $row.Disk.Path; Console = $console } {
        if ($sync.Error) { Show-Error $sync.Error "source"; return }
        Show-Page "target"; Update-TargetList
        $targetTop.Text = "Done: the start-up files are saved. Take that card OUT now and keep it safe. Then put the spare card in and press Refresh."
    }
})
$bRefresh2.Add_Click({ Update-TargetList })
$check = { $bWrite.Enabled = [bool]$listTarget.SelectedItem -and ($eraseBox.Text -ceq "ERASE") }
$eraseBox.Add_TextChanged($check); $listTarget.Add_SelectedIndexChanged($check)
$bWrite.Add_Click({
    $row = $listTarget.SelectedItem; if (-not $row -or $eraseBox.Text -cne "ERASE") { return }
    $mode = if ($script:useStandalone) { "standalone" } else { Get-RkConsoleMode $console }
    Show-Page "work"; $workTitle.Text = "Writing NZEUS"; $workNote.Text = "Don't take the card out. This takes a few minutes: every part is read back and checked."
    Start-Work @{ Kind = "write"; Path = $row.Disk.Path; Number = $row.Disk.Number; Size = $row.Disk.SizeBytes; Fake = $fake
                  BootRoot = $row.Disk.BootRoot; Console = $console; Release = $release; Mode = $mode; Version = $version } {
        if ($sync.Error) { Show-Error $sync.Error "target"; return }
        $text = "NZEUS Deck $($sync.Result) is on the new card.`n`nPut it in the console's OS slot (TF1) and switch it on. The first start takes about a minute longer: the card's free space is set up then."
        if (-not $script:useStandalone -and (Get-RkConsoleMode $console) -eq "loader-only") { $text += "`n`nTEST: made with a borrowed start-up loader. If the screen stays black or shows an error, take a photo and put your other card back: it was not changed." }
        Show-End "Done" $text ""
    }
})
$bBack.Add_Click({ Show-Page $script:backTo; if ($script:backTo -eq "source") { Update-SourceList } else { Update-TargetList } })
$bClose.Add_Click({ $form.Close() })
# never close half way through writing
$form.Add_FormClosing({
    param($s, $e)
    if ($script:busy) {
        $e.Cancel = $true
        [void][Windows.Forms.MessageBox]::Show("NZEUS is still being written. Wait until it says Done.", "NZEUS Deck installer")
    }
})

# ---------------------------------------------------------------- start
if (-not (Test-RkConsoleFiles $console)) {
    $welcomeNote.Text = if ($standaloneRelease) { "A working card's start-up files are saved for the optional install." }
                       else { "The console's start-up files were saved before (installer\your-console): Start goes straight to the new card." }
}
Show-Page "welcome"
if (-not $NoShow) { [void]$form.ShowDialog() }
