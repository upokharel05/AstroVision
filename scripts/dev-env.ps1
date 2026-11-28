# Enter an x64 MSVC developer environment in the current PowerShell session.
# Usage:  . .\scripts\dev-env.ps1     (dot-source so the environment persists)
if ($env:VSCMD_ARG_TGT_ARCH -eq 'x64' -and (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
    return  # already initialised
}

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) { throw 'vswhere.exe not found: install Visual Studio 2022 Build Tools.' }

$vsPath = & $vswhere -latest -products * `
    -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vsPath) { throw 'No Visual Studio installation with the MSVC x64 toolset was found.' }

$cwd = Get-Location
# VsDevCmd.bat probes for vswhere on PATH; make it resolvable to avoid a spurious warning.
$env:PATH = "$(Split-Path $vswhere);$env:PATH"
Import-Module (Join-Path $vsPath 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
Enter-VsDevShell -VsInstallPath $vsPath -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
Set-Location $cwd

foreach ($tool in 'cmake', 'ninja') {
    if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) {
        throw "$tool not on PATH: run 'uv tool install $tool' (and 'uv tool update-shell')."
    }
}
