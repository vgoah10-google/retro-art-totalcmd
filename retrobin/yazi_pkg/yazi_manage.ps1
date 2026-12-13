# yazi_manage.ps1 - Self-contained install / status+test / uninstall manager
#                   for the retro-art Yazi plugin release package (Windows).
#
# Usage (typically invoked via install.bat / status.bat / uninstall.bat):
#   powershell -NoProfile -ExecutionPolicy Bypass -File yazi_manage.ps1 `
#       -Action <install|status|test|uninstall> `
#       [-YaziDir <path>] [-BinDir <path>] [-Init] [-NoPath] [-Help]
#
# Also supports GNU-style CLI flags passed through .bat wrappers:
#   --yazi-dir <path>   Override Yazi config directory
#   --bin-dir <path>    Override binary install directory
#   --init              Create Yazi config directory if it does not exist
#   --no-path           Do not modify HKCU\Environment\PATH (useful for tests)
#   -h, --help          Show usage help

$ErrorActionPreference = 'Stop'

$Action = ''
$YaziDir = ''
$BinDir = ''
$InitMissing = $false
$NoPath = $false
$ShowHelp = $false

# Parse both PowerShell (-Action) and GNU (--yazi-dir) style arguments.
for ($i = 0; $i -lt $args.Count; $i++) {
    $a = [string]$args[$i]
    switch -Regex ($a) {
        '^-Action$'       { $Action = [string]$args[++$i]; break }
        '^(install|status|test|uninstall)$' { if (-not $Action) { $Action = $a }; break }
        '^(-YaziDir|--yazi-dir)$' { $YaziDir = [string]$args[++$i]; break }
        '^(-BinDir|--bin-dir)$'   { $BinDir = [string]$args[++$i]; break }
        '^(-Init|--init)$'        { $InitMissing = $true; break }
        '^(-NoPath|--no-path)$'   { $NoPath = $true; break }
        '^(-h|--help|-Help|/\?)$' { $ShowHelp = $true; break }
        default {
            Write-Host "[ERROR] Unknown argument: $a" -ForegroundColor Red
            exit 2
        }
    }
}

$PkgRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
$VersionFile = Join-Path $PkgRoot 'VERSION'
$PkgVersion = if (Test-Path -LiteralPath $VersionFile) { (Get-Content -LiteralPath $VersionFile -Raw).Trim() } else { 'unknown' }

function Show-Usage {
    Write-Host "retro-art.yazi Release Manager v$PkgVersion (Windows)"
    Write-Host ""
    Write-Host "USAGE:"
    Write-Host "  install.bat   [--yazi-dir <dir>] [--bin-dir <dir>] [--init] [--no-path]"
    Write-Host "  status.bat    [--yazi-dir <dir>] [--bin-dir <dir>]"
    Write-Host "  uninstall.bat [--yazi-dir <dir>] [--bin-dir <dir>] [--no-path]"
    Write-Host ""
    Write-Host "OPTIONS:"
    Write-Host "  --yazi-dir <dir>  Override Yazi config dir (default: %YAZI_CONFIG_HOME% or %APPDATA%\yazi\config)"
    Write-Host "  --bin-dir <dir>   Override CLI binary dir  (default: %LOCALAPPDATA%\retro-art\bin)"
    Write-Host "  --init            Auto-create Yazi config dir if missing during install"
    Write-Host "  --no-path         Skip updating HKCU\Environment PATH"
    Write-Host "  -h, --help        Show this help message"
}

if ($ShowHelp -or -not $Action) {
    Show-Usage
    exit 0
}

if (-not $YaziDir) {
    if ($env:YAZI_CONFIG_HOME) {
        $YaziDir = $env:YAZI_CONFIG_HOME
    } else {
        $YaziDir = Join-Path $env:APPDATA 'yazi\config'
    }
}
if (-not $BinDir) {
    $BinDir = Join-Path $env:LOCALAPPDATA 'retro-art\bin'
}

$DefaultBinDir = Join-Path $env:LOCALAPPDATA 'retro-art\bin'
$PluginDst = Join-Path $YaziDir 'plugins\retro-art.yazi'
$YaziToml  = Join-Path $YaziDir 'yazi.toml'
$RuleLine  = '  { url = "*.{nfo,NFO,diz,DIZ,ans,ANS,xb,XB,xbin,XBIN,rip,RIP,cast,CAST,vt,VT,dur,DUR,large,LARGE}", run = "retro-art" },'
$Utf8NoBom = New-Object System.Text.UTF8Encoding($false)

function Find-SectionRange {
    param([System.Collections.Generic.List[string]]$Arr, [string]$HeaderPattern)
    $start = -1
    for ($i = 0; $i -lt $Arr.Count; $i++) {
        if ($Arr[$i] -match $HeaderPattern) { $start = $i; break }
    }
    if ($start -lt 0) { return @(-1, -1) }
    $end = $Arr.Count
    for ($i = $start + 1; $i -lt $Arr.Count; $i++) {
        if ($Arr[$i] -match '^\s*\[[^\]]+\]\s*$') { $end = $i; break }
    }
    return @($start, $end)
}

function Upsert-PluginArrayRule {
    param(
        [System.Collections.Generic.List[string]]$Arr,
        [string]$KeyName,
        [string]$Rule
    )
    $range = Find-SectionRange -Arr $Arr -HeaderPattern '^\s*\[plugin\]\s*$'
    $pStart = $range[0]
    $pEnd   = $range[1]
    if ($pStart -lt 0) {
        $Arr.Add('')
        $Arr.Add('[plugin]')
        $Arr.Add("$KeyName = [")
        $Arr.Add($Rule)
        $Arr.Add(']')
        return
    }
    $arrStart = -1
    $arrClose = -1
    for ($i = $pStart + 1; $i -lt $pEnd; $i++) {
        if ($Arr[$i] -match "^\s*$KeyName\s*=\s*\[\s*$") {
            $arrStart = $i
            for ($j = $i + 1; $j -lt $pEnd; $j++) {
                if ($Arr[$j] -match '^\s*\]\s*$') { $arrClose = $j; break }
            }
            break
        }
    }
    if ($arrClose -ge 0) {
        for ($k = $arrClose - 1; $k -gt $arrStart; $k--) {
            $trimmed = $Arr[$k].Trim()
            if ($trimmed -eq '' -or $trimmed.StartsWith('#')) { continue }
            if ($trimmed -notmatch ',\s*$') { $Arr[$k] = $Arr[$k] + ',' }
            break
        }
        $Arr.Insert($arrClose, $Rule)
    } else {
        $insertPos = $pStart + 1
        $Arr.Insert($insertPos, "$KeyName = [")
        $Arr.Insert($insertPos + 1, $Rule)
        $Arr.Insert($insertPos + 2, ']')
    }
}

function Merge-YaziToml {
    param([string]$TomlPath)
    if (-not (Test-Path -LiteralPath $TomlPath)) {
        $fresh = @(
            '# yazi.toml',
            '[plugin]',
            'prepend_preloaders = [',
            $RuleLine,
            ']',
            'prepend_previewers = [',
            $RuleLine,
            ']'
        )
        [System.IO.File]::WriteAllLines($TomlPath, $fresh, $Utf8NoBom)
        return 'created'
    }
    $rawLines = [System.IO.File]::ReadAllLines($TomlPath)
    $lines = New-Object System.Collections.Generic.List[string]
    foreach ($l in $rawLines) {
        if ($l -match 'run\s*=\s*"retro-art"') { continue }
        $lines.Add($l)
    }
    Upsert-PluginArrayRule -Arr $lines -KeyName 'prepend_previewers' -Rule $RuleLine
    Upsert-PluginArrayRule -Arr $lines -KeyName 'prepend_preloaders' -Rule $RuleLine
    [System.IO.File]::WriteAllLines($TomlPath, $lines, $Utf8NoBom)
    return 'updated'
}

function Clean-YaziToml {
    param([string]$TomlPath)
    if (-not (Test-Path -LiteralPath $TomlPath)) { return 0 }
    $rawLines = [System.IO.File]::ReadAllLines($TomlPath)
    $lines = New-Object System.Collections.Generic.List[string]
    $removed = 0
    foreach ($l in $rawLines) {
        if ($l -match 'run\s*=\s*"retro-art"') {
            $removed++
            continue
        }
        $lines.Add($l)
    }
    if ($removed -gt 0) {
        [System.IO.File]::WriteAllLines($TomlPath, $lines, $Utf8NoBom)
    }
    return $removed
}

function Add-UserPath {
    param([string]$Dir)
    $norm = $Dir.TrimEnd('\')
    $cur = [Environment]::GetEnvironmentVariable('Path', 'User')
    $parts = @()
    if ($cur) { $parts = $cur -split ';' | Where-Object { $_ -and $_.Trim() -ne '' } }
    foreach ($p in $parts) {
        if ($p.TrimEnd('\').Equals($norm, [System.StringComparison]::OrdinalIgnoreCase)) {
            return 'already'
        }
    }
    $newVal = if ($cur) { "$cur;$norm" } else { $norm }
    [Environment]::SetEnvironmentVariable('Path', $newVal, 'User')
    return 'added'
}

function Remove-UserPath {
    param([string]$Dir)
    $norm = $Dir.TrimEnd('\')
    $cur = [Environment]::GetEnvironmentVariable('Path', 'User')
    if (-not $cur) { return $false }
    $parts = $cur -split ';' | Where-Object { $_ -and $_.Trim() -ne '' }
    $kept = @()
    $removed = $false
    foreach ($p in $parts) {
        if ($p.TrimEnd('\').Equals($norm, [System.StringComparison]::OrdinalIgnoreCase)) {
            $removed = $true
        } else {
            $kept += $p
        }
    }
    if ($removed) {
        [Environment]::SetEnvironmentVariable('Path', ($kept -join ';'), 'User')
    }
    return $removed
}

function Test-PngValid {
    param([string]$Path)
    if (-not (Test-Path -LiteralPath $Path)) { return $false }
    $bytes = [System.IO.File]::ReadAllBytes($Path)
    if ($bytes.Length -lt 33) { return $false }
    $sig = @(0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A)
    for ($i = 0; $i -lt 8; $i++) {
        if ($bytes[$i] -ne $sig[$i]) { return $false }
    }
    return $true
}

# ==============================================================================
# ACTION: INSTALL
# ==============================================================================
if ($Action -eq 'install') {
    Write-Host "=== retro-art.yazi Installer v$PkgVersion (Windows) ==="

    if (-not (Test-Path -LiteralPath $YaziDir)) {
        if (-not $InitMissing) {
            Write-Host "[WARN] Yazi config directory not found: $YaziDir" -ForegroundColor Yellow
            Write-Host ""
            Write-Host "  Please choose one of the following:"
            Write-Host "    1. Install Yazi and run it once so it initializes its config folder, then re-run install.bat."
            Write-Host "    2. Run 'install.bat --init' to automatically create '$YaziDir' and yazi.toml."
            Write-Host "    3. Specify a custom Yazi config folder: 'install.bat --yazi-dir <path>'"
            Write-Host "       (or set environment variable YAZI_CONFIG_HOME)."
            exit 2
        }
        New-Item -ItemType Directory -Path $YaziDir -Force | Out-Null
        Write-Host "[INFO] Created Yazi config directory: $YaziDir"
    }

    $srcRender = Join-Path $PkgRoot 'bin\retro_render.exe'
    $srcProbe  = Join-Path $PkgRoot 'bin\retro_probe.exe'
    $srcPlugin = Join-Path $PkgRoot 'plugin\retro-art.yazi'
    if (-not (Test-Path -LiteralPath $srcRender)) {
        Write-Host "[ERROR] Missing package binary: $srcRender" -ForegroundColor Red
        exit 1
    }
    if (-not (Test-Path -LiteralPath (Join-Path $srcPlugin 'main.lua'))) {
        Write-Host "[ERROR] Missing package plugin: $srcPlugin\main.lua" -ForegroundColor Red
        exit 1
    }

    Write-Host "[1/3] Installing CLI binaries to $BinDir ..."
    New-Item -ItemType Directory -Path $BinDir -Force | Out-Null
    Copy-Item -LiteralPath $srcRender -Destination (Join-Path $BinDir 'retro_render.exe') -Force
    if (Test-Path -LiteralPath $srcProbe) {
        Copy-Item -LiteralPath $srcProbe -Destination (Join-Path $BinDir 'retro_probe.exe') -Force
    }
    if (-not $NoPath) {
        $pRes = Add-UserPath -Dir $BinDir
        if ($pRes -eq 'added') {
            Write-Host "      Added '$BinDir' to user PATH (open a new terminal/Yazi to pick up)."
        } else {
            Write-Host "      '$BinDir' already on user PATH."
        }
    }

    Write-Host "[2/3] Installing Yazi plugin to $PluginDst ..."
    New-Item -ItemType Directory -Path $PluginDst -Force | Out-Null
    Copy-Item -Path (Join-Path $srcPlugin '*') -Destination $PluginDst -Recurse -Force

    Write-Host "[3/3] Configuring $YaziToml ..."
    if (Test-Path -LiteralPath $YaziToml) {
        Copy-Item -LiteralPath $YaziToml -Destination (Join-Path $env:TEMP 'yazi_toml.bak') -Force -ErrorAction SilentlyContinue
    }
    $tomlRes = Merge-YaziToml -TomlPath $YaziToml
    Write-Host "      yazi.toml $tomlRes (Yazi 25.x/26.x url= previewer & preloader rules)."

    Write-Host ""
    Write-Host "[OK] retro-art.yazi v$PkgVersion installed successfully!" -ForegroundColor Green
    Write-Host "     Binaries : $BinDir"
    Write-Host "     Plugin   : $PluginDst"
    Write-Host "     Config   : $YaziToml"
    Write-Host ""
    Write-Host "Next steps:"
    Write-Host "  - Run 'status.bat' to verify version, config, and live rendering."
    Write-Host "  - Restart Yazi (or run 'ya cache clear') to preview .nfo/.diz/.ans/.xb/.rip/.vt/.cast/.dur files."
    exit 0
}

# ==============================================================================
# ACTION: STATUS / TEST
# ==============================================================================
if ($Action -eq 'status' -or $Action -eq 'test') {
    Write-Host "=== retro-art.yazi Status & Self-Test (Package v$PkgVersion) ==="
    $issues = 0
    $installedAny = $false

    # 1. Yazi CLI check
    $yaziCmd = Get-Command yazi -ErrorAction SilentlyContinue
    if ($yaziCmd) {
        $yVer = (& $yaziCmd.Source --version 2>&1 | Select-Object -First 2) -join ' '
        Write-Host "  [OK]   Yazi CLI         : $yVer"
    } else {
        Write-Host "  [WARN] Yazi CLI         : not found on PATH" -ForegroundColor Yellow
    }

    # 2. Yazi config dir check
    if (Test-Path -LiteralPath $YaziDir) {
        Write-Host "  [OK]   Yazi config dir  : $YaziDir"
    } else {
        Write-Host "  [MISS] Yazi config dir  : $YaziDir (not found)" -ForegroundColor Red
        $issues++
    }

    # 3. Installed CLI binaries
    $dstRender = Join-Path $BinDir 'retro_render.exe'
    $dstProbe  = Join-Path $BinDir 'retro_probe.exe'
    $binVer = ''
    if (Test-Path -LiteralPath $dstRender) {
        $installedAny = $true
        $binVer = (& $dstRender --version 2>&1 | Out-String).Trim()
        Write-Host "  [OK]   retro_render.exe : $dstRender ($binVer)"
    } else {
        Write-Host "  [MISS] retro_render.exe : $dstRender" -ForegroundColor Red
        $issues++
    }
    if (Test-Path -LiteralPath $dstProbe) {
        $pVer = (& $dstProbe --version 2>&1 | Out-String).Trim()
        Write-Host "  [OK]   retro_probe.exe  : $dstProbe ($pVer)"
    } else {
        Write-Host "  [WARN] retro_probe.exe  : not found at $dstProbe" -ForegroundColor Yellow
    }

    # 4. Installed Lua plugin
    $mainLua = Join-Path $PluginDst 'main.lua'
    $verStamp = Join-Path $PluginDst 'VERSION'
    $plugVer = if (Test-Path -LiteralPath $verStamp) { (Get-Content -LiteralPath $verStamp -Raw).Trim() } else { 'unknown' }
    if (Test-Path -LiteralPath $mainLua) {
        $installedAny = $true
        Write-Host "  [OK]   Plugin main.lua  : $PluginDst (v$plugVer)"
    } else {
        Write-Host "  [MISS] Plugin main.lua  : $PluginDst" -ForegroundColor Red
        $issues++
    }

    # 5. yazi.toml rules
    if (Test-Path -LiteralPath $YaziToml) {
        $tomlText = Get-Content -LiteralPath $YaziToml -Raw
        $hasPrev = $tomlText -match '(?s)prepend_previewers\s*=\s*\[[^\]]*run\s*=\s*"retro-art"'
        $hasPrel = $tomlText -match '(?s)prepend_preloaders\s*=\s*\[[^\]]*run\s*=\s*"retro-art"'
        if ($hasPrev -and $hasPrel) {
            $installedAny = $true
            Write-Host "  [OK]   yazi.toml rules  : prepend_previewers & prepend_preloaders configured"
        } elseif ($hasPrev) {
            $installedAny = $true
            Write-Host "  [WARN] yazi.toml rules  : previewer configured, preloader missing" -ForegroundColor Yellow
        } else {
            Write-Host "  [MISS] yazi.toml rules  : no retro-art rules in $YaziToml" -ForegroundColor Red
            $issues++
        }
    } else {
        Write-Host "  [MISS] yazi.toml        : not found at $YaziToml" -ForegroundColor Red
        $issues++
    }

    # 6. Live rendering self-test against bundled samples
    if (Test-Path -LiteralPath $dstRender) {
        $sampleDir = Join-Path $PkgRoot 'samples'
        $samples = @('sample.ans', 'sample.cast')
        foreach ($sName in $samples) {
            $sPath = Join-Path $sampleDir $sName
            if (-not (Test-Path -LiteralPath $sPath)) { continue }
            $tmpPng = Join-Path $env:TEMP ("retro_selftest_" + [guid]::NewGuid().ToString('N') + ".png")
            try {
                $proc = Start-Process -FilePath $dstRender -ArgumentList @($sPath, '--preview', '--out', $tmpPng) -NoNewWindow -Wait -PassThru
                if ($proc.ExitCode -eq 0 -and (Test-PngValid -Path $tmpPng)) {
                    $sz = (Get-Item -LiteralPath $tmpPng).Length
                    Write-Host "  [OK]   Self-test $sName : rendered valid PNG ($sz bytes)"
                } else {
                    Write-Host "  [FAIL] Self-test $sName : exit=$($proc.ExitCode)" -ForegroundColor Red
                    $issues++
                }
            } finally {
                if (Test-Path -LiteralPath $tmpPng) { Remove-Item -LiteralPath $tmpPng -Force -ErrorAction SilentlyContinue }
            }
        }
    }

    Write-Host ""
    if ($issues -eq 0) {
        Write-Host "[STATUS] INSTALLED & HEALTHY (Package v$PkgVersion, Binary: $binVer, Plugin: v$plugVer)" -ForegroundColor Green
        exit 0
    } elseif (-not $installedAny) {
        Write-Host "[STATUS] NOT INSTALLED (run 'install.bat' to install)" -ForegroundColor Yellow
        exit 3
    } else {
        Write-Host "[STATUS] PARTIALLY INSTALLED ($issues issue(s) found; re-run 'install.bat')" -ForegroundColor Red
        exit 1
    }
}

# ==============================================================================
# ACTION: UNINSTALL
# ==============================================================================
if ($Action -eq 'uninstall') {
    Write-Host "=== retro-art.yazi Uninstaller v$PkgVersion (Windows) ==="

    Write-Host "[1/3] Removing Yazi plugin..."
    if (Test-Path -LiteralPath $PluginDst) {
        Remove-Item -LiteralPath $PluginDst -Recurse -Force
        Write-Host "      Removed: $PluginDst"
    } else {
        Write-Host "      Not present (already clean): $PluginDst"
    }

    Write-Host "[2/3] Cleaning retro-art rules from yazi.toml..."
    if (Test-Path -LiteralPath $YaziToml) {
        $removed = Clean-YaziToml -TomlPath $YaziToml
        Write-Host "      Removed $removed retro-art rule line(s) from $YaziToml"
    } else {
        Write-Host "      Not present: $YaziToml"
    }

    Write-Host "[3/3] Removing CLI binaries..."
    foreach ($name in @('retro_render.exe', 'retro_probe.exe')) {
        $p = Join-Path $BinDir $name
        if (Test-Path -LiteralPath $p) {
            Remove-Item -LiteralPath $p -Force
            Write-Host "      Removed: $p"
        }
    }
    if ((Test-Path -LiteralPath $BinDir) -and
        $BinDir.TrimEnd('\').Equals($DefaultBinDir.TrimEnd('\'), [System.StringComparison]::OrdinalIgnoreCase)) {
        $rem = Get-ChildItem -LiteralPath $BinDir -Force
        if (-not $rem) {
            Remove-Item -LiteralPath $BinDir -Force -ErrorAction SilentlyContinue
            $parentDir = Split-Path -Parent $BinDir
            if ((Test-Path -LiteralPath $parentDir) -and -not (Get-ChildItem -LiteralPath $parentDir -Force)) {
                Remove-Item -LiteralPath $parentDir -Force -ErrorAction SilentlyContinue
            }
        }
    }
    if (-not $NoPath) {
        if (Remove-UserPath -Dir $BinDir) {
            Write-Host "      Removed '$BinDir' from user PATH."
        }
    }

    Write-Host ""
    Write-Host "[OK] retro-art.yazi cleanly uninstalled." -ForegroundColor Green
    exit 0
}

Write-Host "[ERROR] Unknown action: $Action" -ForegroundColor Red
Show-Usage
exit 2
