# Build script for Dayline (C++17) using MSYS2/MinGW g++
$ErrorActionPreference = "Stop"

$gpp = (Get-Command g++ -ErrorAction SilentlyContinue).Source
if (-not $gpp -and (Test-Path "C:\msys64\ucrt64\bin\g++.exe")) {
    $gpp = "C:\msys64\ucrt64\bin\g++.exe"
}
if (-not $gpp) {
    Write-Error "g++ compiler not found. Please install MSYS2/MinGW or add g++ to PATH."
    exit 1
}

New-Item -ItemType Directory -Force -Path "build" | Out-Null

$sources = @(
    "src/main.cpp",
    "src/models.cpp",
    "src/categorizer.cpp",
    "src/storage.cpp",
    "src/analytics.cpp",
    "src/simulator.cpp",
    "src/ui.cpp",
    "src/server.cpp"
)

Write-Host "Compiling Dayline with $gpp ..." -ForegroundColor Cyan
& $gpp -std=c++17 -O2 -Wall -Wextra -Isrc @sources -lws2_32 -o build/dayline.exe

if ($LASTEXITCODE -eq 0) {
    Write-Host "Build succeeded: build/dayline.exe" -ForegroundColor Green
} else {
    Write-Error "Build failed with exit code $LASTEXITCODE"
    exit $LASTEXITCODE
}
