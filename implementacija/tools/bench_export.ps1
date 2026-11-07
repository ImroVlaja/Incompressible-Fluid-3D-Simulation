# Benchmark izvoza: postojeci (ASCII) i optimizovani formati na istoj simulaciji.
#
#   powershell -ExecutionPolicy Bypass -File tools\bench_export.ps1 [-Scenario S2] [-N 64] [-Steps 100] [-Every 10]
#              [-Exe build\Release\fluid_serial.exe] [-OldExe <stari fluid_serial.exe>] [-OutRoot bench_out]
#              [-Python <python sa vtk-om ili pvpython>] [-Render]
#
# -OldExe: exe izgradjen iz verzije prije optimizacije (stari ASCII izvoz). Njegovo vrijeme izvoza
#          se racuna kao (wall sa vtk) - (wall bez izvoza), jer stari program ne mjeri izvoz posebno.
# -Python: ako je zadan, poslije izvoza pokrece tools\bench_load.py (ucitavanje + reprodukcija).
param(
    [string]$Scenario = "S2",
    [int]$N = 64,
    [int]$Steps = 100,
    [int]$Every = 10,
    [string]$Exe = "build\Release\fluid_serial.exe",
    [string]$OldExe = "",
    [string]$OutRoot = "bench_out",
    [string]$Python = "",
    [switch]$Render
)
$ErrorActionPreference = "Stop"
$tools = Split-Path -Parent $MyInvocation.MyCommand.Path

function Invoke-Sim([string]$exe, [string[]]$argv) {
    $sw = [Diagnostics.Stopwatch]::StartNew()
    $out = & $exe @argv
    $sw.Stop()
    if ($LASTEXITCODE -ne 0) { throw "$exe $argv -> izlazni kod $LASTEXITCODE" }
    $sim = 0.0; $exp = $null
    foreach ($l in $out) {
        if ($l -match 'Vrijeme po fazama \(ukupno ([0-9.]+) s') { $sim = [double]$Matches[1] }
        if ($l -match '^\s+Izvoz\s+([0-9.]+) s') { $exp = [double]$Matches[1] }
    }
    [pscustomobject]@{ Wall = $sw.Elapsed.TotalSeconds; Sim = $sim; Export = $exp }
}

function Get-DirStats([string]$dir) {
    $f = Get-ChildItem $dir -File -Filter *.vti
    [pscustomobject]@{ Frames = $f.Count; MB = ($f | Measure-Object Length -Sum).Sum / 1MB }
}

$base = @($Scenario, "$N", "$Steps")
New-Item -ItemType Directory -Force $OutRoot | Out-Null
$rows = @()
$loadSources = @()

Write-Host "== $Scenario N=$N, $Steps koraka, svaki $Every. korak =="
$none = Invoke-Sim $Exe $base
Write-Host ("bez izvoza: {0:N2} s (solver {1:N2} s)" -f $none.Wall, $none.Sim)

if ($OldExe) {
    $d = Join-Path $OutRoot "old_ascii"; Remove-Item -Recurse -Force $d -ErrorAction SilentlyContinue
    $o0 = Invoke-Sim $OldExe $base
    $o1 = Invoke-Sim $OldExe ($base + @("vtk", "every=$Every", "dir=$d"))
    $st = Get-DirStats $d
    # razlika wall vremena, korigovana za razliku u vremenu solvera izmedju dva pokretanja
    $exp = [math]::Max(0.0, ($o1.Wall - $o1.Sim) - ($o0.Wall - $o0.Sim))
    Write-Host ("stari exe: bez izvoza wall {0:N2} s / solver {1:N2} s; sa izvozom wall {2:N2} s / solver {3:N2} s" -f $o0.Wall, $o0.Sim, $o1.Wall, $o1.Sim)
    $rows += [pscustomobject]@{ Varijanta = "postojeci (ASCII, stari exe)"; Frames = $st.Frames; MB = $st.MB; ExportS = $exp }
    $loadSources += $d
}

$variants = @(
    @("vti-ascii",           @("--export-format", "vti-ascii")),
    @("vti binarni",         @("--export-compress", "none")),
    @("vti binarni+zlib",    @("--export-compress", "zlib")),
    @("vti zlib, c+solid",   @("--export-compress", "zlib", "--export-fields", "c,solid"))
)
$i = 0
foreach ($v in $variants) {
    $d = Join-Path $OutRoot ("new_{0}" -f $i++); Remove-Item -Recurse -Force $d -ErrorAction SilentlyContinue
    $r = Invoke-Sim $Exe ($base + @("--export", "on", "--export-every", "$Every", "--export-dir", $d) + $v[1])
    $st = Get-DirStats $d
    $rows += [pscustomobject]@{ Varijanta = $v[0]; Frames = $st.Frames; MB = $st.MB; ExportS = $r.Export }
    $loadSources += (Get-ChildItem $d -Filter *.pvd | Select-Object -First 1).FullName
}

Write-Host ""
$rows | ForEach-Object {
    [pscustomobject]@{
        Varijanta     = $_.Varijanta
        Frameova      = $_.Frames
        "MB ukupno"   = "{0:N2}" -f $_.MB
        "MB/frame"    = "{0:N3}" -f ($_.MB / [math]::Max(1, $_.Frames))
        "izvoz s"     = "{0:N3}" -f $_.ExportS
        "ms/frame"    = "{0:N1}" -f (1000 * $_.ExportS / [math]::Max(1, $_.Frames))
    }
} | Format-Table -AutoSize | Out-String | Write-Host

if ($Python) {
    $hdf = Join-Path $OutRoot "new_2.vtkhdf"
    & $Python (Join-Path $tools "vti_to_vtkhdf.py") $loadSources[$loadSources.Count - 2] $hdf | Write-Host
    $args2 = @((Join-Path $tools "bench_load.py")) + $loadSources + @($hdf)
    if ($Render) { $args2 += "--render" }
    & $Python @args2 2>$null | Write-Host
}
