# The New Vegas build's copy of a text file written for Fallout 3 (isometric.ini, the camera add-on's ini):
# the mod's name, the dll, the plugin folder, and no Fallout 3 Mod Configuration Menu.
param([string]$Path)
(Get-Content $Path -Raw) `
    -replace '; With the Mod Configuration Menu[^\n]*\n; Menu > Fallout 3 Isometric Mod changes these in game\. ', '; ' `
    -replace 'Fallout 3 Isometric Mod', 'Fallout New Vegas Isometric Mod' -replace 'isometric\.dll', 'isometric_nv.dll' `
    -replace 'Data\\FOSE\\Plugins', 'Data\NVSE\Plugins' -replace "Fallout 3's animations", "New Vegas's animations" `
    -replace " \(removes Fallout 3's green tint\)", '' -replace 'the numbers FOSE and the Mod Configuration Menu use', 'the numbers xNVSE uses' `
    -replace ' \(optional add-on, 0\.1\.5 or later\)', ' (optional add-on)' -replace ', as in versions 0\.1 to 0\.1\.4,', ','
