param(
    [switch]$Install,
    [switch]$Restore,
    [string]$GameDir = "X:\Steam\SteamApps\common\Line Up and Wait"
)

$ErrorActionPreference = "Stop"
$DllName = "libluawvoice.windows.template_release.x86_64.dll"
$Src = Join-Path $PSScriptRoot "src\luaw_mistral_voice.cpp"
$OutDir = Join-Path $PSScriptRoot "build"
$OutDll = Join-Path $OutDir $DllName
$TargetDll = Join-Path $GameDir $DllName
$BackupDll = "$TargetDll.bak"

if ($Restore) {
    if (-not (Test-Path $BackupDll)) {
        throw "Backup not found: $BackupDll"
    }
    Copy-Item $BackupDll $TargetDll -Force
    Write-Host "Restored original DLL from $BackupDll"
    exit 0
}

New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
Write-Host "Compiling $DllName..."
g++ -std=c++17 -O2 -shared -static -static-libgcc -static-libstdc++ -Wall -Wextra $Src -o $OutDll -lwinhttp -ladvapi32
if ($LASTEXITCODE -ne 0) {
    throw "Compilation failed with exit code $LASTEXITCODE"
}
Write-Host "Built: $OutDll"

if ($Install) {
    if (-not (Test-Path $GameDir)) {
        throw "Game directory not found: $GameDir"
    }
    if ((Test-Path $TargetDll) -and -not (Test-Path $BackupDll)) {
        Copy-Item $TargetDll $BackupDll
        Write-Host "Created backup: $BackupDll"
    }
    Copy-Item $OutDll $TargetDll -Force
    Write-Host "Installed to: $TargetDll"

    $TargetCfg = Join-Path $GameDir "mistral_voice.json"
    if (-not (Test-Path $TargetCfg)) {
        Copy-Item (Join-Path $PSScriptRoot "mistral_voice.example.json") $TargetCfg
        Write-Host "Created default config: $TargetCfg"
    }
}
