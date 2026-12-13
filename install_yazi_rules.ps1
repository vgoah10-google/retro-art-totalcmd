# install_yazi_rules.ps1 - Merge/upgrade retro-art rules in yazi.toml (Yazi 26.x).
#
# Usage: powershell -NoProfile -ExecutionPolicy Bypass -File install_yazi_rules.ps1 -Toml <path>
#
# Updates [plugin].prepend_previewers and [plugin].prepend_preloaders with the
# current Yazi 26.x `url =` glob covering all RetroArtCore formats. Any legacy
# `run = "retro-art"` entries (including deprecated `name =` rules) are replaced
# in-place without creating duplicate [plugin] tables or UTF-8 BOMs.
param([Parameter(Mandatory=$true)][string]$Toml)

$ErrorActionPreference = 'Stop'

$rule = '  { url = "*.{nfo,NFO,diz,DIZ,ans,ANS,xb,XB,xbin,XBIN,rip,RIP,cast,CAST,vt,VT,dur,DUR,large,LARGE}", run = "retro-art" },'

if (-not (Test-Path -LiteralPath $Toml)) {
  $dir = Split-Path -Parent $Toml
  if ($dir -and -not (Test-Path -LiteralPath $dir)) {
    New-Item -ItemType Directory -Path $dir -Force | Out-Null
  }
  $fresh = @(
    '# yazi.toml',
    '[plugin]',
    'prepend_preloaders = [',
    $rule,
    ']',
    'prepend_previewers = [',
    $rule,
    ']'
  )
  [System.IO.File]::WriteAllLines($Toml, $fresh, (New-Object System.Text.UTF8Encoding($false)))
  Write-Output "created"
  exit 0
}

$rawLines = [System.IO.File]::ReadAllLines($Toml)
$lines = New-Object System.Collections.Generic.List[string]
foreach ($l in $rawLines) {
  # Strip any existing retro-art rule line so upgrades are idempotent.
  if ($l -match 'run\s*=\s*"retro-art"') {
    continue
  }
  $lines.Add($l)
}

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
    [string]$RuleLine
  )
  $range = Find-SectionRange -Arr $Arr -HeaderPattern '^\s*\[plugin\]\s*$'
  $pStart = $range[0]
  $pEnd = $range[1]
  if ($pStart -lt 0) {
    $Arr.Add('')
    $Arr.Add('[plugin]')
    $Arr.Add("$KeyName = [")
    $Arr.Add($RuleLine)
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
    # Ensure previous non-empty, non-comment item inside array ends with comma.
    for ($k = $arrClose - 1; $k -gt $arrStart; $k--) {
      $trimmed = $Arr[$k].Trim()
      if ($trimmed -eq '' -or $trimmed.StartsWith('#')) { continue }
      if ($trimmed -notmatch ',\s*$') {
        $Arr[$k] = $Arr[$k] + ','
      }
      break
    }
    $Arr.Insert($arrClose, $RuleLine)
  } else {
    $insertPos = $pStart + 1
    $Arr.Insert($insertPos, "$KeyName = [")
    $Arr.Insert($insertPos + 1, $RuleLine)
    $Arr.Insert($insertPos + 2, ']')
  }
}

Upsert-PluginArrayRule -Arr $lines -KeyName 'prepend_previewers' -RuleLine $rule
Upsert-PluginArrayRule -Arr $lines -KeyName 'prepend_preloaders' -RuleLine $rule

[System.IO.File]::WriteAllLines($Toml, $lines, (New-Object System.Text.UTF8Encoding($false)))
Write-Output "configured"
exit 0
