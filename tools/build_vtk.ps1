<#
.SYNOPSIS
  Prevodi VTK (samo module potrebne za fluid_app) i instalira ga u implementacija/extern/vtk-<verzija>-msvc-x64.

.DESCRIPTION
  Treba samo jednom po racunaru (ili jednom za cijeli tim, pa se napravljeni zip podijeli: -Zip).
  Koraci: preuzimanje izvornog koda (54 MB) -> raspakivanje -> CMake + Ninja (Visual Studio 2022 x64,
  Release) -> instalacija (~200-300 MB) -> brisanje izvornog koda i build foldera (oslobodi ~2-3 GB).

  Ne dira ParaView, Python paket vtk ni bilo sta izvan foldera projekta i privremenog foldera.

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File tools\build_vtk.ps1
  powershell -ExecutionPolicy Bypass -File tools\build_vtk.ps1 -Jobs 3 -Zip
  powershell -ExecutionPolicy Bypass -File tools\build_vtk.ps1 -Keep        # ne brisi build folder
#>
param(
    [string]$Version = "9.6.2",
    [int]$Jobs = 4,                       # paralelni cl.exe procesi; 4 je sigurno za 8 GB RAM-a
    [string]$WorkDir = "$env:TEMP\fluid-vtk-build",
    [string]$Prefix = "",                 # podrazumijevano implementacija/extern/vtk-<ver>-msvc-x64
    [switch]$Zip,                         # napravi i zip za dijeljenje (GitHub Release)
    [switch]$Keep                         # ne brisi izvorni kod i build folder na kraju
)

$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"   # Invoke-WebRequest je inace jako spor u PS 5.1

$Hashes = @{
    # SHA256 arhive taga v<ver> sa Kitware/VTK GitHub mirrora (vtk.org je znao ici ~4 KB/s)
    "9.6.2" = "DE5C02499C550AA09052B2D5F3823A8CAE54C72CE1B0014AFCDE2DABD8E390EA"
}

$Repo = Split-Path -Parent $PSScriptRoot
if (-not $Prefix) { $Prefix = Join-Path $Repo "implementacija\extern\vtk-$Version-msvc-x64" }
$Major = ($Version -split "\.")[0..1] -join "."
$Tarball = Join-Path $WorkDir "VTK-$Version.tar.gz"
$SrcDir = Join-Path $WorkDir "VTK-$Version"
$BuildDir = Join-Path $WorkDir "build"
$Started = Get-Date

function Step($msg) { Write-Host ""; Write-Host "== $msg" -ForegroundColor Cyan }
function FreeGB($path) {
    $drive = (Resolve-Path $path).Drive.Name
    return [math]::Round((Get-PSDrive $drive).Free / 1GB, 1)
}
function SizeMB($path) {
    if (-not (Test-Path $path)) { return 0 }
    $s = (Get-ChildItem $path -Recurse -File -ErrorAction SilentlyContinue | Measure-Object Length -Sum).Sum
    return [math]::Round($s / 1MB, 0)
}

# Zip za clanove tima: sadrzi folder vtk-<ver>-msvc-x64, pa se raspakuje u implementacija/extern/.
function New-VtkZip {
    Step "Zip za dijeljenje"
    $zipPath = "$Prefix.zip"
    if (Test-Path $zipPath) { Remove-Item $zipPath -Force }
    Compress-Archive -Path $Prefix -DestinationPath $zipPath -CompressionLevel Optimal
    $zh = (Get-FileHash $zipPath -Algorithm SHA256).Hash
    Write-Host "  $zipPath  ($([math]::Round((Get-Item $zipPath).Length/1MB,0)) MB)"
    Write-Host "  SHA256 $zh"
    Write-Host "  Clanovi tima: raspakovati u implementacija\extern\ (vidi docs/prikaz_i_izvoz.md)"
}

if (Test-Path (Join-Path $Prefix "lib\cmake\vtk-$Major\vtk-config.cmake")) {
    Write-Host "VTK $Version je vec instaliran u $Prefix (obrisi folder za ponovno prevodjenje)."
    if ($Zip) { New-VtkZip }
    exit 0
}

# --- Visual Studio 2022, vcvars64, Ninja ------------------------------------------------------
Step "Trazim Visual Studio"
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) { throw "Nema Visual Studio Installer-a (vswhere.exe). Treba Visual Studio 2022 sa C++." }
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw "Visual Studio nema C++ alate (Desktop development with C++)." }
$vcvars = Join-Path $vs "VC\Auxiliary\Build\vcvars64.bat"
$ninja = Join-Path $vs "Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe"
$cmake = (Get-Command cmake -ErrorAction SilentlyContinue).Source
if (-not $cmake) { $cmake = Join-Path $vs "Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" }
foreach ($f in @($vcvars, $ninja, $cmake)) { if (-not (Test-Path $f)) { throw "Nema $f" } }
Write-Host "  VS:    $vs"
Write-Host "  CMake: $cmake"

# --- mjesto na disku ---------------------------------------------------------------------------
New-Item -ItemType Directory -Force $WorkDir | Out-Null
$free = FreeGB $WorkDir
Write-Host "  Slobodno na disku: $free GB (treba oko 4 GB tokom prevodjenja)"
if ($free -lt 4) { throw "Premalo mjesta na disku ($free GB). Oslobodi bar 4 GB ili zadaj -WorkDir na drugom disku." }

# --- preuzimanje i provjera ------------------------------------------------------------------
Step "Izvorni kod VTK $Version"
$url = "https://github.com/Kitware/VTK/archive/refs/tags/v$Version.tar.gz"
$expected = $Hashes[$Version]
$ok = $false
if (Test-Path $Tarball) {
    $ok = (-not $expected) -or ((Get-FileHash $Tarball -Algorithm SHA256).Hash -eq $expected)
}
if (-not $ok) {
    Write-Host "  Preuzimam $url (54 MB)"
    & curl.exe -L --fail --retry 3 -o $Tarball $url
    if ($LASTEXITCODE -ne 0) { throw "Preuzimanje nije uspjelo." }
}
$hash = (Get-FileHash $Tarball -Algorithm SHA256).Hash
if ($expected -and $hash -ne $expected) {
    Remove-Item $Tarball -Force
    throw "SHA256 se ne poklapa ($hash). Arhiva obrisana; pokreni ponovo."
}
Write-Host "  SHA256 $hash  OK"

if (-not (Test-Path (Join-Path $SrcDir "CMakeLists.txt"))) {
    Write-Host "  Raspakujem..."
    & tar.exe -xzf $Tarball -C $WorkDir
    if ($LASTEXITCODE -ne 0) { throw "Raspakivanje nije uspjelo." }
}

# --- CMake: samo potrebni moduli --------------------------------------------------------------
# Grupe su iskljucene (DONT_WANT); ukljuceni su samo moduli koje fluid_app koristi. Zavisnosti
# (npr. ImagingCore za InteractionWidgets) CMake doda sam.
$modules = @(
    "RenderingOpenGL2",          # crtanje modela (kao ParaView)
    "RenderingVolumeOpenGL2",    # dim i vatra kao volumen (vtkGPUVolumeRayCastMapper)
    "RenderingUI",               # prozor na Windowsu
    "InteractionStyle",          # rotacija/zum misem
    "InteractionWidgets",        # slider za vrijeme
    "RenderingFreeType",         # tekst (t = ... s)
    "IOXML",                     # .vti/.pvd (replay) i obojeni modeli .vtp
    "IOGeometry",                # .stl
    "IOImage",                   # PNG snimci
    "FiltersCore", "FiltersGeneral", "FiltersSources"
)
$cfg = @(
    "-S", "`"$SrcDir`"", "-B", "`"$BuildDir`"", "-G", "Ninja",
    "-DCMAKE_MAKE_PROGRAM=`"$($ninja -replace '\\','/')`"",
    "-DCMAKE_BUILD_TYPE=Release",
    "-DCMAKE_INSTALL_PREFIX=`"$($Prefix -replace '\\','/')`"",
    "-DBUILD_SHARED_LIBS=ON",
    "-DBUILD_TESTING=OFF",
    "-DVTK_BUILD_TESTING=OFF",
    "-DVTK_BUILD_EXAMPLES=OFF",
    "-DVTK_BUILD_DOCUMENTATION=OFF",
    "-DVTK_WRAP_PYTHON=OFF",
    "-DVTK_WRAP_JAVA=OFF",
    "-DVTK_ENABLE_WRAPPING=OFF",
    "-DVTK_ENABLE_REMOTE_MODULES=OFF",
    "-DVTK_USE_CUDA=OFF",
    "-DVTK_USE_MPI=OFF",
    "-DVTK_DEBUG_LEAKS=OFF",
    "-DVTK_ENABLE_KITS=ON",
    "-DVTK_BUILD_ALL_MODULES=OFF",
    "-DVTK_GROUP_ENABLE_Imaging=DONT_WANT",
    "-DVTK_GROUP_ENABLE_MPI=DONT_WANT",
    "-DVTK_GROUP_ENABLE_Qt=DONT_WANT",
    "-DVTK_GROUP_ENABLE_Rendering=DONT_WANT",
    "-DVTK_GROUP_ENABLE_StandAlone=DONT_WANT",
    "-DVTK_GROUP_ENABLE_Views=DONT_WANT",
    "-DVTK_GROUP_ENABLE_Web=DONT_WANT"
)
foreach ($m in $modules) { $cfg += "-DVTK_MODULE_ENABLE_VTK_$m=YES" }

function InVsEnv($cmdline) {
    # vcvars64 postavlja cl.exe/link.exe u PATH samo za ovaj cmd proces
    & cmd.exe /c "call `"$vcvars`" >nul && $cmdline"
    if ($LASTEXITCODE -ne 0) { throw "Neuspjesno: $cmdline" }
}

Step "CMake konfiguracija"
InVsEnv "`"$cmake`" $($cfg -join ' ')"

Step "Prevodjenje ($Jobs paralelno; ovo traje 20-45 min)"
InVsEnv "`"$cmake`" --build `"$BuildDir`" --parallel $Jobs"

Step "Instalacija u $Prefix"
InVsEnv "`"$cmake`" --install `"$BuildDir`""

$installed = SizeMB $Prefix
$buildSize = SizeMB $WorkDir
Write-Host "  Instalirano: $installed MB; privremeni folder: $buildSize MB"

if ($Zip) { New-VtkZip }

if (-not $Keep) {
    Step "Brisem privremeni folder $WorkDir"
    Remove-Item $WorkDir -Recurse -Force
}

$min = [math]::Round(((Get-Date) - $Started).TotalMinutes, 1)
Step "Gotovo za $min min. VTK: $Prefix ($installed MB). Slobodno na disku: $(FreeGB $Repo) GB"
Write-Host "Sljedece: cd implementacija; cmake --preset vs2022-render; cmake --build --preset render"
