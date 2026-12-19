# PicSaveComp (C#) – kiadás készítése a dist\PicSaveComp mappába.
# Használat:  powershell -ExecutionPolicy Bypass -File build.ps1
# EN: PicSaveComp (C#) – builds the release into the dist\PicSaveComp folder.
#     Usage:  powershell -ExecutionPolicy Bypass -File build.ps1
$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot
$out = Join-Path $PSScriptRoot "dist\PicSaveComp"
$tmp = Join-Path $PSScriptRoot "obj\dist_tmp"
if (Test-Path $tmp) { Remove-Item -Recurse -Force $tmp }

dotnet build PicSaveComp.csproj -c Release -o $tmp --nologo
if ($LASTEXITCODE -ne 0) { throw "Fordítási hiba" }
Remove-Item -Force (Join-Path $tmp "*.pdb") -ErrorAction SilentlyContinue

# A dist mappát nem töröljük (Intéző/vírusirtó zárolhatja), csak a tartalmát cseréljük.
# EN: The dist folder itself is not deleted (Explorer/antivirus may lock it), only its contents are replaced.
New-Item -ItemType Directory -Force $out | Out-Null
for ($i = 0; $i -lt 5; $i++) {
    try { Get-ChildItem $out | Remove-Item -Recurse -Force -ErrorAction Stop; break }
    catch { Start-Sleep -Milliseconds 800 }
}
Copy-Item -Recurse -Force (Join-Path $tmp "*") $out

# Szivárgás-ellenőrzés: forrás vagy fejlesztői jegyzet nem kerülhet a kiadásba.
# EN: Leak check: no source file or developer note may end up in the release.
$leak = Get-ChildItem $out -Recurse -Include *.cs, *.csproj, *.pdb, FEJLESZTOI_JEGYZET.md
if ($leak) { throw "Nem kiadható fájl a dist-ben: $($leak.FullName -join ', ')" }
$v = (Get-Item (Join-Path $out "PicSaveComp.exe")).VersionInfo
"Kész: $out  ($($v.CompanyName), $($v.FileVersion))"
Get-ChildItem $out -Recurse -File | Measure-Object Length -Sum | ForEach-Object { "{0} fájl, {1:N0} KB" -f $_.Count, ($_.Sum / 1KB) }
