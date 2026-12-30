# Build against the official Qmmp Windows distribution, not an unrelated ABI.
param(
    [string]$Work = (Join-Path ([IO.Path]::GetTempPath()) 'qmmp-pc88-pc98-win64'),
    [string]$Output = (Join-Path $PSScriptRoot '../dist/windows')
)
$ErrorActionPreference = 'Stop'
Set-Location (Join-Path $PSScriptRoot '..')
$Root = (Get-Location).Path
if (-not [IO.Path]::IsPathRooted($Work)) { $Work = Join-Path $Root $Work }
if (-not [IO.Path]::IsPathRooted($Output)) { $Output = Join-Path $Root $Output }

function Run($Program, [string[]]$Arguments) {
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Program failed: $LASTEXITCODE" }
}
function Fetch($Url, $Path, $Hash, $Algorithm = 'SHA256') {
    if (-not (Test-Path $Path) -or (Get-FileHash $Path -Algorithm $Algorithm).Hash -ne $Hash) {
        Write-Host "Downloading $Url"
        Run 'curl.exe' @('--fail', '--location', '--retry', '3', '--output', $Path, $Url)
    }
    if ((Get-FileHash $Path -Algorithm $Algorithm).Hash -ne $Hash) { throw "Checksum mismatch: $Path" }
}
$SevenZip = Join-Path $env:ProgramFiles '7-Zip/7z.exe'
if (-not (Test-Path $SevenZip)) { throw '7-Zip is required' }
New-Item -ItemType Directory -Force $Work | Out-Null
$QmmpVersion = '2.4.3'
$QtVersion = '6.11.3'
$QmmpInstaller = Join-Path $Work 'qmmp-win64.exe'
$QmmpSource = Join-Path $Work 'qmmp-source.tar.bz2'
$QtArchive = Join-Path $Work 'qtbase.7z'
$MingwArchive = Join-Path $Work 'mingw1310.7z'
$ZlibArchive = Join-Path $Work 'zlib-1.3.1.tar.gz'
$QtRepository = 'https://download.qt.io/online/qtsdkrepository/windows_x86/desktop'
$QtBase = "$QtRepository/qt6_6113/qt6_6113_mingw/qt.qt6.6113.win64_mingw"
Fetch 'https://qmmp.ylsoftware.com/files/windows-64/2.4/qmmp-2.4.3-win64.exe' $QmmpInstaller '581d62afdde8abcdf72e74b5c92b81339ff49937dd81d53ccf3d0ab0e8deb790'
Fetch 'https://qmmp.ylsoftware.com/files/qmmp/2.4/qmmp-2.4.3.tar.bz2' $QmmpSource '4a50fe5df4704484e2855a39fe33f602e175e707d359bd92ca8a54008f2ecc25'
Fetch "$QtBase/6.11.3-0-202610220312qtbase-Windows-Windows_11_24H2-Mingw-Windows-Windows_11_24H2-X86_64.7z" $QtArchive 'd4f0a31c3ff1135d8000c7b137be6da63ddf0c2b' 'SHA1'
Fetch "$QtRepository/tools_mingw1310/qt.tools.win64_mingw1310/13.1.0-202407240918mingw1310.7z" $MingwArchive '23c4bdecc1a2d2588f1b32b3e6cbf64d2a7ee852' 'SHA1'

Fetch 'https://zlib.net/fossils/zlib-1.3.1.tar.gz' $ZlibArchive '9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23'

$Player = Join-Path $Work 'player'
$Sdk = Join-Path $Work 'sdk'
$Source = Join-Path $Work 'source'
foreach ($Directory in @($Player, $Sdk, $Source)) {
    if (Test-Path $Directory) { Remove-Item -Recurse -Force $Directory }
    New-Item -ItemType Directory -Force $Directory | Out-Null
}
Run $SevenZip @('x', '-y', $QmmpInstaller, "-o$Player")
Run $SevenZip @('x', '-y', $QtArchive, "-o$Sdk")
Run $SevenZip @('x', '-y', $MingwArchive, "-o$Sdk")
Run 'tar.exe' @('-xjf', $QmmpSource, '-C', $Source)
Run 'tar.exe' @('-xzf', $ZlibArchive, '-C', $Source)

# Locate files instead of assuming the Qt archive's extraction layout.
$QtConfig = @(Get-ChildItem $Sdk -Recurse -File -Filter 'Qt6Config.cmake')
$Compiler = @(Get-ChildItem $Sdk -Recurse -File -Filter 'g++.exe' | Where-Object { $_.Directory.Name -eq 'bin' })
if ($QtConfig.Count -ne 1 -or $Compiler.Count -ne 1) { throw 'Unexpected Qt/MinGW archive layout' }
$QtPrefix = $QtConfig[0].Directory.Parent.Parent.Parent.FullName
$CompilerBin = $Compiler[0].Directory.FullName
$PlayerBin = Join-Path $Player 'bin'
$QtBin = Join-Path $QtPrefix 'bin'
$OriginalPath = $env:PATH
$GitRoot = Split-Path (Split-Path (Get-Command git.exe).Source)
$GitUnix = Join-Path $GitRoot 'usr/bin'
if (-not (Test-Path (Join-Path $GitUnix 'sh.exe'))) { throw 'Git for Windows Unix tools are required for Unicorn' }
$env:PATH = "$PlayerBin;$QtBin;$CompilerBin;$GitUnix;$OriginalPath"
$env:QT_QPA_PLATFORM = 'offscreen'
$CompilerVersion = & $Compiler[0].FullName '-dumpfullversion'
if ($LASTEXITCODE -ne 0 -or $CompilerVersion -ne '13.1.0') { throw 'Unexpected MinGW version' }
$QmmpHeaders = Join-Path $Source "qmmp-$QmmpVersion/src"
$QmmpLibrary = Join-Path $PlayerBin 'libqmmp.dll'
$CCompiler = Join-Path $CompilerBin 'gcc.exe'
$ZlibSource = Join-Path $Source 'zlib-1.3.1'
$ZlibBuild = Join-Path $Work 'zlib-build'
$ZlibInclude = Join-Path $Work 'zlib-include'
foreach ($Directory in @($ZlibBuild, $ZlibInclude)) {
    if (Test-Path $Directory) { Remove-Item -Recurse -Force $Directory }
    New-Item -ItemType Directory -Force $Directory | Out-Null
}
Run 'cmake.exe' @('-S', $ZlibSource, '-B', $ZlibBuild, '-G', 'Ninja',
    '-DCMAKE_BUILD_TYPE=Release', "-DCMAKE_C_COMPILER=$CCompiler",
    '-DZLIB_BUILD_EXAMPLES=OFF')
Run 'cmake.exe' @('--build', $ZlibBuild, '--target', 'zlibstatic', '--parallel', '4')
Copy-Item (Join-Path $ZlibSource 'zlib.h'), (Join-Path $ZlibBuild 'zconf.h') $ZlibInclude
$ZlibLibrary = @(Get-ChildItem $ZlibBuild -Recurse -File -Filter 'libzlibstatic.a')
if ($ZlibLibrary.Count -ne 1) { throw 'Static zlib library not found' }
$Build = Join-Path $Work 'build'
if (Test-Path $Build) { Remove-Item -Recurse -Force $Build }

Run 'cmake.exe' @('-S', $Root, '-B', $Build, '-G', 'Ninja',
     '-DCMAKE_BUILD_TYPE=Release', '-DBUILD_TESTING=ON', '-DBUILD_QMMP_PLUGINS=ON', '-DENABLE_MSB=ON',
    "-DCMAKE_C_COMPILER=$CCompiler", "-DZLIB_INCLUDE_DIR=$ZlibInclude",
    "-DZLIB_LIBRARY=$($ZlibLibrary[0].FullName)", '-DZLIB_USE_STATIC_LIBS=ON',
    "-DCMAKE_CXX_COMPILER=$($Compiler[0].FullName)", "-DCMAKE_PREFIX_PATH=$QtPrefix",
    "-DQMMP_INCLUDE_DIR=$QmmpHeaders", "-DQMMP_LIBRARY=$QmmpLibrary")
Run 'cmake.exe' @('--build', $Build, '--parallel', '4')
# The test executables must load the official player's runtime, not the SDK.
$env:PATH = "$PlayerBin;$OriginalPath"
Run 'ctest.exe' @('--test-dir', $Build, '--output-on-failure')
$Objdump = Join-Path $CompilerBin 'objdump.exe'
$Modules = @('pmd.dll', 'fmp.dll', 'vgmopna.dll', 'msb.dll')
$Helpers = @('qmmp-pmd-helper.exe', 'qmmp-fmp-helper.exe', 'qmmp-vgm-helper.exe', 'qmmp-msb-helper.exe')
foreach ($Binary in ($Modules + $Helpers)) {
    $Imports = & $Objdump '-p' (Join-Path $Build $Binary)
    if ($LASTEXITCODE -ne 0) { throw "Cannot inspect $Binary" }
    $Dlls = @($Imports | Select-String 'DLL Name:\s*(\S+)' | ForEach-Object { $_.Matches[0].Groups[1].Value })
    foreach ($Dll in $Dlls) {
        if ($Binary -eq 'qmmp-msb-helper.exe' -and $Dll -match '(?i)unicorn|python') { throw "Unexpected MSB runtime dependency: $Dll" }
        if ($Dll -notmatch '^(api-ms-|ext-ms-)' -and
            -not (Test-Path (Join-Path $PlayerBin $Dll)) -and
            -not (Test-Path (Join-Path $env:SystemRoot "System32/$Dll"))) {
            throw "$Binary imports $Dll, absent from Qmmp's runtime"
        }
    }
}

$Version = [regex]::Match((Get-Content CMakeLists.txt -Raw), 'project\(qmmp_pc88_pc98 VERSION ([0-9.]+)').Groups[1].Value
if (-not $Version) { throw 'Project version not found' }
if ($env:GITHUB_REF_TYPE -eq 'tag' -and $env:GITHUB_REF_NAME -ne "v$Version") {
    throw "Tag must match the CMake project version: v$Version"
}
$Name = "qmmp-pc88-pc98-$Version-win64-qmmp$QmmpVersion"
$Package = Join-Path $Output $Name
if (Test-Path $Package) { Remove-Item -Recurse -Force $Package }
$InputDir = Join-Path $Package 'lib/qmmp-2.4/Input'
$BinDir = Join-Path $Package 'bin'
$Licenses = Join-Path $Package 'licenses'
New-Item -ItemType Directory -Force $InputDir, $BinDir, $Licenses | Out-Null
foreach ($Binary in $Modules) { Copy-Item (Join-Path $Build $Binary) $InputDir }
foreach ($Binary in $Helpers) { Copy-Item (Join-Path $Build $Binary) $BinDir }
Copy-Item README.md, COPYING $Package
$Unicorn = Join-Path $Build '_deps/unicorn-src'
$UnicornLicenses = Join-Path $Licenses 'unicorn'
New-Item -ItemType Directory -Force $UnicornLicenses | Out-Null
Copy-Item (Join-Path $Unicorn 'COPYING*'), (Join-Path $Unicorn 'AUTHORS.TXT'), (Join-Path $Unicorn 'CREDITS.TXT') $UnicornLicenses
Run 'tar.exe' @('-czf', (Join-Path $Licenses 'unicorn-2.1.4-source.tar.gz'), '-C', (Join-Path $Build '_deps'), 'unicorn-src')
Copy-Item vendor/README.md (Join-Path $Licenses 'README.md')
Copy-Item vendor/pmdmini/LICENSE.md (Join-Path $Licenses 'pmdmini-LICENSE.md')
Copy-Item vendor/pmdmini/src/ymfm/LICENSE (Join-Path $Licenses 'ymfm-LICENSE')
Copy-Item vendor/98fmplayer/LICENSE (Join-Path $Licenses '98fmplayer-LICENSE')
Copy-Item (Join-Path $ZlibSource 'README') (Join-Path $Licenses 'zlib-README')
Copy-Item (Join-Path $QmmpHeaders '../COPYING') (Join-Path $Licenses 'qmmp-COPYING')
Copy-Item (Join-Path $QmmpHeaders '../AUTHORS') (Join-Path $Licenses 'qmmp-AUTHORS')
$Manifest = @"
plugin_version=$Version
qmmp_version=$QmmpVersion
qt_version=$QtVersion
os=windows
os_version=10/11
compiler=MinGW GCC 13.1.0
architecture=x86_64
"@
# Use LF in manifests and checksum lists so the Linux release job can check them.
$Manifest = ($Manifest -replace "`r`n", "`n") + "`n"
[IO.File]::WriteAllText((Join-Path $Package 'BUILD-INFO.txt'), $Manifest, [Text.Encoding]::ASCII)
$Archive = Join-Path $Output "$Name.zip"
$Info = Join-Path $Output "$Name.txt"
$Checksum = Join-Path $Output "$Name.sha256"
Compress-Archive -LiteralPath $Package -DestinationPath $Archive -Force
Copy-Item (Join-Path $Package 'BUILD-INFO.txt') $Info -Force
$Lines = foreach ($File in @($Archive, $Info)) {
    "$((Get-FileHash $File -Algorithm SHA256).Hash.ToLowerInvariant())  $([IO.Path]::GetFileName($File))"
}
[IO.File]::WriteAllText($Checksum, ($Lines -join "`n") + "`n", [Text.Encoding]::ASCII)
Write-Host "Packaged $Archive"
