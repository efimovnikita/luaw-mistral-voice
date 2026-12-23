param(
    [switch]$Install,
    [switch]$Restore,
    [switch]$Test,
    [string]$GameDir = "",
    [string]$Config = "Release",
    [string]$BuildDir = "build-msvc",
    [string]$Version = ""
)

$ErrorActionPreference = "Stop"
$DllName = "libluawvoice.windows.template_release.x86_64.dll"
$ModProductName = "LUAW Mistral Voice"

function ConvertFrom-VdfQuotedPairs {
    param([string]$Content)
    $pairs = @()
    $pattern = '"((?:\\.|[^"\\])*)"\s+"((?:\\.|[^"\\])*)"'
    foreach ($line in ($Content -split "`r?`n")) {
        $m = [regex]::Match($line, "^\s*$pattern")
        if ($m.Success) {
            $k = $m.Groups[1].Value -replace '\\\\', '\' -replace '\\"', '"'
            $v = $m.Groups[2].Value -replace '\\\\', '\' -replace '\\"', '"'
            $pairs += [PSCustomObject]@{ Key = $k; Value = $v }
        }
    }
    return $pairs
}

function Find-SteamInstallDir {
    $candidates = @(
        @{ Path = "HKCU:\Software\Valve\Steam"; Name = "SteamPath" },
        @{ Path = "HKLM:\SOFTWARE\WOW6432Node\Valve\Steam"; Name = "InstallPath" },
        @{ Path = "HKLM:\SOFTWARE\Valve\Steam"; Name = "InstallPath" }
    )
    foreach ($c in $candidates) {
        try {
            $val = (Get-ItemProperty -Path $c.Path -Name $c.Name -ErrorAction SilentlyContinue).($c.Name)
            if (-not [string]::IsNullOrWhiteSpace($val)) {
                return [System.IO.Path]::GetFullPath($val)
            }
        } catch {
            # Continue checking fallback registry keys
        }
    }
    return $null
}

function Find-LuawGameDir {
    param([string]$TargetName = "Line Up and Wait")

    $steamDir = Find-SteamInstallDir
    if (-not $steamDir) {
        return $null
    }

    $libraries = New-Object System.Collections.Generic.List[string]
    $seen = New-Object "System.Collections.Generic.HashSet[string]" ([System.StringComparer]::OrdinalIgnoreCase)

    $addLib = {
        param([string]$Path)
        if ([string]::IsNullOrWhiteSpace($Path)) { return }
        try {
            $norm = [System.IO.Path]::GetFullPath($Path).TrimEnd('\', '/')
            if ($seen.Add($norm)) {
                $libraries.Add($norm)
            }
        } catch {
            # Ignore invalid path entries in VDF
        }
    }

    & $addLib $steamDir

    $vdfCandidates = @(
        (Join-Path $steamDir "steamapps\libraryfolders.vdf"),
        (Join-Path $steamDir "config\libraryfolders.vdf")
    )
    foreach ($vdf in $vdfCandidates) {
        if (Test-Path $vdf) {
            $content = Get-Content -Path $vdf -Raw -Encoding UTF8
            foreach ($p in (ConvertFrom-VdfQuotedPairs -Content $content)) {
                if ($p.Key -ieq "path" -and -not [string]::IsNullOrWhiteSpace($p.Value)) {
                    & $addLib $p.Value
                } elseif ($p.Key -match '^\d+$' -and ($p.Value -match ':\\|:/')) {
                    & $addLib $p.Value
                }
            }
        }
    }

    # Prefer exact appmanifest_*.acf lookup
    foreach ($lib in $libraries) {
        $steamApps = Join-Path $lib "steamapps"
        if (-not (Test-Path $steamApps)) { continue }
        $manifests = Get-ChildItem -Path $steamApps -Filter "appmanifest_*.acf" -File -ErrorAction SilentlyContinue
        foreach ($manifest in $manifests) {
            $content = Get-Content -Path $manifest.FullName -Raw -Encoding UTF8
            $name = $null
            $installDir = $null
            foreach ($p in (ConvertFrom-VdfQuotedPairs -Content $content)) {
                if ($p.Key -ieq "name") { $name = $p.Value }
                elseif ($p.Key -ieq "installdir") { $installDir = $p.Value }
            }
            if ($name -and $installDir -and ($name.IndexOf($TargetName, [System.StringComparison]::OrdinalIgnoreCase) -ge 0)) {
                $candidateDir = Join-Path $steamApps (Join-Path "common" $installDir)
                if (Test-Path $candidateDir) {
                    return $candidateDir
                }
            }
        }
    }

    # Fallback to direct folder check in each library
    foreach ($lib in $libraries) {
        $candidateDir = Join-Path $lib "steamapps\common\$TargetName"
        if (Test-Path $candidateDir) {
            return $candidateDir
        }
    }

    return $null
}

function Resolve-TargetGameDir {
    param([string]$ExplicitDir)
    if (-not [string]::IsNullOrWhiteSpace($ExplicitDir)) {
        return $ExplicitDir
    }
    $detected = Find-LuawGameDir
    if (-not $detected) {
        throw "Could not auto-detect 'Line Up and Wait' via Steam. Please pass -GameDir ""C:\Path\To\Line Up and Wait""."
    }
    Write-Host "Auto-detected Steam game directory: $detected"
    return $detected
}

if ($Restore) {
    $ResolvedGameDir = Resolve-TargetGameDir -ExplicitDir $GameDir
    $TargetDll = Join-Path $ResolvedGameDir $DllName
    $BackupDll = "$TargetDll.bak"
    if (-not (Test-Path $BackupDll)) {
        throw "Backup not found: $BackupDll"
    }
    Copy-Item $BackupDll $TargetDll -Force
    Write-Host "Restored original DLL from $BackupDll"
    exit 0
}

$ResolvedBuildDir = if ([System.IO.Path]::IsPathRooted($BuildDir)) { $BuildDir } else { Join-Path $PSScriptRoot $BuildDir }

$cmakeArgs = @("-S", $PSScriptRoot, "-B", $ResolvedBuildDir)
if (-not [string]::IsNullOrWhiteSpace($Version)) {
    $cmakeArgs += "-DLUAW_VERSION=$Version"
}

Write-Host "Configuring CMake in $ResolvedBuildDir..."
& cmake @cmakeArgs
if ($LASTEXITCODE -ne 0) {
    throw "CMake configure failed with exit code $LASTEXITCODE"
}

Write-Host "Building ($Config)..."
& cmake --build $ResolvedBuildDir --config $Config --parallel
if ($LASTEXITCODE -ne 0) {
    throw "CMake build failed with exit code $LASTEXITCODE"
}

# Support both single-config (Ninja) and multi-config (Visual Studio) generators
$OutDllCandidates = @(
    (Join-Path $ResolvedBuildDir "$Config\$DllName"),
    (Join-Path $ResolvedBuildDir $DllName)
)
$OutDll = $OutDllCandidates | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $OutDll) {
    throw "Built DLL not found in $($OutDllCandidates -join ' or ')"
}
Write-Host "Built: $OutDll"

if ($Test) {
    Write-Host "Running ctest..."
    & ctest --test-dir $ResolvedBuildDir --build-config $Config --output-on-failure
    if ($LASTEXITCODE -ne 0) {
        throw "Tests failed with exit code $LASTEXITCODE"
    }
}

if ($Install) {
    $ResolvedGameDir = Resolve-TargetGameDir -ExplicitDir $GameDir
    if (-not (Test-Path $ResolvedGameDir)) {
        throw "Game directory not found: $ResolvedGameDir"
    }
    $TargetDll = Join-Path $ResolvedGameDir $DllName
    $BackupDll = "$TargetDll.bak"

    if (Test-Path $TargetDll) {
        $targetProductName = (Get-Item $TargetDll).VersionInfo.ProductName
        if ($targetProductName -ne $ModProductName) {
            $needBackup = -not (Test-Path $BackupDll)
            if (-not $needBackup) {
                $targetHash = (Get-FileHash -Algorithm SHA256 $TargetDll).Hash
                $backupHash = (Get-FileHash -Algorithm SHA256 $BackupDll).Hash
                if ($targetHash -ne $backupHash) {
                    $needBackup = $true
                }
            }
            if ($needBackup) {
                Copy-Item $TargetDll $BackupDll -Force
                Write-Host "Updated original DLL backup: $BackupDll"
            }
        }
    }

    Copy-Item $OutDll $TargetDll -Force
    Write-Host "Installed to: $TargetDll"
    Write-Host "Config lives in %APPDATA%\luaw-mistral-voice\mistral_voice.json (or place mistral_voice.json next to the game EXE for Portable Mode)."
}
