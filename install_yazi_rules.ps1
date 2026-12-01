# install_yazi_rules.ps1 - Merge retro-art previewer rules into yazi.toml.
#
# Usage: powershell -NoProfile -File install_yazi_rules.ps1 -Toml <path>
#
# Merges the retro-art previewers into the existing [plugin].prepend_previewers
# array (inserting before its closing bracket) so we never create a duplicate
# [plugin] table (which TOML forbids). If [plugin] is absent, appends one.
param([Parameter(Mandatory=$true)][string]$Toml)

$rules = @(
  '  { name = "*.nfo", run = "retro-art" },'
  '  { name = "*.ans", run = "retro-art" },'
  '  { name = "*.xb",  run = "retro-art" },'
  '  { name = "*.rip", run = "retro-art" },'
  '  { name = "*.cast",run = "retro-art" },'
)

if (-not (Test-Path $Toml)) {
  Write-Error "yazi.toml not found: $Toml"
  exit 1
}

$text = Get-Content -LiteralPath $Toml -Raw
if ($text -match 'retro-art') {
  Write-Output "already-configured"
  exit 0
}

$lines = Get-Content -LiteralPath $Toml
$out = New-Object System.Collections.Generic.List[string]

# Find the [plugin] table start.
$pluginIdx = -1
for ($i = 0; $i -lt $lines.Count; $i++) {
  if ($lines[$i] -match '^\s*\[plugin\]\s*$') { $pluginIdx = $i; break }
}

if ($pluginIdx -ge 0) {
  # Find the closing ']' of prepend_previewers after [plugin].
  $insertAt = -1
  for ($i = $pluginIdx + 1; $i -lt $lines.Count; $i++) {
    if ($lines[$i] -match '^\s*prepend_previewers\s*=\s*\[\s*$') {
      # find its matching ']'
      for ($j = $i + 1; $j -lt $lines.Count; $j++) {
        if ($lines[$j] -match '^\s*\]\s*$') { $insertAt = $j; break }
      }
      break
    }
  }
  if ($insertAt -ge 0) {
    # Insert rules right before the array's closing ']' (at $insertAt).
    # The last existing element must end with a comma so the array stays
    # well-formed: [a, b, <rules> ].
    for ($i = 0; $i -lt $insertAt; $i++) { $out.Add($lines[$i]) }
    if ($out.Count -gt 0 -and $out[$out.Count - 1] -notmatch ',\s*$' -and $out[$out.Count - 1] -notmatch '^\s*$') {
      $out[$out.Count - 1] = $out[$out.Count - 1] + ','
    }
    foreach ($r in $rules) { $out.Add($r) }
    for ($i = $insertAt; $i -lt $lines.Count; $i++) { $out.Add($lines[$i]) }
  } else {
    # [plugin] exists but no prepend_previewers; add the key under it.
    for ($i = 0; $i -le $pluginIdx; $i++) { $out.Add($lines[$i]) }
    $out.Add('')
    $out.Add('prepend_previewers = [')
    foreach ($r in $rules) { $out.Add($r) }
    $out.Add(']')
    for ($i = $pluginIdx + 1; $i -lt $lines.Count; $i++) { $out.Add($lines[$i]) }
  }
} else {
  # No [plugin] table at all; append a new one.
  foreach ($l in $lines) { $out.Add($l) }
  $out.Add('')
  $out.Add('[plugin]')
  $out.Add('prepend_previewers = [')
  foreach ($r in $rules) { $out.Add($r) }
  $out.Add(']')
}

Set-Content -LiteralPath $Toml -Value $out -Encoding UTF8
Write-Output "appended"
exit 0
