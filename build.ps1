[CmdletBinding()]
param(
    [switch] $Check,
    [switch] $Analyze,
    [switch] $Preview,
    [string] $OutputDirectory
)

$ErrorActionPreference = 'Stop'
# Windows PowerShell can bind parameter defaults before PSScriptRoot is available.
if (-not $OutputDirectory) { $OutputDirectory = Join-Path $PSScriptRoot 'build' }
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path -LiteralPath $vswhere)) { throw 'Install Visual Studio Build Tools with Desktop development with C++.' }
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'Missing MSVC x64 tools.' }
& (Join-Path $vs 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$build = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
New-Item -Path $build -ItemType Directory -Force | Out-Null

function Invoke-RdpDotCompiler {
    param([string] $Name, [string] $Source, [string] $Subsystem = 'CONSOLE', [string[]] $Extra = @())
    $flags = '/nologo','/std:c++17','/MT','/O2','/utf-8','/EHsc','/W4','/WX','/permissive-','/guard:cf','/DUNICODE','/D_UNICODE'
    if ($Analyze) { $flags += '/analyze','/analyze:external-','/external:anglebrackets','/external:W0' }
    $libs = 'user32.lib','gdi32.lib','gdiplus.lib','comctl32.lib','advapi32.lib','shell32.lib','iphlpapi.lib'
    & cl.exe @flags "/Fe:$Name.exe" (Join-Path $PSScriptRoot $Source) @Extra /link "/SUBSYSTEM:$Subsystem" /DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT /GUARD:CF @libs
    if ($LASTEXITCODE -ne 0) { throw "Failed to compile $Name." }
}

Push-Location -LiteralPath $build
try {
    & rc.exe /nologo /fo RdpDot.res (Join-Path $PSScriptRoot 'src\RdpDot.rc')
    if ($LASTEXITCODE -ne 0) { throw 'Resource compilation failed.' }
    Invoke-RdpDotCompiler -Name RdpDot -Source src\RdpDot.cpp -Subsystem WINDOWS -Extra RdpDot.res
    if ($Check) {
        Invoke-RdpDotCompiler -Name RdpDotChecks -Source tests\Checks.cpp
        & .\RdpDotChecks.exe
        if ($LASTEXITCODE -ne 0) { throw 'RDP Dot checks failed.' }
    }
    if ($Preview) {
        Invoke-RdpDotCompiler -Name Preview -Source tools\Preview.cpp
        & .\Preview.exe (Join-Path $PSScriptRoot 'docs\preview.png')
        if ($LASTEXITCODE -ne 0) { throw 'Could not render the preview.' }
    }
    Get-Item -LiteralPath .\RdpDot.exe | Select-Object FullName, Length
} finally {
    Pop-Location
}
