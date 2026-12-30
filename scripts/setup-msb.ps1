# Prepare the per-user Python environment required by the MSB decoder.
$ErrorActionPreference = 'Stop'
$Data = Join-Path $env:LOCALAPPDATA 'qmmp-pc88-pc98/msb'
$Venv = Join-Path $Data 'venv'
$Python = Join-Path $Venv 'Scripts/python.exe'
$Requirements = Join-Path $PSScriptRoot 'msb-requirements.txt'
if (-not (Test-Path $Requirements)) { throw 'msb-requirements.txt not found beside this script' }
if (-not (Test-Path $Python)) {
    if (-not (Get-Command py.exe -ErrorAction SilentlyContinue)) {
        throw 'Install 64-bit Python 3.12 with the Python launcher first.'
    }
    & py.exe -3.12 -m venv $Venv
    if ($LASTEXITCODE -ne 0) { throw 'Python environment creation failed' }
}
& $Python -m pip install --disable-pip-version-check -r $Requirements
if ($LASTEXITCODE -ne 0) { throw 'Unicorn installation failed' }
& $Python -c 'import unicorn; print(unicorn.__version__)'
if ($LASTEXITCODE -ne 0) { throw 'Unicorn verification failed' }
Write-Host 'MSB runtime ready. Restart Qmmp.'
