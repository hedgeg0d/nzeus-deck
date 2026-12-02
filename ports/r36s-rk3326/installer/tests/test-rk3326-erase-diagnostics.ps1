# Mock every Windows storage call and stop before raw I/O. Runs without a disk or admin.
param([string]$Out = [IO.Path]::GetTempPath())
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot '../NzeusRk3326.psm1') -Force
$script:passed = 0; $script:failed = 0
function Check([string]$Name, [bool]$Pass) {
    if ($Pass) { Write-Output "PASS $Name"; $script:passed++ }
    else { Write-Output "FAIL $Name"; $script:failed++ }
}

$results = & (Get-Module NzeusRk3326) {
    param($Out)
    $state = @{ Style = 'MBR'; WrongSize = $false; CancelClear = $true; Clear = 0; Open = 0; Log = ''; AtClear = ''; Progress = @() }
    function Get-Disk {
        [CmdletBinding()] param([int]$Number)
        if ($Number -ne 999) { throw 'unexpected fixture disk number' }
        [pscustomobject]@{ Number = $Number; BusType = 'USB'; PartitionStyle = $state.Style
            Size = if ($state.WrongSize) { 8GB } else { 16GB } }
    }
    function Clear-Disk {
        [CmdletBinding(SupportsShouldProcess)] param([int]$Number, [switch]$RemoveData, [switch]$RemoveOEM)
        if ($Number -ne 999) { throw 'unexpected fixture disk number' }
        $state.Clear++
        if ($state.Log) { $state.AtClear = [IO.File]::ReadAllText($state.Log) }
        if ($state.CancelClear) { Write-Error 'simulated Windows storage access denied' }
    }
    function Open-Disk { $state.Open++; throw 'simulated raw-open failure' }
    function Test-RkConsoleFiles { '' }
    function Get-RkConsoleMode { 'maker' }
    function Get-ReleaseSums { @{ 'card/system.img' = 'test'; 'card/data.img' = 'test' } }
    function Get-Sha { 'test' }

    Set-RkProgress ({ param($What, $Fraction) $state.Progress += $What }.GetNewClosure())
    foreach ($case in @('ErasureFailed', 'RawOpenFailed', 'DiskChanged')) {
        $state.Style = if ($case -eq 'RawOpenFailed') { 'RAW' } else { 'MBR' }
        $state.WrongSize = $case -eq 'DiskChanged'
        $state.Progress = @(); $state.AtClear = ''; $state.Clear = 0; $state.Open = 0
        # The old module has no log yet. Continue to collect the actual stage trace for red tests.
        $state.Log = if (Get-Command Start-RkInstallLog -ErrorAction SilentlyContinue) {
            Start-RkInstallLog -Directory $Out -DiskNumber 999 -Mode 'maker' -Version 'test'
        } else { '' }
        $reason = ''
        try { Write-RkNewCard -Path '\\.\PhysicalDrive999' -SizeBytes 16GB -DiskNumber 999 -ConsoleDir $Out -Release $Out }
        catch {
            $reason = $_.Exception.Message
            if ($state.Log) { Write-RkInstallLog "Failed: $reason" }
        }
        [pscustomobject]@{ Case = $case; Reason = $reason; Clear = $state.Clear; Open = $state.Open; Progress = $state.Progress
            AtClear = $state.AtClear; Log = if ($state.Log) { [IO.File]::ReadAllText($state.Log) } else { '' } }
    }
} $Out

$erase = $results | Where-Object Case -eq 'ErasureFailed'
$raw = $results | Where-Object Case -eq 'RawOpenFailed'
$changed = $results | Where-Object Case -eq 'DiskChanged'
Check 'clear_failure_preserves_windows_message_and_stops_before_raw_open' ($erase.Clear -eq 1 -and $erase.Open -eq 0 -and
    $erase.Reason -like '*Clearing partitions on disk 999*simulated Windows storage access denied*')
Check 'clear_stage_is_displayed_and_on_disk_before_clear_disk' ($erase.Progress -like '*Clear-Disk*' -and
    $erase.AtClear -like '*Windows Clear-Disk on disk 999*' -and $erase.AtClear -notlike '*Failed:*')
Check 'handled_failure_log_includes_storage_error' ($erase.Log -like '*Failed:*simulated Windows storage access denied*')
Check 'raw_never_calls_clear_disk_and_logs_open_before_trying_it' ($raw.Clear -eq 0 -and $raw.Open -eq 1 -and
    $raw.Log -like '*RAW*Skipping Clear-Disk*Opening the card for writing*Failed:*simulated raw-open failure*')
Check 'disk_size_change_refuses_before_any_destructive_step' ($changed.Clear -eq 0 -and $changed.Open -eq 0 -and
    $changed.Reason -like '*selected SD card changed*')
Check 'disk_size_change_has_durable_validation_stage_only' ($changed.Log -like '*Checking disk 999*Failed:*' -and
    $changed.Log -notlike '*Windows Clear-Disk*' -and $changed.Log -notlike '*Opening the card for writing*')
Write-Output "$script:passed passed, $script:failed failed"
if ($script:failed) { exit 1 }
