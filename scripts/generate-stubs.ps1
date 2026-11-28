# Regenerate the type stub for the compiled engine module after changing engine/bindings.
# Usage: .\scripts\generate-stubs.ps1   (from the repository root)
# Exit codes are checked explicitly: in Windows PowerShell 5.1, ErrorActionPreference=Stop
# would treat uv's progress output on stderr as a terminating error.
function Invoke-Checked([scriptblock]$Command) {
    & $Command
    if ($LASTEXITCODE -ne 0) { throw "Command failed ($LASTEXITCODE): $Command" }
}

$out = Join-Path ([IO.Path]::GetTempPath()) 'astrovision-stubs'
Invoke-Checked { uv sync --all-packages --quiet }
Invoke-Checked { uv run pybind11-stubgen astrovision_engine._core -o $out }
Copy-Item (Join-Path $out 'astrovision_engine\_core.pyi') 'engine\python\astrovision_engine\_core.pyi' -Force
Invoke-Checked { uv run ruff format --quiet engine/python/astrovision_engine/_core.pyi }
Invoke-Checked { uv run ruff check --fix --quiet engine/python/astrovision_engine/_core.pyi }
Write-Host 'Updated engine/python/astrovision_engine/_core.pyi'
