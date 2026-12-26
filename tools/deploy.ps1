# Build the plugin and copy the mod's own files into the game. -Remove takes them out again.
# The game's Data folder is managed by Vortex, so this touches only the files listed in $files.
param(
    [switch]$Remove,
    [switch]$NoBuild,
    [string]$Autoexec = "",   # name of a file in tools\autoexec to install as isometric_autoexec.txt; empty = none
    [switch]$Classic,         # also install the metal Fallout 1-style add-on of 0.1.3 to 0.1.6.7, no longer packed: to test beside -Fo1
    [switch]$Fo1,             # also install the optional Fallout 1 interface, every menu (without it, it is taken out)
    [switch]$Trimetric,       # also install the optional trimetric camera add-on (without it, it is taken out)
    [switch]$Square,          # also install the optional isometric camera add-on, the square view (0.1.5)
    [switch]$NV,              # New Vegas: isometric_nv.dll under xNVSE, its own menus and esp, no FO3MCM page
    [string]$Game = $(if ($NV) { "C:\Program Files (x86)\Steam\steamapps\common\Fallout New Vegas" } else { "C:\Program Files (x86)\Steam\steamapps\common\Fallout 3 goty" })
)
$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent
$plugins = Join-Path $Game $(if ($NV) { "Data\NVSE\Plugins" } else { "Data\FOSE\Plugins" })
$dll = if ($NV) { "isometric_nv.dll" } else { "isometric.dll" }
$menusBuilt = Join-Path $root $(if ($NV) { "menus_build_nv" } else { "menus_build" })
$pluginList = Join-Path $env:LOCALAPPDATA $(if ($NV) { "FalloutNV\plugins.txt" } else { "Fallout3\plugins.txt" })
$files = @($dll, "isometric.ini", "isometric_autoexec.txt")
# An ini from plugin\, as it is for Fallout 3, renamed for New Vegas (tools\nv_text.ps1).
function Copy-Ini([string]$name) {
    if ($NV) { & (Join-Path $PSScriptRoot "nv_text.ps1") (Join-Path $root "plugin\$name") | Set-Content (Join-Path $plugins $name) -NoNewline -Encoding ascii }
    else { Copy-Item (Join-Path $root "plugin\$name") $plugins -Force }
}
# What earlier versions put into Data and this one no longer builds: the classic interface's menu files,
# the Pip-Boy pages (0.1 centred them in their files; the plugin places them now)
# (the game's own come back from its archive) and their pictures. Taken out by these exact names only.
$retired = @("menus\dialog\dialog_menu.xml", "menus\options\start_menu.xml", "menus\levelup_menu.xml", "menus\chargen\char_gen_menu.xml",
    "menus\main\stats_menu.xml", "menus\main\inventory_menu.xml", "menus\main\map_menu.xml") +
    @("head_bezel", "head_side_l", "head_side_r", "reply_panel", "options_panel", "review_panel", "bar", "bar_button", "aim_panel",
      "page_window", "inv_window", "pause_window", "level_window", "save_window", "options_window",
      "ring", "ring_thin") | ForEach-Object {
        if ($_ -like "*\*") { $_ } else { "textures\interface\isometric\$_.dds" } }
function Remove-Fo1 {
    $data = Split-Path (Split-Path $plugins)
    foreach ($f in "menus\isometric\fo1", "textures\interface\isometric\fo1") { Remove-Item (Join-Path $data $f) -Recurse -ErrorAction SilentlyContinue }
    Remove-Item (Join-Path $data "textures\fonts\fo1_*") -ErrorAction SilentlyContinue
}
function Remove-Retired { foreach ($r in $retired) { Remove-Item (Join-Path (Split-Path (Split-Path $plugins)) $r) -ErrorAction SilentlyContinue } }

if ($Remove) {
    foreach ($f in $files) { Remove-Item (Join-Path $plugins $f) -ErrorAction SilentlyContinue }
    # The menu files the mod put over Data\menus (the game's own stay in its archive).
    $built = $menusBuilt
    if (Test-Path $built) {
        Get-ChildItem $built -Recurse -File | ForEach-Object {
            Remove-Item (Join-Path (Split-Path (Split-Path $plugins)) $_.FullName.Substring($built.Length + 1)) -ErrorAction SilentlyContinue
        }
    }
    Remove-Retired
    Remove-Fo1
    Remove-Item (Join-Path (Split-Path (Split-Path $plugins)) "textures\interface\isometric\classic") -Recurse -ErrorAction SilentlyContinue
    Remove-Item (Join-Path $plugins "isometric_trimetric.ini") -ErrorAction SilentlyContinue
    Remove-Item (Join-Path $plugins "isometric_square.ini") -ErrorAction SilentlyContinue
    Remove-Item (Join-Path (Split-Path (Split-Path $plugins)) "FO3MCM\Mods\FalloutClassic.json") -ErrorAction SilentlyContinue
    # The skin files the plugin copied into Data (listed in its own record), and the skins themselves.
    # A game file a pack replaced was moved aside as <name>.iso_original and goes back.
    foreach ($name in "isometric_skin_files.txt", "isometric_fonts_files.txt", "isometric_music_files.txt") {
        $record = Join-Path $plugins $name
        if (-not (Test-Path $record)) { continue }
        Get-Content $record | Select-Object -Skip 1 | ForEach-Object {
            $file = Join-Path (Split-Path (Split-Path $plugins)) $_
            Remove-Item -LiteralPath $file -Force -ErrorAction SilentlyContinue
            if (Test-Path -LiteralPath "$file.iso_original") { Move-Item -LiteralPath "$file.iso_original" $file }
        }
        Remove-Item $record
    }
    Remove-Item (Join-Path $plugins "isometric_skins") -Recurse -ErrorAction SilentlyContinue
    # The mod's plugin file and its line in the game's plugin list.
    Remove-Item (Join-Path (Split-Path (Split-Path $plugins)) "Isometric.esp") -ErrorAction SilentlyContinue
    if (Test-Path $pluginList) { Set-Content $pluginList (Get-Content $pluginList | Where-Object { $_ -ne "Isometric.esp" }) }
    "removed"; return
}
if (-not $NoBuild) {
    $build = Join-Path $root "plugin\build"
    if (-not (Test-Path $build)) { cmake -S (Join-Path $root "plugin") -B $build -A Win32 | Out-Host }
    # Only the game being installed: the other plugin is built when it is deployed.
    cmake --build $build --config Release --target ($dll -replace '\.dll$') | Out-Host
    if ($LASTEXITCODE) { throw "build failed" }
}
New-Item -ItemType Directory -Force $plugins | Out-Null
Copy-Item (Join-Path $root "plugin\build\Release\$dll") $plugins -Force
Copy-Ini "isometric.ini"
# The settings page for the Mod Configuration Menu (FO3MCM, Nexus Mods, Fallout 3, mod 27695), used when that is installed.
if (-not $NV) {
    $mcm = Join-Path (Split-Path (Split-Path $plugins)) "FO3MCM\Mods"
    New-Item -ItemType Directory -Force $mcm | Out-Null
    Copy-Item (Join-Path $root "plugin\FO3MCM\FalloutClassic.json") $mcm -Force
}
# The HUD's layout file: built from the game's own by tools\build_menus.py, copied over Data\menus.
Remove-Retired
python (Join-Path $root "tools\build_menus.py") $(if ($NV) { "nv" }) | Out-Host
if ($LASTEXITCODE) { throw "menu build failed" }
# (menus_build also holds the textures those files use, under textures\interface\isometric.)
Copy-Item (Join-Path $menusBuilt "*") (Split-Path (Split-Path $plugins)) -Recurse -Force
# The metal add-on of earlier versions (players may still have it): its own folder of pictures, there only with -Classic.
$classicDir = Join-Path (Split-Path (Split-Path $plugins)) "textures\interface\isometric\classic"
Remove-Item $classicDir -Recurse -ErrorAction SilentlyContinue
if ($Classic) { Copy-Item (Join-Path $root "menus_build_classic\*") (Split-Path (Split-Path $plugins)) -Recurse -Force }
# The optional full Fallout 1 interface: its own folders of menus and pictures and its fonts, there only with -Fo1.
$data = Split-Path (Split-Path $plugins)
Remove-Fo1
if ($Fo1)
{
    python (Join-Path $root "tools\fo1_menus.py") $(if ($NV) { "nv" }) | Out-Host
    if ($LASTEXITCODE) { throw "Fallout 1 menu build failed" }
    Copy-Item (Join-Path $root "menus_build_fo1\textures") $data -Recurse -Force
    Copy-Item (Join-Path $root "$(if ($NV) { 'menus_build_fo1_nv' } else { 'menus_build_fo1' })\menus") $data -Recurse -Force
}
# The optional trimetric camera: one small ini next to the plugin's, there only with -Trimetric.
Remove-Item (Join-Path $plugins "isometric_trimetric.ini") -ErrorAction SilentlyContinue
if ($Trimetric) { Copy-Item (Join-Path $root "plugin\isometric_trimetric.ini") $plugins -Force }
Remove-Item (Join-Path $plugins "isometric_square.ini") -ErrorAction SilentlyContinue
if ($Square) { Copy-Ini "isometric_square.ini" }
# The mod's own records (tools\build_esp.py): Data\Isometric.esp, switched on in the game's plugin list.
# Vortex writes that list too and may take the line out again when it next deploys.
python (Join-Path $root "tools\build_esp.py") $Game | Out-Host
if ($LASTEXITCODE) { throw "esp build failed" }
Copy-Item (Join-Path $root $(if ($NV) { "esp_build_nv\Isometric.esp" } else { "esp_build\Isometric.esp" })) (Split-Path (Split-Path $plugins)) -Force
if ((Test-Path $pluginList) -and -not (Select-String -Path $pluginList -Pattern '^Isometric\.esp$' -Quiet)) {
    Add-Content -Path $pluginList -Value "Isometric.esp"
}
# The interface skin and the classic fonts that earlier versions staged here are gone (the plugin takes
# their files out of Data at its next start, going by its records).
foreach ($pack in "Revelation", "ClassicFonts") { Remove-Item (Join-Path $plugins "isometric_skins\$pack") -Recurse -ErrorAction SilentlyContinue }
# Optional music pack (isometric.ini ClassicMusic): the Nexus mod "Classic Fallout Music", unpacked by
# hand into extern. Not in git. Copied once (100 MB).
$music = Join-Path $root "extern\classic_music\Classic Fallout Music\Music"
$to = Join-Path $plugins "isometric_skins\ClassicMusic\Music"
if (-not $NV -and (Test-Path $music) -and -not (Test-Path $to)) {   # (not tried in New Vegas)
    New-Item -ItemType Directory -Force (Split-Path $to) | Out-Null
    Copy-Item $music $to -Recurse
}
$ax = Join-Path $plugins "isometric_autoexec.txt"
Remove-Item $ax -ErrorAction SilentlyContinue
if ($Autoexec) { Copy-Item (Join-Path $root "tools\autoexec\$Autoexec") $ax -Force }
"deployed to $plugins" + $(if ($Autoexec) { " (autoexec: $Autoexec)" }) + $(if ($Classic) { " with the Fallout 1-style add-on" }) + $(if ($Fo1) { " with the full Fallout 1 interface" }) + $(if ($Trimetric) { " with the trimetric camera add-on" }) + $(if ($Square) { " with the isometric camera add-on" })
