[CmdletBinding()]
param([string] $OutputDirectory)

$ErrorActionPreference = 'Stop'
if (-not $OutputDirectory) { $OutputDirectory = Join-Path $PSScriptRoot 'build' }
$build = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
$binary = Join-Path $build 'RdpDot.exe'
$folder = Join-Path $env:LOCALAPPDATA 'Programs\RdpDot'
$exe = Join-Path $folder 'RdpDot.exe'
$backup = Join-Path $folder 'RdpDot.previous'
$restore = Join-Path $folder 'Restore connection bar.lnk'
$session = [Diagnostics.Process]::GetCurrentProcess().SessionId
if ($build.TrimEnd('\') -eq $folder) { throw 'Choose a separate build directory.' }
& (Join-Path $PSScriptRoot 'build.ps1') -Check -OutputDirectory $build | Out-Host

$running = @(Get-Process -Name RdpDot -ErrorAction SilentlyContinue |
    Where-Object { $_.SessionId -eq $session })
if ($running.Count -gt 1 -or ($running.Count -eq 1 -and $running[0].Path -ne $exe)) {
    throw 'A different copy of RDP Dot is already running.'
}
$hadPrevious = Test-Path -LiteralPath $exe -PathType Leaf
foreach ($path in $exe, $backup) {
    if ((Test-Path -LiteralPath $path) -and
        [Diagnostics.FileVersionInfo]::GetVersionInfo($path).ProductName -ne 'RDP Dot') {
        throw "Refusing to overwrite an unrelated file at $path."
    }
}

New-Item -ItemType Directory -Force -Path $folder | Out-Null
$shell = New-Object -ComObject WScript.Shell
$link = $shell.CreateShortcut($restore)
if ((Test-Path -LiteralPath $restore) -and
    ($link.TargetPath -ne $exe -or $link.Arguments.Trim() -ne '--stop')) {
    throw 'An unrelated shortcut occupies the restore path.'
}
$staged = Join-Path $folder ("RdpDot.{0}.new" -f [guid]::NewGuid())
$replaced = $false
$app = $null
try {
    Copy-Item -LiteralPath $binary -Destination $staged
    if ((Get-FileHash -LiteralPath $binary).Hash -ne (Get-FileHash -LiteralPath $staged).Hash) {
        throw 'Staged file mismatch.'
    }
    if ($running.Count) {
        $stop = Start-Process -FilePath $exe -ArgumentList '--stop' -WindowStyle Hidden -PassThru
        if (-not $stop.WaitForExit(6000) -or $stop.ExitCode -ne 0 -or
            -not $running[0].WaitForExit(3000)) { throw 'Could not shut down RDP Dot safely.' }
    }
    if ($hadPrevious) {
        [IO.File]::Replace($staged, $exe, $backup)
    } else {
        [IO.File]::Move($staged, $exe)
    }
    $replaced = $true
    $app = Start-Process -FilePath $exe -WorkingDirectory $folder -PassThru -WindowStyle Hidden
    if (-not $app.WaitForInputIdle(5000) -or $app.WaitForExit(350)) {
        throw 'The RDP Dot window did not become ready.'
    }
    if (-not (Test-Path -LiteralPath $restore)) {
        $link.TargetPath = $exe
        $link.Arguments = '--stop'
        $link.WorkingDirectory = $folder
        $link.Description = 'Exit RDP Dot and restore the Windows Remote Desktop connection bar'
        $link.Save()
    }
} catch {
    if ($replaced -and $app -and -not $app.HasExited) {
        $stop = Start-Process -FilePath $exe -ArgumentList '--stop' -WindowStyle Hidden -PassThru
        if (-not $stop.WaitForExit(6000) -or -not $app.WaitForExit(3000)) {
            throw "The new copy is still running. Automatic rollback stopped. Check $folder."
        }
    }
    if ($replaced) {
        if ($hadPrevious) {
            [IO.File]::Replace($backup, $exe, $staged)
        } else {
            [IO.File]::Move($exe, $staged)
        }
    }
    if ($running.Count -and $running[0].HasExited -and (Test-Path -LiteralPath $exe) -and
        (-not $app -or $app.HasExited)) {
        Start-Process -FilePath $exe -WorkingDirectory $folder -WindowStyle Hidden
    }
    throw
} finally {
    if (Test-Path -LiteralPath $staged) { Remove-Item -LiteralPath $staged }
}

Write-Output "Started $exe (PID $($app.Id))"
