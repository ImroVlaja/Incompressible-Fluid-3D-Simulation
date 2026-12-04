# Evidencija napretka: paralelizacija (OpenMP)

Ovaj fajl se dopunjava poslije svake faze: šta je urađeno, rezultat testova i mjerenja. Najnovije je na vrhu
svake tabele.

## Verzije

| Verzija | Šta | Napomena |
|---|---|---|
| v1.1 | serijska, Jacobi za pritisak (K = 80) | početna verzija; spec. 2.7 |
| v2 | serijska, crveno-crni Gauss-Seidel/SOR (`--solver rb --omega 1.8 --K 30`) | **glavna verzija za testove i mjerenja** |
| v2 + faza 0 | jedna putanja za pritisak, podjela solvera po fazama, OpenMP infrastruktura | ovaj dokument |
| v2 + OpenMP | `--impl omp` sa paralelnim petljama | faza 1 (u toku) |

GPU se još ne radi.

## Status faza

| Faza | Šta | Ko | Status |
|---|---|---|---|
| 0 | čišćenje, podjela `FluidSolver.cpp`, jedna putanja za pritisak, OpenMP infrastruktura, test serial = omp | — | ✅ 2026-12-05, ctest 162/162 |
| 1 | paralelizacija petlji (tabela ispod) | A i B | ⏳ |
| 2 | validacija E1 + mjerenja E3/E5 (oba računara, rb i jacobi) | A, B | ⏳ |
| 3 | VTune (hotspots, memory access, threading) + izvještaj | treća osoba | ⏳ |

## Faza 0: šta je urađeno

- **Podjela solvera po fazama** (svako radi u svom fajlu, bez merge konflikata):

  | Fajl | Sadržaj | Vlasnik u fazi 1 |
  |---|---|---|
  | `src/Pressure.cpp` | granice, divergencija, Jacobi, crveno-crni, srednja vrijednost i rezidual pritiska, projekcija | A |
  | `src/Forces.cpp` | uzgon, hlađenje, blijeđenje dima, vorticity confinement | A |
  | `src/FluidSolver.cpp` | konstrukcija, `step()`, maska prepreke, dijagnostika | A (samo dijagnostika) |
  | `src/Advection.cpp` | semi-Lagrange, MacCormack, preskakanje praznih ćelija, čuvanje količine dima | B |
  | `src/Source.cpp` | izvor (kugla i Gaussov izvor) | B |
  | `include/Parallel.h`, `src/Parallel.cpp` | OpenMP pomoćne funkcije, `sumSlices` | zajedničko |

- **Jedna putanja za pritisak.** Udjeli otvorenosti stranica (`au/av/aw`) sada postoje uvijek; za kuglu i voxel
  mrežu su 0 ili 1 (`Grid3D::fractionsFromMask`). Uklonjene su verzije Jacobija, crveno-crnog, divergencije i
  reziduala sa maskom (`isFluid()` u petlji). Rezultat se razlikuje samo u zaokruživanju (rel. L2 ≤ 6e-6 poslije
  40 koraka; mrežni scenariji S9, S10 i S2 sa drvetom su bit-identični).
- **OpenMP infrastruktura:**
  - CMake `FLUID_WITH_OPENMP` (podrazumijevano ON) sa `/openmp:llvm`; `libomp140.x86_64.dll` se kopira pored exe-a;
  - `--impl omp`, `--threads T` (podrazumijevano sve jezgre), `--schedule static|dynamic`;
  - `FluidSolver::setOpenMP()` i klauzula `if(omp_)`: `--impl serial` je isti kod u jednoj niti.
- **Determinističke sume** (`sumSlices`): pritisak (srednja vrijednost, rezidual), `restoreTotal`, dim u
  dijagnostici. Rezultat ne zavisi od broja niti, pa je OpenMP verzija **bit-po-bit** jednaka serijskoj.
- **Test** `tests/test_omp.cpp` (`OpenMP.*`): serijska i omp verzija sa 4 niti, static i dynamic, 15 scenarija
  (S1–S3 × jacobi/rb/viz+rb, S5, S2 sa drvetom, S9, S10) moraju dati identična polja.
- **CSV:** nove kolone `rjesavac` (jacobi|rb) i `omega`. Stari CSV se ne može nastaviti (`--resume`), nego ide novi;
  `analysis/analyze.py` stare redove čita kao jacobi.
- **Obrisano** (nije se koristilo): BFECC advekcija, RK2 trasiranje, alias `--n`, poruka za `--export-format vtkhdf`.
- **Popravke:**
  - `.gitignore` je pravilom `*.obj` sakrivao modele `models/baffles.obj` i `models/camp.obj` (S6–S8 zato ne rade
    na svježem klonu). Dodan je izuzetak; ko ima te fajlove treba ih commitati;
  - `rezultati.csv` i `output/bench_viz/obstacle.stl` (izlazi programa) više nisu u gitu;
  - bajt koji nije UTF-8 u komentaru.

## Mjerenja

Računar: DESKTOP-OPPE2I3, Intel i5-9500 (6 jezgara / 6 niti), MSVC Release. N = 64, 100 koraka, 5 koraka
zagrijavanja, jedno pokretanje (orijentaciono; šum je ±10 %). "viz" = `--viz` (MacCormack za dim, vorticity,
Gaussov izvor). Drvo = `--mesh builtin:tree --mesh-pos 0.5,0.5,0.35 --mesh-size 0.5` (kao `bench/run_viz.py`).

| Konfiguracija | prije faze 0 [ms/korak] | poslije faze 0, serijski [ms/korak] | advekcija / pritisak poslije |
|---|---|---|---|
| S1 viz rb | 243.8 | **174.9** | 60 % / 23 % |
| S2 viz rb + drvo | 172–190 | 168–192 | 56 % / 27 % |
| S3 viz rb | 265.2 | **220.6** | 61 % / 23 % |
| S1 rb | 217.9 | **152.5** | 64 % / 31 % |
| S1 jacobi (v1.1) | 346.6 | **187.4** | 49 % / 47 % |

Zaključak: uz crveno-crni pritisak **advekcija je najveći dio vremena (55–65 %)**, pa najveće ubrzanje u fazi 1
donosi paralelizacija advekcije (osoba B).

`--impl omp` u fazi 0 radi paralelno samo sume, pa je vrijeme skoro isto kao serijsko; prava mjerenja tek
poslije faze 1.

## Faza 1: podjela posla

Obrazac za svaku petlju (detalji u `include/Parallel.h`):

```cpp
#pragma omp parallel for schedule(runtime) if(omp_)
for (int k = 0; k < n; ++k) ...
```

Poslije svakog kernela: build + `ctest --test-dir build -C Release -R OpenMP` mora proći.

| # | Osoba A: pritisak, sile, dijagnostika | Fajl | Status |
|---|---|---|---|
| A1 | `redBlackSweep`: svaka boja je jedna paralelna petlja (v2, prioritet) | Pressure.cpp | ⏳ |
| A2 | `jacobiIteration` (v1.1) | Pressure.cpp | ⏳ |
| A3 | `computeDivergence`, `projectVelocity` (3 petlje), `applyBoundaries` (3 petlje) | Pressure.cpp | ⏳ |
| A4 | `subtractMeanPressure`: petlja oduzimanja (suma je već `sumSlices`) | Pressure.cpp | ⏳ |
| A5 | `applyForces`: uzgon, hlađenje theta, blijeđenje dima | Forces.cpp | ⏳ |
| A6 | `applyVorticityConfinement`: 4 petlje | Forces.cpp | ⏳ |
| A7 | `computeDiagnostics`: max brzine, min/max dima, NaN po sloju pa spojiti (suma je već `sumSlices`) | FluidSolver.cpp | ⏳ |
| A8 | napredno (E5): jedan `#pragma omp parallel` oko svih K iteracija (`omp for` + `omp single`), manje fork/join | Pressure.cpp | ⏳ |

| # | Osoba B: advekcija i izvor | Fajl | Status |
|---|---|---|---|
| B1 | `advectFieldT`: semi-Lagrange petlja | Advection.cpp | ⏳ |
| B2 | `advectFieldT`: MacCormack petlja | Advection.cpp | ⏳ |
| B3 | `buildActiveMask`: max brzine (po sloju pa spojiti), označavanje, 3 prolaza dilatacije. **Pažnja:** bafer `run` dijele sve niti, pa mora biti po niti (deklarisati ga unutar paralelne petlje) | Advection.cpp | ⏳ |
| B4 | `restoreTotal`: petlja skaliranja (sume su već `sumSlices`) | Advection.cpp | ⏳ |
| B5 | `applyGaussianSource`: petlje po `gaussianCells_` i `relax` (svaki uzorak ima svoj indeks) | Source.cpp | ⏳ |
| B6 | E5 za advekciju: `static` ili `dynamic` (preskakanje praznih ćelija daje neravnomjeran posao po slojevima) | Advection.cpp | ⏳ |

Serijski ostaje ono što se radi jednom: voxelizacija mreže, `buildSourceCells`, `buildInvDiag` i izvoz.

## Kako mjeriti (svako na svom računaru)

```
cd implementacija
cmake --preset vs2022            # obavezno poslije pull-a (novi fajlovi u CMakeLists)
cmake --build build --config Release
ctest --test-dir build -C Release
python ../bench/run_custom.py --rb    # ili run_benchmarks.py; uvijek novi CSV (bez --resume na stari)
```

VTune (samo Intel CPU; na AMD-u radi samo hotspots/threading, za memoriju AMD uProf). Build već ima simbole:

```
vtune -collect hotspots          -r vt_hot -- build\Release\fluid_serial.exe S1 64 100 --viz --solver rb --omega 1.8 --K 30 --warmup 5
vtune -collect memory-access     -r vt_mem -- (isto)
vtune -collect uarch-exploration -r vt_ua  -- (isto)
vtune -collect threading         -r vt_thr -- build\Release\fluid_serial.exe S1 64 100 --viz --solver rb --omega 1.8 --K 30 --warmup 5 --impl omp --threads 6
vtune -report summary -r vt_mem
```

