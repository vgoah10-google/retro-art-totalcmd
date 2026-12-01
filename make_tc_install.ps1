# make_tc_install.ps1 -- generate pluginst.inf and package the auto-install zip
# for the RetroArtView Total Commander Lister plugin.
#
# Total Commander auto-install reads pluginst.inf from the zip root. Encoding
# matters: TC's INI reader supports ANSI and UTF-16 LE only (UTF-8 is not
# handled, which would make TC fail to recognise the package). We write
# UTF-16 LE with BOM so the Chinese description is preserved and TC reads it.
#
# Usage (from install_tc.bat, which passes ASCII-only args):
#   powershell -File make_tc_install.ps1 -StageDir <dir> -ZipPath <zip>
#
param(
    [Parameter(Mandatory=$true)][string]$StageDir,
    [Parameter(Mandatory=$true)][string]$ZipPath,
    [string]$Version = "1.0.0"
)

# Per-plugin metadata. Chinese text lives here so the .bat stays pure ASCII
# (cmd would mangle it in the OEM codepage). This .ps1 must be saved as UTF-8
# *with BOM* for PowerShell to read the non-ASCII strings correctly.
$description    = "RetroArtView - retro art viewer for Total Commander (WLX plugin)"
$descriptionCHS = "RetroArtView 复古艺术查看器（Total Commander 插件）"
$defaultDir     = "RetroArtView"

# --- Build the pluginst.inf content -----------------------------------------
# Keys (per TC plugin auto-install HOWTO):
#   description        (required, English)
#   description<LNG>   (per-language; descriptionCHS = Simplified Chinese)
#   version
#   type               (required: wlx)
#   file               (required: registered plugin name; TC x64 auto-picks
#                       the .wlx64 sibling even though file= points to .wlx)
#   defaultdir         (suggested subfolder under plugins\wlx)
$inf = @"
[plugininstall]
description=$description
descriptionCHS=$descriptionCHS
version=$Version
type=wlx
file=RetroArtView.wlx
defaultdir=$defaultDir
"@

# --- Write pluginst.inf as UTF-16 LE with BOM --------------------------------
$infPath = Join-Path $StageDir "pluginst.inf"
[System.IO.File]::WriteAllText($infPath, $inf, [System.Text.Encoding]::Unicode)
Write-Host ("Wrote " + $infPath + " (UTF-16 LE + BOM, " + $inf.Length + " chars)")

# --- Zip the staging directory (pluginst.inf must be at the zip root) --------
if (Test-Path $ZipPath) { Remove-Item $ZipPath -Force }
Add-Type -AssemblyName System.IO.Compression.FileSystem
# includeBaseDirectory=$false -> files at the zip root, not under a folder.
[System.IO.Compression.ZipFile]::CreateFromDirectory($StageDir, $ZipPath, [System.IO.Compression.CompressionLevel]::Optimal, $false)
Write-Host ("Created " + $ZipPath)
