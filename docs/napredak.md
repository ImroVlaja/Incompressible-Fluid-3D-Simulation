# Napredak i plan

Dnevnik rada po fazama (serijska → OpenMP → vektorizacija → GPU) i plan za ostatak projekta.

## Najnovije

| Datum | Šta | Testovi |
|---|---|---|
| 2026-12-15 | E6 (H5) izmjeren na i5-9500 (S1, N = 64, omp 6 niti): Jacobi K = 80 i crveno-crni K = 30 troše isto vrijeme na pritisak (2,86 s / 2,84 s za 200 koraka), ali max \|div u\| je 5,9e-3 prema 6,7e-4. Uz `--tol` crveno-crni stiže do reziduala 1e-3 za 424 iteracije, Jacobi ni za 5000 (ostane 1,2e-2). Izvještaj: rezultati za 12 niti, S12 slika, `docs/izvjestaj/napravi_pdf.bat`. | — |
| 2026-12-15 | S5 kap tinte: realističan izgled (akvarij na svijetloj pozadini, tinta upija svjetlo, staklo, meniskus) i novi parametri (ε = 4, σ = 0,035, −1 m/s): uredan vrtložni prsten umjesto oblaka dima. Dokumentacija spojena u `README.md` + 4 dokumenta u `docs/`, izvještaj `docs/P10_Izvjestaj.pdf` (izvor `docs/izvjestaj/izvjestaj.html`). | ctest 180/180 |

## Dnevnik: paralelizacija (OpenMP)

Ovaj fajl se dopunjava poslije svake faze: šta je urađeno, rezultat testova i mjerenja. Najnovije je na vrhu
svake tabele.

### Verzije

| Verzija | Šta | Napomena |
|---|---|---|
| v1.1 | serijska, Jacobi za pritisak (K = 80) | početna verzija; spec. 2.7 |
| v2 | serijska, crveno-crni Gauss-Seidel/SOR (`--solver rb --omega 1.8 --K 30`) | **glavna verzija za testove i mjerenja** |
| v2 + faza 0 | jedna putanja za pritisak, podjela solvera po fazama, OpenMP infrastruktura | ovaj dokument |
| v2 + OpenMP | `--impl omp` sa paralelnim petljama | faza 1: dio osobe A gotov (pritisak 3.6×), dio B u toku |

GPU se još ne radi.

### Status faza

| Faza | Šta | Ko | Status |
|---|---|---|---|
| 0 | čišćenje, podjela `FluidSolver.cpp`, jedna putanja za pritisak, OpenMP infrastruktura, test serial = omp | — | ✅ 2026-12-05, ctest 162/162 |
| 1 | paralelizacija petlji (tabela ispod) | A i B | A ✅ 2026-12-05 (ctest 162/162, polja bit-identična); B ⏳ |
| 2 | validacija E1 + mjerenja E3/E5 (oba računara, rb i jacobi) | A, B | ⏳ |
| 3 | VTune (hotspots, memory access, threading) + izvještaj | treća osoba | ⏳ |

### Faza 0: šta je urađeno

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

### Mjerenja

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

### Faza 1: podjela posla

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

#### Faza 1, osoba A: šta je urađeno (2026-12-05)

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

### Kako mjeriti (svako na svom računaru)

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

## Plan: finalna predaja (CPU) i GPU

Napisano 2026-12-09. Stanje: serijska verzija (v1.1 Jacobi, v2 crveno-crni SOR) i OpenMP (osobe A i B) su
gotove i bit-identične serijskoj; `fluid_app` (simulacija + prikaz) radi za S10/S11; mjerenja postoje samo sa
IMRANLAPTOP-a i to sa commita `84e094e` sa necommitovanim izmjenama (prije završene advekcije), pa se za predaju
**moraju ponoviti** na zadnjem commitu.

### 1. Render (`fluid_app`): šta još treba

| Prioritet | Šta | Zašto | Vrijeme |
|---|---|---|---|
| **obavezno** | S1–S4: bijeli dim na crnoj pozadini, S2 siva kugla, okvir kutije (iz `viz/render_scenario.py`) | to su scenariji iz specifikacije; na odbrani se prvo njih pokazuje | 2–3 h |
| **obavezno** | S5 kap tinte: bijela pozadina, indigo tinta (stil `ink` iz `render_scenario.py`) | već postoji u simulaciji, lijepo izgleda na odbrani | 1–2 h |
| **obavezno** | `.bat` fajlovi za odbranu (`pokreni_zmaj.bat`, `pokreni_S1.bat` …) | profesor pokreće bez kucanja opcija | 30 min |
| korisno | S6–S8 (pregrade, kamp): siva mreža + dim; kamera po scenariju | scenariji već postoje | 2–3 h |
| korisno | S9 soba: ~40 obojenih/teksturisanih `.vtp` dijelova iz `models/soba/visual` (iz `render_room.py`) | najljepša scena, ali najviše posla | 0,5–1 dan |
| korisno | tasteri: `B` okvir, `M` model, `F` vatra, `G` prelaz boja pozadine kao ParaView | mali posao, lijepo za demo | 1–2 h |
| opciono | `--video zmaj.mp4` (ffmpeg iz PNG-ova, kao skripte) | video za prezentaciju | 1 h |
| ne treba | meniji/GUI (ImGui), izbor scenarija mišem, uređivanje transfer funkcija | prevelik posao za ono što profesor traži ("prikaz + play") | — |

Ukupno za obavezno + korisno: **~1,5–2 dana**.

### 2. Vektorizacija (SIMD)

Cilj: pokazati koliko donosi SIMD (AVX2, 8 float-ova po instrukciji) uz OpenMP, i potkrijepiti H3 (memorijska
propusnost). Obje mašine imaju AVX2 (i5-9500, Ryzen 5 5600H).

| Korak | Šta | Vrijeme |
|---|---|---|
| V0 | build sa `/Qvec-report:2`: lista petlji koje MSVC već vektorizuje i razlozi za ostale (kodovi 1200, 1300…) | 2 h |
| V1 | CMake opcija `FLUID_SIMD=ON` → `/arch:AVX2` (+ `-march=native` za gcc); poseban build folder `build-simd`, da `fluid_serial` bez SIMD-a ostane referenca | 1 h |
| V2 | jednostavne petlje: divergencija, projekcija, granice, sile (uzgon, hlađenje), Jacobi (`#pragma omp simd` na unutrašnjoj `i` petlji, lokalni pokazivači sa `__restrict`) | 1 dan |
| V3 | crveno-crni: sada `i += 2` (preskače svaku drugu ćeliju, loše za SIMD). Varijanta: računaj cijeli red i upiši samo ćelije jedne boje (blend/maska), ili razdvoj p na crni i crveni niz. Izmjeriti obje | 1–1,5 dan |
| V4 | advekcija: trilinearna interpolacija čita "nasumične" adrese (gather); probati `omp simd` na `i` petlji i izmjeriti; ne forsirati ako nije brže | 1 dan |
| V5 | provjera: `ctest` i E1 (polja vs serijska). SIMD smije promijeniti zadnje bitove (drugi redoslijed računanja) — dokumentovati rel. L2, ne mora biti 0 | 0,5 dan |

Očekivanje (napisati u izvještaju kao hipotezu prije mjerenja): pritisak i jednostavne petlje su ograničene
memorijom, pa SIMD donosi malo (1,1–1,5×); veći dobitak samo gdje ima više računa po bajtu (vorticity, dijelovi
advekcije). Ukupno: **~4–5 dana**.

### 3. Mjerenja za predaju

#### Pravila (svako mjerenje)

- zadnji commit, **čisto radno stablo** (u CSV-u kolona commit ne smije imati "izmijenjeno radno stablo");
- `cmake --preset vs2022` + Release, `ctest` prolazi prije mjerenja;
- laptop na struji, plan napajanja "High performance"/"Best performance", zatvoreni browser/Teams/OneDrive,
  bez rada na računaru za vrijeme mjerenja (preko noći);
- skripta već radi: 10 koraka zagrijavanja, 200 mjerenih, **5 ponavljanja (N ≤ 64) / 3 (N ≥ 96)**, medijana +
  min–max, `OMP_PROC_BIND=close`, `OMP_PLACES=cores`;
- **novo:** za OpenMP sa svim nitima 7 ponavljanja (na Ryzenu je S1 N=64, 6 niti imao raspon 28,5–39,3 ms);
- uvijek novi CSV (bez `--resume` na stari).

#### Šta se mjeri

| Eksp. | Šta pokazuje | Konfiguracije | Mašine |
|---|---|---|---|
| E1 | tačnost: omp (1 i sve niti), SIMD = serijska | S1, S2, N=64, koraci 1/10/200 | obje |
| E2 | udio faza (hipoteza H2) | S1, S3 × N=64, 128 × serial/omp | obje |
| E3 | ubrzanje i efikasnost po nitima (H3) | S1 × N=64, 128 × 1, 2, 4, 6 niti; **Ryzen još 8, 12 (SMT)** | obje |
| E4 | vrijeme i propusnost od N | S1 × N=32, 64, 96, 128 × serial/omp | obje |
| E5 | `static` vs `dynamic` | S1, S2 × N=64, 128 | obje |
| E6 (H5) | Jacobi (v1.1) vs crveno-crni (v2): ms/korak **i** iteracije do iste tolerancije | S1 N=64, 128, `--tol` | obje |
| E7 (novo) | SIMD: serial vs serial+SIMD, omp vs omp+SIMD, po fazama | S1 × N=64, 128 | obje |
| E8 (novo) | gornja granica memorije: STREAM-like kopija (GB/s) za 1…sve niti; poređenje sa GB/s koje postiže pritisak | — | obje |
| VTune | hotspots (serial), memory-access i threading (omp 6 niti) | S1 N=64 i 128 | i5-9500 (Intel) |

Dvije konfiguracije solvera (svaka u svom CSV-u):
1. **specifikacija** (Jacobi K=80, semi-Lagrange): `python bench/run_benchmarks.py`
2. **v2** (glavna verzija): `python bench/run_benchmarks.py --rb`

Procjena trajanja pune matrice: Ryzen ~3–5 h po konfiguraciji, i5-9500 ~5–7 h (serijska N=128 je ~1,1 s po
koraku). Dakle: **2 noći po mašini** (spec + v2), plus jedna noć za E7 kad SIMD bude gotov.

Poslije: `python analysis/analyze.py` → `bench/results/summary.md` + grafike; u izvještaj ide tabela hipoteza
H1–H5 sa podrškom iz grafika.

#### Raspored

| Dan | Šta |
|---|---|
| 1–2 | render (obavezno dio), V0–V1; dopuna `run_benchmarks.py` (E3 SMT tačke, 7 ponavljanja, E6, E8) |
| 3–5 | vektorizacija V2–V5 |
| noći 1–2 | mjerenja spec + v2 na obje mašine (može odmah, na trenutnom kodu bez SIMD-a; SIMD je poseban build) |
| 6 | E7 (SIMD) + VTune |
| 7–8 | analiza, grafike, izvještaj, `.bat` za odbranu |

### 4. GPU paralelizacija (poslije predaje CPU dijela)

#### Šta je to

Na GPU-u se simulacija ne radi petljama po k-slojevima, nego **jedan "kernel" po fazi**: mali program koji se
istovremeno pokrene za svaku ćeliju (64³ = 262 144 niti). Niti su grupisane u blokove/work-grupe (npr. 8×8×4 =
256 niti; zato skripta već ima `--wg 4x4x4 | 8x8x4 | 8x8x8` i eksperiment E5 za GPU). Sva polja (u, v, w, p, c,
theta, au/av/aw) **stalno žive u memoriji grafičke**; na CPU se kopira samo kad treba izvoz, dijagnostika ili
prikaz. Prenos preko PCIe mjeri se posebno (članak 3.3).

| Faza | Kernel na GPU-u | Težina |
|---|---|---|
| izvor | po uzorku Gaussovog izvora (težine već računa CPU jednom) | lako |
| advekcija SL / MacCormack | po ćeliji/stranici; čita iz starog bafera, piše u novi ("ping-pong") | srednje |
| preskakanje praznih ćelija, `restoreTotal` | maska + **redukcija** (suma na GPU-u) | teže |
| sile, vorticity | po ćeliji, 3 kernela za vorticity | lako |
| granice, divergencija, projekcija | po stranici/ćeliji | lako |
| pritisak Jacobi | 1 kernel po iteraciji, ping-pong, K = 80 pokretanja | lako |
| pritisak crveno-crni | 2 kernela po iteraciji (crvene, pa crne), u mjestu | srednje |
| srednja vrijednost p, dijagnostika | redukcije (suma, max) | srednje |

Isti CLI: `fluid_serial --impl gpu --wg 8x8x4`; benchmark skripta i `analyze.py` već znaju za `gpu`.
`fluid_app --impl gpu` radi bez izmjena prikaza (frame se kopira nazad, ~1 MB, < 1 ms).

#### Tehnologija: odluka koju tim treba donijeti

| | CUDA | OpenCL |
|---|---|---|
| radi na | samo NVIDIA (RTX 3060 kod kolege) | NVIDIA, Intel UHD 630 (i5-9500), AMD — **svi članovi mogu testirati** |
| jezik kernela | C++ (`__global__`), najlakše | C (string ili `.cl` fajl), više koda na CPU strani (platforma, kontekst, red, baferi) |
| alati | Nsight Compute/Systems (odlični) | slabiji; tajminzi preko event-a |
| literatura | članci/primjeri u `docs` (Harris, cfd3d) | cfd3d ima OpenCL backend |

**Prvo provjeriti specifikaciju (poglavlje o GPU implementaciji): ako propisuje tehnologiju, nju koristimo.**
Ako ne propisuje: OpenCL ako svi treba da razvijaju i testiraju na svom računaru; CUDA ako GPU radi uglavnom
jedna osoba na RTX 3060 (jednostavniji kod i bolji alati).

Tačnost (H1): GPU neće biti bit-identičan (drugi redoslijed sabiranja u redukcijama, FMA). Za poređenje isključiti
FMA (`--fmad=false` u CUDA, bez `-cl-mad-enable` u OpenCL) i dokumentovati rel. L2 prema serijskoj (prag 1e-6 u
`analyze.py` možda treba za GPU opravdano povećati).

#### Plan i vrijeme

| # | Šta | Vrijeme (1 osoba) |
|---|---|---|
| G0 | infrastruktura: CMake opcija, izbor uređaja, baferi, `--impl gpu`, `--wg`, mjerenje vremena po fazi i prenosa | 2–3 dana |
| G1 | lagani kerneli: granice, divergencija, projekcija, sile, izvor | 2 dana |
| G2 | pritisak: Jacobi, pa crveno-crni; srednja vrijednost (redukcija) | 2–3 dana |
| G3 | advekcija SL + MacCormack, vorticity | 3 dana |
| G4 | preskakanje praznih ćelija, `restoreTotal`, dijagnostika (redukcije) | 2 dana |
| G5 | E1 poređenje sa serijskom, debug, `ctest` testovi za GPU | 3–4 dana |
| G6 | mjerenja E1/E2/E4/E5 (work-grupe) + prenos; H4 (GPU vs najbolji OpenMP) | 2 dana |

Ukupno **~3–4 sedmice za jednu osobu**, ili **~2 sedmice** kad se G1–G4 podijele na 2–3 osobe poslije G0.
Kompleksnost: **visoka** (OpenMP je bio srednja): novi programski model, ručno upravljanje memorijom,
redukcije i otklanjanje grešaka bez debuggera kakav imamo na CPU-u.
Očekivani rezultat (članak 3.3): RTX 3060 Laptop (~340 GB/s) prema Ryzenu (~40–50 GB/s) → GPU **~5–8×** brži od najbolje
OpenMP verzije za N = 128, manje za N = 32 (premalo posla, pokretanje kernela košta).
