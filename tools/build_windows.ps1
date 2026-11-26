param(
    [string]$VcpkgRoot = $env:VCPKG_INSTALLATION_ROOT,
    [switch]$WithResources = $false
)

$ErrorActionPreference = "Stop"
$RootDir = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
Set-Location $RootDir

Write-Host "[win] Generating Windows icons (.ico)..."
python tools\generate_icons.py

if (-not $VcpkgRoot -or -not (Test-Path "$VcpkgRoot\scripts\buildsystems\vcpkg.cmake")) {
    throw "VCPKG_INSTALLATION_ROOT not set or vcpkg.cmake not found. Set -VcpkgRoot to your vcpkg directory."
}

$BuildDir = Join-Path $RootDir "build-win"
$DistDir  = Join-Path $RootDir "build\dist\C Launcher"
$ZipOut   = Join-Path $RootDir "build\dist\C_Launcher-Windows-x64.zip"

cmake -S $RootDir -B $BuildDir `
    -A x64 `
    -DCMAKE_TOOLCHAIN_FILE="$VcpkgRoot\scripts\buildsystems\vcpkg.cmake" `
    -DCMAKE_BUILD_TYPE=Release

cmake --build $BuildDir --config Release --parallel --target MinecraftXtra CLauncher

if (Test-Path $DistDir) { Remove-Item -Recurse -Force $DistDir }
if (Test-Path $ZipOut)  { Remove-Item -Force $ZipOut }
New-Item -ItemType Directory -Force -Path $DistDir | Out-Null

$BinDir = Join-Path $BuildDir "Release"
if (-not (Test-Path (Join-Path $BinDir "C Launcher.exe"))) {
    $BinDir = $BuildDir
}

Copy-Item (Join-Path $BinDir "C Launcher.exe") $DistDir -Force
Copy-Item (Join-Path $BinDir "MinecraftXtra.exe") $DistDir -Force
Copy-Item (Join-Path $BinDir "*.dll") $DistDir -ErrorAction SilentlyContinue

# Copy vcpkg runtime DLLs if dynamic linkage was used
$VcpkgBin = Join-Path $VcpkgRoot "installed\x64-windows\bin"
if (Test-Path $VcpkgBin) {
    Copy-Item (Join-Path $VcpkgBin "*.dll") $DistDir -ErrorAction SilentlyContinue
}

if ($WithResources -and (Test-Path "resources\assets\minecraft")) {
    Write-Host "[win] Bundling local resources into portable folder..."
    Copy-Item -Recurse -Force "resources" (Join-Path $DistDir "resources")
}

Compress-Archive -Path "$DistDir\*" -DestinationPath $ZipOut -Force
Write-Host "[win] Created portable Windows distribution: $ZipOut"

# Build Windows Setup .exe installer automatically if Inno Setup (ISCC.exe) is installed
$Iscc = Get-Command "iscc.exe" -ErrorAction SilentlyContinue
if (-not $Iscc -and (Test-Path "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe")) {
    $Iscc = "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe"
}
if ($Iscc) {
    Write-Host "[win] Running Inno Setup to build C_Launcher-Setup.exe..."
    & $Iscc /DAppSourceDir="$DistDir" /DOutDir="$RootDir\build\dist" "tools\windows\installer.iss"
}
