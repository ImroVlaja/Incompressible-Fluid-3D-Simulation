# Evidencija napretka: paralelizacija (OpenMP)

Ovaj fajl se dopunjava poslije svake faze: šta je urađeno, rezultat testova i mjerenja. Najnovije je na vrhu
svake tabele.

## Verzije

| Verzija | Šta | Napomena |
|---|---|---|
| v1.1 | serijska, Jacobi za pritisak (K = 80) | početna verzija; spec. 2.7 |
| v2 | serijska, crveno-crni Gauss-Seidel/SOR (`--solver rb --omega 1.8 --K 30`) | **glavna verzija za testove i mjerenja** |
| v2 + faza 0 | jedna putanja za pritisak, podjela solvera po fazama, OpenMP infrastruktura | ovaj dokument |
| v2 + OpenMP | `--impl omp` sa paralelnim petljama | faza 1: dio osobe A gotov (pritisak 3.6×), dio B u toku |

GPU se još ne radi.

## Status faza

| Faza | Šta | Ko | Status |
|---|---|---|---|
| 0 | čišćenje, podjela `FluidSolver.cpp`, jedna putanja za pritisak, OpenMP infrastruktura, test serial = omp | — | ✅ 2026-12-05, ctest 162/162 |
| 1 | paralelizacija petlji (tabela ispod) | A i B | A ✅ 2026-12-05 (ctest 162/162, polja bit-identična); B ⏳ |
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
| A1 | `redBlackSweep`: svaka boja je jedna paralelna petlja (v2, prioritet) | Pressure.cpp | ✅ |
| A2 | `jacobiIteration` (v1.1) | Pressure.cpp | ✅ |
| A3 | `computeDivergence`, `projectVelocity` (3 petlje), `applyBoundaries` (3 petlje) | Pressure.cpp | ✅ |
| A4 | `subtractMeanPressure`: petlja oduzimanja (suma je već `sumSlices`) | Pressure.cpp | ✅ |
| A5 | `applyForces`: uzgon, hlađenje theta, blijeđenje dima | Forces.cpp | ✅ |
| A6 | `applyVorticityConfinement`: 4 petlje | Forces.cpp | ✅ |
| A7 | `computeDiagnostics`: max brzine, min/max dima, NaN po sloju pa spojiti (suma je već `sumSlices`) | FluidSolver.cpp | ✅ |
| A8 | napredno (E5): jedan `#pragma omp parallel` oko svih K iteracija (`omp for` + `omp single`), manje fork/join | Pressure.cpp | ✅ |

| # | Osoba B: advekcija i izvor | Fajl | Status |
|---|---|---|---|
| B1 | `advectFieldT`: semi-Lagrange petlja | Advection.cpp | ⏳ |
| B2 | `advectFieldT`: MacCormack petlja | Advection.cpp | ⏳ |
| B3 | `buildActiveMask`: max brzine (po sloju pa spojiti), označavanje, 3 prolaza dilatacije. **Pažnja:** bafer `run` dijele sve niti, pa mora biti po niti (deklarisati ga unutar paralelne petlje) | Advection.cpp | ⏳ |
| B4 | `restoreTotal`: petlja skaliranja (sume su već `sumSlices`) | Advection.cpp | ⏳ |
| B5 | `applyGaussianSource`: petlje po `gaussianCells_` i `relax` (svaki uzorak ima svoj indeks) | Source.cpp | ⏳ |
| B6 | E5 za advekciju: `static` ili `dynamic` (preskakanje praznih ćelija daje neravnomjeran posao po slojevima) | Advection.cpp | ⏳ |

### Faza 1, osoba A: šta je urađeno (2026-12-05)

| Funkcija | Kako je paralelizovano | Zašto je ispravno |
|---|---|---|
| `solvePressure` | **jedan** `#pragma omp parallel` oko svih K iteracija; unutra `jacobiIteration`/`redBlackSweep` imaju samo `#pragma omp for` (bez "parallel") | niti se pokreću jednom po koraku umjesto 2K puta; barijere na kraju `omp for` drže iteracije u redu |
| `redBlackSweep` | `omp for` po k-slojevima; sloj računa `redBlackSlice` | unutar boje ćelija čita samo susjede druge boje (ne mijenjaju se) → nema zavisnosti; barijera prije druge boje |
| `jacobiIteration` | `omp for` po k-slojevima (`jacobiSlice`), pa `omp single` za zamjenu bafera | čita `pOld`, piše `pNew`; zamjenu radi jedna nit, ostale čekaju na barijeri iza `single` |
| `solvePressureToTolerance` | region po iteraciji (rezidual se računa između iteracija) | kao gore |
| `computeDivergence` | `parallel for` po k | svaka ćelija piše svoj `div_` |
| `maxAbsDivergence` | `reduction(max:)` | maksimum ne zavisi od redoslijeda |
| `projectVelocity`, `applyBoundaries` | jedan region, tri `omp for nowait` (u, v, w) | tri petlje pišu različita polja |
| `subtractMeanPressure` | suma preko `sumSlices` (faza 0), oduzimanje `parallel for` | — |
| `applyForces` | region: uzgon `omp for` (sa barijerom), pa hlađenje i blijeđenje `omp for nowait` | barijera je obavezna: uzgon čita theta i c koje hlađenje/blijeđenje mijenjaju |
| `applyVorticityConfinement` | jedan region, 6 petlji: 3 faze sa barijerom (brzina u centru → rotor → sila), 3 petlje dodavanja sile `nowait` | svaka faza čita susjede iz prethodne |
| `computeDiagnostics` | `reduction(max/min/+)` za max brzine, min/max dima i broj NaN; suma dima `sumSlices` | sve deterministično |

Provjera: ctest 162/162 (dva puna prolaza); polja za 12 konfiguracija (S1–S3 × jacobi/rb/viz+rb, S5, S9, S10, S2 sa
drvetom) **bit-identična** serijskoj verziji za 2, 3 i 6 niti i za `dynamic`; serijska verzija bit-identična fazi 0.

Usput: prva verzija (tijelo petlje direktno u `omp for`, Jacobi sa `collapse(2)`) je **serijski** bila sporija
(rb +13 %, Jacobi +20 %). Rješenje: račun jednog sloja u običnoj funkciji (`jacobiSlice`, `redBlackSlice`) sa
pokazivačima u lokalnim varijablama. Sada serijski nije sporiji od faze 0 (Jacobi je čak brži). Savjet za B je u
`include/Parallel.h`.

Mjerenje (i5-9500, N = 64, 60 koraka):

| Konfiguracija | serijski | omp 1 | omp 2 | omp 4 | omp 6 | pritisak serijski → 6 niti |
|---|---|---|---|---|---|---|
| S1 viz rb [ms/korak] | 167.7 | 167.0 | 135.7 | 119.2 | **117.5** (1.43×) | 38.5 → 10.6 (**3.6×**) |
| S1 rb | 135.8 | 135.0 | 115.4 | 104.6 | **103.6** (1.31×) | 38.6 → 10.4 (**3.7×**) |
| S1 jacobi | 177.9 | 178.5 | 137.6 | 119.1 | **114.3** (1.56×) | 80.6 → 21.6 (**3.7×**) |

Ostale faze A (S1 viz rb, 100 koraka, jedno pokretanje): sile + vorticity 24.4 → 6.5 ms (3.7×), projekcija +
granice + divergencija 6.4 → 2.0 ms (3.3×).

Zaključci:
- Ukupno ubrzanje je samo 1.3–1.6×, jer je **advekcija (~90–100 ms, 60–70 % koraka) još serijska** (osoba B).
  Po Amdahlu, kad advekcija skalira kao pritisak, S1 viz rb bi pao na ~40 ms (~4×).
- Pritisak skoro ne dobija od 4 na 6 niti (11.5 → 10.6 ms). Hipoteza: memorijska propusnost (stencil čita p, au,
  av, aw, invDiag i div, ~6 MB na 64³) ili neravnomjerna podjela 64 sloja na 6 niti (11/11/11/11/10/10). Provjeriti
  VTune-om (memory access + threading) — zadatak za fazu 3.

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

